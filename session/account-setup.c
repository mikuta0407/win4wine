/* Let XP's and Windows 7's User Accounts change this computer's accounts, XP's Network
 * Connections' Repair clear an interface's neighbour cache, and win4wine's settings tool
 * update win4wine and choose the login screen. Run as root.
 *
 *   sudo account-setup --user USER           apply it (scripts/setup.sh runs it)
 *   sudo account-setup --user USER --check   exit 1 when it needs applying
 *   sudo account-setup --undo                take it back
 *   ... --retain-xp-insecure-behaviors       with the first two: accounts may also
 *                                            log on without a password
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
 * And for the settings tool (session/setup-root.c): /usr/local/libexec/win4wine-setup-root
 * and /usr/share/polkit-1/actions/org.win4wine.setup.policy. Its update asks for the
 * password each time; choosing among the installed login screens asks for none.
 *
 * With --retain-xp-insecure-behaviors (the same option of scripts/setup.sh) it
 * also makes /etc/win4wine/retain-xp-insecure-behaviors, which keeps XP behaviour
 * that is insecure: with it win4wine-account lets a new account log on without a
 * password and takes a password away, and greeter/textedit.c undoes changes to a
 * password. It stays when this runs again without the option, as an update does;
 * deleting the file, or --undo, ends it.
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
 * program, where the programs to install are.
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

#include "user-name.h"

#define HELPER "usr/local/libexec/win4wine-account"
#define ACTION "usr/share/polkit-1/actions/org.win4wine.account.policy"
/* An earlier version's rule, which let the changes through without a password. */
#define OLD_RULE "etc/polkit-1/rules.d/50-win4wine-accounts.rules"
#define NETWORK_HELPER "usr/local/libexec/win4wine-network"
#define NETWORK_ACTION "usr/share/polkit-1/actions/org.win4wine.network.policy"
#define SETUP_HELPER "usr/local/libexec/win4wine-setup-root"
#define SETUP_ACTION "usr/share/polkit-1/actions/org.win4wine.setup.policy"
/* Keep XP behaviour that is insecure (session/account-root.c RETAIN_XP_INSECURE). */
#define RETAIN "etc/win4wine/retain-xp-insecure-behaviors"
#define RETAIN_TEXT "Keep XP behaviour that is insecure: accounts without a password can log on,\n" \
    "and Ctrl+Z brings back a password that was cleared on the logon and lock screens.\n" \
    "Delete this file to end that.\n"
/* What win4wine-account writes for the logon screens. */
#define LOCKED_LIST "etc/win4wine/no-password-yet"
#define PROGRAMS 3
#define FILES (PROGRAMS * 2)

/* One action: ACTIVE is what the active local session needs, MORE further annotations. */
#define ONE_ACTION(id, description, description_ja, message, message_ja, active, path, more) \
    "  <action id=\"" id "\">\n" \
    "    <description>" description "</description>\n" \
    "    <description xml:lang=\"ja\">" description_ja "</description>\n" \
    "    <message>" message "</message>\n" \
    "    <message xml:lang=\"ja\">" message_ja "</message>\n" \
    "    <defaults>\n" \
    "      <allow_any>no</allow_any>\n" \
    "      <allow_inactive>no</allow_inactive>\n" \
    "      <allow_active>" active "</allow_active>\n" \
    "    </defaults>\n" \
    "    <annotate key=\"org.freedesktop.policykit.exec.path\">" path "</annotate>\n" more \
    "  </action>\n"

#define POLICY_FILE(actions) \
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n" \
    "<!DOCTYPE policyconfig PUBLIC \"-//freedesktop//DTD PolicyKit Policy Configuration 1.0//EN\"\n" \
    " \"http://www.freedesktop.org/standards/PolicyKit/1/policyconfig.dtd\">\n" \
    "<policyconfig>\n" actions "</policyconfig>\n"

#define POLICY(id, description, description_ja, message, message_ja, path) \
    POLICY_FILE(ONE_ACTION(id, description, description_ja, message, message_ja, "auth_admin_keep", path, ""))

/* pkexec takes the action whose first argument is the one it is given. */
#define ARGUMENT(text) "    <annotate key=\"org.freedesktop.policykit.exec.argv1\">" text "</annotate>\n"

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
static const char SETUP_ACTION_TEXT[] = POLICY_FILE(
    ONE_ACTION("org.win4wine.setup", "Update win4wine or add a shell", "win4wine の更新とシェルの追加をします",
               "Authentication is required to update win4wine or add a shell",
               "win4wine の更新とシェルの追加には認証が必要です",
               "auth_admin", "/usr/local/libexec/win4wine-setup-root", ARGUMENT("broker"))
    ONE_ACTION("org.win4wine.login-screen", "Choose the shell of the next login", "次のログインで使うシェルを選びます",
               "Authentication is required to change the login screen", "ログイン画面を変更するには認証が必要です",
               "yes", "/usr/local/libexec/win4wine-setup-root", ARGUMENT("login-screen")));

static const char *root_dir = "/";

static char *path_of(const char *name)
{
    return g_build_filename(root_dir, name, NULL);
}

/* NAME, the user who logs on: one that exists and is not root. */
static void check_user(const char *name)
{
    if (!user_name_ok(name)) {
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

/* Each file's path and what it must hold; the programs are read from HELPERS. */
static void wanted(const char *helpers, Wanted files[FILES])
{
    static const char *const programs[PROGRAMS][2] = {
        { HELPER, "win4wine-account" }, { NETWORK_HELPER, "win4wine-network" }, { SETUP_HELPER, "win4wine-setup-root" },
    };
    for (int i = 0; i < PROGRAMS; i++) {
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
    files[5] = (Wanted){ SETUP_ACTION, g_strdup(SETUP_ACTION_TEXT), strlen(SETUP_ACTION_TEXT), 0644 };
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

static bool needed(const Wanted files[FILES])
{
    bool need = old_rule();
    for (int i = 0; i < FILES; i++)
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
static bool apply(const Wanted files[FILES])
{
    bool changed = old_rule();
    char *rule = path_of(OLD_RULE);
    if (unlink(rule) && errno != ENOENT) {
        fprintf(stderr, "%s: %s\n", rule, g_strerror(errno));
        exit(1);
    }
    g_free(rule);
    for (int i = 0; i < FILES; i++)
        if (!holds(&files[i])) {
            write_file(&files[i]);
            changed = true;
        }
    return changed;
}

static void undo(void)
{
    static const char *const names[] = { HELPER, ACTION, NETWORK_HELPER, NETWORK_ACTION, SETUP_HELPER, SETUP_ACTION,
                                         OLD_RULE, RETAIN, LOCKED_LIST };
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
    gboolean check = FALSE, take_back = FALSE, retain = FALSE;
    char *user = NULL, *root = NULL, *helpers = NULL;
    GOptionEntry entries[] = {
        { "check", 0, 0, G_OPTION_ARG_NONE, &check, "exit 1 when it needs applying", NULL },
        { "undo", 0, 0, G_OPTION_ARG_NONE, &take_back, "take it back", NULL },
        { "retain-xp-insecure-behaviors", 0, 0, G_OPTION_ARG_NONE, &retain,
          "keep XP behaviour that is insecure: accounts without a password can log on", NULL },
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
    if (!g_option_context_parse(context, &argc, &argv, &error) || argc != 1 || (take_back && (check || retain))) {
        fprintf(stderr, "%s\nusage: account-setup --user USER [--check] [--retain-xp-insecure-behaviors] | --undo\n", error ? error->message : "");
        return 2;
    }
    if (root)
        root_dir = root;
    if (take_back) {
        undo();
        puts("Accounts: win4wine-account, win4wine-network, win4wine-setup-root and their polkit actions removed");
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
    Wanted files[FILES];
    wanted(helpers, files);
    Wanted retained = { RETAIN, g_strdup(RETAIN_TEXT), strlen(RETAIN_TEXT), 0644 };
    if (retain && holds(&retained))
        retain = FALSE;
    if (check)
        return needed(files) || retain ? 1 : 0;
    if (!strcmp(root_dir, "/") && geteuid()) {
        fputs("Run this as root\n", stderr);
        return 1;
    }
    if (retain) {
        write_file(&retained);
        puts("Accounts: XP's insecure behaviour is kept: they may log on without a password (/" RETAIN ")");
    }
    if (!apply(files) && !retain) {
        puts("Accounts: set up already");
        return 0;
    }
    /* polkit reads its rules and actions again on its own: nothing to restart. */
    puts("Accounts: User Accounts changes accounts, Network Connections repairs a connection, "
         "and win4wine's settings update it, after an administrator's password");
    return 0;
}
