/* SPDX-License-Identifier: GPL-2.0-or-later */
/* sample-machine-dn2 1.4 (Digitone II OS 1.12): SAMPLER's own SYN page, after the Digitakt II's sample page, and MULTI's.
 * 1.4: with a trig held, the first move in the list locks the slot it shows, not the track's own (smp_set).
 * dn2-cfw (github.com/naturarum/dn2-cfw) notes/SMP6-sample-page-and-one-build.md, and notes/SMP16-library-format-and-design.md
 * for the samples it shows (sample-store 1.1: a library on the +Drive, 1,016 slots a project).
 *
 * Seven parameter rows through param-grow (0x156..0x15c), each on one of the sound's SYN slots, so the values are
 * saved with the sound, copied with it and locked per step as a stock synth's:
 *
 *   knob  row    slot  name            label  range     default  value text
 *   A     0x156  25    Tune            TUNE   4..124    64       the stock tune text (WaveTone's Osc1 Tune row's)
 *   B     0x157  26    Play Mode       PLAY   0..3      3        REV, RLOOP, FLOOP, FWD
 *   D     0x158  28    Sample          SAMP   8 x 127   A1       OFF, then the sample's name (1.1: the slot in the high byte,
 *                                                               the bank in the low one's bits 0 to 2)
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
 * 1.1, after the Digitakt II's quick assign (its manual, 9.7.1):
 *  - the list has the project's 1,016 slots, banks A to H; LEFT and RIGHT six at a time, with FUNC a bank; FUNC + NO empties the
 *    slot under the bar. While the list is open the track's own notes play the sample under the bar;
 *  - FUNC + YES opens the +Drive there: folders and samples by name, UP, DOWN or the knob to move, YES or RIGHT into a folder,
 *    LEFT or NO out of it. YES on a sample gives it a slot of the project and takes it for the track; RIGHT gives it a slot
 *    and stays. The sample under the bar plays on the track's notes here too (its first ten seconds).
 * 1.2: LEN 0 and STRT at the end play the shortest part, 32 frames (dn2-cfw's recipe RC8A), and the marks stand where it lies.
 * 1.3, MULTI, the multi-sample machine (machine type 6; dn2-cfw notes/MSM1-multi-sample-study.md section 11):
 *
 *   knob  row    slot  name            label  range     default  value text
 *   A     0x15d  25    Tune            TUNE   4..124    64       as SAMPLER's
 *   B     0x15e  26    Play Mode       PLAY   0..4      4        REV, RLOOP, FLOOP, FWD, AUTO (as each zone says)
 *   D     0x15f  28    Multi-sample    MULT   127       1        OFF, then the multi-sample's name (the slot in the high byte, bank 8)
 *   E     0x160  29    Start           STRT   0..120    0        two decimals
 *   H     0x161  32    Level           LEV    0..127    100      a number
 *
 *  - its page is SAMPLER's with a map of the multi-sample where the waveform is: every zone a box, the keys from left to right (from
 *    the lowest key any zone has to the highest), the velocities from the bottom up; the zones the shown track's voices play are filled;
 *  - turning MULT opens the same list, over the project's 127 multi-samples, and FUNC + YES the +Drive's, with multi-samples only. One
 *    has to be in the sound memory whole before it can be heard there; the head line says how far that is.
 * A sample that is not in the DSP says why instead: loading (with the progress, redrawn every tick while it runs),
 * held, or failed its check. Every primitive takes y 0 as the bottom row.
 */
#include "../param-grow-dn2/param_rows.h"
#include "../sample-store-dn2/store.h"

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

int smp_fmt_play(int value, char *out)
{
    int i = (value + 128) >> 8;
    return SPRINTF(out, i <= 0 ? "REV" : i == 1 ? "RLOOP" : i == 2 ? "FLOOP" : "FWD");
}

/* a slot as the player reads it: A1 to H127; a multi-sample's 1 to 127 */
static int smp_slot_text(int n, char *out)
{
    return n > (int)SMS_MULTI ? SPRINTF(out, "%d", n - (int)SMS_MULTI) : SPRINTF(out, "%c%d", 'A' + (n >> 7), n & 127);
}

/* no sample: OFF, or a bank without a slot (nothing of ours writes that) */
static int smp_off(int word)
{
    return word <= 0 || (!SMS_DIRECT(word) && !(word >> 8));
}

/* at most max characters of a name, 0 if it has none */
static int smp_copy_name(unsigned word, char *out, int max)
{
    u32 len;
    const volatile char *p = sms_name(word, &len);
    int i;
    if (!p)
        return 0;
    for (i = 0; i < max && i < (int)len && p[i] >= ' ' && p[i] <= '~'; i++)
        out[i] = p[i];
    out[i] = 0;
    return i;
}

static int smp_fmt_word(int value, char *out)
{
    int i;
    if (smp_off(value))
        return SPRINTF(out, "OFF");
    i = smp_copy_name((unsigned)value, out, 12);
    if (i)
        return i;
    return SMS_DIRECT(value) ? SPRINTF(out, "NOT THERE") : smp_slot_text((int)SMS_N(value), out);
}

/* 1.3: SAMP's and MULT's words are the same word of a sound. Each names its own machine's banks whatever the low byte says, as the store
   reads it (but a library number): a lock may be left from the other machine */
static int smp_word(int w)
{
    return w <= 0 || SMS_DIRECT(w) ? w : w & 0x7f07;
}

static int msm_word(int w)
{
    return w <= 0 || SMS_DIRECT(w) ? w : (w & 0x7f00) | 8;
}

int smp_fmt_samp(int value, char *out)
{
    return smp_fmt_word(smp_word(value), out);
}

int msm_fmt_mult(int value, char *out)
{
    return smp_fmt_word(msm_word(value), out);
}

int msm_fmt_play(int value, char *out)
{
    return (value + 128) >> 8 >= 4 ? SPRINTF(out, "AUTO") : smp_fmt_play(value, out);
}

#define ROW(id, k, mn, mx, df, bip, uid, nm, sn, fmt, look) \
    { id, { HOST, k, V(mn), V(mx), V(df), bip, -1, -1, -1, uid, 0x1e00, \
            nm, STR_SYN, sn, fmt, STR_EMPTY }, look, 0, 0, -1, -1 }

const struct param_row smp_rows[] __attribute__((aligned(4))) = {
    ROW(0x156, 25, 4, 124, 64, 1, 0x430, "Tune", "TUNE", FMT_TUNE, LOOK_TUNE),
    ROW(0x157, 26, 0, 3, 3, 0, 0x431, "Play Mode", "PLAY", smp_fmt_play, LOOK_PLAIN),
    { 0x158, { HOST, 28, 0, 0x7f07, V(1), 0, -1, -1, -1, 0x432, 0x1e00, "Sample", STR_SYN, "SAMP", smp_fmt_samp, STR_EMPTY },
      LOOK_PLAIN, 0, 0, -1, -1 },
    ROW(0x159, 29, 0, 120, 0, 0, 0x433, "Start", "STRT", FMT_HUND, LOOK_FINE),
    ROW(0x15a, 30, 0, 120, 120, 0, 0x434, "Length", "LEN", FMT_HUND, LOOK_FINE),
    ROW(0x15b, 31, 0, 120, 0, 0, 0x435, "Loop Position", "LOOP", FMT_HUND, LOOK_FINE),
    ROW(0x15c, 32, 0, 127, 100, 0, 0x436, "Level", "LEV", FMT_NUMBER, LOOK_PLAIN),
    /* 1.3: MULTI's */
    ROW(0x15d, 25, 4, 124, 64, 1, 0x438, "Tune", "TUNE", FMT_TUNE, LOOK_TUNE),
    ROW(0x15e, 26, 0, 4, 4, 0, 0x439, "Play Mode", "PLAY", msm_fmt_play, LOOK_PLAIN),
    { 0x15f, { HOST, 28, 0, 0x7f08, V(1) | 8, 0, -1, -1, -1, 0x43a, 0x1e00, "Multi-sample", STR_SYN, "MULT", msm_fmt_mult, STR_EMPTY },
      LOOK_PLAIN, 0, 0, -1, -1 },
    ROW(0x160, 29, 0, 120, 0, 0, 0x43b, "Start", "STRT", FMT_HUND, LOOK_FINE),
    ROW(0x161, 32, 0, 127, 100, 0, 0x43c, "Level", "LEV", FMT_NUMBER, LOOK_PLAIN),
    { 0 }
};

/* the row of SYN slot 25 + i for a SAMPLER sound (smp.s, the slot-to-row routine); 0: none */
const unsigned char smp_slotrow[8] = { 0x56, 0x57, 0, 0x58, 0x59, 0x5a, 0x5b, 0x5c };      /* + 0x100 */
const unsigned char msm_slotrow[8] = { 0x5d, 0x5e, 0, 0x5f, 0x60, 0, 0, 0x61 };            /* 1.3: for a MULTI sound */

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
static const struct rep rep_mname = { 5, 5, -1, "MULTI" };              /* 1.3 */
static const struct rep rep_mlabel = { 3, 3, -1, "MLT" };
const struct descriptor msm_typedesc = { rep_mname.text, rep_mlabel.text, { 0 } };
const struct descriptor msm_pagedesc = { rep_tab.text, rep_mname.text,
                                         { 0x15d, 0x15e, 0, 0x15f, 0x160, 0, 0, 0x161, 10 } };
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

#define WX 25                           /* the waveform's box, the Digitakt's */
#define WY 8
#define WW 96
#define WH 32
#define HEADS SMS_HEADS                 /* a voice's two words (tools/dspsplice's smp_eng.c, SMP_HEADS): [0] bit 27 plays,
                                           bits 0-26 its position in frames / 2; [1] bits 0-19 its sample's sector */
#define VOICE_TRACK(v) (*(const volatile signed char *)(0x40288305u + 0x14u * (v)))     /* the allocator's record */
#define FULL (120 * 256)                /* STRT, LEN and LOOP: 8.8 of 0..120 */

unsigned char smp_showing;              /* SAMPLER's page was the SYN view's last draw (smp.s clears it for others) */
static unsigned char smp_was_busy;

/* the sample's outline: 128 columns of (min, max) drawn on 96, each the extremes of the ones it covers */
static void smp_wave(void *bmp, const signed char *o)
{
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

static int smp_multi;                   /* 1.3: MULTI's page is shown, or SAMPLER's: which knob the list goes with, and over which slots */

static int smp_is_shown(void *view)
{
    int i = SOUND_LOCK(view), t;
    void *o = (unsigned)i <= 127u ? LOCK_OBJ(FIELD(view, 0x68), i) : TRACK_OBJ(FIELD(view, 0x78), SHOWN_TRACK(view));
    t = TYPE_OF(o);
    if (t == 5 || t == 6)
        smp_multi = t == 6;
    return t == 5 || t == 6;
}

/* --- 0.5: the playheads: a bit a column of the waveform --- */
static unsigned smp_heads_drawn[3];

static void smp_heads(int track, u32 num, unsigned *cols)
{
    unsigned frames, sector, w, pos, x, v;
    cols[0] = cols[1] = cols[2] = 0;
    sector = sms_place(num) >> 9;
    if (!sector)
        return;
    frames = SMS_INDEX[num].frames;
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

/* --- the list of the project's slots (0.5; 1.1: banks), and the +Drive behind it --- */
#define LX 47                           /* the panel: from the line at x 47 to the edge, under the header */
#define LROWS 6
#define LAST (smp_multi ? 127 : 1016)   /* rows 0 (OFF) to 1016: A1 to H127; the multi-samples' 1 to 127 */
#define LIST_ROW (smp_multi ? 0x15f : 0x158)    /* the knob it is for: MULT, SAMP */
#define HDOTS ((void (*)(void *, int, int, int))0x40114130)              /* (bmp, x0, y, x1): a dotted line */
#define KEYDOWN(code) (((int (*)(int))0x4011fac4)(code) != 0)
#define K_YES 10
#define K_UP 11
#define K_NO 12
#define K_LEFT 13
#define K_DOWN 14
#define K_RIGHT 15
#define K_FUNC 17
static struct {
    unsigned char open, held, multi;    /* open: 1 the slots, 2 the +Drive; a trig was held when it opened; smp_multi then */
    short track;
    int row;                            /* the slots: the row under the bar */
    int raw;                            /* the track's SAMP when it opened */
    unsigned said, said_at;             /* a short message in the head line, until a tick count */
} smp_list_s;
static unsigned smp_ticks;

/* the +Drive: the open folder's folders (bit 15), then its samples, both by name */
static struct {
    unsigned folder, n, sel, rev;
    int slot;                           /* the list's row it was opened from */
} smp_drv;
#define DRV ((volatile u16 *)0x468d0000u)       /* the store's region has room for them all */

static int smp_row_of(unsigned word)
{
    unsigned n = smp_off((int)word) || SMS_DIRECT(word) ? 0 : SMS_N((unsigned)smp_word((int)word));
    if (smp_multi)
        return n ? (int)(n & 127u) : 0;
    return n ? (int)(n - (n >> 7)) : 0;
}

static unsigned smp_n_of(int row)
{
    return row < 1 ? 0 : smp_multi ? SMS_MULTI + (unsigned)row : (unsigned)(row + (row - 1) / 127);
}

static int smp_samp_now(void *view)
{
    unsigned char lk;
    int w = SHOWN(view, LIST_ROW, &lk);
    return w < 0 ? 0 : w;
}

/* what the notes of the track play while a list is open: the sample under the bar */
static void smp_listen(void)
{
    unsigned w = 0;
    if (!smp_list_s.open || smp_list_s.held) {
        sms_hear(-1, 0, 0);
        return;
    }
    if (smp_list_s.open == 1)
        w = SMS_WORD(smp_n_of(smp_list_s.row));
    else if (smp_drv.sel < smp_drv.n && !(DRV[smp_drv.sel] & 0x8000u))
        w = SMS_DWORD(DRV[smp_drv.sel]);
    sms_hear(smp_list_s.track, (u32)smp_list_s.raw, w);
}

static void smp_close(void)
{
    if (smp_list_s.open) {
        smp_list_s.open = 0;
        smp_listen();
    }
}

/* the list belongs to the track, the machine and the trig it was opened on */
static int smp_list_live(void *view)
{
    if (smp_list_s.open && (smp_list_s.track != SHOWN_TRACK(view) || smp_list_s.held != (TRIG_HELD(view) != 0)
                            || smp_list_s.multi != smp_multi))
        smp_close();
    return smp_list_s.open;
}

static void smp_say(unsigned what)      /* 1 no room, 2 no slot free, 3 emptied, 4 it has a slot now, 5 not now */
{
    smp_list_s.said = what;
    smp_list_s.said_at = smp_ticks + 60;
}

static const char *smp_said(void)
{
    static const char *const t[] = { 0, "NO ROOM", "NO SLOT FREE", "EMPTIED", "ADDED", "NOT READY" };
    return (int)(smp_list_s.said_at - smp_ticks) > 0 ? t[smp_list_s.said] : 0;
}

/* where in the rows: a dotted line with a block on it */
static void smp_scroll(void *bmp, int sel, int last)
{
    int y, h;
    for (y = 0; y <= 41; y += 2)
        PIXEL(bmp, 125, y, 1);
    h = 41 - (last > 0 ? sel * 38 / last : 0);
    FILLRECT(bmp, 124, h - 3, 126, h, 1);
}

static int smp_first_row(int sel, int last)
{
    int first = sel - LROWS / 2 + 1;
    if (first > last + 1 - LROWS)
        first = last + 1 - LROWS;
    return first < 0 ? 0 : first;
}

static void smp_list_draw(void *bmp)
{
    int first = smp_first_row(smp_list_s.row, LAST), i, row, y, mark, k;
    unsigned n;
    const char *say = smp_said();
    char t[24];
    FILLRECT(bmp, LX - 1, 0, 127, 52, 0);
    VLINE(bmp, LX, 0, 52, 1);
    TEXTF(bmp, FONT_NARROW, LX + 4, 45, 0, "%s", say ? say : smp_list_s.held ? "LOCKED TO THE STEP" : "FUNC+YES: +DRIVE");
    HDOTS(bmp, LX + 2, 43, 126);
    for (i = 0; i < LROWS; i++) {
        row = first + i;
        if (row > LAST)
            break;
        y = 35 - 7 * i;                 /* the row: y .. y + 6 */
        n = smp_n_of(row);
        mark = 0;
        if (!n) {
            SPRINTF(t, "-- OFF");
        } else {
            k = smp_multi ? 4 : 5;      /* (what stock's routine returns counts the end of the text too) */
            if (smp_multi)
                SPRINTF(t, "%03d ", (int)(n & 127));
            else
                SPRINTF(t, "%c%03d ", 'A' + (int)(n >> 7), (int)(n & 127));
            mark = (int)sms_state(n);
            if (mark == SMS_LOADED)
                mark = SMS_EMPTY;
            if (!smp_copy_name(SMS_WORD(n), t + k, (mark ? 14 : 15) - k))
                SPRINTF(t + k, "---");
        }
        TEXTF(bmp, FONT, LX + 4, y + 1, 0, "%s", t);
        if (mark)                       /* not to be heard yet, or at all */
            TEXTF(bmp, FONT, 118, y + 1, 0, "%s", mark >= SMS_BAD ? "!" : ".");
        if (row == smp_list_s.row)
            FILLRECT(bmp, LX + 2, y, 122, y + 6, -1);
    }
    smp_scroll(bmp, smp_list_s.row, LAST);
}

static const volatile char *smp_drv_name(unsigned x)
{
    return x & 0x8000u ? SMS_FOLD[x & 0x7fffu].name : SMS_INDEX[x].name;
}

static int smp_drv_after(unsigned a, unsigned b)        /* a belongs behind b */
{
    const volatile char *p = smp_drv_name(a), *q = smp_drv_name(b);
    int i;
    if ((a ^ b) & 0x8000u)
        return !(a & 0x8000u);
    for (i = 0; i < 24; i++) {
        if (p[i] != q[i])
            return (unsigned char)p[i] > (unsigned char)q[i];
        if (!p[i])
            break;
    }
    return a > b;
}

/* folder f, the bar on item (0: the first). 1.3: SAMPLER's browser has the samples, MULTI's the multi-samples; a folder that has only
   the other kind in it, and below it, is left out */
static void smp_drv_open(unsigned f, unsigned item)
{
    static unsigned char in[SMS_FOLDERS];       /* what lies in a folder and below it: 1 the kind shown, 2 another */
    unsigned i, j, gap, x, n = 0, kind = smp_multi ? 2 : 1, bit;
    smp_drv.folder = f;
    smp_drv.rev = sms.rev_lib;
    for (i = 0; i < SMS_FOLDERS; i++)
        in[i] = 0;
    for (i = 1; i <= SMS_NUM_MAX; i++)
        if (SMS_INDEX[i].kind) {
            bit = SMS_INDEX[i].kind == kind ? 1 : 2;
            for (x = SMS_INDEX[i].folder; x && x < SMS_FOLDERS && !(in[x] & bit); x = SMS_FOLD[x].parent)
                in[x] |= (unsigned char)bit;
        }
    for (i = 1; i < SMS_FOLDERS; i++)
        if (SMS_FOLD[i].used && SMS_FOLD[i].parent == f && in[i] != 2)
            DRV[n++] = (u16)(i | 0x8000u);
    for (i = 1; i <= SMS_NUM_MAX; i++)
        if (SMS_INDEX[i].kind == kind && SMS_INDEX[i].folder == f)
            DRV[n++] = (u16)i;
    for (gap = 1; gap < n / 3; gap = 3 * gap + 1)
        ;
    for (; gap; gap /= 3)
        for (i = gap; i < n; i++) {
            x = DRV[i];
            for (j = i; j >= gap && smp_drv_after(DRV[j - gap], x); j -= gap)
                DRV[j] = DRV[j - gap];
            DRV[j] = (u16)x;
        }
    smp_drv.n = n;
    smp_drv.sel = 0;
    for (i = 0; item && i < n; i++)
        if (DRV[i] == item)
            smp_drv.sel = i;
}

/* the library changed under it: the same folder, the bar on the same thing */
static void smp_drv_fresh(void)
{
    unsigned x;
    if (smp_drv.rev == sms.rev_lib)
        return;
    x = smp_drv.sel < smp_drv.n ? DRV[smp_drv.sel] : 0;
    smp_drv_open(smp_drv.folder && !SMS_FOLD[smp_drv.folder].used ? 0 : smp_drv.folder, x);
}

static int smp_percent(void)            /* of the running load */
{
    u32 done = sms.done, total = sms.total;
    return (int)(((done < total ? done : total) >> 8) * 100u / ((total >> 8) + 1u));
}

static void smp_drv_draw(void *bmp)
{
    int first, i, k, y, last, sec;
    unsigned x, n, hz;
    const char *say = smp_said();
    char t[32];
    smp_drv_fresh();
    last = (int)smp_drv.n - 1;
    FILLRECT(bmp, 0, 0, 127, 52, 0);
    x = last < 0 ? 0 : DRV[smp_drv.sel];
    if (say)
        TEXTF(bmp, FONT_NARROW, 3, 45, 0, "%s", say);
    else if (smp_multi && x && !(x & 0x8000u) && (k = (int)sms_num_state(x)) != SMS_LOADED && (k != SMS_WAITING || (sms.busy && sms.total))) {
        if (k == SMS_WAITING)           /* the one under the bar is on its way, to be heard */
            TEXTF(bmp, FONT_NARROW, 3, 45, 0, "LOADING %d%%", smp_percent());
        else
            TEXTF(bmp, FONT_NARROW, 3, 45, 0, "%s", k == SMS_NOROOM ? "NO ROOM TO HEAR IT" : "DAMAGED: SEND AGAIN");
    } else if (smp_drv.folder) {
        for (i = 0; i < 24 && SMS_FOLD[smp_drv.folder].name[i]; i++)
            t[i] = SMS_FOLD[smp_drv.folder].name[i];
        t[i] = 0;
        TEXTF(bmp, FONT_NARROW, 3, 45, 0, "< %s", t);
    } else {
        TEXTF(bmp, FONT_NARROW, 3, 45, 0, "+DRIVE");
    }
    HDOTS(bmp, 2, 43, 126);
    if (last < 0) {
        TEXTF(bmp, FONT, 64, 20, 2, "%s", smp_drv.folder ? "THIS FOLDER IS EMPTY" : smp_multi ? "NO MULTI-SAMPLES" : "NO SAMPLES ON THE +DRIVE");
        return;
    }
    first = smp_first_row((int)smp_drv.sel, last);
    for (i = 0; i < LROWS && first + i <= last; i++) {
        x = DRV[first + i];
        y = 35 - 7 * i;
        for (k = 0; k < (x & 0x8000u ? 21 : 16) && smp_drv_name(x)[k]; k++)
            t[k] = smp_drv_name(x)[k];
        t[k] = 0;
        if (x & 0x8000u) {              /* a folder: a tab and its body */
            RECT(bmp, 4, y + 1, 10, y + 4, 1);
            HLINE(bmp, 5, y + 5, 7, 1);
            TEXTF(bmp, FONT, 14, y + 1, 0, "%s", t);
        } else {
            n = sms_slot_of(x);
            TEXTF(bmp, FONT, 14, y + 1, 0, "%s", t);
            if (n) {                    /* it has a slot in this project */
                smp_slot_text((int)n, t);
                TEXTF(bmp, FONT, 121, y + 1, 4, smp_multi ? "#%s" : "%s", t);
            } else if (smp_multi) {     /* the memory it takes, in MB */
                sec = (int)((SMS_INDEX[x].frames + 26214u) / 52429u);
                TEXTF(bmp, FONT, 121, y + 1, 4, sec < 100 ? "%d.%dMB" : "%dMB", sec / 10, sec % 10);
            } else {
                hz = SMS_INDEX[x].hz ? SMS_INDEX[x].hz : 48000u;
                sec = (int)(SMS_INDEX[x].frames / (hz / 10u + 1u));     /* tenths of a second */
                if (sec < 1000)
                    TEXTF(bmp, FONT, 121, y + 1, 4, "%d.%dS", sec / 10, sec % 10);
                else
                    TEXTF(bmp, FONT, 121, y + 1, 4, "%dS", sec / 10);
            }
        }
        if (first + i == (int)smp_drv.sel)
            FILLRECT(bmp, 2, y, 122, y + 6, -1);
    }
    smp_scroll(bmp, (int)smp_drv.sel, last);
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

/* SAMP = word, in the sound or in the held trig's lock, through stock's own handling of a turn. Twice if need be: on a step
   without the lock, the first turn only makes it, with the value the track has (notes/SF02 section 1) */
static void smp_set(void *view, unsigned word)
{
    int d, i;
    for (i = 0; i < 2 && (d = (int)word - smp_samp_now(view)) != 0; i++) {
        smp_turn_s.w[3] = 4;
        smp_turn_s.w[4] = d > 0 ? 1 : -1;
        ((unsigned char *)&smp_turn_s)[20] = 0;
        smp_force = d;
        STOCK_TURN(view, &smp_turn_s);
        smp_force = 0;
    }
}

static void smp_move(void *view, int d)
{
    int last = smp_list_s.open == 2 ? (int)smp_drv.n - 1 : LAST, x;
    if (smp_list_s.open == 2)
        smp_drv_fresh();
    x = (smp_list_s.open == 2 ? (int)smp_drv.sel : smp_list_s.row) + d;
    if (x > last)
        x = last;
    if (x < 0)
        x = 0;
    if (smp_list_s.open == 2)
        smp_drv.sel = (unsigned)x;
    else
        smp_list_s.row = x;
    if (smp_list_s.held)
        smp_set(view, SMS_WORD(smp_n_of(x)));
    smp_listen();
    INVALIDATE(view);
}

/* the SYN view's handler of a knob turn (its vtable's slot 17) */
int smp_enc(void *view, void *ev)
{
    const int *e;
    int d, i, knob = ((int *)ev)[3];
    if (knob < 1 || knob > 8 || !smp_is_shown(view)) {
        if (knob >= 1 && knob <= 8)
            smp_close();
        return STOCK_TURN(view, ev);
    }
    smp_list_live(view);
    if (knob != 4) {
        smp_close();
        return STOCK_TURN(view, ev);
    }
    e = DISP_GET(LIST_ROW);
    d = STEPS((char *)view + 148, 3, UNITS(ev, e[1], e[2]), (const void *)e[4], PUSHED(ev));
    if (d == 0)
        return 1;
    if (!smp_list_s.open) {
        smp_list_s.open = 1;
        smp_list_s.multi = (unsigned char)smp_multi;
        smp_list_s.track = (short)SHOWN_TRACK(view);
        smp_list_s.held = TRIG_HELD(view) != 0;
        smp_list_s.raw = smp_samp_now(view);
        smp_list_s.row = smp_row_of((unsigned)smp_list_s.raw);
        smp_list_s.said_at = smp_ticks;
        for (i = 0; i < 6; i++)
            smp_turn_s.w[i] = ((int *)ev)[i];
        if (sms.held)                   /* the samples were held back at power-on: choosing one is asking for them */
            sms_unhold();
        smp_listen();
        INVALIDATE(view);
    } else {
        smp_move(view, d > 0 ? (d + 255) >> 8 : -((255 - d) >> 8));
    }
    return 1;
}

/* the +Drive's sample num gets a slot of the project: the one that has it, the one the list stood on if it is free, or the
   first free one; -> n, or 0 and why is said */
static unsigned smp_give_slot(unsigned num)
{
    unsigned n = sms_slot_of(num), r;
    if (n)
        return n;
    n = smp_n_of(smp_drv.slot);
    if (!n || (SMS_LIST[n].flags & 1u && SMS_LIST[n].num))
        n = sms_first_free(smp_multi ? SMS_MULTI + 1u : 1u);
    if (!n) {
        smp_say(2);
        return 0;
    }
    r = sms_put_slot(n, num);
    if (r) {
        smp_say(r == 6 ? 1 : 5);
        return 0;
    }
    return n;
}

static void smp_drv_key(void *view, int code)
{
    unsigned x = smp_drv.sel < smp_drv.n ? DRV[smp_drv.sel] : 0, f, n;
    if (code == K_LEFT || code == K_NO) {
        f = smp_drv.folder;
        if (f)
            smp_drv_open(SMS_FOLD[f].parent, f | 0x8000u);
        else if (code == K_NO)
            smp_list_s.open = 1;        /* back to the slots */
    } else if (x & 0x8000u) {           /* YES, RIGHT on a folder */
        smp_drv_open(x & 0x7fffu, 0);
    } else if (x) {
        n = smp_give_slot(x);
        if (n && code == K_YES) {
            smp_close();
            smp_set(view, SMS_WORD(n));
            return;
        }
        if (n)
            smp_say(4);
    }
    smp_listen();
}

/* the SYN view's handler of a key (its vtable's slot 2): the code at +12; +16 bit 0 down, bit 3 a repeat */
int smp_key(void *view, void *ev)
{
    static unsigned char eat;           /* a key taken on its way down is taken on its way up as well */
    int code = ((int *)ev)[3], fl = ((int *)ev)[4], down = fl & 1, func;
    unsigned n;
    if (!down && eat == code) {
        eat = 0;
        return 1;
    }
    if (!down || !smp_is_shown(view) || !smp_list_live(view))
        return STOCK_KEY(view, ev);
    func = KEYDOWN(K_FUNC);
    if (code == K_YES || code == K_NO) {
        if (fl & 8)
            return 1;
        eat = (unsigned char)code;
        if (smp_list_s.open == 2) {
            smp_drv_fresh();
            if (!func)                  /* FUNC + YES here is the Digitakt's preview: the track's notes play it already */
                smp_drv_key(view, code);
        } else if (func && code == K_YES) {
            if (!smp_list_s.held && sms.ready) {        /* the +Drive, where the bar's sample lies */
                smp_drv.slot = smp_list_s.row;
                n = sms_num_of(SMS_WORD(smp_n_of(smp_list_s.row)));
                smp_drv_open(n ? SMS_INDEX[n].folder : 0, n);
                smp_list_s.open = 2;
                smp_listen();
            }
        } else if (func) {
            n = smp_n_of(smp_list_s.row);
            if (!smp_list_s.held && n && SMS_LIST[n].flags & 1u) {
                smp_say(sms_clear_slot(n) ? 5 : 3);
            }
        } else {
            n = smp_n_of(smp_list_s.row);
            smp_close();
            if (code == K_YES)
                smp_set(view, SMS_WORD(n));
        }
        INVALIDATE(view);
        return 1;
    }
    if (code == K_UP || code == K_DOWN || code == K_LEFT || code == K_RIGHT) {
        eat = (unsigned char)code;
        if (code == K_UP || code == K_DOWN) {
            smp_move(view, (code == K_UP ? -1 : 1) * (func ? LROWS : 1));
        } else if (smp_list_s.open == 2) {
            if (!(fl & 8)) {
                smp_drv_fresh();
                smp_drv_key(view, code);
                INVALIDATE(view);
            }
        } else {
            smp_move(view, (code == K_LEFT ? -1 : 1) * (func ? 127 : LROWS));
        }
        return 1;
    }
    if (code <= 9 || (code >= 22 && code <= 24))        /* another page or menu: the list goes with this one */
        smp_close();
    return STOCK_KEY(view, ev);
}

/* what the page shows of the sample: does it sound, and if not why */
static void smp_why(void *bmp, unsigned word, unsigned num, int x, int y)
{
    unsigned n = SMS_N(word), st;
    char t[8];
    if (smp_off((int)word)) {
        TEXTF(bmp, FONT, x, y, 2, smp_multi ? "MULTI OFF" : "SAMPLE OFF");
        return;
    }
    if (sms.magic != 0x44575354u || sms.card) {
        TEXTF(bmp, FONT, x, y, 2, sms.card ? "NO +DRIVE" : "NO SAMPLE STORE");
        return;
    }
    st = SMS_DIRECT(word) ? sms_num_state(num) : sms_state(n);
    if (!SMS_DIRECT(word))
        smp_slot_text((int)n, t);
    if (!sms.ready)
        TEXTF(bmp, FONT, x, y, 2, "READING THE +DRIVE");
    else if (st == SMS_EMPTY)
        TEXTF(bmp, FONT, x, y, 2, "SLOT %s EMPTY", t);
    else if (st == SMS_MISSING)
        TEXTF(bmp, FONT, x, y, 2, "NOT ON THE +DRIVE");
    else if (st == SMS_BAD)
        TEXTF(bmp, FONT, x, y, 2, "DAMAGED: SEND AGAIN");
    else if (st == SMS_NOROOM)
        TEXTF(bmp, FONT, x, y, 2, "NO ROOM");
    else if (sms.held)
        TEXTF(bmp, FONT, x, y, 2, smp_multi ? "HELD: TURN MULT" : "HELD: TURN SAMP");
    else if (sms.busy && sms.total)
        TEXTF(bmp, FONT, x, y, 2, "LOADING %d%%", smp_percent());
    else
        TEXTF(bmp, FONT, x, y, 2, "NOT LOADED");
}

static unsigned char smp_ol_due;        /* the outline shown last was not there yet */

static void smp_lists(void *view, void *bmp)
{
    int k = smp_list_live(view);
    if (k == 1)
        smp_list_draw(bmp);
    else if (k == 2)
        smp_drv_draw(bmp);
}

/* LEV: a bar 17 by 5 */
static void smp_level(void *bmp, int x, int y, int v)
{
    int a = v * 13 / (127 * 256);
    HLINE(bmp, x + 2, y, x + 16, 1);
    HLINE(bmp, x + 2, y + 4, x + 16, 1);
    VLINE(bmp, x + 1, y + 1, y + 3, 1);
    VLINE(bmp, x + 17, y + 1, y + 3, 1);
    if (a > 0)
        HLINE(bmp, x + 3, y + 2, x + 2 + a, 1);
}

/* SAMP and MULT: the slot in a box; the name while the page key is held or a held trig locks it. -> 1 when it drew the lock too */
static int smp_choice(void *view, void *bmp, int x, int y, int word, int lk)
{
    char txt[24];
    if (word > 0 && (lk || KEYHELD(view))) {
        smp_fmt_word(word, txt);
        FILLRECT(bmp, x - 26, y - 3, 127, y + 5, 0);     /* the name, over the empty knob beside it too */
        TEXTF(bmp, FONT_NARROW, x - 26 + 1, y - 1, 0, "%s", txt);     /* 12 characters in 55 columns */
        if (lk)
            FILLRECT(bmp, x - 28, y - 3, 127, y + 5, -1);
        return 1;
    }
    if (smp_off(word))
        SPRINTF(txt, "OFF");
    else if (SMS_DIRECT(word))
        SPRINTF(txt, "...");
    else
        smp_slot_text((int)SMS_N(word), txt);
    smp_box(bmp, x, y, txt);
    return 0;
}

/* --- 1.3: MULTI's page --- */
static unsigned short msm_lit_drawn[16];

/* the zones of multi-sample num that the shown track's voices play: lit[v] the zone + 1, or 0 */
static void msm_lit(int track, unsigned num, unsigned short *lit)
{
    unsigned v;
    for (v = 0; v < 16; v++) {
        lit[v] = 0;
        if (num && (HEADS[2 * v] & 0x8000000u) && VOICE_TRACK(v) == track && (SMS_MVOICE[2 * v] & 0xffffu) == num)
            lit[v] = (unsigned short)(SMS_MVOICE[2 * v + 1] + 1u);
    }
}

/* the zones in table t, in the waveform's box: keys from left to right, velocities from the bottom up. A zone is closed by its right and
   its upper edge; one too narrow for that gets a dotted edge. A playing zone is filled */
static void msm_map(void *bmp, const volatile unsigned char *t, const unsigned short *lit)
{
    const volatile unsigned char *z;
    unsigned nz = t[8] | ((unsigned)t[9] << 8), i, v;
    int klo = 127, khi = 0, span, x0, x1, y0, y1, on;
    if (nz > SMS_ZONES)
        nz = SMS_ZONES;
    for (i = 0; i < nz; i++) {
        z = t + 64u + 32u * i;
        if (z[0] < klo)
            klo = z[0];
        if ((z[1] & 0x7f) > khi)
            khi = z[1] & 0x7f;
    }
    if (khi < klo)
        return;
    if (khi - klo < 11) {               /* an octave at least */
        khi = klo + 11;
        if (khi > 127) {
            khi = 127;
            klo = 116;
        }
    }
    span = khi - klo + 1;
    RECT(bmp, WX, WY, WX + WW - 1, WY + WH - 1, 1);
    for (i = 0; i < nz; i++) {
        z = t + 64u + 32u * i;
        x0 = WX + 1 + (z[0] - klo) * (WW - 2) / span;
        x1 = WX + (((z[1] & 0x7f) + 1 - klo) * (WW - 2)) / span;
        y0 = WY + 1 + z[2] * (WH - 2) / 128;
        y1 = WY + ((z[3] & 0x7f) + 1) * (WH - 2) / 128;
        if (x1 < x0)
            x1 = x0;
        if (y1 < y0)
            y1 = y0;
        if (x0 < WX + 1 || x1 > WX + WW - 2 || y0 < WY + 1 || y1 > WY + WH - 2)     /* never outside the box, whatever the table
                                                                                        says by then */
            continue;
        for (on = 0, v = 0; v < 16; v++)
            on |= lit[v] == i + 1u;
        if (on) {
            FILLRECT(bmp, x0, y0, x1, y1, 1);
            continue;
        }
        if (x1 >= WX + WW - 2)          /* the box's own edge closes it */
            ;
        else if (x1 - x0 >= 2)
            VLINE(bmp, x1, y0, y1, 1);
        else if (!(x1 & 1))             /* a zone on every key: a light pattern, not a black box */
            VDOTS(bmp, x1, y0, y1, 1);
        if (y1 < WY + WH - 2)
            HLINE(bmp, x0, y1, x1, 1);
    }
}

static unsigned msm_num(unsigned word)  /* the multi-sample MULT names, 0 none */
{
    unsigned n = sms.ready ? sms_num_of(word) : 0;
    return n && SMS_INDEX[n].kind == 2 ? n : 0;
}

void msm_draw(void *view, void *bmp)
{
    static const short rows[8] = { 0x15d, 0x15e, 0, 0x15f, 0x160, 0, 0, 0x161 };
    void *timers = (char *)view + 148;
    int v[8], k, x, y, n, i;
    unsigned char lk;
    unsigned num, word;
    unsigned short lit[16];
    const volatile unsigned char *t;
    char txt[24];
    smp_showing = 1;
    smp_multi = 1;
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
        n = (v[k] + 128) >> 8;
        if (k == 4) {                   /* STRT: stock's cell */
            ((cell_fn)SLOT(view, 45))(view, bmp, x, y, rows[k], v[k], TIMER(timers, k), lk != 0, lk || TURNED(timers, k), 1, 1);
            continue;
        }
        if (k == 0) {
            smp_tune(v[k], txt);
            smp_box(bmp, x, y, txt);
        } else if (k == 1) {
            if (n >= 4)
                smp_box(bmp, x, y, "AUTO");
            else
                smp_play(bmp, x, y, n < 0 ? 0 : n);
        } else if (k == 3) {
            if (smp_choice(view, bmp, x, y, msm_word(v[k]), lk))
                continue;
        } else {
            smp_level(bmp, x, y, v[k]);
        }
        if (lk)
            FILLRECT(bmp, x - 3, y - 4, x + 21, y + 6, -1);
    }
    ((level_fn)SLOT(view, 46))(view, bmp, 0);

    word = v[3] < 0 ? 0 : (unsigned)msm_word(v[3]);
    num = msm_num(word);
    t = num ? sms_zones(num) : 0;
    msm_lit(SHOWN_TRACK(view), t ? num : 0, lit);
    for (i = 0; i < 16; i++)
        msm_lit_drawn[i] = lit[i];
    if (t)
        msm_map(bmp, t, lit);
    else
        smp_why(bmp, word, num, WX + WW / 2, WY + WH / 2 - 2);
    smp_lists(view, bmp);
}

void smp_draw(void *view, void *bmp)
{
    static const short rows[8] = { 0x156, 0x157, 0, 0x158, 0x159, 0x15a, 0x15b, 0x15c };
    void *timers = (char *)view + 148;
    int v[8], k, x, y, i, a, b, l, n, play;
    unsigned char lk;
    unsigned cols[3], frames, num, word;
    const signed char *ol;
    char txt[24];
    smp_showing = 1;
    smp_multi = 0;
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
        } else if (k == 3) {
            if (smp_choice(view, bmp, x, y, smp_word(v[k]), lk))
                continue;
        } else {
            smp_level(bmp, x, y, v[k]);
        }
        if (lk)
            FILLRECT(bmp, x - 3, y - 4, x + 21, y + 6, -1);
    }
    ((level_fn)SLOT(view, 46))(view, bmp, 0);

    word = v[3] < 0 ? 0 : (unsigned)smp_word(v[3]);
    play = (v[1] + 128) >> 8;
    num = sms.ready ? sms_num_of(word) : 0;
    smp_ol_due = 0;
    if (num && (SMS_DIRECT(word) ? sms_place(num) != 0 : sms_state(SMS_N(word)) == SMS_LOADED)) {
        /* the part played: from STRT, LEN long, to the sample's end at most; 32 frames at least, or the whole sample if it is
           shorter (smp_eng.c, SMP_E_START). n: those 32 in STRT's steps */
        frames = SMS_INDEX[num].frames;
        n = frames > 32u ? (int)((32u * FULL + frames - 1u) / frames) : FULL;
        a = v[4] < 0 ? 0 : v[4] > FULL ? FULL : v[4];
        b = a + (v[5] < 0 ? 0 : v[5]);
        if (b < a + n)
            b = a + n;
        if (b > FULL)
            b = FULL;
        if (a > b - n)
            a = b - n;
        l = v[6] < a ? a : v[6] > b - n ? b - n : v[6];
        a = WX + a * (WW - 1) / FULL;
        b = WX + b * (WW - 1) / FULL;
        l = WX + l * (WW - 1) / FULL;
        ol = sms_outline(num);
        smp_ol_due = ol == 0;
        if (ol)
            smp_wave(bmp, ol);
        smp_mark(bmp, a, 1);
        if (b != a)
            smp_mark(bmp, b, -1);
        if ((play == 1 || play == 2) && l != a)
            for (i = WY + 2; i < WY + WH - 3; i += 4)
                VLINE(bmp, l, i, i + 2, -1);
        smp_heads(SHOWN_TRACK(view), num, cols);
        for (i = 0; i < WW; i++)
            if (cols[i >> 5] >> (i & 31) & 1u)
                VLINE(bmp, WX + i, WY + 1, WY + WH - 2, -1);
        smp_heads_drawn[0] = cols[0];
        smp_heads_drawn[1] = cols[1];
        smp_heads_drawn[2] = cols[2];
        smp_lists(view, bmp);
        return;
    }
    smp_heads_drawn[0] = smp_heads_drawn[1] = smp_heads_drawn[2] = 0;
    smp_why(bmp, word, num, WX + WW / 2, WY + WH / 2 - 2);       /* why nothing sounds: 19 characters at most */
    smp_lists(view, bmp);
}

/* before the SYN view's tick (smp.s, the vtable's slot 11): a redraw every tick while samples load and SAMPLER's page
   shows, and one more when the load has ended; when a playhead has reached another column; when an outline has come from the
   +Drive; while a message stands */
void smp_pre_tick(void *view)
{
    unsigned char busy = sms.busy != 0;
    unsigned cols[3];
    unsigned short lit[16];
    int i, d;
    smp_ticks++;
    if (smp_list_s.open && !smp_showing)        /* the page went away with its list open */
        smp_close();
    if (smp_showing && smp_is_shown(view)) {
        d = busy || smp_was_busy || (smp_list_s.open && (int)(smp_list_s.said_at - smp_ticks) >= 0);
        if (smp_multi) {                /* 1.3: a zone began or ended */
            i = (int)msm_num((unsigned)msm_word(smp_samp_now(view)));
            msm_lit(SHOWN_TRACK(view), i && sms_zones((u32)i) ? (unsigned)i : 0, lit);
            for (i = 0; i < 16; i++)
                d |= lit[i] != msm_lit_drawn[i];
        } else {
            smp_heads(SHOWN_TRACK(view), sms.ready ? sms_num_of((u32)smp_word(smp_samp_now(view))) : 0, cols);
            d |= smp_ol_due || cols[0] != smp_heads_drawn[0] || cols[1] != smp_heads_drawn[1] || cols[2] != smp_heads_drawn[2];
        }
        if (d)
            INVALIDATE(view);
        if (smp_list_s.open)
            smp_list_live(view);        /* another track, another trig: closed, and nothing more to hear */
    }
    smp_was_busy = busy;
}
