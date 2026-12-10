/* SPDX-License-Identifier: GPL-2.0-or-later */
/* dsp-fault (Digitone II OS 1.12): show a stopped DSP's fault on the screen. A diagnostic for dn2-cfw's test builds.
 *
 * dn2-cfw's fault tone (tools/dspsplice/src/faulttone_rep.s) writes, when the DSP stops on a fault, the fault's code
 * and the address in Elektron's fault record into the DSP's reply half-words 8..11, which the ColdFire receives at
 * 0x80001a30..0x80001a37 (half-word k at 0x80001a20 + 2k): 8 the code (0x501 ILOPI, 0x502 PARI, 0x507 EMUI, 0xb the
 * default handler, 0xab the abort path), 9 the marker 0xfa17, 10 and 11 the address (low, high). While the DSP runs
 * those half-words are the compressor's band meters (comp-ui-dn2 reads them; never 0xfa17 there: 25 dB x 1310 at most).
 * On every frame (core's ev_draw, after the screen is drawn) this reads them; once the marker shows, it latches the code
 * and the address and draws them over the top of the screen until power-off:
 *     DSP <code, 4 hex digits>
 *     <address, 8 hex digits>
 * in its own 3 x 5 pixel digits at twice the size, white on a cleared band. It only reads the reply; it writes nothing
 * but the screen.
 *
 * 0.2 (T006): dn2-cfw's ft_capture.s also writes 18 words of the core's state from half-word 12 on (word i in
 * half-words 12 + 2i, 13 + 2i; word 17 the marker 0xca970012). When that marker shows, the whole screen is used.
 * 0.3 (T007): 0.2 drew five value rows with no gap (the last two ran together) and turned its pages by frames, which
 * the Digitone II only draws on request; now four rows with 2-pixel gaps, three pages turned every 3 seconds by
 * ev_tick (30 Hz), which also asks for the redraw (ctrl + 0x20), the page's letter (A, B, C) at the top right:
 *     DSP <code> <address> <page>
 *     A: words 0 | 1, 2 | 3, 4 | 5, 6 | 7     B: words 8 | 9, 10 | 11, 12 | 13, 14 | 15     C: words 16 | 17
 * (dn2-cfw's tools/dspsplice/src/ft_capture.s names the words.)
 */
typedef void (*fillrect_t)(void *bmp, int x0, int y0, int x1, int y1, int colour);
#define FILLRECT ((fillrect_t)0x40114b22)   /* Bitmap::fillRect: colour 0 clears, 1 sets; y 0 is the bottom row */

#define RX ((volatile unsigned short *)0x80001a20)   /* the DSP's reply, half-word k at RX[k] */
#define MARK 0xfa17

/* 0-9, A-F, then P (16) and S (17): rows top to bottom, 3 bits each, the left pixel the high bit */
static const unsigned short glyphs[18] = {
    0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249,
    0x7BEF, 0x7BCF, 0x7BED, 0x6BAE, 0x7927, 0x6B6E, 0x79E7, 0x79E4,
    0x7BE4, 0x79CF
};

unsigned int dsf_seen;        /* 1 once the marker has shown (for the emulator test) */
unsigned int dsf_code, dsf_addr;
unsigned int dsf_more;          /* 1 once ft_capture's words are there */
unsigned int dsf_w[18];
static unsigned int dsf_ticks;     /* ev_tick calls since the marker showed */

static void glyph(void *bmp, int g, int x, int ytop)
{
    int r, c, s = 2;
    unsigned int bits = glyphs[g];
    for (r = 0; r < 5; r++)
        for (c = 0; c < 3; c++)
            if (bits & (1u << (14 - 3 * r - c)))
                FILLRECT(bmp, x + c * s, ytop - r * s - (s - 1), x + c * s + s - 1, ytop - r * s, 1);
}

static void hex(void *bmp, unsigned int v, int digits, int x, int ytop)
{
    int i;
    for (i = digits - 1; i >= 0; i--) {
        glyph(bmp, (int)((v >> (4 * i)) & 15u), x, ytop);
        x += 8;
    }
}

/* 0.2: the same glyphs at twice the size, 7 pixels apart (16 to a row) */
static void glyph7(void *bmp, int g, int x, int ytop)
{
    glyph(bmp, g, x, ytop);
}

static void hex7(void *bmp, unsigned int v, int digits, int x, int ytop)
{
    int i;
    for (i = digits - 1; i >= 0; i--) {
        glyph7(bmp, (int)((v >> (4 * i)) & 15u), x, ytop);
        x += 7;
    }
}

static unsigned int rx32(int k)
{
    return ((unsigned int)RX[k + 1] << 16) | RX[k];
}

static int latch(void)
{
    int i;
    if (!dsf_seen) {
        if (RX[9] != MARK)
            return 0;
        dsf_code = RX[8];
        dsf_addr = ((unsigned int)RX[11] << 16) | RX[10];
        dsf_seen = 1;
    }
    if (!dsf_more && rx32(12 + 2 * 17) == 0xca970012u) {
        for (i = 0; i < 18; i++)
            dsf_w[i] = rx32(12 + 2 * i);
        dsf_more = 1;
    }
    return 1;
}

/* 0.3: 30 times a second; once a fault shows, a redraw at once and then every 3 seconds (the next page) */
void dsf_tick(void *ctrl)
{
    if (!latch())
        return;
    if (dsf_ticks % 90u == 0u)
        *((unsigned char *)ctrl + 0x20) = 1;
    dsf_ticks++;
}

void dsf_draw(void *bmp, void *ctrl)
{
    int i, page;
    (void)ctrl;
    if (!latch())
        return;
    if (!dsf_more) {
        FILLRECT(bmp, 0, 36, 127, 63, 0);
        glyph(bmp, 13, 2, 61);                  /* D */
        glyph(bmp, 17, 10, 61);                 /* S */
        glyph(bmp, 16, 18, 61);                 /* P */
        hex(bmp, dsf_code, 4, 34, 61);
        hex(bmp, dsf_addr, 8, 2, 47);
        return;
    }
    page = (int)((dsf_ticks / 90u) % 3u);
    FILLRECT(bmp, 0, 0, 127, 63, 0);
    glyph7(bmp, 13, 0, 63);                     /* D */
    glyph7(bmp, 17, 7, 63);                     /* S */
    glyph7(bmp, 16, 14, 63);                    /* P */
    hex7(bmp, dsf_code, 4, 22, 63);
    hex7(bmp, dsf_addr, 8, 56, 63);
    glyph7(bmp, 10 + page, 121, 63);            /* A, B or C */
    for (i = 0; i < 8; i++) {
        int w = page * 8 + i;
        if (w > 17)
            break;
        hex7(bmp, dsf_w[w], 8, (i & 1) ? 68 : 0, 51 - 12 * (i >> 1));
    }
}
