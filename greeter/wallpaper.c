/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <glib.h>
#include <stdlib.h>
#include <string.h>

#include "pixbuf.h"
#include "wallpaper.h"

/* A string of user.reg without its quotes: \\ and \" escaped, other characters as \xHHHH. */
static char *unquote(const char *p)
{
    GString *out = g_string_new(NULL);
    for (; *p && *p != '"'; p++) {
        if (*p != '\\' || !p[1]) {
            g_string_append_c(out, *p);
        } else if (p[1] == 'x' && g_ascii_isxdigit(p[2])) {
            gunichar c = 0;
            int digits = 0;
            for (p += 2; digits < 4 && g_ascii_isxdigit(*p); p++, digits++)
                c = c * 16 + g_ascii_xdigit_value(*p);
            g_string_append_unichar(out, c);
            p--;
        } else
            g_string_append_c(out, *++p);
    }
    return g_string_free(out, FALSE);
}

/* The value NAME of [KEY] in the registry file's TEXT, or NULL. */
static char *value_of(const char *text, const char *key, const char *name)
{
    char *header = g_strdup_printf("\n[%s]", key), *start = g_strdup_printf("\n\"%s\"=\"", name), *result = NULL;
    const char *section = strstr(text, header);
    if (section) {
        const char *end = strstr(section + 1, "\n["), *found = strstr(section, start);
        if (found && (!end || found < end))
            result = unquote(found + strlen(start));
    }
    g_free(header);
    g_free(start);
    return result;
}

/* PATH under FOLDER, each part matched without regard to case, as Windows names files. */
static char *resolve(const char *folder, const char *path)
{
    char **parts = g_strsplit(path, "\\", -1), *current = g_strdup(folder);
    for (char **part = parts; *part && current; part++) {
        if (!**part)
            continue;
        char *next = g_build_filename(current, *part, NULL);
        if (!g_file_test(next, G_FILE_TEST_EXISTS)) {
            GDir *dir = g_dir_open(current, 0, NULL);
            const char *name;
            g_clear_pointer(&next, g_free);
            while (dir && !next && (name = g_dir_read_name(dir)))
                if (!g_ascii_strcasecmp(name, *part))
                    next = g_build_filename(current, name, NULL);
            if (dir)
                g_dir_close(dir);
        }
        g_free(current);
        current = next;
    }
    g_strfreev(parts);
    return current;
}

cairo_surface_t *wallpaper_desktop(const char *prefix, int width, int height)
{
    char *text = NULL, *registry = prefix ? g_build_filename(prefix, "user.reg", NULL) : NULL;
    gboolean read = registry && g_file_get_contents(registry, &text, NULL, NULL);
    g_free(registry);
    if (!read)
        return NULL;

    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
    cairo_t *cr = cairo_create(surface);
    int rgb[3] = {0, 78, 152};
    char *color = value_of(text, "Control Panel\\\\Colors", "Background");
    if (color)
        sscanf(color, "%d %d %d", &rgb[0], &rgb[1], &rgb[2]);
    cairo_set_source_rgb(cr, rgb[0] / 255.0, rgb[1] / 255.0, rgb[2] / 255.0);
    cairo_paint(cr);

    char *file = value_of(text, "Control Panel\\\\Desktop", "Wallpaper");
    char *style = value_of(text, "Control Panel\\\\Desktop", "WallpaperStyle");
    char *tile = value_of(text, "Control Panel\\\\Desktop", "TileWallpaper");
    GdkPixbuf *image = NULL;
    if (file && g_ascii_isalpha(file[0]) && file[1] == ':') {
        /* C: is drive_c; dosdevices has the other drives. */
        char drive[3] = {g_ascii_tolower(file[0]), ':', 0};
        char *folder = g_build_filename(prefix, "dosdevices", drive, NULL);
        if (drive[0] == 'c' && !g_file_test(folder, G_FILE_TEST_IS_DIR)) {
            g_free(folder);
            folder = g_build_filename(prefix, "drive_c", NULL);
        }
        char *path = resolve(folder, file + 2);
        if (path)
            image = gdk_pixbuf_new_from_file(path, NULL);
        g_free(path);
        g_free(folder);
    }
    if (image) {
        int w = gdk_pixbuf_get_width(image), h = gdk_pixbuf_get_height(image);
        int how = style ? atoi(style) : 0;
        cairo_surface_t *picture = pixbuf_surface(image);
        if (tile && atoi(tile)) {
            cairo_set_source_surface(cr, picture, 0, 0);
            cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_REPEAT);
            cairo_paint(cr);
        } else {
            double sx = 1, sy = 1;
            if (how == 2)
                sx = (double)width / w, sy = (double)height / h;
            else if (how == 6)
                sx = sy = MIN((double)width / w, (double)height / h);
            else if (how == 10)
                sx = sy = MAX((double)width / w, (double)height / h);
            cairo_translate(cr, (int)((width - w * sx) / 2), (int)((height - h * sy) / 2));
            cairo_scale(cr, sx, sy);
            cairo_set_source_surface(cr, picture, 0, 0);
            cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_PAD);
            cairo_rectangle(cr, 0, 0, w, h);
            cairo_fill(cr);
        }
        cairo_surface_destroy(picture);
        g_object_unref(image);
    }
    g_free(tile);
    g_free(style);
    g_free(file);
    g_free(color);
    g_free(text);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    return surface;
}
