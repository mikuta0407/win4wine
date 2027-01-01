/* Bitmap, string, icon and dialog resources read from a PE file (no code is
 * read or run): the documented resource directory, nothing else. The screens
 * in this folder draw from the user's own Windows files at run time.
 * Built into each program that needs it (bridge-wm/build.sh). */
#ifndef GREETER_RES_H
#define GREETER_RES_H

#include <cairo.h>
#include <glib.h>

enum { RT_ICON = 3, RT_BITMAP = 2, RT_DIALOG = 5, RT_STRING = 6, RT_GROUP_ICON = 14 };

typedef struct Resources Resources;

/* The file's resources, or NULL when it is no PE file. */
Resources *res_open(const char *path);
void res_free(Resources *r);
/* The whole file. */
const guint8 *res_file(const Resources *r, gsize *size);

/* A resource's name: a number, or a name (TEXT not NULL). */
typedef struct {
    const char *text;
    guint32 number;
} ResName;
#define RES_NUMBER(n) ((ResName){NULL, (n)})
#define RES_TEXT(t) ((ResName){(t), 0})

/* The data of resource TYPE/NAME in LANGUAGE (a LANGID) if it has it, else in
 * its first language (also with LANGUAGE 0); or NULL. */
const guint8 *res_find_in(const Resources *r, ResName type, ResName name, guint32 language, gsize *size);
/* The same for a numbered type and name, in the first language. */
const guint8 *res_find(const Resources *r, guint32 type, guint32 name, gsize *size);

/* The names of the resources of TYPE, in the order of the directory (named
 * ones first, then numbers rising): the order in which ExtractIcon counts an
 * icon's index. COUNT entries, to be freed with res_names_free. */
ResName *res_names(const Resources *r, guint32 type, int *count);
void res_names_free(ResName *names, int count);
/* The LANGIDs of the resources of TYPE, in the order of the directory (guint32). */
GArray *res_languages(const Resources *r, guint32 type);

/* String NUMBER of the string table as UTF-8; "" when there is none (never NULL). */
char *res_string(const Resources *r, guint32 number);
/* The same in LANGUAGE, as res_find_in takes it; R may be NULL. */
char *res_string_in(const Resources *r, guint32 number, guint32 language);
/* The 32-bit image of SIZE pixels in ICON group NAME, as an ARGB32 surface, or NULL. */
cairo_surface_t *res_icon(const Resources *r, ResName name, int size);

/* An extended dialog template (DLGTEMPLATEEX), in dialog units. */
typedef struct {
    char *kind;    /* "Button", "Edit", "Static", "ListBox", "ScrollBar", "ComboBox", or its class's name */
    char *label;   /* its text; "" for a number (LABEL_NUMBER then holds it) */
    guint32 label_number;
    gboolean label_is_number;
    guint32 id, style;
    int x, y, width, height;
} ResControl;

typedef struct {
    char *caption;
    char *face;    /* NULL without a font */
    int size, weight;
    int width, height;
    ResControl *controls;
    int count;
} ResDialog;

/* Dialog NAME in LANGUAGE (or the first, as res_find_in), or NULL when there is
 * none or it is not an extended one. */
ResDialog *res_dialog(const Resources *r, ResName name, guint32 language);
void res_dialog_free(ResDialog *dialog);
/* The control with ID, or NULL. */
const ResControl *res_control(const ResDialog *dialog, guint32 id);

#endif
