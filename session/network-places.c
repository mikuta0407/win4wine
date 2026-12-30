/* Follow what is on the local network, for XP's My Network Places.
 *
 *   network-places PREFIX --wine WINE [--options JSON]
 *
 * The XP session runs it. It follows mDNS/DNS-SD through Avahi (D-Bus) and UPnP
 * through SSDP, and keeps the services seen: a resolved mDNS service until Avahi
 * says it is gone, a UPnP root device for the lifetime it announced. When they
 * change, once three seconds pass without another change (ten at most), it runs
 * .local/bridge/network-shortcuts --write (session/network-shortcuts.c) with the services as JSON lines on its
 * input; that program makes the shortcuts of them with Wine and ends. Only this
 * program stays for the session. At its start and its end (SIGTERM) it has
 * network-shortcuts --remove take the shortcuts away, so that none stay behind
 * from a crash or another network.
 *
 * Names and addresses come from the network and are not trusted: an SSDP
 * announcement counts only from a private or link-local address and with its
 * description on that same address, which is read with a time and size limit,
 * without a proxy, a redirect or a DTD. network-shortcuts checks the rest.
 *
 * --options is session.json's "network_places" object, passed on to
 * network-shortcuts, which checks it; "grace" (seconds a service that went is
 * kept, 60) is read here too.
 *
 * For tests: --writer COMMAND runs COMMAND instead of network-shortcuts, --no-ssdp
 * leaves SSDP out, --check-ssdp SOURCE or --check-description reads one message
 * or one device description on stdin, and --check-fetch URL reads a description
 * from URL; they print what is made of it.
 *
 * bridge-wm/build.sh builds it into .local/bridge/network-places.
 */
#include <gio/gio.h>
#include <glib-unix.h>
#include <arpa/inet.h>
#include <errno.h>
#include <ifaddrs.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#define SETTLE_MS 3000        /* changes are collected: each write starts Wine */
#define LONGEST_WAIT_US (10 * G_USEC_PER_SEC)
#define SEARCH_INTERVAL 600   /* s between M-SEARCHes; devices announce themselves in between */
#define MAX_SERVICES 256
#define MAX_UPNP 64
#define MAX_DESCRIPTION (256 * 1024)
#define SSDP_GROUP "239.255.255.250"
#define SSDP_PORT 1900
#define AVAHI "org.freedesktop.Avahi"

static const char *const SERVICE_TYPES[] = {"_http._tcp",          "_https._tcp",       "_ipp._tcp",
                                            "_ipps._tcp",          "_printer._tcp",     "_pdl-datastream._tcp",
                                            "_ssh._tcp",           "_sftp-ssh._tcp",    "_workstation._tcp",
                                            "_smb._tcp"};

/* ---- addresses and URLs ----------------------------------------------------- */

/* Whether TEXT is an IPv4 address of a device on a local network: one that
 * Python's ipaddress calls private, without loopback, 0.0.0.0 and the broadcast. */
static gboolean local_address(const char *text)
{
    static const struct {
        guint32 network;
        int bits;
    } private[] = {{0x00000000, 8},  {0x0a000000, 8},  {0x7f000000, 8},  {0xa9fe0000, 16}, {0xac100000, 12},
                   {0xc0000000, 29}, {0xc00000aa, 31}, {0xc0000200, 24}, {0xc0a80000, 16}, {0xc6120000, 15},
                   {0xc6336400, 24}, {0xcb007100, 24}, {0xf0000000, 4}};
    struct in_addr address;
    guint32 ip;

    /* inet_pton takes only four decimal numbers without leading zeros, as Python does. */
    if (!text || inet_pton(AF_INET, text, &address) != 1)
        return FALSE;
    ip = ntohl(address.s_addr);
    if ((ip >> 24) == 127 || ip == 0 || ip == 0xffffffff)
        return FALSE;
    for (gsize i = 0; i < G_N_ELEMENTS(private); i++)
        if ((ip >> (32 - private[i].bits)) == (private[i].network >> (32 - private[i].bits)))
            return TRUE;
    return FALSE;
}

typedef struct {
    char *scheme, *host, *path; /* host lower case, without user or port */
    int port;                   /* -1: none */
} Url;

static void free_url(Url *url)
{
    g_free(url->scheme);
    g_free(url->host);
    g_free(url->path);
}

/* An absolute URL's parts, or FALSE where Python's urlsplit() and .port would fail. */
static gboolean split_url(const char *text, Url *url)
{
    const char *colon = strchr(text, ':'), *rest, *end;
    char *netloc, *at, *hostport, *port;

    memset(url, 0, sizeof *url);
    url->port = -1;
    if (!colon || colon == text || strncmp(colon, "://", 3))
        return FALSE;
    for (const char *p = text; p < colon; p++)
        if (!g_ascii_isalnum(*p) && !strchr("+-.", *p))
            return FALSE;
    rest = colon + 3;
    end = rest + strcspn(rest, "/?#");
    netloc = g_strndup(rest, end - rest);
    if (strchr(netloc, '[') || strchr(netloc, ']')) { /* no IPv6 literal is wanted here */
        g_free(netloc);
        return FALSE;
    }
    at = strrchr(netloc, '@');
    hostport = at ? at + 1 : netloc;
    port = strrchr(hostport, ':');
    if (port) {
        *port++ = 0;
        if (*port) {
            guint64 value;
            for (const char *p = port; *p; p++)
                if (!g_ascii_isdigit(*p)) {
                    g_free(netloc);
                    return FALSE;
                }
            value = g_ascii_strtoull(port, NULL, 10);
            if (strlen(port) > 5 || value > 65535) {
                g_free(netloc);
                return FALSE;
            }
            url->port = (int)value;
        }
    }
    url->scheme = g_ascii_strdown(text, colon - text);
    url->host = g_ascii_strdown(hostport, -1);
    url->path = g_strdup(end);
    g_free(netloc);
    return TRUE;
}

/* ---- SSDP --------------------------------------------------------------------- */

typedef struct {
    gboolean gone;
    char *udn, *location;
    int lifetime;
} SsdpEvent;

static void free_event(SsdpEvent *event)
{
    g_free(event->udn);
    g_free(event->location);
}

/* What an SSDP message from SOURCE says: gone (a byebye of UDN), or alive (a
 * root device at LOCATION for LIFETIME seconds); FALSE for anything else. */
static gboolean ssdp_event(const char *data, gsize size, const char *source, SsdpEvent *event)
{
    char *text = g_convert(data, size, "UTF-8", "ISO-8859-1", NULL, NULL, NULL);
    char **lines, *first, *usn, *nts, *target, *location, *cache;
    gboolean notify, ok = FALSE;
    GHashTable *headers;
    GMatchInfo *match = NULL;
    static GRegex *max_age;
    Url url;

    memset(event, 0, sizeof *event);
    if (!text)
        return FALSE;
    lines = g_strsplit(text, "\r\n", -1);
    g_free(text);
    first = g_ascii_strup(lines[0], -1);
    notify = g_str_has_prefix(first, "NOTIFY ");
    if (!notify) {
        char **words = g_strsplit_set(first, " \t", -1);
        gboolean response = g_str_has_prefix(first, "HTTP/1.") && words[0] && words[1] && !strcmp(words[1], "200");
        g_strfreev(words);
        if (!response) {
            g_free(first);
            g_strfreev(lines);
            return FALSE;
        }
    }
    g_free(first);
    headers = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    for (char **line = lines + 1; *line; line++) {
        char *colon = strchr(*line, ':'), *name;
        if (!colon)
            continue;
        name = g_strstrip(g_ascii_strdown(*line, colon - *line));
        if (!g_hash_table_contains(headers, name))
            g_hash_table_insert(headers, name, g_strstrip(g_strdup(colon + 1)));
        else
            g_free(name);
    }
    g_strfreev(lines);
    if (!local_address(source))
        goto done;
    usn = g_hash_table_lookup(headers, "usn");
    event->udn = usn ? (strstr(usn, "::") ? g_strndup(usn, strstr(usn, "::") - usn) : g_strdup(usn)) : NULL;
    if (!event->udn || !*event->udn || strlen(event->udn) > 200)
        goto done;
    nts = g_hash_table_lookup(headers, "nts");
    if (nts && !g_ascii_strcasecmp(nts, "ssdp:byebye")) {
        event->gone = ok = TRUE;
        goto done;
    }
    target = g_hash_table_lookup(headers, notify ? "nt" : "st");
    if (!target || g_ascii_strcasecmp(target, "upnp:rootdevice"))
        goto done;
    location = g_hash_table_lookup(headers, "location");
    if (!location)
        location = "";
    if (strlen(location) > 1024)
        goto done;
    for (const unsigned char *p = (const unsigned char *)location; *p; p++)
        if (*p <= ' ' || *p > '~')
            goto done;
    /* The description must come from the device that announced it. */
    if (!split_url(location, &url))
        goto done;
    ok = !strcmp(url.scheme, "http") && !strcmp(url.host, source);
    free_url(&url);
    if (!ok)
        goto done;
    event->location = g_strdup(location);
    event->lifetime = 1800;
    if (!max_age)
        max_age = g_regex_new("max-age\\s*=\\s*(\\d{1,9})", G_REGEX_CASELESS, 0, NULL);
    cache = g_hash_table_lookup(headers, "cache-control");
    if (cache && g_regex_match(max_age, cache, 0, &match)) {
        char *digits = g_match_info_fetch(match, 1);
        event->lifetime = CLAMP((int)g_ascii_strtoll(digits, NULL, 10), 60, 86400);
        g_free(digits);
    }
    if (match)
        g_match_info_free(match);
done:
    g_hash_table_unref(headers);
    if (!ok)
        free_event(event);
    return ok;
}

/* ---- device descriptions ---------------------------------------------------- */

typedef struct {
    GPtrArray *stack;
    GHashTable *found; /* friendlyName, deviceType, presentationURL */
} Description;

static void element_start(GMarkupParseContext *context, const char *name, const char **names, const char **values,
                          gpointer data, GError **error)
{
    Description *d = data;
    const char *colon = strrchr(name, ':');

    g_ptr_array_add(d->stack, g_strdup(colon ? colon + 1 : name));
    if (d->stack->len > 32)
        g_set_error_literal(error, G_MARKUP_ERROR, G_MARKUP_ERROR_PARSE, "too deep");
}

static void element_end(GMarkupParseContext *context, const char *name, gpointer data, GError **error)
{
    Description *d = data;
    g_ptr_array_set_size(d->stack, d->stack->len - 1);
}

static void element_text(GMarkupParseContext *context, const char *text, gsize length, gpointer data,
                         GError **error)
{
    Description *d = data;
    const char *field;
    GString *value;

    if (d->stack->len != 3 || strcmp(d->stack->pdata[0], "root") || strcmp(d->stack->pdata[1], "device"))
        return;
    field = d->stack->pdata[2];
    if (strcmp(field, "friendlyName") && strcmp(field, "deviceType") && strcmp(field, "presentationURL"))
        return;
    value = g_hash_table_lookup(d->found, field);
    if (!value) {
        value = g_string_new(NULL);
        g_hash_table_insert(d->found, g_strdup(field), value);
    }
    g_string_append_len(value, text, length);
    if (g_utf8_strlen(value->str, -1) > 1024)
        g_string_truncate(value, g_utf8_offset_to_pointer(value->str, 1024) - value->str);
}

static void element_passthrough(GMarkupParseContext *context, const char *text, gsize length, gpointer data,
                                GError **error)
{
    /* A document with a DTD is refused: no entities. */
    if (length >= 9 && !g_ascii_strncasecmp(text, "<!DOCTYPE", 9))
        g_set_error_literal(error, G_MARKUP_ERROR, G_MARKUP_ERROR_PARSE, "DTD");
}

static void free_string(gpointer data)
{
    g_string_free(data, TRUE);
}

/* The root device's friendlyName, deviceType and presentationURL of a UPnP
 * device description (stripped), or NULL. */
static GHashTable *parse_description(const char *data, gsize size)
{
    static const GMarkupParser parser = {element_start, element_end, element_text, element_passthrough, NULL};
    Description d = {g_ptr_array_new_with_free_func(g_free),
                     g_hash_table_new_full(g_str_hash, g_str_equal, g_free, free_string)};
    char *text = NULL, *encoding = NULL;
    GMarkupParseContext *context;
    GHashTable *result = NULL;
    gboolean ok;

    if (size >= 2 && (((guchar)data[0] == 0xff && (guchar)data[1] == 0xfe) ||
                      ((guchar)data[0] == 0xfe && (guchar)data[1] == 0xff))) {
        text = g_convert(data, size, "UTF-8", "UTF-16", NULL, NULL, NULL);
    } else {
        /* The encoding of the XML declaration, as expat takes it. */
        if (size > 5 && !strncmp(data, "<?xml", 5)) {
            const char *end = g_strstr_len(data, MIN(size, 200), "?>"), *at;
            if (end && (at = g_strstr_len(data, end - data, "encoding"))) {
                at += 8;
                while (at < end && (*at == ' ' || *at == '=' || *at == '\t'))
                    at++;
                if (at < end && (*at == '"' || *at == '\'')) {
                    const char *close = memchr(at + 1, *at, end - at - 1);
                    if (close)
                        encoding = g_strndup(at + 1, close - at - 1);
                }
            }
        }
        if (!encoding || !g_ascii_strcasecmp(encoding, "utf-8") || !g_ascii_strcasecmp(encoding, "us-ascii"))
            text = g_utf8_validate(data, size, NULL) ? g_strndup(data, size) : NULL;
        else
            text = g_convert(data, size, "UTF-8", encoding, NULL, NULL, NULL);
        g_free(encoding);
    }
    if (!text || strlen(text) == 0) {
        g_free(text);
        g_ptr_array_unref(d.stack);
        g_hash_table_unref(d.found);
        return NULL;
    }
    context = g_markup_parse_context_new(&parser, 0, &d, NULL);
    ok = g_markup_parse_context_parse(context, text, -1, NULL) && g_markup_parse_context_end_parse(context, NULL);
    g_markup_parse_context_free(context);
    g_free(text);
    if (ok && (g_hash_table_contains(d.found, "friendlyName") || g_hash_table_contains(d.found, "deviceType"))) {
        GHashTableIter iter;
        gpointer key, value;
        result = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
        g_hash_table_iter_init(&iter, d.found);
        while (g_hash_table_iter_next(&iter, &key, &value))
            g_hash_table_insert(result, g_strdup(key), g_strstrip(g_strdup(((GString *)value)->str)));
    }
    g_ptr_array_unref(d.stack);
    g_hash_table_unref(d.found);
    return result;
}

/* ---- fetching a description -------------------------------------------------- */

static gboolean wait_for(int fd, short events, gint64 deadline)
{
    struct pollfd p = {.fd = fd, .events = events};
    gint64 left = (deadline - g_get_monotonic_time()) / 1000;

    return left > 0 && poll(&p, 1, MIN(left, 5000)) == 1;
}

/* The body of an HTTP response, chunked or not; NULL for any status but 2xx. */
static GBytes *http_body(GByteArray *response)
{
    const char *data = (const char *)response->data, *end;
    char *head, **lines;
    gboolean chunked = FALSE, ok;
    gsize start;

    end = g_strstr_len(data, response->len, "\r\n\r\n");
    if (!end)
        return NULL;
    head = g_strndup(data, end - data);
    lines = g_strsplit(head, "\r\n", -1);
    g_free(head);
    ok = g_str_has_prefix(lines[0], "HTTP/1.") && strlen(lines[0]) >= 12 && lines[0][8] == ' ' &&
         lines[0][9] == '2';
    for (char **line = lines + 1; *line; line++) {
        char *colon = strchr(*line, ':');
        if (colon && colon - *line == 17 && !g_ascii_strncasecmp(*line, "transfer-encoding", 17))
            chunked = strstr(colon, "chunked") != NULL;
    }
    g_strfreev(lines);
    if (!ok)
        return NULL;
    start = end + 4 - data;
    if (!chunked)
        return g_bytes_new(data + start, response->len - start);
    {
        GByteArray *body = g_byte_array_new();
        gsize at = start;
        for (;;) {
            char *line_end = g_strstr_len(data + at, response->len - at, "\r\n"), *after;
            guint64 length;
            if (!line_end) {
                g_byte_array_unref(body);
                return NULL;
            }
            length = g_ascii_strtoull(data + at, &after, 16);
            if (after == data + at || length > (guint64)(response->len - (gsize)(line_end + 2 - data))) {
                g_byte_array_unref(body);
                return NULL;
            }
            at = line_end + 2 - data;
            if (length == 0)
                return g_byte_array_free_to_bytes(body);
            g_byte_array_append(body, (const guint8 *)data + at, length);
            at += length + 2;
            if (at > response->len) {
                g_byte_array_unref(body);
                return NULL;
            }
        }
    }
}

/* The device description at LOCATION (http, an address): no proxy, no redirect,
 * bounded in size (MAX_DESCRIPTION) and time (10 s), or NULL with *WHY. */
static GBytes *fetch(const char *location, const char **why)
{
    Url url;
    struct sockaddr_in address = {.sin_family = AF_INET};
    gint64 deadline = g_get_monotonic_time() + 10 * G_USEC_PER_SEC;
    GByteArray *response;
    GBytes *body;
    char *request;
    int fd, error = 0;
    socklen_t size = sizeof error;
    ssize_t got;
    char chunk[16384];

    *why = "not an address";
    if (!split_url(location, &url))
        return NULL;
    address.sin_port = htons(url.port >= 0 ? url.port : 80);
    if (inet_pton(AF_INET, url.host, &address.sin_addr) != 1) {
        free_url(&url);
        return NULL;
    }
    *why = "cannot connect, or timed out";
    fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0 || (connect(fd, (struct sockaddr *)&address, sizeof address) < 0 &&
                   (errno != EINPROGRESS || !wait_for(fd, POLLOUT, deadline) ||
                    getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &size) < 0 || error))) {
        if (fd >= 0)
            close(fd);
        free_url(&url);
        return NULL;
    }
    request = g_strdup_printf("GET %s HTTP/1.1\r\nHost: %s%s%.0d\r\nUser-Agent: win4wine\r\nAccept-Encoding: "
                              "identity\r\nConnection: close\r\n\r\n",
                              *url.path == '/' ? url.path : "/", url.host, url.port >= 0 ? ":" : "",
                              url.port >= 0 ? url.port : 0);
    free_url(&url);
    if (!wait_for(fd, POLLOUT, deadline) || write(fd, request, strlen(request)) != (ssize_t)strlen(request)) {
        g_free(request);
        close(fd);
        return NULL;
    }
    g_free(request);
    response = g_byte_array_new();
    for (;;) {
        if (!wait_for(fd, POLLIN, deadline)) {
            *why = "timed out";
            g_byte_array_unref(response);
            close(fd);
            return NULL;
        }
        got = read(fd, chunk, sizeof chunk);
        if (got < 0 && errno == EAGAIN)
            continue;
        if (got <= 0)
            break;
        g_byte_array_append(response, (guint8 *)chunk, got);
        if (response->len > MAX_DESCRIPTION + 16384) {
            *why = "device description too large";
            g_byte_array_unref(response);
            close(fd);
            return NULL;
        }
    }
    close(fd);
    *why = "not a description (HTTP status, or a broken answer)";
    body = http_body(response);
    g_byte_array_unref(response);
    if (body && g_bytes_get_size(body) > MAX_DESCRIPTION) {
        g_bytes_unref(body);
        *why = "device description too large";
        return NULL;
    }
    return body;
}

/* ---- JSON for network-shortcuts ---------------------------------------------- */

static void json_string(GString *out, const char *text)
{
    char *valid = g_utf8_make_valid(text, -1);

    g_string_append_c(out, '"');
    for (const unsigned char *p = (const unsigned char *)valid; *p; p++) {
        if (*p == '"' || *p == '\\')
            g_string_append_printf(out, "\\%c", *p);
        else if (*p < 0x20 || *p == 0x7f)
            g_string_append_printf(out, "\\u%04x", *p);
        else
            g_string_append_c(out, *p);
    }
    g_string_append_c(out, '"');
    g_free(valid);
}

/* ---- the services seen -------------------------------------------------------- */

typedef struct {
    char *json;      /* the service, as network-shortcuts gets it */
    double deadline; /* < 0: none */
} Service;

static double grace = 60;
static GHashTable *services; /* key: Service */

static double now_s(void)
{
    return g_get_monotonic_time() / (double)G_USEC_PER_SEC;
}

static void free_service(gpointer data)
{
    Service *s = data;
    g_free(s->json);
    g_free(s);
}

/* Whether that changed what is known. */
static gboolean registry_add(const char *key, const char *json, double now, double lifetime)
{
    Service *old = g_hash_table_lookup(services, key), *s;
    gboolean changed;

    if (!old && g_hash_table_size(services) >= MAX_SERVICES)
        return FALSE;
    changed = !old || strcmp(old->json, json);
    s = g_new(Service, 1);
    s->json = g_strdup(json);
    s->deadline = lifetime < 0 ? -1 : now + lifetime + grace;
    g_hash_table_replace(services, g_strdup(key), s);
    return changed;
}

static void registry_refresh(const char *key, double now, double lifetime)
{
    Service *s = g_hash_table_lookup(services, key);
    if (s)
        s->deadline = now + lifetime + grace;
}

/* Gone, but kept for the grace period in case it comes back at once. */
static void registry_remove(const char *key, double now)
{
    Service *s = g_hash_table_lookup(services, key);
    if (s && (s->deadline < 0 || s->deadline > now + grace))
        s->deadline = now + grace;
}

/* Drop what has been gone long enough; its keys. */
static GPtrArray *registry_expire(double now)
{
    GPtrArray *gone = g_ptr_array_new_with_free_func(g_free);
    GHashTableIter iter;
    gpointer key, value;

    g_hash_table_iter_init(&iter, services);
    while (g_hash_table_iter_next(&iter, &key, &value))
        if (((Service *)value)->deadline >= 0 && ((Service *)value)->deadline <= now)
            g_ptr_array_add(gone, g_strdup(key));
    for (guint i = 0; i < gone->len; i++)
        g_hash_table_remove(services, gone->pdata[i]);
    return gone;
}

static double registry_deadline(void)
{
    GHashTableIter iter;
    gpointer value;
    double first = -1;

    g_hash_table_iter_init(&iter, services);
    while (g_hash_table_iter_next(&iter, NULL, &value)) {
        double until = ((Service *)value)->deadline;
        if (until >= 0 && (first < 0 || until < first))
            first = until;
    }
    return first;
}

/* ---- writing the shortcuts ---------------------------------------------------- */

static char **writer;            /* network-shortcuts and the arguments for it */
static GMainLoop *loop;
static guint write_timer, expiry_timer;
static gint64 changed_since;     /* 0: nothing waits */
static GPid writing;             /* the running write, or 0 */
static gboolean write_again;     /* a change came while it ran */

static void schedule_expiry(void);

/* The last --remove: the session's end signals the whole process group, maybe
 * after it has started, and it is short. */
static void ignore_the_end(gpointer data)
{
    signal(SIGTERM, SIG_IGN);
    signal(SIGHUP, SIG_IGN);
    signal(SIGINT, SIG_IGN);
}

/* Run the writer with MODE ("--remove", "--write") and INPUT; its exit status,
 * or -1 when it did not start. With PID_OUT it is not waited for. */
static int run_writer(const char *mode, const char *input, GPid *pid_out, gboolean last)
{
    GPtrArray *argv = g_ptr_array_new();
    GError *error = NULL;
    GPid pid;
    int in = -1, status;

    for (char **a = writer; *a; a++)
        g_ptr_array_add(argv, *a);
    g_ptr_array_add(argv, (char *)mode);
    g_ptr_array_add(argv, NULL);
    if (!g_spawn_async_with_pipes(NULL, (char **)argv->pdata, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD,
                                  last ? ignore_the_end : NULL, NULL, &pid, input ? &in : NULL, NULL, NULL,
                                  &error)) {
        fprintf(stderr, "network-places: %s\n", error->message);
        g_error_free(error);
        g_ptr_array_free(argv, TRUE);
        return -1;
    }
    g_ptr_array_free(argv, TRUE);
    if (input) {
        gsize length = strlen(input), done = 0;
        while (done < length) {
            ssize_t n = write(in, input + done, length - done);
            if (n < 0 && errno == EINTR)
                continue;
            if (n <= 0)
                break;
            done += n;
        }
        close(in);
    }
    if (pid_out) {
        *pid_out = pid;
        return 0;
    }
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
        ;
    g_spawn_close_pid(pid);
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

static gboolean on_write(gpointer data);

static void on_written(GPid pid, gint status, gpointer data)
{
    GError *error = NULL;

    g_spawn_close_pid(pid);
    writing = 0;
    if (!g_spawn_check_wait_status(status, &error)) {
        fprintf(stderr, "network-places: network-shortcuts --write: %s\n", error->message);
        g_error_free(error);
    }
    if (write_again) {
        write_again = FALSE;
        write_timer = g_timeout_add(0, on_write, NULL);
    }
}

static int compare_keys(gconstpointer a, gconstpointer b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* The table's keys, as g_hash_table_get_keys_as_ptr_array (GLib 2.76's; Debian 12 has 2.74). */
static GPtrArray *keys_of(GHashTable *table)
{
    GPtrArray *keys = g_ptr_array_sized_new(g_hash_table_size(table));
    GHashTableIter it;
    gpointer key;
    g_hash_table_iter_init(&it, table);
    while (g_hash_table_iter_next(&it, &key, NULL))
        g_ptr_array_add(keys, key);
    return keys;
}

static gboolean on_write(gpointer data)
{
    GPtrArray *keys = keys_of(services);
    GString *input = g_string_new(NULL);

    write_timer = 0;
    changed_since = 0;
    if (writing) {
        write_again = TRUE;
        g_ptr_array_unref(keys);
        g_string_free(input, TRUE);
        return G_SOURCE_REMOVE;
    }
    g_ptr_array_sort(keys, compare_keys);
    for (guint i = 0; i < keys->len; i++) {
        g_string_append(input, ((Service *)g_hash_table_lookup(services, keys->pdata[i]))->json);
        g_string_append_c(input, '\n');
    }
    g_ptr_array_unref(keys);
    if (run_writer("--write", input->str, &writing, FALSE) == 0)
        g_child_watch_add(writing, on_written, NULL);
    else
        writing = 0;
    g_string_free(input, TRUE);
    return G_SOURCE_REMOVE;
}

/* Write the shortcuts once the changes have settled. */
static void changed(void)
{
    gint64 now = g_get_monotonic_time();
    gint64 delay;

    if (!changed_since)
        changed_since = now;
    if (write_timer)
        g_source_remove(write_timer);
    delay = MAX(0, MIN(SETTLE_MS, (changed_since + LONGEST_WAIT_US - now) / 1000));
    write_timer = g_timeout_add(delay, on_write, NULL);
    schedule_expiry();
}

/* ---- UPnP ------------------------------------------------------------------------ */

typedef struct {
    char *location;
    int lifetime;
} Announced;

static GHashTable *upnp;   /* UDN: Announced */
static GHashTable *failed; /* location: until (a double, boxed) — asked again later */
static GAsyncQueue *fetches;
static guint fetches_waiting;
static GArray *own;        /* (index, address) of the interfaces, as guint32 pairs */
static int listener = -1, searcher = -1, netlink = -1;
static guint listen_watch, address_timer;
static gboolean ssdp = TRUE;

typedef struct {
    char *udn, *location, *ip;
    GHashTable *description; /* NULL: it failed */
} Fetch;

static void free_announced(gpointer data)
{
    Announced *a = data;
    g_free(a->location);
    g_free(a);
}

static gboolean on_expire(gpointer data)
{
    GPtrArray *gone = registry_expire(now_s());

    expiry_timer = 0;
    if (gone->len) {
        for (guint i = 0; i < gone->len; i++)
            if (g_str_has_prefix(gone->pdata[i], "upnp\t"))
                g_hash_table_remove(upnp, (char *)gone->pdata[i] + 5); /* fetched again when it returns */
        changed();
    } else {
        schedule_expiry();
    }
    g_ptr_array_unref(gone);
    return G_SOURCE_REMOVE;
}

static void schedule_expiry(void)
{
    double deadline = registry_deadline();

    if (expiry_timer)
        g_source_remove(expiry_timer);
    expiry_timer = 0;
    if (deadline >= 0)
        expiry_timer = g_timeout_add((guint)(MAX(0, deadline - now_s()) * 1000) + 100, on_expire, NULL);
}

static GArray *interfaces(void)
{
    GArray *found = g_array_new(FALSE, FALSE, sizeof(guint32) * 2);
    struct ifaddrs *list, *entry;

    if (getifaddrs(&list) < 0)
        return found;
    for (entry = list; entry; entry = entry->ifa_next) {
        char text[INET_ADDRSTRLEN];
        guint32 pair[2];
        if (!entry->ifa_addr || entry->ifa_addr->sa_family != AF_INET || !(entry->ifa_flags & IFF_UP))
            continue;
        inet_ntop(AF_INET, &((struct sockaddr_in *)entry->ifa_addr)->sin_addr, text, sizeof text);
        if (!local_address(text))
            continue;
        pair[0] = if_nametoindex(entry->ifa_name);
        pair[1] = ((struct sockaddr_in *)entry->ifa_addr)->sin_addr.s_addr;
        if (pair[0]) {
            gboolean seen = FALSE;
            for (guint i = 0; i < found->len; i++)
                seen |= !memcmp(&g_array_index(found, guint32, i * 2), pair, sizeof pair);
            if (!seen)
                g_array_append_vals(found, pair, 1);
        }
    }
    freeifaddrs(list);
    return found;
}

static gboolean same_interfaces(GArray *a, GArray *b)
{
    if (a->len != b->len)
        return FALSE;
    for (guint i = 0; i < a->len; i++) {
        gboolean found = FALSE;
        for (guint j = 0; j < b->len; j++)
            found |= !memcmp(&g_array_index(a, guint32, i * 2), &g_array_index(b, guint32, j * 2), 8);
        if (!found)
            return FALSE;
    }
    return TRUE;
}

static gboolean is_own(const char *ip)
{
    struct in_addr address;

    if (inet_pton(AF_INET, ip, &address) != 1)
        return FALSE;
    for (guint i = 0; own && i < own->len; i++)
        if (g_array_index(own, guint32, i * 2 + 1) == address.s_addr)
            return TRUE;
    return FALSE;
}

static void ssdp_message(const char *data, gsize size, const char *ip);

static gboolean on_receive(int fd, GIOCondition condition, gpointer data)
{
    for (int i = 0; i < 100; i++) {
        char buffer[4096], ip[INET_ADDRSTRLEN];
        struct sockaddr_in from;
        socklen_t length = sizeof from;
        ssize_t got = recvfrom(fd, buffer, sizeof buffer, MSG_DONTWAIT, (struct sockaddr *)&from, &length);
        if (got < 0)
            break;
        inet_ntop(AF_INET, &from.sin_addr, ip, sizeof ip);
        if (!is_own(ip))
            ssdp_message(buffer, got, ip);
    }
    return G_SOURCE_CONTINUE;
}

/* Listen for announcements on every interface there is now. */
static void join(void)
{
    struct sockaddr_in address = {.sin_family = AF_INET, .sin_port = htons(SSDP_PORT)};
    int one = 1;

    if (own)
        g_array_unref(own);
    own = interfaces();
    if (listener >= 0) {
        g_source_remove(listen_watch);
        close(listener);
        listener = -1;
    }
    listener = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    inet_pton(AF_INET, SSDP_GROUP, &address.sin_addr);
    if (listener < 0 || setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one) < 0 ||
        bind(listener, (struct sockaddr *)&address, sizeof address) < 0) {
        fprintf(stderr, "network-places: no SSDP announcements: %s\n", g_strerror(errno));
        if (listener >= 0)
            close(listener);
        listener = -1;
        return;
    }
    for (guint i = 0; i < own->len; i++) {
        struct ip_mreqn group = {.imr_ifindex = g_array_index(own, guint32, i * 2)};
        inet_pton(AF_INET, SSDP_GROUP, &group.imr_multiaddr);
        if (setsockopt(listener, IPPROTO_IP, IP_ADD_MEMBERSHIP, &group, sizeof group) < 0)
            fprintf(stderr, "network-places: no multicast on interface %d %s\n", group.imr_ifindex,
                    g_strerror(errno));
    }
    listen_watch = g_unix_fd_add(listener, G_IO_IN, on_receive, NULL);
}

static gboolean search_once(gpointer data)
{
    static const char message[] = "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\n"
                                  "MX: 3\r\nST: upnp:rootdevice\r\n\r\n";
    struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(SSDP_PORT)};

    inet_pton(AF_INET, SSDP_GROUP, &to.sin_addr);
    for (guint i = 0; own && i < own->len; i++) {
        struct ip_mreqn interface = {.imr_ifindex = g_array_index(own, guint32, i * 2)};
        if (setsockopt(searcher, IPPROTO_IP, IP_MULTICAST_IF, &interface, sizeof interface) == 0)
            sendto(searcher, message, sizeof message - 1, 0, (struct sockaddr *)&to, sizeof to);
        /* else: the interface went away */
    }
    return G_SOURCE_REMOVE;
}

static void search(void)
{
    search_once(NULL);
    g_timeout_add_seconds(2, search_once, NULL); /* UDP: once more, in case it was lost */
}

static gboolean on_search_interval(gpointer data)
{
    search();
    return G_SOURCE_CONTINUE;
}

static void ssdp_message(const char *data, gsize size, const char *ip)
{
    SsdpEvent event;
    Announced *old, *now_announced;
    double now = now_s(), *until;
    char *key;

    if (!ssdp_event(data, size, ip, &event))
        return;
    key = g_strconcat("upnp\t", event.udn, NULL);
    if (event.gone) {
        if (g_hash_table_remove(upnp, event.udn)) {
            registry_remove(key, now);
            schedule_expiry();
        }
        goto done;
    }
    old = g_hash_table_lookup(upnp, event.udn);
    if (!old && g_hash_table_size(upnp) >= MAX_UPNP)
        goto done;
    until = g_hash_table_lookup(failed, event.location);
    if (old && !strcmp(old->location, event.location) && (!until || now >= *until)) {
        if (g_hash_table_contains(services, key)) {
            old->lifetime = event.lifetime;
            registry_refresh(key, now, event.lifetime);
            schedule_expiry();
            goto done;
        }
        if (!until)
            goto done; /* being fetched */
    }
    now_announced = g_new(Announced, 1);
    now_announced->location = g_strdup(event.location);
    now_announced->lifetime = event.lifetime;
    g_hash_table_replace(upnp, g_strdup(event.udn), now_announced);
    if (until && now < *until)
        goto done;
    g_hash_table_remove(failed, event.location);
    if (fetches_waiting >= MAX_UPNP) {
        g_hash_table_remove(upnp, event.udn); /* at its next announcement */
    } else {
        Fetch *f = g_new0(Fetch, 1);
        f->udn = g_strdup(event.udn);
        f->location = g_strdup(event.location);
        f->ip = g_strdup(ip);
        g_atomic_int_inc(&fetches_waiting);
        g_async_queue_push(fetches, f);
    }
done:
    g_free(key);
    free_event(&event);
}

static void free_fetch(Fetch *f)
{
    g_free(f->udn);
    g_free(f->location);
    g_free(f->ip);
    if (f->description)
        g_hash_table_unref(f->description);
    g_free(f);
}

static gboolean on_fetched(gpointer data)
{
    Fetch *f = data;
    Announced *a = g_hash_table_lookup(upnp, f->udn);
    double now = now_s();

    if (!a || strcmp(a->location, f->location)) {
        free_fetch(f); /* gone or moved meanwhile */
        return G_SOURCE_REMOVE;
    }
    if (!f->description) {
        double *until = g_new(double, 1);
        if (g_hash_table_size(failed) >= MAX_UPNP)
            g_hash_table_remove_all(failed);
        *until = now + SEARCH_INTERVAL;
        g_hash_table_replace(failed, g_strdup(f->location), until);
    } else {
        static const char *const fields[] = {"deviceType", "friendlyName", "presentationURL"};
        GString *json = g_string_new("{\"source\": \"upnp\", \"location\": ");
        char *key = g_strconcat("upnp\t", f->udn, NULL);
        gboolean first = TRUE;

        json_string(json, f->location);
        g_string_append(json, ", \"ip\": ");
        json_string(json, f->ip);
        g_string_append(json, ", \"description\": {");
        for (gsize i = 0; i < G_N_ELEMENTS(fields); i++) {
            const char *value = g_hash_table_lookup(f->description, fields[i]);
            if (!value)
                continue;
            g_string_append_printf(json, "%s\"%s\": ", first ? "" : ", ", fields[i]);
            json_string(json, value);
            first = FALSE;
        }
        g_string_append(json, "}}");
        if (registry_add(key, json->str, now, a->lifetime))
            changed();
        g_free(key);
        g_string_free(json, TRUE);
    }
    free_fetch(f);
    return G_SOURCE_REMOVE;
}

/* In a thread of its own: a slow device holds up no other event. */
static gpointer fetcher(gpointer data)
{
    for (;;) {
        Fetch *f = g_async_queue_pop(fetches);
        const char *why = NULL;
        GBytes *body = fetch(f->location, &why);

        g_atomic_int_dec_and_test(&fetches_waiting);
        if (body) {
            gsize size;
            const char *bytes = g_bytes_get_data(body, &size);
            f->description = parse_description(bytes, size);
            if (!f->description)
                why = "not a device description";
            g_bytes_unref(body);
        }
        if (!f->description)
            fprintf(stderr, "network-places: %s %s\n", f->location, why);
        g_idle_add(on_fetched, f);
    }
    return NULL;
}

static gboolean on_addresses_changed(gpointer data)
{
    GArray *now_own = interfaces();
    double now = now_s();

    address_timer = 0;
    if (!same_interfaces(now_own, own)) {
        /* Another network, perhaps: what does not answer again goes. */
        GHashTableIter iter;
        gpointer key;
        g_hash_table_iter_init(&iter, upnp);
        while (g_hash_table_iter_next(&iter, &key, NULL)) {
            char *service = g_strconcat("upnp\t", (char *)key, NULL);
            registry_remove(service, now);
            g_free(service);
        }
        g_hash_table_remove_all(upnp);
        g_hash_table_remove_all(failed);
        join();
        search();
        schedule_expiry();
    }
    g_array_unref(now_own);
    return G_SOURCE_REMOVE;
}

static gboolean on_netlink(int fd, GIOCondition condition, gpointer data)
{
    char buffer[65536];

    while (recv(fd, buffer, sizeof buffer, MSG_DONTWAIT) > 0)
        ; /* an overrun: the addresses are read anew anyway */
    if (!address_timer)
        address_timer = g_timeout_add_seconds(2, on_addresses_changed, NULL);
    return G_SOURCE_CONTINUE;
}

static void start_ssdp(void)
{
    struct sockaddr_nl groups = {.nl_family = AF_NETLINK, .nl_groups = RTMGRP_IPV4_IFADDR};
    int ttl = 2;

    searcher = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (searcher >= 0) {
        setsockopt(searcher, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof ttl);
        g_unix_fd_add(searcher, G_IO_IN, on_receive, NULL);
    }
    netlink = socket(AF_NETLINK, SOCK_RAW | SOCK_NONBLOCK | SOCK_CLOEXEC, NETLINK_ROUTE);
    if (netlink >= 0 && bind(netlink, (struct sockaddr *)&groups, sizeof groups) == 0)
        g_unix_fd_add(netlink, G_IO_IN, on_netlink, NULL);
    join();
    search();
    g_timeout_add_seconds(SEARCH_INTERVAL, on_search_interval, NULL);
}

/* ---- mDNS, through Avahi's D-Bus API --------------------------------------------- */

static GDBusConnection *bus;
static GHashTable *browsers;  /* object paths */
static GHashTable *resolving; /* keys */

static void avahi_call(const char *path, const char *interface, const char *method, GVariant *arguments,
                       GAsyncReadyCallback done, gpointer data)
{
    char *full = g_strconcat("org.freedesktop.Avahi.", interface, NULL);
    g_dbus_connection_call(bus, AVAHI, path, full, method, arguments, NULL, G_DBUS_CALL_FLAGS_NONE, 10000, NULL,
                           done, data);
    g_free(full);
}

static void on_prepared(GObject *source, GAsyncResult *result, gpointer data)
{
    char *kind_of = data, *path;
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, &error);

    if (!reply) {
        fprintf(stderr, "network-places: no browser for %s %s\n", kind_of, error->message);
        g_error_free(error);
        g_free(kind_of);
        return;
    }
    g_variant_get(reply, "(o)", &path);
    /* Prepared first and started now, so that no signal is missed. */
    g_hash_table_add(browsers, g_strdup(path));
    avahi_call(path, "ServiceBrowser", "Start", NULL, NULL, NULL);
    g_free(path);
    g_variant_unref(reply);
    g_free(kind_of);
}

static void on_avahi(GDBusConnection *connection, const char *name, const char *owner, gpointer data)
{
    for (gsize i = 0; i < G_N_ELEMENTS(SERVICE_TYPES); i++) /* any interface, IPv4 */
        avahi_call("/", "Server2", "ServiceBrowserPrepare", g_variant_new("(iissu)", -1, 0, SERVICE_TYPES[i], "", 0),
                   on_prepared, g_strdup(SERVICE_TYPES[i]));
}

static void on_avahi_gone(GDBusConnection *connection, const char *name, gpointer data)
{
    GHashTableIter iter;
    gpointer key;
    double now = now_s();

    g_hash_table_remove_all(browsers);
    g_hash_table_remove_all(resolving);
    g_hash_table_iter_init(&iter, services);
    while (g_hash_table_iter_next(&iter, &key, NULL))
        if (g_str_has_prefix(key, "mdns\t"))
            registry_remove(key, now);
    schedule_expiry();
}

typedef struct {
    char *key, *kind_of;
} Resolving;

static void on_resolved(GObject *source, GAsyncResult *result, gpointer data)
{
    Resolving *r = data;
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, &error);
    const char *name, *host, *ip;
    guint16 port;
    GVariantIter *txt;
    GVariant *item;
    GString *json;

    if (!g_hash_table_remove(resolving, r->key)) { /* removed meanwhile */
        if (reply)
            g_variant_unref(reply);
        g_clear_error(&error);
        goto done;
    }
    if (!reply) {
        fprintf(stderr, "network-places: not resolved: %s %s\n", r->kind_of, error->message);
        g_error_free(error);
        goto done;
    }
    g_variant_get(reply, "(ii&s&s&s&si&sqaayu)", NULL, NULL, &name, NULL, NULL, &host, NULL, &ip, &port, &txt, NULL);
    json = g_string_new("{\"source\": \"mdns\", \"kind_of\": ");
    json_string(json, r->kind_of);
    g_string_append(json, ", \"name\": ");
    json_string(json, name);
    g_string_append(json, ", \"host\": ");
    json_string(json, host);
    g_string_append(json, ", \"ip\": ");
    json_string(json, ip);
    g_string_append_printf(json, ", \"port\": %u, \"txt\": [", port);
    for (int n = 0; (item = g_variant_iter_next_value(txt)); n++) {
        gsize size;
        const char *bytes = g_variant_get_fixed_array(item, &size, 1);
        char *text = g_strndup(bytes, size); /* a NUL ends it, as no TXT string needs one */
        g_string_append(json, n ? ", " : "");
        json_string(json, text);
        g_free(text);
        g_variant_unref(item);
    }
    g_variant_iter_free(txt);
    g_string_append(json, "]}");
    /* An address that cannot be a local device's is left to network-shortcuts to refuse. */
    if (registry_add(r->key, json->str, now_s(), -1))
        changed();
    else
        schedule_expiry(); /* back within the grace period */
    g_string_free(json, TRUE);
    g_variant_unref(reply);
done:
    g_free(r->key);
    g_free(r->kind_of);
    g_free(r);
}

static void on_browser(GDBusConnection *connection, const char *sender, const char *path, const char *interface,
                       const char *signal_name, GVariant *parameters, gpointer data)
{
    gint32 index, protocol;
    const char *name, *kind_of, *domain;
    guint32 flags;
    char *key;
    Resolving *r;

    if (!g_hash_table_contains(browsers, path) || (strcmp(signal_name, "ItemNew") && strcmp(signal_name, "ItemRemove")) ||
        !g_variant_is_of_type(parameters, G_VARIANT_TYPE("(iisssu)")))
        return;
    g_variant_get(parameters, "(ii&s&s&su)", &index, &protocol, &name, &kind_of, &domain, &flags);
    key = g_strdup_printf("mdns\t%d\t%d\t%s\t%s\t%s", index, protocol, name, kind_of, domain);
    if (!strcmp(signal_name, "ItemRemove")) {
        g_hash_table_remove(resolving, key);
        registry_remove(key, now_s());
        schedule_expiry();
        g_free(key);
        return;
    }
    if ((flags & (8 | 16)) || g_hash_table_size(resolving) >= MAX_SERVICES) { /* LOCAL, OUR_OWN: this machine */
        g_free(key);
        return;
    }
    g_hash_table_add(resolving, g_strdup(key));
    r = g_new(Resolving, 1);
    r->key = key;
    r->kind_of = g_strdup(kind_of);
    avahi_call("/", "Server", "ResolveService", g_variant_new("(iisssiu)", index, protocol, name, kind_of, domain, 0, 0),
               on_resolved, r);
}

static void start_avahi(void)
{
    GError *error = NULL;

    browsers = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    resolving = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, &error);
    if (!bus) {
        fprintf(stderr, "network-places: no system bus, so no mDNS: %s\n", error->message);
        g_error_free(error);
        return;
    }
    g_dbus_connection_signal_subscribe(bus, AVAHI, "org.freedesktop.Avahi.ServiceBrowser", NULL, NULL, NULL,
                                       G_DBUS_SIGNAL_FLAGS_NONE, on_browser, NULL, NULL);
    g_bus_watch_name_on_connection(bus, AVAHI, G_BUS_NAME_WATCHER_FLAGS_NONE, on_avahi, on_avahi_gone, NULL, NULL);
}

/* ---- the program ----------------------------------------------------------------- */

static gboolean on_signal(gpointer data)
{
    g_main_loop_quit(loop);
    return G_SOURCE_CONTINUE;
}

static int check_ssdp(const char *source)
{
    GByteArray *data = g_byte_array_new();
    guint8 chunk[4096];
    ssize_t got;
    SsdpEvent event;

    while ((got = read(STDIN_FILENO, chunk, sizeof chunk)) > 0)
        g_byte_array_append(data, chunk, got);
    if (!ssdp_event((char *)data->data, data->len, source, &event))
        printf("none\n");
    else if (event.gone)
        printf("gone\t%s\n", event.udn);
    else
        printf("alive\t%s\t%s\t%d\n", event.udn, event.location, event.lifetime);
    return 0;
}

static int check_fetch(const char *location)
{
    const char *why = NULL;
    GBytes *body = fetch(location, &why);
    GHashTable *found;
    GList *keys;
    gsize size;
    const char *data;

    if (!body) {
        printf("failed: %s\n", why);
        return 0;
    }
    data = g_bytes_get_data(body, &size);
    found = parse_description(data, size);
    if (!found) {
        printf("none\n");
        return 0;
    }
    keys = g_list_sort(g_hash_table_get_keys(found), (GCompareFunc)strcmp);
    for (GList *l = keys; l; l = l->next)
        printf("%s=%s\n", (char *)l->data, (char *)g_hash_table_lookup(found, l->data));
    g_list_free(keys);
    return 0;
}

static int check_description(void)
{
    GByteArray *data = g_byte_array_new();
    guint8 chunk[4096];
    ssize_t got;
    GHashTable *found;
    GList *keys;

    while ((got = read(STDIN_FILENO, chunk, sizeof chunk)) > 0)
        g_byte_array_append(data, chunk, got);
    found = parse_description((char *)data->data, data->len);
    if (!found) {
        printf("none\n");
        return 0;
    }
    keys = g_list_sort(g_hash_table_get_keys(found), (GCompareFunc)strcmp);
    for (GList *l = keys; l; l = l->next)
        printf("%s=%s\n", (char *)l->data, (char *)g_hash_table_lookup(found, l->data));
    g_list_free(keys);
    return 0;
}

int main(int argc, char **argv)
{
    char *wine = NULL, *options_text = NULL, *writer_text = NULL, *ssdp_source = NULL, *fetch_location = NULL;
    gboolean no_ssdp = FALSE, description = FALSE;
    GOptionEntry entries[] = {
        {"wine", 0, 0, G_OPTION_ARG_FILENAME, &wine, "the Wine to write the shortcuts with", "WINE"},
        {"options", 0, 0, G_OPTION_ARG_STRING, &options_text, "session.json's \"network_places\" object", "JSON"},
        {"writer", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &writer_text, NULL, NULL},
        {"no-ssdp", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_NONE, &no_ssdp, NULL, NULL},
        {"check-ssdp", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &ssdp_source, NULL, NULL},
        {"check-description", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_NONE, &description, NULL, NULL},
        {"check-fetch", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &fetch_location, NULL, NULL},
        {NULL}};
    GOptionContext *context = g_option_context_new("PREFIX");
    GError *error = NULL;
    GPtrArray *command = g_ptr_array_new();
    char *iexplore;
    int status;

    g_option_context_add_main_entries(context, entries, NULL);
    if (!g_option_context_parse(context, &argc, &argv, &error)) {
        fprintf(stderr, "network-places: %s\n", error->message);
        return 2;
    }
    if (ssdp_source)
        return check_ssdp(ssdp_source);
    if (description)
        return check_description();
    if (fetch_location)
        return check_fetch(fetch_location);
    if (argc != 2 || !wine) {
        fprintf(stderr, "usage: network-places PREFIX --wine WINE [--options JSON]\n");
        return 2;
    }
    setvbuf(stderr, NULL, _IOLBF, 0);
    if (writer_text) {
        char **words;
        if (!g_shell_parse_argv(writer_text, NULL, &words, &error)) {
            fprintf(stderr, "network-places: --writer: %s\n", error->message);
            return 2;
        }
        for (char **w = words; *w; w++)
            g_ptr_array_add(command, *w);
        g_free(words);
    } else {
        /* network-shortcuts, from .local/bridge where this program is. */
        char *self = g_file_read_link("/proc/self/exe", NULL), *bridge = g_path_get_dirname(self ? self : ".");
        g_ptr_array_add(command, g_build_filename(bridge, "network-shortcuts", NULL));
        g_free(bridge);
        g_free(self);
    }
    g_ptr_array_add(command, g_strdup(argv[1]));
    g_ptr_array_add(command, g_strdup("--wine"));
    g_ptr_array_add(command, g_strdup(wine));
    if (options_text) {
        static const char pattern[] = "\"grace\"\\s*:\\s*([0-9]+(\\.[0-9]*)?)";
        GRegex *regex = g_regex_new(pattern, 0, 0, NULL);
        GMatchInfo *match;
        g_ptr_array_add(command, g_strdup("--options"));
        g_ptr_array_add(command, g_strdup(options_text));
        if (g_regex_match(regex, options_text, 0, &match)) {
            char *value = g_match_info_fetch(match, 1);
            grace = g_ascii_strtod(value, NULL);
            g_free(value);
        }
        g_match_info_free(match);
        g_regex_unref(regex);
    }
    g_ptr_array_add(command, NULL);
    writer = (char **)g_ptr_array_free(command, FALSE);
    signal(SIGPIPE, SIG_IGN);

    /* None stays from a crash or another network; this also checks the prefix and the options. */
    status = run_writer("--remove", NULL, NULL, FALSE);
    if (status)
        return status < 0 ? 1 : status;
    iexplore = g_build_filename(argv[1], "drive_c/xp/bin/iexplore.exe", NULL);
    /* the shells of Windows 2000 and before: network-shortcuts places what it needs */
    static const char *const markers[] = {"win2k-shell.json", "nt4-shell.json", "winme-shell.json", "win98-shell.json",
                                          "win95-shell.json"};
    for (size_t i = 0; i < G_N_ELEMENTS(markers) && !g_file_test(iexplore, G_FILE_TEST_IS_REGULAR); i++) {
        g_free(iexplore);
        iexplore = g_build_filename(argv[1], markers[i], NULL);
    }
    if (!g_file_test(iexplore, G_FILE_TEST_IS_REGULAR)) {
        fprintf(stderr, "XP Explorer's additions are missing (w4w extras)\n");
        return 1;
    }
    g_free(iexplore);

    services = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, free_service);
    upnp = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, free_announced);
    failed = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    fetches = g_async_queue_new();
    g_thread_new("fetcher", fetcher, NULL);
    loop = g_main_loop_new(NULL, FALSE);
    g_unix_signal_add(SIGTERM, on_signal, NULL);
    g_unix_signal_add(SIGINT, on_signal, NULL);
    g_unix_signal_add(SIGHUP, on_signal, NULL);
    ssdp = !no_ssdp;
    if (ssdp)
        start_ssdp();
    start_avahi();
    g_main_loop_run(loop);
    if (writing) {
        int ignored;
        kill(writing, SIGTERM);
        waitpid(writing, &ignored, 0);
    }
    run_writer("--remove", NULL, NULL, TRUE);
    return 0;
}
