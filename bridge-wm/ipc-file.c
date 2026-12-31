/* Files for the bridge's IPC directory (see ipc-file.h). */
#define _GNU_SOURCE
#include "ipc-file.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

void ipc_write(const char *ipc, const char *name, const char *temporary, const void *data, gsize length)
{
    const char *dot = strrchr(name, '.');
    char *stem = dot ? g_strndup(name, dot - name) : g_strdup(name);
    char *tmp_name = g_strconcat(stem, ".", temporary, NULL);
    char *tmp = g_build_filename(ipc, tmp_name, NULL), *path = g_build_filename(ipc, name, NULL);
    GError *error = NULL;
    if (!g_file_set_contents_full(tmp, data, length, G_FILE_SET_CONTENTS_NONE, 0644, &error))
    {
        fprintf(stderr, "%s\n", error->message);
        g_error_free(error);
    }
    else if (rename(tmp, path))
        perror(path);
    g_free(stem);
    g_free(tmp_name);
    g_free(tmp);
    g_free(path);
}

char *one_line(const char *text, int limit)
{
    GString *out = g_string_new(NULL);
    char *valid = g_utf8_make_valid(text ? text : "", -1);
    int count = 0, space = 0;
    for (const char *p = valid; *p && count < limit; p = g_utf8_next_char(p))
    {
        gunichar c = g_utf8_get_char(p);
        if (g_unichar_isspace(c) || c == 0x1c || c == 0x1d || c == 0x1e || c == 0x1f || c == 0x85)
        {
            space = out->len > 0;
            continue;
        }
        if (space)
        {
            g_string_append_c(out, ' ');
            count++;
            space = 0;
            if (count >= limit) break;
        }
        g_string_append_unichar(out, c);
        count++;
    }
    g_free(valid);
    return g_string_free(out, FALSE);
}

GBytes *pixbuf_bytes(GdkPixbuf *pixbuf, int size)
{
    GdkPixbuf *picture, *with_alpha;
    int width = gdk_pixbuf_get_width(pixbuf), height = gdk_pixbuf_get_height(pixbuf);
    if (width < 1 || height < 1) return NULL;
    picture = g_object_ref(pixbuf);
    if (width != size || height != size)
    {
        double scale = (double)size / (width > height ? width : height);
        int sw = (int)rint(width * scale), sh = (int)rint(height * scale);
        GdkPixbuf *scaled, *canvas;
        if (sw < 1) sw = 1;
        if (sh < 1) sh = 1;
        scaled = gdk_pixbuf_scale_simple(pixbuf, sw, sh, GDK_INTERP_HYPER);
        canvas = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, size, size);
        if (!scaled || !canvas)
        {
            if (scaled) g_object_unref(scaled);
            if (canvas) g_object_unref(canvas);
            g_object_unref(picture);
            return NULL;
        }
        gdk_pixbuf_fill(canvas, 0);
        gdk_pixbuf_copy_area(scaled, 0, 0, sw, sh, canvas, (size - sw) / 2, (size - sh) / 2);
        g_object_unref(scaled);
        g_object_unref(picture);
        picture = canvas;
    }
    with_alpha = gdk_pixbuf_get_has_alpha(picture) ? g_object_ref(picture)
                                                   : gdk_pixbuf_add_alpha(picture, FALSE, 0, 0, 0);
    g_object_unref(picture);
    if (!with_alpha) return NULL;
    int stride = gdk_pixbuf_get_rowstride(with_alpha);
    const guchar *data = gdk_pixbuf_read_pixels(with_alpha);
    gsize length = 12 + (gsize)size * size * 4;
    guchar *out = g_malloc(length), *o = out + 12;
    guint32 side = GUINT32_TO_LE((guint32)size);
    memcpy(out, "W4I1", 4);
    memcpy(out + 4, &side, 4);
    memcpy(out + 8, &side, 4);
    for (int y = 0; y < size; y++)
    {
        const guchar *row = data + (gsize)y * stride;
        /* W4I1 pixels are little-endian ARGB words: B, G, R, A in memory. */
        for (int x = 0; x < size; x++, o += 4)
        {
            o[0] = row[x * 4 + 2];
            o[1] = row[x * 4 + 1];
            o[2] = row[x * 4];
            o[3] = row[x * 4 + 3];
        }
    }
    g_object_unref(with_alpha);
    return g_bytes_new_take(out, length);
}
