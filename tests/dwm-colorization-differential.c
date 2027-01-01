/* Compares the colour code of the Wine patch with DwmGetColorizationColor on Windows 7 with composition on; restores the window colour. */
#include <windows.h>
#include <dwmapi.h>
#include <stdio.h>
enum { COLOR, AFTERGLOW, COLOR_BALANCE, AFTERGLOW_BALANCE, BLUR_BALANCE, REFLECTION, OPAQUE_BLEND, COLORIZATION_COUNT };
/* Stored, so that i386's x87 rounds each step to single precision too */
static float single( float value )
{
    volatile float ret = value;
    return ret;
}

/* The colour derived from the parameters, as fitted to DwmGetColorizationColor
 * on Windows 7 (the order of the single precision steps matters for halves).
 * It drops a channel's overflow; the message's colour saturates. */
static DWORD colorization_color( const DWORD *params, BOOL saturate )
{
    /* Rec. 709 */
    static const float weights[3] = { 0.0722f, 0.7152f, 0.2126f }; /* blue, green, red */
    float color_balance, afterglow_balance, luminance = 0.0f, alpha, color, afterglow;
    DWORD ret = 0, value;
    int i;

    color_balance = single( params[COLOR_BALANCE] / 100.0f );
    afterglow_balance = single( params[AFTERGLOW_BALANCE] / 100.0f );
    alpha = single( single( 1.0f - afterglow_balance ) - single( params[BLUR_BALANCE] / 100.0f ) );
    if (alpha > 0.0f) ret = (DWORD)single( single( alpha * 255.0f ) + 0.5f ) << 24;

    for (i = 2; i >= 0; i--)
    {
        color = single( ((params[COLOR] >> (8 * i)) & 0xff) / 255.0f );
        luminance = single( luminance + single( weights[i] * color ) );
    }
    for (i = 0; i < 3; i++)
    {
        color = single( ((params[COLOR] >> (8 * i)) & 0xff) / 255.0f );
        afterglow = single( ((params[AFTERGLOW] >> (8 * i)) & 0xff) / 255.0f );
        afterglow = single( single( single( color_balance * afterglow_balance ) * afterglow ) * luminance );
        color = single( single( color_balance * color ) + afterglow );
        value = single( single( color * 255.0f ) + 0.5f );
        ret |= (saturate ? min( value, 255 ) : value & 0xff) << (8 * i);
    }
    return ret;
}

typedef HRESULT (WINAPI *get_fn)(DWORD *);
typedef HRESULT (WINAPI *set_fn)(const DWORD *, UINT);
static get_fn get; static set_fn set;
static unsigned long checksum, total, rgb_miss, alpha_miss, shown, up, down;
static void one(const DWORD *p)
{
    DWORD real = 0, mine = colorization_color(p, FALSE);
    BOOL opaque;
    set(p, 1);
    DwmGetColorizationColor(&real, &opaque);
    total++;
    checksum = checksum * 31 + mine;
    if ((real ^ mine) & 0xffffff) { rgb_miss++; printf("rgb %08lx %08lx %lu %lu %lu windows %08lx mine %08lx\n", p[0], p[1], p[2], p[3], p[4], real, mine); }
    if ((real ^ mine) >> 24)
    {
        alpha_miss++;
        if (real >> 24 == (mine >> 24) + 1) up++; else down++;
        if (shown++ < 6) printf("ab %lu bb %lu windows %08lx mine %08lx\n", p[3], p[4], real, mine);
    }
}
int main(void)
{
    HMODULE dwm = LoadLibraryA("dwmapi.dll");
    DWORD original[7], p[7], seed = 7, ab, bb, ties = 0;
    int i, f;
    get = (get_fn)(void *)GetProcAddress(dwm, (LPCSTR)127);
    set = (set_fn)(void *)GetProcAddress(dwm, (LPCSTR)131);
    get(original);
    for (ab = 0; ab <= 120; ab++)
        for (bb = 0; bb <= 120; bb++)
        {
            DWORD q[7] = {0x00808080, 0x80808080, 50, ab, bb, 50, 0};
            if (ab + bb < 100 && (100 - ab - bb) % 20 == 10) ties++;
            one(q);
        }
    printf("alpha grid: %lu inputs, %lu exact halves, alpha differs %lu (windows higher %lu)\n",
           total, ties, alpha_miss, up);
    total = rgb_miss = alpha_miss = up = shown = 0;
    for (i = 0; i < 100000; i++)
    {
        DWORD r[7];
        for (f = 0; f < 7; f++) { seed = seed * 1103515245 + 12345; r[f] = seed >> 8; seed = seed * 1103515245 + 12345; r[f] |= seed << 8; }
        p[0] = r[0]; p[1] = r[1]; p[2] = r[2] % 121; p[3] = r[3] % 121; p[4] = r[4] % 121; p[5] = r[5] % 121; p[6] = r[6] & 1;
        one(p);
    }
    printf("random: %lu inputs, rgb differs %lu, alpha differs %lu\n", total, rgb_miss, alpha_miss);
    printf("checksum of my values %08lx\n", checksum);
    set(original, 0);
    return 0;
}
