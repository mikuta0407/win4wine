/* The locked screen of Windows 8, 8.1 and 10 (w8logon.h). The measures are of
 * the systems in virtual machines (1280x1024, 1904x944 and 1900x975); those of
 * the password's box are Windows 8's own (authui.dll's UIFILE 12400 and the
 * controls' style), as the machines' users have none. The pictures are Windows'
 * own: Windows\Web\Screen, and for Windows 10's logon screen the one in
 * Windows.UI.Logon.pri. */
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <glib/gstdio.h>
#include <math.h>
#include <string.h>
#include <time.h>

#include "pixbuf.h"
#include "w8logon.h"

enum { SLIDE = 350000 };   /* microseconds */
/* authui.dll's strings of Windows 8 and later */
enum { LOCKED = 11617, OTHER_USER = 13009 };

/* From the left and the bottom, or from the screen's centre */
typedef struct {
    int clock_x, clock_y, date_x, date_y;      /* the baselines above the bottom */
    double clock, date;                        /* pixels */
    const char *clock_font, *date_font;
    int tile, tile_x, tile_y;
    double name;
    int name_x, name_y, status_y;              /* baselines */
    int box_x, box_y, box_w, box_h;
} Layout;

static const Layout EIGHT = {75, 196, 81, 125, 143, 55, "Segoe UI Light", "Segoe UI Semilight",
                             200, -265, -205, 27, -46, -185, -162, -46, -140, 280, 32};
static const Layout TEN = {31, 185, 32, 112, 127.5, 56.3, "Segoe UI Light", "Segoe UI Semilight",
                           192, -96, -228, 45.5, 0, 26, 0, -148, 50, 296, 32};

W8Screen *w8_screen_new(W7Assets *assets, const W8Look *look, const char *root, const char *name, const char *picture)
{
    W8Screen *s = g_new0(W8Screen, 1);
    s->assets = assets;
    s->look = look;
    s->ten = !strcmp(look->name, "win10");
    s->root = g_strdup(root);
    s->name = g_strdup(name);
    s->picture = g_strdup(picture);
    s->password = g_string_new(NULL);
    s->front = TRUE;
    /* The clock of the session's Regional settings: "iTime"="1" for 24 hours */
    char *file = g_build_filename(g_getenv("WINEPREFIX") ? g_getenv("WINEPREFIX") : "", "user.reg", NULL), *text = NULL;
    if (g_file_get_contents(file, &text, NULL, NULL)) {
        char *key = strstr(text, "\n[Control Panel\\\\International]"), *end = key ? strstr(key + 1, "\n[") : NULL;
        char *value = key ? strstr(key, "\n\"iTime\"=\"1\"") : NULL;
        s->hours24 = value && (!end || value < end);
    }
    g_free(text);
    g_free(file);
    return s;
}

/* ---- pictures -------------------------------------------------------------------------------- */

/* The JPEG picture in a file's bytes whose shape is nearest to WIDTH x HEIGHT and that is not
 * smaller, if there is such a one (Windows.UI.Logon.pri has one for each common size). */
static GdkPixbuf *picture_within(const char *path, int width, int height)
{
    char *data = NULL;
    gsize size = 0, best = 0;
    double least = 1e9;
    if (!g_file_get_contents(path, &data, &size, NULL))
        return NULL;
    const guint8 *b = (const guint8 *)data;
    for (gsize i = 0; i + 20 < size; i++) {
        if (b[i] != 0xff || b[i + 1] != 0xd8 || b[i + 2] != 0xff)
            continue;
        /* Its frame header has the size */
        for (gsize at = i + 2; at + 9 < size && b[at] == 0xff;) {
            guint8 marker = b[at + 1];
            if (marker >= 0xc0 && marker <= 0xc3) {
                int h = b[at + 5] << 8 | b[at + 6], w = b[at + 7] << 8 | b[at + 8];
                double score = w && h ? fabs(log((double)w / h * height / width)) * 10 : 1e9;
                if (w < width || h < height)
                    score += 1 + (double)width / MAX(w, 1);
                else
                    score += (double)w / width / 100;
                if (score < least) {
                    least = score;
                    best = i;
                }
                break;
            }
            at += 2 + (b[at + 2] << 8 | b[at + 3]);
        }
    }
    GdkPixbuf *picture = NULL;
    if (least < 1e8) {
        GdkPixbufLoader *loader = gdk_pixbuf_loader_new();
        /* What follows the picture is not read */
        gdk_pixbuf_loader_write(loader, b + best, size - best, NULL);
        gdk_pixbuf_loader_close(loader, NULL);
        picture = gdk_pixbuf_loader_get_pixbuf(loader);
        if (picture)
            g_object_ref(picture);
        g_object_unref(loader);
    }
    g_free(data);
    return picture;
}

/* PICTURE (taken) over the whole of WIDTH x HEIGHT, cut where its shape differs: at both sides
 * alike, or a third of it at the top, as Windows cuts its lock screen's. */
static cairo_surface_t *covering(GdkPixbuf *picture, int width, int height)
{
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
    if (!picture)
        return surface;
    int w = gdk_pixbuf_get_width(picture), h = gdk_pixbuf_get_height(picture);
    double scale = MAX((double)width / w, (double)height / h);
    int sw = MAX(width, (int)lround(w * scale)), sh = MAX(height, (int)lround(h * scale));
    GdkPixbuf *scaled = gdk_pixbuf_scale_simple(picture, sw, sh, GDK_INTERP_BILINEAR);
    cairo_surface_t *all = scaled ? pixbuf_surface(scaled) : NULL;
    if (all) {
        cairo_t *cr = cairo_create(surface);
        cairo_set_source_surface(cr, all, -(sw - width) / 2, -(sh - height) / 3);
        cairo_paint(cr);
        cairo_destroy(cr);
        cairo_surface_destroy(all);
    }
    if (scaled)
        g_object_unref(scaled);
    g_object_unref(picture);
    return surface;
}

static GdkPixbuf *first_picture(const char *const *paths, int count, const char *root)
{
    GdkPixbuf *picture = NULL;
    for (int i = 0; i < count && !picture; i++) {
        char *path = g_build_filename(root, paths[i], NULL);
        if (g_file_test(path, G_FILE_TEST_EXISTS))
            picture = gdk_pixbuf_new_from_file(path, NULL);
        g_free(path);
    }
    return picture;
}

static void prepare(W8Screen *s, int width, int height)
{
    static const char *const screens[] = {"web/screen/img100.png", "web/screen/img100.jpg", "web/img0.jpg"};
    static const char *const tiles[] = {"pictures/user-200.png", "pictures/user-192.png", "pictures/user.png",
                                        "pictures/user.bmp"};
    const int size = s->ten ? TEN.tile : EIGHT.tile;
    if (s->screen && s->width == width && s->height == height)
        return;
    if (s->screen)
        cairo_surface_destroy(s->screen);
    if (s->back)
        cairo_surface_destroy(s->back);
    s->width = width;
    s->height = height;
    s->screen = covering(first_picture(screens, G_N_ELEMENTS(screens), s->root), width, height);
    s->back = NULL;
    if (s->ten) {
        char *path = g_build_filename(s->root, "web/logon.pri", NULL);
        GdkPixbuf *picture = picture_within(path, width, height);
        if (picture)
            s->back = covering(picture, width, height);
        g_free(path);
    }
    if (!s->tile) {
        GdkPixbuf *picture = s->picture ? gdk_pixbuf_new_from_file(s->picture, NULL) : NULL;
        s->tile = covering(picture ? picture : first_picture(tiles, G_N_ELEMENTS(tiles), s->root), size, size);
    }
}

/* ---- the clock ------------------------------------------------------------------------------- */

static char *clock_text(const W8Screen *s, char **date)
{
    GDateTime *now = g_date_time_new_now_local();
    static const char *const days[] = {"Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"};
    static const char *const months[] = {"January", "February", "March", "April", "May", "June", "July", "August",
                                         "September", "October", "November", "December"};
    int hour = g_date_time_get_hour(now);
    char *text = g_strdup_printf("%d:%02d", s->hours24 ? hour : (hour + 11) % 12 + 1, g_date_time_get_minute(now));
    if (date)
        *date = g_strdup_printf("%s, %s %d", days[g_date_time_get_day_of_week(now) - 1],
                                months[g_date_time_get_month(now) - 1], g_date_time_get_day_of_month(now));
    g_date_time_unref(now);
    return text;
}

gboolean w8_clock_changed(const W8Screen *s)
{
    char *text = clock_text(s, NULL);
    gboolean changed = strcmp(text, s->shown) != 0;
    g_free(text);
    return changed;
}

void w8_open(W8Screen *s)
{
    if (s->front && !s->slide)
        s->slide = g_get_monotonic_time();
}

gboolean w8_sliding(W8Screen *s)
{
    if (s->slide && g_get_monotonic_time() - s->slide >= SLIDE) {
        s->slide = 0;
        s->front = FALSE;
        return TRUE;   /* once more, for the last picture */
    }
    return s->slide != 0;
}

/* ---- drawing --------------------------------------------------------------------------------- */

/* TEXT with its baseline at Y; X is its left side, or its middle when CENTRED. */
static void text_at(cairo_t *cr, const char *text, const char *font, double pixels, double x, double y, gboolean centred)
{
    PangoLayout *layout = w8_layout(cr, text, font, pixels);
    PangoRectangle logical;
    pango_layout_get_pixel_extents(layout, NULL, &logical);
    cairo_move_to(cr, centred ? floor(x - logical.width / 2.0) : x, y - pango_layout_get_baseline(layout) / (double)PANGO_SCALE);
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
}

static Rect box_of(const W8Screen *s, int width, int height)
{
    const Layout *l = s->ten ? &TEN : &EIGHT;
    return (Rect){width / 2 + l->box_x, height / 2 + l->box_y, l->box_w, l->box_h};
}

static Rect ok_of(const W8Screen *s, int width, int height)
{
    Rect box = box_of(s, width, height);
    return s->ten ? (Rect){width / 2 - 60, box.y + 32, 120, 32} : (Rect){box.x, box.y, 90, 32};
}

static Rect others_of(const W8Screen *s, int width, int height)
{
    return s->ten ? (Rect){30, height - 78, 220, 48} : (Rect){width / 2 - 326, height / 2 - 204, 41, 41};
}

static gboolean in(Rect r, int x, int y)
{
    return r.x <= x && x < r.x + r.w && r.y <= y && y < r.y + r.h;
}

void w8_hit(W8Screen *s, int width, int height, int x, int y, char target[16])
{
    Rect box = box_of(s, width, height), submit = {box.x + box.w - 32, box.y, 32, box.h};
    w7_set(target, "");
    if (s->front)
        return;
    if (s->wrong) {
        if (in(ok_of(s, width, height), x, y))
            w7_set(target, "ok");
    } else if (in(submit, x, y))
        w7_set(target, "submit");
    else if (in(box, x, y))
        w7_set(target, "password");
    if (s->others && in(others_of(s, width, height), x, y))
        w7_set(target, "others");
}

/* W7_IDS_* without its mnemonic */
static char *plain(const W8Screen *s, guint32 number)
{
    char *text = w7_string(s->assets, number), *out = text;
    for (const char *p = text; *p; p++)
        if (*p != '&')
            *out++ = *p;
    *out = 0;
    return text;
}

static void button(const W8Screen *s, cairo_t *cr, Rect r, const char *target, const char *text)
{
    gboolean hot = !strcmp(s->hover, target), down = !strcmp(s->pressed, target);
    if (s->ten) {
        cairo_set_source_rgba(cr, 1, 1, 1, down ? 0.4 : hot ? 0.3 : 0.2);
        cairo_rectangle(cr, r.x, r.y, r.w, r.h);
        cairo_fill(cr);
    } else {
        cairo_set_source_rgba(cr, 1, 1, 1, down ? 1 : hot ? 0.13 : 0);
        cairo_rectangle(cr, r.x, r.y, r.w, r.h);
        cairo_fill(cr);
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_set_line_width(cr, 2);
        cairo_rectangle(cr, r.x + 1, r.y + 1, r.w - 2, r.h - 2);
        cairo_stroke(cr);
    }
    if (down && !s->ten)
        w8_source(cr, s->look->background);
    else
        cairo_set_source_rgb(cr, 1, 1, 1);
    text_at(cr, text, s->ten ? "Segoe UI" : "Segoe UI Semibold", s->ten ? 15 : 14.67, r.x + r.w / 2.0, r.y + 21, TRUE);
}

static void password_box(const W8Screen *s, cairo_t *cr, Rect box)
{
    int field = box.w - 32;
    gboolean hot = !strcmp(s->hover, "submit"), down = !strcmp(s->pressed, "submit");
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_rectangle(cr, box.x, box.y, box.w, box.h);
    cairo_fill(cr);
    if (!s->password->len) {
        char *hint = plain(s, W7_IDS_PASSWORD);
        /* Windows 10 has these two elsewhere */
        if (!*hint) {
            g_free(hint);
            hint = g_strdup("Password");
        }
        cairo_set_source_rgb(cr, 0.46, 0.46, 0.46);
        text_at(cr, hint, "Segoe UI", 14.67, box.x + 10, box.y + 21, FALSE);
        g_free(hint);
    }
    /* Dots, those at the end when there are more than fit */
    int count = MIN((int)g_utf8_strlen(s->password->str, -1), (field - 20) / 9);
    cairo_set_source_rgb(cr, 0, 0, 0);
    for (int i = 0; i < count; i++) {
        cairo_arc(cr, box.x + 13.5 + i * 9, box.y + 16.5, 3, 0, 2 * G_PI);
        cairo_fill(cr);
    }
    if (s->caret && !s->busy) {
        cairo_rectangle(cr, box.x + 9 + count * 9, box.y + 7, 1, 18);
        cairo_fill(cr);
    }
    /* The button at the end: on the screen's colour */
    int x = box.x + field;
    if (s->ten)
        cairo_set_source_rgb(cr, down ? 0.6 : hot ? 0.7 : 0.8, down ? 0.6 : hot ? 0.7 : 0.8, down ? 0.6 : hot ? 0.7 : 0.8);
    else {
        w8_source(cr, s->look->text);
        if (hot || down) {
            cairo_rectangle(cr, x, box.y + 2, 30, box.h - 4);
            cairo_fill(cr);
            cairo_set_source_rgba(cr, 1, 1, 1, down ? 0.4 : 0.2);
        }
    }
    cairo_rectangle(cr, x, box.y + 2, 30, box.h - 4);
    cairo_fill(cr);
    if (s->ten)
        cairo_set_source_rgb(cr, 0, 0, 0);
    else
        cairo_set_source_rgb(cr, 1, 1, 1);
    w8_symbol(cr, "\xee\x84\x91", s->look->symbols, s->ten ? 16 : 18, x + 15, box.y + box.h / 2.0);
}

static void draw_page(W8Screen *s, cairo_t *cr, int width, int height)
{
    const Layout *l = s->ten ? &TEN : &EIGHT;
    const int cx = width / 2, cy = height / 2;
    if (s->ten && !s->back)
        cairo_set_source_rgb(cr, 0, 0.1, 0.24);
    else if (s->ten)
        cairo_set_source_surface(cr, s->back, 0, 0);
    else
        w8_source(cr, s->look->background);
    cairo_paint(cr);
    /* The user's picture: round in Windows 10 */
    int x = cx + l->tile_x, y = cy + l->tile_y;
    cairo_save(cr);
    if (s->ten)
        cairo_arc(cr, x + l->tile / 2.0, y + l->tile / 2.0, l->tile / 2.0, 0, 2 * G_PI);
    else
        cairo_rectangle(cr, x, y, l->tile, l->tile);
    cairo_clip(cr);
    cairo_set_source_surface(cr, s->tile, x, y);
    cairo_paint(cr);
    cairo_restore(cr);
    cairo_set_source_rgb(cr, 1, 1, 1);
    text_at(cr, s->name, s->ten ? "Segoe UI Light" : "Segoe UI Semilight", l->name, cx + l->name_x, cy + l->name_y, s->ten);
    if (!s->ten && !s->wrong) {
        char *locked = plain(s, LOCKED);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.6);
        text_at(cr, locked, "Segoe UI Semilight", 14.67, cx + l->name_x, cy + l->status_y, FALSE);
        g_free(locked);
    }
    Rect box = box_of(s, width, height);
    if (s->wrong) {
        char *text = plain(s, W7_IDS_WRONG), *ok = plain(s, W7_IDS_OK);
        cairo_set_source_rgb(cr, 1, 1, 1);
        text_at(cr, text, "Segoe UI", s->ten ? 15 : 14.67, s->ten ? cx : box.x, box.y + (s->ten ? 14 : -8), s->ten);
        button(s, cr, ok_of(s, width, height), "ok", ok);
        g_free(text);
        g_free(ok);
    } else
        password_box(s, cr, box);
    if (s->others) {
        Rect r = others_of(s, width, height);
        gboolean hot = !strcmp(s->hover, "others"), down = !strcmp(s->pressed, "others");
        if (s->ten) {
            char *text = plain(s, OTHER_USER);
            if (!*text) {
                g_free(text);
                text = g_strdup("Other user");
            }
            cairo_set_source_rgba(cr, 1, 1, 1, down ? 0.3 : hot ? 0.2 : 0);
            cairo_rectangle(cr, r.x, r.y, r.w, r.h);
            cairo_fill(cr);
            cairo_set_source_rgb(cr, 0.4, 0.4, 0.4);
            cairo_arc(cr, r.x + 24, r.y + 24, 20, 0, 2 * G_PI);
            cairo_fill(cr);
            cairo_set_source_rgb(cr, 1, 1, 1);
            w8_symbol(cr, "\xee\x9d\xbb", s->look->symbols, 20, r.x + 24, r.y + 24);
            text_at(cr, text, "Segoe UI", 15, r.x + 56, r.y + 29, FALSE);
            g_free(text);
        } else {
            if (hot || down) {
                cairo_set_source_rgba(cr, 1, 1, 1, down ? 1 : 0.2);
                cairo_arc(cr, r.x + r.w / 2.0, r.y + r.h / 2.0, r.w / 2.0 - 1, 0, 2 * G_PI);
                cairo_fill(cr);
            }
            if (down)
                w8_source(cr, s->look->background);
            else
                cairo_set_source_rgb(cr, 1, 1, 1);
            w8_symbol(cr, "\xee\x81\xb1", s->look->symbols, 57, r.x + r.w / 2.0, r.y + r.h / 2.0);
        }
    }
    cairo_set_source_rgb(cr, 1, 1, 1);
    w8_symbol(cr, s->look->ease, s->look->symbols, s->look->symbol_size,
              s->ten ? width + s->look->power_x : s->look->ease_x, height + s->look->bottom);
}

cairo_surface_t *w8_render(W8Screen *s, int width, int height)
{
    const Layout *l = s->ten ? &TEN : &EIGHT;
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
    cairo_t *cr = cairo_create(surface);
    prepare(s, width, height);
    if (!s->front || s->slide)
        draw_page(s, cr, width, height);
    if (s->front) {
        double part = s->slide ? MIN(1.0, (g_get_monotonic_time() - s->slide) / (double)SLIDE) : 0;
        int up = (int)lround((1 - (1 - part) * (1 - part) * (1 - part)) * height);
        char *date, *text = clock_text(s, &date);
        cairo_translate(cr, 0, -up);
        cairo_set_source_rgb(cr, 0, 0, 0);
        cairo_rectangle(cr, 0, 0, width, height);
        cairo_fill(cr);
        cairo_set_source_surface(cr, s->screen, 0, 0);
        cairo_paint_with_alpha(cr, 0.846);   /* a little darker, for the text */
        cairo_set_source_rgb(cr, 1, 1, 1);
        text_at(cr, text, l->clock_font, l->clock, l->clock_x, height - l->clock_y, FALSE);
        text_at(cr, date, l->date_font, l->date, l->date_x, height - l->date_y, FALSE);
        g_strlcpy(s->shown, text, sizeof(s->shown));
        g_free(text);
        g_free(date);
    }
    cairo_destroy(cr);
    return surface;
}
