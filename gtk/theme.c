/* A visual style (.msstyles), read at run time: XP's and ReactOS's (format 3,
 * ini text and bitmaps) and Windows Vista's and later ones (format 4, binary
 * properties and PNG images). The parts are drawn by the rules of Wine's
 * uxtheme with win4wine's patches (0114 for format 4), as in qt/theme.cpp. */
#include "look.h"
#include <png.h>
#include <stdlib.h>
#include <string.h>

/* ---- Names ---- */

static const char *const names[] = {
    "button: pushbutton=normal,hot,pressed,disabled,defaulted"
    " radiobutton=uncheckednormal,uncheckedhot,uncheckedpressed,uncheckeddisabled,checkednormal,checkedhot,checkedpressed,checkeddisabled"
    " checkbox=uncheckednormal,uncheckedhot,uncheckedpressed,uncheckeddisabled,checkednormal,checkedhot,checkedpressed,checkeddisabled,"
    "mixednormal,mixedhot,mixedpressed,mixeddisabled"
    " groupbox=normal,disabled userbutton",
    "combobox:normal,hot,pressed,disabled dropdownbutton=normal,hot,pressed,disabled",
    "edit: edittext=normal,hot,selected,disabled,focused,readonly,assist caret",
    "listbox:",
    "listview: listitem=normal,hot,selected,disabled,selectednotfocus listgroup listdetail listsorteddetail emptytext",
    "scrollbar: arrowbtn=upnormal,uphot,uppressed,updisabled,downnormal,downhot,downpressed,downdisabled,"
    "leftnormal,lefthot,leftpressed,leftdisabled,rightnormal,righthot,rightpressed,rightdisabled"
    " thumbbtnhorz=normal,hot,pressed,disabled thumbbtnvert=normal,hot,pressed,disabled"
    " lowertrackhorz=normal,hot,pressed,disabled uppertrackhorz=normal,hot,pressed,disabled"
    " lowertrackvert=normal,hot,pressed,disabled uppertrackvert=normal,hot,pressed,disabled"
    " gripperhorz=normal,hot,pressed,disabled grippervert=normal,hot,pressed,disabled sizebox=rightalign,leftalign",
    "spin: up=normal,hot,pressed,disabled down=normal,hot,pressed,disabled"
    " uphorz=normal,hot,pressed,disabled downhorz=normal,hot,pressed,disabled",
    "toolbar:normal,hot,pressed,disabled,checked,hotchecked button=normal,hot,pressed,disabled,checked,hotchecked"
    " dropdownbutton=normal,hot,pressed,disabled,checked,hotchecked splitbutton=normal,hot,pressed,disabled,checked,hotchecked"
    " splitbuttondropdown=normal,hot,pressed,disabled,checked,hotchecked separator separatorvert",
    "rebar: gripper grippervert band chevron=normal,hot,pressed,disabled chevronvert=normal,hot,pressed,disabled",
    "status: pane gripperpane gripper",
    "treeview: treeitem=normal,hot,selected,disabled,selectednotfocus glyph=closed,opened branch",
    "header: headeritem=normal,hot,pressed headeritemleft=normal,hot,pressed headeritemright=normal,hot,pressed"
    " headersortarrow=sortedup,sorteddown",
    "progress: bar barvert chunk chunkvert",
    "tab: tabitem=normal,hot,selected,disabled,focused tabitemleftedge=normal,hot,selected,disabled,focused"
    " tabitemrightedge=normal,hot,selected,disabled,focused tabitembothedge=normal,hot,selected,disabled,focused"
    " toptabitem=normal,hot,selected,disabled,focused toptabitemleftedge=normal,hot,selected,disabled,focused"
    " toptabitemrightedge=normal,hot,selected,disabled,focused toptabitembothedge=normal,hot,selected,disabled,focused pane body",
    "trackbar: track trackvert thumb=normal,hot,pressed,focused,disabled thumbbottom=normal,hot,pressed,focused,disabled"
    " thumbtop=normal,hot,pressed,focused,disabled thumbvert=normal,hot,pressed,focused,disabled"
    " thumbleft=normal,hot,pressed,focused,disabled thumbright=normal,hot,pressed,focused,disabled tics ticsvert",
    "tooltip: standard=normal,link standardtitle=normal,link balloon=normal,link balloontitle=normal,link close=normal,hot,pressed",
    "window: caption=active,inactive,disabled smallcaption=active,inactive,disabled",
    "globals:", "sysmetrics:",
};

/* Format 4's property numbers, those used here */
static const struct { int id; const char *name; } numbered[] = {
    { 1001, "flatmenus" }, { 1202, "scrollbarwidth" }, { 1208, "menubarwidth" }, { 1209, "menubarheight" },
    { 1601, "scrollbar" }, { 1603, "activecaption" }, { 1604, "inactivecaption" }, { 1605, "menu" }, { 1606, "window" },
    { 1607, "windowframe" }, { 1608, "menutext" }, { 1609, "windowtext" }, { 1610, "captiontext" }, { 1613, "appworkspace" },
    { 1614, "highlight" }, { 1615, "highlighttext" }, { 1616, "btnface" }, { 1617, "btnshadow" }, { 1618, "graytext" },
    { 1619, "btntext" }, { 1620, "inactivecaptiontext" }, { 1621, "btnhighlight" }, { 1622, "dkshadow3d" }, { 1623, "light3d" },
    { 1624, "infotext" }, { 1625, "infobk" }, { 1627, "hottracking" }, { 1628, "gradientactivecaption" },
    { 1629, "gradientinactivecaption" }, { 1630, "menuhilight" }, { 1631, "menubar" },
    { 204, "color" }, { 2201, "transparent" }, { 2203, "borderonly" }, { 2206, "glyphtransparent" }, { 2207, "glyphonly" },
    { 2401, "imagecount" }, { 2403, "bordersize" }, { 2411, "progresschunksize" }, { 2412, "progressspacesize" },
    { 2419, "truesizestretchmark" }, { 2420, "mindpi1" }, { 2421, "mindpi2" }, { 2422, "mindpi3" }, { 2423, "mindpi4" },
    { 2424, "mindpi5" }, { 3001, "imagefile" }, { 3002, "imagefile1" }, { 3003, "imagefile2" }, { 3004, "imagefile3" },
    { 3005, "imagefile4" }, { 3006, "imagefile5" }, { 3008, "glyphimagefile" }, { 3404, "minsize1" }, { 3405, "minsize2" },
    { 3406, "minsize3" }, { 3407, "minsize4" }, { 3408, "minsize5" }, { 3601, "sizingmargins" }, { 3602, "contentmargins" },
    { 3801, "bordercolor" }, { 3802, "fillcolor" }, { 3803, "textcolor" }, { 3809, "transparentcolor" },
    { 3820, "glyphtransparentcolor" }, { 4001, "bgtype" }, { 4004, "sizingtype" }, { 4005, "halign" }, { 4007, "valign" },
    { 4011, "imagelayout" }, { 4012, "glyphtype" }, { 4013, "imageselecttype" },
};

/* Enumerations, as numbers in both formats */
static const struct { const char *property, *values; } enumerations[] = {
    { "bgtype", "imagefile,borderfill,none" },   { "sizingtype", "truesize,stretch,tile" },
    { "halign", "left,center,right" },           { "valign", "top,center,bottom" },
    { "imagelayout", "vertical,horizontal" },    { "glyphtype", "none,imageglyph,fontglyph" },
    { "imageselecttype", "none,size,dpi" },
};
enum { IMAGE_FILE, BORDER_FILL, NO_BACKGROUND };
enum { TRUE_SIZE, STRETCH, TILE };
enum { SELECT_NONE, SELECT_SIZE, SELECT_DPI };

typedef struct {
    int w, h;
    guint32 *pixels; /* premultiplied; NULL for a picture that can't be read */
    bool alpha;      /* has its own transparency: no color stands for nothing */
} Image;

struct Theme {
    Module module;
    bool modern;
    int dpi;
    char *name;           /* what theme_open was asked for */
    GHashTable *parts;    /* "class|part|state" -> its own properties: name -> text */
    GHashTable *bases;    /* class -> the class it takes the rest from */
    GHashTable *images;   /* file -> Image */
    GHashTable *rendered; /* "class|part|state|WxH" -> cairo_surface_t */
    gsize kept;           /* pixels in rendered */
};

/* TEXT's place among the words of LIST, or -1 */
static int place_in(const char *list, char separator, const char *text)
{
    const size_t length = strlen(text);
    int place = 0;
    for (const char *at = list; at; place++) {
        const char *end = strchr(at, separator);
        if ((end ? (size_t)(end - at) : strlen(at)) == length && !strncmp(at, text, length))
            return place;
        at = end ? end + 1 : NULL;
    }
    return -1;
}

/* The numbers of a part and a state from their names; false when they are not used here */
static bool numbers_of(const char *cls, const char *part, const char *state, int *part_id, int *state_id)
{
    const char *application = strstr(cls, "::");
    const char *known = application ? application + 2 : cls, *line = NULL;
    for (gsize i = 0; i < G_N_ELEMENTS(names) && !line; i++)
        if (g_str_has_prefix(names[i], known) && names[i][strlen(known)] == ':')
            line = strchr(names[i], ':') + 1;
    *part_id = *state_id = 0;
    if (!line)
        return !*part && !*state;
    char **words = g_strsplit(line, " ", -1);
    const char *states = words[0];
    bool found = !*part;
    for (int i = 1; words[i] && !found; i++) {
        char *equals = strchr(words[i], '=');
        if (equals)
            *equals = 0;
        if (!strcmp(words[i], part)) {
            found = true;
            *part_id = i;
            states = equals ? equals + 1 : "";
        }
    }
    if (found && *state) {
        *state_id = place_in(states, ',', state) + 1;
        found = *state_id > 0;
    }
    g_strfreev(words);
    return found;
}

static int numbers_in(const char *text, int *out, int most)
{
    int count = 0;
    while (text && *text && count < most) {
        char *end;
        const char *digits = *text == '-' ? text + 1 : text;
        if (!g_ascii_isdigit(*digits)) {
            text++;
            continue;
        }
        out[count++] = (int)strtol(text, &end, 10);
        text = end;
    }
    return count;
}

/* The strings of a list (each ends with a 0) */
static char **strings(Bytes b)
{
    GPtrArray *list = g_ptr_array_new();
    for (gint64 at = 0; u16at(b, at);) {
        glong units = 0;
        while (u16at(b, at + 2 * units))
            units++;
        gunichar2 *copy = g_new0(gunichar2, units + 1);
        for (glong i = 0; i < units; i++)
            copy[i] = (gunichar2)u16at(b, at + 2 * i);
        char *text = g_utf16_to_utf8(copy, units, NULL, NULL, NULL);
        g_free(copy);
        g_ptr_array_add(list, text ? text : g_strdup(""));
        at += 2 * ((gint64)units + 1);
    }
    g_ptr_array_add(list, NULL);
    return (char **)g_ptr_array_free(list, FALSE);
}

static int string_place(char **list, const char *name)
{
    for (int i = 0; list[i]; i++)
        if (name && !g_ascii_strcasecmp(list[i], name))
            return i;
    return 0;
}

/* ---- Images ---- */

static void free_image(void *data)
{
    Image *i = data;
    g_free(i->pixels);
    g_free(i);
}

/* An RT_BITMAP. With an alpha channel in use, or magenta for "nothing". */
static void read_bitmap(Image *out, Bytes r)
{
    const gint64 header = u32at(r, 0);
    const int width = (int)u32at(r, 4), tall = (int)u32at(r, 8), height = abs(tall), bits = (int)u16at(r, 14);
    const guint32 packing = u32at(r, 16);
    if (header < 40 || width <= 0 || width > 8192 || height <= 0 || height > 8192 || packing == 1 || packing == 2 ||
        (bits != 1 && bits != 4 && bits != 8 && bits != 24 && bits != 32))
        return;
    const int used = (int)u32at(r, 32), colors = bits <= 8 ? (used > 0 && used <= 256 ? used : 1 << bits) : 0;
    const gint64 stride = ((gint64)width * bits + 31) / 32 * 4;
    const gint64 pixels = header + colors * 4 + (packing == 3 && header == 40 ? 12 : 0);
    if ((guint64)(pixels + stride * height) > r.size)
        return;
    guint32 *to = out->pixels = g_new(guint32, (gsize)width * height);
    out->w = width;
    out->h = height;
    for (int y = 0; y < height; y++) {
        const gint64 row = pixels + (tall > 0 ? height - 1 - y : y) * stride;
        for (int x = 0; x < width; x++) {
            guint32 c;
            if (bits <= 8) {
                const guint32 index = u8at(r, row + x * bits / 8) >> (8 - bits - x * bits % 8) & ((1 << bits) - 1);
                c = u32at(r, header + index * 4) & 0xffffff;
            } else {
                c = bits == 32 ? u32at(r, row + x * 4) : u16at(r, row + x * 3) | u8at(r, row + x * 3 + 2) << 16;
            }
            to[y * width + x] = c;
            out->alpha = out->alpha || c >> 24;
        }
    }
    for (gsize i = 0; i < (gsize)width * height; i++) {
        const guint32 c = to[i], a = c >> 24;
        to[i] = !out->alpha ? c | 0xff000000u
                : a << 24 | (c >> 16 & 255) * a / 255 << 16 | (c >> 8 & 255) * a / 255 << 8 | (c & 255) * a / 255;
    }
}

/* Format 4's images: the colors have the alpha multiplied in already. */
static void read_png(Image *out, Bytes r)
{
    png_image image = { .version = PNG_IMAGE_VERSION };
    if (!r.size || !png_image_begin_read_from_memory(&image, r.data, r.size))
        return;
    if (image.width && image.width <= 8192 && image.height && image.height <= 16384) {
#if G_BYTE_ORDER == G_LITTLE_ENDIAN
        image.format = PNG_FORMAT_BGRA;
#else
        image.format = PNG_FORMAT_ARGB;
#endif
        guint32 *pixels = g_new0(guint32, (gsize)image.width * image.height);
        if (png_image_finish_read(&image, NULL, pixels, 0, NULL)) {
            *out = (Image){ (int)image.width, (int)image.height, pixels, true };
            return;
        }
        g_free(pixels);
    }
    png_image_free(&image);
}

static const Image *image_of(const Theme *t, const char *file)
{
    Image *found = g_hash_table_lookup(t->images, file);
    if (!found) {
        found = g_new0(Image, 1);
        if (t->modern) {
            read_png(found, module_resource(&t->module, "IMAGE", 0, NULL, atoi(file)));
        } else {
            char *resource = g_strdelimit(g_strdup(file), "\\/. ", '_');
            read_bitmap(found, module_resource(&t->module, NULL, 2 /* RT_BITMAP */, resource, 0));
            g_free(resource);
        }
        g_hash_table_insert(t->images, g_strdup(file), found);
    }
    return found;
}

/* ---- Reading ---- */

static GHashTable *section_of(Theme *t, const char *cls, int part, int state)
{
    char *key = g_strdup_printf("%s|%d|%d", cls, part, state);
    GHashTable *section = g_hash_table_lookup(t->parts, key);
    if (section) {
        g_free(key);
        return section;
    }
    section = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    g_hash_table_insert(t->parts, key, section);
    return section;
}

/* [application::class.part(state)] */
static GHashTable *ini_section(Theme *t, char *line)
{
    char *close = strrchr(line, ']');
    if (!close)
        return NULL;
    *close = 0;
    char *name = line + 1, *state = strchr(name, '('), *part = NULL;
    if (state) {
        *state++ = 0;
        if (strchr(state, ')'))
            *strchr(state, ')') = 0;
        g_strstrip(state);
    }
    if ((part = strchr(name, '.')))
        *part++ = 0;
    int part_id, state_id;
    g_strstrip(name);
    if (part)
        g_strstrip(part);
    return numbers_of(name, part ? part : "", state ? state : "", &part_id, &state_id)
           ? section_of(t, name, part_id, state_id) : NULL;
}

static bool read_ini(Theme *t, const char *color, const char *size)
{
    char **colors = strings(module_resource(&t->module, "COLORNAMES", 0, NULL, 1));
    char **sizes = strings(module_resource(&t->module, "SIZENAMES", 0, NULL, 1));
    char **files = strings(module_resource(&t->module, "FILERESNAMES", 0, NULL, 1));
    const int file = (int)g_strv_length(sizes) * string_place(colors, color) + string_place(sizes, size);
    const Bytes r = module_resource(&t->module, "TEXTFILE", 0, file < (int)g_strv_length(files) ? files[file] : "", 0);
    gunichar2 *units = g_new0(gunichar2, r.size / 2 + 1);
    for (gsize i = 0; i < r.size / 2; i++)
        units[i] = (gunichar2)u16at(r, 2 * (gint64)i);
    char *all = g_utf16_to_utf8(units, (glong)(r.size / 2), NULL, NULL, NULL);
    GHashTable *section = NULL;
    for (char *line = all, *next; line && *line; line = next) {
        next = strchr(line, '\n');
        if (next)
            *next++ = 0;
        if (strchr(line, ';'))
            *strchr(line, ';') = 0;
        for (char *c = line; *c; c++)
            *c = g_ascii_tolower(*c);
        g_strstrip(line);
        if (*line == '[') {
            section = ini_section(t, line);
            continue;
        }
        char *value = strchr(line, '=');
        if (!section || !value)
            continue;
        *value++ = 0;
        g_strstrip(line);
        g_strstrip(value);
        char *number = NULL;
        for (gsize i = 0; i < G_N_ELEMENTS(enumerations) && !number; i++)
            if (!strcmp(line, enumerations[i].property))
                number = g_strdup_printf("%d", place_in(enumerations[i].values, ',', value));
        g_hash_table_replace(section, g_strdup(line), number ? number : g_strdup(value));
    }
    g_free(all);
    g_free(units);
    g_strfreev(colors);
    g_strfreev(sizes);
    g_strfreev(files);
    return g_hash_table_size(t->parts) > 0;
}

/* VMAP names the variants, CMAP the classes; a VARIANT is a list of records:
 * property, type, class, part, state, resource, 0, size, and the value
 * padded to 8 bytes (none when it is a resource). */
static bool read_binary(Theme *t, const char *color, const char *size)
{
    enum { TYPE_STRING = 201, TYPE_COLOR = 204, TYPE_FILE = 206 };
    const Bytes variants = module_resource(&t->module, "VMAP", 0, "VMAP", 0);
    char *variant = NULL;
    for (gint64 at = 0; u32at(variants, at);) {
        char *name[3] = { NULL, NULL, NULL };
        for (int i = 0; i < 3; i++) {
            const guint32 count = u32at(variants, at);
            if (!count || count > 1000)
                break;
            GString *s = g_string_new(NULL);
            for (guint32 k = 0; k < count && u16at(variants, at + 4 + 2 * (gint64)k); k++)
                g_string_append_unichar(s, u16at(variants, at + 4 + 2 * (gint64)k));
            name[i] = g_string_free(s, FALSE);
            at = (at + 4 + (gint64)count * 2 + 3) & ~(gint64)3;
        }
        const bool whole = name[2], wanted = whole && color && size && !g_ascii_strcasecmp(name[2], color) &&
                                             !g_ascii_strcasecmp(name[1], size);
        if (whole && (!variant || wanted)) {
            g_free(variant);
            variant = g_strdup(name[0]);
        }
        for (int i = 0; i < 3; i++)
            g_free(name[i]);
        if (!whole || wanted)
            break;
    }
    const Bytes classes = module_resource(&t->module, "CMAP", 0, "CMAP", 0);
    GPtrArray *known = g_ptr_array_new_with_free_func(g_free);
    int first = -1;
    for (gint64 at = 0; at + 1 < (gint64)classes.size;) {
        GString *s = g_string_new(NULL);
        for (; u16at(classes, at); at += 2)
            g_string_append_unichar(s, g_unichar_tolower(u16at(classes, at)));
        at += 2;
        if (s->len) {
            if (!strcmp(s->str, "globals"))
                first = (int)known->len;
            g_ptr_array_add(known, g_string_free(s, FALSE));
        } else {
            g_string_free(s, TRUE);
        }
    }
    const Bytes r = module_resource(&t->module, "VARIANT", 0, variant ? variant : "NORMAL", 0);
    GHashTable *section = NULL;
    int last[3] = { -1, -1, -1 };
    for (gint64 at = 0; at + 32 <= (gint64)r.size;) {
        const int id = (int)u32at(r, at), type = (int)u32at(r, at + 4), cls = (int)u32at(r, at + 8), part = (int)u32at(r, at + 12),
                  state = (int)u32at(r, at + 16), resource = (int)u32at(r, at + 20), length = (int)u32at(r, at + 28);
        const gint64 data = at + 32;
        at = data + (resource || length < 0 ? 0 : ((gint64)length + 7) & ~(gint64)7);
        const char *property = NULL;
        for (gsize i = 0; i < G_N_ELEMENTS(numbered) && !property; i++)
            if (numbered[i].id == id)
                property = numbered[i].name;
        /* The controls that an application draws by itself (Explorer's, the taskbar's) are not needed. */
        if (!property || cls < 0 || cls >= (int)known->len || strstr(known->pdata[cls], "::"))
            continue;
        GString *value = g_string_new(NULL);
        if (resource) {
            if (type == TYPE_FILE)
                g_string_append_printf(value, "%d", resource);
        } else if (type == TYPE_COLOR) {
            g_string_append_printf(value, "%u %u %u", u8at(r, data), u8at(r, data + 1), u8at(r, data + 2));
        } else if (type != TYPE_STRING) {
            for (int i = 0; i + 4 <= MIN(length, 64); i += 4)
                g_string_append_printf(value, "%s%d", i ? " " : "", (int)u32at(r, data + i));
        }
        if (resource && type != TYPE_FILE) {
            g_string_free(value, TRUE);
            continue;
        }
        if (!section || last[0] != cls || last[1] != part || last[2] != state)
            section = section_of(t, known->pdata[cls], part, state);
        last[0] = cls, last[1] = part, last[2] = state;
        g_hash_table_replace(section, g_strdup(property), g_string_free(value, FALSE));
    }
    /* The base class of each class, counted from globals */
    const Bytes b = module_resource(&t->module, "BCMAP", 0, "BCMAP", 0);
    for (int i = 0; first >= 0 && i < (int)u32at(b, 0) && first + i < (int)known->len; i++) {
        const int base = (int)u32at(b, 4 + 4 * i);
        if (base >= 0 && base != i && first + base < (int)known->len)
            g_hash_table_replace(t->bases, g_strdup(known->pdata[first + i]), g_strdup(known->pdata[first + base]));
    }
    g_ptr_array_free(known, TRUE);
    g_free(variant);
    return g_hash_table_size(t->parts) > 0;
}

static void theme_free(Theme *t)
{
    module_close(&t->module);
    g_free(t->name);
    g_hash_table_destroy(t->parts);
    g_hash_table_destroy(t->bases);
    g_hash_table_destroy(t->images);
    g_hash_table_destroy(t->rendered);
    g_free(t);
}

Theme *theme_open(const char *file, const char *color, const char *size, int dpi)
{
    static Theme *last;
    if (!file || !*file)
        return NULL;
    char *name = g_strdup_printf("%s|%s|%s|%d", file, color ? color : "", size ? size : "", dpi);
    if (last && !strcmp(last->name, name)) {
        g_free(name);
        return last;
    }
    Theme *t = g_new0(Theme, 1);
    t->name = name;
    t->dpi = dpi;
    t->parts = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)g_hash_table_destroy);
    t->bases = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    t->images = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, free_image);
    t->rendered = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)cairo_surface_destroy);
    const guint32 version = module_open(&t->module, file)
                            ? u16at(module_resource(&t->module, "PACKTHEM_VERSION", 0, NULL, 1), 0) : 0;
    t->modern = version == 4;
    if (version == 4 ? !read_binary(t, color, size) : version != 3 || !read_ini(t, color, size)) {
        theme_free(t);
        return NULL;
    }
    if (last)
        theme_free(last);
    return last = t;
}

bool theme_modern(const Theme *t)
{
    return t && t->modern;
}

/* ---- Properties ---- */

static const char *value_of(const Theme *t, const char *cls, int part, int state, const char *property)
{
    const int places[][2] = { { part, state }, { part, 0 }, { 0, 0 } };
    const char *name = cls;
    for (int depth = 0; depth < 6 && name; depth++) {
        for (int i = 0; i < 3; i++) {
            char key[128];
            g_snprintf(key, sizeof(key), "%s|%d|%d", name, places[i][0], places[i][1]);
            GHashTable *section = g_hash_table_lookup(t->parts, key);
            const char *value = section ? g_hash_table_lookup(section, property) : NULL;
            if (value)
                return value;
        }
        /* An application's class takes the rest from the class of the same name, every class from globals */
        const char *base = g_hash_table_lookup(t->bases, name), *application = strstr(name, "::");
        name = base ? base : application ? application + 2 : !strcmp(name, "globals") ? NULL : "globals";
    }
    return NULL;
}

bool theme_has(const Theme *t, const char *cls, int part)
{
    char key[128];
    g_snprintf(key, sizeof(key), "%s|%d|0", cls, part);
    return t && g_hash_table_contains(t->parts, key);
}

int theme_number(const Theme *t, const char *cls, int part, int state, const char *property, int otherwise)
{
    const char *value = value_of(t, cls, part, state, property);
    int n;
    if (!value)
        return otherwise;
    if (g_str_has_prefix(value, "true"))
        return 1;
    if (g_str_has_prefix(value, "false"))
        return 0;
    return numbers_in(value, &n, 1) ? n : otherwise;
}

guint32 theme_color(const Theme *t, const char *cls, int part, int state, const char *property, guint32 otherwise)
{
    int n[3];
    return numbers_in(value_of(t, cls, part, state, property), n, 3) < 3 ? otherwise
           : (guint32)((n[0] & 255) << 16 | (n[1] & 255) << 8 | (n[2] & 255));
}

Edges theme_margins(const Theme *t, const char *cls, int part, int state, const char *property)
{
    int n[4];
    if (numbers_in(value_of(t, cls, part, state, property), n, 4) < 4)
        return (Edges){ 0, 0, 0, 0 };
    for (int i = 0; i < 4; i++)
        n[i] = CLAMP(n[i], 0, 4096);
    return (Edges){ n[0], n[1], n[2], n[3] };
}

/* ---- Drawing ---- */

static const char *image_name(const Theme *t, const char *cls, int part, int state, int w, int h, bool glyph)
{
    /* With a glyph, the numbered files are the glyph's. */
    const bool glyphs = theme_number(t, cls, part, state, "glyphtype", 0) == 1;
    if (glyph) {
        const char *own = value_of(t, cls, part, state, "glyphimagefile");
        if (own && *own)
            return own;
    }
    const int select = theme_number(t, cls, part, state, "imageselecttype", SELECT_NONE);
    if (select > SELECT_NONE && glyph == glyphs) {
        for (int i = 5; i >= 1; i--) {
            char property[16];
            g_snprintf(property, sizeof(property), "imagefile%d", i);
            const char *file = value_of(t, cls, part, state, property);
            if (!file || !*file)
                continue;
            if (i == 1)
                return file;
            int least[2];
            if (select == SELECT_DPI) {
                g_snprintf(property, sizeof(property), "mindpi%d", i);
                if (theme_number(t, cls, part, state, property, 100000) <= t->dpi)
                    return file;
            } else {
                g_snprintf(property, sizeof(property), "minsize%d", i);
                if (numbers_in(value_of(t, cls, part, state, property), least, 2) == 2 && least[0] <= w && least[1] <= h)
                    return file;
            }
        }
    }
    if (glyph)
        return NULL;
    const char *file = value_of(t, cls, part, state, "imagefile");
    if (!file || !*file)
        file = value_of(t, cls, part, state, "stockimagefile");
    return file && *file ? file : NULL;
}

/* The part of IMAGE that shows STATE */
static Box state_box(const Theme *t, const Image *image, const char *cls, int part, int state)
{
    const int count = MAX(1, theme_number(t, cls, part, state, "imagecount", 1));
    const int at = state >= 1 && state <= count ? state - 1 : 0;
    if (theme_number(t, cls, part, state, "imagelayout", 1) == 0)
        return box(0, image->h / count * at, image->w, image->h / count);
    return box(image->w / count * at, 0, image->w / count, image->h);
}

Box theme_size(const Theme *t, const char *cls, int part, int state)
{
    const char *name = image_name(t, cls, part, state, 1, 1, false);
    if (!name)
        name = image_name(t, cls, part, state, 1, 1, true);
    const Image *image = name ? image_of(t, name) : NULL;
    if (!image || !image->pixels)
        return box(0, 0, 0, 0);
    const Box b = state_box(t, image, cls, part, state);
    return box(0, 0, b.w, b.h);
}

typedef struct {
    const Image *image;
    Box from;
    bool clear; /* COLOR stands for nothing */
    guint32 color;
} Source;

static inline guint32 over(guint32 below, guint32 above)
{
    const guint32 left = 255 - (above >> 24);
    if (!left)
        return above;
    guint32 out = 0;
    for (int shift = 0; shift < 32; shift += 8)
        out |= MIN(255, (above >> shift & 255) + ((below >> shift & 255) * left + 127) / 255) << shift;
    return out;
}

/* The rectangle FROM of a state's image over TO: the nearest pixels, or tiles when there is room for one */
static void copy_pixels(guint32 *target, int width, Box to, const Source *s, Box from, bool tile, bool blend)
{
    if (from.w <= 0 || from.h <= 0 || to.w <= 0 || to.h <= 0)
        return;
    for (int y = 0; y < to.h; y++) {
        const int sy = from.y + (tile && to.h >= from.h ? y % from.h : (int)((2 * (gint64)y + 1) * from.h / (2 * to.h)));
        const guint32 *in = s->image->pixels + (gsize)(s->from.y + sy) * s->image->w + s->from.x + from.x;
        guint32 *out = target + (gsize)(to.y + y) * width + to.x;
        for (int x = 0; x < to.w; x++) {
            guint32 c = in[tile && to.w >= from.w ? x % from.w : (int)((2 * (gint64)x + 1) * from.w / (2 * to.w))];
            if (s->clear && (c & 0xffffff) == s->color)
                c = 0;
            out[x] = blend ? over(out[x], c) : c;
        }
    }
}

static bool source_of(const Theme *t, Source *s, const char *name, const char *cls, int part, int state,
                      const char *flag, const char *color)
{
    s->image = name ? image_of(t, name) : NULL;
    if (!s->image || !s->image->pixels)
        return false;
    s->from = state_box(t, s->image, cls, part, state);
    s->clear = !s->image->alpha;
    s->color = theme_number(t, cls, part, state, flag, 0) ? theme_color(t, cls, part, state, color, 0xff00ff) : 0xff00ff;
    return s->from.w > 0 && s->from.h > 0;
}

/* The largest W by H that keeps the proportions in the room of BW by BH */
static void keep_aspect(int *w, int *h, int bw, int bh)
{
    const int wide = (int)((gint64)bh * *w / *h);
    if (wide <= bw) {
        *w = wide;
        *h = bh;
    } else {
        *h = (int)((gint64)bw * *h / *w);
        *w = bw;
    }
}

/* An image in its own size (smaller when there is no room), at the part's alignment */
static void place_image(const Theme *t, guint32 *out, int width, int height, const Source *s, const char *cls, int part, int state,
                        int stretch_mark)
{
    int w = s->from.w, h = s->from.h;
    if (stretch_mark > 0 && MIN(width * 100 / w, height * 100 / h) >= 100 + stretch_mark)
        keep_aspect(&w, &h, width, height);
    if (w > width || h > height)
        keep_aspect(&w, &h, width, height);
    if (w <= 0 || h <= 0)
        return;
    const int across = theme_number(t, cls, part, state, "halign", 1), down = theme_number(t, cls, part, state, "valign", 1);
    copy_pixels(out, width, box(across == 0 ? 0 : across == 2 ? width - w : (width - w) / 2,
                                down == 0 ? 0 : down == 2 ? height - h : (height - h) / 2, w, h),
                s, box(0, 0, s->from.w, s->from.h), false, true);
}

static void fit(int *a, int *b, int room)
{
    if (*a + *b > room) {
        const int sum = *a + *b;
        *a = *a * room / sum;
        *b = room - *a;
    }
}

static void render(const Theme *t, guint32 *out, int width, int height, const char *cls, int part, int state)
{
    const char *plain = value_of(t, cls, part, state, "imagefile");
    const int type = theme_number(t, cls, part, state, "bgtype", !plain || !*plain ? NO_BACKGROUND : IMAGE_FILE);
    Source s;
    if (type == BORDER_FILL) {
        const int border = theme_number(t, cls, part, state, "bordersize", 1);
        const guint32 inside = theme_color(t, cls, part, state, "fillcolor", 0xffffff) | 0xff000000u;
        const guint32 line = theme_color(t, cls, part, state, "bordercolor", 0) | 0xff000000u;
        for (int y = 0; y < height; y++)
            for (int x = 0; x < width; x++)
                out[(gsize)y * width + x] = MIN(MIN(x, width - 1 - x), MIN(y, height - 1 - y)) < border ? line : inside;
    } else if (type == IMAGE_FILE && !theme_number(t, cls, part, state, "glyphonly", 0) &&
               source_of(t, &s, image_name(t, cls, part, state, width, height, false), cls, part, state, "transparent", "transparentcolor")) {
        const int sizing = theme_number(t, cls, part, state, "sizingtype", STRETCH);
        if (sizing == TRUE_SIZE) {
            place_image(t, out, width, height, &s, cls, part, state, theme_number(t, cls, part, state, "truesizestretchmark", 0));
        } else {
            Edges from = theme_margins(t, cls, part, state, "sizingmargins");
            fit(&from.left, &from.right, s.from.w);
            fit(&from.top, &from.bottom, s.from.h);
            Edges to = from;
            fit(&to.left, &to.right, width);
            fit(&to.top, &to.bottom, height);
            const int sx[] = { 0, from.left, s.from.w - from.right, s.from.w }, sy[] = { 0, from.top, s.from.h - from.bottom, s.from.h };
            const int dx[] = { 0, to.left, width - to.right, width }, dy[] = { 0, to.top, height - to.bottom, height };
            const bool hollow = theme_number(t, cls, part, state, "borderonly", 0);
            for (int j = 0; j < 3; j++)
                for (int i = 0; i < 3; i++)
                    if (i != 1 || j != 1 || !hollow)
                        copy_pixels(out, width, box(dx[i], dy[j], dx[i + 1] - dx[i], dy[j + 1] - dy[j]), &s,
                                    box(sx[i], sy[j], sx[i + 1] - sx[i], sy[j + 1] - sy[j]), sizing == TILE, false);
        }
    }
    if (type != NO_BACKGROUND && theme_number(t, cls, part, state, "glyphtype", 0) == 1 &&
        source_of(t, &s, image_name(t, cls, part, state, width, height, true), cls, part, state, "glyphtransparent", "glyphtransparentcolor"))
        place_image(t, out, width, height, &s, cls, part, state, 0);
}

void theme_draw(const Theme *theme, cairo_t *cr, Box b, const char *cls, int part, int state)
{
    static cairo_user_data_key_t key;
    Theme *t = (Theme *)theme;
    if (b.w <= 0 || b.h <= 0 || b.w > 16384 || b.h > 16384)
        return;
    char id[160];
    g_snprintf(id, sizeof(id), "%s|%d|%d|%dx%d", cls, part, state, b.w, b.h);
    cairo_surface_t *s = g_hash_table_lookup(t->rendered, id);
    if (!s) {
        if (g_hash_table_size(t->rendered) > 600 || t->kept > 8000000) {
            g_hash_table_remove_all(t->rendered);
            t->kept = 0;
        }
        guint32 *pixels = g_new0(guint32, (gsize)b.w * b.h);
        render(t, pixels, b.w, b.h, cls, part, state);
        s = cairo_image_surface_create_for_data((unsigned char *)pixels, CAIRO_FORMAT_ARGB32, b.w, b.h, b.w * 4);
        cairo_surface_set_user_data(s, &key, pixels, g_free);
        g_hash_table_insert(t->rendered, g_strdup(id), s);
        t->kept += (gsize)b.w * b.h;
    }
    cairo_save(cr);
    cairo_set_source_surface(cr, s, b.x, b.y);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_NEAREST);
    cairo_rectangle(cr, b.x, b.y, b.w, b.h);
    cairo_fill(cr);
    cairo_restore(cr);
}
