/* An account's picture in XP's size and in Windows 7's, for the logon screens
 * (greeter/welcome.c) and the session (bridge-wm/picture.c, a Windows program).
 *
 * XP's User Accounts writes 48x48 (xp-explorer/helpers/useraccounts.c): that
 * one is the account's picture everywhere. Windows 7's are 126x126; the one
 * chosen there is also kept whole beside the small one, as ".large-NAME".
 * It belongs to the small picture only while it shrinks to the same bytes, so
 * a picture that XP or an administrator writes later takes its place without
 * knowing of it. Both are 24-bit bitmaps, rows from the bottom up. */
#ifndef WIN4WINE_ACCOUNT_PICTURE_H
#define WIN4WINE_ACCOUNT_PICTURE_H

#include <string.h>

#define PICTURE_HEADER 54
#define PICTURE_SMALL 48
#define PICTURE_LARGE 126
#define PICTURE_STRIDE(side) (((side) * 3 + 3) / 4 * 4)
#define PICTURE_BYTES(side) (PICTURE_HEADER + PICTURE_STRIDE(side) * (side))

static inline unsigned picture_number(const unsigned char *at, int bytes)
{
    unsigned value = 0;
    while (bytes--)
        value = value << 8 | at[bytes];
    return value;
}

/* The headers of a picture of SIDE: BITMAPFILEHEADER and BITMAPINFOHEADER. */
static inline void picture_header(unsigned char *data, int side)
{
    const unsigned fields[][3] = {{2, 4, (unsigned)PICTURE_BYTES(side)}, {10, 4, PICTURE_HEADER}, {14, 4, 40},
                                  {18, 4, (unsigned)side}, {22, 4, (unsigned)side}, {26, 2, 1}, {28, 2, 24}};
    memset(data, 0, PICTURE_HEADER);
    data[0] = 'B';
    data[1] = 'M';
    for (unsigned i = 0; i < sizeof(fields) / sizeof(fields[0]); i++)
        for (unsigned byte = 0; byte < fields[i][1]; byte++)
            data[fields[i][0] + byte] = (unsigned char)(fields[i][2] >> 8 * byte);
}

/* Whether the PICTURE_BYTES(SIDE) of DATA are such a bitmap, and no other kind. */
static inline int picture_valid(const unsigned char *data, int side)
{
    return data[0] == 'B' && data[1] == 'M' && picture_number(data + 2, 4) == (unsigned)PICTURE_BYTES(side) &&
           picture_number(data + 10, 4) == PICTURE_HEADER && picture_number(data + 14, 4) == 40 &&
           picture_number(data + 18, 4) == (unsigned)side && picture_number(data + 22, 4) == (unsigned)side &&
           picture_number(data + 26, 2) == 1 && picture_number(data + 28, 2) == 24 && picture_number(data + 30, 4) == 0;
}

/* The large picture as the small one: each pixel the mean of what it covers.
 * Whole numbers only, as both programs must get the same bytes. */
static inline void picture_shrink(const unsigned char *large, unsigned char *small)
{
    picture_header(small, PICTURE_SMALL);
    for (int y = 0; y < PICTURE_SMALL; y++)
        for (int x = 0; x < PICTURE_SMALL; x++) {
            /* In 1/48 of a large pixel, this one covers 126 from here on. */
            const int top = y * PICTURE_LARGE, left = x * PICTURE_LARGE;
            unsigned sum[3] = {0, 0, 0};
            for (int v = top / PICTURE_SMALL; v * PICTURE_SMALL < top + PICTURE_LARGE; v++)
                for (int u = left / PICTURE_SMALL; u * PICTURE_SMALL < left + PICTURE_LARGE; u++) {
                    int y0 = v * PICTURE_SMALL, x0 = u * PICTURE_SMALL;
                    int y1 = y0 + PICTURE_SMALL, x1 = x0 + PICTURE_SMALL;
                    unsigned part = (unsigned)((y1 < top + PICTURE_LARGE ? y1 : top + PICTURE_LARGE) -
                                               (y0 > top ? y0 : top)) *
                                    (unsigned)((x1 < left + PICTURE_LARGE ? x1 : left + PICTURE_LARGE) -
                                               (x0 > left ? x0 : left));
                    const unsigned char *from =
                        large + PICTURE_HEADER + v * PICTURE_STRIDE(PICTURE_LARGE) + u * 3;
                    for (int c = 0; c < 3; c++)
                        sum[c] += part * from[c];
                }
            for (int c = 0; c < 3; c++)
                small[PICTURE_HEADER + y * PICTURE_STRIDE(PICTURE_SMALL) + x * 3 + c] =
                    (unsigned char)((sum[c] + PICTURE_LARGE * PICTURE_LARGE / 2) / (PICTURE_LARGE * PICTURE_LARGE));
        }
}

#endif
