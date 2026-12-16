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
 * 4. 0.2, the memory check (dn2-cfw notes/SMP2-large-pool-probe.md; the DSP must be SM2A, whose link takes a 32-bit
 *    word index and read frames): PROBE (body 1) starts it, PROBE (no body) asks how it stands. Eleven areas of
 *    16 KB in the DSP's upper DDR, where a large pool would live (0x84000000-0x9D000000): one reference address,
 *    the same address with each of the bits 20..28 turned over, and the last 16 KB of the range. Each is filled
 *    with words of its own through the link; when all are written, all are read back by the DSP, which adds what it
 *    finds to its sum as it adds what it writes; the sum it answers is compared after every frame. An address bit
 *    that does nothing makes two areas one place, and the one written first then reads wrong: the check fails
 *    (after eight answers in a row that do not fit) and names the area. It starts only from the page, never by itself, and not while a transfer or a feed runs; a
 *    failed check holds every later feed until the power goes. It leaves the pool's own 224 KB alone.
 *    CLEAR now also has the DSP forget its pool at once (the pool of SM2A is not zeroed at power-on).
 * 5. 0.3, for the code-place probe (dn2-cfw notes/SMP2-large-pool-probe.md 8; the DSP must be SM3A, whose link
 *    takes peek and call frames): X over USB, three things the Samples page asks for and one frame interrupt does:
 *    peek (the sum of up to 12 words at a DSP address), call (a DSP routine by its address, with an argument; what
 *    it returns), and scan (a range read 12 words a frame, expected to hold zeros: it ends at the first words that
 *    do not). An answer is taken when two frames in a row show it. X (no body) asks how it stands. Not while a
 *    transfer, a feed, a memory check or another X runs. The mod only relays: which addresses are read and which
 *    routines are called is the page's business. For a test build on the owner's unit only.
 *    Three more for that page, all of them reading only: SINK (any message: its length and the sum of its bytes
 *    come back; the page times these to learn how long a message the OS delivers and how fast), CFPEEK (up to 48
 *    bytes of the ColdFire's own memory, as bytes, 16-bit or 32-bit reads) and CARD (one +Drive sector read with
 *    the stock driver into a buffer of its own; 40 of its bytes from an offset, with the sector's sum).
 * 6. 0.4, for dn2-cfw's SM04 (notes/SMP6-sample-page-and-one-build.md; the DSP must be SM4A, which answers with a
 *    magic of its own; with any other DSP this version only stores):
 *    - the image is the engine's 'DWS2' pool (dn2-cfw tools/dspsplice/src/smp/smp_eng.h: a directory of up to 64
 *      samples with names, 1,028 16-bit words, then the frames), at most 16 MB, held in a region of the DDR the
 *      device profile leaves to mods (0x46800000, claimed in mod.json) instead of the linker's megabyte; the
 *      +Drive header is 'DWS2', version 2 (an image of 0.1 to 0.3 on the card is not read). sample-machine 0.2
 *      reads the sample names from the same region. The feed's word index is 32 bits wide (word 28 its high half);
 *    - SAMPLE's knobs reach the DSP unsmoothed: stock smooths every word of every voice's row on its way into the
 *      frame (0x400db28e: one pole, 3 % a block), so a sample choice or a start point would glide from whatever the
 *      voice slot held before. For each voice slot whose machine is 5 the frame's eight words of SYN slots 25..32
 *      are written again from the raw row (0x80003b12 + 0xca v + 2 k), every frame, before the driver takes it;
 *    - X knows a fourth operation, arm: the engine copy at a code address starts to play type 5 (address 0: none);
 *    - the memory check reads back with peeks (SM4A's link has no read frame of SM2A's kind), and, since one of its
 *      areas (0x84080000) now lies inside the pool, a check that passed is followed by a feed of the image held.
 * 7. 0.5, for dn2-cfw's SM05 (notes/SMP7-engine-home-and-fast-link.md; the DSP must be SM5A, whose engine plays from
 *    power-on and whose link builds no call or arm frame):
 *    - X no longer sends a call or an arm (refused here as well); two new operations, LP on and LP off, have the DSP
 *      turn link port 0 on as a receiver (its DMA writing what arrives to the pool's range at a word index, as many
 *      words as asked) and off again;
 *    - LP (command 12), the ColdFire's half of the Digitakt's page link: stock 1.12 sets the Rapid GPIO block up at
 *      start-up (0x400cf618: bits 15-8 data out, bit 7 the clock out, bit 0 the receiver's ready in) and never uses
 *      it. LP with a count and a seed sends that many words of a known pattern (lp_word), 512 a frame, in the frame
 *      interrupt: for each word it waits for ready (a bounded number of reads; if ready does not come, it tries
 *      again next frame, and after 1,500 such frames in a row, about a second, it stops), then puts the four bytes on bits 15-8, low
 *      byte first, each with the clock high and then low (the receiver latches on the falling edge), as stock's own
 *      sender 0x400cf2dc does; stock's waits for ready without end, so it is never called. LP (no body) asks how it
 *      stands, LP 2 stops it. Not while a transfer, a feed, a check or an X runs, and none of those while it runs;
 *    - WRITE takes pieces of up to 7,000 words (the OS delivers messages of 16 KB to the router: SM04's readings).
 */
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

extern unsigned char fw_sysex_send(const void *data, unsigned length, const void *abort, unsigned port);
extern int32_t fw_card_read(u32 sector, u32 bytes, void *buf);
extern int32_t fw_card_write(u32 sector, u32 bytes, const void *buf);

#define CAP_WORDS 0x800000u                 /* SMP2_POOL_BYTES / 2: 16 MB */
#define DIR_WORDS 1028u                     /* 2 x SMP2_DIR_WORDS */
#define LK_MAGIC 0xD5A1u
#define LK_REPLY 0xD5A4u                    /* 0.4: SM4A's answer (SMP_LK_REPLY4) */
#define LK_MAX 12u                          /* pool words a frame */
#define SECTOR0 0x7c0000u
#define VERSION 2u                          /* the +Drive header's */
#define PROTO 5u                            /* what HELLO answers: 2 knows PROBE, 3 knows X, 4 the 'DWS2' image and arm,
                                               5 LP and long WRITEs, no call or arm */

enum { FD_IDLE, FD_WAITDSP, FD_RESET, FD_DATA, FD_VERIFY, FD_DONE, FD_FAILED };
enum { S_OK, S_BAD, S_ORDER, S_SUM, S_CARD, S_BUSY };
enum { C_HELLO = 1, C_BEGIN, C_WRITE, C_END, C_STATUS, C_CLEAR, C_PROBE, C_X, C_SINK, C_CFPEEK, C_CARD, C_LP };

#define img ((u16 *)0x46800000u)            /* 0.4: the image, in the region mod.json claims (16 MB) */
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
    u32 only_reset;                         /* 0.2: CLEAR's feed: the reset frame and nothing more */
} fd;

/* 0.2: the memory check. Its areas as 32-bit word indices from the pool's start, 0x84000000 */
enum { PB_IDLE, PB_WAITDSP, PB_WRITE, PB_READ, PB_PASS, PB_FAIL, PB_SILENT };
#define PB_BASE 0x84000000u
#define PB_REF 0x8C080000u
#define PB_AREAS 11u
#define PB_WORDS 4096u                      /* 16 KB an area */
static volatile struct {
    u32 state;
    u32 area, off, n;                       /* the frame being sent: its area, the word in it, the count */
    u32 frames, sum;                        /* what the DSP's answer must show once it takes this frame */
    u32 done;                               /* frames answered */
    u32 ticks, timeouts;
    u32 got;                                /* the DSP's sum when it failed */
    u32 bad;                                /* frames in a row whose answer did not fit */
} pb;
#define PB_BAD 8u                           /* that many in a row end the check as failed: one answer read while
                                               the DSP was writing it must not */

/* 0.3: X, one exchange with the DSP or a scan */
enum { XS_IDLE, XS_WAITDSP, XS_RUN, XS_DONE, XS_FOUND, XS_REFUSED, XS_SILENT };
enum { X_PEEK = 1, X_CALL, X_SCAN, X_ARM, X_LPON, X_LPOFF };
static volatile struct {
    u32 state;
    u32 op;
    u32 addr, n;                            /* the frame being sent: where, how many words (a call: its argument) */
    u32 fn;                                 /* a call's routine */
    u32 left;                               /* a scan: words after this frame */
    u32 frames, sum;                        /* the DSP's counters before this frame */
    u32 seen, same;                         /* the sum last seen with this frame's sequence, frames in a row */
    u32 value;                              /* the answer: what the frame added to the DSP's sum */
    u32 done;                               /* frames answered */
    u32 ticks, timeouts;
} xs;

static u32 pb_addr(u32 a)
{
    if (a == 0)
        return PB_REF;
    if (a <= 9)
        return PB_REF ^ (1u << (19 + a));   /* bits 20..28 */
    return 0x9D000000u - 4 * PB_WORDS;
}

static u32 pb_word(u32 a, u32 i)
{
    return ((a + 1) * 0x01000193u + i) * 0x9E3779B1u ^ 0x5A5AA5A5u;
}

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
    u32 sum = LK_MAGIC + fd.seq + (idx & 0xffffu) + n + (idx >> 16);
    u32 i, w;
    t[0] = LK_MAGIC;
    t[2] = (u16)fd.seq;
    t[4] = (u16)idx;
    t[6] = (u16)n;
    t[56] = (u16)(idx >> 16);               /* 0.4: the index's high half */
    for (i = 0; i < 2 * LK_MAX; i++) {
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

/* 0.2: a frame of the memory check: the area's words from off, written, or (rd) read back by the DSP. -> what the
   frame adds to the DSP's sum when the memory holds what was written */
static u32 put_probe(u32 a, u32 off, u32 n, u32 rd)
{
    volatile u16 *t = TAIL;
    u32 idx = rd ? pb_addr(a) + 4 * off     /* 0.4: read back with a peek at the address */
                 : ((pb_addr(a) - PB_BASE) >> 2) + off;
    u32 cnt = n | (rd ? 0x8000u : 0);
    u32 sum = LK_MAGIC + fd.seq + (idx & 0xffffu) + cnt + (idx >> 16);
    u32 add = rd ? 0 : idx, i, x;
    t[0] = LK_MAGIC;
    t[2] = (u16)fd.seq;
    t[4] = (u16)idx;
    t[6] = (u16)cnt;
    for (i = 0; i < LK_MAX; i++) {
        x = i < n ? pb_word(a, off + i) : 0;
        if (i < n)
            add += x;
        if (rd)
            x = 0;
        t[8 + 4 * i] = (u16)x;
        t[10 + 4 * i] = (u16)(x >> 16);
        sum += (x & 0xffffu) + (x >> 16);
    }
    t[56] = (u16)(idx >> 16);
    t[58] = (u16)~sum;
    return add;
}

/* 0.3: X's frame: a peek of xs.n words at xs.addr, or a call of xs.fn with the argument xs.addr */
static void put_x(void)
{
    volatile u16 *t = TAIL;
    u32 a = xs.addr, call = xs.op >= X_LPON;            /* 0.5: a command frame: LP on (4) or off (5) */
    u32 w3 = call ? 0 : (0x8000u | xs.n);
    u32 w4 = xs.op == X_LPON ? 4u : xs.op == X_LPOFF ? 5u : 0, fn = xs.op == X_LPON ? xs.fn : 0;
    u32 sum = LK_MAGIC + fd.seq + (a & 0xffffu) + w3 + w4 + (fn & 0xffffu) + (fn >> 16) + (a >> 16);
    u32 i;
    t[0] = LK_MAGIC;
    t[2] = (u16)fd.seq;
    t[4] = (u16)a;
    t[6] = (u16)w3;
    t[8] = (u16)w4;
    t[10] = 0;
    t[12] = (u16)fn;
    t[14] = (u16)(fn >> 16);
    for (i = 8; i < 28; i++)
        t[2 * i] = 0;
    t[56] = (u16)(a >> 16);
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
    fd.only_reset = 0;
    if (pb.state == PB_FAIL)                /* 0.2: nothing more into a memory that failed its check */
        return;
    if (pb.state != PB_PASS)
        pb.state = PB_IDLE;
    xs.state = XS_IDLE;
    if (img_words >= DIR_WORDS)
        fd.state = FD_WAITDSP;
}

/* 0.2: the DSP forgets its pool now (CLEAR): the reset frame alone */
static void fd_forget(void)
{
    fd.state = FD_IDLE;
    fd.timeouts = 0;
    fd.tries = 0;
    fd.ticks = 0;
    fd.only_reset = 1;
    fd.state = FD_WAITDSP;
}

/* 0.3: one frame of X, in the frame interrupt (the feed and the memory check are idle while it runs) */
static void xs_frame(u32 have, u32 rseq, u32 rframes, u32 rsum)
{
    u32 st = xs.state, d;
    if (st == XS_WAITDSP) {
        if (have) {
            xs.frames = rframes;
            xs.sum = rsum;
            fd.seq = rseq;
            fd.seq = next_seq();
            xs.same = 0;
            xs.ticks = 0;
            xs.state = XS_RUN;
            put_x();
            return;
        }
    } else if (have && rseq == fd.seq) {
        if (xs.same && rsum == xs.seen)
            xs.same++;
        else
            xs.same = 1;
        xs.seen = rsum;
        if (xs.same < 2)
            return;
        d = rsum - xs.sum;
        xs.value = d;
        if (rframes != xs.frames + 1) {     /* the DSP took the sequence but not the frame */
            xs.state = XS_REFUSED;
            return;
        }
        xs.done++;
        if (xs.op != X_SCAN) {
            xs.state = XS_DONE;
            return;
        }
        if (d != 0) {
            xs.state = XS_FOUND;
            return;
        }
        if (xs.left == 0) {
            xs.state = XS_DONE;
            return;
        }
        xs.addr += 4 * xs.n;
        xs.n = xs.left > LK_MAX ? LK_MAX : xs.left;
        xs.left -= xs.n;
        xs.frames = rframes;
        xs.sum = rsum;
        fd.seq = next_seq();
        xs.same = 0;
        xs.ticks = 0;
        put_x();
        return;
    } else {
        put_x();                            /* the same frame again until it is answered */
    }
    if (++xs.ticks > 48) {
        xs.ticks = 0;
        if (++xs.timeouts >= 16)
            xs.state = XS_SILENT;
    }
}

static void pb_next(void)
{
    pb.n = PB_WORDS - pb.off;
    if (pb.n > LK_MAX)
        pb.n = LK_MAX;
}

/* 0.2: one frame of the memory check, in the frame interrupt (the feed is idle while it runs) */
static void pb_frame(u32 have, u32 rseq, u32 rframes, u32 rsum)
{
    u32 st = pb.state, rd;
    if (st == PB_WAITDSP) {
        if (have) {                         /* from where the DSP's counters stand now */
            pb.frames = rframes;
            pb.sum = rsum;
            pb.area = 0;
            pb.off = 0;
            pb.done = 0;
            pb_next();
            fd.seq = rseq;
            fd.seq = next_seq();
            pb.ticks = 0;
            pb.state = st = PB_WRITE;
            pb.sum += put_probe(0, 0, pb.n, 0);
            pb.frames++;
            return;
        }
    } else if (have && rseq == fd.seq) {
        if (rframes != pb.frames || rsum != pb.sum) {
            if (++pb.bad >= PB_BAD) {
                pb.got = rsum;
                pb.state = PB_FAIL;
            }
            return;
        }
        pb.bad = 0;
        pb.done++;
        pb.ticks = 0;
        pb.off += pb.n;
        if (pb.off >= PB_WORDS) {
            pb.off = 0;
            if (++pb.area >= PB_AREAS) {
                if (st == PB_READ) {
                    pb.state = PB_PASS;
                    /* 0.4 (the review of 2026-12-16): one of the check's areas, 0x84080000, lies inside the 16 MB
                       pool, so a check that ran after a feed has written over sample data: feed the image again */
                    if (img_words >= DIR_WORDS) {
                        fd.timeouts = 0;
                        fd.tries = 0;
                        fd.ticks = 0;
                        fd.only_reset = 0;
                        fd.state = FD_WAITDSP;
                    }
                    return;
                }
                pb.area = 0;
                pb.state = st = PB_READ;
            }
        }
        pb_next();
        fd.seq = next_seq();
        pb.sum += put_probe(pb.area, pb.off, pb.n, st == PB_READ);
        pb.frames++;
        return;
    } else {
        rd = st == PB_READ;
        put_probe(pb.area, pb.off, pb.n, rd);   /* the same frame again until it is answered */
    }
    if (++pb.ticks > 48) {
        pb.ticks = 0;
        if (++pb.timeouts >= 16)
            pb.state = PB_SILENT;
    }
}

/* 0.4: SAMPLE's knobs unsmoothed: for each voice slot of machine type 5, the frame's words of SYN slots 25..32 from
   the raw row (the header has why) */
#define FRAME16 ((volatile u16 *)0x80005e60u)
#define RAW16(v, k) (*(const volatile u16 *)(0x80003b12u + 0xcau * (v) + 2u * (k)))
static void knobs(void)
{
    volatile u16 *f = FRAME16;
    u32 v, k;
    for (v = 0; v < 16; v++)
        if (f[(0x94u >> 1) + v] == 5u)
            for (k = 0; k < 8; k++)
                f[((0xdau + 0x92u * v) >> 1) + k] = RAW16(v, 25u + k);
}

/* 0.5: LP, the ColdFire's half of the page link (the header, 7) */
#define RGPIO_DATA (*(volatile u16 *)0x8c000002u)
enum { LS_IDLE, LS_SEND, LS_DONE, LS_STALLED, LS_STOPPED };
#define LS_CHUNK 512u                       /* words a frame: 2 KB, about 3 MB/s at most at 1,500 frames a second */
#define LS_WAIT 2000u                       /* reads of the ready line before a word waits for the next frame */
#define LS_STALL 1500u                      /* frames in a row without ready: about a second, then it stops */
static volatile struct {
    u32 state;
    u32 count, sent, seed;
    u32 frames;                             /* frames it has sent in */
    u32 stalls, waited;                     /* frames that found no ready (in a row, in all) */
} ls;

static u32 lp_word(u32 seed, u32 i)
{
    return ((seed + i) * 0x9E3779B1u) ^ 0xA5A5A5A5u;
}

static void ls_frame(void)
{
    u32 i, t, w, k, b;
    ls.frames++;
    for (i = 0; i < LS_CHUNK && ls.sent < ls.count; i++) {
        for (t = LS_WAIT; t != 0 && !(RGPIO_DATA & 1u); t--)
            ;
        if (t == 0) {
            ls.waited++;
            if (++ls.stalls >= LS_STALL)
                ls.state = LS_STALLED;
            return;
        }
        ls.stalls = 0;
        w = lp_word(ls.seed, ls.sent);
        for (k = 0; k < 4; k++) {
            b = (w >> (8 * k)) & 0xffu;
            RGPIO_DATA = (u16)((b << 8) | 0x80u);
            RGPIO_DATA = (u16)(b << 8);
        }
        ls.sent++;
    }
    if (ls.sent >= ls.count)
        ls.state = LS_DONE;
}

void smps_frame(u32 tx_len, u32 tx_buf)
{
    u32 st = fd.state;
    u32 have, rseq, rframes, rsum, i, s;
    const u16 *p;
    u32 probing = pb.state >= PB_WAITDSP && pb.state <= PB_READ;
    u32 xing = xs.state == XS_WAITDSP || xs.state == XS_RUN;
    if (tx_len == 0xa80 && tx_buf == 0x80005e60u) {
        knobs();
        if (ls.state == LS_SEND)
            ls_frame();
    }
    if ((st == FD_IDLE || st >= FD_DONE) && !probing && !xing)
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
    if (st == FD_IDLE || st >= FD_DONE) {
        if (probing)
            pb_frame(have, rseq, rframes, rsum);
        else
            xs_frame(have, rseq, rframes, rsum);
        return;
    }
    if (st == FD_WAITDSP) {
        if (!have)
            return;
        fd_restart();
        st = FD_RESET;
    }
    if (st == FD_RESET) {
        if (have && rseq == fd.seq && rframes == 0 && rsum == 0) {
            if (fd.only_reset) {
                fd.state = FD_IDLE;
                return;
            }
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
    hdr[3] = '2';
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
    if (hdr[0] != 'D' || hdr[1] != 'W' || hdr[2] != 'S' || hdr[3] != '2' || get32(hdr + 4) != VERSION)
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
    else
        img[0] = img[1] = 0;                /* 0.4: the region holds noise at power-on: no directory for the names */
}

/* --- USB --- */
static u8 out[64];
static u8 plain[14336];                    /* 0.5: a WRITE of up to 7,000 words (16 KB on the wire) */
static u8 cbuf[512];                        /* 0.3: CARD's sector */
static u32 cbuf_sector = 0xffffffffu;
static int32_t cbuf_result;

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

/* 0.2: how the memory check stands: its state, the area it is at (or failed in), the pass (0 writing, 1 reading),
   frames answered and in all, the failing area's address, the sum expected and the DSP's */
static void reply_probe(u32 status)
{
    u8 b[24];
    u32 st = pb.state, a = pb.area, half = PB_AREAS * ((PB_WORDS + LK_MAX - 1) / LK_MAX);
    if (a >= PB_AREAS)
        a = PB_AREAS - 1;
    b[0] = (u8)st;
    b[1] = (u8)a;
    b[2] = (u8)(pb.done >= half);           /* the second pass: reading back */
    b[3] = (u8)PB_AREAS;
    put32(b + 4, pb.done);
    put32(b + 8, 2 * half);
    put32(b + 12, pb_addr(a) + 4 * pb.off);
    put32(b + 16, pb.sum);
    put32(b + 20, pb.got);
    reply(C_PROBE, status, b, 24);
}

/* 0.3: how X stands: its state and what was asked, frames answered, the address it is at (a scan: where the words
   that are not zero begin), the value (what the last frame added to the DSP's sum), words still to scan */
static void reply_x(u32 status)
{
    u8 b[24];
    b[0] = (u8)xs.state;
    b[1] = (u8)xs.op;
    b[2] = (u8)xs.n;
    b[3] = 0;
    put32(b + 4, xs.done);
    put32(b + 8, xs.addr);
    put32(b + 12, xs.value);
    put32(b + 16, xs.left);
    put32(b + 20, xs.fn);
    reply(C_X, status, b, 24);
}

static void reply_state(u32 cmd, u32 status)
{
    u8 b[24];
    b[0] = PROTO;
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
    u32 cmd, n = 0, i, j, off, words, status = S_OK, st;
    u8 hi;
    if (len < 7 || m[0] != 0xF0 || m[1] != 0x7D || m[2] != 'D' || m[3] != 'W' || m[4] != 'S' || m[len - 1] != 0xF7)
        return;
    if (!(source & 6))                      /* USB only (2, 4); DIN is 8, 16 */
        return;
    cmd = m[5];
    if (cmd > 0x3F)                         /* not a command of ours; its answer would hold a status byte */
        return;
    if (cmd == C_SINK) {                    /* 0.3: any length: the message's length and the sum of its bytes */
        u8 b[8];
        j = 0;
        for (i = 0; i < len; i++)
            j += m[i];
        put32(b, len);
        put32(b + 4, j);
        reply(cmd, S_OK, b, 8);
        return;
    }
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
        } else if (ls.state == LS_SEND) {
            status = S_BUSY;                /* 0.5 */
        } else {
            fd.state = FD_IDLE;
            img_words = 0;
            img[0] = img[1] = 0;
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
        img[0] = img[1] = 0;
        for (i = 0; i < 512; i++)
            hdr[i] = 0;
        card_result = fw_card_write(SECTOR0, 512, hdr);
        if (card_result != 0)
            status = S_CARD;
        fd_forget();
        reply_state(cmd, status);
    } else if (cmd == C_PROBE) {
        if (n >= 1 && plain[0] == 1) {
            st = fd.state;
            if (rx_on || (st != FD_IDLE && st < FD_DONE) || (pb.state >= PB_WAITDSP && pb.state <= PB_READ)
                || xs.state == XS_WAITDSP || xs.state == XS_RUN || ls.state == LS_SEND) {
                status = S_BUSY;
            } else {
                pb.timeouts = 0;
                pb.ticks = 0;
                pb.done = 0;
                pb.got = 0;
                pb.bad = 0;
                pb.area = 0;
                pb.off = 0;
                pb.state = PB_WAITDSP;
            }
        }
        reply_probe(status);
    } else if (cmd == C_CFPEEK) {
        /* body: an address, a width (1, 2 or 4 bytes a read), a count; at most 48 bytes in all */
        u8 b[48];
        const volatile u8 *a8;
        off = n >= 6 ? get32(plain) : 0;
        j = n >= 6 ? plain[4] : 0;
        words = n >= 6 ? plain[5] : 0;
        if ((j != 1 && j != 2 && j != 4) || words < 1 || j * words > 48 || (off & (j - 1))) {
            reply(cmd, S_BAD, 0, 0);
        } else {
            for (i = 0; i < words; i++) {
                a8 = (const volatile u8 *)(off + j * i);
                if (j == 1) {
                    b[i] = *a8;
                } else if (j == 2) {
                    st = *(const volatile u16 *)a8;
                    b[2 * i] = (u8)(st >> 8);
                    b[2 * i + 1] = (u8)st;
                } else {
                    put32(b + 4 * i, *(const volatile u32 *)a8);
                }
            }
            reply(cmd, S_OK, b, j * words);
        }
    } else if (cmd == C_CARD) {
        /* body: a sector, an offset in it (0..472): the read's result, the sector's byte sum, 40 bytes from there */
        u8 b[48];
        off = n >= 6 ? get32(plain) : 0;
        words = n >= 6 ? ((u32)plain[4] << 8) | plain[5] : 0;
        if (n < 6 || words > 472) {
            reply(cmd, S_BAD, 0, 0);
        } else {
            if (off != cbuf_sector) {
                cbuf_result = fw_card_read(off, 512, cbuf);
                cbuf_sector = cbuf_result == 0 ? off : 0xffffffffu;
            }
            j = 0;
            for (i = 0; i < 512; i++)
                j += cbuf[i];
            put32(b, (u32)cbuf_result);
            put32(b + 4, j);
            for (i = 0; i < 40; i++)
                b[8 + i] = cbuf[words + i];
            reply(cmd, cbuf_result == 0 ? S_OK : S_CARD, b, 48);
        }
    } else if (cmd == C_X) {
        /* body: the operation, then three 32-bit numbers: peek: address, words (1..12); scan: address, words;
           0.5: LP on: the pool word index the port's DMA writes to, 0, the words (1..0x40000); LP off. Call and arm
           (0.3, 0.4) are refused */
        if (n >= 13) {
            st = fd.state;
            i = get32(plain + 5);
            if (rx_on || (st != FD_IDLE && st < FD_DONE) || (pb.state >= PB_WAITDSP && pb.state <= PB_READ)
                || xs.state == XS_WAITDSP || xs.state == XS_RUN || ls.state == LS_SEND) {
                status = S_BUSY;
            } else if (plain[0] < X_PEEK || plain[0] > X_LPOFF || plain[0] == X_CALL || plain[0] == X_ARM
                       || (plain[0] == X_PEEK && (i < 1 || i > LK_MAX))
                       || (plain[0] == X_SCAN && i < 1)
                       || (get32(plain + 1) & 3u && (plain[0] == X_PEEK || plain[0] == X_SCAN))) {
                status = S_BAD;
            } else {
                xs.op = plain[0];
                xs.addr = get32(plain + 1);
                xs.fn = get32(plain + 9);
                xs.left = 0;
                xs.n = i;
                if (plain[0] == X_SCAN) {
                    xs.n = i > LK_MAX ? LK_MAX : i;
                    xs.left = i - xs.n;
                }
                if (plain[0] >= X_LPON)
                    xs.n = 0;
                xs.done = 0;
                xs.value = 0;
                xs.timeouts = 0;
                xs.ticks = 0;
                xs.state = XS_WAITDSP;
            }
        }
        reply_x(status);
    } else if (cmd == C_LP) {
        /* 0.5. body: 1, words (1..0x40000), seed: start; 2: stop; none: how it stands */
        if (n >= 9 && plain[0] == 1) {
            st = fd.state;
            words = get32(plain + 1);
            if (rx_on || (st != FD_IDLE && st < FD_DONE) || (pb.state >= PB_WAITDSP && pb.state <= PB_READ)
                || xs.state == XS_WAITDSP || xs.state == XS_RUN || ls.state == LS_SEND) {
                status = S_BUSY;
            } else if (words < 1 || words > 0x40000u) {
                status = S_BAD;
            } else {
                ls.count = words;
                ls.seed = get32(plain + 5);
                ls.sent = 0;
                ls.frames = 0;
                ls.stalls = 0;
                ls.waited = 0;
                ls.state = LS_SEND;
            }
        } else if (n >= 1 && plain[0] == 2) {
            if (ls.state == LS_SEND)
                ls.state = LS_STOPPED;
        }
        {
            u8 b[24];
            put32(b, ((u32)(u8)ls.state << 24) | (RGPIO_DATA & 0xffffu));
            put32(b + 4, ls.count);
            put32(b + 8, ls.sent);
            put32(b + 12, ls.frames);
            put32(b + 16, ls.waited);
            put32(b + 20, ls.seed);
            reply(cmd, status, b, 24);
        }
    } else {
        reply(cmd, S_BAD, 0, 0);
    }
}
