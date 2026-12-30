/* canvas10.c: the picture that startmenu10.c and flyouts10.c draw on */
#ifndef CANVAS10_H
#define CANVAS10_H

extern HDC canvas;
extern DWORD *bits; /* 0xaarrggbb, premultiplied; NULL without memory */
extern int wide, high;

void resize_canvas(int width, int height);
BITMAPINFO picture_info(int width, int height);
DWORD over(DWORD below, DWORD color, int alpha);
DWORD solid(COLORREF color);
/* CLIP may be NULL */
void shade(const RECT *rect, DWORD color, int alpha, const RECT *clip);
void write_text(HFONT with, COLORREF color, int alpha, const WCHAR *string, RECT rect, UINT format, const RECT *clip);
int text_width(HFONT with, const WCHAR *string);
HFONT make_font(const WCHAR *face, int size, int weight, int quality);
BOOL blur_behind(HWND window); /* whether something composes it */

#endif
