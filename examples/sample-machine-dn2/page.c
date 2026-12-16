/* SPDX-License-Identifier: GPL-2.0-or-later */
/* sample-machine-dn2 0.2 (Digitone II OS 1.12): SAMPLE's own SYN page, after the Digitakt II's Oneshot page.
 * EXPERIMENT: emulator-tested only. dn2-cfw (github.com/naturarum/dn2-cfw) notes/SMP6-sample-page-and-one-build.md.
 *
 * Seven parameter rows through param-grow (0x156..0x15c), each on one of the sound's SYN slots, so the values are
 * saved with the sound, copied with it and locked per step as a stock synth's:
 *
 *   knob  row    slot  name            label  range     default  value text
 *   A     0x156  25    Tune            TUNE   4..124    64       the stock tune text (WaveTone's Osc1 Tune row's)
 *   B     0x157  26    Play Mode       PLAY   0..3      3        REV, RLOOP, FLOOP, FWD
 *   D     0x158  28    Sample          SAMP   0..64     1        OFF, then the sample's name
 *   E     0x159  29    Start           STRT   0..120    0        a number
 *   F     0x15a  30    Length          LEN    0..120    120      a number
 *   G     0x15b  31    Loop Position   LOOP   0..120    0        a number
 *   H     0x15c  32    Level           LEV    0..127    100      a number
 *
 * PLAY's order is the Digitakt II manual's (appendix A.2.1): reverse, reverse loop, forward loop, forward.
 * The rows are WaveTone's by ownership (SAMPLE's host type on the main processor, smp.s); smp.s answers the
 * slot-to-row routine for a SAMPLE sound with these rows, and with none for the SYN slots SAMPLE does not use, and
 * the page routines with the records below. No MIDI CC or NRPN of their own, no randomiser.
 *
 * The sample names are read from sample-store's image (its region, 0x46800000: the 'DWS2' pool as 16-bit words;
 * dn2-cfw tools/dspsplice/src/smp/smp_eng.h has the format).
 */
#include "../param-grow-dn2/param_rows.h"

#define HOST 1                          /* WaveTone: the rows' owner */
#define STR_SYN ((const char *)0x40210cb8)      /* "SYN": the group name of every stock synth row */
#define FMT_TUNE ((const void *)0x400e3224)     /* Osc1 Tune's text */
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
    ROW(0x159, 29, 0, 120, 0, 0, 0x433, "Start", "STRT", FMT_NUMBER, LOOK_PLAIN),
    ROW(0x15a, 30, 0, 120, 120, 0, 0x434, "Length", "LEN", FMT_NUMBER, LOOK_PLAIN),
    ROW(0x15b, 31, 0, 120, 0, 0, 0x435, "Loop Position", "LOOP", FMT_NUMBER, LOOK_PLAIN),
    ROW(0x15c, 32, 0, 127, 100, 0, 0x436, "Level", "LEV", FMT_NUMBER, LOOK_PLAIN),
    { 0 }
};

/* the row of SYN slot 25 + i for a SAMPLE sound (smp.s, the slot-to-row routine); 0: none */
const unsigned char smp_slotrow[8] = { 0x56, 0x57, 0, 0x58, 0x59, 0x5a, 0x5b, 0x5c };      /* + 0x100 */

/* the page records (name, label, eight knobs' rows, then 10, Track Level, which ends a stock page). The names are
 * what stock keeps in its own records: the text of a string whose header (length, capacity, a reference count of
 * -1: never freed, never shared) lies before it, as upstream elekloader's machines-dn2 builds them */
struct rep { unsigned length, capacity; int references; char text[12]; };
struct descriptor { const char *name, *label; unsigned params[9]; };
static const struct rep rep_name = { 6, 6, -1, "SAMPLE" };
static const struct rep rep_label = { 3, 3, -1, "SMP" };
static const struct rep rep_tab = { 4, 4, -1, "SYN1" };
const struct descriptor smp_typedesc = { rep_name.text, rep_label.text, { 0 } };
const struct descriptor smp_pagedesc = { rep_tab.text, rep_name.text,
                                         { 0x156, 0x157, 0, 0x158, 0x159, 0x15a, 0x15b, 0x15c, 10 } };
