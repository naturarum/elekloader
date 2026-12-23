/* SPDX-License-Identifier: GPL-2.0-or-later */
/* sample-machine-dn2 1.0 (Digitone II OS 1.12): SAMPLER's own SYN page, after the Digitakt II's sample page.
 * EXPERIMENT: test builds only. dn2-cfw (github.com/naturarum/dn2-cfw) notes/SMP6-sample-page-and-one-build.md, and
 * notes/SMP10-sampler-library-design.md for the sample library it shows.
 *
 * Seven parameter rows through param-grow (0x156..0x15c), each on one of the sound's SYN slots, so the values are
 * saved with the sound, copied with it and locked per step as a stock synth's:
 *
 *   knob  row    slot  name            label  range     default  value text
 *   A     0x156  25    Tune            TUNE   4..124    64       the stock tune text (WaveTone's Osc1 Tune row's)
 *   B     0x157  26    Play Mode       PLAY   0..3      3        REV, RLOOP, FLOOP, FWD
 *   D     0x158  28    Sample          SAMP   0..64     1        OFF, then the sample's name
 *   E     0x159  29    Start           STRT   0..120    0        two decimals (0.5: in hundredths)
 *   F     0x15a  30    Length          LEN    0..120    120      the same
 *   G     0x15b  31    Loop Position   LOOP   0..120    0        the same
 *   H     0x15c  32    Level           LEV    0..127    100      a number
 *
 * PLAY's order is the Digitakt II manual's (appendix A.2.1): reverse, reverse loop, forward loop, forward.
 * The rows are WaveTone's by ownership (SAMPLER's host type on the main processor, smp.s); smp.s answers the
 * slot-to-row routine for a SAMPLER sound with these rows, and with none for the SYN slots SAMPLER does not use, and
 * the page routines with the records below. No MIDI CC or NRPN of their own, no randomiser.
 *
 * The sample names are read from sample-store's copy of the DSP's directory (its region, 0x46800000: 'DWS2' as
 * 16-bit words; dn2-cfw tools/dspsplice/src/smp/smp_eng.h has the format).
 *
 * 0.4: one page (0.3 had the dials first and this second). smp_draw draws the whole body for a SAMPLER sound in
 * place of the knob pictures (smp.s hooks the SYN view's draw, MultiSourcePageView 0x40018118, at 0x4001817c), laid
 * out as the Digitakt II lays out its waveform view (OS 1.17, SourcePageView's draw 0x40016eac, its waveform
 * 0x4010ee64, read and run in the emulator; dn2-cfw notes/SMP11-one-page.md):
 *  - A to D at y 45, E to H at y 0. TUNE, PLAY, SAMP and LEV are small pictures (our own drawings in the Digitakt's
 *    places): the tuning in a box, the play mode, the sample's number in a box, a level bar. STRT, LEN and LOOP are
 *    stock's own knob cell (the view's vtable slot 45) in its compact form: the label, which becomes the value while
 *    the knob turns or the page key is held. The Digitone's cell is the Digitakt's, compact form included. A knob a
 *    held trig locks is inverted. The header says name and value while any of them turns, as stock's does;
 *  - SAMP becomes the sample's name while the page key is held or a held trig locks it;
 *  - the LEVEL knob at the left, stock's (slot 46);
 *  - between them the sample at x 25, y 8, 96 by 32: the outline from sample-store 0.8's catalog, dotted inverse
 *    lines with a small arrow where the part played starts and ends, a dashed one at LOOP in the loop modes.
 * 0.5 (dn2-cfw notes/SMP12-digitakt-parity.md), the rest of the Digitakt's Oneshot page:
 *  - STRT, LEN and LOOP in hundredths, with the step settings of stock's filter FREQ row (0x24), which are those of the
 *    Digitakt's STRT, acceleration included;
 *  - the playheads: an inverse line for each voice of the shown track that plays the shown sample, from the DSP's
 *    report (sample-store 0.9, HEADS);
 *  - turning SAMP opens a list of the 64 slots; more turns, UP and DOWN (LEFT and RIGHT six at a time) move in it,
 *    YES takes the sample, NO closes it. With a trig held each move locks the sample to the step at once and letting
 *    go closes the list, as on the Digitakt (stock keeps YES for itself while a trig is held). The change goes
 *    through stock's own handling of a knob turn (smp.s, smp_steps), which knows a held trig.
 * A sample that is not in the DSP says why instead: loading (with the progress, redrawn every tick while it runs),
 * held, or failed its check. Every primitive takes y 0 as the bottom row.
 */
#include "../param-grow-dn2/param_rows.h"

#define HOST 1                          /* WaveTone: the rows' owner */
#define STR_SYN ((const char *)0x40210cb8)      /* "SYN": the group name of every stock synth row */
#define FMT_TUNE ((const void *)0x400e3224)     /* Osc1 Tune's text */
#define FMT_HUND ((const void *)0x400e305a)     /* the filter FREQ row's: two decimals */
#define LOOK_FINE 0x24                  /* FREQ: steps of a hundredth, faster when turned faster */
#define SPRINTF ((int (*)(char *, const char *, ...))0x40000e82)
#define LOOK_TUNE 0xee                  /* Osc1 Tune: a tune knob round 64 */
#define LOOK_PLAIN 0xd5                 /* A Env Decay: a plain dial. The other WaveTone rows' display entries draw
                                           their own pictures (Osc Mod's icons, the wavetable's name, nothing at all
                                           for Osc1 Waveform outside WaveTone's page): seen in the emulator, not used */

#define IMG ((const volatile unsigned short *)0x46800000u)
#define MAGIC 0x32535744u               /* 'DWS2' */
#define MAXS 64
#define ENT 8

int smp_fmt_play(int value, char *out)
{
    int i = (value + 128) >> 8;
    return SPRINTF(out, i <= 0 ? "REV" : i == 1 ? "RLOOP" : i == 2 ? "FLOOP" : "FWD");
}

int smp_fmt_samp(int value, char *out)
{
    int n = (value + 128) >> 8;
    const volatile unsigned short *img = IMG;
    unsigned magic = img[0] | ((unsigned)img[1] << 16);
    unsigned count = img[2] | ((unsigned)img[3] << 16);
    const volatile unsigned short *nm;
    int i;
    unsigned w, c;
    if (n <= 0)
        return SPRINTF(out, "OFF");
    if (magic == MAGIC && count <= MAXS && (unsigned)n <= count) {
        nm = img + 2 * (2 + ENT * (n - 1) + 4);
        for (i = 0; i < 12; i++) {
            w = nm[i >> 1];
            c = (i & 1) ? w >> 8 : w & 0xff;
            if (c < ' ' || c > '~')
                break;
            out[i] = (char)c;
        }
        if (i) {
            out[i] = 0;
            return i;
        }
    }
    return SPRINTF(out, "%d", n);
}

#define ROW(id, k, mn, mx, df, bip, uid, nm, sn, fmt, look) \
    { id, { HOST, k, V(mn), V(mx), V(df), bip, -1, -1, -1, uid, 0x1e00, \
            nm, STR_SYN, sn, fmt, STR_EMPTY }, look, 0, 0, -1, -1 }

const struct param_row smp_rows[] __attribute__((aligned(4))) = {
    ROW(0x156, 25, 4, 124, 64, 1, 0x430, "Tune", "TUNE", FMT_TUNE, LOOK_TUNE),
    ROW(0x157, 26, 0, 3, 3, 0, 0x431, "Play Mode", "PLAY", smp_fmt_play, LOOK_PLAIN),
    ROW(0x158, 28, 0, MAXS, 1, 0, 0x432, "Sample", "SAMP", smp_fmt_samp, LOOK_PLAIN),
    ROW(0x159, 29, 0, 120, 0, 0, 0x433, "Start", "STRT", FMT_HUND, LOOK_FINE),
    ROW(0x15a, 30, 0, 120, 120, 0, 0x434, "Length", "LEN", FMT_HUND, LOOK_FINE),
    ROW(0x15b, 31, 0, 120, 0, 0, 0x435, "Loop Position", "LOOP", FMT_HUND, LOOK_FINE),
    ROW(0x15c, 32, 0, 127, 100, 0, 0x436, "Level", "LEV", FMT_NUMBER, LOOK_PLAIN),
    { 0 }
};

/* the row of SYN slot 25 + i for a SAMPLER sound (smp.s, the slot-to-row routine); 0: none */
const unsigned char smp_slotrow[8] = { 0x56, 0x57, 0, 0x58, 0x59, 0x5a, 0x5b, 0x5c };      /* + 0x100 */

/* the page records (name, label, eight knobs' rows, then 10, Track Level, which ends a stock page). The names are
 * what stock keeps in its own records: the text of a string whose header (length, capacity, a reference count of
 * -1: never freed, never shared) lies before it, as upstream elekloader's machines-dn2 builds them */
struct rep { unsigned length, capacity; int references; char text[12]; };
struct descriptor { const char *name, *label; unsigned params[9]; };
static const struct rep rep_name = { 7, 7, -1, "SAMPLER" };
static const struct rep rep_label = { 3, 3, -1, "SMP" };
static const struct rep rep_tab = { 4, 4, -1, "SYN1" };
const struct descriptor smp_typedesc = { rep_name.text, rep_label.text, { 0 } };
const struct descriptor smp_pagedesc = { rep_tab.text, rep_name.text,
                                         { 0x156, 0x157, 0, 0x158, 0x159, 0x15a, 0x15b, 0x15c, 10 } };
/* --- the page's body (0.4) --- */
#define SHOWN    ((int (*)(void *, int, unsigned char *))0x4006538e)     /* the 8.8 value a knob shows (locks too) */
#define HLINE    ((void (*)(void *, int, int, int, int))0x40113fd4)      /* (bmp, x0, y, x1, c) */
#define RECT     ((void (*)(void *, int, int, int, int, int))0x40114906) /* an outline */
#define NOKNOB   ((void (*)(void *, int, int, int, int, int))0x40114aa2) /* stock's dotted box: no knob here */
#define PIXEL    ((void (*)(void *, int, int, int))0x40113e70)           /* (bmp, x, y, c) */
#define VLINE    ((void (*)(void *, int, int, int, int))0x401141bc)      /* (bmp, x, y0, y1, c); c -1 inverts */
#define VDOTS    ((void (*)(void *, int, int, int, int))0x40114346)      /* the same, every other pixel */
#define FILLRECT ((void (*)(void *, int, int, int, int, int))0x40114b22) /* (bmp, x0, y0, x1, y1, c) */
#define TEXTF    ((void (*)(void *, void *, int, int, int, const char *, ...))0x4011573c)
#define INVALIDATE ((void (*)(void *))0x4011ca9a)
#define TIMER    ((int (*)(void *, int))0x40113626)     /* (view + 148, knob): its "just turned" timer */
#define TURNED   ((unsigned char (*)(void *, int))0x40113838)     /* it still runs: the cell shows the value */
typedef void (*cell_fn)(void *view, void *bmp, int x, int y, int row, int value, int timer, int locked, int turned,
                        int no_picture, int compact);
typedef void (*level_fn)(void *view, void *bmp, int);
#define SLOT(view, n) ((*(void ***)(view))[n])
#define KEYHELD(view) (((const volatile unsigned char *)(view))[400])    /* the page key is held: every value */
#define FONT ((void *)0x44508ef8)                                        /* the 4x5 knob-label font */
#define FONT_NARROW ((void *)0x44508eb8)                                 /* the 3x6 box font */

#define STB ((const volatile unsigned *)0x46801000u)    /* sample-store 0.8: 'DWST', step, done, total, failed lo,
                                                           hi, flags, 0, four timings, loaded lo, hi */
#define CATENT(n) ((const volatile unsigned char *)(0x46802000u + 64u + 48u * ((n) - 1u)))
#define OUTLINE(n) ((const volatile signed char *)(0x46803000u + 256u * ((n) - 1u)))
#define WX 25                           /* the waveform's box, the Digitakt's */
#define WY 8
#define WW 96
#define WH 32
#define HEADS ((const volatile unsigned *)0x46801080u)  /* sample-store 0.9: a voice's two words (tools/dspsplice's
                                                           smp_eng.c, SMP_HEADS): [0] bit 27 plays, bits 0-26 its
                                                           position in frames / 2; [1] bits 0-19 its sample's sector */
#define VOICE_TRACK(v) (*(const volatile signed char *)(0x40288305u + 0x14u * (v)))     /* the allocator's record */
#define FULL (120 * 256)                /* STRT, LEN and LOOP: 8.8 of 0..120 */

unsigned char smp_showing;              /* SAMPLER's page was the SYN view's last draw (smp.s clears it for others) */
static unsigned char smp_was_busy;

static int smp_bit(unsigned lo, unsigned hi, int slot)
{
    return (int)(((slot <= 32 ? lo : hi) >> ((slot - 1) & 31)) & 1u);
}

/* the sample's outline: 128 columns of (min, max) drawn on 96, each the extremes of the ones it covers */
static void smp_wave(void *bmp, int slot)
{
    const volatile signed char *o = OUTLINE(slot);
    int x, i, i1, lo, hi, mid = WY + WH / 2;
    for (x = 0; x < WW; x++) {
        i = x * 128 / WW;
        i1 = (x + 1) * 128 / WW;
        lo = 127;
        hi = -127;
        for (; i < i1; i++) {
            if (o[2 * i] < lo)
                lo = o[2 * i];
            if (o[2 * i + 1] > hi)
                hi = o[2 * i + 1];
        }
        VLINE(bmp, WX + x, mid + lo * (WH - 2) / 254, mid + hi * (WH - 2) / 254, 1);
    }
}

/* a dotted inverse line with its arrow, dir 1 to the right (the start), -1 to the left (the end) */
static void smp_mark(void *bmp, int x, int dir)
{
    VDOTS(bmp, x, WY + 1, WY + WH - 2, -1);
    VLINE(bmp, x, WY + WH - 5, WY + WH - 3, 1);
    PIXEL(bmp, x + dir, WY + WH - 4, 1);
}

/* a 22 by 9 box with its corners off and a short text in it: TUNE and SAMP */
static void smp_box(void *bmp, int x, int y, const char *t)
{
    RECT(bmp, x - 1, y - 3, x + 20, y + 5, 1);
    PIXEL(bmp, x - 1, y - 3, 0);
    PIXEL(bmp, x - 1, y + 5, 0);
    PIXEL(bmp, x + 20, y - 3, 0);
    PIXEL(bmp, x + 20, y + 5, 0);
    TEXTF(bmp, FONT, x + 10, y - 1, 2, "%s", t);
}

/* TUNE in semitones as short as it goes: a whole number, or one decimal below ten (the header has it in full) */
static void smp_tune(int v, char *t)
{
    int c = v - (64 << 8), neg = c < 0, w;
    if (neg)
        c = -c;
    w = (c * 10 + 128) >> 8;            /* tenths */
    if (w % 10 && w < 100)
        SPRINTF(t, "%s%d.%d", neg ? "-" : "", w / 10, w % 10);
    else
        SPRINTF(t, "%s%d", neg && w ? "-" : "", (w + 5) / 10);
}

/* PLAY: an arrow from one wall to the other, or a loop with its letter */
static void smp_play(void *bmp, int x, int y, int play)
{
    int c = y + 1, d = play == 3 ? 1 : -1, tip = play == 3 ? x + 15 : x + 3, i;
    if (play == 0 || play == 3) {
        VLINE(bmp, x + 1, c - 3, c + 3, 1);
        VLINE(bmp, x + 17, c - 3, c + 3, 1);
        HLINE(bmp, x + 3, c, x + 15, 1);
        for (i = 1; i < 4; i++)
            VLINE(bmp, tip - d * i, c - i + 1, c + i - 1, 1);
        return;
    }
    TEXTF(bmp, FONT, x + 14, y - 1, 0, "%s", play == 2 ? "F" : "R");
    HLINE(bmp, x + 2, c + 3, x + 9, 1);
    HLINE(bmp, x + 2, c - 3, x + 9, 1);
    VLINE(bmp, x + 1, c - 2, c + 2, 1);
    VLINE(bmp, x + 10, c - 2, c + 2, 1);
    x = play == 2 ? x + 7 : x + 4;      /* the arrow head on the upper side, the way it runs */
    d = play == 2 ? 1 : -1;
    VLINE(bmp, x - d, c + 1, c + 5, 1);
    VLINE(bmp, x, c + 2, c + 4, 1);
    PIXEL(bmp, x + d, c + 3, 1);
}

/* --- 0.5: which sound the view shows (as its own draw and encoder routines find it) --- */
#define FIELD(view, o) (*(void **)((char *)(view) + (o)))
#define SHOWN_TRACK(view) (((int (*)(void *))0x40046bfe)(FIELD(view, 0x74)))
#define TRACK_OBJ ((void *(*)(void *, int))0x40030e66)
#define LOCK_OBJ  ((void *(*)(void *, int))0x4003e426)
#define SOUND_LOCK ((int (*)(void *))0x400167a4)        /* the held trig's sound lock, or -1 */
#define TYPE_OF   ((int (*)(void *))0x4004b7f2)
#define TRIG_HELD(view) (((unsigned char (*)(void *))0x40055bba)(FIELD(view, 0x6c)))

static int smp_is_shown(void *view)
{
    int i = SOUND_LOCK(view);
    void *o = (unsigned)i <= 127u ? LOCK_OBJ(FIELD(view, 0x68), i) : TRACK_OBJ(FIELD(view, 0x78), SHOWN_TRACK(view));
    return TYPE_OF(o) == 5;
}

/* --- 0.5: the playheads: a bit a column of the waveform --- */
static unsigned smp_heads_drawn[3];

static void smp_heads(int track, int slot, unsigned *cols)
{
    unsigned frames, sector, w, pos, x, v;
    const volatile unsigned char *e = CATENT(slot);
    cols[0] = cols[1] = cols[2] = 0;
    if (slot < 1 || slot > MAXS || !(e[3] & 1))
        return;
    sector = (((unsigned)e[4] << 24) | ((unsigned)e[5] << 16) | ((unsigned)e[6] << 8) | e[7]) >> 9;
    frames = ((unsigned)e[8] << 24) | ((unsigned)e[9] << 16) | ((unsigned)e[10] << 8) | e[11];
    for (v = 0; v < 16; v++) {
        w = HEADS[2 * v];
        if (!(w & 0x8000000u) || VOICE_TRACK(v) != track || (HEADS[2 * v + 1] & 0xfffffu) != sector)
            continue;
        pos = (w & 0x7ffffffu) << 1;
        if (pos >= frames)
            pos = frames - 1;
        x = frames < 0x1000000u ? pos * WW / frames : (pos >> 8) * WW / (frames >> 8);
        if (x >= WW)
            x = WW - 1;
        cols[x >> 5] |= 1u << (x & 31);
    }
}

/* --- 0.5: the list of samples --- */
#define LX 47                           /* the panel: from the line at x 47 to the edge, under the header */
#define LROWS 6
#define HDOTS ((void (*)(void *, int, int, int))0x40114130)              /* (bmp, x0, y, x1): a dotted line */
static struct {
    unsigned char open, held;           /* a trig was held when it opened */
    short track;
    int sel;                            /* the slot under the bar */
} smp_list_s;

static int smp_sel_now(void *view)
{
    unsigned char lk;
    int n = (SHOWN(view, 0x158, &lk) + 128) >> 8;
    return n < 0 ? 0 : n > MAXS ? MAXS : n;
}

/* the list belongs to the track and the trig it was opened on */
static int smp_list_live(void *view)
{
    if (smp_list_s.open && (smp_list_s.track != SHOWN_TRACK(view) || smp_list_s.held != (TRIG_HELD(view) != 0)))
        smp_list_s.open = 0;
    return smp_list_s.open;
}

static void smp_list_draw(void *bmp)
{
    int first = smp_list_s.sel - LROWS / 2 + 1, i, n, y, h;
    char t[24];
    if (first > MAXS + 1 - LROWS)
        first = MAXS + 1 - LROWS;
    if (first < 0)
        first = 0;
    FILLRECT(bmp, LX - 1, 0, 127, 52, 0);
    VLINE(bmp, LX, 0, 52, 1);
    TEXTF(bmp, FONT_NARROW, LX + 4, 45, 0, smp_list_s.held ? "LOCKED TO THE STEP" : "YES:TAKE   NO:CLOSE");
    HDOTS(bmp, LX + 2, 43, 126);
    for (i = 0; i < LROWS; i++) {
        n = first + i;
        y = 35 - 7 * i;                 /* the row: y .. y + 6 */
        if (n == 0)
            SPRINTF(t, "-- OFF");
        else if (CATENT(n)[3] & 1) {
            SPRINTF(t, "%02d ", n);
            smp_fmt_samp(n << 8, t + 3);
        } else
            SPRINTF(t, "%02d ---", n);
        TEXTF(bmp, FONT, LX + 4, y + 1, 0, "%s", t);
        if (n == smp_list_s.sel)
            FILLRECT(bmp, LX + 2, y, 122, y + 6, -1);
    }
    for (y = 0; y <= 41; y += 2)        /* where in the 65 rows */
        PIXEL(bmp, 125, y, 1);
    h = 41 - smp_list_s.sel * 38 / MAXS;
    FILLRECT(bmp, 124, h - 3, 126, h, 1);
}

/* the turn of a knob as stock's handler gets it: which (1..8 = A..H) at +12, the clicks at +16, pushed at +20 */
struct turn { int w[6]; };
#define UNITS    ((int (*)(void *, int, int))0x4011341e)
#define PUSHED(ev) (((const volatile unsigned char *)(ev))[20])
#define STEPS    ((int (*)(void *, int, int, const void *, int))0x4011364e)      /* (timers, knob, units, settings,
                                                                                    pushed) -> the change, 8.8 */
#define DISP_GET ((const int *(*)(int))0x400c257c)
#define STOCK_TURN ((int (*)(void *, void *))0x4001704e)
#define STOCK_KEY  ((int (*)(void *, void *))0x40016480)
static int smp_force;                   /* the change smp_steps gives stock's handler instead of its own */
static struct turn smp_turn_s;          /* the turn that opened the list, given again to take the choice */

/* in stock's handler of a knob turn, in place of the call of STEPS (smp.s) */
int smp_steps(void *timers, int knob, int units, const void *settings, int pushed)
{
    int f = smp_force;
    smp_force = 0;
    return f ? f : STEPS(timers, knob, units, settings, pushed);
}

/* the slot under the bar into the sound, or into the held trig's lock */
static void smp_take(void *view)
{
    int d = (smp_list_s.sel - smp_sel_now(view)) << 8;
    if (!d)
        return;
    smp_turn_s.w[3] = 4;
    smp_turn_s.w[4] = d > 0 ? 1 : -1;
    ((unsigned char *)&smp_turn_s)[20] = 0;
    smp_force = d;
    STOCK_TURN(view, &smp_turn_s);
    smp_force = 0;
}

static void smp_move(void *view, int d)
{
    smp_list_s.sel += d;
    if (smp_list_s.sel < 0)
        smp_list_s.sel = 0;
    if (smp_list_s.sel > MAXS)
        smp_list_s.sel = MAXS;
    if (smp_list_s.held)
        smp_take(view);
    INVALIDATE(view);
}

/* the SYN view's handler of a knob turn (its vtable's slot 17) */
int smp_enc(void *view, void *ev)
{
    const int *e;
    int d, i, knob = ((int *)ev)[3];
    if (knob < 1 || knob > 8 || !smp_is_shown(view)) {
        if (knob >= 1 && knob <= 8)
            smp_list_s.open = 0;
        return STOCK_TURN(view, ev);
    }
    smp_list_live(view);
    if (knob != 4) {
        smp_list_s.open = 0;
        return STOCK_TURN(view, ev);
    }
    e = DISP_GET(0x158);
    d = STEPS((char *)view + 148, 3, UNITS(ev, e[1], e[2]), (const void *)e[4], PUSHED(ev));
    if (d == 0)
        return 1;
    if (!smp_list_s.open) {
        smp_list_s.open = 1;
        smp_list_s.track = (short)SHOWN_TRACK(view);
        smp_list_s.held = TRIG_HELD(view) != 0;
        smp_list_s.sel = smp_sel_now(view);
        for (i = 0; i < 6; i++)
            smp_turn_s.w[i] = ((int *)ev)[i];
        INVALIDATE(view);
    } else {
        smp_move(view, d > 0 ? (d + 255) >> 8 : -((255 - d) >> 8));
    }
    return 1;
}

/* the SYN view's handler of a key (its vtable's slot 2): the code at +12; +16 bit 0 down, bit 3 a repeat */
int smp_key(void *view, void *ev)
{
    static unsigned char eat;           /* a key taken on its way down is taken on its way up as well */
    int code = ((int *)ev)[3], fl = ((int *)ev)[4], down = fl & 1;
    if (!down && eat == code) {
        eat = 0;
        return 1;
    }
    if (!down || !smp_is_shown(view) || !smp_list_live(view))
        return STOCK_KEY(view, ev);
    if (code == 10 || code == 12) {     /* YES, NO */
        if (fl & 8)
            return 1;
        smp_list_s.open = 0;
        eat = (unsigned char)code;
        if (code == 10)
            smp_take(view);
        INVALIDATE(view);
        return 1;
    }
    if (code == 11 || code == 14 || code == 13 || code == 15) {        /* UP, DOWN, LEFT, RIGHT */
        eat = (unsigned char)code;
        smp_move(view, code == 11 ? -1 : code == 14 ? 1 : code == 13 ? -LROWS : LROWS);
        return 1;
    }
    if (code <= 9 || (code >= 22 && code <= 24))        /* another page or menu: the list goes with this one */
        smp_list_s.open = 0;
    return STOCK_KEY(view, ev);
}

void smp_draw(void *view, void *bmp)
{
    static const short rows[8] = { 0x156, 0x157, 0, 0x158, 0x159, 0x15a, 0x15b, 0x15c };
    void *timers = (char *)view + 148;
    int v[8], k, x, y, i, a, b, l, n, slot, play, used, store;
    unsigned char lk;
    unsigned cols[3], frames;
    char txt[24];
    smp_showing = 1;
    for (k = 0; k < 8; k++) {
        x = 24 + 26 * (k & 3);
        y = k < 4 ? 45 : 0;
        v[k] = 0;
        if (!rows[k]) {
            NOKNOB(bmp, x + 1, y - 3, x + 17, y + 5, 1);
            continue;
        }
        lk = 0;
        v[k] = SHOWN(view, rows[k], &lk);
        if (k >= 4 && k < 7) {
            ((cell_fn)SLOT(view, 45))(view, bmp, x, y, rows[k], v[k], TIMER(timers, k), lk != 0,
                                      lk || TURNED(timers, k), 1, 1);
            continue;
        }
        n = (v[k] + 128) >> 8;
        if (k == 0) {
            smp_tune(v[k], txt);
            smp_box(bmp, x, y, txt);
        } else if (k == 1) {
            smp_play(bmp, x, y, n < 0 ? 0 : n > 3 ? 3 : n);
        } else if (k == 3 && n > 0 && (lk || KEYHELD(view))) {
            smp_fmt_samp(v[k], txt);
            FILLRECT(bmp, x - 26, y - 3, 127, y + 5, 0);     /* the name, over the empty knob beside it too */
            TEXTF(bmp, FONT_NARROW, x - 26 + 1, y - 1, 0, "%s", txt);     /* 12 characters in 55 columns */
            if (lk)
                FILLRECT(bmp, x - 28, y - 3, 127, y + 5, -1);
            continue;
        } else if (k == 3) {
            SPRINTF(txt, n > 0 ? "%d" : "OFF", n);
            smp_box(bmp, x, y, txt);
        } else {                            /* LEV: a bar 17 by 5 */
            HLINE(bmp, x + 2, y, x + 16, 1);
            HLINE(bmp, x + 2, y + 4, x + 16, 1);
            VLINE(bmp, x + 1, y + 1, y + 3, 1);
            VLINE(bmp, x + 17, y + 1, y + 3, 1);
            a = v[k] * 13 / (127 * 256);
            if (a > 0)
                HLINE(bmp, x + 3, y + 2, x + 2 + a, 1);
        }
        if (lk)
            FILLRECT(bmp, x - 3, y - 4, x + 21, y + 6, -1);
    }
    ((level_fn)SLOT(view, 46))(view, bmp, 0);

    slot = (v[3] + 128) >> 8;
    play = (v[1] + 128) >> 8;
    store = STB[0] == 0x44575354u;
    used = store && slot >= 1 && slot <= MAXS && (CATENT(slot)[3] & 1);
    if (used && smp_bit(STB[12], STB[13], slot)) {
        /* the part played: from STRT, LEN long, to the sample's end at most */
        a = v[4] < 0 ? 0 : v[4] > FULL ? FULL : v[4];
        b = a + (v[5] < 0 ? 0 : v[5]);
        if (b > FULL)
            b = FULL;
        l = v[6] < a ? a : v[6] > b ? b : v[6];
        /* 1.0: fewer than two frames to play, which the engine refuses (smp_eng.c, SMP_E_START): say why it is silent */
        n = b - a;
        frames = CATENT(slot)[8] << 24 | CATENT(slot)[9] << 16 | CATENT(slot)[10] << 8 | CATENT(slot)[11];
        n = n <= 0 || (frames < 2u * FULL && (unsigned)n * frames < 2u * FULL);
        if (n)
            TEXTF(bmp, FONT, WX + WW / 2, WY + WH / 2 - 2, 2, a >= FULL ? "STRT AT THE END" : "LEN 0: NO SOUND");
        a = WX + a * (WW - 1) / FULL;
        b = WX + b * (WW - 1) / FULL;
        l = WX + l * (WW - 1) / FULL;
        if (!n)
            smp_wave(bmp, slot);
        smp_mark(bmp, a, 1);
        if (b != a)
            smp_mark(bmp, b, -1);
        if ((play == 1 || play == 2) && l != a)
            for (i = WY + 2; i < WY + WH - 3; i += 4)
                VLINE(bmp, l, i, i + 2, -1);
        smp_heads(SHOWN_TRACK(view), slot, cols);
        for (i = 0; i < WW; i++)
            if (cols[i >> 5] >> (i & 31) & 1u)
                VLINE(bmp, WX + i, WY + 1, WY + WH - 2, -1);
        smp_heads_drawn[0] = cols[0];
        smp_heads_drawn[1] = cols[1];
        smp_heads_drawn[2] = cols[2];
        if (smp_list_live(view))
            smp_list_draw(bmp);
        return;
    }
    smp_heads_drawn[0] = smp_heads_drawn[1] = smp_heads_drawn[2] = 0;
    x = WX + WW / 2;                    /* why nothing sounds: 19 characters at most */
    y = WY + WH / 2 - 2;
    if (slot <= 0)
        TEXTF(bmp, FONT, x, y, 2, "SAMPLE OFF");
    else if (!store)
        TEXTF(bmp, FONT, x, y, 2, "NO SAMPLE STORE");
    else if (!used)
        TEXTF(bmp, FONT, x, y, 2, "SLOT %d EMPTY", slot);
    else if (smp_bit(STB[4], STB[5], slot))
        TEXTF(bmp, FONT, x, y, 2, "CHECK FAILED");
    else if (STB[6] & 4u)
        TEXTF(bmp, FONT, x, y, 2, "LOADING %d%%", (int)((STB[2] >> 8) * 100u / ((STB[3] >> 8) + 1u)));
    else if (STB[1] == 7u)
        TEXTF(bmp, FONT, x, y, 2, "HELD: OPEN LIBRARY");
    else
        TEXTF(bmp, FONT, x, y, 2, "NOT LOADED");
    if (smp_list_live(view))
        smp_list_draw(bmp);
}

/* before the SYN view's tick (smp.s, the vtable's slot 11): a redraw every tick while the library loads and SAMPLER's
   page shows, and one more when the load has ended; and one when a playhead has reached another column */
void smp_pre_tick(void *view)
{
    unsigned char busy = STB[0] == 0x44575354u && (STB[6] & 4u) != 0;
    unsigned cols[3];
    if (smp_showing && smp_is_shown(view)) {
        smp_heads(SHOWN_TRACK(view), smp_sel_now(view), cols);
        if (busy || smp_was_busy || cols[0] != smp_heads_drawn[0] || cols[1] != smp_heads_drawn[1]
            || cols[2] != smp_heads_drawn[2])
            INVALIDATE(view);
    }
    smp_was_busy = busy;
}
