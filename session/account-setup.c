/* Let XP's and Windows 7's User Accounts change this computer's accounts, and XP's Network
 * Connections' Repair clear an interface's neighbour cache. Run as root.
 *
 *   sudo account-setup --user USER           apply it (scripts/setup.sh runs it)
 *   sudo account-setup --user USER --check   exit 1 when it needs applying
 *   sudo account-setup --undo                take it back
 *
 * USER is who logs on to the XP shell. It installs two files:
 *
 * - /usr/local/libexec/win4wine-account: a copy of the program of that name
 *   beside this one (session/account-root.c), owned by root, mode 0755. It is
 *   the only program polkit runs as root for accounts, and it runs only from
 *   there.
 * - /usr/share/polkit-1/actions/org.win4wine.account.policy: the action, which
 *   pkexec may run only as that copy (`exec.path`), only in the active local
 *   session, and only after an administrator's password, which the session's
 *   permission prompt asks for (session/polkit-agent.c). That password then
 *   holds for a few minutes for the same parent process (auth_admin_keep,
 *   session/account.c's keeper).
 *
 * And the same for the Repair (session/network-root.c, session/settings.c
 * neigh-flush): /usr/local/libexec/win4wine-network and
 * /usr/share/polkit-1/actions/org.win4wine.network.policy.
 *
 * An earlier version also wrote
 * /etc/polkit-1/rules.d/50-win4wine-accounts.rules, which let USER change
 * accounts without a password: applying removes it, and so does --undo. USER
 * is still taken, as scripts/setup.sh gives it, and changes nothing.
 *
 * Nothing else changes. Accounts are then changed through session/account.c,
 * which the XP shell's netplwiz calls.
 *
 * For tests: --root DIR stands for /, and --helpers DIR for the folder of this
 * program, where the two programs to install are.
 *
 * bridge-wm/build.sh builds it into .local/bridge/account-setup. */
#define _GNU_SOURCE
#include <errno.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <pwd.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define HELPER "usr/local/libexec/win4wine-account"
#define ACTION "usr/share/polkit-1/actions/org.win4wine.account.policy"
/* An earlier version's rule, which let the changes through without a password. */
#define OLD_RULE "etc/polkit-1/rules.d/50-win4wine-accounts.rules"
#define NETWORK_HELPER "usr/local/libexec/win4wine-network"
#define NETWORK_ACTION "usr/share/polkit-1/actions/org.win4wine.network.policy"

#define POLICY(id, description, description_ja, message, message_ja, path) \
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n" \
    "<!DOCTYPE policyconfig PUBLIC \"-//freedesktop//DTD PolicyKit Policy Configuration 1.0//EN\"\n" \
    " \"http://www.freedesktop.org/standards/PolicyKit/1/policyconfig.dtd\">\n" \
    "<policyconfig>\n" \
    "  <action id=\"" id "\">\n" \
    "    <description>" description "</description>\n" \
    "    <description xml:lang=\"ja\">" description_ja "</description>\n" \
    "    <message>" message "</message>\n" \
    "    <message xml:lang=\"ja\">" message_ja "</message>\n" \
    "    <defaults>\n" \
    "      <allow_any>no</allow_any>\n" \
    "      <allow_inactive>no</allow_inactive>\n" \
    "      <allow_active>auth_admin_keep</allow_active>\n" \
    "    </defaults>\n" \
    "    <annotate key=\"org.freedesktop.policykit.exec.path\">" path "</annotate>\n" \
    "  </action>\n" \
    "</policyconfig>\n"

static const char ACTION_TEXT[] =
    POLICY("org.win4wine.account", "Change user accounts from User Accounts",
           "[ユーザー アカウント] からユーザー アカウントを変更します",
           "Authentication is required to change user accounts", "ユーザー アカウントを変更するには認証が必要です",
           "/usr/local/libexec/win4wine-account");
static const char NETWORK_ACTION_TEXT[] =
    POLICY("org.win4wine.network", "Repair a network connection from Network Connections",
           "[ネットワーク接続] からネットワーク接続を修復します",
           "Authentication is required to repair a network connection", "ネットワーク接続を修復するには認証が必要です",
           "/usr/local/libexec/win4wine-network");

static const char *root_dir = "/";

static char *path_of(const char *name)
{
    return g_build_filename(root_dir, name, NULL);
}

/* NAME, the user who logs on: one that exists and is not root. */
static void check_user(const char *name)
{
    bool ok = (*name >= 'a' && *name <= 'z') || *name == '_';
    for (const char *c = name + (ok ? 1 : 0); ok && *c; c++)
        ok = (*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '_' || *c == '-';
    if (!ok) {
        fprintf(stderr, "Not a user name: '%s'\n", name);
        exit(1);
    }
    struct passwd *entry = getpwnam(name);
    if (!entry) {
        fprintf(stderr, "No user %s\n", name);
        exit(1);
    }
    if (!entry->pw_uid) {
        fputs("The XP shell user must not be root\n", stderr);
        exit(1);
    }
}

/* What a file must hold. */
typedef struct {
    const char *name;
    char *data;
    gsize length;
    int mode;
} Wanted;

/* Each file's path and what it must hold; the two programs are read from HELPERS. */
static void wanted(const char *helpers, Wanted files[4])
{
    static const char *const programs[][2] = { { HELPER, "win4wine-account" }, { NETWORK_HELPER, "win4wine-network" } };
    for (int i = 0; i < 2; i++) {
        char *source = g_build_filename(helpers, programs[i][1], NULL);
        GError *error = NULL;
        files[i * 2] = (Wanted){ programs[i][0], NULL, 0, 0755 };
        if (!g_file_get_contents(source, &files[i * 2].data, &files[i * 2].length, &error)) {
            fprintf(stderr, "%s (bridge-wm/build.sh builds it)\n", error->message);
            exit(1);
        }
        g_free(source);
    }
    files[1] = (Wanted){ ACTION, g_strdup(ACTION_TEXT), strlen(ACTION_TEXT), 0644 };
    files[3] = (Wanted){ NETWORK_ACTION, g_strdup(NETWORK_ACTION_TEXT), strlen(NETWORK_ACTION_TEXT), 0644 };
}

static bool holds(const Wanted *file)
{
    char *path = path_of(file->name), *data = NULL;
    gsize length = 0;
    bool same = g_file_get_contents(path, &data, &length, NULL) && length == file->length &&
                !memcmp(data, file->data, length);
    g_free(data);
    g_free(path);
    return same;
}

/* Whether the earlier version's rule is there, or may be: only root can look. */
static bool old_rule(void)
{
    char *path = path_of(OLD_RULE);
    struct stat st;
    bool there = !lstat(path, &st) || errno != ENOENT;
    g_free(path);
    return there;
}

static bool needed(const Wanted files[4])
{
    bool need = old_rule();
    for (int i = 0; i < 4; i++)
        need |= !holds(&files[i]);
    return need;
}

/* The data into the file in one piece, with its mode. */
static void write_file(const Wanted *file)
{
    char *path = path_of(file->name), *folder = g_path_get_dirname(path), *name = g_path_get_basename(path);
    char *temporary = g_strdup_printf("%s/.%s.new", folder, name);
    GError *error = NULL;
    g_mkdir_with_parents(folder, 0755);
    if (!g_file_set_contents_full(temporary, file->data, file->length, G_FILE_SET_CONTENTS_NONE, file->mode, &error)) {
        fprintf(stderr, "%s\n", error->message);
        exit(1);
    }
    if (chmod(temporary, file->mode) || rename(temporary, path)) {
        fprintf(stderr, "%s: %s\n", path, g_strerror(errno));
        unlink(temporary);
        exit(1);
    }
    g_free(temporary);
    g_free(name);
    g_free(folder);
    g_free(path);
}

/* Remove the old rule and write the files that differ; whether it changed anything. */
static bool apply(const Wanted files[4])
{
    bool changed = old_rule();
    char *rule = path_of(OLD_RULE);
    if (unlink(rule) && errno != ENOENT) {
        fprintf(stderr, "%s: %s\n", rule, g_strerror(errno));
        exit(1);
    }
    g_free(rule);
    for (int i = 0; i < 4; i++)
        if (!holds(&files[i])) {
            write_file(&files[i]);
            changed = true;
        }
    return changed;
}

static void undo(void)
{
    static const char *const names[] = { HELPER, ACTION, NETWORK_HELPER, NETWORK_ACTION, OLD_RULE };
    for (size_t i = 0; i < G_N_ELEMENTS(names); i++) {
        char *path = path_of(names[i]);
        if (unlink(path) && errno != ENOENT) {
            fprintf(stderr, "%s: %s\n", path, g_strerror(errno));
            exit(1);
        }
        g_free(path);
    }
}

int main(int argc, char **argv)
{
    gboolean check = FALSE, take_back = FALSE;
    char *user = NULL, *root = NULL, *helpers = NULL;
    GOptionEntry entries[] = {
        { "check", 0, 0, G_OPTION_ARG_NONE, &check, "exit 1 when it needs applying", NULL },
        { "undo", 0, 0, G_OPTION_ARG_NONE, &take_back, "take it back", NULL },
        { "user", 0, 0, G_OPTION_ARG_STRING, &user, "who logs on to the XP shell", "USER" },
        { "root", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &root, NULL, NULL },
        { "helpers", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &helpers, NULL, NULL },
        { NULL, 0, 0, 0, NULL, NULL, NULL },
    };
    GOptionContext *context = g_option_context_new(NULL);
    g_option_context_set_summary(context, "Let XP's and Windows 7's User Accounts change this computer's accounts, and XP's Network\n"
                                          "Connections' Repair clear an interface's neighbour cache. Run as root.");
    g_option_context_add_main_entries(context, entries, NULL);
    GError *error = NULL;
    if (!g_option_context_parse(context, &argc, &argv, &error) || argc != 1 || (check && take_back)) {
        fprintf(stderr, "%s\nusage: account-setup --user USER [--check] | --undo\n", error ? error->message : "");
        return 2;
    }
    if (root)
        root_dir = root;
    if (take_back) {
        undo();
        puts("Accounts: win4wine-account, win4wine-network and their polkit actions removed");
        return 0;
    }
    if (!user) {
        fputs("account-setup: --user is needed\n", stderr);
        return 2;
    }
    check_user(user);
    if (!helpers) {
        char *self = g_file_read_link("/proc/self/exe", NULL);
        helpers = g_path_get_dirname(self ? self : ".");
        g_free(self);
    }
    Wanted files[4];
    wanted(helpers, files);
    if (check)
        return needed(files) ? 1 : 0;
    if (!strcmp(root_dir, "/") && geteuid()) {
        fputs("Run this as root\n", stderr);
        return 1;
    }
    if (!apply(files)) {
        puts("Accounts: set up already");
        return 0;
    }
    /* polkit reads its rules and actions again on its own: nothing to restart. */
    puts("Accounts: User Accounts changes accounts, and Network Connections repairs a connection, "
         "after an administrator's password");
    return 0;
}
