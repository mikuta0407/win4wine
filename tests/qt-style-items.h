/* The controls that tests/qt-style-reference.c (Win32, drawn by Wine) and
 * tests/qt-style-gallery.cpp (Qt, drawn by qt/) both show, at the same places.
 * ITEM(kind, x, y, width, height, text, flags) */
#define F_DISABLED 1
#define F_CHECKED 2
#define F_DEFAULT 4
#define F_PARTIAL 8
#define F_PRESSED 16
#define F_VERTICAL 32

#define GALLERY_WIDTH 640
#define GALLERY_HEIGHT 480

#define GALLERY_ITEMS \
    ITEM(PUSH, 10, 10, 75, 23, "OK", F_DEFAULT) \
    ITEM(PUSH, 90, 10, 75, 23, "Cancel", 0) \
    ITEM(PUSH, 170, 10, 75, 23, "&Apply", F_DISABLED) \
    ITEM(PUSH, 250, 10, 75, 23, "Pressed", F_PRESSED) \
    ITEM(CHECK, 10, 42, 100, 16, "Check &one", 0) \
    ITEM(CHECK, 10, 60, 100, 16, "Checked", F_CHECKED) \
    ITEM(CHECK, 10, 78, 100, 16, "Partial", F_PARTIAL) \
    ITEM(CHECK, 10, 96, 100, 16, "Disabled", F_DISABLED) \
    ITEM(CHECK, 10, 114, 100, 16, "Disabled on", F_DISABLED | F_CHECKED) \
    ITEM(CHECK, 10, 132, 100, 16, "Held", F_PRESSED) \
    ITEM(RADIO, 120, 42, 100, 16, "Radio one", 0) \
    ITEM(RADIO, 120, 60, 100, 16, "Selected", F_CHECKED) \
    ITEM(RADIO, 120, 78, 100, 16, "Disabled", F_DISABLED) \
    ITEM(RADIO, 120, 96, 100, 16, "Disabled on", F_DISABLED | F_CHECKED) \
    ITEM(RADIO, 120, 114, 100, 16, "Held", F_PRESSED) \
    ITEM(EDIT, 230, 42, 120, 21, "Edit text", 0) \
    ITEM(EDIT, 230, 68, 120, 21, "Disabled text", F_DISABLED) \
    ITEM(COMBO, 230, 94, 120, 21, "Drop-down list", 0) \
    ITEM(COMBO, 230, 120, 120, 21, "Disabled list", F_DISABLED) \
    ITEM(COMBOEDIT, 230, 146, 120, 21, "Editable", 0) \
    ITEM(SPIN, 360, 42, 70, 21, "42", 0) \
    ITEM(SPIN, 360, 68, 70, 21, "42", F_DISABLED) \
    ITEM(GROUP, 10, 155, 200, 60, "Group box", 0) \
    ITEM(LABEL, 20, 175, 90, 13, "Static text", 0) \
    ITEM(LABEL, 20, 193, 90, 13, "Disabled text", F_DISABLED) \
    ITEM(PROGRESS, 230, 175, 200, 16, "", 0) \
    ITEM(SCROLL, 230, 200, 200, 16, "", 0) \
    ITEM(SCROLL, 230, 222, 200, 16, "", F_DISABLED) \
    ITEM(SCROLL, 440, 42, 16, 196, "", F_VERTICAL) \
    ITEM(SLIDER, 10, 225, 200, 30, "", 0) \
    ITEM(TABS, 10, 265, 230, 100, "", 0) \
    ITEM(LIST, 250, 250, 120, 115, "", 0) \
    ITEM(TREE, 380, 250, 120, 115, "", 0) \
    ITEM(TABLE, 10, 375, 230, 80, "", 0) \
    ITEM(MULTILINE, 470, 42, 150, 100, "Several lines of\nplain text in a\nmulti-line edit.", 0)
