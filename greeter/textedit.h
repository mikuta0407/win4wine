/* The caret and the selection of a one-line text field, as Windows' edit controls
 * have them (textedit.c). The field's text is its owner's; places count characters. */
#ifndef GREETER_TEXTEDIT_H
#define GREETER_TEXTEDIT_H

#include <cairo.h>
#include <glib.h>

typedef struct {
    int at, anchor;     /* the caret, and the selection's other end */
    gboolean held;      /* the pointer's button is down: it selects */
    /* The last change, for Ctrl+Z: ERASED stood at CHANGED, where INSERTED characters are now; LEFT with
     * them in the text. NULL: none. */
    char *erased;
    int changed, inserted, left;
} TextEdit;

/* The selection's ends in TEXT (which may have become shorter); whether there is one. */
gboolean text_edit_selection(TextEdit *edit, const GString *text, int *from, int *to);
/* As the keyboard gives a field the focus: everything selected. */
void text_edit_select_all(TextEdit *edit, const GString *text);
/* Forget the last change (and what it erased). */
void text_edit_forget(TextEdit *edit);
/* The caret after the last character. */
void text_edit_to_end(TextEdit *edit, const GString *text);
/* A key by its X keysym name, with the character it types (0 for none). TEXT holds at most LONGEST
 * characters; a SECRET one is neither copied nor has words, and Ctrl+Z does nothing there unless
 * --retain-xp-insecure-behaviors was given. Whether the key was the field's. */
gboolean text_edit_key(TextEdit *edit, GString *text, const char *name, gunichar character, gboolean ctrl,
                       gboolean shift, int longest, gboolean secret);
/* The pointer's button goes down before character AT, the CLICKS-th time in a row; moves there; goes up. */
void text_edit_press(TextEdit *edit, const GString *text, int at, gboolean shift, int clicks, gboolean secret);
void text_edit_move(TextEdit *edit, const GString *text, int at);

/* The caret, as Windows draws it: the other colour of each pixel under it. */
static inline void text_edit_caret(cairo_t *cr, int x, int y, int height)
{
    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_DIFFERENCE);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_rectangle(cr, x, y, 1, height);
    cairo_fill(cr);
    cairo_restore(cr);
}

#endif
