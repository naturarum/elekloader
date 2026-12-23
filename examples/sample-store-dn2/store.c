/* SPDX-License-Identifier: GPL-2.0-or-later */
/* sample-store-dn2 1.0 (Digitone II OS 1.12): the SAMPLER machine's sample library.
 * dn2-cfw (github.com/naturarum/dn2-cfw) notes/SMP10-sampler-library-design.md is the contract: the +Drive's
 * 'DWS4' catalog, the pool, the USB messages (version 8). Earlier versions (0.1 to 0.7: one image sent whole) are in
 * this file's history and in notes/SMP1 to SMP9.
 *
 * What it does:
 * - a library of 64 slots on the +Drive from sector 0x7c0000: two copies of a catalog written in turn (the valid
 *   one with the higher sequence number is the catalog, so a power cut during a change leaves the last good one),
 *   a mark sector (the boot guard; a move's progress), then the samples' data, which mirror the DSP's pool;
 * - one sample at a time is put (PUT, WRITE..., END), removed, renamed, swapped with another slot or moved to
 *   another place in the pool, over USB SysEx messages of our own (F0 7D 'D' 'W' 'S'); nothing else is sent again;
 * - the samples are loaded into the DSP over the Rapid GPIO page link (the Digitakt's, notes/SMP7 9): a run of
 *   adjacent samples is one stream. At power-on every sample is loaded, each one's sum checked by the DSP, and only
 *   those that pass get a directory entry; a change loads just the sample changed and never resets the DSP;
 * - everything that touches the +Drive or streams runs on a task of our own at priority 2 (below every stock task
 *   but the idle one, notes/SMP8 5); the steps with the DSP run in the frame interrupt as a list of operations;
 * - SAMPLER's knobs reach the DSP unsmoothed and with stock's modulation (notes/SMP9 2);
 * - SMP_TEST (test builds only, from the compiler's command line: dn2-cfw scripts/smd_build.py): CFPEEK, CARD, PROF,
 *   and X's peek of a DSP word. Without it no message reads the unit's memory.
 * - 1.0: an answer goes out whole, never into a SysEx message of the OS's own (usb_send).
 *
 * - 0.9: where the voices play, from the DSP's reply (SM9A and later), kept for SAMPLER's page (its playhead).
 *
 * The DSP must be dn2-cfw's SM8A or later (it plays from the whole pool and answers the link); with any other
 * DSP the library is kept on the +Drive and nothing is loaded.
 */
#include <stdint.h>


typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

extern void fw_usb_lock(void), fw_usb_unlock(void), fw_usb_put(unsigned length, const void *data);
extern int32_t fw_card_read(u32 sector, u32 bytes, void *buf);
extern int32_t fw_card_write(u32 sector, u32 bytes, const void *buf);
extern void fw_task_create(void *tcb, void (*entry)(void), u32 prio, void *stack, u32 size);
extern void fw_task_resume(void *tcb);
extern void fw_sem_init(void *sem, u32 count);
extern void fw_sem_take(void *sem);
extern void fw_sem_give(void *sem);

/* --- the format (notes/SMP10 2) --- */
#define PROTO 8u
#define S0 0x7c0000u                        /* the first sector of ours */
#define CAT_BYTES 20480u
#define CAT_B_SEC 48u                       /* copy B's first sector, from S0 */
#define MARK_SEC 96u
#define DATA_SEC 128u                       /* pool offset DATA0's sector, from S0 */
#define POOL_BYTES 0x19000000u              /* the DSP's pool, 0x84000000-0x9D000000 */
#define DATA0 0x10000u                      /* the first pool offset for samples' data */
#define MAXS 64u
#define ENT 48u
#define E_FLAGS 0u
#define E_OFF 4u
#define E_FRAMES 8u
#define E_RATE 12u
#define E_SUM 16u
#define E_NAME 20u
#define DIR_MAGIC 0x32535744u               /* 'DWS2': the DSP's directory (smp_eng.h) */
#define DIR_WORDS 514u                      /* its 32-bit words: magic, count, 64 x 8 */

/* --- our region (mod.json: 0x46800000, 16 MB), 16-byte aligned buffers so the +Drive reads without a copy --- */
#define IMG ((volatile u16 *)0x46800000u)   /* the DSP's directory as 16-bit halves, low first; sample-machine reads
                                               the names here */
#define STB ((volatile u32 *)0x46801000u)   /* for sample-machine's page: 'DWST', step, done, total, failed lo, hi,
                                               flags, 0; the last load's frames in all, reading, sending, bytes;
                                               loaded lo, hi */
#define HEADS ((volatile u32 *)0x46801080u) /* 0.9: for sample-machine's page: a voice's two words as the DSP sent them
                                               (smp_eng.c SMP_HEADS), 16 voices; 0 when no DSP answers */
#define CAT ((u8 *)0x46802000u)             /* the catalog as on the +Drive; its outlines at + 4096 */
#define OPS ((volatile struct op *)0x46808000u)
#define OPS_MAX 500u
#define MARKB ((u8 *)0x4680f000u)           /* the mark sector */
#define LD_BUF ((u8 *)0x46810000u)          /* 64 KiB: a +Drive read */
#define WBUF ((u8 *)0x46820000u)            /* a WRITE's sectors in the pool's byte order (12 KiB) */
#define LD_STACK ((void *)0x46830000u)      /* the loader task's stack (8 KiB) and control block (0x54 bytes) */
#define LD_TCB ((void *)0x46832000u)
#define LD_STACK_BYTES 0x2000u
#define LD_PIECE 0x10000u
#define LD_WAIT_FRAMES 1500u                /* a second without the DSP's ready line: the stream has failed */

/* --- the link to the DSP: the SPI frame's tail and the DSP's answer (smp_voice.h) --- */
#define LK_MAGIC 0xD5A1u
#define LK_REPLY 0xD5A4u
#define LK_MAX 12u                          /* pool words a frame */
#define LP_ON 0x4E4F504Cu                   /* what the DSP adds to its sum for LP on, LP off */
#define LP_OFF 0x46504C00u
#define DSPI2_SR (*(volatile u32 *)0xEC03802Cu)
#define TAIL ((volatile u16 *)0x80003a12u)                  /* the data half of PUSHR entry 0x540; entry i at + 4 i */
#define REPLY ((const volatile u16 *)(0x800053a4u + 0xa9cu))  /* the DSP's answer, 16-bit words, low half first */
#define RGPIO_DATA (*(volatile u16 *)0x8c000002u)

enum { S_OK, S_BAD, S_ORDER, S_SUM, S_CARD, S_BUSY, S_ROOM, S_NONE };
enum { C_HELLO = 1, C_WRITE = 3, C_STATUS = 5, C_CLEAR = 6, C_X = 8, C_CFPEEK = 10, C_CARD = 11, C_LOAD = 13,
       C_PROF = 14, C_DIR = 16, C_OUTLINE, C_PUT, C_END, C_ABORT, C_REMOVE, C_RENAME, C_SWAP, C_MOVE };
/* the state's step (notes/SMP10 4) */
enum { ST_IDLE, ST_WAITDSP, ST_LOADING, ST_CHECKING, ST_DIR, ST_DONE, ST_FAILED, ST_HELD, ST_MOVING, ST_SAVING };

/* an operation of a plan: the frame interrupt runs them in order */
enum { Q_END, Q_WAITDSP, Q_RESET, Q_WORDS, Q_LPON, Q_STREAM, Q_DRAIN, Q_LPOFF, Q_VERIFY, Q_PEEK, Q_TASK, Q_DIROK, Q_FULL };
enum { J_NONE, J_STREAM, J_PIECE, J_MARK, J_COMMIT, J_MOVE };
struct op { u32 kind, a, b, c; };

static u32 get32(const u8 *p)
{
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
}

static void put32(u8 *p, u32 v)
{
    p[0] = (u8)(v >> 24);
    p[1] = (u8)(v >> 16);
    p[2] = (u8)(v >> 8);
    p[3] = (u8)v;
}

/* every field volatile: the frame interrupt, the loader task and the MIDI task share them, and the order of the
 * stores is not the compiler's to choose */
static volatile struct {
    u32 ready;                              /* the +Drive answered at power-on and the catalog is in CAT */
    u32 seq;                                /* the catalog's */
    u32 held;                               /* the boot guard: the last full load did not end */
    u32 failed[2];                          /* a bit a slot (slot n: bit n - 1) whose sum was wrong at its load */
    u32 loaded[2];                          /* a bit a slot whose data are in the DSP and passed their check: only
                                               these have a live entry (an offset and frames) in the DSP's directory */
    u32 dirok;                              /* the DSP holds all 64 entries as IMG has them (since its pool was
                                               last forgotten): the magic may be written */
    u32 resume;                             /* a move cut off at power-on: the bytes it had moved */
    int32_t card;                           /* the +Drive's last result */
    u32 last;                               /* the last plan's end: ST_IDLE, ST_DONE or ST_FAILED */
    u32 why;                                /* the operation a plan failed in (its kind), the step it had */
} lib;

static volatile struct {
    u32 active;
    u32 start;                              /* its first operation is still to begin (in the frame interrupt) */
    u32 pc;
    u32 seq;                                /* the frame being sent */
    u32 frames, sum, base;                  /* the DSP's counters once it has taken it; its sum before */
    u32 seen_f, seen_s, same;               /* the answer last seen with this sequence, frames in a row */
    u32 ticks, timeouts, tries;
    u32 task;                               /* a job for the loader task: 0 none, 1 given, 2 done, 3 failed */
    u32 done, total;                        /* progress, bytes */
    u32 value;                              /* a peek's */
    u32 full;                               /* a full load: its failure leaves the mark set */
    u32 end;                                /* the step to show when it ends well */
    u32 t0, card_f, send_f;                 /* frames: the plan's start, spent reading, sending */
} q;

static volatile struct {
    u32 job, a, b, c;                       /* for the task */
} ld;

static volatile struct {
    u32 open;
    u32 slot;
    u32 have;                               /* bytes received and on the +Drive */
    u32 sum;
    u32 busy;                               /* a piece is with the loader task; it clears this when done, last */
    u32 off, bytes, psum;                   /* that piece: its byte offset in the sample, bytes on the card, sum */
} put;
static u8 put_ent[ENT];                     /* the entry and outline a put brings, kept until END */
static u8 put_outline[256];

static volatile u32 frame_count;            /* the engine's frames, about 1,500 a second */
static u32 ld_sem[2];                       /* the task's start signal {count, waiter} */

static u8 *ent(u32 slot)
{
    return CAT + 64u + ENT * (slot - 1u);
}

static u32 used(u32 slot)
{
    return get32(ent(slot) + E_FLAGS) & 1u;
}

static u32 ext_bytes(u32 frames)            /* a sample's bytes on the +Drive and in the pool: whole sectors */
{
    return (2u * frames + 511u) & ~511u;
}

static u32 sector_of(u32 off)
{
    return S0 + DATA_SEC + ((off - DATA0) >> 9);
}

static u32 busy(void)                       /* a plan runs, or the task has a piece */
{
    return q.active || put.busy || ld.job != J_NONE;
}

/* n bytes from s to d. Its own routine, never inlined: with both addresses known GCC 16.2 wrote the copy of the
   catalog as move.b (a0)+,(0,a0,d1.l) with d1 the distance, and the ColdFire forms the destination from the a0
   already moved on, so every byte landed one too high (seen in the emulator, scripts/sma_unit.py; its check
   "codegen" looks for that instruction in what is built) */
static void __attribute__((noinline)) copy8(volatile u8 *d, const volatile u8 *s, u32 n)
{
    while (n--)
        *d++ = *s++;
}

/* CRC-32 (IEEE 802.3, zlib's) */
static u32 crc32(const u8 *p, u32 n)
{
    u32 c = 0xffffffffu, k;
    while (n--) {
        c ^= *p++;
        for (k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

/* --- the DSP's directory in RAM --- */
static void img_word(u32 idx, u32 w)
{
    IMG[2 * idx] = (u16)w;
    IMG[2 * idx + 1] = (u16)(w >> 16);
}

static u32 bit(const volatile u32 *w, u32 slot)
{
    return (w[(slot - 1u) >> 5] >> ((slot - 1u) & 31u)) & 1u;
}

static void setbit(volatile u32 *w, u32 slot, u32 on)
{
    if (on)
        w[(slot - 1u) >> 5] |= 1u << ((slot - 1u) & 31u);
    else
        w[(slot - 1u) >> 5] &= ~(1u << ((slot - 1u) & 31u));
}

/* slot's entry from the catalog. A sample that is not loaded has no offset and no frames there, so the DSP starts no
   note on it; its name is kept for the page */
static void img_slot(u32 slot)
{
    const u8 *e = ent(slot);
    u32 idx = 2u + 8u * (slot - 1u), i, on = used(slot), live = on && bit(lib.loaded, slot);
    img_word(idx, live ? get32(e + E_OFF) : 0);
    img_word(idx + 1, live ? get32(e + E_FRAMES) : 0);
    img_word(idx + 2, on ? get32(e + E_RATE) : 0);
    img_word(idx + 3, 0);
    for (i = 0; i < 4; i++)
        img_word(idx + 4 + i, on ? (u32)e[E_NAME + 4 * i] | ((u32)e[E_NAME + 4 * i + 1] << 8)
                                   | ((u32)e[E_NAME + 4 * i + 2] << 16) | ((u32)e[E_NAME + 4 * i + 3] << 24) : 0);
}

static void img_all(void)
{
    u32 n;
    img_word(0, DIR_MAGIC);
    img_word(1, MAXS);
    for (n = 1; n <= MAXS; n++)
        img_slot(n);
}

/* a slot's state: loaded and passed, loaded and failed its sum, or not in the DSP */
static void mark_slot(u32 slot, u32 loaded, u32 failed)
{
    setbit(lib.loaded, slot, loaded);
    setbit(lib.failed, slot, failed);
    img_slot(slot);
}

/* --- frames to the DSP --- */
static u32 next_seq(void)
{
    u32 s = (q.seq + 1) & 0xffffu;
    return s ? s : 1;
}

/* n pool words from index idx out of IMG, or (n 0) the command cmd. -> what the DSP adds to its sum */
static u32 put_tail(u32 idx, u32 n, u32 cmd)
{
    volatile u16 *t = TAIL;
    const volatile u16 *src = IMG + 2 * idx;
    u32 sum = LK_MAGIC + q.seq + (idx & 0xffffu) + n + (idx >> 16);
    u32 add = n ? idx : 0, i, w;
    t[0] = LK_MAGIC;
    t[2] = (u16)q.seq;
    t[4] = (u16)idx;
    t[6] = (u16)n;
    t[56] = (u16)(idx >> 16);
    for (i = 0; i < 2 * LK_MAX; i++) {
        w = 0;
        if (n == 0) {
            if (i == 0)
                w = cmd;
        } else if (i < 2 * n) {
            w = src[i];
            add += (i & 1) ? w << 16 : w;
        }
        t[8 + 2 * i] = (u16)w;
        sum += w;
    }
    t[58] = (u16)~sum;
    return add;
}

/* a command with a pool word index and a count: 4 LP on, 5 LP off, 6 verify */
static void put_cmd(u32 cmd, u32 idx, u32 n)
{
    volatile u16 *t = TAIL;
    u32 sum = LK_MAGIC + q.seq + (idx & 0xffffu) + cmd + (n & 0xffffu) + (n >> 16) + (idx >> 16);
    u32 i;
    t[0] = LK_MAGIC;
    t[2] = (u16)q.seq;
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
    u32 sum = LK_MAGIC + q.seq + (addr & 0xffffu) + 0x8001u + (addr >> 16);
    u32 i;
    t[0] = LK_MAGIC;
    t[2] = (u16)q.seq;
    t[4] = (u16)addr;
    t[6] = 0x8001u;
    for (i = 4; i < 28; i++)
        t[2 * i] = 0;
    t[56] = (u16)(addr >> 16);
    t[58] = (u16)~sum;
}

/* --- a plan: its operations, run in the frame interrupt --- */
static u32 pn;                              /* the plan being written (not running yet) */

static void op(u32 kind, u32 a, u32 b, u32 c)
{
    if (pn < OPS_MAX - 1) {
        OPS[pn].kind = kind;
        OPS[pn].a = a;
        OPS[pn].b = b;
        OPS[pn].c = c;
        pn++;
    }
}

static void plan_new(void)
{
    pn = 0;
    q.total = 0;
    q.full = 0;
}

static void plan_run(u32 end)
{
    OPS[pn].kind = Q_END;
    q.pc = 0;
    q.done = 0;
    q.ticks = 0;
    q.timeouts = 0;
    q.tries = 0;
    q.task = 0;
    q.same = 0;
    q.card_f = 0;
    q.send_f = 0;
    q.t0 = frame_count;
    q.end = end;
    lib.why = 0;
    q.start = 1;
    q.active = 1;
}

/* the frame of the operation at q.pc (fresh: a new one, with the DSP's counters as they stand) */
static void q_put(u32 fresh, u32 rframes, u32 rsum)
{
    u32 kind = OPS[q.pc].kind, a = OPS[q.pc].a, b = OPS[q.pc].b, add;
    if (fresh) {
        q.seq = next_seq();
        q.ticks = 0;
        q.same = 0;
        q.base = rsum;
        q.frames = rframes + 1;
        q.sum = rsum;
    }
    if (kind == Q_RESET) {
        if (fresh) {
            q.frames = 0;
            q.sum = 0;
        }
        put_tail(0, 0, 1);
    } else if (kind == Q_WORDS) {
        add = put_tail(a, b, 0);
        if (fresh)
            q.sum = rsum + add;
    } else if (kind == Q_LPON) {
        if (fresh)
            q.sum = rsum + LP_ON;
        put_cmd(4, a, b);
    } else if (kind == Q_DRAIN) {
        put_peek(0x30FFF034u);              /* DMA30_XCNT_CUR: the words still to come */
    } else if (kind == Q_LPOFF) {
        if (fresh)
            q.sum = rsum + LP_OFF;
        put_cmd(5, 0, 0);
    } else if (kind == Q_VERIFY) {
        put_cmd(6, a, b);
    } else if (kind == Q_PEEK) {
        put_peek(a);
    }
}

static void q_fail(void)
{
    lib.why = (OPS[q.pc].kind << 8) | (q.pc & 0xffu);
    lib.last = ST_FAILED;
    q.active = 0;                           /* a full load's mark stays: the next power-on does not load by itself */
}

static void give(u32 job, u32 a, u32 b, u32 c)
{
    ld.a = a;
    ld.b = b;
    ld.c = c;
    q.task = 1;
    ld.job = job;
    fw_sem_give(ld_sem);
}

static void full_ops(void);

/* start the operation at q.pc */
static void q_begin(u32 rframes, u32 rsum)
{
    u32 kind;
    for (;;) {
        kind = OPS[q.pc].kind;
        if (kind == Q_END) {
            if (q.end != ST_IDLE || lib.last != ST_FAILED)      /* a small change does not hide a failed load */
                lib.last = q.end;
            if (q.full)
                lib.held = 0;
            STB[8] = frame_count - q.t0;
            STB[9] = q.card_f;
            STB[10] = q.send_f;
            STB[11] = q.total;
            q.active = 0;
            return;
        }
        if (kind == Q_DIROK) {
            lib.dirok = OPS[q.pc].a;
            q.pc++;
            continue;
        }
        if (kind == Q_FULL) {               /* the full load, planned now: after a move that had to end first, so
                                               with the catalog as that move left it */
            pn = 0;
            q.total = 0;
            q.done = 0;
            full_ops();
            OPS[pn].kind = Q_END;
            q.pc = 0;
            q.end = ST_DONE;
            continue;
        }
        if (kind == Q_STREAM) {
            give(J_STREAM, OPS[q.pc].a, OPS[q.pc].b, 0);
            return;
        }
        if (kind == Q_TASK) {
            give(OPS[q.pc].a, OPS[q.pc].b, OPS[q.pc].c, 0);     /* the job, its two numbers */
            return;
        }
        if (kind == Q_WAITDSP) {
            q.ticks = 0;
            return;
        }
        q.tries = 0;
        q_put(1, rframes, rsum);
        return;
    }
}

/* one frame of the plan, in the frame interrupt */
static void q_frame(u32 have, u32 rseq, u32 rframes, u32 rsum)
{
    u32 kind, took, v;
    if (q.start) {
        q.start = 0;
        q_begin(rframes, rsum);
        return;
    }
    kind = OPS[q.pc].kind;
    if (kind == Q_WAITDSP) {
        if (!have) {
            if (++q.ticks > OPS[q.pc].a)
                q_fail();
            return;
        }
        q.seq = rseq;
        q.pc++;
        q_begin(rframes, rsum);
        return;
    }
    if (kind == Q_STREAM || kind == Q_TASK) {
        if (q.task == 2) {
            q.task = 0;
            q.pc++;
            q_begin(rframes, rsum);
        } else if (q.task == 3) {
            q.task = 0;
            q_fail();
        }
        return;
    }
    /* the DSP's answer to this frame, the same in two frames running (one read while the DSP writes it must not
       count) */
    took = 0;
    if (have && rseq == q.seq) {
        if (q.same && rframes == q.seen_f && rsum == q.seen_s)
            q.same++;
        else
            q.same = 1;
        q.seen_f = rframes;
        q.seen_s = rsum;
        took = q.same >= 2 && rframes == q.frames;
    }
    if (took) {
        q.timeouts = 0;
        if (kind == Q_RESET) {
            if (rsum != 0) {
                q_fail();
                return;
            }
        } else if (kind == Q_WORDS || kind == Q_LPON || kind == Q_LPOFF) {
            if (rsum != q.sum) {
                q_fail();
                return;
            }
        } else if (kind == Q_DRAIN) {
            if (rsum - q.base != 0) {       /* words still to come: read the count again */
                if (++q.tries > 1500) {
                    q_fail();
                    return;
                }
                q_put(1, rframes, rsum);
                return;
            }
        } else if (kind == Q_VERIFY) {
            v = OPS[q.pc].c;                /* the slot */
            if (rsum - q.base != get32(ent(v) + E_SUM))
                mark_slot(v, 0, 1);
            else
                mark_slot(v, 1, 0);
        } else if (kind == Q_PEEK) {
            q.value = rsum - q.base;
        }
        q.pc++;
        q_begin(rframes, rsum);
        return;
    }
    q_put(0, rframes, rsum);                /* the same frame again until it is answered */
    if (++q.ticks > (kind == Q_VERIFY ? (OPS[q.pc].b >> 12) + 3000u : 48u)) {
        q.ticks = 0;
        if (++q.timeouts >= 16 || kind == Q_VERIFY)
            q_fail();
    }
}

/* --- plans --- */
#define DSP_WAIT 15000u                     /* frames to wait for the DSP's first answer (10 s; at power-on it boots) */

static void plan_stream(u32 off, u32 bytes)
{
    op(Q_LPON, off >> 2, bytes >> 2, 0);
    op(Q_STREAM, sector_of(off), bytes, 0);
    op(Q_DRAIN, 0, 0, 0);
    op(Q_LPOFF, 0, 0, 0);
    q.total += bytes;
}

static void plan_entry(u32 slot)            /* the slot's entry as IMG has it when the frame goes */
{
    op(Q_WORDS, 2u + 8u * (slot - 1u), 8, 0);
}

/* the directory's magic and count, which make the entries count. Before it all 64 entries, unless the DSP has
   them already: its memory holds anything at power-on, and old entries after its pool was forgotten */
static void plan_magic(void)
{
    u32 s;
    if (!lib.dirok)
        for (s = 1; s <= MAXS; s++)
            plan_entry(s);
    op(Q_WORDS, 0, 2, 0);
    op(Q_DIROK, 1, 0, 0);
}

/* a sample at pool offset off into the DSP: streamed, checked (which gives it its entry in IMG, or none), then
   the entry and the magic */
static void plan_sample(u32 slot, u32 off)
{
    u32 frames = get32(ent(slot) + E_FRAMES);
    plan_stream(off, ext_bytes(frames));
    op(Q_VERIFY, off >> 2, (frames + 1u) >> 1, slot);
    plan_entry(slot);
    plan_magic();
}

/* every sample: the DSP's pool forgotten, each run of adjacent samples one stream, each sample checked, then the
   entries (live for those that passed) and last the magic. The mark is set once the DSP has answered */
static void full_ops(void)
{
    static u8 order[MAXS];
    u32 n = 0, i, j, s, off, end, a, b;
    lib.failed[0] = 0;
    lib.failed[1] = 0;
    lib.loaded[0] = 0;
    lib.loaded[1] = 0;
    img_all();
    for (s = 1; s <= MAXS; s++)
        if (used(s)) {
            for (i = n; i > 0 && get32(ent(order[i - 1]) + E_OFF) > get32(ent(s) + E_OFF); i--)
                order[i] = order[i - 1];
            order[i] = (u8)s;
            n++;
        }
    op(Q_WAITDSP, DSP_WAIT, 0, 0);
    op(Q_RESET, 0, 0, 0);
    op(Q_DIROK, 0, 0, 0);
    op(Q_TASK, J_MARK, 1, 0);
    for (i = 0; i < n; i = j) {
        off = get32(ent(order[i]) + E_OFF);
        end = off + ext_bytes(get32(ent(order[i]) + E_FRAMES));
        for (j = i + 1; j < n; j++) {
            a = get32(ent(order[j]) + E_OFF);
            b = ext_bytes(get32(ent(order[j]) + E_FRAMES));
            if (a != end)
                break;
            end = a + b;
        }
        plan_stream(off, end - off);
    }
    for (i = 0; i < n; i++)
        op(Q_VERIFY, get32(ent(order[i]) + E_OFF) >> 2, (get32(ent(order[i]) + E_FRAMES) + 1u) >> 1, order[i]);
    plan_magic();
    op(Q_TASK, J_MARK, 0, 0);
    q.full = 1;
}

static void plan_full(void)
{
    plan_new();
    full_ops();
    plan_run(ST_DONE);
}

/* --- the +Drive, on the loader task --- */
static int32_t mark_write(u32 loading, u32 moving, u32 slot, u32 from, u32 to, u32 bytes, u32 done)
{
    u32 i;
    for (i = 0; i < 512; i++)
        MARKB[i] = 0;
    MARKB[0] = 'D';
    MARKB[1] = 'W';
    MARKB[2] = 'S';
    MARKB[3] = 'M';
    put32(MARKB + 4, loading);
    put32(MARKB + 8, moving);
    put32(MARKB + 12, slot);
    put32(MARKB + 16, from);
    put32(MARKB + 20, to);
    put32(MARKB + 24, bytes);
    put32(MARKB + 28, done);
    return fw_card_write(S0 + MARK_SEC, 512, MARKB);
}

/* the catalog in CAT to the copy the last commit did not write */
static int32_t commit(void)
{
    u32 seq = lib.seq + 1u;
    int32_t r;
    CAT[0] = 'D';
    CAT[1] = 'W';
    CAT[2] = 'S';
    CAT[3] = '4';
    put32(CAT + 4, 4);
    put32(CAT + 8, seq);
    put32(CAT + 12, 0);
    put32(CAT + 12, crc32(CAT, CAT_BYTES));
    r = fw_card_write(S0 + ((seq & 1u) ? CAT_B_SEC : 0u), CAT_BYTES, CAT);
    if (r == 0)
        lib.seq = seq;
    return r;
}

/* a run of the pool from the +Drive over the link: read 64 KiB, send it word by word, each byte latched on the
   clock's fall, with a wait for the DSP's ready line that lets the other tasks run (notes/SMP8 3) */
static void ld_yield(void)
{
    __asm__ volatile("trap #0");
}

static int32_t stream(u32 sector, u32 bytes)
{
    u32 off, n, i, k, t, t0;
    const u8 *b;
    int32_t r;
    for (off = 0; off < bytes; off += n) {
        n = bytes - off;
        if (n > LD_PIECE)
            n = LD_PIECE;
        t = frame_count;
        r = fw_card_read(sector + (off >> 9), (n + 511u) & ~511u, LD_BUF);
        q.card_f += frame_count - t;
        if (r != 0) {
            lib.card = r;
            return r;
        }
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
                    if (frame_count - t0 > LD_WAIT_FRAMES || !q.active)
                        return 1;
                }
            }
            b = LD_BUF + i;
            RGPIO_DATA = (u16)((b[0] << 8) | 0x80u);
            RGPIO_DATA = (u16)(b[0] << 8);
            RGPIO_DATA = (u16)((b[1] << 8) | 0x80u);
            RGPIO_DATA = (u16)(b[1] << 8);
            RGPIO_DATA = (u16)((b[2] << 8) | 0x80u);
            RGPIO_DATA = (u16)(b[2] << 8);
            RGPIO_DATA = (u16)((b[3] << 8) | 0x80u);
            RGPIO_DATA = (u16)(b[3] << 8);
        }
        q.send_f += frame_count - t;
        q.done += n;
        if (!q.active)
            return 1;
    }
    return 0;
}

/* a sample's data to another place on the +Drive. Rising addresses; a step is never larger than the distance when
   the two places overlap, and the progress is on the +Drive before more than that distance has been written past
   it, so a move cut off at any point resumes from the progress kept (notes/SMP10 3). Then the catalog. */
static int32_t move(u32 slot, u32 from, u32 to, u32 bytes, u32 done)
{
    u32 gap = from > to ? from - to : to - from, lap = gap < bytes, n, kept = done;
    int32_t r;
    q.total = bytes;
    while (done < bytes) {
        n = bytes - done;
        if (n > LD_PIECE)
            n = LD_PIECE;
        if (lap && n > gap)
            n = gap;
        if (done == kept || (lap && done + n - kept > gap) || done - kept >= 0x100000u) {
            r = mark_write(0, 1, slot, from, to, bytes, done);
            if (r != 0)
                return r;
            kept = done;
        }
        r = fw_card_read(sector_of(from) + (done >> 9), n, LD_BUF);
        if (r == 0)
            r = fw_card_write(sector_of(to) + (done >> 9), n, LD_BUF);
        if (r != 0)
            return r;
        done += n;
        q.done = done;
    }
    put32(ent(slot) + E_OFF, to);
    r = commit();
    if (r == 0)
        r = mark_write(0, 0, 0, 0, 0, 0, 0);
    return r;
}

static void ld_task(void)
{
    int32_t r;
    u32 job;
    for (;;) {
        fw_sem_take(ld_sem);
        job = ld.job;
        if (job == J_PIECE) {               /* a WRITE's piece, from the write buffer */
            r = fw_card_write(sector_of(get32(put_ent + E_OFF)) + (put.off >> 9), put.bytes, WBUF);
            if (r == 0) {
                put.sum += put.psum;
                put.have = put.off + put.bytes > 2u * get32(put_ent + E_FRAMES) ? 2u * get32(put_ent + E_FRAMES)
                                                                                 : put.off + put.bytes;
            }
            lib.card = r;                   /* not taken on an error: the library sends it again */
            ld.job = J_NONE;
            put.busy = 0;
            continue;
        }
        r = 0;
        if (job == J_STREAM)
            r = stream(ld.a, ld.b);
        else if (job == J_MARK)
            r = mark_write(ld.a, 0, 0, 0, 0, 0, 0);
        else if (job == J_COMMIT)
            r = commit();
        else if (job == J_MOVE) {           /* the slot, the new offset */
            r = move(ld.a, get32(ent(ld.a) + E_OFF), ld.b, ext_bytes(get32(ent(ld.a) + E_FRAMES)), lib.resume);
            lib.resume = 0;
        }
        if (job != J_STREAM || r < 0)
            lib.card = r;
        ld.job = J_NONE;
        q.task = r == 0 ? 2 : 3;
    }
}

/* --- SAMPLER's knobs (notes/SMP9 2): for each voice slot of machine type 5 the frame's words of SYN slots 25..32
   are the raw knob plus what stock's modulation added to the smoothed word. Stock's knob block 0x80003af0 (word i),
   its one-pole smoothing's 16.16 state 0x8000de60 + 4 i, the smoothed words 0x800068e4 + 2 i, to which 0x400db390
   adds the modulation in place, saturated to 0..0x7fff --- */
#define FRAME16 ((volatile u16 *)0x80005e60u)
#define RAW16(v, k) (*(const volatile u16 *)(0x80003b12u + 0xcau * (v) + 2u * (k)))
#define SMO32(i) (*(const volatile u32 *)(0x8000de60u + 4u * (i)))
#define MOD16(i) (*(const volatile u16 *)(0x800068e4u + 2u * (i)))
static void knobs(void)
{
    volatile u16 *f = FRAME16;
    u32 v, k, i;
    int32_t x;
    for (v = 0; v < 16; v++)
        if (f[(0x94u >> 1) + v] == 5u)
            for (k = 0; k < 8; k++) {
                i = 42u + 101u * v + k;
                x = (int32_t)RAW16(v, 25u + k) + (int32_t)MOD16(i) - (int32_t)((SMO32(i) + 0x8000u) >> 16);
                if (x < 0)
                    x = 0;
                else if (x > 0x7fff)
                    x = 0x7fff;
                f[((0xdau + 0x92u * v) >> 1) + k] = (u16)x;
            }
}

#ifdef SMP_TEST
/* where the ColdFire's time goes (notes/SMP9 3): at every frame, from the frame interrupt */
#define CUR_TCB (*(const volatile u32 *)0x4664bcdcu)
#define RL0 0x4664bc9cu
#define CARD_LOCK ((const volatile u32 *)0x4667bd00u)
static volatile struct {
    u32 frames;
    u32 prio[16];
    u32 held;
    u16 wait[16];
    u16 hold[16];
} pf;

static u32 prio_of(u32 tcb)
{
    u32 s;
    if (!((tcb >= 0x40000000u && tcb < 0x48000000u) || (tcb >= 0x80000000u && tcb < 0x80010000u)) || (tcb & 1u))
        return 15;
    s = *(const volatile u32 *)(tcb + 8u);
    if (s < RL0 || s >= RL0 + 4u * 15u || (s & 3u))
        return 15;
    return (s - RL0) >> 2;
}

static void prof_frame(void)
{
    u32 t;
    pf.frames++;
    pf.prio[prio_of(CUR_TCB)]++;
    t = CARD_LOCK[0];
    if (t) {
        pf.held++;
        t = prio_of(t);
        if (pf.hold[t] != 0xffffu)
            pf.hold[t]++;
    }
    t = CARD_LOCK[1];
    if (t) {
        t = prio_of(t);
        if (pf.wait[t] != 0xffffu)
            pf.wait[t]++;
    }
}
#endif

static u32 step_now(void)
{
    u32 kind;
    if (!q.active)
        return lib.held ? ST_HELD : lib.last;
    kind = OPS[q.pc].kind;
    if (kind == Q_WAITDSP)
        return ST_WAITDSP;
    if (kind == Q_VERIFY)
        return ST_CHECKING;
    if (kind == Q_WORDS || kind == Q_RESET || kind == Q_PEEK)
        return ST_DIR;
    if (kind == Q_TASK)
        return OPS[q.pc].a == J_MOVE ? ST_MOVING : ST_SAVING;
    return ST_LOADING;
}

static u32 flags_now(void)
{
    return (put.open ? 1u : 0) | (put.busy ? 2u : 0) | (q.active ? 4u : 0) | (lib.held ? 8u : 0)
           | (lib.last == ST_FAILED ? 16u : 0) | ((q.active && OPS[q.pc].kind == Q_TASK && OPS[q.pc].a == J_MOVE) ? 32u : 0);
}

/* 0.9: two voices a frame from the reply's last 16 bytes; a pair whose voice numbers or check byte do not fit (read
   while the DSP wrote it) is left for the next round, eight frames on */
static void heads(u32 have)
{
    u32 i, w, c, v;
    if (!have) {
        for (i = 0; i < 32; i++)
            HEADS[i] = 0;
        return;
    }
    for (i = 0; i < 2; i++) {
        w = REPLY[8 + 4 * i] | ((u32)REPLY[9 + 4 * i] << 16);
        c = REPLY[10 + 4 * i] | ((u32)REPLY[11 + 4 * i] << 16);
        v = w >> 28;
        if ((c >> 28) != v || ((c >> 20) & 0xffu) != ((w ^ (w >> 8) ^ (w >> 16) ^ (w >> 24)) & 0xffu))
            continue;
        HEADS[2 * v] = w;
        HEADS[2 * v + 1] = c;
    }
}

void smps_frame(u32 tx_len, u32 tx_buf)
{
    u32 have, rseq, rframes, rsum;
    if (tx_len != 0xa80 || tx_buf != 0x80005e60u)   /* the engine's frame only: the driver's other caller, the
                                                       test mode's handler, sends 0xa80 bytes of its own buffer */
        return;
    frame_count++;
#ifdef SMP_TEST
    prof_frame();
#endif
    knobs();
    STB[0] = 0x44575354u;                   /* 'DWST' */
    STB[1] = step_now();
    STB[2] = q.done;
    STB[3] = q.total;
    STB[4] = lib.failed[0];
    STB[5] = lib.failed[1];
    STB[6] = flags_now();
    STB[12] = lib.loaded[0];
    STB[13] = lib.loaded[1];
    if (!(DSPI2_SR & (1u << 28)))
        return;
    have = REPLY[0] == LK_REPLY;
    heads(have);
    if (!q.active)
        return;
    rseq = REPLY[1];
    rframes = REPLY[2] | ((u32)REPLY[3] << 16);
    rsum = REPLY[4] | ((u32)REPLY[5] << 16);
    q_frame(have, rseq, rframes, rsum);
}

/* does [off, off + bytes) meet a used slot's extent other than skip's */
static u32 overlaps(u32 off, u32 bytes, u32 skip)
{
    u32 n, a, b;
    for (n = 1; n <= MAXS; n++)
        if (n != skip && used(n)) {
            a = get32(ent(n) + E_OFF);
            b = ext_bytes(get32(ent(n) + E_FRAMES));
            if (off < a + b && a < off + bytes)
                return 1;
        }
    return 0;
}

/* --- power-on: the hook in the init task, once the +Drive answers --- */
static u32 cat_valid(const u8 *c)
{
    static u8 crc[4];
    u32 want = get32(c + 12), got, i;
    u8 *m = (u8 *)c;
    if (c[0] != 'D' || c[1] != 'W' || c[2] != 'S' || c[3] != '4' || get32(c + 4) != 4u)
        return 0;
    for (i = 0; i < 4; i++) {
        crc[i] = m[12 + i];
        m[12 + i] = 0;
    }
    got = crc32(c, CAT_BYTES);
    for (i = 0; i < 4; i++)
        m[12 + i] = crc[i];
    return got == want;
}

/* an entry the unit can keep: inside the pool, on a sector, a rate above 0, at least four frames */
static u32 ent_ok(const u8 *e)
{
    u32 off = get32(e + E_OFF), frames = get32(e + E_FRAMES), rate = get32(e + E_RATE), b;
    if (frames < 4 || frames > (POOL_BYTES - DATA0) / 2u)
        return 0;
    b = ext_bytes(frames);
    if (off < DATA0 || (off & 511u) || off > POOL_BYTES - b)
        return 0;
    return rate != 0 && !(rate & 0x80000000u);
}

void smps_card_ready(int32_t status)
{
    static u32 made;
    u32 i, sa = 0, sb = 0, n, moving = 0, loading = 0;
    int32_t r;
    if (!made) {                            /* our loader task, once, where stock creates its own */
        made = 1;
        for (i = 0; i < 0x60; i += 4)
            *(u32 *)((u8 *)LD_TCB + i) = 0;
        fw_sem_init(ld_sem, 0);
        fw_task_create(LD_TCB, ld_task, 2, LD_STACK, LD_STACK_BYTES);
        fw_task_resume(LD_TCB);
    }
    lib.ready = 0;
    lib.seq = 0;
    lib.held = 0;
    lib.last = ST_IDLE;
    for (i = 0; i < CAT_BYTES; i++)
        CAT[i] = 0;
    for (i = 0; i < 2 * DIR_WORDS; i++)
        IMG[i] = 0;
    for (i = 0; i < 16; i++)
        STB[i] = 0;
    for (i = 0; i < 32; i++)
        HEADS[i] = 0;
    lib.card = status;
    if (status != 0)
        return;
    /* the two copies: the valid one with the higher sequence number */
    r = fw_card_read(S0, CAT_BYTES, LD_BUF);
    if (r == 0 && cat_valid(LD_BUF))
        sa = get32(LD_BUF + 8);
    if (r == 0)
        r = fw_card_read(S0 + CAT_B_SEC, CAT_BYTES, LD_BUF + 0x8000u);
    if (r != 0) {
        lib.card = r;
        return;
    }
    if (cat_valid(LD_BUF + 0x8000u))
        sb = get32(LD_BUF + 0x8000u + 8);
    if (sa || sb) {
        copy8(CAT, sb > sa ? LD_BUF + 0x8000u : LD_BUF, CAT_BYTES);
        lib.seq = sb > sa ? sb : sa;
        for (n = 1; n <= MAXS; n++)         /* an entry that makes no sense is no sample */
            if (used(n) && !ent_ok(ent(n)))
                put32(ent(n) + E_FLAGS, 0);
    }
    r = fw_card_read(S0 + MARK_SEC, 512, MARKB);
    if (r != 0) {
        lib.card = r;
        return;
    }
    if (MARKB[0] == 'D' && MARKB[1] == 'W' && MARKB[2] == 'S' && MARKB[3] == 'M') {
        loading = get32(MARKB + 4) & 1u;
        moving = get32(MARKB + 8) & 1u;
    }
    lib.ready = 1;
    lib.dirok = 0;
    lib.failed[0] = lib.failed[1] = 0;
    lib.loaded[0] = lib.loaded[1] = 0;
    lib.resume = 0;
    img_all();
    n = moving ? get32(MARKB + 12) : 0;
    if (moving && n >= 1 && n <= MAXS && used(n) && get32(ent(n) + E_OFF) == get32(MARKB + 16)
        && get32(MARKB + 24) == ext_bytes(get32(ent(n) + E_FRAMES)) && get32(MARKB + 28) <= get32(MARKB + 24)
        && get32(MARKB + 20) >= DATA0 && !(get32(MARKB + 20) & 511u)
        && get32(MARKB + 20) <= POOL_BYTES - get32(MARKB + 24) && !overlaps(get32(MARKB + 20), get32(MARKB + 24), n)) {
        /* a move that was cut off before its catalog: finished first, from the progress kept, then the load */
        lib.resume = get32(MARKB + 28);
        plan_new();
        op(Q_TASK, J_MOVE, n, get32(MARKB + 20));
        if (loading)
            lib.held = 1;
        else
            op(Q_FULL, 0, 0, 0);
        plan_run(ST_IDLE);
        return;
    }
    if (loading) {                          /* the last full load did not end: wait for LOAD 1 */
        lib.held = 1;
        return;
    }
    if (lib.seq)
        plan_full();
}

/* --- USB --- */
static u8 out[512];                         /* DIR's 384 bytes packed */
static u8 plain[14336];                     /* a WRITE of 6,144 words */

/* 1.0: an answer over USB. The OS's sender (0x401236d2) takes the output's lock for 144 bytes at a time, so an answer
 * sent through it from the MIDI task could land in the middle of a SysEx dump the OS is sending, and break both. Here
 * the lock is held for the whole answer, and nothing goes out while the output is inside another SysEx message (the
 * packet writer's own state, which the OS's clock sender asks too) or while its queue is long, as when nothing on the
 * computer reads it (the writer would wait there with the lock held). Such an answer is dropped: the computer asks
 * again. A dump broken off without its F7 leaves the state set: after two seconds without a byte it no longer counts */
#define MIDI_OUT_ON (*(const volatile u32 *)0x446488d0u)
#define USB_STATE   (*(const volatile u32 *)0x4058f210u)   /* 0xf0 inside a SysEx message */
#define USB_QUEUED  (*(const volatile u32 *)0x4058f224u)   /* packet bytes the computer has not taken yet */
#define USB_AT      (*(const volatile u32 *)0x4058f228u)   /* where the writer is in its ring */
#define USB_ROOM 0x800u                     /* the writer waits from 0xffb on; an answer is 0x260 at most */

static void usb_send(const u8 *p, u32 n)
{
    static u32 at, since;
    u32 i, m, go;
    if (!MIDI_OUT_ON)
        return;
    fw_usb_lock();
    go = USB_QUEUED <= USB_ROOM;
    if (USB_STATE != 0xf0u) {
        at = 0xffffffffu;
    } else if (USB_AT != at || USB_QUEUED) {
        at = USB_AT;
        since = frame_count;
        go = 0;
    } else if (frame_count - since < 3000u) {
        go = 0;
    }
    if (go)
        for (i = 0; i < n; i += m) {
            m = n - i > 144u ? 144u : n - i;
            fw_usb_put(m, p + i);
        }
    fw_usb_unlock();
}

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
    usb_send(out, k);
}

static void reply_state(u32 cmd, u32 status)
{
    u8 b[32];
    b[0] = PROTO;
    b[1] = (u8)flags_now();
    b[2] = (u8)step_now();
    b[3] = (u8)lib.card;
    put32(b + 4, POOL_BYTES - DATA0);
    put32(b + 8, lib.seq);
    put32(b + 12, put.open ? put.have : 0);
    put32(b + 16, q.done);
    put32(b + 20, q.total);
    put32(b + 24, lib.failed[0]);
    put32(b + 28, lib.failed[1]);
    reply(cmd, status, b, 32);
}

static void clear_slot(u32 slot)
{
    u32 i;
    u8 *e = ent(slot), *o = CAT + 4096u + 256u * (slot - 1u);
    for (i = 0; i < ENT; i++)
        e[i] = 0;
    for (i = 0; i < 256; i++)
        o[i] = 0;
    mark_slot(slot, 0, 0);
}

/* the catalog committed, then a slot's entry (or two) in the DSP as IMG has it */
static void plan_entries(u32 a, u32 b)
{
    plan_new();
    op(Q_TASK, J_COMMIT, 0, 0);
    op(Q_WAITDSP, 4500, 0, 0);
    plan_entry(a);
    if (b)
        plan_entry(b);
    plan_run(ST_IDLE);
}

void smps_sysex(const u8 *m, u32 len, u32 source)
{
    u32 cmd, n = 0, i, j, off, words, status = S_OK, a, b, s;
    u8 hi;
    u8 *e;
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
#ifdef SMP_TEST
    } else if (cmd == C_CFPEEK) {
        /* body: an address, a width (1, 2 or 4 bytes a read), a count; at most 48 bytes in all */
        u8 pb[48];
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
                    pb[i] = *a8;
                } else if (j == 2) {
                    s = *(const volatile u16 *)a8;
                    pb[2 * i] = (u8)(s >> 8);
                    pb[2 * i + 1] = (u8)s;
                } else {
                    put32(pb + 4 * i, *(const volatile u32 *)a8);
                }
            }
            reply(cmd, S_OK, pb, j * words);
        }
    } else if (cmd == C_CARD) {
        /* body: a sector, an offset in it (0..472): the read's result, the sector's byte sum, 40 bytes from there.
           Refused while the loader works (it shares the read buffer's end) */
        u8 pb[48];
        u8 *cb = LD_BUF + 0xfe00u;
        int32_t r;
        off = n >= 6 ? get32(plain) : 0;
        words = n >= 6 ? ((u32)plain[4] << 8) | plain[5] : 0;
        if (n < 6 || words > 472) {
            reply(cmd, S_BAD, 0, 0);
        } else if (busy()) {
            reply(cmd, S_BUSY, 0, 0);
        } else {
            r = fw_card_read(off, 512, cb);
            j = 0;
            for (i = 0; i < 512; i++)
                j += cb[i];
            put32(pb, (u32)r);
            put32(pb + 4, j);
            for (i = 0; i < 40; i++)
                pb[8 + i] = cb[words + i];
            reply(cmd, r == 0 ? S_OK : S_CARD, pb, 48);
        }
    } else if (cmd == C_PROF) {
        static u8 pb[136];
        if (n >= 1 && plain[0] == 1) {
            pf.frames = 0;
            pf.held = 0;
            for (i = 0; i < 16; i++) {
                pf.prio[i] = 0;
                pf.wait[i] = 0;
                pf.hold[i] = 0;
            }
        }
        put32(pb, pf.frames);
        for (i = 0; i < 16; i++)
            put32(pb + 4 + 4 * i, pf.prio[i]);
        put32(pb + 68, pf.held);
        for (i = 0; i < 16; i++) {
            pb[72 + 2 * i] = (u8)(pf.wait[i] >> 8);
            pb[73 + 2 * i] = (u8)pf.wait[i];
            pb[104 + 2 * i] = (u8)(pf.hold[i] >> 8);
            pb[105 + 2 * i] = (u8)pf.hold[i];
        }
        reply(cmd, S_OK, pb, 136);
    } else if (cmd == C_X) {
        /* body: 1 (peek), a DSP address (two more numbers ignored): one word read through the link; none: how it
           stands. The answer as 0.3's: state (0 idle, 2 running, 3 done, 6 no answer), 1, 1, 0; done; address;
           value; 0; 0 */
        static u32 xaddr, xstate;
        u8 pb[24];
        if (n >= 5 && plain[0] == 1) {
            if (busy()) {
                status = S_BUSY;
            } else {
                xaddr = get32(plain + 1);
                plan_new();
                op(Q_WAITDSP, 1500, 0, 0);
                op(Q_PEEK, xaddr, 0, 0);
                xstate = 2;
                plan_run(lib.last);
            }
        } else if (n >= 1) {
            status = S_BAD;
        }
        if (xstate == 2 && !q.active)
            xstate = lib.why ? 6 : 3;
        for (i = 0; i < 24; i++)
            pb[i] = 0;
        pb[0] = (u8)xstate;
        pb[1] = 1;
        pb[2] = 1;
        put32(pb + 4, xstate == 3);
        put32(pb + 8, xaddr);
        put32(pb + 12, q.value);
        reply(cmd, status, pb, 24);
#endif
    } else if (!lib.ready) {
        reply_state(cmd, S_CARD);           /* no +Drive at power-on: no library */
    } else if (cmd == C_DIR) {
        /* body: the first slot, a count (1..8): that many entries */
        a = n >= 2 ? plain[0] : 0;
        b = n >= 2 ? plain[1] : 0;
        if (a < 1 || b < 1 || b > 8 || a + b - 1 > MAXS)
            reply(cmd, S_BAD, 0, 0);
        else
            reply(cmd, S_OK, ent(a), ENT * b);
    } else if (cmd == C_OUTLINE) {
        a = n >= 1 ? plain[0] : 0;
        if (a < 1 || a > MAXS)
            reply(cmd, S_BAD, 0, 0);
        else
            reply(cmd, S_OK, CAT + 4096u + 256u * (a - 1u), 256);
    } else if (cmd == C_PUT) {
        /* body: the slot, an entry (its flags ignored), an outline. The slot's old sample goes first */
        a = n >= 1 ? plain[0] : 0;
        if (n != 1 + ENT + 256 || a < 1 || a > MAXS || !ent_ok(plain + 1)) {
            status = S_BAD;
        } else if (busy() || put.open) {
            status = S_BUSY;
        } else if (overlaps(get32(plain + 1 + E_OFF), ext_bytes(get32(plain + 1 + E_FRAMES)), a)) {
            status = S_ROOM;
        } else {
            copy8(put_ent, plain + 1, ENT);
            put32(put_ent + E_FLAGS, 1);
            for (i = 0; i < 16; i++)        /* a name of printable characters, zero-padded */
                if (put_ent[E_NAME + i] < ' ' || put_ent[E_NAME + i] > '~')
                    break;
            for (; i < 16; i++)
                put_ent[E_NAME + i] = 0;
            for (i = 40; i < ENT; i++)
                put_ent[i] = 0;
            copy8(put_outline, plain + 1 + ENT, 256);
            put.slot = a;
            put.have = 0;
            put.sum = 0;
            put.open = 1;
            if (used(a)) {                  /* the old sample out of the catalog and the DSP's directory */
                clear_slot(a);
                plan_entries(a, 0);
            }
        }
        reply_state(cmd, status);
    } else if (cmd == C_WRITE) {
        /* body: the word offset in the sample, then 16-bit words: whole sectors but for the last piece */
        off = n >= 4 ? get32(plain) : 0xffffffffu;
        words = n >= 4 ? (n - 4) >> 1 : 0;
        a = get32(put_ent + E_FRAMES);
        if (busy()) {
            status = S_BUSY;                /* a piece is being written, or the old sample removed: ask again */
        } else if (!put.open || n < 6 || ((n - 4) & 1) || words > 6144u) {
            status = S_BAD;
        } else if (put.have != 0 && (2u * (off + words) == put.have || (off + words == a && put.have == 2u * a))) {
            ;                               /* the piece just taken, sent again */
        } else if (2u * off != put.have || off + words > a) {
            status = S_ORDER;
        } else if ((off & 255u) || ((words & 255u) && off + words != a)) {
            status = S_BAD;
        } else {
            s = 0;
            for (i = 0; i < words; i++) {
                j = (u32)((plain[4 + 2 * i] << 8) | plain[5 + 2 * i]);
                WBUF[2 * i] = (u8)j;
                WBUF[2 * i + 1] = (u8)(j >> 8);
                s += j;
            }
            for (i = 2 * words; i & 511u; i++)
                WBUF[i] = 0;
            put.off = 2u * off;
            put.bytes = i;
            put.psum = s;
            put.busy = 1;
            ld.job = J_PIECE;
            fw_sem_give(ld_sem);
        }
        reply_state(cmd, status);
    } else if (cmd == C_END) {
        if (busy()) {
            status = S_BUSY;
        } else if (!put.open || put.have != 2u * get32(put_ent + E_FRAMES)) {
            status = S_ORDER;
        } else if (put.sum != get32(put_ent + E_SUM)) {
            status = S_SUM;
        } else {
            a = put.slot;
            e = ent(a);
            copy8(e, put_ent, ENT);
            copy8(CAT + 4096u + 256u * (a - 1u), put_outline, 256);
            put.open = 0;
            mark_slot(a, 0, 0);             /* its entry goes live when its sum has passed in the DSP */
            plan_new();
            op(Q_TASK, J_COMMIT, 0, 0);
            op(Q_WAITDSP, 4500, 0, 0);
            plan_sample(a, get32(e + E_OFF));
            plan_run(ST_DONE);
        }
        reply_state(cmd, status);
    } else if (cmd == C_ABORT) {
        if (put.busy)
            status = S_BUSY;
        else
            put.open = 0;
        reply_state(cmd, status);
    } else if (cmd == C_REMOVE || cmd == C_RENAME || cmd == C_SWAP || cmd == C_MOVE || cmd == C_CLEAR
               || (cmd == C_LOAD && n >= 1 && plain[0] == 1)) {
        a = n >= 1 ? plain[0] : 0;
        if (busy() || put.open) {
            status = S_BUSY;
        } else if (cmd == C_LOAD) {
            if (lib.seq)
                plan_full();
            else
                lib.held = 0;
        } else if (cmd == C_CLEAR) {
            if (n != 3 || plain[0] != 'C' || plain[1] != 'L' || plain[2] != 'R') {
                status = S_BAD;
            } else {
                for (i = 16; i < CAT_BYTES; i++)
                    CAT[i] = 0;
                lib.failed[0] = lib.failed[1] = 0;
                lib.loaded[0] = lib.loaded[1] = 0;
                lib.held = 0;
                lib.last = ST_IDLE;
                img_all();
                plan_new();
                op(Q_TASK, J_COMMIT, 0, 0);
                op(Q_TASK, J_MARK, 0, 0);
                op(Q_WAITDSP, 4500, 0, 0);
                op(Q_RESET, 0, 0, 0);       /* the DSP's magic gone: nothing plays */
                op(Q_DIROK, 0, 0, 0);
                plan_run(ST_IDLE);
            }
        } else if (a < 1 || a > MAXS) {
            status = S_BAD;
        } else if (cmd == C_SWAP) {
            b = n >= 2 ? plain[1] : 0;
            if (n != 2 || b < 1 || b > MAXS || a == b) {
                status = S_BAD;
            } else if (!used(a) && !used(b)) {
                status = S_NONE;
            } else {
                u8 *ea = ent(a), *eb = ent(b), *oa = CAT + 4096u + 256u * (a - 1u), *ob = CAT + 4096u + 256u * (b - 1u), t8;
                u32 la = bit(lib.loaded, a), fa = bit(lib.failed, a), lb = bit(lib.loaded, b), fb = bit(lib.failed, b);
                for (i = 0; i < ENT; i++) {
                    t8 = ea[i];
                    ea[i] = eb[i];
                    eb[i] = t8;
                }
                for (i = 0; i < 256; i++) {
                    t8 = oa[i];
                    oa[i] = ob[i];
                    ob[i] = t8;
                }
                mark_slot(a, lb, fb);
                mark_slot(b, la, fa);
                plan_entries(a, b);
            }
        } else if (!used(a)) {
            status = S_NONE;
        } else if (cmd == C_REMOVE) {
            if (n != 1) {
                status = S_BAD;
            } else {
                clear_slot(a);
                plan_entries(a, 0);
            }
        } else if (cmd == C_RENAME) {
            if (n != 17) {
                status = S_BAD;
            } else {
                e = ent(a);
                for (i = 0; i < 16; i++)
                    if (plain[1 + i] < ' ' || plain[1 + i] > '~')
                        break;
                    else
                        e[E_NAME + i] = plain[1 + i];
                for (; i < 16; i++)
                    e[E_NAME + i] = 0;
                img_slot(a);
                plan_entries(a, 0);
            }
        } else {                            /* C_MOVE: the slot, the new offset */
            off = n == 5 ? get32(plain + 1) : 0;
            b = ext_bytes(get32(ent(a) + E_FRAMES));
            s = get32(ent(a) + E_OFF);
            if (n != 5 || off < DATA0 || (off & 511u) || off > POOL_BYTES - b) {
                status = S_BAD;
            } else if (overlaps(off, b, a) || (off > s && off < s + b)) {
                status = S_ROOM;            /* over another sample, or upwards over itself */
            } else if (off != s) {
                mark_slot(a, 0, 0);         /* no note starts on it while its data move */
                plan_new();
                op(Q_WAITDSP, 4500, 0, 0);
                plan_entry(a);
                op(Q_TASK, J_MOVE, a, off);
                plan_sample(a, off);
                plan_run(ST_DONE);
            }
        }
        reply_state(cmd, status);
    } else if (cmd == C_LOAD) {
        reply_state(cmd, S_OK);
    } else {
        reply(cmd, S_BAD, 0, 0);
    }
}
