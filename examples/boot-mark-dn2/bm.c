/* SPDX-License-Identifier: GPL-2.0-or-later */
/* boot-mark (Digitone II OS 1.12): Digiwerk's own start-up animation, "scan and wave". A bar sweeps down and draws
 * DIGI over WERK and a version line (the release, then the build's 4-character name), a sine wave runs under it, an FM
 * operator's, its modulation deepening, then a wipe clears the screen. Drawn in code each frame, no stored frames,
 * over the stock tunnel, which still runs unseen.
 * The power-on screen before it (the logo, B, the version) is the bootloader's and untouched.
 *
 * The main OS has five start-up animations: lists of {function, frames} at 0x4028c694, c6a4, c6b4, c6c4, c6d4. The
 * chooser 0x400d3eea picks the first (the tunnel, 0x400d39ea, 175 frames) unless the stock random generator's first
 * draw is above 32,735, and nothing seeds the generator (its seed function 0x4015099a has no caller), so the tunnel
 * plays on every boot. This mod points that entry at bm_intro (its count, 175, stays). The step 0x400d3dc8 calls it
 * once a frame as it called the tunnel: (the frame, the count, the panel Bitmap 0x42c4c6ac). bm_intro first calls the
 * stock tunnel with the same arguments, so the boot keeps its stock timeline: the tunnel's first frame builds its
 * table for hundreds of millions of instructions at priority 7 (the highest here), and the UI task starts after it,
 * as on every stock boot. A draft that dropped the tunnel freed the CPU at once, the UI task started earlier than on
 * any stock boot, and dn2-cfw's brick checker could not follow that boot (dn2-cfw notes/BM01 section 5). Then
 * bm_intro clears the panel with the stock fill (0x40115074: bitmap, value, mask; as the stock intros do) and sets
 * pixels with
 * the stock setPixel (0x40113e70: bitmap, x, y, value; it checks the bounds). The panel's rows run up: setPixel's
 * y = 0 is the bottom row, so the picture's row r goes to y = 63 - r. 0.1/0.2 put the DIGIWERK mark into the tunnel
 * (its logo blit, 0x400d3ac4); that site is gone: the tunnel draws Elektron's logo into its own source, unseen.
 *
 * The build's name and release: build-name's two texts (0.8), for a build whose container says 1.12 as Elektron's does. Without
 * that mod, or with its texts empty, as before: BM_RELEASE, and the container's version field, which a Digiwerk build up to 0.7.1 set to
 * its name. The main OS caches the container's first 0x20 bytes at 0x4463fc2c (the getter 0x40134850; the
 * flag 0x4463fc28 is 1 once it holds an ELE3 header), +0x14..+0x17 the version field.
 * Read only if the flag is 1 (never fetched from flash here); a character outside the font is a space.
 *
 * bm_art.h is written by dn2-cfw's scripts/bm1_make_boot.py (our own pixel letters and 3 x 5 font). For dn2-cfw.
 */
typedef unsigned char u8;
typedef unsigned short u16;
typedef signed char s8;

#define SET_PIXEL ((void (*)(void *, int, int, int))0x40113e70)
#define FILL ((void (*)(void *, int, int))0x40115074)
#define TUNNEL ((void (*)(int, int, void *))0x400d39ea)
#define HDR_FLAG (*(volatile long *)0x4463fc28)
#define HDR ((const volatile u8 *)0x4463fc2c)

extern const char dw_build[], dw_release[];     /* build-name's; weak (mod.json): a zero word without it */

#include "bm_art.h"

static u16 bm_glyph(int ch)
{
    int i;

    if (ch >= 'a' && ch <= 'z')
        ch -= 'a' - 'A';
    for (i = 0; bm_font_chars[i]; i++)
        if (bm_font_chars[i] == ch)
            return bm_font[i];
    return 0;
}

void bm_intro(int frame, int frames, void *panel)
{
    char text[16];
    int n = 0, i, j, r, x, x0, bar, cut;
    const char *rel = dw_release[0] ? dw_release : BM_RELEASE;

    TUNNEL(frame, frames, panel);       /* the stock intro's work and timing; its picture is drawn over */
    FILL(panel, 0, 1);
    bar = BM_SCAN_RATE * frame;
    cut = frame >= BM_WIPE_START ? (frame - BM_WIPE_START) * BM_WIPE_RATE : 0;

    /* the mark, the rows the bar has passed */
    for (r = 0; r < 64 && r < bar; r++)
        for (x = cut; x < 128; x++)
            if ((bm_mark[16 * r + (x >> 3)] >> (7 - (x & 7))) & 1)
                SET_PIXEL(panel, x, 63 - r, 1);

    /* the version line: the release, then the build's name if there is one */
    while (*rel && n < 8)
        text[n++] = *rel++;
    if (dw_build[0] || HDR_FLAG == 1) {
        text[n++] = ' ';
        text[n++] = ' ';
        for (i = 0; i < 4; i++)
            text[n++] = dw_build[0] ? dw_build[i] : (char)HDR[0x14 + i];
    }
    x0 = (128 - (4 * n - 1)) / 2;
    for (i = 0; i < n; i++) {
        u16 g = bm_glyph(text[i]);
        for (r = 0; r < 5; r++)
            for (j = 0; j < 3; j++) {
                x = x0 + 4 * i + j;
                if (((g >> (14 - 3 * r - j)) & 1) && BM_LINE_ROW + r < bar && x >= cut)
                    SET_PIXEL(panel, x, 63 - (BM_LINE_ROW + r), 1);
            }
    }

    /* the bar */
    if (bar < 64)
        for (x = cut; x < 128; x++)
            SET_PIXEL(panel, x, 63 - bar, 1);

    /* the wave: a carrier phase-modulated by a sine at twice its rate, the depth rising over 60 frames */
    if (frame >= BM_WAVE_START) {
        int t = frame - BM_WAVE_START;
        int ph = 10 * t;
        int depth = 102 * (t < 60 ? t : 60) / 60;
        for (x = cut > BM_WAVE_X0 ? cut : BM_WAVE_X0; x < BM_WAVE_X1; x++) {
            int m = depth * bm_sin[(16 * x + 2 * ph) & 255] / 127;
            int c = bm_sin[(8 * x + ph + m) & 255];
            r = BM_WAVE_ROW + (BM_WAVE_AMP * c + (c >= 0 ? 63 : -63)) / 127;   /* rounded */
            SET_PIXEL(panel, x, 63 - r, 1);
        }
    }
}
