/* SPDX-License-Identifier: GPL-2.0-or-later */
/* filter-spread (Digitone II OS 1.12): the SPRD knob of dn2-cfw's stereo Multimode filter (notes/SF01, stage 3),
 * on the second filter page (FLTR 2), knob B. EXPERIMENT: needs dn2-cfw's SF1 DSP, which reads it; on a stock DSP
 * the knob does nothing.
 *
 * The knob is the stock row 0x3d, "Delay Time" / DEL of the amp group: sound slot k 80, 0..127, default 0, a plain
 * number, on no page in stock, no MIDI CC, no LFO destination. Elektron's code already keeps it per sound: stored as
 * id 86 of the stored sound (the map 0x401fd330, its own id), sent to the DSP in every voice's frame row (word 55,
 * byte +0x6e of the row at 0xda + 0x92 v), which the stock DSP never reads (dn2-cfw notes/T6.0c). So the knob saves,
 * loads, copies and takes p-locks as a sound parameter, by stock code. This mod only names it and shows it:
 *
 * Data (mod.json's sites, written and checked against the stock image by dn2-cfw's scripts/sf1_make_mod.py):
 * - row 0x3d's long name "Delay Time" -> "Stereo Spread", its group name "Amp" -> "Filter" (the stock string), its
 *   knob label "DEL" -> "SPRD".
 * Code: fsp_tick, on ev_tick until done. The page records and the display table are built in RAM at boot by the
 * static initializer 0x400c2c4e (a static edit cannot put a row id into a record: the stock instruction there is a
 * clr.l; notes/T6.1 section 4.3). On the first tick that finds them built, after checking they are stock:
 *   1. row 0x3d's display entry +0x04..+0x23 (steps per detent, the acceleration curve, the knob picture) <- the
 *      amp page's VOL (row 0x48, a plain 0..127 knob picture; row 0x3d's own picture, the same as WDTH's, draws
 *      nothing on this page: WDTH is drawn by BASE's band picture); its flags (+0x00, 0: p-lockable) and the
 *      std::functions at +0x24 and +0x34 stay its own;
 *   2. page 13 (FLTR 2: DEL - - KEY.T BASE WDTH BW.RT RSET) knob B (0 in stock) <- 0x3d, last, so the page never
 *      shows the row before its entry is ready.
 * If anything is not as stock 1.12 builds it, nothing is written and fsp_state is -1 (the page stays stock).
 */
typedef unsigned int u32;

#define DISP 0x4243425cu            /* display table, 0x44 bytes per row (accessor 0x400c257c) */
#define DROW 0x44
#define PAGES 0x42433c00u           /* page records, 0x2c bytes each (accessor 0x400c25d8) */
#define PAGE_FLTR2 13
#define ROW_SPRD 0x3d
#define ROW_WDTH 0x35
#define ROW_VOL 0x48
#define INV_PLAIN 0x400c0986u       /* rows 0x35 and 0x3d's glyph invoker: no picture of its own on FLTR 2 */
#define INV_KNOB 0x400c0a60u        /* row 0x48's (amp VOL): the knob picture */

struct pagerec {                    /* 0x2c bytes */
    const char *sname, *lname;      /* COW std::string data pointers */
    int rows[8];                    /* knobs A..H, 0 = empty */
    int level;
};

/* "SPRD" is 19 px in the 4 x 5 label font, as WDTH */
const char fsp_long[] = "Stereo Spread";
const char fsp_short[] = "SPRD";

/* 0 = waiting for the tables, 1 = done, -1 = refused (not stock); for the emulator test */
int fsp_state;
int fsp_ticks;

static volatile u32 *disp(int row)
{
    return (volatile u32 *)(DISP + DROW * row);
}

#define COPY(to, from, w) ((to)[w] = (from)[w])

void fsp_tick(void *ctrl)
{
    volatile struct pagerec *p = (volatile struct pagerec *)(PAGES + 0x2c * PAGE_FLTR2);
    volatile u32 *sprd = disp(ROW_SPRD), *vol = disp(ROW_VOL);
    (void)ctrl;
    if (fsp_state)
        return;
    fsp_ticks++;
    if (!p->rows[0] || !sprd[8] || !vol[8])
        return;                                 /* not built yet: try again on the next tick */
    if (p->rows[0] != 0x2c || p->rows[1] != 0 || p->rows[2] != 0 || p->rows[3] != 0x33
        || p->rows[4] != 0x34 || p->rows[5] != ROW_WDTH || p->rows[6] != 0x3c || p->rows[7] != 0x32
        || p->level != 0xa || sprd[8] != INV_PLAIN || vol[8] != INV_KNOB || sprd[0] != 0) {
        fsp_state = -1;
        return;
    }
    /* word by word, unrolled (echo-names' note: a loop's post-increment store differs between GCC and the
     * emulator's CPU) */
    COPY(sprd, vol, 1); COPY(sprd, vol, 2);
    COPY(sprd, vol, 3); COPY(sprd, vol, 4);
    COPY(sprd, vol, 5); COPY(sprd, vol, 6);
    COPY(sprd, vol, 7); COPY(sprd, vol, 8);
    p->rows[1] = ROW_SPRD;                      /* SPRD on knob B */
    fsp_state = 1;
}
