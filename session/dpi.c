/* The shell's DPI (LogPixels) and font smoothing, and the matching settings
 * for Linux applications.
 *
 * XP scales text and metrics with LogPixels and keeps 32x32 icons; Linux
 * toolkits follow Xft.dpi for their text the same way. GTK on X11 scales its
 * widgets only by whole factors, so from 192 DPI on it doubles them and keeps
 * the text at Xft.dpi; it learns the factor from XSETTINGS (session/xsettings.c).
 * Qt 6 scales everything by Xft.dpi, Qt 5 when it is asked to. With XP's ClearType, Linux applications
 * get subpixel rendering in XP's RGB order too (Xft.rgba and fontconfig).
 *
 * The X resources written here also give xterm the clipboard's keys. */
#include "dpi.h"
#include "w4w.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DESKTOP "Control Panel\\Desktop"
#define FONTS "System\\ControlSet001\\Hardware Profiles\\Current\\Software\\Fonts"

static const RegValue *value(GPtrArray **keys, const char *prefix, const char *hive, const char *key,
                             const char *name)
{
    char *file = g_build_filename(prefix, hive, NULL);
    *keys = reg_read(file, key, false);
    g_free(file);
    return reg_find(*keys, key, name);
}

static long dword(const char *prefix, const char *hive, const char *key)
{
    GPtrArray *keys;
    const RegValue *v = value(&keys, prefix, hive, key, "LogPixels");
    long dpi = v && v->type == REG_DWORD_V ? (long)v->dword : 0;
    reg_keys_free(keys);
    return dpi;
}

int dpi_prefix(const char *prefix, bool machine_first)
{
    long dpi = machine_first ? dword(prefix, "system.reg", FONTS) : 0;
    if (!dpi)
        dpi = dword(prefix, "user.reg", DESKTOP);
    if (!dpi && !machine_first)
        dpi = dword(prefix, "system.reg", FONTS);
    return dpi > 0 && dpi <= 960 ? (int)dpi : DPI_DEFAULT;
}

bool dpi_prefix_cleartype(const char *prefix)
{
    GPtrArray *keys;
    const RegValue *smoothing = value(&keys, prefix, "user.reg", DESKTOP, "FontSmoothing");
    const RegValue *type = reg_find(keys, DESKTOP, "FontSmoothingType");
    bool on = false;
    if (smoothing && smoothing->type == REG_DWORD_V)
        on = smoothing->dword != 0;
    else if (smoothing && smoothing->type == REG_STRING_V) {
        char *end, *text = g_strstrip(g_strdup(smoothing->string));
        long number = strtol(text, &end, 10);
        on = *text && !*end && number != 0;
        g_free(text);
    }
    bool cleartype = on && type && type->type == REG_DWORD_V && type->dword == 2;
    reg_keys_free(keys);
    return cleartype;
}

int dpi_cursor_size(int dpi)
{
    return dpi > 144 ? 64 : 32;
}

int dpi_gtk_scale(int dpi)
{
    return dpi >= 2 * DPI_DEFAULT ? dpi / DPI_DEFAULT : 1;
}

char **dpi_environment(char **env, int dpi)
{
    char text[32];
    snprintf(text, sizeof(text), "%d", dpi_cursor_size(dpi));
    env = g_environ_setenv(env, "XCURSOR_SIZE", text, TRUE);
    /* Qt 5.14 and later: the whole window by Xft.dpi, as Qt 6 does by itself,
     * not the text alone. A user's own scaling stays. */
    static const char *const qt[] = { "QT_ENABLE_HIGHDPI_SCALING", "QT_AUTO_SCREEN_SCALE_FACTOR", "QT_SCALE_FACTOR",
                                      "QT_SCREEN_SCALE_FACTORS", "QT_FONT_DPI" };
    bool own = false;
    for (size_t i = 0; i < G_N_ELEMENTS(qt); i++)
        own = own || g_environ_getenv(env, qt[i]);
    if (dpi > DPI_DEFAULT && !own) {
        env = g_environ_setenv(env, "QT_ENABLE_HIGHDPI_SCALING", "1", TRUE);
        env = g_environ_setenv(env, "QT_SCALE_FACTOR_ROUNDING_POLICY", "PassThrough", FALSE);
    }
    return env;
}

char **dpi_gtk_environment(char **env, int dpi)
{
    char text[32];
    int scale = dpi_gtk_scale(dpi);
    if (scale > 1) {
        snprintf(text, sizeof(text), "%d", scale);
        env = g_environ_setenv(env, "GDK_SCALE", text, TRUE);
        snprintf(text, sizeof(text), "%g", 1.0 / scale);
        env = g_environ_setenv(env, "GDK_DPI_SCALE", text, TRUE);
    }
    return env;
}

double dpi_output_scale(int dpi)
{
    /* wp_fractional_scale_v1 counts in 120ths. */
    return dpi > DPI_DEFAULT ? (dpi * 120 + DPI_DEFAULT / 2) / DPI_DEFAULT / 120.0 : 1;
}

/* The resources set for ClearType; the marker lets a later session with
 * standard smoothing on the same X server take them back. */
static const char *const CLEARTYPE[][2] = {
    { "Xft.rgba", "rgb" }, { "Xft.lcdfilter", "lcddefault" }, { "win4wine.cleartype", "1" } };

/* xterm copies to and pastes from PRIMARY only, which no Windows program
 * reads or sets, and sends Ctrl+Shift+C on as Ctrl+C. These are the keys of
 * the other Linux terminals, and Windows' Shift+Insert. The name covers all of
 * xterm's classes; a user's XTerm*VT100.translations (UXTerm for uxterm) is
 * more specific and wins. */
#define TERMINAL "*VT100.translations"
static const char TERMINAL_KEYS[] = TERMINAL ":\t#override"
    "\\n Ctrl Shift <Key>C: copy-selection(CLIPBOARD)"
    "\\n Ctrl Shift <Key>V: insert-selection(CLIPBOARD)"
    "\\n Shift <Key>Insert: insert-selection(CLIPBOARD)";

/* A resource line's name: up to its first colon. */
static char *resource_name(const char *line)
{
    const char *colon = strchr(line, ':');
    return colon ? g_strndup(line, colon - line) : g_strdup(line);
}

void dpi_set_resources(xcb_connection_t *c, xcb_window_t root, int dpi, bool cleartype)
{
    const char *name = "RESOURCE_MANAGER";
    xcb_intern_atom_reply_t *a = xcb_intern_atom_reply(c, xcb_intern_atom(c, 0, strlen(name), name), NULL);
    if (!a)
        return;
    xcb_atom_t resources = a->atom;
    free(a);
    xcb_get_property_reply_t *r =
        xcb_get_property_reply(c, xcb_get_property(c, 0, root, resources, XCB_ATOM_STRING, 0, 1 << 24), NULL);
    char *text = r ? g_strndup(xcb_get_property_value(r), xcb_get_property_value_length(r)) : g_strdup("");
    free(r);
    char **lines = g_strsplit(text, "\n", -1);
    g_free(text);
    guint count = g_strv_length(lines);
    if (count && !*lines[count - 1])
        count--; /* splitlines(): no empty last line for a trailing newline */
    bool marked = false;
    for (guint i = 0; i < count; i++) {
        char *n = resource_name(lines[i]);
        marked = marked || !strcmp(n, "win4wine.cleartype");
        g_free(n);
    }
    GString *out = g_string_new(NULL);
    bool own_keys = false; /* the user's, under the same name */
    for (guint i = 0; i < count; i++) {
        char *n = resource_name(lines[i]);
        bool drop = !strcmp(n, "Xft.dpi") || !strcmp(lines[i], TERMINAL_KEYS);
        own_keys = own_keys || (!drop && !strcmp(n, TERMINAL));
        for (int k = 0; k < 3 && (cleartype || marked); k++)
            drop = drop || !strcmp(n, CLEARTYPE[k][0]);
        g_free(n);
        if (!drop)
            g_string_append_printf(out, "%s\n", lines[i]);
    }
    g_strfreev(lines);
    g_string_append_printf(out, "Xft.dpi:\t%d\n", dpi);
    for (int k = 0; k < 3 && cleartype; k++)
        g_string_append_printf(out, "%s:\t%s\n", CLEARTYPE[k][0], CLEARTYPE[k][1]);
    if (!own_keys)
        g_string_append_printf(out, "%s\n", TERMINAL_KEYS);
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, root, resources, XCB_ATOM_STRING, 8, out->len, out->str);
    xcb_flush(c);
    g_string_free(out, TRUE);
}
