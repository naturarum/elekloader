/* SPDX-License-Identifier: GPL-2.0-or-later */
/* drive-type (Digitone II OS 1.12): the track overdrive's routing knob named as a drive type, for dn2-cfw
 * (github.com/naturarum/dn2-cfw) builds whose DSP runs a wavefolder where the stock overdrive runs after the filter
 * (notes/DRV2-track-folder-design.md): OD.RT off = the stock overdrive, on = the wavefolder. From DRQN / DRQP
 * (notes/DRV6-drive-pre-filter.md) both run before the filter.
 *
 * Row 0x131 (FX page, knob H, k 99, 0..1): the long name "OVR Routing" -> "Drive Type", the short label "OD.RT" ->
 * "OD.TY", the value text Pre/Post -> TUBE/FOLD. Labels only: the row keeps its range, MIDI CC 82, NRPN, storage,
 * p-locks and DSP frame word. On a stock DSP the names would be wrong.
 *
 * Data: three `ptr` sites on the row's descriptor (0x401f83a4 + 0x3c * 0x131 = 0x401fcb20: +0x28 long name, +0x30
 * short label, +0x34 formatter). The OS calls a formatter as f(value << 8, char *out) (ParameterSet::vslot23 and
 * 0x400c25a0) and the stock ones return what sprintf returns. */
#define SPRINTF ((int (*)(char *, const char *, ...))0x40000e82)

const char drvt_name[] = "Drive Type";
const char drvt_short[] = "OD.TY";

int drvt_fmt(int value, char *out)
{
    return SPRINTF(out, "%s", value > 0x7f ? "FOLD" : "TUBE");
}

/* 0.2 (the owner 2026-12-15, after the folder moved before the filter): the knob's picture. Stock draws PRE FLTR /
 * POST FLTR for the three routing rows (BW.RT 0x3c, SR.RT 0x12f, OD.RT 0x131) with one invoker, 0x400bc6e0, in each
 * row's display entry (the RAM table 0x4243425c, 0x44 bytes a row; the picture is the std::function at +0x14, its
 * invoker at +0x20, called as draw(functor, value, bmp, x, y, flag): filter-spread 0.2's notes). On the first tick
 * after the table is built, row 0x131's invoker becomes drvt_glyph (its manager and storage stay: drvt_glyph keeps
 * no state in the functor); the other two rows keep stock's. If the two entries are not as stock 1.12 builds them,
 * nothing is written and drvt_state is -1.
 * The picture sits where stock's two lines of text do (measured on the emulated screen against SR.RT's: columns
 * x + 2 .. x + 16, rows y + 1 .. y + 15, y up): the word TUBE or FOLD in a 3 x 7 font on the top seven rows, two
 * empty rows, and a curve six rows high: flat, ramp, flat for the tube (its
 * transfer curve); for the folder one cycle of a wave with its crest and trough folded back (the owner 12-17: the
 * zigzag read as a triangle wave; not built yet, T014 has the zigzag). */
typedef unsigned int u32;
typedef void (*fillrect_t)(void *bmp, int x0, int y0, int x1, int y1, int colour);
#define FILLRECT ((fillrect_t)0x40114b22)   /* Bitmap::fillRect: colour 1 sets; y 0 is the bottom row */

#define DISP 0x4243425cu
#define DROW 0x44
#define ROW_ODRT 0x131
#define ROW_SRRT 0x12f
#define INV_ROUTE 0x400bc6e0u

/* 0 = waiting for the table, 1 = done, -1 = refused (not stock); for the emulator test */
int drvt_state;
int drvt_ticks;
/* the last picture's arguments, for the emulator test */
int drvt_gvalue, drvt_gx, drvt_gy, drvt_gflag, drvt_gcount;

/* 3 x 7 letters, the rows top to bottom, three bits each, the left pixel first (bit 20 = top left) */
static const u32 drvt_font[2][4] = {
    {0x1d2492, 0x16db6f, 0x1add6e, 0x1e4d27},      /* T U B E */
    {0x1e4d24, 0x1edb6f, 0x124927, 0x1adb6e},      /* F O L D */
};
/* the curve's height (0..5) in each of its 15 columns */
static const unsigned char drvt_curve[2][15] = {
    {0, 0, 0, 0, 1, 2, 3, 4, 5, 5, 5, 5, 5, 5, 5},
    {3, 4, 5, 4, 5, 4, 3, 2, 1, 0, 1, 0, 1, 2, 3},      /* one cycle, its crest and its trough folded back */
};

void drvt_glyph(void *functor, int value, void *bmp, int x, int y, int flag)
{
    int w = value > 0x7f, i, r, c, px, py;
    u32 b;
    (void)functor;
    drvt_gvalue = value;
    drvt_gx = x;
    drvt_gy = y;
    drvt_gflag = flag;
    drvt_gcount++;
    for (i = 0; i < 4; i++) {
        b = drvt_font[w][i];
        for (r = 0; r < 7; r++)
            for (c = 0; c < 3; c++)
                if ((b >> (20 - (3 * r + c))) & 1) {
                    px = x + 2 + 4 * i + c;
                    py = y + 15 - r;
                    FILLRECT(bmp, px, py, px, py, 1);
                }
    }
    for (c = 0; c < 15; c++) {
        px = x + 2 + c;
        py = y + 1 + drvt_curve[w][c];
        FILLRECT(bmp, px, py, px, py, 1);
    }
}

void drvt_tick(void *ctrl)
{
    volatile u32 *od = (volatile u32 *)(DISP + DROW * ROW_ODRT);
    volatile u32 *sr = (volatile u32 *)(DISP + DROW * ROW_SRRT);
    (void)ctrl;
    if (drvt_state)
        return;
    drvt_ticks++;
    if (!od[8] || !sr[8])
        return;                                 /* not built yet: try again on the next tick */
    if (od[8] != INV_ROUTE || sr[8] != INV_ROUTE) {
        drvt_state = -1;
        return;
    }
    od[8] = (u32)drvt_glyph;
    drvt_state = 1;
}
