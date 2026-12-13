/* Set Samba up for XP's folder sharing. Run as root.
 *
 *   sudo samba-setup --user USER           apply it (scripts/setup.sh runs it)
 *   sudo samba-setup --user USER --check   exit 1 when it needs applying
 *   sudo samba-setup --undo                take it back
 *
 * USER is who logs on to the XP shell. It changes:
 *
 * - /etc/samba/smb.conf: Debian's [homes], [printers] and [print$] are switched
 *   off, their lines commented and marked, and a marked block at the end of
 *   [global] lets guests in and has every visitor, a guest or one who logs on
 *   with a password, act as the account win4wine-net ("force user"), as XP's
 *   Simple File Sharing treats every visitor alike. Visitors act as their own
 *   account, not as USER, so that "private" holds on the network: a folder that
 *   is private to USER is closed to the visitors too. Only folders shared from
 *   XP (usershares) are then reachable, read-only unless "Allow network users
 *   to change my files" was ticked, and only through the folders above them
 *   that session/smb-share.c lets win4wine-net pass. Files and folders whose
 *   names start with a dot are out of visitors' reach ("veto files"): keys,
 *   passwords and settings are in them. Visitors cannot set extended attributes
 *   ("ea support = no"), so none can store an access list for Wine
 *   (user.wine.dacl); DOS attributes still work. The guest account stays
 *   Debian's: were it win4wine-net, Samba would take its files for the guest's,
 *   and nobody could overwrite them. The file as it was before the first change
 *   is kept as smb.conf.win4wine-orig.
 * - The account win4wine-net, when it does not exist: a system account with its
 *   own group, no home folder and no login shell. It has only its own group,
 *   and the program stops, changing nothing, when it has any other.
 * - /etc/polkit-1/rules.d/50-win4wine-samba.rules: USER, in the active local
 *   session, may start and stop smbd and nmbd, and nothing else.
 * - smbd and nmbd no longer start at boot: the session runs them while
 *   something is shared (session/smb-share.c).
 *
 * The user also has to be in the group sambashare, which setup.sh sees to.
 *
 * The block and the rule that the Python version of this program wrote
 * (session/samba_setup.py) are taken for its own and written anew.
 *
 * For tests: --root DIR stands for /, where no account is made and no service
 * is touched, unless --passwd and --group name the files the account is looked
 * up in, with --useradd PROGRAM to make it; --testparm PROGRAM checks the new
 * smb.conf in place of testparm. --configure USER and --restore write what they
 * make of the smb.conf on the input, and --rule USER writes the polkit rule.
 *
 * bridge-wm/build.sh builds it into .local/bridge/samba-setup. */
#define _GNU_SOURCE
#include <errno.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <grp.h>
#include <pwd.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define BEGIN "# win4wine: begin (session/samba-setup.c)"
/* Any version's: the Python one named its own file. */
#define BEGIN_ANY "# win4wine: begin"
/* The account visitors act as (session/smb-share.c uses it too). */
#define VISITOR "win4wine-net"
#define END "# win4wine: end"
#define OFF "#win4wine# "

/* The block for [global]. */
static const char *const SETTINGS[] = {
    BEGIN,
    "    force user = " VISITOR,
    /* A file a visitor makes belongs to the owner of the folder it is in, so the user can change and delete it. */
    "    inherit owner = unix only",
    "    create mask = 0666",
    "    directory mask = 0777",
    /* Only what visitors can read is listed: what they cannot read stays hidden. */
    "    hide unreadable = yes",
    "    wide links = no",
    /* Visitors cannot store extended attributes, so none can store an access list for Wine
     * (user.wine.dacl). DOS attributes such as Hidden still work without them. */
    "    ea support = no",
    "    map to guest = bad user",
    "    usershare allow guests = yes",
    "    usershare max shares = 100",
    "    veto files = /.*/",
    "    load printers = no",
    "    disable spoolss = yes",
    END,
};

static G_GNUC_NORETURN void stop(const char *format, ...) G_GNUC_PRINTF(1, 2);
static void stop(const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    vfprintf(stderr, format, arguments);
    va_end(arguments);
    fputc('\n', stderr);
    exit(1);
}

/* TEXT's lines, as Python's split: no text is one empty line. */
static char **split_lines(const char *text)
{
    if (!*text) {
        char **lines = g_new0(char *, 2);
        lines[0] = g_strdup("");
        return lines;
    }
    return g_strsplit(text, "\n", -1);
}

/* smb.conf's TEXT without the changes made here. */
static char *restore(const char *text)
{
    char **lines = split_lines(text);
    GPtrArray *kept = g_ptr_array_new();
    bool inside = false;
    for (char **line = lines; *line; line++) {
        if (g_str_has_prefix(*line, BEGIN_ANY))
            inside = true;
        else if (inside)
            inside = strcmp(*line, END) != 0;
        else
            g_ptr_array_add(kept, g_str_has_prefix(*line, OFF) ? *line + strlen(OFF) : *line);
    }
    g_ptr_array_add(kept, NULL);
    char *result = g_strjoinv("\n", (char **)kept->pdata);
    g_ptr_array_free(kept, TRUE);
    g_strfreev(lines);
    return result;
}

/* The section a line opens ("[name]" after white space), in lower case, or NULL. */
static char *header(const char *line)
{
    while (g_ascii_isspace(*line))
        line++;
    const char *end = *line == '[' ? strchr(line, ']') : NULL;
    if (!end)
        return NULL;
    char *name = g_strstrip(g_strndup(line + 1, end - line - 1)), *lower = g_utf8_strdown(name, -1);
    g_free(name);
    return lower;
}

static bool blank(const char *line)
{
    while (g_ascii_isspace(*line))
        line++;
    return !*line;
}

static bool switched_off(const char *section)
{
    return section && (!strcmp(section, "homes") || !strcmp(section, "printers") || !strcmp(section, "print$"));
}

/* smb.conf's TEXT with the changes, whatever it had of them. */
static char *configure(const char *text)
{
    char *plain = restore(text), **lines = split_lines(plain), *section = NULL;
    GPtrArray *out = g_ptr_array_new_with_free_func(g_free);
    bool placed = false;
    for (char **line = lines; *line; line++) {
        char *opened = header(*line);
        if (opened) {
            if (section && !strcmp(section, "global")) {
                for (size_t i = 0; i < G_N_ELEMENTS(SETTINGS); i++)
                    g_ptr_array_add(out, g_strdup(SETTINGS[i]));
                placed = true;
            }
            g_free(section);
            section = opened;
        }
        g_ptr_array_add(out, switched_off(section) && !blank(*line) ? g_strconcat(OFF, *line, NULL)
                                                                     : g_strdup(*line));
    }
    if (!placed) {
        /* [global] ends with the file, or there is none: after what is there. */
        guint end = out->len && !*(char *)out->pdata[out->len - 1] ? out->len - 1 : out->len;
        if (!(section && !strcmp(section, "global")))
            g_ptr_array_insert(out, end++, g_strdup("[global]"));
        for (size_t i = 0; i < G_N_ELEMENTS(SETTINGS); i++)
            g_ptr_array_insert(out, end++, g_strdup(SETTINGS[i]));
    }
    g_ptr_array_add(out, NULL);
    char *result = g_strjoinv("\n", (char **)out->pdata);
    g_ptr_array_free(out, TRUE);
    g_free(section);
    g_strfreev(lines);
    g_free(plain);
    return result;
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

static char *polkit_rule(const char *user)
{
    return g_strdup_printf(
        "// win4wine (session/samba-setup.c): XP's folder sharing starts Samba while\n"
        "// something is shared, and stops it after.\n"
        "polkit.addRule(function(action, subject) {\n"
        "    if (action.id == \"org.freedesktop.systemd1.manage-units\" &&\n"
        "        (action.lookup(\"unit\") == \"%s\" || action.lookup(\"unit\") == \"%s\") &&\n"
        "        (action.lookup(\"verb\") == \"start\" || action.lookup(\"verb\") == \"stop\") &&\n"
        "        subject.user == \"%s\" && subject.local && subject.active) {\n"
        "        return polkit.Result.YES;\n"
        "    }\n"
        "});\n", samba_unit(false), samba_unit(true), user);
}

/* NAME, the user who logs on: one that exists and is not root. */
static void check_user(const char *name)
{
    bool ok = (*name >= 'a' && *name <= 'z') || *name == '_';
    for (const char *c = name + (ok ? 1 : 0); ok && *c; c++)
        ok = (*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '_' || *c == '-';
    if (!ok)
        stop("Not a user name: '%s'", name);
    struct passwd *entry = getpwnam(name);
    if (!entry)
        stop("No user %s", name);
    if (!entry->pw_uid)
        stop("Guests must not act as root");
}

/* The files, and the account visitors act as ----------------------------------- */

static char *conf, *original, *rule;
static bool with_visitor;                /* the account is looked at, and made */
static char *passwd_file, *group_file;   /* in place of the system's, for tests */
static char *useradd = "useradd", *testparm;

/* The visitor's account: whether there is one, with its uid and group. */
static bool visitor(uid_t *uid, gid_t *gid)
{
    struct passwd *entry = NULL;
    if (passwd_file) {
        FILE *file = fopen(passwd_file, "re");
        while (file && (entry = fgetpwent(file)) && strcmp(entry->pw_name, VISITOR))
            ;
        if (entry) {
            *uid = entry->pw_uid;
            *gid = entry->pw_gid;
        }
        if (file)
            fclose(file);
        return entry != NULL;
    }
    if (!(entry = getpwnam(VISITOR)))
        return false;
    *uid = entry->pw_uid;
    *gid = entry->pw_gid;
    return true;
}

static int run(char **argv)
{
    int status = -1;
    GError *error = NULL;
    if (!g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL, &status, &error)) {
        fprintf(stderr, "%s\n", error->message);
        g_error_free(error);
        return -1;
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : 255;
}

static void create_visitor(void)
{
    char *argv[] = { useradd, "--system", "--user-group", "--no-create-home", "--home-dir", "/nonexistent",
                     "--shell", "/usr/sbin/nologin", "--comment", "win4wine network visitors", VISITOR, NULL };
    if (run(argv))
        stop("The account %s could not be made", VISITOR);
}

/* The account has its own group and no other: stop, changing nothing, when it has more. */
static void check_visitor(void)
{
    uid_t uid;
    gid_t gid;
    if (!visitor(&uid, &gid))
        stop("There is no account %s", VISITOR);
    GString *others = g_string_new(NULL);
    if (group_file) {
        FILE *file = fopen(group_file, "re");
        for (struct group *entry; file && (entry = fgetgrent(file));)
            for (char **member = entry->gr_mem; entry->gr_gid != gid && member && *member; member++)
                if (!strcmp(*member, VISITOR))
                    g_string_append_printf(others, "%s%u", others->len ? ", " : "", (unsigned)entry->gr_gid);
        if (file)
            fclose(file);
    } else {
        int count = 64;
        gid_t *groups = g_new(gid_t, count);
        if (getgrouplist(VISITOR, gid, groups, &count) < 0) {
            groups = g_renew(gid_t, groups, count);
            getgrouplist(VISITOR, gid, groups, &count);
        }
        for (int i = 0; i < count; i++)
            if (groups[i] != gid)
                g_string_append_printf(others, "%s%u", others->len ? ", " : "", (unsigned)groups[i]);
        g_free(groups);
    }
    if (others->len)
        stop("%s is in other groups (%s): it is not changed; make it an account of its own, or give it no visitors",
             VISITOR, others->str);
    g_string_free(others, TRUE);
}

/* TEXT into PATH in one piece, if the new file passes testparm where CHECKED. */
static void write_file(const char *path, const char *text, bool checked)
{
    char *folder = g_path_get_dirname(path), *name = g_path_get_basename(path);
    char *temporary = g_strdup_printf("%s/.%s.XXXXXX", folder, name);
    g_mkdir_with_parents(folder, 0755);
    int file = g_mkstemp(temporary);
    size_t length = strlen(text);
    if (file < 0 || write(file, text, length) != (ssize_t)length || fchmod(file, 0644) || close(file)) {
        int reason = errno;
        if (file >= 0)
            unlink(temporary);
        stop("%s: %s", path, g_strerror(reason));
    }
    if (checked && testparm) {
        char *argv[] = { testparm, "-s", temporary, NULL }, *err = NULL;
        int status = -1;
        if (!g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL, NULL, NULL, NULL, &err,
                          &status, NULL) || status) {
            size_t size = err ? strlen(err) : 0;
            unlink(temporary);
            stop("testparm refuses the new smb.conf:\n%s", err ? err + (size > 2000 ? size - 2000 : 0) : "");
        }
        g_free(err);
    }
    if (rename(temporary, path)) {
        int reason = errno;
        unlink(temporary);
        stop("%s: %s", path, g_strerror(reason));
    }
    g_free(temporary);
    g_free(name);
    g_free(folder);
}

static char *current(void)
{
    char *text = NULL;
    GError *error = NULL;
    if (!g_file_get_contents(conf, &text, NULL, &error))
        stop("%s (is samba installed?)", error->message);
    return text;
}

static bool needed(const char *user)
{
    char *text = current(), *wanted = configure(text), *have = NULL, *want_rule = polkit_rule(user);
    uid_t uid;
    gid_t gid;
    bool need = strcmp(wanted, text) != 0 || !g_file_get_contents(rule, &have, NULL, NULL) ||
                strcmp(have, want_rule) != 0 || (with_visitor && !visitor(&uid, &gid));
    g_free(want_rule);
    g_free(have);
    g_free(wanted);
    g_free(text);
    return need;
}

/* Write the changes; whether any file changed. */
static bool apply(const char *user)
{
    uid_t uid;
    gid_t gid;
    if (with_visitor && !visitor(&uid, &gid))
        create_visitor();
    if (with_visitor)
        check_visitor();
    if (!needed(user))
        return false;
    char *text = current(), *plain = restore(text), *wanted = configure(text), *want_rule = polkit_rule(user);
    if (!g_file_test(original, G_FILE_TEST_EXISTS) && !strcmp(plain, text))
        write_file(original, text, false);
    write_file(conf, wanted, true);
    write_file(rule, want_rule, false);
    g_free(want_rule);
    g_free(wanted);
    g_free(plain);
    g_free(text);
    return true;
}

static void undo(void)
{
    char *text = current(), *plain = restore(text);
    write_file(conf, plain, false);
    if (unlink(rule) && errno != ENOENT)
        stop("%s: %s", rule, g_strerror(errno));
    g_free(plain);
    g_free(text);
}

static char *input(void)
{
    GString *text = g_string_new(NULL);
    char chunk[4096];
    for (size_t n; (n = fread(chunk, 1, sizeof(chunk), stdin));)
        g_string_append_len(text, chunk, n);
    return g_string_free(text, FALSE);
}

int main(int argc, char **argv)
{
    gboolean check = FALSE, take_back = FALSE, only_restore = FALSE;
    char *user = NULL, *root = NULL, *only_configure = NULL, *only_rule = NULL, *given_useradd = NULL;
    GOptionEntry entries[] = {
        { "check", 0, 0, G_OPTION_ARG_NONE, &check, "exit 1 when it needs applying", NULL },
        { "undo", 0, 0, G_OPTION_ARG_NONE, &take_back, "take it back", NULL },
        { "user", 0, 0, G_OPTION_ARG_STRING, &user, "who logs on to the XP shell", "USER" },
        { "root", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &root, NULL, NULL },
        { "passwd", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &passwd_file, NULL, NULL },
        { "group", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &group_file, NULL, NULL },
        { "useradd", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &given_useradd, NULL, NULL },
        { "testparm", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &testparm, NULL, NULL },
        { "configure", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &only_configure, NULL, NULL },
        { "restore", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_NONE, &only_restore, NULL, NULL },
        { "rule", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &only_rule, NULL, NULL },
        { NULL, 0, 0, 0, NULL, NULL, NULL },
    };
    GOptionContext *context = g_option_context_new(NULL);
    g_option_context_set_summary(context, "Set Samba up for XP's folder sharing. Run as root.");
    g_option_context_add_main_entries(context, entries, NULL);
    GError *error = NULL;
    if (!g_option_context_parse(context, &argc, &argv, &error) || argc != 1 || (check && take_back)) {
        fprintf(stderr, "%s\nusage: samba-setup --user USER [--check] | --undo\n", error ? error->message : "");
        return 2;
    }
    if (only_configure || only_restore) {
        char *text = input(), *made = only_restore ? restore(text) : configure(text);
        fputs(made, stdout);
        return 0;
    }
    if (only_rule) {
        fputs(polkit_rule(only_rule), stdout);
        return 0;
    }
    bool system = !root || !strcmp(root, "/");
    conf = g_build_filename(root ? root : "/", "etc/samba/smb.conf", NULL);
    original = g_strconcat(conf, ".win4wine-orig", NULL);
    rule = g_build_filename(root ? root : "/", "etc/polkit-1/rules.d/50-win4wine-samba.rules", NULL);
    /* The account is made on this computer only, or where a test gives one. */
    with_visitor = system || passwd_file;
    if (given_useradd)
        useradd = given_useradd;
    if (!testparm)
        testparm = g_find_program_in_path("testparm");
    if (take_back) {
        undo();
        puts("Samba: smb.conf restored and the polkit rule removed. The account " VISITOR
             " stays: \".local/bridge/smb-share --clear\", then \"userdel " VISITOR "\", remove it");
    } else {
        if (!user) {
            fputs("samba-setup: --user is needed\n", stderr);
            return 2;
        }
        check_user(user);
        if (check)
            return needed(user) ? 1 : 0;
        if (system && geteuid())
            stop("Run this as root");
        if (!apply(user)) {
            puts("Samba: set up already");
            return 0;
        }
        puts("Samba: only folders shared from XP, every visitor acts as " VISITOR);
    }
    fflush(stdout);
    char *systemctl = g_find_program_in_path("systemctl"), *net = g_find_program_in_path("net");
    if (system && systemctl) {
        /* Not at boot; a running one takes the new settings. */
        char *disable[] = { systemctl, "disable", (char *)samba_unit(false), (char *)samba_unit(true), NULL };
        char *restart[] = { systemctl, "try-restart", (char *)samba_unit(false), (char *)samba_unit(true), NULL };
        run(disable);
        run(restart);
    }
    if (system && net) {
        /* Samba remembers which Windows identity each Linux user has, the guest
         * account's being the guest's: forget it, or files keep that owner. */
        char *flush[] = { net, "cache", "flush", NULL };
        run(flush);
    }
    return 0;
}
