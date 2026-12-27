/* Whether Wine updates a prefix when its next program starts there, for the
 * session (session/supervisor.c) and win4wine-wine (session/wine.c).
 *
 * .update-timestamp has the time of the wine.inf the prefix was last updated
 * from, or "disable". While w4w updates a prefix (shellprefix.UpdateWine) it
 * says "disable:w4w-update", and still does after an update that was cut
 * off: Wine does not update by itself then. The same as w4w's
 * shellprefix.WineOutdated, which w4w wine-update goes by. */
#include "prefix-update.h"

#include <glib.h>
#include <string.h>
#include <sys/stat.h>

PrefixUpdate prefix_update(const char *wine, const char *prefix)
{
    char *bin = g_path_get_dirname(wine), *root = g_path_get_dirname(bin);
    char *inf = g_build_filename(root, "share/wine/wine.inf", NULL);
    char *file = g_build_filename(prefix, ".update-timestamp", NULL), *text = NULL;
    struct stat info;
    PrefixUpdate state = PREFIX_CURRENT;
    /* A Wine without an installed wine.inf (a build tree) keeps its own record. */
    if (!stat(inf, &info) && S_ISREG(info.st_mode)) {
        if (!g_file_get_contents(file, &text, NULL, NULL))
            state = PREFIX_OUTDATED;
        else if (g_str_has_prefix(text, "disable")) {
            if (!strcmp(g_strstrip(text), "disable:w4w-update"))
                state = PREFIX_UPDATING;
        } else {
            char *time = g_strdup_printf("%" G_GINT64_FORMAT, (gint64)info.st_mtime);
            if (strcmp(g_strstrip(text), time))
                state = PREFIX_OUTDATED;
            g_free(time);
        }
    }
    g_free(text);
    g_free(file);
    g_free(inf);
    g_free(root);
    g_free(bin);
    return state;
}
