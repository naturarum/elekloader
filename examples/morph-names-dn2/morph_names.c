/* SPDX-License-Identifier: GPL-2.0-or-later */
/* morph-names (Digitone II OS 1.12): the reverb page for MRB, the multi-reverb of dn2-cfw
 * (github.com/naturarum/dn2-cfw, notes/MR03-eeem.md, notes/MR04-new-mrb.md), whose DSP runs a room, a hall or a spring in
 * the reverb slot. The stock reverb's page (SEND FX 2, page record 18), knob by knob; every knob keeps its row, k, MIDI
 * CC, NRPN, storage and DSP frame word; the title stays "Reverb":
 *
 *   A PRE   row 0x7b k 41  "Pre-delay"   stock names; new-kit default 16 -> 0
 *   B DEC   row 0x7c k 42  "Decay Time"  stock names; value text the plain number (stock: value + 1 and "INF" at
 *                                         127); new-kit default 31 -> 64
 *   C CHAR  row 0x7d k 43  "Character"   was FREQ "FB Shelving Freq"; since 0.2 a switch, 0..2: ROOM, HALL, SPRING;
 *                                         default HALL
 *   D SIZE  row 0x7e k 44  "Size"        was GAIN "FB Shelving Gain"; new-kit default 50 -> 64
 *   E HPF   row 0x7f k 45  "Input HPF"   stock names; new-kit default 32 -> 0
 *   F TONE  row 0x80 k 46  "Tone"        was LPF "Input LPF"; new-kit default 96 -> 70
 *   G (empty, row 0x83 k 48 untouched), H (empty), LEVEL VOL: stock.
 * D is drawn as a plain knob instead of the stock shelf picture (the switch-table and page-id sites of spring-names
 * 0.2). mod.json's sites are written by dn2-cfw's scripts/mr03_make_mod.py, which checks every stock value first. Names
 * repoint to these strings; no stock string is edited.
 *
 * 0.2, CHAR's value text and picture, as drive-type's (its comment has the OS's side: formatters, the display table,
 * the picture's place). A kit from before 0.6.1 can hold 3..127 (the morphing MRB: room 0, hall 64, spring 127): shown as
 * the nearest of the three, as the DSP plays it (fx/mrb2.c, mrb2_set). */
const char mrn_char[] = "Character", mrn_char_s[] = "CHAR";
const char mrn_size[] = "Size", mrn_size_s[] = "SIZE";
const char mrn_tone[] = "Tone", mrn_tone_s[] = "TONE";

#define SPRINTF ((int (*)(char *, const char *, ...))0x40000e82)
typedef unsigned int u32;
typedef void (*fillrect_t)(void *bmp, int x0, int y0, int x1, int y1, int colour);
#define FILLRECT ((fillrect_t)0x40114b22)   /* Bitmap::fillRect: colour 1 sets; y 0 is the bottom row */
#define DISP 0x4243425cu                    /* the rows' display entries, 0x44 bytes each; the picture's invoker at +0x20 */
#define DROW 0x44
#define ROW_CHAR 0x7d
#define ROW_DEC 0x7c
#define INV_KNOB 0x400c0986u                /* the plain knob */

/* value: the knob << 8 */
static int mrn_which(int value)
{
    int v = value >> 8;
    if (v < 3)
        return v;
    if (v < 43)
        return 0;
    return v < 85 ? 1 : 2;
}

int mrn_fmt(int value, char *out)
{
    int w = mrn_which(value);
    return SPRINTF(out, "%s", w == 0 ? "ROOM" : (w == 1 ? "HALL" : "SPRING"));
}

int mrn_state;                              /* 0 = waiting for the table, 1 = done, -1 = refused (not stock) */
int mrn_gvalue, mrn_gx, mrn_gy, mrn_gcount; /* the last picture's arguments, for the emulator test */

/* 3 x 7 letters, the rows top to bottom, three bits each, the left pixel first (bit 20 = top left) */
static const u32 mrn_font[3][4] = {
    {0x1add6d, 0x1edb6f, 0x1edb6f, 0x17fb6d},       /* R O O M */
    {0x16df6d, 0x1edf6d, 0x124927, 0x124927},       /* H A L L */
    {0x1e4e4f, 0x1edf24, 0x1add6d, 0x1e4b6f},       /* S P R G */
};
/* six rows of 15 pixels, the top row first, the left pixel in bit 14: a small box, a wide vault, a coil */
static const unsigned short mrn_pic[3][6] = {
    {0x0000, 0x07f0, 0x0410, 0x0410, 0x0410, 0x07f0},
    {0x07f0, 0x180c, 0x2002, 0x4001, 0x4001, 0x7fff},
    {0x1112, 0x2aaa, 0x2aaa, 0x2aaa, 0x2aaa, 0x4444},
};

void mrn_glyph(void *functor, int value, void *bmp, int x, int y, int flag)
{
    int w = mrn_which(value), i, r, c;
    u32 b;
    (void)functor;
    (void)flag;
    mrn_gvalue = value;
    mrn_gx = x;
    mrn_gy = y;
    mrn_gcount++;
    for (i = 0; i < 4; i++) {
        b = mrn_font[w][i];
        for (r = 0; r < 7; r++)
            for (c = 0; c < 3; c++)
                if ((b >> (20 - (3 * r + c))) & 1)
                    FILLRECT(bmp, x + 2 + 4 * i + c, y + 15 - r, x + 2 + 4 * i + c, y + 15 - r, 1);
    }
    for (r = 0; r < 6; r++)
        for (c = 0; c < 15; c++)
            if ((mrn_pic[w][r] >> (14 - c)) & 1)
                FILLRECT(bmp, x + 2 + c, y + 6 - r, x + 2 + c, y + 6 - r, 1);
}

void mrn_tick(void *ctrl)
{
    volatile u32 *ch = (volatile u32 *)(DISP + DROW * ROW_CHAR);
    volatile u32 *de = (volatile u32 *)(DISP + DROW * ROW_DEC);
    (void)ctrl;
    if (mrn_state)
        return;
    if (!ch[8] || !de[8])
        return;                             /* not built yet: again on the next tick */
    if (ch[8] != INV_KNOB || de[8] != INV_KNOB) {
        mrn_state = -1;
        return;
    }
    ch[8] = (u32)mrn_glyph;
    mrn_state = 1;
}
