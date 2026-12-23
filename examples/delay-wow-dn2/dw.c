/* SPDX-License-Identifier: GPL-2.0-or-later */
/* delay-wow (Digitone II OS 1.12): WOW on Elektron's own delay, from the main processor only (dn2-cfw notes/WOW01).
 * EXPERIMENT. For builds that keep Elektron's delay (not the tape echo builds, whose echo-names uses the same row).
 *
 * The knob: the delay page's (page 17) knob G, the stock row 0x7a "Delay FX Routing" (k 40, frame word 0xa18): on no
 * page in stock, no CC, never read by the stock DSP, saved with the kit (id 16), 1 in every kit. As echo-names' AGE:
 * its maximum 127 (+0x0c), long name "Delay Wow", short "WOW", the plain-number value text (0x400e3030), and on the
 * first ev_tick that finds the tables built: its display entry's steps, curve and picture (+0x04..+0x23) from the
 * delay's HPF knob (row 0x75), the value shown while turning (flag bit 2 cleared), then page 17's knob G <- 0x7a.
 *
 * The sound: the frame handler calls the FX smoother once per frame (0x4002717e, jsr 0x400db28e), which glides the
 * raw FX values into the smoothed row 16 (0x800068e4 + 0xcc2, word k at + 2k) that becomes the frame. dw_smooth
 * (dw.s) calls it, then dw_frame adds a slow wave to the smoothed TIME (k 32) for this frame only: the smoother's
 * state (0x8000de60) and the kit's value are not touched. Elektron's delay glides its read point to a new TIME, so
 * the echo bends in pitch as tape does (sharcvm, notes/WOW01: 0.2-1 Hz pass nearly whole; flutter above about 4 Hz
 * does not, so this is wow only).
 *
 * The wave: 0.55 Hz + 0.13 Hz at 45 % of its swing, so it wanders rather than cycles. Depth: WOW v (0..127, the smoothed
 * word, so a turn glides) -> 2 % pitch x (v / 127)^2 at the top (the tape echo's WOW law: 32 = 0.12 %, 64 = 0.5 %),
 * (the 0.13 Hz part adds about a tenth), scaled by the tempo (frame word 0xd8 = 120 x BPM: the delay's TIME step is 90000 / BPM samples) so the pitch depth
 * is the same at any tempo, and by 1 / 0.94 for the glide's loss at 0.55 Hz. WOW 0 and 1 (every existing kit) change
 * nothing: the frame is Elektron's, bit for bit.
 *
 * 0.2 (the owner, 2026-12-10): two halves. Up to 64 the wave is 0.1's, bit for bit: the two fixed waves, the knob
 * their depth. From 64 to 127 the waves give way to a slewed random source (rs_run), all random at 127, on the
 * same depth law, so 127 is the deepest and the least regular.
 */
typedef unsigned long u32;
typedef long s32;
typedef short s16;
typedef unsigned short u16;

#define DISP   0x4243425cu          /* display table, 0x44 bytes per row */
#define DROW   0x44
#define PAGES  0x42433c00u          /* page records, 0x2c bytes each */
#define PAGE_DELAY 17
#define ROW_WOW  0x7a
#define ROW_HPF  0x75
#define INV_ROUTING 0x400bc72eu     /* row 0x7a's stock glyph: PRE FX / POST FX */
#define INV_KNOB    0x400c0986u     /* row 0x75's: the plain knob */
#define CURVE_KNOB  0x44508e40u     /* row 0x75's acceleration curve */

#ifndef DW_HOST                     /* a host test supplies its own SMOOTH16 and TEMPO */
#define SMOOTH16 ((volatile s16 *)(0x800068e4u + 0xcc2u))   /* the smoothed FX row, word k at k */
#define TEMPO  (*(volatile u16 *)(0x80005e60u + 0xd8u))     /* the frame's tempo word, 120 x BPM */
#endif
#define K_TIME 32
#define K_WOW  40

struct pagerec {
    const char *sname, *lname;
    int rows[8];
    int level;
};

const char dw_long[] = "Delay Wow";
const char dw_short[] = "WOW";

int dw_state;                       /* 0 waiting, 1 the knob is on G, -1 refused (not stock): for the emulator test */
int dw_ticks;
u32 dw_frames;
s32 dw_last;                        /* the last TIME offset added, in words: for the emulator test */

static const s16 sine[257] = {
         0,    804,   1608,   2410,   3212,   4011,   4808,   5602,   6393,   7179,   7962,   8739,
      9512,  10278,  11039,  11793,  12539,  13279,  14010,  14732,  15446,  16151,  16846,  17530,
     18204,  18868,  19519,  20159,  20787,  21403,  22005,  22594,  23170,  23731,  24279,  24811,
     25329,  25832,  26319,  26790,  27245,  27683,  28105,  28510,  28898,  29268,  29621,  29956,
     30273,  30571,  30852,  31113,  31356,  31580,  31785,  31971,  32137,  32285,  32412,  32521,
     32609,  32678,  32728,  32757,  32767,  32757,  32728,  32678,  32609,  32521,  32412,  32285,
     32137,  31971,  31785,  31580,  31356,  31113,  30852,  30571,  30273,  29956,  29621,  29268,
     28898,  28510,  28105,  27683,  27245,  26790,  26319,  25832,  25329,  24811,  24279,  23731,
     23170,  22594,  22005,  21403,  20787,  20159,  19519,  18868,  18204,  17530,  16846,  16151,
     15446,  14732,  14010,  13279,  12539,  11793,  11039,  10278,   9512,   8739,   7962,   7179,
      6393,   5602,   4808,   4011,   3212,   2410,   1608,    804,      0,   -804,  -1608,  -2410,
     -3212,  -4011,  -4808,  -5602,  -6393,  -7179,  -7962,  -8739,  -9512, -10278, -11039, -11793,
    -12539, -13279, -14010, -14732, -15446, -16151, -16846, -17530, -18204, -18868, -19519, -20159,
    -20787, -21403, -22005, -22594, -23170, -23731, -24279, -24811, -25329, -25832, -26319, -26790,
    -27245, -27683, -28105, -28510, -28898, -29268, -29621, -29956, -30273, -30571, -30852, -31113,
    -31356, -31580, -31785, -31971, -32137, -32285, -32412, -32521, -32609, -32678, -32728, -32757,
    -32767, -32757, -32728, -32678, -32609, -32521, -32412, -32285, -32137, -31971, -31785, -31580,
    -31356, -31113, -30852, -30571, -30273, -29956, -29621, -29268, -28898, -28510, -28105, -27683,
    -27245, -26790, -26319, -25832, -25329, -24811, -24279, -23731, -23170, -22594, -22005, -21403,
    -20787, -20159, -19519, -18868, -18204, -17530, -16846, -16151, -15446, -14732, -14010, -13279,
    -12539, -11793, -11039, -10278,  -9512,  -8739,  -7962,  -7179,  -6393,  -5602,  -4808,  -4011,
     -3212,  -2410,  -1608,   -804,      0
};

/* sin(2 pi ph / 2^32) in Q15, linearly interpolated */
static s32 sin15(u32 ph)
{
    u32 i = ph >> 24, f = (ph >> 8) & 0xffff;
    s32 a = sine[i], b = sine[i + 1];
    return a + (((b - a) * (s32)f) >> 16);
}

static u32 ph1, ph2;
#define INC1 1574836u               /* 0.55 Hz at 1500 frames/s: 0.55 / 1500 x 2^32 */
#define INC2 372234u                /* 0.13 Hz */

/* 0.2, the random half: a slewed random source. A new random target every 0.4 to 1.2 s (600..1799 frames), reached
 * along half a cosine, so its speed stays in the band Elektron's delay follows (below about 1 Hz). Its swing is the
 * waves' (1.45 at most). It runs all the time, so turning the knob never restarts it. */
static u32 rs_x = 0x2545f491u;      /* xorshift32 */
static s32 rs_from, rs_to;          /* Q15, |x| <= 32767 */
static u32 rs_ph, rs_step, rs_left;

static u32 rs_next(void)
{
    u32 x = rs_x;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return rs_x = x;
}

static s32 rs_run(u32 stir)
{
    s32 h;
    if (!rs_left) {
        u32 r, len;
        rs_x ^= stir;               /* the knob's and the waves' state at this moment: no two runs alike */
        if (!rs_x)
            rs_x = 0x2545f491u;
        r = rs_next();
        len = 600u + (r >> 16) % 1200u;
        rs_from = rs_to;
        rs_to = (s32)(rs_next() >> 16) - 32768;
        if (rs_to < -32767)
            rs_to = -32767;
        rs_step = 0x80000000u / len;        /* half a turn over the segment */
        rs_ph = 0;
        rs_left = len;
    }
    rs_left--;
    rs_ph += rs_step;
    h = (32767 - sin15(rs_ph + 0x40000000u)) >> 2;      /* (1 - cos) / 2 in Q14: 0 -> 16383 */
    return rs_from + (((rs_to - rs_from) * h) >> 14);
}

void dw_frame(void)
{
    volatile s16 *sm = SMOOTH16;
    s32 q = sm[K_WOW], r, m, a8, s, d, t, rnd;
    u32 tw = TEMPO;

    ph1 += INC1;
    ph2 += INC2;
    dw_frames++;
    rnd = rs_run((u32)q ^ ph1);
    if (q <= 0x100) {               /* WOW 0..1: Elektron's delay */
        dw_last = 0;
        return;
    }
    if (q > 0x7fff)
        q = 0x7fff;
    if (tw < 120 * 20 || tw > 120 * 400)
        tw = 120 * 120;
    /* the TIME swing in words: 0.02 x (q / 32512)^2 x 48000 / (2 pi 0.55) x BPM / 90000 x 256 / 0.94
     * = 0.007005 x (q / 32512)^2 x tw; r = q^2 >> 15 = (q / 32512)^2 x 32258 */
    r = (s32)(((u32)q * (u32)q) >> 15);
    m = (s32)(((u32)r * tw) >> 15);         /* (q / 32512)^2 x tw x 0.98444 */
    a8 = (m * 1865) >> 10;                  /* the swing in words x 256: 0.007005 / 0.98444 x 256 = 1.8216 */
    s = (sin15(ph1) * 4 + sin15(ph2) * 9 / 5) >> 2;     /* sin1 + 0.45 sin2, Q15, |s| <= 1.45 */
    if (q > 0x4000) {               /* 0.2: above 64 the waves give way to the random source, all random at 127 */
        s32 x = ((q - 0x4000) * 33) >> 4;   /* 0..0x3f00 -> 0..33264 */
        if (x > 32768)
            x = 32768;
        rnd = rnd * 29 / 20;                /* the waves' swing, 1.45 */
        s += (s32)(((rnd - s) >> 2) * (x >> 2)) >> 11;
    }
    d = ((a8 >> 2) * s) >> 21;              /* words (a8 >> 2 keeps the product in 32 bits) */
    dw_last = d;
    t = sm[K_TIME] + d;
    if (t < 0)
        t = 0;
    if (t > 0x7fff)
        t = 0x7fff;
    sm[K_TIME] = (s16)t;
}

static volatile u32 *disp(int row)
{
    return (volatile u32 *)(DISP + DROW * row);
}

#define COPY(to, from, w) ((to)[w] = (from)[w])

void dw_tick(void *ctrl)
{
    volatile struct pagerec *p = (volatile struct pagerec *)(PAGES + 0x2c * PAGE_DELAY);
    volatile u32 *wow = disp(ROW_WOW), *knob = disp(ROW_HPF);
    (void)ctrl;
    if (dw_state)
        return;
    dw_ticks++;
    if (!p->rows[0] || !wow[8] || !knob[8])
        return;                             /* not built yet */
    if (p->rows[0] != 0x71 || p->rows[1] != 0x72 || p->rows[2] != 0x73 || p->rows[3] != 0x74
        || p->rows[4] != 0x75 || p->rows[5] != 0x76 || p->rows[6] != 0 || p->rows[7] != 0x77
        || p->level != 0x79 || wow[8] != INV_ROUTING || knob[8] != INV_KNOB || knob[4] != CURVE_KNOB
        || !(wow[0] & 8)) {
        dw_state = -1;
        return;
    }
    /* word by word, unrolled (echo-names' note: a loop's post-increment copy differs between GCC and the emulator) */
    COPY(wow, knob, 1); COPY(wow, knob, 2);
    COPY(wow, knob, 3); COPY(wow, knob, 4);
    COPY(wow, knob, 5); COPY(wow, knob, 6);
    COPY(wow, knob, 7); COPY(wow, knob, 8);
    wow[0] = wow[0] & ~4u;                  /* its value while turning (bit 3, never p-lockable, kept) */
    p->rows[6] = ROW_WOW;                   /* WOW on knob G */
    dw_state = 1;
}
