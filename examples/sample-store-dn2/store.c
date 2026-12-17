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
 * 8. 0.6, for dn2-cfw's SM06 (notes/SMP8-400mb-streaming-design.md; the DSP must be SM6A): the pool goes to the DSP over
 *    the page link, and the image is no longer held in RAM, so it may be as large as the link's span (400 MB):
 *    - the +Drive holds 'DWS3' (version 3): the header at 0x7c0000 (magic, version, words, sum, flags), the image
 *      from the next sector in the DSP's own byte order (the pool's bytes as they lie in its memory). BEGIN clears
 *      the header; each WRITE (whole sectors, 6,144 words, but the last) goes straight to its sectors; END checks the
 *      sum and writes the header. Only the directory stays in RAM (0x46800000, for sample-machine's names);
 *    - the load (the frame interrupt's steps, our loader task's reads and sends): reset; LP on for the whole image
 *      (the DSP writes back and invalidates its DM cache first); the task marks the header "loading", reads the
 *      image in 64 KiB pieces and sends them over the Rapid GPIO with a bounded wait for ready (the first two words
 *      as zeros, so the engine plays nothing meanwhile); the DMA's count read until it is 0; LP off (the cache again);
 *      the first two words through the link; the DSP's verify, its sum compared with the header's; the task clears
 *      the "loading" mark. At power-on, a header still marked "loading" (a load that did not end: the power went, or
 *      the DSP stopped) is not loaded by itself: the page's Load starts it (the boot guard);
 *    - the loader task is ours, priority 2 (as stock's BgWorker; the UI is 6, MIDI 7), created by the card-ready
 *      hook in the init task, as stock creates its own; it sleeps on a semaphore the frame interrupt gives;
 *    - LOAD (command 13): how the load stands; LOAD 1 starts one.
 */
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

extern unsigned char fw_sysex_send(const void *data, unsigned length, const void *abort, unsigned port);
extern int32_t fw_card_read(u32 sector, u32 bytes, void *buf);
extern int32_t fw_card_write(u32 sector, u32 bytes, const void *buf);
extern void fw_task_create(void *tcb, void (*entry)(void), u32 prio, void *stack, u32 size);
extern void fw_task_resume(void *tcb);
extern void fw_sem_init(void *sem, u32 count);
extern void fw_sem_take(void *sem);
extern void fw_sem_give(void *sem);

#define CAP_WORDS 0x0C800000u               /* 0.6: the link's span, 0x84000000-0x9D000000: 400 MB */
#define DIR_WORDS 1028u                     /* 2 x SMP2_DIR_WORDS */
#define LK_MAGIC 0xD5A1u
#define LK_REPLY 0xD5A4u                    /* 0.4: SM4A's answer (SMP_LK_REPLY4) */
#define LK_MAX 12u                          /* pool words a frame */
#define SECTOR0 0x7c0000u
#define VERSION 3u                          /* the +Drive header's: 'DWS3' (0.6) */
#define PROTO 6u                            /* what HELLO answers: 2 knows PROBE, 3 knows X, 4 the 'DWS2' image and arm,
                                               5 LP and long WRITEs, no call or arm, 6 'DWS3' and the load over the link */

enum { FD_IDLE, FD_WAITDSP, FD_RESET, FD_DATA, FD_VERIFY, FD_DONE, FD_FAILED };
enum { S_OK, S_BAD, S_ORDER, S_SUM, S_CARD, S_BUSY };
enum { C_HELLO = 1, C_BEGIN, C_WRITE, C_END, C_STATUS, C_CLEAR, C_PROBE, C_X, C_SINK, C_CFPEEK, C_CARD, C_LP, C_LOAD };

#define img ((u16 *)0x46800000u)            /* 0.4: the image, in the region mod.json claims (16 MB) */
static u32 img_words;                       /* the image held (0: none) */
static u32 img_sum;
static u32 rx_total, rx_have, rx_on, rx_sum;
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

/* --- 0.6: the load over the page link (the header, 8) --- */
enum { LD_IDLE, LD_WAITDSP, LD_RESET, LD_LPON, LD_STREAM, LD_DRAIN, LD_LPOFF, LD_MAGIC, LD_VERIFY, LD_DONE, LD_FAILED,
       LD_HELD, LD_FORGET };
#define LP_ON 0x4E4F504Cu                   /* what the DSP adds for LP on, LP off (smp_voice.h) */
#define LP_OFF 0x46504C00u
static volatile struct {
    u32 state;
    u32 frames, sum;                        /* the DSP's counters once the frame in flight is taken */
    u32 base;                               /* its sum before that frame (a peek's or the verify's value is the rest) */
    u32 ticks, timeouts, tries;
    u32 job;                                /* for the task: 1 load the image, 2 clear the "loading" mark */
    u32 streamed;                           /* set by the task: 1 sent, 2 failed */
    u32 bytes, sent;                        /* the image's bytes; sent so far */
    u32 card_f, send_f, t0, total_f;        /* frames spent reading, sending; the load's start; its length */
    u32 vsum;                               /* the DSP's verify sum */
    u32 why;                                /* the step it failed in */
    int32_t err;                            /* a +Drive error */
} ld;
static volatile u32 frame_count;            /* the engine's frames, about 1,500 a second: the loader's clock */
static u32 ld_sem[2];                       /* the task's start signal {count, waiter} */

static u32 ld_busy(void)
{
    u32 st = ld.state;
    return st != LD_IDLE && st != LD_DONE && st != LD_FAILED && st != LD_HELD;
}

static void ld_start(void)
{
    ld.state = LD_IDLE;
    if (pb.state == PB_FAIL)                /* nothing into a memory that failed its check */
        return;
    if (pb.state != PB_PASS)
        pb.state = PB_IDLE;
    xs.state = XS_IDLE;
    if (img_words < DIR_WORDS)
        return;
    ld.timeouts = 0;
    ld.tries = 0;
    ld.ticks = 0;
    ld.streamed = 0;
    ld.why = 0;
    ld.err = 0;
    ld.sent = 0;
    ld.card_f = 0;
    ld.send_f = 0;
    ld.total_f = 0;
    ld.vsum = 0;
    ld.bytes = img_words * 2;
    ld.state = LD_WAITDSP;
}

/* the DSP forgets its pool now (CLEAR): the reset frame alone */
static void ld_forget(void)
{
    ld.timeouts = 0;
    ld.ticks = 0;
    ld.state = LD_FORGET;
}

/* a command frame: word 4 the command, words 2 and 28 the index, words 6 and 7 the count */
static void put_cmd(u32 cmd, u32 idx, u32 n)
{
    volatile u16 *t = TAIL;
    u32 sum = LK_MAGIC + fd.seq + (idx & 0xffffu) + cmd + (n & 0xffffu) + (n >> 16) + (idx >> 16);
    u32 i;
    t[0] = LK_MAGIC;
    t[2] = (u16)fd.seq;
    t[4] = (u16)idx;
    t[6] = 0;
    t[8] = (u16)cmd;
    t[10] = 0;
    t[12] = (u16)n;
    t[14] = (u16)(n >> 16);
    for (i = 8; i < 28; i++)
        t[2 * i] = 0;
    t[56] = (u16)(idx >> 16);
    t[58] = (u16)~sum;
}

/* a peek of one word at a DSP address: its value is added to the DSP's sum */
static void put_peek(u32 addr)
{
    volatile u16 *t = TAIL;
    u32 sum = LK_MAGIC + fd.seq + (addr & 0xffffu) + 0x8001u + (addr >> 16);
    u32 i;
    t[0] = LK_MAGIC;
    t[2] = (u16)fd.seq;
    t[4] = (u16)addr;
    t[6] = 0x8001u;
    for (i = 4; i < 28; i++)
        t[2 * i] = 0;
    t[56] = (u16)(addr >> 16);
    t[58] = (u16)~sum;
}

/* the frame of the step the load is at (a new one when fresh is set: next sequence, expected counters) */
static void ld_put(u32 fresh, u32 rframes, u32 rsum)
{
    u32 st = ld.state, w0, w1;
    if (fresh) {
        fd.seq = next_seq();
        ld.ticks = 0;
        ld.base = rsum;
        ld.frames = rframes + 1;
        ld.sum = rsum;
    }
    if (st == LD_RESET || st == LD_FORGET) {
        if (fresh) {
            ld.frames = 0;
            ld.sum = 0;
        }
        put_tail(0, 0, 1);
    } else if (st == LD_LPON) {
        if (fresh)
            ld.sum = rsum + LP_ON;
        put_cmd(4, 0, ld.bytes >> 2);
    } else if (st == LD_DRAIN) {
        put_peek(0x30FFF034u);              /* DMA30_XCNT_CUR: its value is the rest of the sum */
    } else if (st == LD_LPOFF) {
        if (fresh)
            ld.sum = rsum + LP_OFF;
        put_cmd(5, 0, 0);
    } else if (st == LD_MAGIC) {
        if (fresh) {
            w0 = img[0] | ((u32)img[1] << 16);
            w1 = img[2] | ((u32)img[3] << 16);
            ld.sum = rsum + w0 + w1;
        }
        put_tail(0, 2, 0);                  /* the directory's first two words, from the copy in RAM */
    } else if (st == LD_VERIFY) {
        put_cmd(6, 0, ld.bytes >> 2);
    }
}

static void ld_fail(u32 why)
{
    ld.why = why;
    ld.total_f = frame_count - ld.t0;
    ld.state = LD_FAILED;                   /* the "loading" mark stays: the next power-on does not load by itself */
}

/* one frame of the load, in the frame interrupt */
static void ld_frame(u32 have, u32 rseq, u32 rframes, u32 rsum)
{
    u32 st = ld.state, took;
    if (st == LD_WAITDSP) {
        if (!have)
            return;
        fd.seq = rseq;
        ld.t0 = frame_count;
        ld.state = st = LD_RESET;
        ld_put(1, rframes, rsum);
        return;
    }
    if (st == LD_STREAM) {
        if (ld.streamed == 1) {
            ld.state = LD_DRAIN;
            ld_put(1, rframes, rsum);
        } else if (ld.streamed == 2) {
            ld_fail(LD_STREAM);
        }
        return;
    }
    took = have && rseq == fd.seq && rframes == ld.frames;
    if (took && (st == LD_RESET || st == LD_FORGET)) {
        took = rsum == 0;
    } else if (took && (st == LD_LPON || st == LD_LPOFF || st == LD_MAGIC)) {
        if (rsum != ld.sum) {
            ld_fail(st);
            return;
        }
    }
    if (took) {
        ld.timeouts = 0;
        if (st == LD_FORGET) {
            ld.state = LD_IDLE;
            return;
        }
        if (st == LD_RESET) {
            ld.state = LD_LPON;
        } else if (st == LD_LPON) {
            ld.streamed = 0;
            ld.job = 1;
            ld.state = LD_STREAM;
            fw_sem_give(ld_sem);            /* the task reads and sends; this waits for it */
            return;
        } else if (st == LD_DRAIN) {
            if (rsum - ld.base != 0) {      /* words still to come: read the count again */
                if (++ld.tries > 1500) {
                    ld_fail(st);
                    return;
                }
                ld_put(1, rframes, rsum);
                return;
            }
            ld.state = LD_LPOFF;
        } else if (st == LD_LPOFF) {
            ld.state = LD_MAGIC;
        } else if (st == LD_MAGIC) {
            ld.state = LD_VERIFY;
        } else if (st == LD_VERIFY) {
            ld.vsum = rsum - ld.base;
            if (ld.vsum != img_sum) {
                ld_fail(st);
                return;
            }
            ld.total_f = frame_count - ld.t0;
            ld.job = 2;
            ld.state = LD_DONE;
            fw_sem_give(ld_sem);            /* the task clears the "loading" mark */
            return;
        }
        ld_put(1, rframes, rsum);
        return;
    }
    ld_put(0, rframes, rsum);               /* the same frame again until it is answered */
    if (++ld.ticks > (st == LD_VERIFY ? (ld.bytes >> 12) + 3000u : 48u)) {
        ld.ticks = 0;
        if (++ld.timeouts >= 16 || st == LD_VERIFY)
            ld_fail(st);
    }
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
                    if (img_words >= DIR_WORDS)
                        ld_start();         /* 0.6: over the page link */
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
    u32 have, rseq, rframes, rsum;
    u32 probing = pb.state >= PB_WAITDSP && pb.state <= PB_READ;
    u32 xing = xs.state == XS_WAITDSP || xs.state == XS_RUN;
    u32 loading = ld_busy();
    if (tx_len == 0xa80 && tx_buf == 0x80005e60u) {
        frame_count++;
        knobs();
        if (ls.state == LS_SEND)
            ls_frame();
    }
    if (!loading && !probing && !xing)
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
    if (loading)
        ld_frame(have, rseq, rframes, rsum);
    else if (probing)
        pb_frame(have, rseq, rframes, rsum);
    else
        xs_frame(have, rseq, rframes, rsum);
}

/* --- the +Drive --- */
static u8 hdr[512];                         /* the MIDI task's (END, CLEAR) */
static u8 hdr2[512];                        /* the loader task's */
#define LD_BUF ((u8 *)0x46810000u)          /* 0.6: 64 KiB in our region, 16-byte aligned: read without a copy */
#define WBUF ((u8 *)0x46820000u)            /* a WRITE's sectors in the pool's byte order (12 KiB) */
#define LD_STACK ((void *)0x46830000u)      /* the loader task's stack (8 KiB) and control block (0x54 bytes) */
#define LD_TCB ((void *)0x46832000u)
#define LD_STACK_BYTES 0x2000u
#define LD_PIECE 0x10000u                   /* a +Drive read */
#define LD_WAIT_FRAMES 1500u                /* a second without ready: the send has failed */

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

/* the +Drive header: 'DWS3', version, words, sum, flags (bit 0: loading) */
static int32_t hdr_write(u8 *h, u32 flags)
{
    u32 i;
    for (i = 0; i < 512; i++)
        h[i] = 0;
    if (img_words) {
        h[0] = 'D';
        h[1] = 'W';
        h[2] = 'S';
        h[3] = '3';
        put32(h + 4, VERSION);
        put32(h + 8, img_words);
        put32(h + 12, img_sum);
        put32(h + 16, flags);
    }
    return fw_card_write(SECTOR0, 512, h);
}

/* the directory from the +Drive into RAM, for the names (the image is in the pool's byte order) */
static int32_t dir_load(void)
{
    u32 i;
    int32_t r = fw_card_read(SECTOR0 + 1, (DIR_WORDS * 2 + 511) & ~511u, LD_BUF);
    if (r != 0)
        return r;
    for (i = 0; i < DIR_WORDS; i++)
        img[i] = (u16)(LD_BUF[2 * i] | (LD_BUF[2 * i + 1] << 8));
    return 0;
}

static void ld_yield(void)
{
    __asm__ __volatile__("trap #0");
}

/* the loader task's work: the image from the +Drive over the page link, 64 KiB a read */
static void ld_stream(void)
{
    u32 bytes = ld.bytes, off, n, i, k, t, t0;
    const u8 *b;
    int32_t r = hdr_write(hdr2, 1);         /* "loading": a load that does not end is not repeated at power-on */
    if (r != 0) {
        ld.err = r;
        ld.streamed = 2;
        return;
    }
    for (off = 0; off < bytes; off += n) {
        n = bytes - off;
        if (n > LD_PIECE)
            n = LD_PIECE;
        t = frame_count;
        r = fw_card_read(SECTOR0 + 1 + (off >> 9), (n + 511) & ~511u, LD_BUF);
        ld.card_f += frame_count - t;
        if (r != 0) {
            ld.err = r;
            ld.streamed = 2;
            return;
        }
        if (off == 0)                       /* the magic and the count as zeros: the engine plays nothing yet */
            for (i = 0; i < 8; i++)
                LD_BUF[i] = 0;
        t = frame_count;
        for (i = 0; i < n; i += 4) {
            if (!(RGPIO_DATA & 1u)) {
                t0 = frame_count;
                k = 0;
                while (!(RGPIO_DATA & 1u)) {
                    if (++k < 2000u)
                        continue;
                    k = 0;
                    ld_yield();
                    if (frame_count - t0 > LD_WAIT_FRAMES || ld.state != LD_STREAM) {
                        ld.streamed = 2;
                        return;
                    }
                }
            }
            b = LD_BUF + i;                 /* four bytes, the low one first, each latched on the clock's fall */
            RGPIO_DATA = (u16)((b[0] << 8) | 0x80u);
            RGPIO_DATA = (u16)(b[0] << 8);
            RGPIO_DATA = (u16)((b[1] << 8) | 0x80u);
            RGPIO_DATA = (u16)(b[1] << 8);
            RGPIO_DATA = (u16)((b[2] << 8) | 0x80u);
            RGPIO_DATA = (u16)(b[2] << 8);
            RGPIO_DATA = (u16)((b[3] << 8) | 0x80u);
            RGPIO_DATA = (u16)(b[3] << 8);
        }
        ld.send_f += frame_count - t;
        ld.sent = off + n;
        if (ld.state != LD_STREAM) {
            ld.streamed = 2;
            return;
        }
    }
    ld.streamed = 1;
}

static void ld_task(void)
{
    int32_t r;
    for (;;) {
        fw_sem_take(ld_sem);
        if (ld.job == 1) {
            ld_stream();
        } else if (ld.job == 2) {
            r = hdr_write(hdr2, 0);
            if (r != 0)
                ld.err = r;
        }
        ld.job = 0;
    }
}

void smps_card_ready(int32_t status)
{
    static u32 made;
    u32 words, i;
    int32_t r;
    if (!made) {                            /* our loader task, once, where stock creates its own */
        made = 1;
        for (i = 0; i < 0x60; i += 4)
            *(u32 *)((u8 *)LD_TCB + i) = 0;
        fw_sem_init(ld_sem, 0);
        fw_task_create(LD_TCB, ld_task, 2, LD_STACK, LD_STACK_BYTES);
        fw_task_resume(LD_TCB);
    }
    img_words = 0;
    img[0] = img[1] = 0;                    /* the region holds noise at power-on: no directory for the names */
    if (status != 0) {
        card_result = status;
        return;
    }
    r = fw_card_read(SECTOR0, 512, hdr);
    if (r != 0) {
        card_result = r;
        return;
    }
    words = get32(hdr + 8);
    if (hdr[0] != 'D' || hdr[1] != 'W' || hdr[2] != 'S' || hdr[3] != '3' || get32(hdr + 4) != VERSION
        || words < DIR_WORDS || words > CAP_WORDS || (words & 1)) {
        card_result = 1;
        return;
    }
    r = dir_load();
    if (r != 0) {
        card_result = r;
        return;
    }
    img_words = words;
    img_sum = get32(hdr + 12);
    card_result = 0;
    if (get32(hdr + 16) & 1u) {             /* the last load did not end: wait for the page's Load */
        ld.state = LD_HELD;
        return;
    }
    ld_start();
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

/* 0.6: the load's state as the page's feed codes: 0 idle, 1 waiting for the DSP, 2 starting, 3 loading, 4 checking,
   5 loaded, 6 failed, 7 held (the last load did not end) */
static u32 ld_code(void)
{
    static const u8 code[] = { 0, 1, 2, 2, 3, 3, 3, 3, 4, 5, 6, 7, 2 };
    return code[ld.state];
}

/* 0.6: LOAD's answer: the state and the step it failed in, then the image's bytes, those sent, the frames spent
   reading the +Drive, sending, and the whole load (about 1,500 a second), the DSP's verify sum, a +Drive error */
static void reply_load(u32 status)
{
    u8 b[32];
    b[0] = (u8)ld.state;
    b[1] = (u8)ld.why;
    b[2] = (u8)ld_code();
    b[3] = (u8)PROTO;
    put32(b + 4, ld.bytes);
    put32(b + 8, ld.sent);
    put32(b + 12, ld.card_f);
    put32(b + 16, ld.send_f);
    put32(b + 20, ld.state == LD_DONE || ld.state == LD_FAILED ? ld.total_f : frame_count - ld.t0);
    put32(b + 24, ld.vsum);
    put32(b + 28, (u32)ld.err);
    reply(C_LOAD, status, b, 32);
}

static void reply_state(u32 cmd, u32 status)
{
    u8 b[24];
    b[0] = PROTO;
    b[1] = (u8)rx_on;
    b[2] = (u8)ld_code();
    b[3] = (u8)card_result;
    put32(b + 4, CAP_WORDS);
    put32(b + 8, img_words);
    put32(b + 12, rx_have);
    put32(b + 16, ld.sent);                 /* 0.6: the bytes the load has sent */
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
        } else if (ls.state == LS_SEND || ld_busy()) {
            status = S_BUSY;                /* 0.5, 0.6 */
        } else {
            ld.state = LD_IDLE;
            img_words = 0;
            img[0] = img[1] = 0;
            card_result = hdr_write(hdr, 0);    /* 0.6: no header while the image is rewritten */
            rx_total = words;
            rx_have = 0;
            rx_sum = 0;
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
        } else if ((off & 255u) || ((words & 255u) && off + words != rx_total)) {
            status = S_BAD;                 /* 0.6: whole sectors (256 words), but the last piece */
        } else {
            /* 0.6: straight to the +Drive, in the pool's byte order; the directory's words kept in RAM as well */
            for (i = 0; i < words; i++) {
                j = (u32)((plain[4 + 2 * i] << 8) | plain[5 + 2 * i]);
                WBUF[2 * i] = (u8)j;
                WBUF[2 * i + 1] = (u8)(j >> 8);
                rx_sum += j;
                if (off + i < DIR_WORDS)
                    img[off + i] = (u16)j;
            }
            for (i = 2 * words; i & 511u; i++)
                WBUF[i] = 0;
            card_result = fw_card_write(SECTOR0 + 1 + (off >> 8), i, WBUF);
            if (card_result != 0) {
                status = S_CARD;            /* the piece is not taken: the page sends it again */
                for (i = 0; i < words; i++)
                    rx_sum -= (u32)((plain[4 + 2 * i] << 8) | plain[5 + 2 * i]);
            } else {
                rx_have = off + words;
            }
        }
        reply_state(cmd, status);
    } else if (cmd == C_END) {
        if (!rx_on || n < 4 || rx_have != rx_total) {
            status = S_ORDER;
        } else if (rx_sum != get32(plain)) {
            status = S_SUM;
        } else {
            rx_on = 0;
            img_sum = get32(plain);
            img_words = rx_total;
            card_result = hdr_write(hdr, 0);
            if (card_result != 0)
                status = S_CARD;
            else
                ld_start();                 /* 0.6: from the +Drive over the page link */
        }
        reply_state(cmd, status);
    } else if (cmd == C_CLEAR) {
        ld.state = LD_IDLE;
        rx_on = 0;
        img_words = 0;
        img_sum = 0;
        img[0] = img[1] = 0;
        for (i = 0; i < 512; i++)
            hdr[i] = 0;
        card_result = fw_card_write(SECTOR0, 512, hdr);
        if (card_result != 0)
            status = S_CARD;
        ld_forget();
        reply_state(cmd, status);
    } else if (cmd == C_PROBE) {
        if (n >= 1 && plain[0] == 1) {
            if (rx_on || ld_busy() || (pb.state >= PB_WAITDSP && pb.state <= PB_READ)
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
            i = get32(plain + 5);
            if (rx_on || ld_busy() || (pb.state >= PB_WAITDSP && pb.state <= PB_READ)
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
    } else if (cmd == C_LOAD) {
        /* 0.6. body: 1: load the image into the DSP now (after a held power-on, or again); none: how it stands */
        if (n >= 1 && plain[0] == 1) {
            if (rx_on || ld_busy() || ls.state == LS_SEND || (pb.state >= PB_WAITDSP && pb.state <= PB_READ)
                || xs.state == XS_WAITDSP || xs.state == XS_RUN)
                status = S_BUSY;
            else if (img_words < DIR_WORDS)
                status = S_ORDER;
            else
                ld_start();
        }
        reply_load(status);
    } else if (cmd == C_LP) {
        /* 0.5. body: 1, words (1..0x40000), seed: start; 2: stop; none: how it stands */
        if (n >= 9 && plain[0] == 1) {
            words = get32(plain + 1);
            if (rx_on || ld_busy() || (pb.state >= PB_WAITDSP && pb.state <= PB_READ)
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
