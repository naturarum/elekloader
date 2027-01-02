/* SPDX-License-Identifier: GPL-2.0-or-later */
/* screensaver 0.2 (Digitone II OS 1.12): a sine wave that folds and unfolds, in place of the black screen the OS shows
 * after a long time without input; when it calms down between two rounds, DIGIWERK stands above or below it for a moment. Drawn in code
 * each frame, whole numbers only. 0.1 was the wave alone.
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
 * 0x40114b22 (bitmap, x0, y0, x1, y1, value). The name comes and goes pixel by pixel, in seven places by turns, so that no
 * pixel is lit for more than a fifth of the time. For dn2-cfw (notes/SCR1-screensaver-study.md).
 *
 * A picture's changes go to the panel over a serial line, 15,625 bytes a second, 10 bytes for 8 x 8 pixels, through a ring of 4 KB.
 * When that is full, the OS's writer (0x4000220c) waits in a loop, in the UI's task: no task below it runs then. A wave that folds
 * changes up to 900 bytes a picture, more than the line takes in a thirtieth of a second. So a picture is drawn only when the line
 * has nearly caught up (ss_tick): 24 to 29 a second, and the wave moves as before.
 */
typedef signed char s8;
typedef short s16;

#define FILLRECT ((void (*)(void *, int, int, int, int, int))0x40114b22)
#define BASE_TICK ((void (*)(void *))0x4011c946)        /* what the stock slot 11 calls first */
#define INVALIDATE ((void (*)(void *))0x4011ca9a)
#define LIGHTS ((void (*)(int))0x4011fb94)
/* the panel's line: its DMA's two counters, and the OS's own words about the ring */
#define PANEL_LEFT (*(volatile unsigned short *)0xfc045474)
#define PANEL_ALL (*(volatile unsigned short *)0xfc04547c)
#define PANEL_HEAD (*(volatile unsigned *)0x4058e5d0)
#define PANEL_MORE (*(volatile unsigned *)0x4058e5d8)   /* in the ring, and the DMA has not been told yet */
#define PANEL_TAIL (*(volatile unsigned *)0x4058e5dc)
#define PANEL_ROOM 512                                  /* bytes that may still wait when the next picture is asked for */
#define COUNT(view) (*(volatile int *)((char *)(view) + 0x7c))

#define SS_START_S 900                                  /* as in mod.json's first site */
#define SS_FRAMES ((3600 - SS_START_S) * 30)
#define SS_FOLDING 330                                  /* 11 s folding and unfolding, then 5.7 s of calm */
#define SS_REST 170
#define SS_LEN (SS_FOLDING + SS_REST)
#define SS_AMP (26 * 256)                               /* the wave's height in 1/256 rows, and in the calm */
#define SS_LOW (9 * 256)

#include "ss_art.h"

static int ss_cos1(int p)                               /* 0 .. ONE .. 0 over 256 steps */
{
    return (SS_ONE - ss_sin[(p + 64) & 255]) >> 1;
}

static int ss_soft(int n, int from, int to)             /* 0 .. ONE from one frame to the other */
{
    return n <= from ? 0 : n >= to ? SS_ONE : ss_cos1((n - from) * 128 / (to - from));
}

static int ss_hold(int n, int in0, int in1, int out0, int out1)         /* up, there for a while, and down again */
{
    int up = ss_soft(n, in0, in1), down = SS_ONE - ss_soft(n, out0, out1);
    return up < down ? up : down;
}

/* DIGIWERK, two pixels a cell, its upper left corner at column x0, row y0; much: of 128 pixels how many are there */
static void ss_name(void *bmp, int x0, int y0, int much)
{
    int x, y, from, lit;
    for (y = 0; y < 14; y++)
        for (from = -1, x = 0; x <= 2 * SS_WORD; x++) {
            lit = x < 2 * SS_WORD && (ss_word[x >> 1] >> (y >> 1) & 1)
                  && (much > 127 || ((x * 113 + y * 59 + x * y * 7) * 37 & 127) < much);
            if (lit && from < 0)
                from = x;
            else if (!lit && from >= 0) {
                FILLRECT(bmp, x0 + from, 63 - y0 - y, x0 + x - 1, 63 - y0 - y, 1);
                from = -1;
            }
        }
}

void ss_draw(void *view, void *bmp)
{
    int f = COUNT(view), k, n, i, x, last = -1, amp, env, gain, bias, step, mid, calm = 0;
    const s8 *a, *b;

    FILLRECT(bmp, 0, 0, 127, 63, 0);
    if (f >= SS_FRAMES)
        return;
    n = f % SS_LEN;
    k = f / SS_LEN;
    a = ss_round[k % SS_ROUNDS];
    b = ss_round[(k + 1) % SS_ROUNDS];
    env = n < SS_FOLDING ? ss_cos1(n * 256 / SS_FOLDING) : 0;
    gain = SS_ONE + ((a[0] - 16) * env >> 4);
    bias = a[1] * env >> 4;
    step = a[2] * 256;                                  /* the wave's width glides to the next round's while it rests */
    if (n >= SS_FOLDING) {
        i = n - SS_FOLDING;
        calm = ss_hold(i, 0, 36, SS_REST - 36, SS_REST);
        step += (b[2] - a[2]) * 256 * ss_soft(i, 0, SS_REST) >> 12;
    }
    amp = f * 128;                                      /* it grows out of a flat line and ends in one */
    if (amp > (SS_FRAMES - 1 - f) * 128)
        amp = (SS_FRAMES - 1 - f) * 128;
    if (amp > SS_AMP)
        amp = SS_AMP;
    if (amp > SS_LOW)
        amp -= (amp - SS_LOW) * calm >> 12;
    mid = 32 * 256;                                     /* in the calm it makes room for the name, below and above by turns */
    mid += ((k & 1 ? 17 : 46) * 256 - mid) * calm >> 12;
    mid += ss_sin[(f >> 4) & 255] * 3 >> 4;             /* drifts three rows up and down */

    for (x = 0; x < 128; x++) {
        int lo = 64, hi = -1;
        for (i = 2 * x; i < 2 * x + 2; i++) {           /* two points a column: the folds' tips are narrow */
            int v = (gain * ss_sin[(((i - 128) * step >> 12) + f) & 255] >> 12) + bias, row, l, h;
            v = (v + SS_ONE) & (4 * SS_ONE - 1);        /* reflected at both edges */
            v = (v > 2 * SS_ONE ? 4 * SS_ONE - v : v) - SS_ONE;
            row = (mid - (amp * v >> 12)) >> 8;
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
    i = n - SS_FOLDING;
    if (i > 30 && i < SS_REST - 18)
        ss_name(bmp, 21 + ss_place[k % SS_ROUNDS][0], (k & 1 ? 39 : 11) + ss_place[k % SS_ROUNDS][1],
                ss_hold(i, 30, 58, SS_REST - 46, SS_REST - 18) * 128 >> 12);
}

static unsigned ss_panel(void)                          /* the bytes on their way to the panel, counted as 0x4000220c does */
{
    return ((PANEL_LEFT - PANEL_ALL + PANEL_HEAD - PANEL_TAIL) & 4095) + PANEL_MORE;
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
    if (n + 1 == SS_FRAMES || ss_panel() <= PANEL_ROOM)  /* the last one, black, in any case */
        INVALIDATE(view);
}

void ss_lights(int on)
{
    (void)on;
}
