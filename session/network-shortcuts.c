/* Show what is on the local network in XP's My Network Places.
 *
 *   network-shortcuts PREFIX [--wine WINE] [--options JSON] --write | --remove
 *
 * .local/bridge/network-places (session/network-places.c) runs it: that program
 * stays for the session, follows mDNS/DNS-SD through Avahi and UPnP through SSDP,
 * and on a change runs this one with --write and the services on its input, one
 * JSON object a line:
 *
 *   {"source": "mdns", "kind_of", "name", "host", "ip", "port", "txt": [...]}
 *   {"source": "upnp", "location", "ip", "description": {"friendlyName", ...}}
 *
 * It keeps one shortcut per device and service in the user's Network Shortcuts
 * folder: web pages, printers, SSH, computers with shares, and computers that
 * announce nothing else. A web page opens in the Linux browser (XP Explorer's
 * iexplore.exe stand-in), SSH opens a terminal, a computer with SMB shares opens
 * as \\HOST in XP's folder window, and what cannot be opened shows XP's "not
 * accessible" message. The computers with shares are also listed in
 * C:\xp\network-places\computers.txt, where the network provider
 * (xp-explorer/helpers/linuxnp.c) takes the workgroup's computers from.
 *
 * Names and addresses come from the network and are not trusted: only private and
 * link-local addresses count, file names are cleaned, URLs are rebuilt from the
 * announced address (http and https only, percent encoded), and SSH gets that
 * address and never the announced name. The rules are those of the Python
 * version it replaces (Python's unicodedata, ipaddress and urllib.parse), so
 * that the same announcements give the same shortcuts.
 *
 * Only shortcuts that this program made are changed or removed; their list is
 * kept in C:\xp\network-places\state.json. --remove takes them all out; the
 * watch runs it at its start and its end, so none stay behind from a crash or
 * another network.
 *
 * For tests: --check reads calls of its functions as JSON lines on its input
 * ({"f": NAME, "a": [ARGUMENTS], "lang": LANGUAGE}) and answers each with a JSON
 * line; WIN4WINE_BRIDGE stands for .local/bridge.
 *
 * bridge-wm/build.sh builds it into .local/bridge/network-shortcuts. */
#define _GNU_SOURCE
#include "w4w.h"

#include <errno.h>
#include <gio/gio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* The XP shell's, or the Windows 2000 shell's (its prefix's marker tells,
 * main): there the browser stand-in is a copy beside the other programs. */
static const char *STATE = "drive_c/xp/network-places";
static const char *WINDOWS_STATE = "C:\\xp\\network-places";
static const char *BROWSER = "C:\\xp\\bin\\iexplore.exe";
static bool WIN2K;
#define SHELL32 "C:\\windows\\system32\\shell32.dll"
/* A copy of linux-links.exe under the name whose shell32 is XP's
 * (w4w extras): only XP's makes a shortcut to \\HOST that opens.
 * Windows 2000's prefix has its own shell32 for every program. */
#define WRITER "network-links.exe"
#define MAX_COMPUTERS 200

static const char *const KINDS[] = { "web", "printer", "ssh", "computer" };

/* XP's icons in shell32.dll. */
static int icon_index(const char *icon)
{
    static const struct { const char *name; int index; } icons[] = {
        { "web", 13 }, { "computer", 15 }, { "printer", 16 }, { "router", 18 }, { "ssh", 24 }, { "media", 40 },
    };
    for (size_t i = 0; i < G_N_ELEMENTS(icons); i++)
        if (!strcmp(icons[i].name, icon))
            return icons[i].index;
    return 15;
}

static const char *service_kind(const char *kind_of)
{
    static const char *const types[][2] = {
        { "_http._tcp", "web" }, { "_https._tcp", "web" },
        { "_ipp._tcp", "printer" }, { "_ipps._tcp", "printer" }, { "_printer._tcp", "printer" },
        { "_pdl-datastream._tcp", "printer" },
        { "_ssh._tcp", "ssh" }, { "_sftp-ssh._tcp", "ssh" },
        { "_workstation._tcp", "computer" }, { "_smb._tcp", "computer" },
    };
    for (size_t i = 0; i < G_N_ELEMENTS(types); i++)
        if (!strcmp(types[i][0], kind_of))
            return types[i][1];
    return NULL;
}

/* The shortcuts' names are our words, in the prefix's language (xp-shell.json);
 * XP itself names a UPnP device by its own name, as the computers here are. */
static bool JAPANESE;

static char *word_name(const char *key, const char *name)
{
    if (!strcmp(key, "printer"))
        return JAPANESE ? g_strdup_printf("%s のプリンタ", name) : g_strdup_printf("Printer on %s", name);
    if (!strcmp(key, "web"))
        return JAPANESE ? g_strdup_printf("%s の Web ページ", name) : g_strdup_printf("Web page on %s", name);
    return JAPANESE ? g_strdup_printf("%s の SSH", name) : g_strdup_printf("SSH on %s", name);
}

/* Text as code points ---------------------------------------------------------- */

/* TEXT's code points; lone surrogates (from JSON's \uD800) come through as such. */
static GArray *code_points(const char *text)
{
    GArray *out = g_array_new(FALSE, FALSE, sizeof(gunichar));
    for (const char *p = text; *p;) {
        gunichar c = g_utf8_get_char_validated(p, -1);
        if (c == (gunichar)-1 || c == (gunichar)-2) {
            /* Three bytes of a surrogate, or a byte that is no UTF-8 at all. */
            const unsigned char *u = (const unsigned char *)p;
            if (u[0] == 0xc0 && u[1] == 0x80) {
                /* U+0000 from JSON (w4w.c's json_parse) */
                c = 0;
                p += 2;
            } else if (u[0] == 0xed && (u[1] & 0xe0) == 0xa0 && (u[2] & 0xc0) == 0x80) {
                c = ((u[0] & 0x0f) << 12) | ((u[1] & 0x3f) << 6) | (u[2] & 0x3f);
                p += 3;
            } else {
                c = 0xdc00 + u[0];
                p++;
            }
        } else
            p = g_utf8_next_char(p);
        g_array_append_val(out, c);
    }
    return out;
}

static bool is_surrogate(gunichar c)
{
    return c >= 0xd800 && c < 0xe000;
}

/* Python's str.isspace. */
static bool py_space(gunichar c)
{
    if ((c >= 0x09 && c <= 0x0d) || (c >= 0x1c && c <= 0x20) || c == 0x85)
        return true;
    GUnicodeType t = g_unichar_type(c);
    return t == G_UNICODE_SPACE_SEPARATOR || t == G_UNICODE_LINE_SEPARATOR || t == G_UNICODE_PARAGRAPH_SEPARATOR;
}

/* unicodedata.category(c)[0] == 'C' (control, format, surrogate, private use, unassigned). */
static bool category_c(gunichar c)
{
    if (is_surrogate(c))
        return true;
    GUnicodeType t = g_unichar_type(c);
    return t == G_UNICODE_CONTROL || t == G_UNICODE_FORMAT || t == G_UNICODE_SURROGATE ||
           t == G_UNICODE_PRIVATE_USE || t == G_UNICODE_UNASSIGNED;
}

static bool category_z(gunichar c)
{
    GUnicodeType t = g_unichar_type(c);
    return t == G_UNICODE_SPACE_SEPARATOR || t == G_UNICODE_LINE_SEPARATOR || t == G_UNICODE_PARAGRAPH_SEPARATOR;
}

static char *from_points(const gunichar *points, size_t count)
{
    GString *out = g_string_new(NULL);
    for (size_t i = 0; i < count; i++) {
        if (points[i])
            g_string_append_unichar(out, points[i]);
        else
            g_string_append(out, "\xc0\x80");
    }
    return g_string_free(out, FALSE);
}

/* TEXT in NFC, a lone surrogate or U+0000 kept where it is (Python's unicodedata.normalize). */
static GArray *nfc(GArray *points)
{
    GArray *out = g_array_new(FALSE, FALSE, sizeof(gunichar));
    size_t start = 0;
    for (size_t i = 0; i <= points->len; i++) {
        bool end = i == points->len;
        gunichar c = end ? 0 : g_array_index(points, gunichar, i);
        /* Normalized in runs without lone surrogates and U+0000, which
         * g_utf8_normalize takes as the end of the text. */
        if (!end && !is_surrogate(c) && c)
            continue;
        if (i > start) {
            char *run = from_points(&g_array_index(points, gunichar, start), i - start);
            char *normal = g_utf8_normalize(run, -1, G_NORMALIZE_NFC);
            GArray *again = code_points(normal ? normal : run);
            g_array_append_vals(out, again->data, again->len);
            g_array_free(again, TRUE);
            g_free(normal);
            g_free(run);
        }
        if (!end)
            g_array_append_val(out, c);
        start = i + 1;
    }
    return out;
}

static char *casefold(const char *text)
{
    return g_utf8_casefold(text, -1);
}

static int compare_folded(const char *a, const char *b)
{
    char *x = casefold(a), *y = casefold(b);
    int result = strcmp(x, y);
    g_free(x);
    g_free(y);
    return result;
}

/* What was announced, and what to show of it ------------------------------------ */

/* An announced name as part of a file name, or "" when nothing is left. */
static char *clean_limit(const char *text, size_t limit)
{
    GArray *raw = code_points(text), *points = nfc(raw);
    g_array_free(raw, TRUE);
    /* Control, format (bidirectional overrides) and unassigned characters, and
     * the line and paragraph separators. Then the spaces of runs as one. */
    GArray *kept = g_array_new(FALSE, FALSE, sizeof(gunichar));
    for (guint i = 0; i < points->len; i++) {
        gunichar c = g_array_index(points, gunichar, i);
        if (py_space(c) || (c < 0x80 && strchr("\\/:*?\"<>|", (int)c) && c))
            c = ' ';
        else if (category_c(c))
            continue;
        if (c == ' ' && (!kept->len || g_array_index(kept, gunichar, kept->len - 1) == ' '))
            continue;
        g_array_append_val(kept, c);
    }
    g_array_free(points, TRUE);
    if (kept->len && g_array_index(kept, gunichar, kept->len - 1) == ' ')
        g_array_set_size(kept, kept->len - 1);
    size_t length = MIN(kept->len, limit), start = 0;
    while (start < length && (g_array_index(kept, gunichar, start) == ' ' || g_array_index(kept, gunichar, start) == '.'))
        start++;
    while (length > start &&
           (g_array_index(kept, gunichar, length - 1) == ' ' || g_array_index(kept, gunichar, length - 1) == '.'))
        length--;
    char *result = from_points(&g_array_index(kept, gunichar, start), length - start);
    g_array_free(kept, TRUE);
    /* Names that Windows keeps for devices, also with an extension. */
    GArray *check = code_points(result);
    size_t stem = 0;
    while (stem < check->len && g_array_index(check, gunichar, stem) != '.')
        stem++;
    bool reserved = false;
    if (stem == 3 || stem == 4) {
        char lower[4];
        for (int i = 0; i < 3; i++) {
            gunichar c = g_array_index(check, gunichar, i);
            lower[i] = c < 0x80 ? g_ascii_tolower((char)c) : 0;
        }
        if (stem == 3)
            reserved = !strncmp(lower, "con", 3) || !strncmp(lower, "prn", 3) || !strncmp(lower, "aux", 3) ||
                       !strncmp(lower, "nul", 3);
        else
            reserved = (!strncmp(lower, "com", 3) || !strncmp(lower, "lpt", 3)) &&
                       g_unichar_isdigit(g_array_index(check, gunichar, 3)) &&
                       g_unichar_type(g_array_index(check, gunichar, 3)) == G_UNICODE_DECIMAL_NUMBER;
    }
    g_array_free(check, TRUE);
    if (reserved) {
        char *prefixed = g_strconcat("_", result, NULL);
        g_free(result);
        result = prefixed;
    }
    return result;
}

static char *clean(const char *text)
{
    return clean_limit(text, 60);
}

/* TEXT as an IPv4 address of a device on a local network (private or
 * link-local, as Python's ipaddress), or NULL. */
static char *address(const char *text)
{
    guint32 octets[4];
    const char *p = text;
    for (int i = 0; i < 4; i++) {
        size_t n = 0;
        while (g_ascii_isdigit(p[n]))
            n++;
        if (!n || n > 3 || (n > 1 && p[0] == '0'))
            return NULL;
        octets[i] = (guint32)atoi(p);
        if (octets[i] > 255)
            return NULL;
        p += n;
        if (i < 3 && *p++ != '.')
            return NULL;
    }
    if (*p)
        return NULL;
    guint32 ip = octets[0] << 24 | octets[1] << 16 | octets[2] << 8 | octets[3];
    static const struct { guint32 network; int bits; } private[] = {
        { 0x00000000, 8 }, { 0x0a000000, 8 }, { 0x7f000000, 8 }, { 0xa9fe0000, 16 }, { 0xac100000, 12 },
        { 0xc0000000, 24 }, { 0xc00000aa, 31 }, { 0xc0000200, 24 }, { 0xc0a80000, 16 }, { 0xc6120000, 15 },
        { 0xc6336400, 24 }, { 0xcb007100, 24 }, { 0xf0000000, 4 }, { 0xffffffff, 32 },
    };
    bool is_private = false;
    for (size_t i = 0; i < G_N_ELEMENTS(private); i++) {
        guint32 mask = private[i].bits ? 0xffffffffu << (32 - private[i].bits) : 0;
        is_private |= (ip & mask) == private[i].network;
    }
    if (ip == 0xc0000009 || ip == 0xc000000a)
        is_private = false;
    if (!is_private || (ip >> 24) == 127 || ip == 0 || ip == 0xffffffff)
        return NULL;
    return g_strdup_printf("%u.%u.%u.%u", octets[0], octets[1], octets[2], octets[3]);
}

/* PATH percent encoded as Python's urllib.parse.quote with the safe characters
 * of make_url, its first 1024 code points. */
static char *quote_path(const char *path)
{
    static const char safe[] = "/?#[]@!$&'()*+,;=:%-._~";
    GArray *points = code_points(path);
    GString *out = g_string_new(NULL);
    for (guint i = 0; i < MIN(points->len, 1024u); i++) {
        gunichar c = g_array_index(points, gunichar, i);
        if (c < 0x80 && (g_ascii_isalnum((char)c) || (c && strchr(safe, (int)c))))
            g_string_append_c(out, (char)c);
        else if (is_surrogate(c))
            g_string_append_c(out, '?');    /* errors='replace' */
        else {
            char bytes[8];
            int n = g_unichar_to_utf8(c, bytes);
            for (int k = 0; k < n; k++)
                g_string_append_printf(out, "%%%02X", (unsigned char)bytes[k]);
        }
    }
    g_array_free(points, TRUE);
    return g_string_free(out, FALSE);
}

/* An http or https URL of IP: no quote, backslash or space gets through. */
static char *make_url(const char *scheme, const char *ip, long port, const char *path)
{
    char *valid = address(ip);
    if ((strcmp(scheme, "http") && strcmp(scheme, "https")) || !valid || port <= 0 || port >= 65536) {
        g_free(valid);
        return g_strdup("");
    }
    g_free(valid);
    long standard = !strcmp(scheme, "http") ? 80 : 443;
    char *netloc = port == standard ? g_strdup(ip) : g_strdup_printf("%s:%ld", ip, port);
    char *quoted = quote_path(path);
    const char *rest = quoted;
    while (*rest == '/')
        rest++;
    char *url = g_strdup_printf("%s://%s/%s", scheme, netloc, rest);
    g_free(quoted);
    g_free(netloc);
    return url;
}

/* URLs as Python's urllib.parse splits and joins them ------------------------------ */

typedef struct {
    char *scheme, *netloc, *path, *params, *query, *fragment;
} Url;

static void url_free(Url *u)
{
    g_free(u->scheme);
    g_free(u->netloc);
    g_free(u->path);
    g_free(u->params);
    g_free(u->query);
    g_free(u->fragment);
}

static bool in_list(const char *scheme, const char *const *list)
{
    for (; *list; list++)
        if (!strcmp(scheme, *list))
            return true;
    return false;
}

static const char *const USES_RELATIVE[] = { "", "ftp", "http", "gopher", "nntp", "imap", "wais", "file", "https",
                                             "shttp", "mms", "prospero", "rtsp", "rtsps", "rtspu", "sftp", "svn",
                                             "svn+ssh", "ws", "wss", NULL };
static const char *const USES_NETLOC[] = { "", "ftp", "http", "gopher", "nntp", "telnet", "imap", "wais", "file",
                                           "mms", "https", "shttp", "snews", "prospero", "rtsp", "rtsps", "rtspu",
                                           "rsync", "svn", "svn+ssh", "sftp", "nfs", "git", "git+ssh", "ws", "wss",
                                           "itms-services", NULL };
static const char *const USES_PARAMS[] = { "", "ftp", "hdl", "prospero", "http", "imap", "https", "shttp", "rtsp",
                                           "rtsps", "rtspu", "sip", "sips", "mms", "sftp", "tel", NULL };

/* urllib.parse.urlsplit (with PARAMS: urlparse); false where Python raises ValueError. */
static bool url_split(const char *text, const char *default_scheme, bool params, Url *u)
{
    memset(u, 0, sizeof(*u));
    /* C0 controls and spaces at the start (U+0000 as C0 80, see code_points) */
    while (*text && ((unsigned char)*text <= 0x20 || ((unsigned char)text[0] == 0xc0 && (unsigned char)text[1] == 0x80)))
        text += (unsigned char)*text == 0xc0 ? 2 : 1;
    GString *clean_url = g_string_new(NULL);
    for (const char *p = text; *p; p++)
        if (*p != '\t' && *p != '\r' && *p != '\n')
            g_string_append_c(clean_url, *p);
    char *url = g_string_free(clean_url, FALSE), *rest = url;
    u->scheme = g_strdup(default_scheme);
    char *colon = strchr(url, ':');
    if (colon && colon > url && g_ascii_isalpha(url[0])) {
        bool scheme = true;
        for (char *c = url; c < colon && scheme; c++)
            scheme = g_ascii_isalnum(*c) || *c == '+' || *c == '-' || *c == '.';
        if (scheme) {
            g_free(u->scheme);
            u->scheme = g_ascii_strdown(url, colon - url);
            rest = colon + 1;
        }
    }
    u->netloc = g_strdup("");
    if (!strncmp(rest, "//", 2)) {
        size_t delim = strcspn(rest + 2, "/?#");
        g_free(u->netloc);
        u->netloc = g_strndup(rest + 2, delim);
        rest += 2 + delim;
        bool open = strchr(u->netloc, '['), close = strchr(u->netloc, ']');
        if (open != close) {
            g_free(url);
            return false;
        }
        if (open) {
            char *start = strchr(u->netloc, '[') + 1, *end = strchr(start, ']');
            char *host = end ? g_strndup(start, end - start) : g_strdup(start);
            GInetAddress *ip = g_inet_address_new_from_string(host);
            bool ok = (host[0] == 'v' || host[0] == 'V') ||
                      (ip && g_inet_address_get_family(ip) == G_SOCKET_FAMILY_IPV6);
            if (ip)
                g_object_unref(ip);
            g_free(host);
            if (!ok) {
                g_free(url);
                return false;
            }
        }
    }
    char *path = g_strdup(rest);
    char *hash = strchr(path, '#');
    u->fragment = g_strdup(hash ? hash + 1 : "");
    if (hash)
        *hash = 0;
    char *question = strchr(path, '?');
    u->query = g_strdup(question ? question + 1 : "");
    if (question)
        *question = 0;
    /* A netloc that NFKC turns into one with a separator. */
    bool ascii = true;
    for (const char *c = u->netloc; *c; c++)
        ascii &= (unsigned char)*c < 0x80;
    if (!ascii) {
        GString *n = g_string_new(NULL);
        for (const char *c = u->netloc; *c; c++)
            if (!strchr("@:#?", *c))
                g_string_append_c(n, *c);
        char *normal = g_utf8_normalize(n->str, -1, G_NORMALIZE_ALL_COMPOSE);
        bool bad = normal && strcmp(normal, n->str) && strpbrk(normal, "/?#@:");
        g_free(normal);
        g_string_free(n, TRUE);
        if (bad) {
            g_free(path);
            g_free(url);
            return false;
        }
    }
    u->params = g_strdup("");
    if (params && in_list(u->scheme, USES_PARAMS) && strchr(path, ';')) {
        char *slash = strrchr(path, '/');
        char *semicolon = strchr(slash ? slash : path, ';');
        if (semicolon) {
            g_free(u->params);
            u->params = g_strdup(semicolon + 1);
            *semicolon = 0;
        }
    }
    u->path = path;
    g_free(url);
    return true;
}

/* urllib.parse.urlunparse. */
static char *url_join_parts(const Url *u)
{
    GString *url = g_string_new(u->path);
    if (*u->params)
        g_string_append_printf(url, ";%s", u->params);
    if (*u->netloc) {
        if (url->len && url->str[0] != '/')
            g_string_prepend_c(url, '/');
        g_string_prepend(url, u->netloc);
        g_string_prepend(url, "//");
    } else if (!strncmp(url->str, "//", 2))
        g_string_prepend(url, "//");
    else if (*u->scheme && in_list(u->scheme, USES_NETLOC) && (!url->len || url->str[0] == '/'))
        g_string_prepend(url, "//");
    if (*u->scheme) {
        g_string_prepend_c(url, ':');
        g_string_prepend(url, u->scheme);
    }
    if (*u->query)
        g_string_append_printf(url, "?%s", u->query);
    if (*u->fragment)
        g_string_append_printf(url, "#%s", u->fragment);
    return g_string_free(url, FALSE);
}

/* urllib.parse.urljoin; NULL where Python raises ValueError. */
static char *url_join(const char *base, const char *url)
{
    if (!*base)
        return g_strdup(url);
    if (!*url)
        return g_strdup(base);
    Url b, u;
    if (!url_split(base, "", true, &b))
        return NULL;
    if (!url_split(url, b.scheme, true, &u)) {
        url_free(&b);
        return NULL;
    }
    char *result = NULL;
    if (strcmp(u.scheme, b.scheme) || !in_list(u.scheme, USES_RELATIVE))
        result = g_strdup(url);
    else if (in_list(u.scheme, USES_NETLOC) && *u.netloc)
        result = url_join_parts(&u);
    else {
        if (in_list(u.scheme, USES_NETLOC)) {
            g_free(u.netloc);
            u.netloc = g_strdup(b.netloc);
        }
        if (!*u.path && !*u.params) {
            g_free(u.path);
            g_free(u.params);
            u.path = g_strdup(b.path);
            u.params = g_strdup(b.params);
            if (!*u.query) {
                g_free(u.query);
                u.query = g_strdup(b.query);
            }
            result = url_join_parts(&u);
        } else {
            /* As Python's str.split: "" is [""]. */
            char **base_parts = *b.path ? g_strsplit(b.path, "/", -1) : strv_new("", NULL);
            guint nb = g_strv_length(base_parts);
            if (nb && *base_parts[nb - 1]) {
                g_free(base_parts[nb - 1]);
                base_parts[--nb] = NULL;
            }
            char **path_parts = *u.path ? g_strsplit(u.path, "/", -1) : strv_new("", NULL);
            GPtrArray *segments = g_ptr_array_new();
            if (u.path[0] == '/')
                for (char **p = path_parts; *p; p++)
                    g_ptr_array_add(segments, *p);
            else {
                GPtrArray *all = g_ptr_array_new();
                for (char **p = base_parts; *p; p++)
                    g_ptr_array_add(all, *p);
                for (char **p = path_parts; *p; p++)
                    g_ptr_array_add(all, *p);
                /* The empty segments between the first and the last go. */
                for (guint i = 0; i < all->len; i++)
                    if (i == 0 || i == all->len - 1 || *(char *)all->pdata[i])
                        g_ptr_array_add(segments, all->pdata[i]);
                g_ptr_array_free(all, TRUE);
            }
            GPtrArray *resolved = g_ptr_array_new();
            for (guint i = 0; i < segments->len; i++) {
                const char *seg = segments->pdata[i];
                if (!strcmp(seg, "..")) {
                    if (resolved->len)
                        g_ptr_array_remove_index(resolved, resolved->len - 1);
                } else if (strcmp(seg, "."))
                    g_ptr_array_add(resolved, (char *)seg);
            }
            const char *last = segments->len ? segments->pdata[segments->len - 1] : "";
            if (!strcmp(last, ".") || !strcmp(last, ".."))
                g_ptr_array_add(resolved, "");
            g_ptr_array_add(resolved, NULL);
            char *joined = g_strjoinv("/", (char **)resolved->pdata);
            g_free(u.path);
            u.path = *joined ? joined : (g_free(joined), g_strdup("/"));
            result = url_join_parts(&u);
            g_ptr_array_free(resolved, TRUE);
            g_ptr_array_free(segments, TRUE);
            g_strfreev(path_parts);
            g_strfreev(base_parts);
        }
    }
    url_free(&b);
    url_free(&u);
    return result;
}

/* SplitResult.port: 0 for none, -1 where Python raises ValueError. */
static long url_port(const char *netloc)
{
    const char *at = strrchr(netloc, '@');
    const char *hostinfo = at ? at + 1 : netloc;
    const char *port;
    const char *bracket = strchr(hostinfo, '[');
    if (bracket) {
        const char *close = strchr(bracket, ']');
        const char *after = close ? close + 1 : bracket + strlen(bracket);
        const char *colon = strchr(after, ':');
        port = colon ? colon + 1 : "";
    } else {
        const char *colon = strchr(hostinfo, ':');
        port = colon ? colon + 1 : "";
    }
    if (!*port)
        return 0;
    long value = 0;
    for (const char *c = port; *c; c++) {
        if (!g_ascii_isdigit(*c))
            return -1;
        value = value * 10 + (*c - '0');
        if (value > 65535)
            return -1;
    }
    return value;
}

/* A URL that a device gave (relative to BASE), on the address it came from. */
static char *rebase_url(const char *value, const char *ip, const char *base)
{
    char *joined = base && *base ? url_join(base, value) : g_strdup(value);
    Url parts;
    if (!joined || !url_split(joined, "", false, &parts)) {
        g_free(joined);
        return g_strdup("");
    }
    g_free(joined);
    long port = url_port(parts.netloc);
    char *result;
    if (port < 0)
        result = g_strdup("");
    else {
        if (!port)
            port = !strcmp(parts.scheme, "https") ? 443 : 80;
        GString *path = g_string_new(parts.path);
        if (*parts.query)
            g_string_append_printf(path, "?%s", parts.query);
        if (*parts.fragment)
            g_string_append_printf(path, "#%s", parts.fragment);
        result = make_url(parts.scheme, ip, port, path->str);
        g_string_free(path, TRUE);
    }
    url_free(&parts);
    return result;
}

/* Services and devices ------------------------------------------------------------ */

typedef struct {
    char *source, *kind, *ip, *url, *host, *name, *icon;
    long port;
    bool smb;
} Service;

static void service_free(Service *s)
{
    if (!s)
        return;
    g_free(s->source);
    g_free(s->kind);
    g_free(s->ip);
    g_free(s->url);
    g_free(s->host);
    g_free(s->name);
    g_free(s->icon);
    g_free(s);
}

/* DNS-SD TXT strings: the value of KEY (lower case), the first of it, or NULL. */
static char *txt_value(char **txt, const char *key)
{
    for (char **item = txt; item && *item; item++) {
        const char *eq = strchr(*item, '=');
        if (!eq)
            continue;
        char *name = g_ascii_strdown(*item, eq - *item);
        bool match = !strcmp(name, key);
        g_free(name);
        if (match)
            return g_strdup(eq + 1);
    }
    return NULL;
}

/* A resolved DNS-SD service, or NULL. */
static Service *mdns_service(const char *kind_of, const char *name, const char *host, const char *ip_text, long port,
                             char **txt)
{
    const char *kind = service_kind(kind_of);
    char *ip = address(ip_text);
    if (!kind || !ip) {
        g_free(ip);
        return NULL;
    }
    char *url = g_strdup("");
    if (!strcmp(kind, "web")) {
        char *path = txt_value(txt, "path");
        g_free(url);
        url = make_url(!strcmp(kind_of, "_https._tcp") ? "https" : "http", ip, port, path ? path : "/");
        g_free(path);
        if (!*url) {
            g_free(url);
            g_free(ip);
            return NULL;
        }
    } else if (!strcmp(kind, "printer")) {
        char *admin = txt_value(txt, "adminurl");
        if (admin && *admin) {
            g_free(url);
            url = rebase_url(admin, ip, NULL);
        }
        g_free(admin);
    } else if (!strcmp(kind, "ssh") && (port <= 0 || port >= 65536)) {
        g_free(url);
        g_free(ip);
        return NULL;
    }
    size_t n = strlen(host);
    while (n && host[n - 1] == '.')
        n--;
    if (n >= 6 && !g_ascii_strncasecmp(host + n - 6, ".local", 6))
        n -= 6;
    Service *s = g_new0(Service, 1);
    s->source = g_strdup("mdns");
    s->kind = g_strdup(kind);
    s->ip = ip;
    s->port = port;
    s->url = url;
    s->host = g_strndup(host, n);
    s->name = g_strdup(name);
    s->icon = g_strdup("");
    s->smb = !strcmp(kind_of, "_smb._tcp");
    return s;
}

/* A UPnP device; DESCRIPTION's string values. */
static Service *upnp_service(GHashTable *description, const char *location, const char *ip)
{
    const char *type = g_hash_table_lookup(description, "deviceType");
    const char *after = type ? type : "";
    /* split(':device:')[-1].split(':')[0] */
    for (const char *found; (found = strstr(after, ":device:"));)
        after = found + 8;
    char *device = g_strndup(after, strcspn(after, ":"));
    const char *value = g_hash_table_lookup(description, "presentationURL");
    char *url = value && *value ? rebase_url(value, ip, location) : g_strdup("");
    const char *kind = !strcmp(device, "Printer") || !strcmp(device, "PrinterBasic") ||
                               !strcmp(device, "PrinterEnhanced") ? "printer"
                       : *url ? "web"
                              : "computer";
    const char *icon = !strcmp(device, "InternetGatewayDevice") || !strcmp(device, "WLANAccessPointDevice") ? "router"
                       : g_str_has_prefix(device, "Media")                                                  ? "media"
                                                                                                            : "";
    const char *name = g_hash_table_lookup(description, "friendlyName");
    Service *s = g_new0(Service, 1);
    s->source = g_strdup("upnp");
    s->kind = g_strdup(kind);
    s->ip = g_strdup(ip);
    s->url = url;
    s->host = g_strdup("");
    s->name = g_strdup(name ? name : "");
    s->icon = g_strdup(icon);
    g_free(device);
    return s;
}

/* The services grouped into devices: those that share an address or a host name.
 * Each device is a GPtrArray of Service (not owned). */
static GPtrArray *devices(GPtrArray *services)
{
    GPtrArray *tokens = g_ptr_array_new(), *members = g_ptr_array_new();
    for (guint i = 0; i < services->len; i++) {
        Service *s = services->pdata[i];
        GHashTable *mine = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
        g_hash_table_add(mine, g_strconcat("ip\x01", s->ip, NULL));
        char *lower = g_utf8_strdown(s->host, -1);
        if (*s->host && strcmp(lower, "localhost"))
            g_hash_table_add(mine, g_strconcat("host\x01", lower, NULL));
        g_free(lower);
        GPtrArray *group = g_ptr_array_new();
        g_ptr_array_add(group, s);
        for (guint g = 0; g < tokens->len;) {
            GHashTable *theirs = tokens->pdata[g];
            bool shared = false;
            GHashTableIter it;
            gpointer key;
            g_hash_table_iter_init(&it, theirs);
            while (!shared && g_hash_table_iter_next(&it, &key, NULL))
                shared = g_hash_table_contains(mine, key);
            if (!shared) {
                g++;
                continue;
            }
            g_hash_table_iter_init(&it, theirs);
            while (g_hash_table_iter_next(&it, &key, NULL))
                if (!g_hash_table_contains(mine, key))
                    g_hash_table_add(mine, g_strdup(key));
            GPtrArray *old = members->pdata[g], *merged = g_ptr_array_new();
            for (guint k = 0; k < old->len; k++)
                g_ptr_array_add(merged, old->pdata[k]);
            for (guint k = 0; k < group->len; k++)
                g_ptr_array_add(merged, group->pdata[k]);
            g_ptr_array_free(group, TRUE);
            group = merged;
            g_ptr_array_free(old, TRUE);
            g_hash_table_destroy(theirs);
            g_ptr_array_remove_index(tokens, g);
            g_ptr_array_remove_index(members, g);
        }
        g_ptr_array_add(tokens, mine);
        g_ptr_array_add(members, group);
    }
    for (guint g = 0; g < tokens->len; g++)
        g_hash_table_destroy(tokens->pdata[g]);
    g_ptr_array_free(tokens, TRUE);
    return members;
}

static void devices_free(GPtrArray *found)
{
    for (guint i = 0; i < found->len; i++)
        g_ptr_array_free(found->pdata[i], TRUE);
    g_ptr_array_free(found, TRUE);
}

static gint compare_casefold(gconstpointer a, gconstpointer b)
{
    return compare_folded(*(char *const *)a, *(char *const *)b);
}

/* The UPnP name, else the host name, else the service's name, else the address. */
static char *device_name(GPtrArray *members)
{
    for (int round = 0; round < 4; round++) {
        GPtrArray *usable = g_ptr_array_new_with_free_func(g_free);
        for (guint i = 0; i < members->len; i++) {
            Service *s = members->pdata[i];
            const char *text = round == 0 ? (!strcmp(s->source, "upnp") ? s->name : NULL)
                               : round == 1 ? s->host
                               : round == 2 ? s->name
                                            : s->ip;
            if (!text)
                continue;
            char *name = clean(text);
            if (*name)
                g_ptr_array_add(usable, name);
            else
                g_free(name);
        }
        g_ptr_array_sort(usable, compare_casefold);
        if (usable->len) {
            char *name = g_strdup(usable->pdata[0]);
            g_ptr_array_free(usable, TRUE);
            return name;
        }
        g_ptr_array_free(usable, TRUE);
    }
    return g_strdup("Unknown device");
}

/* The arguments of linux-launch.exe's "not accessible" message about NAME. */
static char **unreachable(const char *name)
{
    GArray *points = code_points(name);
    GString *out = g_string_new(NULL);
    bool run = false;
    for (guint i = 0; i < points->len; i++) {
        gunichar c = g_array_index(points, gunichar, i);
        if (c < 0x80 && (g_ascii_isalnum((char)c) || c == '.' || c == '_' || c == '-')) {
            g_string_append_c(out, g_ascii_toupper((char)c));
            run = false;
        } else if (!run) {
            g_string_append_c(out, '-');
            run = true;
        }
    }
    g_array_free(points, TRUE);
    char *start = out->str;
    while (*start == '-' || *start == '.')
        start++;
    size_t n = strlen(start);
    while (n && (start[n - 1] == '-' || start[n - 1] == '.'))
        n--;
    char *upper = n ? g_strndup(start, n) : g_strdup("COMPUTER");
    g_string_free(out, TRUE);
    char **args = strv_new("--unreachable", upper, NULL);
    g_free(upper);
    return args;
}

static gint compare_offers(gconstpointer a, gconstpointer b)
{
    const Service *x = *(Service *const *)a, *y = *(Service *const *)b;
    if (!*x->host != !*y->host)
        return !*x->host - !*y->host;
    int c = compare_folded(x->host, y->host);
    return c ? c : strcmp(x->ip, y->ip);
}

/* One label of a host name, or several: nothing that ends a line or a path. */
static bool host_label(const char *host)
{
    size_t n = strlen(host);
    if (n < 1 || n > 63)
        return false;
    for (size_t i = 0; i < n; i++) {
        char c = host[i];
        bool edge = i == 0 || i == n - 1;
        if (!(g_ascii_isalnum(c) || c == '_' || (!edge && (c == '.' || c == '-'))))
            return false;
    }
    return true;
}

/* The name of \\name of a device that offers SMB shares, and the comment, or
 * false: its host name where that can be part of one, else its address; and the
 * name it gave its service where that says more. */
static bool shared_computer(GPtrArray *members, char **name, char **comment)
{
    GPtrArray *offers = g_ptr_array_new();
    for (guint i = 0; i < members->len; i++)
        if (((Service *)members->pdata[i])->smb)
            g_ptr_array_add(offers, members->pdata[i]);
    if (!offers->len) {
        g_ptr_array_free(offers, TRUE);
        return false;
    }
    g_ptr_array_sort(offers, compare_offers);
    Service *s = offers->pdata[0];
    g_ptr_array_free(offers, TRUE);
    *name = g_strdup(!compare_folded(s->host, "localhost") || !host_label(s->host) ? s->ip : s->host);
    char *given = clean(s->name);
    if (!compare_folded(given, *name)) {
        g_free(given);
        given = g_strdup("");
    }
    *comment = given;
    return true;
}

typedef struct {
    char *name, *comment;
} Computer;

static gint compare_computers(gconstpointer a, gconstpointer b)
{
    const Computer *x = *(Computer *const *)a, *y = *(Computer *const *)b;
    int c = compare_folded(x->name, y->name);
    if (c)
        return c;
    c = strcmp(x->name, y->name);
    return c ? c : strcmp(x->comment, y->comment);
}

static void computer_free(Computer *c)
{
    g_free(c->name);
    g_free(c->comment);
    g_free(c);
}

/* The computers with shares, one per name. */
static GPtrArray *computers(GPtrArray *services)
{
    GPtrArray *found = devices(services), *all = g_ptr_array_new_with_free_func((GDestroyNotify)computer_free);
    for (guint i = 0; i < found->len; i++) {
        Computer *c = g_new0(Computer, 1);
        if (shared_computer(found->pdata[i], &c->name, &c->comment))
            g_ptr_array_add(all, c);
        else
            g_free(c);
    }
    devices_free(found);
    g_ptr_array_sort(all, compare_computers);
    GPtrArray *result = g_ptr_array_new_with_free_func((GDestroyNotify)computer_free);
    GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    for (guint i = 0; i < all->len && result->len < MAX_COMPUTERS; i++) {
        Computer *c = all->pdata[i];
        char *key = casefold(c->name);
        if (g_hash_table_contains(seen, key)) {
            g_free(key);
            continue;
        }
        g_hash_table_add(seen, key);
        Computer *copy = g_new0(Computer, 1);
        copy->name = g_strdup(c->name);
        copy->comment = g_strdup(c->comment);
        g_ptr_array_add(result, copy);
    }
    g_hash_table_destroy(seen);
    g_ptr_array_free(all, TRUE);
    return result;
}

/* Shortcuts ------------------------------------------------------------------------ */

typedef struct {
    char *name, *kind, *target, *arguments, *description;
    int icon;
} Entry;

static void entry_free(Entry *e)
{
    g_free(e->name);
    g_free(e->kind);
    g_free(e->target);
    g_free(e->arguments);
    g_free(e->description);
    g_free(e);
}

/* ARGS as one Windows command line (Python's subprocess.list2cmdline). */
static char *list2cmdline(char **args)
{
    GString *out = g_string_new(NULL);
    for (char **a = args; *a; a++) {
        if (a != args)
            g_string_append_c(out, ' ');
        bool needquote = strchr(*a, ' ') || strchr(*a, '\t') || !**a;
        if (needquote)
            g_string_append_c(out, '"');
        size_t backslashes = 0;
        for (const char *c = *a; *c; c++) {
            if (*c == '\\')
                backslashes++;
            else if (*c == '"') {
                for (size_t i = 0; i < backslashes * 2; i++)
                    g_string_append_c(out, '\\');
                backslashes = 0;
                g_string_append(out, "\\\"");
            } else {
                for (; backslashes; backslashes--)
                    g_string_append_c(out, '\\');
                g_string_append_c(out, *c);
            }
        }
        for (size_t i = 0; i < backslashes * (needquote ? 2 : 1); i++)
            g_string_append_c(out, '\\');
        if (needquote)
            g_string_append_c(out, '"');
    }
    return g_string_free(out, FALSE);
}

static void add_entry(GPtrArray *result, const char *device, const char *title, const char *kind, const char *icon,
                      const char *url, char **command, const char *description)
{
    Entry *e = g_new0(Entry, 1);
    e->name = g_strdup(title);
    e->kind = g_strdup(kind);
    e->icon = icon_index(icon);
    e->target = url && *url ? g_strdup(BROWSER) : g_strconcat(WINDOWS_STATE, "\\linux-launch.exe", NULL);
    if (url && *url)
        e->arguments = g_strdup(url);
    else if (command)
        e->arguments = list2cmdline(command);
    else {
        char **args = unreachable(device);
        e->arguments = list2cmdline(args);
        g_strfreev(args);
    }
    e->description = g_strdup(description && *description ? description : url ? url : "");
    g_ptr_array_add(result, e);
}

static gint compare_url_ip_port(gconstpointer a, gconstpointer b)
{
    const Service *x = *(Service *const *)a, *y = *(Service *const *)b;
    int c = strcmp(x->url, y->url);
    if (c)
        return c;
    c = strcmp(x->ip, y->ip);
    return c ? c : (x->port > y->port) - (x->port < y->port);
}

static gint compare_url_ip(gconstpointer a, gconstpointer b)
{
    const Service *x = *(Service *const *)a, *y = *(Service *const *)b;
    int c = strcmp(x->url, y->url);
    return c ? c : strcmp(x->ip, y->ip);
}

/* The services of MEMBERS of KIND, sorted by URL, address and port. */
static GPtrArray *of_kind(GPtrArray *members, const char *kind)
{
    GPtrArray *found = g_ptr_array_new();
    for (guint i = 0; i < members->len; i++)
        if (!strcmp(((Service *)members->pdata[i])->kind, kind))
            g_ptr_array_add(found, members->pdata[i]);
    g_ptr_array_sort(found, compare_url_ip_port);
    return found;
}

typedef struct {
    char *scheme, *path, *query, *url;
    long port;
} Page;

static void page_free(Page *p)
{
    g_free(p->scheme);
    g_free(p->path);
    g_free(p->query);
    g_free(p->url);
    g_free(p);
}

/* The order of the pages' keys (scheme, port, path, query), the standard ports first. */
static int compare_page_keys(const Page *x, const Page *y)
{
    int c = strcmp(x->scheme, y->scheme);
    if (c)
        return c;
    if (x->port != y->port)
        return x->port < y->port ? -1 : 1;
    c = strcmp(x->path, y->path);
    return c ? c : strcmp(x->query, y->query);
}

static gint compare_pages(gconstpointer a, gconstpointer b)
{
    const Page *x = *(Page *const *)a, *y = *(Page *const *)b;
    bool xs = x->port == 80 || x->port == 443, ys = y->port == 80 || y->port == 443;
    if (xs != ys)
        return xs ? -1 : 1;
    return compare_page_keys(x, y);
}

static Page *find_page(GPtrArray *pages, const char *scheme, long port, const char *path, const char *query)
{
    for (guint i = 0; i < pages->len; i++) {
        Page *p = pages->pdata[i];
        if (!strcmp(p->scheme, scheme) && p->port == port && !strcmp(p->path, path) && !strcmp(p->query, query))
            return p;
    }
    return NULL;
}

static gint compare_ssh_ports(gconstpointer a, gconstpointer b)
{
    long x = GPOINTER_TO_INT(*(gpointer const *)a), y = GPOINTER_TO_INT(*(gpointer const *)b);
    if ((x != 22) != (y != 22))
        return x != 22 ? 1 : -1;
    return (x > y) - (x < y);
}

/* The shortcuts of one device. */
static GPtrArray *device_entries(GPtrArray *members, const char *terminal)
{
    char *name = device_name(members);
    GPtrArray *result = g_ptr_array_new_with_free_func((GDestroyNotify)entry_free);
    /* One page for each scheme, port and path, whichever address announced it. */
    GPtrArray *pages = g_ptr_array_new_with_free_func((GDestroyNotify)page_free);
    GPtrArray *sorted = g_ptr_array_new();
    for (guint i = 0; i < members->len; i++)
        g_ptr_array_add(sorted, members->pdata[i]);
    g_ptr_array_sort(sorted, compare_url_ip);
    for (guint i = 0; i < sorted->len; i++) {
        Service *s = sorted->pdata[i];
        Url parts;
        if (!*s->url || strcmp(s->kind, "web") || !url_split(s->url, "", false, &parts))
            continue;
        long port = url_port(parts.netloc);
        if (port <= 0)
            port = !strcmp(parts.scheme, "https") ? 443 : 80;
        if (!find_page(pages, parts.scheme, port, parts.path, parts.query)) {
            Page *p = g_new0(Page, 1);
            p->scheme = g_strdup(parts.scheme);
            p->port = port;
            p->path = g_strdup(parts.path);
            p->query = g_strdup(parts.query);
            p->url = g_strdup(s->url);
            g_ptr_array_add(pages, p);
        }
        url_free(&parts);
    }
    g_ptr_array_free(sorted, TRUE);
    /* The same page over https and http: the http one, without a certificate warning. */
    for (guint i = 0; i < pages->len;) {
        Page *p = pages->pdata[i];
        if (!strcmp(p->scheme, "https") && p->port == 443 && find_page(pages, "http", 80, p->path, p->query))
            g_ptr_array_remove_index(pages, i);
        else
            i++;
    }
    GPtrArray *printers = of_kind(members, "printer");
    if (printers->len) {
        const char *url = "";
        for (guint i = 0; i < printers->len && !*url; i++)
            url = ((Service *)printers->pdata[i])->url;
        char *chosen = g_strdup(url);
        if (!*chosen && pages->len) {
            Page *best = pages->pdata[0];
            for (guint i = 1; i < pages->len; i++)
                if (compare_pages(&pages->pdata[i], &best) < 0)
                    best = pages->pdata[i];
            g_free(chosen);
            chosen = g_strdup(best->url);
        }
        for (guint i = 0; i < pages->len;) {
            if (!strcmp(((Page *)pages->pdata[i])->url, chosen))
                g_ptr_array_remove_index(pages, i);
            else
                i++;
        }
        char *title = word_name("printer", name);
        add_entry(result, name, title, "printer", "printer", chosen, NULL,
                  *chosen ? chosen : ((Service *)printers->pdata[0])->ip);
        g_free(title);
        g_free(chosen);
    }
    g_ptr_array_free(printers, TRUE);
    /* The standard ports first, so that they get the name without a port. */
    g_ptr_array_sort(pages, compare_pages);
    for (guint i = 0; i < pages->len; i++) {
        Page *p = pages->pdata[i];
        char *base = word_name("web", name);
        char *title = i ? g_strdup_printf("%s (%ld)", base, p->port) : g_strdup(base);
        add_entry(result, name, title, "web", "web", p->url, NULL, NULL);
        g_free(title);
        g_free(base);
    }
    g_ptr_array_free(pages, TRUE);
    if (terminal) {
        GPtrArray *ssh = of_kind(members, "ssh"), *ports = g_ptr_array_new();
        GHashTable *ips = g_hash_table_new(g_direct_hash, g_direct_equal);
        for (guint i = 0; i < ssh->len; i++) {
            Service *s = ssh->pdata[i];
            gpointer key = GINT_TO_POINTER((int)s->port);
            if (!g_hash_table_contains(ips, key)) {
                g_hash_table_insert(ips, key, s->ip);
                g_ptr_array_add(ports, key);
            }
        }
        g_ptr_array_sort(ports, compare_ssh_ports);
        for (guint i = 0; i < ports->len; i++) {
            long port = GPOINTER_TO_INT(ports->pdata[i]);
            const char *ip = g_hash_table_lookup(ips, ports->pdata[i]);
            /* The address, never the announced name, and after "--": a name such
             * as -oProxyCommand=... would be an option that runs a command. */
            char *script = g_strdup_printf("ssh \"$@\" || { echo; echo \"%s\"; read -r _; }",
                                           JAPANESE ? "Enter キーを押すと、このウィンドウを閉じます。"
                                                    : "Press Enter to close this window.");
            char *title = word_name("ssh", name), *number = g_strdup_printf("%ld", port);
            char **command = strv_new(terminal, "-T", title, "-e", "sh", "-c", script, "ssh", "-p", number, "--", ip,
                                      NULL);
            char *label = i ? g_strdup_printf("%s (%ld)", title, port) : g_strdup(title);
            char *description = port == 22 ? g_strdup(ip)
                                           : JAPANESE ? g_strdup_printf("%s ポート %ld", ip, port)
                                                      : g_strdup_printf("%s port %ld", ip, port);
            add_entry(result, name, label, "ssh", "ssh", NULL, command, description);
            g_free(description);
            g_free(label);
            g_strfreev(command);
            g_free(number);
            g_free(title);
            g_free(script);
        }
        g_hash_table_destroy(ips);
        g_ptr_array_free(ports, TRUE);
        g_ptr_array_free(ssh, TRUE);
    }
    char *shared = NULL, *comment = NULL;
    bool has_shares = shared_computer(members, &shared, &comment);
    if (has_shares || !result->len) {
        const char *icon = "computer";
        for (guint i = 0; i < members->len; i++)
            if (*((Service *)members->pdata[i])->icon) {
                icon = ((Service *)members->pdata[i])->icon;
                break;
            }
        const char *lowest = ((Service *)members->pdata[0])->ip;
        for (guint i = 1; i < members->len; i++)
            if (strcmp(((Service *)members->pdata[i])->ip, lowest) < 0)
                lowest = ((Service *)members->pdata[i])->ip;
        add_entry(result, name, name, "computer", icon, NULL, NULL, lowest);
    }
    if (has_shares) {
        Entry *last = result->pdata[result->len - 1];
        g_free(last->target);
        g_free(last->arguments);
        last->target = g_strconcat("\\\\", shared, NULL);
        last->arguments = g_strdup("");
    }
    g_free(shared);
    g_free(comment);
    g_free(name);
    return result;
}

static int kind_index(const char *kind)
{
    for (size_t i = 0; i < G_N_ELEMENTS(KINDS); i++)
        if (!strcmp(KINDS[i], kind))
            return (int)i;
    return (int)G_N_ELEMENTS(KINDS);
}

static gint compare_entries(gconstpointer a, gconstpointer b)
{
    const Entry *x = *(Entry *const *)a, *y = *(Entry *const *)b;
    int c = kind_index(x->kind) - kind_index(y->kind);
    if (c)
        return c;
    c = compare_folded(x->name, y->name);
    return c ? c : strcmp(x->description, y->description);
}

/* The shortcuts for the services, at most LIMIT: web pages first, bare computers last. */
static GPtrArray *shortcuts(GPtrArray *services, const char *terminal, char **show, long limit)
{
    GPtrArray *found = g_ptr_array_new_with_free_func((GDestroyNotify)entry_free), *all = devices(services);
    for (guint i = 0; i < all->len; i++) {
        GPtrArray *entries = device_entries(all->pdata[i], terminal);
        for (guint k = 0; k < entries->len; k++) {
            Entry *e = entries->pdata[k];
            if (g_strv_contains((const char *const *)show, e->kind)) {
                g_ptr_array_add(found, e);
                entries->pdata[k] = NULL;
            }
        }
        g_ptr_array_set_free_func(entries, (GDestroyNotify)entry_free);
        for (guint k = 0; k < entries->len; k++)
            if (entries->pdata[k])
                entry_free(entries->pdata[k]);
        g_ptr_array_set_free_func(entries, NULL);
        g_ptr_array_free(entries, TRUE);
    }
    devices_free(all);
    g_ptr_array_sort(found, compare_entries);
    if ((long)found->len > limit)
        g_ptr_array_set_size(found, (guint)limit);
    return found;
}

/* The shortcuts in the prefix -------------------------------------------------------- */

typedef struct {
    char *prefix, *wine, *links, *windows_links, *state_dir, *state_file, *computers_file;
} Folder;

/* The Windows 2000 shell's NetHood under drive C:, relative, as its Shell
 * Folders key in the prefix's user.reg has it ("C:\\Documents and
 * Settings\\USER\\NetHood" when the prefix was made). */
static char *win2k_nethood(const char *prefix, const char *user)
{
    char *reg = g_build_filename(prefix, "user.reg", NULL), *text = NULL, *relative = NULL;
    if (g_file_get_contents(reg, &text, NULL, NULL)) {
        const char *at = strstr(text, "\n\"NetHood\"=\"C:\\\\");
        if (at) {
            at += strlen("\n\"NetHood\"=\"C:\\\\");
            GString *out = g_string_new(NULL);
            for (; *at && *at != '"' && *at != '\n'; at++) {
                if (at[0] == '\\' && at[1] == '\\')
                    at++;
                g_string_append_c(out, *at == '\\' ? '/' : *at);
            }
            relative = g_string_free(out, FALSE);
        }
    }
    g_free(text);
    g_free(reg);
    return relative ? relative : g_strdup_printf("Documents and Settings/%s/NetHood", user);
}

static void folder_init(Folder *f, const char *prefix, const char *wine, const char *user)
{
    char *relative = WIN2K ? win2k_nethood(prefix, user)
                           : g_strdup_printf("users/%s/AppData/Roaming/Microsoft/Windows/Network Shortcuts", user);
    f->prefix = g_strdup(prefix);
    f->wine = g_strdup(wine);
    f->links = g_build_filename(prefix, "drive_c", relative, NULL);
    char *backslashed = g_strdup(relative);
    for (char *p = backslashed; *p; p++)
        if (*p == '/')
            *p = '\\';
    f->windows_links = g_strconcat("C:\\", backslashed, NULL);
    f->state_dir = g_build_filename(prefix, STATE, NULL);
    f->state_file = g_build_filename(f->state_dir, "state.json", NULL);
    f->computers_file = g_build_filename(f->state_dir, "computers.txt", NULL);
    g_free(backslashed);
    g_free(relative);
}

/* The shortcuts made here: names in order, and their hashes. */
typedef struct {
    GPtrArray *names;
    GHashTable *hashes;
} Links;

static Links links_new(void)
{
    Links l = { g_ptr_array_new_with_free_func(g_free), g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free) };
    return l;
}

static void links_add(Links *l, const char *name, const char *hash)
{
    if (!g_hash_table_contains(l->hashes, name))
        g_ptr_array_add(l->names, g_strdup(name));
    g_hash_table_replace(l->hashes, g_strdup(name), g_strdup(hash));
}

static void links_free(Links *l)
{
    g_ptr_array_free(l->names, TRUE);
    g_hash_table_destroy(l->hashes);
}

static Links folder_load(const Folder *f)
{
    Links l = links_new();
    Json *state = json_read_file(f->state_file, NULL);
    Json *links = state ? json_get(state, "links") : NULL;
    for (guint i = 0; links && links->type == J_OBJECT && i < links->keys->len; i++) {
        const char *name = links->keys->pdata[i];
        Json *hash = links->items->pdata[i];
        if (!strchr(name, '/') && strcmp(name, ".") && strcmp(name, "..") && g_str_has_suffix(name, ".lnk"))
            links_add(&l, name, hash->type == J_STRING ? hash->string : "");
    }
    json_free(state);
    return l;
}

static void json_quote_utf8(GString *out, const char *text)
{
    g_string_append_c(out, '"');
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        if (*p >= 0x80)
            g_string_append_c(out, *p);
        else {
            char one[2] = { *p, 0 };
            GString *quoted = g_string_new(NULL);
            json_quote(quoted, one);
            g_string_append_len(out, quoted->str + 1, quoted->len - 2);
            g_string_free(quoted, TRUE);
        }
    }
    g_string_append_c(out, '"');
}

/* state.json as json.dumps(..., ensure_ascii=False, indent=1) wrote it. */
static void folder_save(const Folder *f, const Links *l)
{
    g_mkdir_with_parents(f->state_dir, 0777);
    GString *out = g_string_new("{\n \"links\": {");
    for (guint i = 0; i < l->names->len; i++) {
        g_string_append(out, i ? ",\n  " : "\n  ");
        json_quote_utf8(out, l->names->pdata[i]);
        g_string_append(out, ": ");
        json_quote_utf8(out, g_hash_table_lookup(l->hashes, l->names->pdata[i]));
    }
    g_string_append(out, l->names->len ? "\n }\n}\n" : "}\n}\n");
    char *temporary = g_build_filename(f->state_dir, "state.tmp", NULL);
    write_atomic(f->state_file, out->str, temporary);
    g_free(temporary);
    g_string_free(out, TRUE);
}

/* The list of computers with shares, in one piece. */
static void folder_write_computers(const Folder *f, GPtrArray *found)
{
    if (!found || !found->len) {
        unlink(f->computers_file);
        return;
    }
    GString *text = g_string_new(NULL);
    for (guint i = 0; i < found->len; i++) {
        Computer *c = found->pdata[i];
        g_string_append_printf(text, "%s\t%s\n", c->name, c->comment);
    }
    g_mkdir_with_parents(f->state_dir, 0777);
    char *temporary = g_build_filename(f->state_dir, "computers.tmp", NULL);
    write_atomic(f->computers_file, text->str, temporary);
    g_free(temporary);
    g_string_free(text, TRUE);
}

static void unlink_link(const Folder *f, const char *name)
{
    char *path = g_build_filename(f->links, name, NULL);
    unlink(path);
    g_free(path);
}

static int folder_remove_all(const Folder *f)
{
    folder_write_computers(f, NULL);
    Links old = folder_load(f);
    for (guint i = 0; i < old.names->len; i++)
        unlink_link(f, old.names->pdata[i]);
    int count = old.names->len;
    if (count) {
        Links none = links_new();
        folder_save(f, &none);
        links_free(&none);
    }
    links_free(&old);
    return count;
}

static bool same_contents(const char *a, const char *b)
{
    char *x = NULL, *y = NULL;
    gsize nx, ny;
    bool same = g_file_get_contents(a, &x, &nx, NULL) && g_file_get_contents(b, &y, &ny, NULL) && nx == ny &&
                !memcmp(x, y, nx);
    g_free(x);
    g_free(y);
    return same;
}

/* What the shortcuts start, and what writes them (WRITER). */
static void folder_install_programs(const Folder *f)
{
    const char *bridge_env = g_getenv("WIN4WINE_BRIDGE");
    char *bridge = bridge_env && *bridge_env ? g_strdup(bridge_env)
                                             : g_build_filename(checkout_root(), ".local/bridge", NULL);
    g_mkdir_with_parents(f->state_dir, 0777);
    const char *files[][2] = { { "linux-launch.exe", "linux-launch.exe" }, { "linux-links.exe", WRITER },
                               { "iexplore.exe", "iexplore.exe" } };
    for (int i = 0; i < (WIN2K ? 3 : 2); i++) {
        char *source = g_build_filename(bridge, files[i][0], NULL), *target = g_build_filename(f->state_dir, files[i][1], NULL);
        if (!is_file(target) || !same_contents(source, target)) {
            char *data;
            gsize length;
            if (g_file_get_contents(source, &data, &length, NULL)) {
                char *stem = g_strndup(files[i][1], strlen(files[i][1]) - 4);
                char *temporary = g_strdup_printf("%s/%s.tmp", f->state_dir, stem);
                if (g_file_set_contents(temporary, data, length, NULL))
                    rename(temporary, target);
                g_free(temporary);
                g_free(stem);
                g_free(data);
            } else
                fprintf(stderr, "network-places: %s: %s\n", source, g_strerror(errno));
        }
        g_free(source);
        g_free(target);
    }
    g_free(bridge);
}

/* {file name: entry}, without two of a name or one of the user's own; NAMES in order. */
static GPtrArray *folder_named(const Folder *f, GPtrArray *entries, const Links *old)
{
    GHashTable *ours = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    for (guint i = 0; i < old->names->len; i++)
        g_hash_table_add(ours, casefold(old->names->pdata[i]));
    GHashTable *used = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    GDir *dir = g_dir_open(f->links, 0, NULL);
    for (const char *name; dir && (name = g_dir_read_name(dir));) {
        char *folded = casefold(name);
        if (g_hash_table_contains(ours, folded))
            g_free(folded);
        else
            g_hash_table_add(used, folded);
    }
    if (dir)
        g_dir_close(dir);
    GPtrArray *names = g_ptr_array_new_with_free_func(g_free);
    for (guint i = 0; i < entries->len; i++) {
        Entry *e = entries->pdata[i];
        char *name = g_strdup_printf("%s.lnk", e->name);
        for (int number = 2;; number++) {
            char *folded = casefold(name);
            if (!g_hash_table_contains(used, folded)) {
                g_hash_table_add(used, folded);
                break;
            }
            g_free(folded);
            g_free(name);
            name = g_strdup_printf("%s (%d).lnk", e->name, number);
        }
        g_ptr_array_add(names, name);
    }
    g_hash_table_destroy(used);
    g_hash_table_destroy(ours);
    return names;
}

static char *folder_line(const Folder *f, const char *name, const Entry *e)
{
    GArray *points = code_points(e->description);
    GArray *kept = g_array_new(FALSE, FALSE, sizeof(gunichar));
    for (guint i = 0; i < points->len && kept->len < 250; i++) {
        gunichar c = g_array_index(points, gunichar, i);
        if (c == ' ' || !(category_c(c) || category_z(c)))
            g_array_append_val(kept, c);
    }
    char *description = from_points((gunichar *)kept->data, kept->len);
    g_array_free(kept, TRUE);
    g_array_free(points, TRUE);
    char *line = g_strdup_printf("%s\\%s\t%s\t%s\t\t%s|%d\t%s", f->windows_links, name, e->target, e->arguments,
                                 SHELL32, e->icon, description);
    g_free(description);
    return line;
}

typedef struct {
    bool done;
    GBytes *out;
    int status;
} Run;

static void ran(GObject *source, GAsyncResult *result, gpointer data)
{
    Run *r = data;
    g_subprocess_communicate_finish(G_SUBPROCESS(source), result, &r->out, NULL, NULL);
    r->done = true;
}

static gboolean time_out(gpointer cancel)
{
    g_cancellable_cancel(cancel);
    return G_SOURCE_REMOVE;
}

/* Run the writer with INPUT; the names (Windows paths) it wrote. */
static GHashTable *run_writer(const Folder *f, const char *input)
{
    GHashTable *done = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    char **env = g_get_environ();
    env = g_environ_setenv(env, "WINEPREFIX", f->prefix, TRUE);
    /* Saving a link would otherwise ask winemenubuilder to make a Linux menu entry. */
    const char *overrides = g_environ_getenv(env, "WINEDLLOVERRIDES");
    char *value = overrides && *overrides ? g_strconcat(overrides, ";winemenubuilder.exe=d", NULL)
                                          : g_strdup("winemenubuilder.exe=d");
    env = g_environ_setenv(env, "WINEDLLOVERRIDES", value, TRUE);
    g_free(value);
    env = g_environ_unsetenv(env, "WINEARCH");
    char *writer = g_build_filename(f->state_dir, WRITER, NULL);
    GSubprocessLauncher *launcher = g_subprocess_launcher_new(G_SUBPROCESS_FLAGS_STDIN_PIPE |
                                                              G_SUBPROCESS_FLAGS_STDOUT_PIPE |
                                                              G_SUBPROCESS_FLAGS_STDERR_MERGE);
    g_subprocess_launcher_set_environ(launcher, env);
    GError *error = NULL;
    GSubprocess *process = g_subprocess_launcher_spawn(launcher, &error, f->wine, writer, NULL);
    GString *log = g_string_new(NULL);
    int status = -1;
    if (!process) {
        g_string_append(log, error->message);
        g_error_free(error);
    } else {
        GCancellable *cancel = g_cancellable_new();
        guint timer = g_timeout_add_seconds(120, time_out, cancel);
        Run r = { 0 };
        GBytes *bytes = g_bytes_new(input, strlen(input));
        g_subprocess_communicate_async(process, bytes, cancel, ran, &r);
        g_bytes_unref(bytes);
        while (!r.done)
            g_main_context_iteration(NULL, TRUE);
        if (!g_cancellable_is_cancelled(cancel))
            g_source_remove(timer);
        else
            g_subprocess_force_exit(process);
        g_subprocess_wait(process, NULL, NULL);
        if (g_subprocess_get_if_exited(process))
            status = g_subprocess_get_exit_status(process);
        gsize size = 0;
        const char *data = r.out ? g_bytes_get_data(r.out, &size) : NULL;
        char *text = g_utf8_make_valid(data ? data : "", size);
        char **lines = g_strsplit(text, "\n", -1);
        for (char **l = lines; *l; l++) {
            g_strchomp(*l);
            if (g_str_has_prefix(*l, "ok "))
                g_hash_table_add(done, g_strdup(*l + 3));
        }
        g_strfreev(lines);
        size_t n = strlen(text);
        g_string_append(log, text + (n > 1000 ? n - 1000 : 0));
        g_free(text);
        if (r.out)
            g_bytes_unref(r.out);
        g_object_unref(cancel);
        g_object_unref(process);
    }
    g_hash_table_insert(done, g_strdup("\x01log"), g_string_free(log, FALSE));
    g_hash_table_insert(done, g_strdup("\x01status"), GINT_TO_POINTER(status + 1000));
    g_object_unref(launcher);
    g_free(writer);
    g_strfreev(env);
    return done;
}

/* Bring the shortcuts up to date; the numbers written and removed. */
static void folder_sync(const Folder *f, GPtrArray *entries, int *written, int *removed)
{
    Links old = folder_load(f);
    GPtrArray *names = folder_named(f, entries, &old);
    GPtrArray *lines = g_ptr_array_new_with_free_func(g_free), *hashes = g_ptr_array_new_with_free_func(g_free);
    GHashTable *wanted = g_hash_table_new(g_str_hash, g_str_equal);
    for (guint i = 0; i < names->len; i++) {
        char *line = folder_line(f, names->pdata[i], entries->pdata[i]);
        g_ptr_array_add(lines, line);
        g_ptr_array_add(hashes, g_compute_checksum_for_string(G_CHECKSUM_SHA256, line, -1));
        g_hash_table_add(wanted, names->pdata[i]);
    }
    *removed = 0;
    for (guint i = 0; i < old.names->len; i++)
        if (!g_hash_table_contains(wanted, old.names->pdata[i])) {
            unlink_link(f, old.names->pdata[i]);
            (*removed)++;
        }
    GArray *write = g_array_new(FALSE, FALSE, sizeof(guint));
    for (guint i = 0; i < names->len; i++) {
        char *path = g_build_filename(f->links, names->pdata[i], NULL);
        if (g_strcmp0(g_hash_table_lookup(old.hashes, names->pdata[i]), hashes->pdata[i]) ||
            !g_file_test(path, G_FILE_TEST_IS_REGULAR))
            g_array_append_val(write, i);
        g_free(path);
    }
    /* Listed before they are written, so that an interrupted write leaves none unlisted. */
    GHashTable *pending = g_hash_table_new(g_direct_hash, g_direct_equal);
    for (guint k = 0; k < write->len; k++)
        g_hash_table_add(pending, GUINT_TO_POINTER(g_array_index(write, guint, k) + 1));
    Links listed = links_new();
    for (guint i = 0; i < names->len; i++)
        links_add(&listed, names->pdata[i], g_hash_table_contains(pending, GUINT_TO_POINTER(i + 1)) ? "" : hashes->pdata[i]);
    folder_save(f, &listed);
    links_free(&listed);
    *written = 0;
    if (write->len) {
        folder_install_programs(f);
        GString *input = g_string_new(NULL);
        for (guint k = 0; k < write->len; k++)
            g_string_append_printf(input, "%s\n", (char *)lines->pdata[g_array_index(write, guint, k)]);
        GHashTable *done = run_writer(f, input->str);
        g_string_free(input, TRUE);
        Links saved = links_new();
        for (guint i = 0; i < names->len; i++) {
            char *windows = g_strdup_printf("%s\\%s", f->windows_links, (char *)names->pdata[i]);
            bool ok = !g_hash_table_contains(pending, GUINT_TO_POINTER(i + 1)) || g_hash_table_contains(done, windows);
            if (ok && g_hash_table_contains(pending, GUINT_TO_POINTER(i + 1)))
                (*written)++;
            links_add(&saved, names->pdata[i], ok ? hashes->pdata[i] : "");
            g_free(windows);
        }
        if (*written != (int)write->len)
            fprintf(stderr, "network-places: linux-links.exe wrote %d of %u %d %s\n", *written, write->len,
                    GPOINTER_TO_INT(g_hash_table_lookup(done, "\x01status")) - 1000,
                    (char *)g_hash_table_lookup(done, "\x01log"));
        g_free(g_hash_table_lookup(done, "\x01log"));
        g_hash_table_remove(done, "\x01log");
        folder_save(f, &saved);
        links_free(&saved);
        g_hash_table_destroy(done);
    }
    g_hash_table_destroy(pending);
    g_array_free(write, TRUE);
    g_hash_table_destroy(wanted);
    g_ptr_array_free(hashes, TRUE);
    g_ptr_array_free(lines, TRUE);
    g_ptr_array_free(names, TRUE);
    links_free(&old);
}

/* What network-places.c passes on ------------------------------------------------- */

/* A JSON value as Python's int() takes it, or false. */
static bool json_int(const Json *v, long *out)
{
    if (!v)
        return false;
    if (v->type == J_NUMBER) {
        *out = (long)v->number;
        return true;
    }
    if (v->type == J_BOOL) {
        *out = v->boolean;
        return true;
    }
    if (v->type != J_STRING)
        return false;
    char *text = g_strstrip(g_strdup(v->string)), *end;
    errno = 0;
    long value = strtol(text, &end, 10);
    bool ok = *text && !*end && !errno && (g_ascii_isdigit(*text) || ((*text == '+' || *text == '-') && text[1]));
    g_free(text);
    if (ok)
        *out = value;
    return ok;
}

static const char *json_string(const Json *object, const char *key)
{
    Json *v = json_get(object, key);
    return v && v->type == J_STRING ? v->string : NULL;
}

/* Python's str.encode() fails on these: none of the service then. */
static bool has_surrogate(const char *text)
{
    for (const unsigned char *p = (const unsigned char *)text; *p; p++)
        if (p[0] == 0xed && (p[1] & 0xe0) == 0xa0)
            return true;
    return false;
}

/* A service of one line of network-places.c's, or NULL. */
static Service *service_of_json(const Json *given)
{
    if (!given || given->type != J_OBJECT)
        return NULL;
    const char *source = json_string(given, "source");
    if (!g_strcmp0(source, "mdns")) {
        const char *kind_of = json_string(given, "kind_of"), *name = json_string(given, "name"),
                   *host = json_string(given, "host"), *ip = json_string(given, "ip");
        Json *txt = json_get(given, "txt");
        long port;
        if (!kind_of || !name || !host || !ip || !json_int(json_get(given, "port"), &port) || !txt ||
            txt->type != J_ARRAY)
            return NULL;
        char **items = g_new0(char *, txt->items->len + 1);
        for (guint i = 0; i < txt->items->len; i++) {
            Json *item = txt->items->pdata[i];
            if (item->type != J_STRING || has_surrogate(item->string)) {
                g_strfreev(items);
                return NULL;
            }
            items[i] = g_strdup(item->string);
        }
        Service *s = mdns_service(kind_of, name, host, ip, port, items);
        g_strfreev(items);
        return s;
    }
    if (!g_strcmp0(source, "upnp")) {
        Json *description = json_get(given, "description");
        const char *location = json_string(given, "location"), *ip = json_string(given, "ip");
        if (!description || description->type != J_OBJECT || !location || !ip)
            return NULL;
        char *valid = address(ip);
        if (!valid)
            return NULL;
        g_free(valid);
        GHashTable *values = g_hash_table_new(g_str_hash, g_str_equal);
        for (guint i = 0; i < description->keys->len; i++) {
            Json *v = description->items->pdata[i];
            if (v->type == J_STRING)
                g_hash_table_insert(values, description->keys->pdata[i], v->string);
        }
        Service *s = upnp_service(values, location, ip);
        g_hash_table_destroy(values);
        return s;
    }
    return NULL;
}

static Service *service_of_line(const char *line)
{
    Json *given = json_parse(line, NULL);
    Service *s = service_of_json(given);
    json_free(given);
    return s;
}

/* session.json's "network_places" object: show and limit (grace is the watch's);
 * NULL with a message for one that is not right. */
static char **options(const char *text, long *limit, const char **problem)
{
    Json *given = text && *text ? json_parse(text, NULL) : NULL;
    char **show = NULL;
    *limit = 30;
    *problem = NULL;
    if (text && *text && !given) {
        *problem = "network_places is not JSON";
        return NULL;
    }
    if (given && given->type != J_OBJECT)
        *problem = "network_places takes only \"show\", \"limit\" and \"grace\"";
    for (guint i = 0; given && !*problem && i < given->keys->len; i++) {
        const char *key = given->keys->pdata[i];
        if (strcmp(key, "show") && strcmp(key, "limit") && strcmp(key, "grace"))
            *problem = "network_places takes only \"show\", \"limit\" and \"grace\"";
    }
    if (!*problem) {
        Json *list = given ? json_get(given, "show") : NULL;
        show = g_new0(char *, 1);
        if (!list)
            for (size_t i = 0; i < G_N_ELEMENTS(KINDS); i++)
                strv_append(&show, KINDS[i]);
        else if (list->type != J_ARRAY)
            *problem = "network_places \"show\" is a list of web, printer, ssh, computer";
        else
            for (guint i = 0; i < list->items->len && !*problem; i++) {
                Json *kind = list->items->pdata[i];
                if (kind->type != J_STRING || kind_index(kind->string) == (int)G_N_ELEMENTS(KINDS))
                    *problem = "network_places \"show\" is a list of web, printer, ssh, computer";
                else
                    strv_append(&show, kind->string);
            }
    }
    if (!*problem && given) {
        Json *l = json_get(given, "limit"), *g = json_get(given, "grace");
        if ((l && (l->type != J_NUMBER || l->number != (double)(long)l->number || l->number < 0)) ||
            (g && (g->type != J_NUMBER || g->number < 0)))
            *problem = "network_places \"limit\" and \"grace\" are numbers, 0 or more";
        else if (l)
            *limit = (long)l->number;
    }
    json_free(given);
    if (*problem) {
        g_strfreev(show);
        return NULL;
    }
    return show;
}

/* Checks: the functions as JSON ------------------------------------------------------ */

/* TEXT as a JSON string of its code points (\\u escapes for all but printable
 * ASCII), lone surrogates and U+0000 included. */
static void quote_points(GString *out, const char *text)
{
    GArray *points = code_points(text);
    g_string_append_c(out, '"');
    for (guint i = 0; i < points->len; i++) {
        gunichar c = g_array_index(points, gunichar, i);
        if (c == '"' || c == '\\')
            g_string_append_printf(out, "\\%c", (char)c);
        else if (c >= 0x20 && c < 0x7f)
            g_string_append_c(out, (char)c);
        else if (c >= 0x10000)
            g_string_append_printf(out, "\\u%04x\\u%04x", 0xd800 + ((c - 0x10000) >> 10), 0xdc00 + ((c - 0x10000) & 0x3ff));
        else
            g_string_append_printf(out, "\\u%04x", c);
    }
    g_string_append_c(out, '"');
    g_array_free(points, TRUE);
}

static void dump_service(GString *out, const Service *s)
{
    if (!s) {
        g_string_append(out, "null");
        return;
    }
    g_string_append(out, "{\"source\": ");
    quote_points(out, s->source);
    g_string_append(out, ", \"kind\": ");
    quote_points(out, s->kind);
    g_string_append(out, ", \"ip\": ");
    quote_points(out, s->ip);
    g_string_append_printf(out, ", \"port\": %ld, \"url\": ", s->port);
    quote_points(out, s->url);
    g_string_append(out, ", \"host\": ");
    quote_points(out, s->host);
    g_string_append(out, ", \"name\": ");
    quote_points(out, s->name);
    g_string_append(out, ", \"icon\": ");
    quote_points(out, s->icon);
    g_string_append_printf(out, ", \"smb\": %s}", s->smb ? "true" : "false");
}

static void dump_entries(GString *out, GPtrArray *entries)
{
    g_string_append_c(out, '[');
    for (guint i = 0; i < entries->len; i++) {
        Entry *e = entries->pdata[i];
        g_string_append(out, i ? ", {\"name\": " : "{\"name\": ");
        quote_points(out, e->name);
        g_string_append(out, ", \"kind\": ");
        quote_points(out, e->kind);
        g_string_append_printf(out, ", \"icon\": %d, \"target\": ", e->icon);
        quote_points(out, e->target);
        g_string_append(out, ", \"arguments\": ");
        quote_points(out, e->arguments);
        g_string_append(out, ", \"description\": ");
        quote_points(out, e->description);
        g_string_append_c(out, '}');
    }
    g_string_append_c(out, ']');
}

static void dump_strv(GString *out, char **items)
{
    g_string_append_c(out, '[');
    for (char **i = items; *i; i++) {
        if (i != items)
            g_string_append(out, ", ");
        quote_points(out, *i);
    }
    g_string_append_c(out, ']');
}

/* A service dict of the checks (as dump_service writes them). */
static Service *service_of_dict(const Json *v)
{
    if (!v || v->type != J_OBJECT)
        return NULL;
    Service *s = g_new0(Service, 1);
    s->source = g_strdup(json_str(v, "source", ""));
    s->kind = g_strdup(json_str(v, "kind", ""));
    s->ip = g_strdup(json_str(v, "ip", ""));
    s->url = g_strdup(json_str(v, "url", ""));
    s->host = g_strdup(json_str(v, "host", ""));
    s->name = g_strdup(json_str(v, "name", ""));
    s->icon = g_strdup(json_str(v, "icon", ""));
    Json *port = json_get(v, "port");
    s->port = port && port->type == J_NUMBER ? (long)port->number : 0;
    s->smb = json_truthy(v, "smb", false);
    return s;
}

static GPtrArray *services_of_list(const Json *list)
{
    GPtrArray *services = g_ptr_array_new_with_free_func((GDestroyNotify)service_free);
    for (guint i = 0; list && list->type == J_ARRAY && i < list->items->len; i++) {
        Service *s = service_of_dict(list->items->pdata[i]);
        if (s)
            g_ptr_array_add(services, s);
    }
    return services;
}

static GPtrArray *entries_of_list(const Json *list)
{
    GPtrArray *entries = g_ptr_array_new_with_free_func((GDestroyNotify)entry_free);
    for (guint i = 0; list && list->type == J_ARRAY && i < list->items->len; i++) {
        Json *v = list->items->pdata[i];
        Entry *e = g_new0(Entry, 1);
        e->name = g_strdup(json_str(v, "name", ""));
        e->kind = g_strdup(json_str(v, "kind", ""));
        e->target = g_strdup(json_str(v, "target", ""));
        e->arguments = g_strdup(json_str(v, "arguments", ""));
        e->description = g_strdup(json_str(v, "description", ""));
        Json *icon = json_get(v, "icon");
        e->icon = icon && icon->type == J_NUMBER ? (int)icon->number : 0;
        g_ptr_array_add(entries, e);
    }
    return entries;
}

static const Json *arg(const Json *args, guint i)
{
    return args && args->type == J_ARRAY && i < args->items->len ? args->items->pdata[i] : NULL;
}

static const char *arg_str(const Json *args, guint i)
{
    const Json *v = arg(args, i);
    return v && v->type == J_STRING ? v->string : NULL;
}

static long arg_long(const Json *args, guint i, long fallback)
{
    const Json *v = arg(args, i);
    return v && v->type == J_NUMBER ? (long)v->number : fallback;
}

static char **arg_strv(const Json *args, guint i)
{
    const Json *v = arg(args, i);
    char **out = g_new0(char *, 1);
    for (guint k = 0; v && v->type == J_ARRAY && k < v->items->len; k++) {
        Json *item = v->items->pdata[k];
        if (item->type == J_STRING)
            strv_append(&out, item->string);
    }
    return out;
}

static void check_call(const Json *call, GString *out)
{
    const char *f = json_str(call, "f", "");
    const Json *args = json_get(call, "a");
    JAPANESE = !g_strcmp0(json_str(call, "lang", "en"), "ja");
    if (!strcmp(f, "clean")) {
        char *result = clean(arg_str(args, 0) ? arg_str(args, 0) : "");
        quote_points(out, result);
        g_free(result);
    } else if (!strcmp(f, "unreachable")) {
        char **result = unreachable(arg_str(args, 0) ? arg_str(args, 0) : "");
        dump_strv(out, result);
        g_strfreev(result);
    } else if (!strcmp(f, "address")) {
        char *result = address(arg_str(args, 0) ? arg_str(args, 0) : "");
        if (result)
            quote_points(out, result);
        else
            g_string_append(out, "null");
        g_free(result);
    } else if (!strcmp(f, "make_url")) {
        char *result = make_url(arg_str(args, 0) ? arg_str(args, 0) : "", arg_str(args, 1) ? arg_str(args, 1) : "",
                                arg_long(args, 2, 0), arg_str(args, 3) ? arg_str(args, 3) : "");
        quote_points(out, result);
        g_free(result);
    } else if (!strcmp(f, "rebase_url")) {
        char *result = rebase_url(arg_str(args, 0) ? arg_str(args, 0) : "", arg_str(args, 1) ? arg_str(args, 1) : "",
                                  arg_str(args, 2));
        quote_points(out, result);
        g_free(result);
    } else if (!strcmp(f, "mdns_service")) {
        char **txt = arg_strv(args, 5);
        Service *s = mdns_service(arg_str(args, 0) ? arg_str(args, 0) : "", arg_str(args, 1) ? arg_str(args, 1) : "",
                                  arg_str(args, 2) ? arg_str(args, 2) : "", arg_str(args, 3) ? arg_str(args, 3) : "",
                                  arg_long(args, 4, 0), txt);
        dump_service(out, s);
        service_free(s);
        g_strfreev(txt);
    } else if (!strcmp(f, "upnp_service")) {
        GHashTable *values = g_hash_table_new(g_str_hash, g_str_equal);
        const Json *d = arg(args, 0);
        for (guint i = 0; d && d->type == J_OBJECT && i < d->keys->len; i++) {
            Json *v = d->items->pdata[i];
            if (v->type == J_STRING)
                g_hash_table_insert(values, d->keys->pdata[i], v->string);
        }
        Service *s = upnp_service(values, arg_str(args, 1) ? arg_str(args, 1) : "",
                                  arg_str(args, 2) ? arg_str(args, 2) : "");
        dump_service(out, s);
        service_free(s);
        g_hash_table_destroy(values);
    } else if (!strcmp(f, "service")) {
        Service *s = service_of_line(arg_str(args, 0) ? arg_str(args, 0) : "");
        dump_service(out, s);
        service_free(s);
    } else if (!strcmp(f, "shortcuts")) {
        GPtrArray *services = services_of_list(arg(args, 0));
        char **show = arg(args, 2) ? arg_strv(args, 2) : NULL;
        if (!show) {
            show = g_new0(char *, 1);
            for (size_t i = 0; i < G_N_ELEMENTS(KINDS); i++)
                strv_append(&show, KINDS[i]);
        }
        GPtrArray *entries = shortcuts(services, arg_str(args, 1), show, arg_long(args, 3, 30));
        dump_entries(out, entries);
        g_ptr_array_free(entries, TRUE);
        g_strfreev(show);
        g_ptr_array_free(services, TRUE);
    } else if (!strcmp(f, "device_entries")) {
        GPtrArray *services = services_of_list(arg(args, 0));
        GPtrArray *entries = device_entries(services, arg_str(args, 1));
        dump_entries(out, entries);
        g_ptr_array_free(entries, TRUE);
        g_ptr_array_free(services, TRUE);
    } else if (!strcmp(f, "computers")) {
        GPtrArray *services = services_of_list(arg(args, 0));
        GPtrArray *found = computers(services);
        g_string_append_c(out, '[');
        for (guint i = 0; i < found->len; i++) {
            Computer *c = found->pdata[i];
            g_string_append(out, i ? ", [" : "[");
            quote_points(out, c->name);
            g_string_append(out, ", ");
            quote_points(out, c->comment);
            g_string_append_c(out, ']');
        }
        g_string_append_c(out, ']');
        g_ptr_array_free(found, TRUE);
        g_ptr_array_free(services, TRUE);
    } else if (!strcmp(f, "options")) {
        long limit;
        const char *problem;
        char **show = options(arg_str(args, 0), &limit, &problem);
        if (!show) {
            g_string_append(out, "{\"error\": ");
            quote_points(out, problem);
            g_string_append_c(out, '}');
        } else {
            g_string_append(out, "{\"show\": ");
            dump_strv(out, show);
            g_string_append_printf(out, ", \"limit\": %ld}", limit);
        }
        g_strfreev(show);
    } else if (!strcmp(f, "folder")) {
        /* ["sync", PREFIX, WINE, ENTRIES] | ["remove_all", PREFIX] | ["write_computers", PREFIX, [[name, comment]]] */
        const char *what = arg_str(args, 0);
        Folder folder;
        folder_init(&folder, arg_str(args, 1) ? arg_str(args, 1) : "", arg_str(args, 2) ? arg_str(args, 2) : "wine",
                    g_get_user_name());
        if (!g_strcmp0(what, "sync")) {
            GPtrArray *entries = entries_of_list(arg(args, 3));
            int written, removed;
            folder_sync(&folder, entries, &written, &removed);
            g_string_append_printf(out, "[%d, %d]", written, removed);
            g_ptr_array_free(entries, TRUE);
        } else if (!g_strcmp0(what, "remove_all"))
            g_string_append_printf(out, "%d", folder_remove_all(&folder));
        else if (!g_strcmp0(what, "write_computers")) {
            GPtrArray *found = g_ptr_array_new_with_free_func((GDestroyNotify)computer_free);
            const Json *list = arg(args, 3);
            for (guint i = 0; list && list->type == J_ARRAY && i < list->items->len; i++) {
                Json *pair = list->items->pdata[i];
                Computer *c = g_new0(Computer, 1);
                c->name = g_strdup(arg_str(pair, 0) ? arg_str(pair, 0) : "");
                c->comment = g_strdup(arg_str(pair, 1) ? arg_str(pair, 1) : "");
                g_ptr_array_add(found, c);
            }
            folder_write_computers(&folder, found);
            g_ptr_array_free(found, TRUE);
            g_string_append(out, "null");
        } else
            g_string_append(out, "null");
    } else
        g_string_append(out, "null");
}

static int check(void)
{
    char *line = NULL;
    size_t size = 0;
    while (getline(&line, &size, stdin) > 0) {
        Json *call = json_parse(line, NULL);
        GString *out = g_string_new(NULL);
        if (call)
            check_call(call, out);
        else
            g_string_append(out, "null");
        printf("%s\n", out->str);
        fflush(stdout);
        g_string_free(out, TRUE);
        json_free(call);
    }
    free(line);
    return 0;
}

/* The program --------------------------------------------------------------------- */

static int usage(void)
{
    fputs("usage: network-shortcuts PREFIX [--wine WINE] [--options JSON] --write | --remove\n", stderr);
    return 2;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--check"))
        return check();
    const char *prefix_arg = NULL, *wine = g_getenv("WINE") ? g_getenv("WINE") : "wine", *options_text = NULL;
    int write_mode = 0, remove_mode = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--write"))
            write_mode++;
        else if (!strcmp(argv[i], "--remove"))
            remove_mode++;
        else if (!strcmp(argv[i], "--wine") && i + 1 < argc)
            wine = argv[++i];
        else if (g_str_has_prefix(argv[i], "--wine="))
            wine = argv[i] + 7;
        else if (!strcmp(argv[i], "--options") && i + 1 < argc)
            options_text = argv[++i];
        else if (g_str_has_prefix(argv[i], "--options="))
            options_text = argv[i] + 10;
        else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
            fputs("usage: network-shortcuts PREFIX [--wine WINE] [--options JSON] --write | --remove\n\n"
                  "Show what is on the local network in XP's My Network Places: --write makes the\n"
                  "shortcuts of the services on stdin, --remove removes the shortcuts made here.\n", stdout);
            return 0;
        } else if (argv[i][0] == '-' || prefix_arg)
            return usage();
        else
            prefix_arg = argv[i];
    }
    if (!prefix_arg || write_mode + remove_mode != 1)
        return usage();
    char *prefix = realpath(prefix_arg, NULL);
    if (!prefix) {
        fprintf(stderr, "network-shortcuts: %s: %s\n", prefix_arg, g_strerror(errno));
        return 1;
    }
    char *marker = g_build_filename(prefix, "xp-shell.json", NULL);
    if (!is_file(marker)) {
        g_free(marker);
        /* Windows NT 4.0's, Me's, 98's and 95's shells have Windows 2000's places. */
        static const char *const markers[] = {"win2k-shell.json", "nt4-shell.json", "winme-shell.json", "win98-shell.json",
                                              "win95-shell.json"};
        marker = g_build_filename(prefix, markers[0], NULL);
        for (size_t i = 1; i < G_N_ELEMENTS(markers) && !is_file(marker); i++) {
            g_free(marker);
            marker = g_build_filename(prefix, markers[i], NULL);
        }
        WIN2K = true;
        STATE = "drive_c/win2k/network-places";
        WINDOWS_STATE = "C:\\win2k\\network-places";
        BROWSER = "C:\\win2k\\network-places\\iexplore.exe";
    }
    if (!is_file(marker)) {
        fputs("Expected a dedicated prefix of XP, Windows 2000, NT 4.0, Me, 98 or 95\n", stderr);
        return 1;
    }
    Json *shell = json_read_file(marker, NULL);
    JAPANESE = shell && shell->type == J_OBJECT &&
               !g_strcmp0(json_str(shell, WIN2K ? "lang" : "language", "en"), "ja");
    json_free(shell);
    g_free(marker);
    long limit;
    const char *problem;
    char **show = options(options_text, &limit, &problem);   /* the grace period is the watch's */
    if (!show) {
        fprintf(stderr, "%s\n", problem);
        return 1;
    }
    Folder folder;
    folder_init(&folder, prefix, wine, g_get_user_name());
    if (remove_mode) {
        int removed = folder_remove_all(&folder);
        if (removed)
            printf("network-places: %d removed\n", removed);
        return 0;
    }
    char *terminal = NULL, *ssh = g_find_program_in_path("ssh");
    if (ssh) {
        const char *terminals[] = { "x-terminal-emulator", "xterm" };
        for (int i = 0; i < 2 && !terminal; i++) {
            char *found = g_find_program_in_path(terminals[i]);
            if (found)
                terminal = g_strdup(terminals[i]);
            g_free(found);
        }
    }
    g_free(ssh);
    GPtrArray *services = g_ptr_array_new_with_free_func((GDestroyNotify)service_free);
    char *line = NULL;
    size_t size = 0;
    while (getline(&line, &size, stdin) > 0) {
        Service *s = service_of_line(line);
        if (s)
            g_ptr_array_add(services, s);
    }
    free(line);
    GPtrArray *found = computers(services);
    folder_write_computers(&folder, found);
    g_ptr_array_free(found, TRUE);
    GPtrArray *entries = shortcuts(services, terminal, show, limit);
    int written, removed;
    folder_sync(&folder, entries, &written, &removed);
    if (written || removed)
        printf("network-places: %d written, %d removed\n", written, removed);
    fflush(stdout);
    g_ptr_array_free(entries, TRUE);
    g_ptr_array_free(services, TRUE);
    g_free(terminal);
    g_strfreev(show);
    return 0;
}
