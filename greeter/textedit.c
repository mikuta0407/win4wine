/* A text field's caret and selection (textedit.h). What the keys do is what Windows'
 * documentation of edit controls says and what XP's fields do. */
#include "textedit.h"

#include <string.h>
#include <unistd.h>

/* scripts/setup.sh --retain-xp-insecure-behaviors makes it (session/account-setup.c). */
#ifndef RETAIN_XP_INSECURE
#define RETAIN_XP_INSECURE "/etc/win4wine/retain-xp-insecure-behaviors"
#endif

/* What was cut or copied here: winlogon's desktop does not share the user's clipboard either. */
static char *clipboard;

static int length(const GString *text)
{
    return (int)g_utf8_strlen(text->str, -1);
}

static void clamp(TextEdit *e, const GString *text)
{
    int n = length(text);
    e->at = CLAMP(e->at, 0, n);
    e->anchor = CLAMP(e->anchor, 0, n);
}

gboolean text_edit_selection(TextEdit *e, const GString *text, int *from, int *to)
{
    clamp(e, text);
    *from = MIN(e->at, e->anchor);
    *to = MAX(e->at, e->anchor);
    return *from < *to;
}

void text_edit_select_all(TextEdit *e, const GString *text)
{
    e->anchor = 0;
    e->at = length(text);
    e->held = FALSE;
}

void text_edit_to_end(TextEdit *e, const GString *text)
{
    e->at = e->anchor = length(text);
    e->held = FALSE;
}

void text_edit_forget(TextEdit *e)
{
    if (e->erased)
        memset(e->erased, 0, strlen(e->erased));
    g_free(e->erased);
    e->erased = NULL;
}

/* Whether the last change is still that of TEXT, which its owner may have emptied. */
static gboolean remembered(TextEdit *e, const GString *text)
{
    if (e->erased && e->left != length(text))
        text_edit_forget(e);
    return e->erased != NULL;
}

/* The characters FROM to TO go: one change with the last where they adjoin it, as XP undoes several
 * Backspaces, or a word typed and what it replaced, at once. */
static void note_erased(TextEdit *e, const GString *text, int from, int to)
{
    char *gone = g_utf8_substring(text->str, from, to);
    if (remembered(e, text) && !e->inserted && (to == e->changed || from == e->changed)) {
        char *both = to == e->changed ? g_strconcat(gone, e->erased, NULL) : g_strconcat(e->erased, gone, NULL);
        text_edit_forget(e);
        e->erased = both;
        e->changed = from;
    } else {
        text_edit_forget(e);
        e->erased = g_strdup(gone);
        e->changed = from, e->inserted = 0;
    }
    e->left = length(text) - (to - from);
    memset(gone, 0, strlen(gone));
    g_free(gone);
}

static void note_inserted(TextEdit *e, const GString *text, int at)
{
    if (!remembered(e, text) || at != e->changed + e->inserted) {
        text_edit_forget(e);
        e->erased = g_strdup("");
        e->changed = at, e->inserted = 0;
    }
    e->inserted++;
    e->left = length(text) + 1;
}

static void erase(TextEdit *e, GString *text, int from, int to)
{
    note_erased(e, text, from, to);
    gsize start = g_utf8_offset_to_pointer(text->str, from) - text->str;
    gsize end = g_utf8_offset_to_pointer(text->str, to) - text->str, old = text->len;
    g_string_erase(text, start, end - start);
    memset(text->str + text->len, 0, old - text->len);   /* it may be a password */
    e->at = e->anchor = from;
}

static gboolean erase_selection(TextEdit *e, GString *text)
{
    int from, to;
    if (!text_edit_selection(e, text, &from, &to))
        return FALSE;
    erase(e, text, from, to);
    return TRUE;
}

static void insert(TextEdit *e, GString *text, gunichar c, int longest)
{
    if (length(text) >= longest)
        return;
    note_inserted(e, text, e->at);
    gsize at = g_utf8_offset_to_pointer(text->str, e->at) - text->str;
    g_string_insert_unichar(text, at, c);
    e->anchor = ++e->at;
}

/* The last change back, selected; again, and the change is there again. */
static void undo(TextEdit *e, GString *text)
{
    if (!remembered(e, text))
        return;
    char *back = e->erased;
    int at = e->changed, inserted = e->inserted, count = (int)g_utf8_strlen(back, -1);
    e->erased = NULL;
    erase(e, text, at, at + inserted);
    g_string_insert(text, g_utf8_offset_to_pointer(text->str, at) - text->str, back);
    e->inserted = count;
    e->left = length(text);
    e->anchor = at;
    e->at = at + count;
    memset(back, 0, strlen(back));
    g_free(back);
}

static void copy(TextEdit *e, const GString *text)
{
    int from, to;
    if (!text_edit_selection(e, text, &from, &to))
        return;
    g_free(clipboard);
    clipboard = g_utf8_substring(text->str, from, to);
}

static void paste(TextEdit *e, GString *text, int longest)
{
    if (!clipboard)
        return;
    erase_selection(e, text);
    for (const char *p = clipboard; *p; p = g_utf8_next_char(p))
        insert(e, text, g_utf8_get_char(p), longest);
}

static gboolean space_at(const GString *text, int at)
{
    return g_unichar_isspace(g_utf8_get_char(g_utf8_offset_to_pointer(text->str, at)));
}

/* The start of the word before AT; the start of the one after it. A secret is one word. */
static int word_left(const GString *text, int at, gboolean secret)
{
    if (secret)
        return 0;
    while (at > 0 && space_at(text, at - 1))
        at--;
    while (at > 0 && !space_at(text, at - 1))
        at--;
    return at;
}

static int word_right(const GString *text, int at, gboolean secret)
{
    int n = length(text);
    if (secret)
        return n;
    while (at < n && !space_at(text, at))
        at++;
    while (at < n && space_at(text, at))
        at++;
    return at;
}

static gboolean is(const char *name, const char *a, const char *b)
{
    return !strcmp(name, a) || !strcmp(name, b);
}

static gboolean edit_key(TextEdit *e, GString *text, const char *name, gunichar character, gboolean ctrl,
                         gboolean shift, int longest, gboolean secret)
{
    int from, to, target;
    gboolean selected = text_edit_selection(e, text, &from, &to);

    if (is(name, "BackSpace", "Delete") || !strcmp(name, "KP_Delete")) {
        gboolean back = !strcmp(name, "BackSpace");
        if (selected) {
            if (!back && shift && !secret)
                copy(e, text);
            erase(e, text, from, to);
        } else if (back && e->at > 0)
            erase(e, text, e->at - 1, e->at);
        else if (!back && !shift && e->at < length(text))
            erase(e, text, e->at, ctrl ? length(text) : e->at + 1);
        return TRUE;
    }
    if (is(name, "Insert", "KP_Insert")) {
        if (shift)
            paste(e, text, longest);
        else if (ctrl && !secret)
            copy(e, text);
        return TRUE;
    }
    if (is(name, "Home", "KP_Home"))
        target = 0;
    else if (is(name, "End", "KP_End"))
        target = length(text);
    /* An arrow goes on from the caret, whichever end of the selection that is. */
    else if (is(name, "Left", "KP_Left") || is(name, "Up", "KP_Up"))
        target = ctrl ? word_left(text, e->at, secret) : MAX(0, e->at - 1);
    else if (is(name, "Right", "KP_Right") || is(name, "Down", "KP_Down"))
        target = ctrl ? word_right(text, e->at, secret) : MIN(length(text), e->at + 1);
    else {
        if (ctrl) {
            if (is(name, "c", "C") && !secret)
                copy(e, text);
            else if (is(name, "x", "X") && !secret) {
                copy(e, text);
                erase_selection(e, text);
            } else if (is(name, "v", "V"))
                paste(e, text, longest);
            else if (is(name, "z", "Z"))
                undo(e, text);
            else
                return FALSE;
            return TRUE;
        }
        if (character < 32 || character == 127)
            return FALSE;
        erase_selection(e, text);
        insert(e, text, character, longest);
        return TRUE;
    }
    e->at = target;
    if (!shift)
        e->anchor = target;
    return TRUE;
}

gboolean text_edit_key(TextEdit *e, GString *text, const char *name, gunichar character, gboolean ctrl,
                       gboolean shift, int longest, gboolean secret)
{
    /* XP brings back a password that was cleared, for anyone who comes to the keyboard next. Here it does
     * only if asked for, and is not even remembered otherwise. */
    gboolean forget = secret && access(RETAIN_XP_INSECURE, F_OK);
    if (forget)
        text_edit_forget(e);
    gboolean taken = edit_key(e, text, name, character, ctrl, shift, longest, secret);
    if (forget)
        text_edit_forget(e);
    return taken;
}

void text_edit_press(TextEdit *e, const GString *text, int at, gboolean shift, int clicks, gboolean secret)
{
    int n = length(text);
    at = CLAMP(at, 0, n);
    if (clicks % 2 == 0) {
        /* A double click: the word there with the spaces after it. */
        e->anchor = at == n || !space_at(text, at) ? word_left(text, at < n && !secret ? at + 1 : at, secret) : at;
        e->at = word_right(text, e->anchor, secret);
        e->held = FALSE;
        return;
    }
    e->at = at;
    if (!shift)
        e->anchor = at;
    e->held = TRUE;
}

void text_edit_move(TextEdit *e, const GString *text, int at)
{
    if (e->held)
        e->at = CLAMP(at, 0, length(text));
}
