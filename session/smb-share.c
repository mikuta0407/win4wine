/* Share folders with Samba's usershares, for XP's Sharing tab.
 *
 *   smb-share REQUEST    as win4wine's share provider runs it
 *                        (xp-explorer/helpers/linuxshare.c)
 *   smb-share --start    start Samba if something is shared (the session, at
 *                        logon); puts back what the folders above need
 *   smb-share --clear    take back every entry this made (for samba-setup
 *                        --undo)
 *
 * REQUEST is a file of "key=value" lines, as smb-connect's (request.h), with
 * result=FILE:
 *
 *   op=add       name=, path= (the Linux folder), comment=, writable=1: visitors
 *                may change files. A share of that name is made anew. The
 *                user's home folder, and a folder it is in, are refused: they
 *                hold keys and passwords. A private folder is refused too, and
 *                so is one above it that visitors cannot pass through.
 *   op=delete    name=
 *
 * The result is "ok" (an add's with the folder's real path on the next line),
 * or "error", a Windows error code and what went wrong.
 *
 * Samba runs only while something is shared: it is started with a share and
 * stopped with the last one. session/samba-setup.c sets it up and lets the
 * session's user do both; the user must be in the group sambashare.
 *
 * Visitors act as the account win4wine-net (samba-setup makes it). To reach
 * a share they must pass through the folders above it, so each of those gets
 * an entry for that account in its POSIX ACL that lets it pass (execute,
 * nothing else), unless it can pass already. Entries are kept in
 * ~/.local/state/win4wine/share-entries.json with the shares that need them,
 * and only those are ever removed. A folder that is private (is_private) gets
 * no entry, and loses its entry at logon.
 *
 * The POSIX ACLs are the extended attribute system.posix_acl_access, in the
 * format Wine's server reads and writes too (patch server-external-unix-rights), and a folder's stored
 * Windows list is user.wine.dacl (patch server-external-stored-dacl); tests/lib has both in Python.
 *
 * For tests: WIN4WINE_USERSHARES is the folder of the usershares,
 * WIN4WINE_SHARE_HOME the home folder, WIN4WINE_SHARE_UID the user's ID and
 * WIN4WINE_SHARE_VISITOR the visitors' "UID:GID,GID..."; "net" and systemctl
 * are found in $PATH. --can-pass FOLDER UID [GID...] says whether that user
 * may pass through FOLDER (exit code 0), and --set-user FOLDER UID PERM sets
 * the user's entry.
 *
 * bridge-wm/build.sh builds it into .local/bridge/smb-share. */
#define _GNU_SOURCE
#include "request.h"
#include "w4w.h"

#include <dirent.h>
#include <errno.h>
#include <grp.h>
#include <pwd.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

#define USERSHARES "/var/lib/samba/usershares"
/* The account visitors act as (session/samba-setup.c makes it). */
#define ACCOUNT "win4wine-net"
/* What a visitor's entry on a folder above a share gives: passing through, nothing else. */
#define EXECUTE 1

/* Windows' error codes, netapi32's among them. */
#define ACCESS_DENIED 5
#define UNEXP_NET_ERR ERROR_UNEXP_NET_ERR
#define INVALID_PARAMETER ERROR_INVALID_PARAMETER
#define INVALID_NAME 123
#define SERVER_NOT_STARTED 2114
#define UNKNOWN_DIRECTORY 2116
#define NAME_NOT_FOUND 2310

/* What a usershare's name cannot hold. */
#define INVALID_CHARS "%<>*?|/\\+=;:\","
/* Everyone's SID: by its name "net" would ask a running smbd. */
#define EVERYONE "S-1-1-0"

/* POSIX ACLs ---------------------------------------------------------------------- */

#define ACL_ACCESS "system.posix_acl_access"
#define ACL_VERSION 2
#define NO_ID 0xffffffffu
enum { USER_OBJ = 0x01, USER = 0x02, GROUP_OBJ = 0x04, GROUP = 0x08, MASK = 0x10, OTHER = 0x20 };

typedef struct {
    guint16 tag, perm;
    guint32 id;   /* NO_ID for the base entries */
} AclEntry;

static bool named(guint16 tag)
{
    return tag == USER || tag == GROUP;
}

static gint compare_entries(gconstpointer a, gconstpointer b)
{
    const AclEntry *x = a, *y = b;
    if (x->tag != y->tag)
        return x->tag < y->tag ? -1 : 1;
    /* The base entries (no ID) first. */
    gint64 i = named(x->tag) ? (gint64)x->id : -1, j = named(y->tag) ? (gint64)y->id : -1;
    return i < j ? -1 : i > j;
}

/* The entries of PATH's access ACL, sorted; without the attribute, the three
 * that the mode gives. NULL with WHY when it cannot be read. */
static GArray *acl_read(const char *path, Refusal *why)
{
    GArray *entries = g_array_new(FALSE, FALSE, sizeof(AclEntry));
    unsigned char data[4 + 8 * 1024];
    ssize_t size = getxattr(path, ACL_ACCESS, data, sizeof(data));
    if (size < 0 && (errno == ENODATA || errno == ENOTSUP)) {
        struct stat st;
        if (stat(path, &st)) {
            refuse(why, UNEXP_NET_ERR, "OSError: %s: %s", path, g_strerror(errno));
            g_array_free(entries, TRUE);
            return NULL;
        }
        AclEntry base[] = { { USER_OBJ, st.st_mode >> 6 & 7, NO_ID }, { GROUP_OBJ, st.st_mode >> 3 & 7, NO_ID },
                            { OTHER, st.st_mode & 7, NO_ID } };
        g_array_append_vals(entries, base, 3);
        return entries;
    }
    if (size < 0) {
        refuse(why, UNEXP_NET_ERR, "OSError: %s: %s", path, g_strerror(errno));
        g_array_free(entries, TRUE);
        return NULL;
    }
    bool ok = size >= 4 && (size - 4) % 8 == 0 && GUINT32_FROM_LE(*(guint32 *)(void *)data) == ACL_VERSION;
    for (ssize_t pos = 4; ok && pos < size; pos += 8) {
        guint16 tag, perm;
        guint32 id;
        memcpy(&tag, data + pos, 2);
        memcpy(&perm, data + pos + 2, 2);
        memcpy(&id, data + pos + 4, 4);
        AclEntry entry = { GUINT16_FROM_LE(tag), GUINT16_FROM_LE(perm), GUINT32_FROM_LE(id) };
        ok = (entry.tag == USER_OBJ || entry.tag == USER || entry.tag == GROUP_OBJ || entry.tag == GROUP ||
              entry.tag == MASK || entry.tag == OTHER) && entry.perm <= 7;
        if (!named(entry.tag))
            entry.id = NO_ID;
        g_array_append_val(entries, entry);
    }
    if (!ok) {
        refuse(why, UNEXP_NET_ERR, "ValueError: %s: not a POSIX ACL", path);
        g_array_free(entries, TRUE);
        return NULL;
    }
    g_array_sort(entries, compare_entries);
    return entries;
}

static int perm_of(GArray *entries, guint16 tag, int fallback)
{
    for (guint i = 0; i < entries->len; i++)
        if (g_array_index(entries, AclEntry, i).tag == tag)
            return g_array_index(entries, AclEntry, i).perm;
    return fallback;
}

/* Sets PATH's access ACL to ENTRIES. Any MASK given is dropped and worked out
 * again: the OR of GROUP_OBJ, USER and GROUP perms when there is a named entry.
 * A list of only the three base entries is the mode: it is set with chmod
 * (keeping setuid, setgid and sticky) and the attribute is removed. */
static bool acl_write(const char *path, GArray *entries, Refusal *why)
{
    GArray *kept = g_array_new(FALSE, FALSE, sizeof(AclEntry));
    int mask = 0;
    bool any_named = false;
    for (guint i = 0; i < entries->len; i++) {
        AclEntry entry = g_array_index(entries, AclEntry, i);
        if (entry.tag == MASK)
            continue;
        if (entry.tag == GROUP_OBJ || named(entry.tag))
            mask |= entry.perm;
        any_named |= named(entry.tag);
        g_array_append_val(kept, entry);
    }
    int owner = perm_of(kept, USER_OBJ, -1), group = perm_of(kept, GROUP_OBJ, -1), other = perm_of(kept, OTHER, -1);
    bool ok = true;
    if (owner < 0 || group < 0 || other < 0)
        ok = refuse(why, UNEXP_NET_ERR, "ValueError: a POSIX ACL needs the owner, the group and other");
    else if (!any_named) {
        struct stat st;
        if (stat(path, &st) || chmod(path, (st.st_mode & 07000) | owner << 6 | group << 3 | other) ||
            (removexattr(path, ACL_ACCESS) && errno != ENODATA && errno != ENOTSUP))
            ok = refuse(why, UNEXP_NET_ERR, "OSError: %s: %s", path, g_strerror(errno));
    } else {
        AclEntry entry = { MASK, mask, NO_ID };
        g_array_append_val(kept, entry);
        g_array_sort(kept, compare_entries);
        GByteArray *data = g_byte_array_new();
        guint32 version = GUINT32_TO_LE(ACL_VERSION);
        g_byte_array_append(data, (guint8 *)&version, 4);
        for (guint i = 0; i < kept->len; i++) {
            AclEntry *e = &g_array_index(kept, AclEntry, i);
            guint16 tag = GUINT16_TO_LE(e->tag), perm = GUINT16_TO_LE(e->perm);
            guint32 id = GUINT32_TO_LE(e->id);
            g_byte_array_append(data, (guint8 *)&tag, 2);
            g_byte_array_append(data, (guint8 *)&perm, 2);
            g_byte_array_append(data, (guint8 *)&id, 4);
        }
        if (setxattr(path, ACL_ACCESS, data->data, data->len, 0))
            ok = refuse(why, UNEXP_NET_ERR, "OSError: %s: %s", path, g_strerror(errno));
        g_byte_array_free(data, TRUE);
    }
    g_array_free(kept, TRUE);
    return ok;
}

/* Adds the named entry for UID with PERM, or replaces it; PERM 0 removes it. */
static bool acl_set_user(const char *path, uid_t uid, int perm, Refusal *why)
{
    GArray *entries = acl_read(path, why);
    if (!entries)
        return false;
    for (guint i = 0; i < entries->len;) {
        AclEntry *entry = &g_array_index(entries, AclEntry, i);
        if (entry->tag == USER && entry->id == uid)
            g_array_remove_index(entries, i);
        else
            i++;
    }
    if (perm) {
        AclEntry entry = { USER, perm, uid };
        g_array_append_val(entries, entry);
    }
    bool ok = acl_write(path, entries, why);
    g_array_free(entries, TRUE);
    return ok;
}

static bool in_groups(GArray *gids, gid_t gid)
{
    for (guint i = 0; i < gids->len; i++)
        if (g_array_index(gids, gid_t, i) == gid)
            return true;
    return false;
}

/* Whether UID, with the groups GIDS, may pass through the folder PATH
 * (execute), as the kernel decides: the owner by USER_OBJ; a named user's entry
 * (perm & mask) decides for itself; then the group class (GROUP_OBJ when the
 * folder's group is in GIDS, and GROUP entries in GIDS), each & mask: allowed
 * if one gives x, refused if one matched and none gives it; then OTHER.
 * 1 or 0, or -1 with WHY. */
static int acl_can_pass(const char *path, uid_t uid, GArray *gids, Refusal *why)
{
    struct stat st;
    if (stat(path, &st)) {
        refuse(why, UNEXP_NET_ERR, "OSError: %s: %s", path, g_strerror(errno));
        return -1;
    }
    GArray *entries = acl_read(path, why);
    if (!entries)
        return -1;
    int result = -1, mask = perm_of(entries, MASK, 7);
    if (uid == st.st_uid)
        result = perm_of(entries, USER_OBJ, 0) & 1;
    for (guint i = 0; result < 0 && i < entries->len; i++) {
        AclEntry *entry = &g_array_index(entries, AclEntry, i);
        if (entry->tag == USER && entry->id == uid)
            result = entry->perm & mask & 1;
    }
    if (result < 0) {
        bool matched = false, granted = false;
        for (guint i = 0; i < entries->len; i++) {
            AclEntry *entry = &g_array_index(entries, AclEntry, i);
            if ((entry->tag == GROUP_OBJ && in_groups(gids, st.st_gid)) ||
                (entry->tag == GROUP && in_groups(gids, entry->id))) {
                matched = true;
                granted |= entry->perm & mask & 1;
            }
        }
        result = matched ? granted : perm_of(entries, OTHER, 0) & 1;
    }
    g_array_free(entries, TRUE);
    return result;
}

/* Wine's stored access list ---------------------------------------------------- */

#define DACL "user.wine.dacl"
#define ACE_ALLOW 0
#define ACE_INHERIT_ONLY 0x08

/* The SID of an entry's last SIZE bytes as "S-1-...", or NULL. */
static char *sid_text(const unsigned char *data, size_t size)
{
    if (size < 8 || data[0] != 1 || size < 8 + 4 * (size_t)data[1])
        return NULL;
    guint64 authority = 0;
    for (int i = 2; i < 8; i++)
        authority = authority << 8 | data[i];
    GString *text = g_string_new(NULL);
    g_string_append_printf(text, "S-1-%" G_GUINT64_FORMAT, authority);
    for (int i = 0; i < data[1]; i++) {
        guint32 sub;
        memcpy(&sub, data + 8 + 4 * i, 4);
        g_string_append_printf(text, "-%u", GUINT32_FROM_LE(sub));
    }
    return g_string_free(text, FALSE);
}

/* The SIDs that a list may give rights to, for the folder to count as not
 * private: Everyone, Administrators, Power Users and Users (the ones the tab
 * asks about besides the user). */
static bool open_sid(const char *sid)
{
    return !strcmp(sid, "S-1-1-0") || !strcmp(sid, "S-1-5-32-544") || !strcmp(sid, "S-1-5-32-547") ||
           !strcmp(sid, "S-1-5-32-545");
}

/* Whether PATH is a private folder. Never by the mode alone: its mode gives the
 * group and others nothing, and its stored list exists and gives none of the
 * open SIDs a right that children would not inherit. A list that cannot be
 * read counts as private, the safe side. 1 or 0, or -1 with WHY. */
static int is_private(const char *path, Refusal *why)
{
    struct stat st;
    if (stat(path, &st)) {
        refuse(why, UNEXP_NET_ERR, "OSError: %s: %s", path, g_strerror(errno));
        return -1;
    }
    if (st.st_mode & 077)
        return 0;
    unsigned char data[4 + 65536];
    ssize_t size = getxattr(path, DACL, data, sizeof(data));
    if (size < 0 && errno == ENODATA)
        return 0;
    if (size < 0 && errno != ERANGE) {
        refuse(why, UNEXP_NET_ERR, "OSError: %s: %s", path, g_strerror(errno));
        return -1;
    }
    /* 4 bytes of control flags, then the ACL as Windows has it: revision,
     * AclSize, AceCount, and the entries (type, flags, size, mask, SID). The
     * data must be the ACL exactly; unused space after the entries is allowed. */
    const char *malformed = NULL;
    bool open = false;
    if (size < 0)
        malformed = "larger than a list can be";
    else if (size < 12)
        malformed = "shorter than a header";
    else {
        guint16 acl_size, count;
        memcpy(&acl_size, data + 6, 2);
        memcpy(&count, data + 8, 2);
        size_t end = 4 + (size_t)GUINT16_FROM_LE(acl_size), pos = 12;
        if (end != (size_t)size)
            malformed = "AclSize does not fit the data";
        for (int i = 0; !malformed && i < GUINT16_FROM_LE(count); i++) {
            guint16 ace_size;
            guint32 mask;
            if (pos + 8 > end) {
                malformed = "AceCount is larger than the entries";
                break;
            }
            memcpy(&ace_size, data + pos + 2, 2);
            memcpy(&mask, data + pos + 4, 4);
            ace_size = GUINT16_FROM_LE(ace_size);
            if (ace_size < 16 || pos + ace_size > end) {
                malformed = "an AceSize does not fit";
                break;
            }
            char *sid = sid_text(data + pos + 8, ace_size - 8);
            if (!sid) {
                malformed = "a SID does not fit its entry";
                break;
            }
            if (data[pos] == ACE_ALLOW && !(data[pos + 1] & ACE_INHERIT_ONLY) && mask && open_sid(sid))
                open = true;
            g_free(sid);
            pos += ace_size;
        }
    }
    if (malformed) {
        fprintf(stderr, "\"%s\": its list cannot be read (%s); it counts as private\n", path, malformed);
        fflush(stderr);
        return 1;
    }
    return !open;
}

/* Samba ------------------------------------------------------------------------ */

typedef struct {
    char *directory, *home, *state;
    uid_t uid;
    bool have_visitor;
    uid_t visitor;
    GArray *groups;   /* gid_t: the visitors' */
} Samba;

static Samba S;

static void samba_init(void)
{
    const char *directory = g_getenv("WIN4WINE_USERSHARES"), *home = g_getenv("WIN4WINE_SHARE_HOME");
    const char *uid = g_getenv("WIN4WINE_SHARE_UID"), *visitor = g_getenv("WIN4WINE_SHARE_VISITOR");
    const char *state = g_getenv("XDG_STATE_HOME");
    struct passwd *entry = getpwuid(getuid());
    S.directory = g_strdup(directory && *directory ? directory : USERSHARES);
    const char *folder = home && *home ? home : entry ? entry->pw_dir : g_get_home_dir();
    char *real = realpath(folder, NULL);
    S.home = real ? real : g_strdup(folder);
    S.uid = uid && *uid ? (uid_t)strtoul(uid, NULL, 10) : getuid();
    char *base = state && *state ? g_strdup(state) : g_build_filename(g_get_home_dir(), ".local", "state", NULL);
    S.state = g_build_filename(base, "win4wine", "share-entries.json", NULL);
    g_free(base);
    S.groups = g_array_new(FALSE, FALSE, sizeof(gid_t));
    if (visitor && *visitor) {
        char **parts = g_strsplit(visitor, ":", 2);
        S.visitor = (uid_t)strtoul(parts[0], NULL, 10);
        char **gids = g_strsplit(parts[1] ? parts[1] : "", ",", -1);
        for (char **gid = gids; *gid; gid++)
            if (**gid) {
                gid_t value = (gid_t)strtoul(*gid, NULL, 10);
                g_array_append_val(S.groups, value);
            }
        g_strfreev(gids);
        g_strfreev(parts);
        S.have_visitor = true;
    }
}

/* The uid and groups of the account visitors act as (S.visitor, S.groups). */
static bool visitor(Refusal *why)
{
    if (S.have_visitor)
        return true;
    struct passwd *entry = getpwnam(ACCOUNT);
    if (!entry)
        return refuse(why, SERVER_NOT_STARTED, "There is no account %s: session/samba-setup.c makes it.", ACCOUNT);
    int count = 64;
    gid_t *groups = g_new(gid_t, count);
    if (getgrouplist(ACCOUNT, entry->pw_gid, groups, &count) < 0) {
        groups = g_renew(gid_t, groups, count);
        getgrouplist(ACCOUNT, entry->pw_gid, groups, &count);
    }
    g_array_append_vals(S.groups, groups, count);
    g_free(groups);
    S.visitor = entry->pw_uid;
    S.have_visitor = true;
    return true;
}

static bool same_file(const char *a, const char *b)
{
    struct stat x, y;
    return !stat(a, &x) && !stat(b, &y) && x.st_dev == y.st_dev && x.st_ino == y.st_ino;
}

/* Whether PATH is the home folder or one it is in, by any name. */
static bool holds_home(const char *path)
{
    char *folder = g_strdup(S.home);
    for (;;) {
        if (same_file(path, folder)) {
            g_free(folder);
            return true;
        }
        if (!strcmp(folder, "/") || !strcmp(folder, ".")) {
            g_free(folder);
            return false;
        }
        char *parent = g_path_get_dirname(folder);
        g_free(folder);
        folder = parent;
    }
}

/* The names of the shares there are, in lower case. */
static GPtrArray *shares(void)
{
    GPtrArray *names = g_ptr_array_new_with_free_func(g_free);
    GDir *dir = g_dir_open(S.directory, 0, NULL);
    for (const char *name; dir && (name = g_dir_read_name(dir));) {
        /* "net" writes a share into a file of its own, ":tmp...", first. */
        char *path = g_build_filename(S.directory, name, NULL);
        if (name[0] != ':' && name[0] != '.' && g_file_test(path, G_FILE_TEST_IS_REGULAR))
            g_ptr_array_add(names, fold(name));
        g_free(path);
    }
    if (dir)
        g_dir_close(dir);
    return names;
}

static bool has_name(GPtrArray *names, const char *name)
{
    for (guint i = 0; i < names->len; i++)
        if (!strcmp(names->pdata[i], name))
            return true;
    return false;
}

/* "net usershare" with ARGUMENTS (NULL at the end). */
static bool net(Refusal *why, ...)
{
    static const struct { const char *text; int code; } errors[] = {
        /* What "net usershare" says, in the C locale. */
        { "already a valid system user name", INVALID_NAME }, { "contains invalid characters", INVALID_NAME },
        { "only sharing directories we own", ACCESS_DENIED }, { "Permission denied", ACCESS_DENIED },
        { "is not a directory", UNKNOWN_DIRECTORY }, { "cannot stat path", UNKNOWN_DIRECTORY },
        { "unable to remove usershare", NAME_NOT_FOUND },
        { "usershares are currently disabled", SERVER_NOT_STARTED },
    };
    char **command = strv_new("net", "usershare", NULL);
    va_list arguments;
    va_start(arguments, why);
    for (const char *argument; (argument = va_arg(arguments, const char *));)
        strv_append(&command, argument);
    va_end(arguments);
    char *out, *err;
    int status = run_capture(command, 30, &out, &err);
    g_strfreev(command);
    bool ok = !status;
    if (status == RUN_MISSING)
        refuse(why, SERVER_NOT_STARTED, "Samba is not installed.");
    else if (status == RUN_TIMEOUT)
        refuse(why, UNEXP_NET_ERR, "\"net usershare\" did not end.");
    else if (status) {
        char *message = join_words(err && *err ? err : out ? out : "");
        int code = UNEXP_NET_ERR;
        for (size_t i = 0; i < G_N_ELEMENTS(errors); i++)
            if (strstr(message, errors[i].text)) {
                code = errors[i].code;
                break;
            }
        refuse(why, code, "%s", message);
        g_free(message);
    }
    g_free(out);
    g_free(err);
    return ok;
}

/* Samba's services: Debian's smbd and nmbd, smb and nmb on Arch Linux and Fedora. */
static const char *samba_unit(bool nmb)
{
    static const char *const debian[] = { "/usr/lib/systemd/system/smbd.service", "/lib/systemd/system/smbd.service",
                                          "/etc/systemd/system/smbd.service" };
    for (size_t i = 0; i < sizeof(debian) / sizeof(*debian); i++)
        if (access(debian[i], F_OK) == 0)
            return nmb ? "nmbd.service" : "smbd.service";
    return nmb ? "nmb.service" : "smb.service";
}

/* systemctl VERB UNITS; NULL, or what failed. */
static char *services(const char *verb, bool block, const char *unit, const char *other)
{
    char **command = strv_new("systemctl", "--no-ask-password", NULL);
    if (!block)
        strv_append(&command, "--no-block");
    strv_append(&command, verb);
    strv_append(&command, unit);
    if (other)
        strv_append(&command, other);
    char *out, *err, *failure = NULL;
    int status = run_capture(command, 30, &out, &err);
    g_strfreev(command);
    if (status == RUN_TIMEOUT)
        failure = g_strdup("systemctl did not end");
    else if (status < 0)
        failure = g_strdup(err && *err ? err : "systemctl is not there");
    else if (status) {
        failure = join_words(err ? err : "");
        if (!*failure) {
            g_free(failure);
            failure = g_strdup("systemctl failed");
        }
    }
    g_free(out);
    g_free(err);
    return failure;
}

static bool samba_start(Refusal *why)
{
    char *failure = services("start", true, samba_unit(false), NULL);
    if (failure) {
        refuse(why, SERVER_NOT_STARTED, "Samba does not start (session/samba-setup.c): %s", failure);
        g_free(failure);
        return false;
    }
    /* Windows computers find this one by name through nmbd, which waits for a
     * network before it counts as started. */
    failure = services("start", false, samba_unit(true), NULL);
    if (failure)
        fprintf(stderr, "nmbd: %s\n", failure);
    g_free(failure);
    return true;
}

static void samba_stop(void)
{
    char *failure = services("stop", true, samba_unit(false), samba_unit(true));
    if (failure)
        fprintf(stderr, "Samba stays on: %s\n", failure);
    g_free(failure);
}

/* The entries on the folders above shares: folders in order, each with the
 * names of its shares in lower case. */
typedef struct {
    char *folder;
    GPtrArray *names;
} Folder;

static void folder_free(Folder *folder)
{
    g_free(folder->folder);
    g_ptr_array_free(folder->names, TRUE);
    g_free(folder);
}

static GPtrArray *folders_new(void)
{
    return g_ptr_array_new_with_free_func((GDestroyNotify)folder_free);
}

static Folder *folders_find(GPtrArray *folders, const char *path)
{
    for (guint i = 0; i < folders->len; i++)
        if (!strcmp(((Folder *)folders->pdata[i])->folder, path))
            return folders->pdata[i];
    return NULL;
}

static Folder *folders_add(GPtrArray *folders, const char *path)
{
    Folder *folder = folders_find(folders, path);
    if (!folder) {
        folder = g_new0(Folder, 1);
        folder->folder = g_strdup(path);
        folder->names = g_ptr_array_new_with_free_func(g_free);
        g_ptr_array_add(folders, folder);
    }
    return folder;
}

static void folder_need(Folder *folder, const char *name)
{
    if (!has_name(folder->names, name))
        g_ptr_array_add(folder->names, g_strdup(name));
}

static GPtrArray *folders_load(void)
{
    GPtrArray *folders = folders_new();
    Json *state = json_read_file(S.state, NULL);
    Json *given = state ? json_get(state, "folders") : NULL;
    bool ok = given && given->type == J_OBJECT;
    for (guint i = 0; ok && i < given->keys->len; i++) {
        Json *names = given->items->pdata[i];
        Folder *folder = folders_add(folders, given->keys->pdata[i]);
        g_ptr_array_set_size(folder->names, 0);
        ok = names->type == J_ARRAY;
        for (guint k = 0; names->type == J_ARRAY && k < names->items->len; k++) {
            Json *name = names->items->pdata[k];
            if (name->type == J_STRING)
                g_ptr_array_add(folder->names, g_strdup(name->string));
        }
    }
    if (!ok)
        g_ptr_array_set_size(folders, 0);
    json_free(state);
    return folders;
}

/* The list as json.dump(..., indent=1) wrote it, only the user's to read. */
static bool folders_save(GPtrArray *folders, Refusal *why)
{
    GString *text = g_string_new("{\n \"folders\": {");
    int count = 0;
    for (guint i = 0; i < folders->len; i++) {
        Folder *folder = folders->pdata[i];
        if (!folder->names->len)
            continue;
        g_string_append(text, count++ ? ",\n  " : "\n  ");
        json_quote(text, folder->folder);
        g_string_append(text, ": [");
        for (guint k = 0; k < folder->names->len; k++) {
            g_string_append(text, k ? ",\n   " : "\n   ");
            json_quote(text, folder->names->pdata[k]);
        }
        g_string_append(text, "\n  ]");
    }
    g_string_append(text, count ? "\n }\n}" : "}\n}");
    char *directory = g_path_get_dirname(S.state);
    char *temporary = g_build_filename(directory, ".share-entries.XXXXXX", NULL);
    g_mkdir_with_parents(directory, 0777);
    int file = g_mkstemp(temporary);
    bool ok = file >= 0 && write(file, text->str, text->len) == (ssize_t)text->len;
    if (file >= 0)
        ok = !close(file) && ok;
    ok = ok && !rename(temporary, S.state);
    if (!ok) {
        refuse(why, UNEXP_NET_ERR, "OSError: %s: %s", S.state, g_strerror(errno));
        if (file >= 0)
            unlink(temporary);
    }
    g_free(temporary);
    g_free(directory);
    g_string_free(text, TRUE);
    return ok;
}

static GPtrArray *folders_copy(GPtrArray *folders)
{
    GPtrArray *copy = folders_new();
    for (guint i = 0; i < folders->len; i++) {
        Folder *from = folders->pdata[i], *to = folders_add(copy, from->folder);
        for (guint k = 0; k < from->names->len; k++)
            g_ptr_array_add(to->names, g_strdup(from->names->pdata[k]));
    }
    return copy;
}

static bool let_pass(const char *folder, Refusal *why)
{
    return visitor(why) && acl_set_user(folder, S.visitor, EXECUTE, why);
}

static void take_back(const char *folder)
{
    if (visitor(NULL))
        acl_set_user(folder, S.visitor, 0, NULL);
}

/* At logon: entries of shares that are gone go, and so do those of folders that
 * are private now. The rest are put back where they are not there. */
static void tidy(void)
{
    GPtrArray *folders = folders_load();
    Refusal why = { 0, NULL };
    if (!folders->len) {
        g_ptr_array_free(folders, TRUE);
        return;
    }
    if (!visitor(&why)) {
        fprintf(stderr, "%s\n", why.message);
        g_free(why.message);
        g_ptr_array_free(folders, TRUE);
        return;
    }
    for (guint i = 0; i < folders->len;) {
        Folder *folder = folders->pdata[i];
        for (guint k = 0; k < folder->names->len;) {
            char *share = g_build_filename(S.directory, folder->names->pdata[k], NULL);
            if (g_file_test(share, G_FILE_TEST_EXISTS))
                k++;
            else
                g_ptr_array_remove_index(folder->names, k);
            g_free(share);
        }
        int private = folder->names->len ? is_private(folder->folder, &why) : 0;
        if (private > 0) {
            GString *names = g_string_new(NULL);
            for (guint k = 0; k < folder->names->len; k++)
                g_string_append_printf(names, "%s%s", k ? ", " : "", (char *)folder->names->pdata[k]);
            printf("\"%s\" is private: %s cannot be reached\n", folder->folder, names->str);
            fflush(stdout);
            g_string_free(names, TRUE);
        }
        if (!folder->names->len || private > 0) {
            take_back(folder->folder);
            g_ptr_array_remove_index(folders, i);
            continue;
        }
        if (private < 0 || (acl_can_pass(folder->folder, S.visitor, S.groups, &why) == 0 &&
                            !let_pass(folder->folder, &why))) {
            /* A folder that is gone, or that takes no entry: said, and left as it is. */
            fprintf(stderr, "%s\n", why.message ? why.message : folder->folder);
            g_clear_pointer(&why.message, g_free);
        }
        i++;
    }
    if (!folders_save(folders, &why))
        fprintf(stderr, "%s\n", why.message);
    g_free(why.message);
    g_ptr_array_free(folders, TRUE);
}

static bool check_name(const char *name, Refusal *why)
{
    bool bad = !*name || g_utf8_strlen(name, -1) > 80 || strchr("-.:", name[0]);
    for (const unsigned char *c = (const unsigned char *)name; *c && !bad; c++)
        bad = *c < 32 || strchr(INVALID_CHARS, *c);
    if (!bad)
        return true;
    char *shown = py_repr(name);
    refuse(why, INVALID_NAME, "Not a name for a share: %s", shown);
    g_free(shown);
    return false;
}

/* Puts back what the entries were before a share that failed: the folders
 * GRANTED here lose theirs. */
static void undo(GPtrArray *before, GPtrArray *granted)
{
    for (guint i = 0; i < granted->len; i++)
        if (!folders_find(before, granted->pdata[i]))
            take_back(granted->pdata[i]);
    folders_save(before, NULL);
}

/* Make the request's share and see that Samba runs; the folder's real path. */
static bool add(GHashTable *request, char **reply, Refusal *why)
{
    const char *name = request_text(request, "name"), *given = request_text(request, "path");
    if (!check_name(name, why))
        return false;
    if (given[0] != '/') {
        char *shown = py_repr(given);
        refuse(why, INVALID_PARAMETER, "Not a Linux path: %s", shown);
        g_free(shown);
        return false;
    }
    char *path = realpath(given, NULL);
    if (!path || !g_file_test(path, G_FILE_TEST_IS_DIR)) {
        refuse(why, UNKNOWN_DIRECTORY, "Not a folder: %s", path ? path : given);
        free(path);
        return false;
    }
    char *key = fold(name), *comment = join_words(request_text(request, "comment"));
    GPtrArray *granted = g_ptr_array_new_with_free_func(g_free), *before = folders_load();
    GPtrArray *folders = folders_copy(before);
    bool ok = true;
    int private = 0;
    if (holds_home(path))
        ok = refuse(why, ACCESS_DENIED, "The home folder is not shared, nor a folder it is in: %s", path);
    else if (!visitor(why) || (private = is_private(path, why)) < 0)
        ok = false;
    else if (private)
        ok = refuse(why, ACCESS_DENIED, "%s is private, so it cannot be shared", path);
    /* The folders above the share that visitors cannot pass through yet, and
     * the entries that are there already. */
    char *folder = ok ? g_path_get_dirname(path) : NULL;
    while (ok) {
        int passes = acl_can_pass(folder, S.visitor, S.groups, why);
        struct stat st;
        if (passes < 0)
            ok = false;
        else if (passes) {
            Folder *known = folders_find(folders, folder);
            if (known)
                folder_need(known, key);   /* an entry another share made: this share needs it too */
        } else if ((private = is_private(folder, why)) < 0)
            ok = false;
        else if (private)
            ok = refuse(why, ACCESS_DENIED, "%s is private: visitors cannot pass through it to %s", folder, path);
        else if (stat(folder, &st))
            ok = refuse(why, UNEXP_NET_ERR, "OSError: %s: %s", folder, g_strerror(errno));
        else if (st.st_uid != S.uid)
            ok = refuse(why, ACCESS_DENIED,
                        "%s belongs to another user: visitors cannot pass through it to %s. "
                        "Share a copy in the home folder instead", folder, path);
        else
            g_ptr_array_add(granted, g_strdup(folder));
        if (!ok || !strcmp(folder, "/"))
            break;
        char *parent = g_path_get_dirname(folder);
        g_free(folder);
        folder = parent;
    }
    g_free(folder);
    if (ok) {
        GPtrArray *there = shares();
        bool existed = has_name(there, key), home_granted = false;
        g_ptr_array_free(there, TRUE);
        for (guint i = 0; ok && i < granted->len; i++) {
            ok = let_pass(granted->pdata[i], why);
            if (ok)
                folder_need(folders_add(folders, granted->pdata[i]), key);
            home_granted |= !strcmp(granted->pdata[i], S.home);
        }
        struct stat st = { 0 };
        if (ok && home_granted && (stat(S.home, &st) || (st.st_mode & 07777) != 0710))
            ok = refuse(why, ACCESS_DENIED,
                        "The home folder is %04o, not 0710, so visitors cannot be let through it",
                        (unsigned)(st.st_mode & 07777));
        ok = ok && folders_save(folders, why);
        /* "--": a comment that starts with a dash is no option. */
        ok = ok && net(why, "add", "--", name, path, comment,
                       !strcmp(request_text(request, "writable"), "1") ? EVERYONE ":F" : EVERYONE ":R", "guest_ok=y",
                       NULL);
        if (ok && !samba_start(why)) {
            ok = false;
            if (!existed)
                net(why, "delete", "--", name, NULL);   /* nobody could reach it */
        }
        if (!ok)
            undo(before, granted);
    }
    if (ok)
        *reply = g_strdup(path);
    g_ptr_array_free(folders, TRUE);
    g_ptr_array_free(before, TRUE);
    g_ptr_array_free(granted, TRUE);
    g_free(comment);
    g_free(key);
    free(path);
    return ok;
}

/* Remove the request's share, its entries that nothing else needs, and stop
 * Samba with the last one. */
static bool delete(GHashTable *request, char **reply, Refusal *why)
{
    (void)reply;
    const char *name = request_text(request, "name");
    if (!check_name(name, why) || !net(why, "delete", "--", name, NULL))
        return false;
    char *key = fold(name);
    GPtrArray *folders = folders_load();
    for (guint i = 0; i < folders->len;) {
        Folder *folder = folders->pdata[i];
        for (guint k = 0; k < folder->names->len;) {
            if (!strcmp(folder->names->pdata[k], key))
                g_ptr_array_remove_index(folder->names, k);
            else
                k++;
        }
        if (folder->names->len)
            i++;
        else {
            take_back(folder->folder);
            g_ptr_array_remove_index(folders, i);
        }
    }
    bool ok = folders_save(folders, why);
    g_ptr_array_free(folders, TRUE);
    g_free(key);
    if (!ok)
        return false;
    GPtrArray *left = shares();
    if (!left->len)
        samba_stop();
    g_ptr_array_free(left, TRUE);
    return true;
}

static bool answer(GHashTable *request, char **reply, Refusal *why)
{
    const char *op = request_get(request, "op");
    RequestAnswer operation = !g_strcmp0(op, "add") ? add : !g_strcmp0(op, "delete") ? delete : NULL;
    if (!operation) {
        char *shown = py_repr(op);
        refuse(why, INVALID_PARAMETER, "Unknown request: %s", shown);
        g_free(shown);
        return false;
    }
    /* One at a time: a share made while the last is removed must not find Samba
     * stopped after it. */
    int lock = lock_runtime("win4wine-share");
    bool ok = operation(request, reply, why);
    unlock_runtime(lock);
    return ok;
}

static char *subject(GHashTable *request)
{
    return py_repr(request_get(request, "name"));
}

/* At logon: Samba runs if something is shared. */
static int start(void)
{
    int lock = lock_runtime("win4wine-share");
    tidy();
    GPtrArray *names = shares();
    guint count = names->len;
    /* The shares that are of the home folder or one it is in. */
    for (guint i = 0; i < count; i++) {
        char *file = g_build_filename(S.directory, names->pdata[i], NULL), *text = NULL;
        bool home = false;
        if (g_file_get_contents(file, &text, NULL, NULL)) {
            char **lines = g_strsplit(text, "\n", -1);
            for (char **line = lines; *line && !home; line++)
                home = g_str_has_prefix(*line, "path=") && holds_home(*line + 5);
            g_strfreev(lines);
        }
        if (home)
            printf("\"%s\" shares the home folder, or a folder it is in: stop sharing it\n", (char *)names->pdata[i]);
        fflush(stdout);
        g_free(text);
        g_free(file);
    }
    g_ptr_array_free(names, TRUE);
    Refusal why = { 0, NULL };
    if (count && !samba_start(&why)) {
        fprintf(stderr, "%s\n", why.message);
        return 1;
    }
    unlock_runtime(lock);
    if (count) {
        names = shares();
        printf("Samba started: %u shared\n", names->len);
        g_ptr_array_free(names, TRUE);
    }
    return 0;
}

/* Takes back every entry this made (for samba-setup --undo). */
static int clear(void)
{
    int lock = lock_runtime("win4wine-share");
    GPtrArray *folders = folders_load(), *none = folders_new();
    for (guint i = 0; i < folders->len; i++)
        take_back(((Folder *)folders->pdata[i])->folder);
    Refusal why = { 0, NULL };
    bool ok = folders_save(none, &why);
    if (!ok)
        fprintf(stderr, "%s\n", why.message);
    unlock_runtime(lock);
    return ok ? 0 : 1;
}

int main(int argc, char **argv)
{
    samba_init();
    if (argc >= 4 && !strcmp(argv[1], "--can-pass")) {
        GArray *gids = g_array_new(FALSE, FALSE, sizeof(gid_t));
        for (int i = 4; i < argc; i++) {
            gid_t gid = (gid_t)strtoul(argv[i], NULL, 10);
            g_array_append_val(gids, gid);
        }
        Refusal why = { 0, NULL };
        int passes = acl_can_pass(argv[2], (uid_t)strtoul(argv[3], NULL, 10), gids, &why);
        if (passes < 0)
            fprintf(stderr, "%s\n", why.message);
        return passes > 0 ? 0 : passes ? 2 : 1;
    }
    if (argc == 5 && !strcmp(argv[1], "--set-user")) {
        Refusal why = { 0, NULL };
        if (acl_set_user(argv[2], (uid_t)strtoul(argv[3], NULL, 10), atoi(argv[4]), &why))
            return 0;
        fprintf(stderr, "%s\n", why.message);
        return 1;
    }
    if (argc != 2 || !strcmp(argv[1], "-h") || !strcmp(argv[1], "--help")) {
        fputs("usage: smb-share REQUEST | --start | --clear\n\n"
              "Share folders with Samba's usershares, for XP's Sharing tab. REQUEST is a file\n"
              "of \"key=value\" lines (op=add with name=, path=, comment=, writable=1, or\n"
              "op=delete with name=; result=FILE), deleted as soon as it is read. --start\n"
              "starts Samba if something is shared; --clear takes back the entries on the\n"
              "folders above the shares.\n", stderr);
        return 2;
    }
    if (!strcmp(argv[1], "--start"))
        return start();
    if (!strcmp(argv[1], "--clear"))
        return clear();
    return request_serve(argv[1], answer, subject);
}
