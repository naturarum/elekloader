/* SPDX-License-Identifier: GPL-2.0-or-later */
/* screensaver 0.1 (Digitone II OS 1.12): a sine wave that folds and unfolds, in place of the black screen the OS shows
 * after a long time without input. Drawn in code each frame, whole numbers only.
 *
 * The OS counts the UI's 30 Hz ticks without input (0x4002e322, the count at +0xe4 of its Brain object). At +0xec
 * seconds (300) it dims the panel. At +0xf0 seconds (3600), unless the sequencer runs, it puts a TimeoutView on top and
 * switches the lights off (panel command 0xbc with 0, 0x4011fb94). That view fills the screen black. A key, a knob or
 * the transport closes it and resets the count: all of that stays the OS's.
 *
 * Four sites:
 *   0x4002cd88  the limit of 3600 s, an immediate: SS_START_S
 *   0x4002e43a  the call that switches the lights off as the view opens: ss_lights, which leaves them for now
 *   0x40205ca4  TimeoutView's vtable, slot 4 (draw): ss_draw(view, Bitmap)
 *   0x40205cc0  TimeoutView's vtable, slot 11 (the 30 Hz tick): ss_tick(view)
 *
 * The view's word +0x7c is its countdown (LIGHTS OUT IN..., never used by the OS: the view is made with 0). Only the
 * two replaced functions read it, so it counts our frames; a new view starts at 0. After SS_FRAMES the line has gone
 * flat, the screen is black, the lights go off as on the stock OS and nothing is drawn any more: 60 minutes after the
 * last input, as before, so the panel is never lit longer than with the stock OS.
 *
 * The panel's rows run up: the picture's row r is y = 63 - r. A column is one call of the stock rectangle fill
 * 0x40114b22 (bitmap, x0, y0, x1, y1, value). For dn2-cfw (notes/SCR1-screensaver-study.md).
 */
typedef signed char s8;
typedef short s16;

#define FILLRECT ((void (*)(void *, int, int, int, int, int))0x40114b22)
#define BASE_TICK ((void (*)(void *))0x4011c946)        /* what the stock slot 11 calls first */
#define INVALIDATE ((void (*)(void *))0x4011ca9a)
#define LIGHTS ((void (*)(int))0x4011fb94)
#define COUNT(view) (*(volatile int *)((char *)(view) + 0x7c))

#define SS_START_S 900                                  /* as in mod.json's first site */
#define SS_FRAMES ((3600 - SS_START_S) * 30)
#define SS_FOLDING 330                                  /* 11 s folding and unfolding, then 2 s a plain sine */
#define SS_REST 60
#define SS_LEN (SS_FOLDING + SS_REST)
#define SS_AMP 26

#include "ss_art.h"

static int ss_cos1(int p)                               /* 0 .. ONE .. 0 over 256 steps */
{
    return (SS_ONE - ss_sin[(p + 64) & 255]) >> 1;
}

void ss_draw(void *view, void *bmp)
{
    int f = COUNT(view), n, i, x, last = -1, amp, env, gain, bias, step, mid;
    const s8 *a, *b;

    FILLRECT(bmp, 0, 0, 127, 63, 0);
    if (f >= SS_FRAMES)
        return;
    n = f % SS_LEN;
    a = ss_round[(f / SS_LEN) % SS_ROUNDS];
    b = ss_round[(f / SS_LEN + 1) % SS_ROUNDS];
    env = n < SS_FOLDING ? ss_cos1(n * 256 / SS_FOLDING) : 0;
    gain = SS_ONE + ((a[0] - 16) * env >> 4);
    bias = a[1] * env >> 4;
    step = a[2] * 256;                                  /* the wave's width glides to the next round's while it rests */
    if (n >= SS_FOLDING)
        step += (b[2] - a[2]) * 256 * ss_cos1((n - SS_FOLDING) * 128 / SS_REST) >> 12;
    amp = f >> 1;                                       /* it grows out of a flat line and ends in one */
    if (amp > (SS_FRAMES - 1 - f) >> 1)
        amp = (SS_FRAMES - 1 - f) >> 1;
    if (amp > SS_AMP)
        amp = SS_AMP;
    mid = 32 * 256 + (ss_sin[(f >> 4) & 255] * 3 >> 4); /* drifts three rows up and down */

    for (x = 0; x < 128; x++) {
        int lo = 64, hi = -1;
        for (i = 2 * x; i < 2 * x + 2; i++) {           /* two points a column: the folds' tips are narrow */
            int v = (gain * ss_sin[(((i - 128) * step >> 12) + f) & 255] >> 12) + bias, row, l, h;
            v = (v + SS_ONE) & (4 * SS_ONE - 1);        /* reflected at both edges */
            v = (v > 2 * SS_ONE ? 4 * SS_ONE - v : v) - SS_ONE;
            row = (mid - (amp * v >> 4)) >> 8;
            row = row < 0 ? 0 : row > 63 ? 63 : row;
            l = h = row;                                /* joined to the point before */
            if (last >= 0 && last < row)
                l = last + 1;
            else if (last > row)
                h = last - 1;
            if (l < lo)
                lo = l;
            if (h > hi)
                hi = h;
            last = row;
        }
        FILLRECT(bmp, x, 63 - hi, x, 63 - lo, 1);
    }
}

void ss_tick(void *view)
{
    int n = COUNT(view);

    BASE_TICK(view);
    if (n >= SS_FRAMES)
        return;
    COUNT(view) = n + 1;
    if (n + 1 == SS_FRAMES)
        LIGHTS(0);
    INVALIDATE(view);
}

void ss_lights(int on)
{
    (void)on;
}
