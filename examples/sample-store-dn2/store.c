/* SPDX-License-Identifier: GPL-2.0-or-later */
/* sample-store-dn2 0.1 (Digitone II OS 1.12): the SAMPLE machine's samples, from USB to the +Drive to the DSP.
 * EXPERIMENT: emulator-tested only. dn2-cfw (github.com/naturarum/dn2-cfw) notes/SMP1-sample-machine-plan.md, step 4.
 *
 * The image: the DSP's sample pool (dn2-cfw tools/dspsplice/src/smp/smp_voice.h) as 16-bit words, the DSP's 32-bit
 * word k being words 2k (its low half) and 2k + 1: a directory of 26 32-bit words (magic, count, eight entries of
 * byte offset, frames, rate), then the samples' 16-bit frames. At most 114,688 words (229,376 bytes), kept in RAM.
 *
 * 1. USB (smps_sysex, on the MIDI task, from the router hook in hooks.s): our own SysEx messages
 *        F0 7D 'D' 'W' 'S' cmd <body, 7 bytes in 8> F7          answered   F0 7D 'D' 'W' 'S' cmd|0x40 status <body> F7
 *    HELLO and STATUS answer with the state; BEGIN (the image's length in words) stops the feed and starts a
 *    reception; WRITE (a word offset, then words, high byte first) takes them in order (the piece just taken may be
 *    sent again); END (the sum of all words) checks the length and the sum, writes the image to the +Drive and starts
 *    the feed; CLEAR forgets the image and clears its header on the +Drive (the DSP keeps what it has until the
 *    power goes: the way out if an image ever upsets the unit at power-on). Only messages from USB are taken.
 *    Stock routing goes on as before: stock knows no 7D message. The answers are sent from here, on the MIDI task,
 *    inside the router: if the OS is sending a SysEx dump of its own over USB at that moment the two would mix, and a
 *    host that stops reading holds the MIDI task (the review of 2026-12-14; not solved in 0.1: do not run a dump and
 *    a sample transfer at once).
 * 2. The +Drive (card_save, card_load; the stock block driver, as upstream elekloader's core-dn2 0.5 exports it):
 *    sector 0x7c0000 (3,968 MiB) holds a header ('DWS1', version, words, sum), the image follows from the next
 *    sector. Stock reads and writes nothing above 2,224 MiB (dn2-cfw notes/FUS1 9). A save clears the header first
 *    and writes it last, so a save cut short leaves no image. At power-on (smps_card_ready, the init task) the image
 *    is read and checked, and the feed starts.
 * 3. The feed (smps_frame, in the frame interrupt, at the DSPI2 driver's entry: hooks.s): the image to the DSP
 *    through the SPI frame's tail, 12 pool words a frame, in the frame smp_voice.h describes, where comp-link's
 *    compressor tail travels otherwise (comp-link writes its tail first; while a feed runs ours replaces it, and the
 *    DSP's compressor keeps its values through a frame that is not its own). It waits for the DSP's answer to appear
 *    in the SPI reply (a stock DSP never answers: nothing is ever sent), sends a reset, then each piece until the
 *    answer names its sequence, the samples first and the directory last, then compares the DSP's count and sum
 *    with its own. A piece not answered in 48 frames is counted; 16 of those, or three failed comparisons, end the
 *    feed as failed. It writes the tail only when the previous transfer has finished (DSPI2 SR bit 28), as comp-link.
 */
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

extern unsigned char fw_sysex_send(const void *data, unsigned length, const void *abort, unsigned port);
extern int32_t fw_card_read(u32 sector, u32 bytes, void *buf);
extern int32_t fw_card_write(u32 sector, u32 bytes, const void *buf);

#define CAP_WORDS 114688u                   /* SMP_POOL_BYTES / 2 */
#define DIR_WORDS 52u                       /* 2 x SMP_DIR_WORDS */
#define LK_MAGIC 0xD5A1u
#define LK_REPLY 0xD5A2u
#define LK_MAX 12u                          /* pool words a frame */
#define SECTOR0 0x7c0000u
#define VERSION 1u

enum { FD_IDLE, FD_WAITDSP, FD_RESET, FD_DATA, FD_VERIFY, FD_DONE, FD_FAILED };
enum { S_OK, S_BAD, S_ORDER, S_SUM, S_CARD, S_BUSY };
enum { C_HELLO = 1, C_BEGIN, C_WRITE, C_END, C_STATUS, C_CLEAR };

static u16 img[CAP_WORDS];
static u32 img_words;                       /* the image held (0: none) */
static u32 img_sum;
static u32 rx_total, rx_have, rx_on;
static int32_t card_result;                 /* the last save's or load's: 0 ok, 1 none found, < 0 the driver's */

/* every field volatile: the frame interrupt reads what the tasks write, in the order written (the review of
 * 2026-12-14: the order of the stores round fd.state must not be the compiler's to choose) */
static volatile struct {
    u32 state;
    u32 seq;                                /* the frame being sent */
    u32 pos, n;                             /* its pool word index and count */
    u32 phase;                              /* 0 the samples, 1 the directory */
    u32 frames, sum;                        /* answered so far */
    u32 ticks, timeouts, tries;
} fd;

#define DSPI2_SR (*(volatile u32 *)0xEC03802Cu)
#define TAIL ((volatile u16 *)0x80003a12u)                  /* the data half of PUSHR entry 0x540; entry i at + 4 i */
#define REPLY ((const volatile u16 *)(0x800053a4u + 0xa9cu))  /* the DSP's answer, 16-bit words, low half first */

static u32 next_seq(void)
{
    u32 s = (fd.seq + 1) & 0xffffu;
    return s ? s : 1;
}

static void put_tail(u32 idx, u32 n, u32 cmd)
{
    volatile u16 *t = TAIL;
    const u16 *src = img + 2 * idx;
    u32 sum = LK_MAGIC + fd.seq + idx + n;
    u32 i, w;
    t[0] = LK_MAGIC;
    t[2] = (u16)fd.seq;
    t[4] = (u16)idx;
    t[6] = (u16)n;
    for (i = 0; i < 2 * LK_MAX + 1; i++) {
        w = 0;
        if (n == 0) {
            if (i == 0)
                w = cmd;
        } else if (i < 2 * n) {
            w = src[i];
        }
        t[8 + 2 * i] = (u16)w;
        sum += w;
    }
    t[58] = (u16)~sum;
}

static void first_piece(void)
{
    u32 longs = img_words >> 1;
    fd.phase = 0;
    fd.pos = DIR_WORDS / 2;
    if (fd.pos >= longs) {
        fd.phase = 1;
        fd.pos = 0;
        longs = DIR_WORDS / 2;
    }
    fd.n = longs - fd.pos;
    if (fd.n > LK_MAX)
        fd.n = LK_MAX;
}

/* the piece after the one answered. -> 0 when there is none */
static u32 next_piece(void)
{
    u32 end = fd.phase ? DIR_WORDS / 2 : img_words >> 1;
    fd.pos += fd.n;
    if (fd.pos >= end) {
        if (fd.phase)
            return 0;
        fd.phase = 1;
        fd.pos = 0;
        end = DIR_WORDS / 2;
    }
    fd.n = end - fd.pos;
    if (fd.n > LK_MAX)
        fd.n = LK_MAX;
    return 1;
}

static void fd_restart(void)
{
    fd.seq = next_seq();
    fd.frames = 0;
    fd.sum = 0;
    fd.ticks = 0;
    fd.state = FD_RESET;
}

static void fd_start(void)
{
    fd.state = FD_IDLE;
    fd.timeouts = 0;
    fd.tries = 0;
    fd.ticks = 0;
    if (img_words >= DIR_WORDS)
        fd.state = FD_WAITDSP;
}

void smps_frame(u32 tx_len, u32 tx_buf)
{
    u32 st = fd.state;
    u32 have, rseq, rframes, rsum, i, s;
    const u16 *p;
    if (st == FD_IDLE || st >= FD_DONE)
        return;
    if (tx_len != 0xa80 || tx_buf != 0x80005e60u)   /* the engine's frame only: the driver's other caller, the
                                                       test mode's handler, sends 0xa80 bytes of its own buffer */
        return;
    if (!(DSPI2_SR & (1u << 28)))
        return;
    have = REPLY[0] == LK_REPLY;
    rseq = REPLY[1];
    rframes = REPLY[2] | ((u32)REPLY[3] << 16);
    rsum = REPLY[4] | ((u32)REPLY[5] << 16);
    if (st == FD_WAITDSP) {
        if (!have)
            return;
        fd_restart();
        st = FD_RESET;
    }
    if (st == FD_RESET) {
        if (have && rseq == fd.seq && rframes == 0 && rsum == 0) {
            first_piece();
            fd.seq = next_seq();
            fd.ticks = 0;
            fd.state = st = FD_DATA;
        } else {
            put_tail(0, 0, 1);
        }
    } else if (st == FD_DATA && have && rseq == fd.seq) {
        p = img + 2 * fd.pos;
        s = fd.pos;
        for (i = 0; i < fd.n; i++)
            s += p[2 * i] | ((u32)p[2 * i + 1] << 16);
        fd.sum += s;
        fd.frames++;
        fd.ticks = 0;
        if (next_piece()) {
            fd.seq = next_seq();
        } else {
            fd.state = st = FD_VERIFY;
        }
    }
    if (st == FD_DATA)
        put_tail(fd.pos, fd.n, 0);
    if (st == FD_VERIFY) {
        if (have && rframes == fd.frames && rsum == fd.sum) {
            fd.state = FD_DONE;
            return;
        }
    }
    if (++fd.ticks > 48) {
        fd.ticks = 0;
        if (st == FD_VERIFY) {
            if (++fd.tries >= 3)
                fd.state = FD_FAILED;
            else
                fd_restart();
        } else if (++fd.timeouts >= 16) {
            fd.state = FD_FAILED;
        }
    }
}

/* --- the +Drive --- */
static u8 hdr[512];

static void put32(u8 *p, u32 v)
{
    p[0] = (u8)(v >> 24);
    p[1] = (u8)(v >> 16);
    p[2] = (u8)(v >> 8);
    p[3] = (u8)v;
}

static u32 get32(const u8 *p)
{
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
}

static u32 sum_words(u32 n)
{
    u32 s = 0, i;
    for (i = 0; i < n; i++)
        s += img[i];
    return s;
}

static int32_t card_save(void)
{
    u32 bytes = (img_words * 2 + 511) & ~511u;
    u32 off, n, i;
    int32_t r;
    for (i = 0; i < 512; i++)
        hdr[i] = 0;
    r = fw_card_write(SECTOR0, 512, hdr);
    for (off = 0; r == 0 && off < bytes; off += n) {
        n = bytes - off;
        if (n > 0x8000)
            n = 0x8000;
        r = fw_card_write(SECTOR0 + 1 + (off >> 9), n, (const u8 *)img + off);
    }
    if (r != 0)
        return r;
    hdr[0] = 'D';
    hdr[1] = 'W';
    hdr[2] = 'S';
    hdr[3] = '1';
    put32(hdr + 4, VERSION);
    put32(hdr + 8, img_words);
    put32(hdr + 12, img_sum);
    return fw_card_write(SECTOR0, 512, hdr);
}

static int32_t card_load(void)
{
    u32 words, bytes, off, n;
    int32_t r = fw_card_read(SECTOR0, 512, hdr);
    img_words = 0;
    if (r != 0)
        return r;
    if (hdr[0] != 'D' || hdr[1] != 'W' || hdr[2] != 'S' || hdr[3] != '1' || get32(hdr + 4) != VERSION)
        return 1;
    words = get32(hdr + 8);
    if (words < DIR_WORDS || words > CAP_WORDS || (words & 1))
        return 1;
    bytes = (words * 2 + 511) & ~511u;
    for (off = 0; off < bytes; off += n) {
        n = bytes - off;
        if (n > 0x8000)
            n = 0x8000;
        r = fw_card_read(SECTOR0 + 1 + (off >> 9), n, (u8 *)img + off);
        if (r != 0)
            return r;
    }
    if (sum_words(words) != get32(hdr + 12))
        return 1;
    img_sum = get32(hdr + 12);
    img_words = words;
    return 0;
}

void smps_card_ready(int32_t status)
{
    card_result = status ? status : card_load();
    if (card_result == 0)
        fd_start();
}

/* --- USB --- */
static u8 out[64];
static u8 plain[240];

static void reply(u32 cmd, u32 status, const u8 *body, u32 n)
{
    u32 k = 0, i, j;
    u8 hi;
    out[k++] = 0xF0;
    out[k++] = 0x7D;
    out[k++] = 'D';
    out[k++] = 'W';
    out[k++] = 'S';
    out[k++] = (u8)(cmd | 0x40);
    out[k++] = (u8)status;
    for (i = 0; i < n; i += 7) {
        hi = 0;
        for (j = 0; j < 7 && i + j < n; j++)
            if (body[i + j] & 0x80)
                hi |= (u8)(0x40 >> j);
        out[k++] = hi;
        for (j = 0; j < 7 && i + j < n; j++)
            out[k++] = body[i + j] & 0x7F;
    }
    out[k++] = 0xF7;
    fw_sysex_send(out, k, 0, 2);
}

static void reply_state(u32 cmd, u32 status)
{
    u8 b[24];
    b[0] = VERSION;
    b[1] = (u8)rx_on;
    b[2] = (u8)fd.state;
    b[3] = (u8)card_result;
    put32(b + 4, CAP_WORDS);
    put32(b + 8, img_words);
    put32(b + 12, rx_have);
    put32(b + 16, fd.frames);
    put32(b + 20, img_sum);
    reply(cmd, status, b, 24);
}

void smps_sysex(const u8 *m, u32 len, u32 source)
{
    u32 cmd, n = 0, i, j, off, words, status = S_OK;
    u8 hi;
    if (len < 7 || m[0] != 0xF0 || m[1] != 0x7D || m[2] != 'D' || m[3] != 'W' || m[4] != 'S' || m[len - 1] != 0xF7)
        return;
    if (!(source & 6))                      /* USB only (2, 4); DIN is 8, 16 */
        return;
    cmd = m[5];
    if (cmd > 0x3F)                         /* not a command of ours; its answer would hold a status byte */
        return;
    for (i = 6; i + 1 < len; i += 8) {
        hi = m[i];
        for (j = 1; j < 8 && i + j + 1 < len; j++) {
            if (n >= sizeof plain) {
                reply(cmd, S_BAD, 0, 0);
                return;
            }
            plain[n++] = (u8)(m[i + j] | ((hi & (0x40 >> (j - 1))) ? 0x80 : 0));
        }
    }
    if (cmd == C_HELLO || cmd == C_STATUS) {
        reply_state(cmd, S_OK);
    } else if (cmd == C_BEGIN) {
        words = n >= 4 ? get32(plain) : 0;
        if (words < DIR_WORDS || words > CAP_WORDS || (words & 1)) {
            status = S_BAD;
        } else {
            fd.state = FD_IDLE;
            img_words = 0;
            rx_total = words;
            rx_have = 0;
            rx_on = 1;
        }
        reply_state(cmd, status);
    } else if (cmd == C_WRITE) {
        off = n >= 4 ? get32(plain) : 0xffffffffu;
        words = n >= 4 ? (n - 4) >> 1 : 0;
        if (!rx_on || n < 6 || ((n - 4) & 1)) {
            status = S_BAD;
        } else if (off + words == rx_have && words <= rx_have) {
            ;                               /* the piece just taken, sent again */
        } else if (off != rx_have || off + words > rx_total) {
            status = S_ORDER;
        } else {
            for (i = 0; i < words; i++)
                img[off + i] = (u16)((plain[4 + 2 * i] << 8) | plain[5 + 2 * i]);
            rx_have = off + words;
        }
        reply_state(cmd, status);
    } else if (cmd == C_END) {
        if (!rx_on || n < 4 || rx_have != rx_total) {
            status = S_ORDER;
        } else if (sum_words(rx_total) != get32(plain)) {
            status = S_SUM;
        } else {
            rx_on = 0;
            img_sum = get32(plain);
            img_words = rx_total;
            card_result = card_save();
            if (card_result != 0)
                status = S_CARD;
            fd_start();                     /* the DSP gets it even if the +Drive refused it */
        }
        reply_state(cmd, status);
    } else if (cmd == C_CLEAR) {
        fd.state = FD_IDLE;
        rx_on = 0;
        img_words = 0;
        img_sum = 0;
        for (i = 0; i < 512; i++)
            hdr[i] = 0;
        card_result = fw_card_write(SECTOR0, 512, hdr);
        if (card_result != 0)
            status = S_CARD;
        reply_state(cmd, status);
    } else {
        reply(cmd, S_BAD, 0, 0);
    }
}
