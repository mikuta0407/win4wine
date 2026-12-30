/* PE resources (res.h). */
#include "res.h"

#include <string.h>

struct Resources {
    guint8 *data;
    gsize size;
    guint32 base;
    struct {
        guint32 address, size, raw;
    } sections[96];
    int count;
};

static guint16 u16(const Resources *r, gsize at)
{
    return at + 2 <= r->size ? r->data[at] | r->data[at + 1] << 8 : 0;
}

static guint32 u32(const Resources *r, gsize at)
{
    return at + 4 <= r->size ? (guint32)u16(r, at) | (guint32)u16(r, at + 2) << 16 : 0;
}

static gboolean rva_offset(const Resources *r, guint32 rva, guint32 *out)
{
    for (int i = 0; i < r->count; i++)
        if (r->sections[i].address <= rva && rva < r->sections[i].address + r->sections[i].size) {
            *out = rva - r->sections[i].address + r->sections[i].raw;
            return TRUE;
        }
    return FALSE;
}

Resources *res_open(const char *path)
{
    Resources *r = g_new0(Resources, 1);
    guint32 pe, directories, table;
    guint16 sections, optional, magic;

    if (!g_file_get_contents(path, (char **)&r->data, &r->size, NULL) || r->size < 0x40)
        goto fail;
    pe = u32(r, 0x3c);
    if ((gsize)pe + 24 > r->size || memcmp(r->data + pe, "PE\0\0", 4))
        goto fail;
    sections = u16(r, pe + 6);
    optional = u16(r, pe + 20);
    magic = u16(r, pe + 24);
    directories = pe + 24 + (magic == 0x10b ? 96 : 112);
    table = pe + 24 + optional;
    r->count = MIN(sections, 96);
    for (int i = 0; i < r->count; i++) {
        guint32 size = u32(r, table + 40 * i + 8), address = u32(r, table + 40 * i + 12),
                raw_size = u32(r, table + 40 * i + 16), raw = u32(r, table + 40 * i + 20);
        r->sections[i].address = address;
        r->sections[i].size = MAX(size, raw_size);
        r->sections[i].raw = raw;
    }
    if (!rva_offset(r, u32(r, directories + 2 * 8), &r->base))
        goto fail;
    return r;
fail:
    g_free(r->data);
    g_free(r);
    return NULL;
}

void res_free(Resources *r)
{
    if (!r)
        return;
    g_free(r->data);
    g_free(r);
}

const guint8 *res_file(const Resources *r, gsize *size)
{
    *size = r->size;
    return r->data;
}

/* Whether a directory entry's name is NAME. */
static gboolean entry_is(const Resources *r, guint32 entry, ResName name)
{
    if (!(entry & 0x80000000))
        return !name.text && entry == name.number;
    if (!name.text)
        return FALSE;
    gsize offset = (gsize)r->base + (entry & 0x7fffffff);
    guint16 length = u16(r, offset);
    if (offset + 2 + 2 * (gsize)length > r->size)
        return FALSE;
    char *text = g_convert((const char *)r->data + offset + 2, 2 * length, "UTF-8", "UTF-16LE", NULL, NULL, NULL);
    gboolean same = text && !strcmp(text, name.text);
    g_free(text);
    return same;
}

static char *entry_text(const Resources *r, guint32 entry)
{
    gsize offset = (gsize)r->base + (entry & 0x7fffffff);
    guint16 length = u16(r, offset);
    if (offset + 2 + 2 * (gsize)length > r->size)
        return g_strdup("");
    char *text = g_convert((const char *)r->data + offset + 2, 2 * length, "UTF-8", "UTF-16LE", NULL, NULL, NULL);
    return text ? text : g_strdup("");
}

/* The entry of the directory at LEVEL named NAME (ANY: the first): its target, or FALSE. */
static gboolean directory_entry(const Resources *r, guint32 level, ResName name, gboolean any, guint32 *target)
{
    int count = u16(r, level + 12) + u16(r, level + 14);
    for (int i = 0; i < count; i++) {
        guint32 entry = u32(r, level + 16 + 8 * i);
        if (any || entry_is(r, entry, name)) {
            *target = u32(r, level + 16 + 8 * i + 4);
            return TRUE;
        }
    }
    return FALSE;
}

const guint8 *res_find_in(const Resources *r, ResName type, ResName name, guint32 language, gsize *size)
{
    guint32 level = r->base, target = 0;
    for (int k = 0; k < 3; k++) {
        gboolean found;
        if (k < 2)
            found = directory_entry(r, level, k ? name : type, FALSE, &target);
        else
            found = (language && directory_entry(r, level, RES_NUMBER(language), FALSE, &target)) ||
                    directory_entry(r, level, RES_NUMBER(0), TRUE, &target);
        if (!found)
            return NULL;
        level = r->base + (target & 0x7fffffff);
        if (!(target & 0x80000000)) {
            guint32 start;
            if (!rva_offset(r, u32(r, level), &start) || (gsize)start + u32(r, level + 4) > r->size)
                return NULL;
            *size = u32(r, level + 4);
            return r->data + start;
        }
    }
    return NULL;
}

const guint8 *res_find(const Resources *r, guint32 type, guint32 name, gsize *size)
{
    return res_find_in(r, RES_NUMBER(type), RES_NUMBER(name), 0, size);
}

ResName *res_names(const Resources *r, guint32 type, int *count)
{
    guint32 target;
    *count = 0;
    if (!directory_entry(r, r->base, RES_NUMBER(type), FALSE, &target) || !(target & 0x80000000))
        return NULL;
    guint32 level = r->base + (target & 0x7fffffff);
    int n = u16(r, level + 12) + u16(r, level + 14);
    ResName *names = g_new0(ResName, n ? n : 1);
    for (int i = 0; i < n; i++) {
        guint32 entry = u32(r, level + 16 + 8 * i);
        if (entry & 0x80000000)
            names[i].text = entry_text(r, entry);
        else
            names[i].number = entry;
    }
    *count = n;
    return names;
}

void res_names_free(ResName *names, int count)
{
    for (int i = 0; names && i < count; i++)
        g_free((char *)names[i].text);
    g_free(names);
}

GArray *res_languages(const Resources *r, guint32 type)
{
    GArray *found = g_array_new(FALSE, FALSE, sizeof(guint32));
    int count = u16(r, r->base + 12) + u16(r, r->base + 14);
    for (int i = 0; i < count; i++) {
        guint32 entry = u32(r, r->base + 16 + 8 * i), target = u32(r, r->base + 16 + 8 * i + 4);
        if (!entry_is(r, entry, RES_NUMBER(type)) || !(target & 0x80000000))
            continue;
        guint32 names = r->base + (target & 0x7fffffff);
        int many = u16(r, names + 12) + u16(r, names + 14);
        for (int n = 0; n < many; n++) {
            guint32 sub = u32(r, names + 16 + 8 * n + 4);
            if (!(sub & 0x80000000))
                continue;
            guint32 languages = r->base + (sub & 0x7fffffff);
            int each = u16(r, languages + 12) + u16(r, languages + 14);
            for (int l = 0; l < each; l++) {
                guint32 language = u32(r, languages + 16 + 8 * l);
                if (!(language & 0x80000000))
                    g_array_append_val(found, language);
            }
        }
    }
    return found;
}

char *res_string(const Resources *r, guint32 number)
{
    gsize size;
    const guint8 *block = res_find(r, RT_STRING, number / 16 + 1, &size);
    gsize position = 0;

    if (!block)
        return g_strdup("");
    for (guint32 i = 0; i < number % 16 && position + 2 <= size; i++)
        position += 2 + 2 * (block[position] | block[position + 1] << 8);
    if (position + 2 > size)
        return g_strdup("");
    guint16 length = block[position] | block[position + 1] << 8;
    if (position + 2 + 2 * (gsize)length > size)
        return g_strdup("");
    char *text = g_convert((const char *)block + position + 2, 2 * length, "UTF-8", "UTF-16LE", NULL, NULL, NULL);
    return text ? text : g_strdup("");
}

static guint32 le32(const guint8 *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (guint32)p[3] << 24;
}

static guint16 le16(const guint8 *p)
{
    return p[0] | p[1] << 8;
}

cairo_surface_t *res_icon(const Resources *r, ResName name, int size)
{
    gsize group_size, data_size;
    const guint8 *group = res_find_in(r, RES_NUMBER(RT_GROUP_ICON), name, 0, &group_size);
    if (!group || group_size < 6)
        return NULL;
    int best = -1;
    for (int i = 0; i < le16(group + 4) && 6 + 14 * (gsize)(i + 1) <= group_size; i++) {
        const guint8 *e = group + 6 + 14 * i;
        int width = e[0] ? e[0] : 256, height = e[1] ? e[1] : 256;
        if (width == size && height == size && le16(e + 6) == 32)
            best = le16(e + 12);
    }
    const guint8 *data = best >= 0 ? res_find(r, RT_ICON, best, &data_size) : NULL;
    if (!data || data_size < 40 || !memcmp(data, "\x89PNG", 4))
        return NULL;
    guint32 header = le32(data);
    int width = (gint32)le32(data + 4), height = (gint32)le32(data + 8) / 2;   /* the colors, then the AND mask */
    if (le16(data + 14) != 32 || width != size || height != size || data_size < header + 4 * (gsize)width * height)
        return NULL;
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
    guint8 *pixels = cairo_image_surface_get_data(surface);
    int stride = cairo_image_surface_get_stride(surface);
    for (int y = 0; y < height; y++) {   /* bottom up */
        const guint8 *in = data + header + 4 * (gsize)width * (height - 1 - y);
        guint8 *out = pixels + (gsize)y * stride;
        for (int x = 0; x < width; x++) {
            guint8 alpha = in[4 * x + 3];
            for (int c = 0; c < 3; c++)   /* cairo wants the colors premultiplied */
                out[4 * x + c] = alpha == 255 ? in[4 * x + c] : in[4 * x + c] * alpha / 255;
            out[4 * x + 3] = alpha;
        }
    }
    cairo_surface_mark_dirty(surface);
    return surface;
}

/* A sz_Or_Ord field at *POSITION: its text (or "" with *NUMBER and *IS_NUMBER), and the position after it. */
static char *field(const guint8 *data, gsize size, gsize *position, guint32 *number, gboolean *is_number)
{
    gsize at = *position;
    if (number)
        *number = 0;
    if (is_number)
        *is_number = FALSE;
    if (at + 2 > size) {
        *position = size;
        return g_strdup("");
    }
    if (le16(data + at) == 0xffff) {
        if (number && at + 4 <= size)
            *number = le16(data + at + 2);
        if (is_number)
            *is_number = TRUE;
        *position = at + 4;
        return g_strdup("");
    }
    gsize end = at;
    while (end + 2 <= size && le16(data + end))
        end += 2;
    *position = end + 2;
    char *text = g_convert((const char *)data + at, end - at, "UTF-8", "UTF-16LE", NULL, NULL, NULL);
    return text ? text : g_strdup("");
}

ResDialog *res_dialog(const Resources *r, ResName name, guint32 language)
{
    gsize size;
    const guint8 *data = res_find_in(r, RES_NUMBER(RT_DIALOG), name, language, &size);
    if (!data || size < 26)
        return NULL;
    /* DLGTEMPLATEEX, or NT 4.0's plain DLGTEMPLATE: no signature before the
     * style, no weight with the font, controls of 18 bytes with 16-bit ids. */
    gboolean extended = le16(data + 2) == 0xffff;
    gsize position = extended ? 26 : 18, item = extended ? 24 : 18, box = extended ? 12 : 8;
    ResDialog *dialog = g_new0(ResDialog, 1);
    guint32 style = le32(data + (extended ? 12 : 0));
    int count = le16(data + (extended ? 16 : 8));
    dialog->width = (gint16)le16(data + (extended ? 22 : 14));
    dialog->height = le16(data + (extended ? 24 : 16));
    g_free(field(data, size, &position, NULL, NULL));   /* menu */
    g_free(field(data, size, &position, NULL, NULL));   /* class */
    dialog->caption = field(data, size, &position, NULL, NULL);
    if (style & 0x48) {   /* DS_SETFONT / DS_SHELLFONT */
        if (position + 6 <= size) {
            dialog->size = le16(data + position);
            dialog->weight = extended ? le16(data + position + 2) : 0;
        }
        position += extended ? 6 : 2;
        dialog->face = field(data, size, &position, NULL, NULL);
    }
    dialog->controls = g_new0(ResControl, count ? count : 1);
    for (int i = 0; i < count; i++) {
        static const char *const classes[] = {"Button", "Edit", "Static", "ListBox", "ScrollBar", "ComboBox"};
        ResControl *c = &dialog->controls[dialog->count];
        guint32 class_number;
        gboolean class_is_number;
        position = (position + 3) & ~(gsize)3;
        if (position + item > size)
            break;
        c->style = le32(data + position + (extended ? 8 : 0));
        c->x = (gint16)le16(data + position + box);
        c->y = (gint16)le16(data + position + box + 2);
        c->width = (gint16)le16(data + position + box + 4);
        c->height = (gint16)le16(data + position + box + 6);
        c->id = extended ? le32(data + position + 20) : le16(data + position + 16);
        position += item;
        c->kind = field(data, size, &position, &class_number, &class_is_number);
        if (class_is_number) {
            g_free(c->kind);
            c->kind = class_number >= 0x80 && class_number <= 0x85 ? g_strdup(classes[class_number - 0x80])
                                                                 : g_strdup_printf("%u", class_number);
        }
        c->label = field(data, size, &position, &c->label_number, &c->label_is_number);
        if (position + 2 <= size)
            position += 2 + le16(data + position);
        dialog->count++;
    }
    return dialog;
}

void res_dialog_free(ResDialog *dialog)
{
    if (!dialog)
        return;
    for (int i = 0; i < dialog->count; i++) {
        g_free(dialog->controls[i].kind);
        g_free(dialog->controls[i].label);
    }
    g_free(dialog->controls);
    g_free(dialog->caption);
    g_free(dialog->face);
    g_free(dialog);
}

const ResControl *res_control(const ResDialog *dialog, guint32 id)
{
    for (int i = 0; dialog && i < dialog->count; i++)
        if (dialog->controls[i].id == id)
            return &dialog->controls[i];
    return NULL;
}
