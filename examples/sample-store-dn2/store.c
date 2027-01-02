/* SPDX-License-Identifier: GPL-2.0-or-later */
/* sample-store-dn2 1.4 (Digitone II OS 1.12): the SAMPLER machine's samples: a library on the +Drive, 1,016 slots for
 * every project, and the loader that keeps the DSP's sample memory to what the project's list says. 1.3: and the multi-samples of
 * MULTI, machine type 6, with 127 slots for every project (dn2-cfw notes/MSM1-multi-sample-study.md section 11): an entry of kind 2 in the same
 * library, one piece with its zones' table in front of their sound; which zone a note plays is chosen here (multi_knobs).
 * dn2-cfw (github.com/naturarum/dn2-cfw) notes/SMP16-library-format-and-design.md is the contract: the +Drive's tables, the
 * fields in projects, presets and kits, the directory, the USB messages (version 11; 10 without multi-samples). 1.0 (0.6: one library of 64 slots,
 * 'DWS4') is in this file's history and notes/SMP10.
 * 1.4: every sample of ours has an entry in the library that dn2mk2, RIFT and Wishes share, and theirs are never written over (shared.c, notes/SMP17).
 *
 * Who runs what:
 * - the loader task (ld_task, ours, priority 2, below every stock task but the idle one): everything that touches the
 *   +Drive in the background or streams to the DSP. It is woken by ld_sem and always does the same: save what changed
 *   (a transaction in the journal), write a piece of a sample being sent, bring the DSP to what the list says;
 * - the frame interrupt (smps_frame, about 1,500 a second): one operation with the DSP at a time (lk), given by the
 *   loader, which sleeps on dq_sem until it is answered; SAMPLER's knobs; the voices' positions;
 * - the OS's tasks: the USB messages (its MIDI task), a project, preset or kit saved or loaded (its background and screen
 *   tasks), the screens (sample-machine). They change the tables in RAM, mark the sectors that changed and wake the loader.
 *   A record, an entry or a bit is changed with interrupts off, and the loader copies a sector with interrupts off, so a
 *   sector on its way to the +Drive never holds half a change.
 *
 * SMP_TEST (test builds only): CFPEEK, CARD, PROF and X. Without it no message reads the unit's memory.
 */
#include "store.h"

extern void fw_usb_lock(void), fw_usb_unlock(void), fw_usb_put(unsigned length, const void *data);
extern int32_t fw_card_read(u32 sector, u32 bytes, void *buf);
extern int32_t fw_card_write(u32 sector, u32 bytes, const void *buf);
extern u32 fw_fs_write(void *fs, const void *buf, u32 slot, u32 sector, u32 bytes);
extern void fw_lock(void *mutex), fw_unlock(void *mutex);
extern void fw_task_create(void *tcb, void (*entry)(void), u32 prio, void *stack, u32 size);
extern void fw_task_resume(void *tcb);
extern void fw_sem_init(void *sem, u32 count);
extern void fw_sem_take(void *sem);
extern void fw_sem_give(void *sem);

/* --- the +Drive (notes/SMP16 3) --- */
#define PROTO 11u                           /* 10 in 1.2: no multi-samples */
#define S4 0x7c0000u                        /* 0.6's catalog 'DWS4' and its data: only read */
#define S4_DATA (S4 + 128u)
#define S4_END 0x888000u
#define CAT_BYTES 20480u
#define CAT_B_SEC 48u
#define S5_HOME 0x888000u                   /* our tables, unless another firmware's sample lay there first (notes/SMP17) */
#define TAB_SECS 0x5000u
static u32 s5 = S5_HOME;
#define S5 s5
#define SEC_SUPER S5                        /* and 8 on */
#define SEC_JA (S5 + 0x10u)
#define SEC_JB (S5 + 0x90u)
#define SEC_FOLD (S5 + 0x200u)
#define SEC_ACT (S5 + 0x240u)
#define SEC_LIST (S5 + 0x248u)
#define SEC_MARK (S5 + 0x2a0u)
#define SEC_NAMES (S5 + 0x2c0u)             /* what l_another found out (shared.c); a build that does not know of it leaves it alone */
#define SEC_INDEX (S5 + 0x400u)
#define SEC_EXTRA (S5 + 0x1000u)
#define DATA5 0x8c0000u                     /* ours go here and up; the card's last GiB stays free (notes/SMP17) */
#define TOP_RESERVE 0x200000u
#define CARD_MAX 0x2e1a000u                 /* the card as Elektron's OS knows it (notes/SMP3 6) */
#define CARD_SECTORS (*(const volatile u32 *)0x4461c6b0u)
#define UNIT 16u                            /* sectors: a sample's data begin on a multiple */
#define LIST_SECS 72u
#define FOLD_SECS 32u
#define INDEX_SECS 2048u
#define JMAX 100u

#ifndef POOL_BYTES                          /* (a test of ours builds the store with a small one) */
#define POOL_BYTES 0x19000000u              /* the DSP's pool, 0x84000000-0x9D000000 */
#endif
#define DATA0 0x10000u                      /* the first pool offset for samples' data */
#define DIR_MAGIC 0x33535744u               /* 'DWS3' (smp_eng.h) */
#define HEAR_FRAMES 480000u                 /* a sample only listened to: its first ten seconds */

/* --- our region (mod.json: 0x46800000, 16 MB); the buffers on 16 bytes so the +Drive's driver needs no copy --- */
#define IMG ((volatile u16 *)0x46808000u)   /* the DSP's directory as it stands there: 16-bit halves, low first */
#define HEADS SMS_HEADS
#define OUTB ((u8 *)0x46802000u)            /* a sector or two for the USB messages */
#define SECB ((u8 *)0x46803000u)            /* a sector for the loader */
#define LD_BUF ((u8 *)0x46810000u)          /* 64 KiB: a +Drive read */
#define WBUF ((u8 *)0x46820000u)            /* a WRITE's sectors in the pool's byte order (12 KiB) */
#define LD_STACK ((void *)0x46830000u)
#define LD_TCB ((void *)0x46832000u)
#define LD_STACK_BYTES 0x2000u
#define BLOBOF ((volatile u16 *)0x46838000u)        /* library number -> its place in blobs + 1 */
#define JBUF ((u8 *)0x46860000u)            /* the journal's 64 KiB */
#define NEWL ((struct sms_rec *)0x46870000u)        /* a list being read */
#define BITS ((volatile u32 *)0x46880000u)  /* the +Drive's units in use, a bit each (306 KB) */
#define OUTL ((volatile u8 *)0x468e0000u)   /* outlines for the screens: 64 of 256 bytes */
#define PROJ ((u8 *)0x46b00000u)            /* a saved project's kits and pool, read at power-on (1.4 MB) */
#define EARLY ((u8 *)0x46d00000u)           /* the same of a project loaded before the store was ready for it */
#define SNDT ((volatile u16 *)0x46a00000u)  /* relink_all's table: 2,048 heads, then the next one of each number */
#define TAILB ((u8 *)0x46a10000u)           /* a stored kit, while one is saved into its project */
#define ENDB ((u8 *)0x46a20000u)            /* and the last sector of all 129 of that file */
#define ZT SMS_ZT                           /* 1.3: the tables of the multi-samples in the pool, 128 of 20 KB */
#define ZT_N 128u
#define ZT_ROOM 0x5000u
#define KMAP(z) ((volatile u16 *)(0x47100000u + 256u * (z)))        /* its key map: the first zone to try, 0xffff none */
#define RRC(z) ((volatile u32 *)(0x47110000u + 512u * (z)))         /* its round-robin counters, one a key */
/* 0x47120000 to 0x47400000 is left free */
#define LX ((u8 *)0x47400000u)              /* 1.4: the shared library's entries as they lie on the +Drive (1 MB) */
#define LF ((u8 *)0x47500000u)              /* its first 64 folders */
#define LOF ((volatile u16 *)0x47501000u)   /* library number -> its entry there + 1 */
#define FBITS ((volatile u32 *)0x47510000u) /* the units another firmware's samples lie in: never freed */
#define L_N 16384u
#define MVOICE SMS_MVOICE
#define LIST SMS_LIST
#define VIEW SMS_VIEW
#define FOLD SMS_FOLD
#define INDEX SMS_INDEX
#define LD_PIECE 0x10000u
/* nothing of it over anything else */
#define ENDS(p, n, q) _Static_assert((u32)(p) + (n) <= (u32)(q), "the region: " #p)
ENDS(0x46801080u, 4u * 32u, 0x46801100u);                   /* SMS_HEADS */
ENDS(0x46801100u, 4u * 32u, 0x46802000u);                   /* SMS_MVOICE */
ENDS(0x46802000u, 2u * 512u, 0x46803000u);                  /* OUTB */
ENDS(0x46803000u, 512u, 0x46808000u);                       /* SECB */
ENDS(0x46808000u, 4u * (2u + 4u * SMS_LIST_N), 0x46810000u);        /* IMG */
ENDS(0x46810000u, LD_PIECE, 0x46820000u);                   /* LD_BUF */
ENDS(0x46820000u, 2u * 6144u, 0x46830000u);                 /* WBUF */
ENDS(0x46830000u, 0x2000u + 96u, 0x46838000u);              /* LD_STACK, LD_TCB */
ENDS(0x46838000u, 2u * SMS_NUMS, 0x46840000u);              /* BLOBOF */
ENDS(0x46840000u, 32u * SMS_LIST_N, 0x4684a000u);           /* LIST */
ENDS(0x4684a000u, 16u * SMS_LIST_N, 0x46850000u);           /* VIEW */
ENDS(0x46850000u, 32u * SMS_FOLDERS, 0x46860000u);          /* FOLD */
ENDS(0x46860000u, 512u * (1u + JMAX), 0x46870000u);         /* JBUF */
ENDS(0x46870000u, 32u * SMS_LIST_N, 0x46880000u);           /* NEWL */
ENDS(0x46880000u, (CARD_MAX - DATA5) / UNIT / 8u + 4u, 0x468e0000u);    /* BITS */
ENDS(0x468e0000u, 64u * 256u, 0x46900000u);                 /* OUTL */
ENDS(0x46900000u, 64u * SMS_NUMS, 0x46a00000u);             /* INDEX */
ENDS(0x46a00000u, 2u * (2048u + SMS_NUMS), 0x46a10000u);    /* SNDT */
ENDS(0x46a10000u, 0x2a00u, 0x46a20000u);                    /* TAILB */
ENDS(0x46a20000u, 129u * 512u, 0x46b00000u);                /* ENDB */
ENDS(0x46b00000u, 0xc3e000u - 0xae0200u, 0x46d00000u);      /* PROJ */
ENDS(0x46d00000u, 0xc3e000u - 0xae0200u, 0x46e80000u);      /* EARLY */
ENDS(0x46e80000u, ZT_N * ZT_ROOM, 0x47100000u);             /* ZT */
ENDS(0x47100000u, ZT_N * 256u, 0x47110000u);                /* KMAP */
ENDS(0x47110000u, ZT_N * 512u, 0x47120000u);                /* RRC */
ENDS(0x47400000u, 64u * L_N, 0x47500000u);                  /* LX */
ENDS(0x47500000u, 2048u, 0x47501000u);                      /* LF */
ENDS(0x47501000u, 2u * SMS_NUMS, 0x47510000u);              /* LOF */
ENDS(0x47510000u, (CARD_MAX - DATA5) / UNIT / 8u + 4u, 0x47600000u);    /* FBITS; the region goes to 0x47800000 */
_Static_assert((u32)SMS_HEADS == 0x46801080u && (u32)SMS_LIST == 0x46840000u && (u32)SMS_VIEW == 0x4684a000u && (u32)SMS_FOLD == 0x46850000u
               && (u32)SMS_INDEX == 0x46900000u && sizeof(struct sms_rec) == 32 && sizeof(struct sms_ent) == 64
               && sizeof(struct sms_folder) == 32 && sizeof(struct sms_view) == 16, "store.h's part of it");
#define LD_WAIT_FRAMES 1500u                /* a second without the DSP's ready line: the stream has failed */

/* --- the OS's --- */
#define PROJECT_UP (*(const volatile u32 *)0x446488d0u)     /* the project object exists (and the MIDI output) */
#define OS_SLOT (*(const volatile signed char *)0x405ce899u)        /* the active project's slot, -1 not saved */
#define OS_NAME ((const volatile u32 *)0x4121997cu)         /* its name in the live project, 16 bytes */
#define OS_WORK ((const u8 *)0x405ce96cu)                   /* the working project in its stored form */
#define OS_KIT (*(const volatile u32 *)0x800052a0u)         /* the kit that plays */
#define VOICE_TRACK(v) (*(const volatile signed char *)(0x40288305u + 0x14u * (v)))
/* a stored project */
#define P_KIT(k) (0xae0200u + 0x2a00u * (k))
#define P_KITS 129u
#define P_TAIL 0x28b0u                      /* a stored kit ends at 0x28af; its room at 0x2a00 */
#define P_TAIL_BYTES 336u
#define P_POOL 0xc32c04u                    /* 128 stored sounds */
#define P_END 0xc3e000u
#define SND 0x167u                          /* a stored sound; its machine type at 0xf4, word w at 0x1c + 2 w */
#define SND_TYPE 0xf4u
#define SND_SAMP (0x1cu + 2u * 36u)
/* a sound in the project's memory */
#define LIVE_SND 0x48bu
#define LIVE_TYPE 0xdeu
#define T_SAMPLER 5u                        /* machine types; SAMP and MULT are the same word of a sound */
#define T_MULTI 6u
#define LIVE_SAMP 0x4cu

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

enum { S_OK, S_BAD, S_ORDER, S_SUM, S_CARD, S_BUSY, S_ROOM, S_NONE, S_NOTEMPTY, S_FULL };
enum { C_HELLO = 1, C_WRITE = 3, C_STATUS = 5, C_CLEAR = 6, C_X = 8, C_CFPEEK = 10, C_CARD = 11, C_LOAD = 13,
       C_PROF = 14, C_OUTLINE = 17, C_PUT = 18, C_END = 19, C_ABORT = 20, C_REMOVE = 21, C_RENAME = 22,
       C_LIB = 32, C_FOLDERS, C_SLOTS, C_SLOT, C_ASSIGN, C_SWAP, C_FILE, C_MKDIR, C_RENDIR, C_RMDIR, C_MVDIR, C_READ };
enum { ST_IDLE, ST_WAITDSP, ST_LOADING, ST_CHECKING, ST_DIR, ST_SAVING };
enum { Q_WAITDSP = 1, Q_RESET, Q_WORDS, Q_LPON, Q_DRAIN, Q_LPOFF, Q_VERIFY, Q_PEEK };

/* --- small things --- */
static inline u32 irq_off(void)
{
    u32 s;
    __asm__ volatile("move.w %%sr,%0\n\tmove.w #0x2700,%%sr" : "=d"(s) : : "memory", "cc");
    return s;
}

static inline void irq_on(u32 s)
{
    __asm__ volatile("move.w %0,%%sr" : : "d"(s) : "memory", "cc");
}

static u32 get32(const volatile u8 *p)
{
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
}

static u32 get16(const volatile u8 *p)
{
    return ((u32)p[0] << 8) | p[1];
}

static void put32(volatile u8 *p, u32 v)
{
    p[0] = (u8)(v >> 24);
    p[1] = (u8)(v >> 16);
    p[2] = (u8)(v >> 8);
    p[3] = (u8)v;
}

static void put16(volatile u8 *p, u32 v)
{
    p[0] = (u8)(v >> 8);
    p[1] = (u8)v;
}

/* the copies are routines of their own, never inlined: GCC 16.2 once wrote one as move.b (a0)+,(0,a0,d1.l), which the
   ColdFire stores one byte too high (scripts/sma_unit.py; the harness looks for that instruction in what is built) */
static void __attribute__((noinline)) copy8(volatile u8 *d, const volatile u8 *s, u32 n)
{
    while (n--)
        *d++ = *s++;
}

static void __attribute__((noinline)) copy32(volatile void *d, const volatile void *s, u32 longs)
{
    volatile u32 *a = d;
    const volatile u32 *b = s;
    while (longs--)
        *a++ = *b++;
}

static void __attribute__((noinline)) zero32(volatile void *d, u32 longs)
{
    volatile u32 *a = d;
    while (longs--)
        *a++ = 0;
}

/* gcc's own calls for struct copies */
void *memcpy(void *d, const void *s, unsigned n)
{
    copy8(d, s, n);
    return d;
}

void *memset(void *d, int c, unsigned n)
{
    volatile u8 *p = d;
    while (n--)
        *p++ = (u8)c;
    return d;
}

/* CRC-32 (IEEE 802.3, zlib's) */
static u32 crc_t[256];
static u32 crc_run(u32 c, const volatile u8 *p, u32 n)
{
    u32 i, k, x;
    if (!crc_t[1])
        for (i = 0; i < 256; i++) {
            x = i;
            for (k = 0; k < 8; k++)
                x = (x >> 1) ^ (0xEDB88320u & (0u - (x & 1u)));
            crc_t[i] = x;
        }
    while (n--)
        c = (c >> 8) ^ crc_t[(c ^ *p++) & 0xffu];
    return c;
}

static u32 crc32(const volatile u8 *p, u32 n)
{
    return ~crc_run(0xffffffffu, p, n);
}

/* a name of printable characters into a field of n bytes, the rest zero */
static void put_name(volatile char *d, const volatile u8 *s, u32 n)
{
    u32 i;
    for (i = 0; i < n && s[i] >= ' ' && s[i] <= '~'; i++)
        d[i] = (char)s[i];
    for (; i < n; i++)
        d[i] = 0;
}

/* --- state --- */
volatile struct sms_status sms;
static u32 ld_sem[2], dq_sem[2];            /* {count, waiter}: work for the loader; its operation is answered */
static volatile u32 frame_count;            /* the engine's frames, about 1,500 a second */
static volatile u32 wake_at;                /* the frame the loader sleeps until, 0 none */
static volatile int32_t card_res;           /* the +Drive's last result */

static volatile u32 d_misc, d_list[3], d_fold, d_index[64];         /* sectors to save: misc 1 the superblock, 2 the
                                               active project's header; then a bit a sector */
static volatile u32 l_del[L_N / 32u], l_due[SMS_NUMS / 32u], l_del_due;     /* the shared library: entries to clear, numbers whose entry is to be written */
static volatile u32 l_doubt[SMS_NUMS / 32u];        /* numbers whose place may be another's by now: no entry, and the place is never freed */
static u32 l_strange;                       /* a list of theirs that we do not know: nothing at all is written (cardw), and nothing new comes */
static volatile u32 jseq, home_due;         /* the journal's sequence; sectors of it still to reach their places */

static volatile u32 card_end, units_n, units_free, n_samples, n_folders, birth_next, num_next;
static u16 legacy[65];                      /* 0.6's slots 1..64 as library numbers */
static volatile u32 legacy_seq;
static volatile u32 list_used, need_bytes;  /* the project's used slots; what its samples take in the pool */

static volatile struct {
    int32_t slot;                           /* the project the active list belongs to, as saved with it */
    u32 name[4];
    u32 gen;
} act;
static volatile u32 id_seen;                /* the loader has compared it with the OS's since power-on */
static volatile u32 act_until;              /* act names no project: until the OS's slot is no longer act_was, or this frame at the latest; 0 it does */
static volatile int32_t act_was;
static volatile u32 relink_due;             /* the list may name samples without their numbers */
static u32 early_name[4];
static volatile u32 take_due;               /* a project came before the loader had looked at the OS's: 1 loaded (EARLY has
                                               its kits), 2 new */

static volatile struct {
    u32 open, busy, finish;                 /* busy: a piece is with the loader; finish: END's work is */
    u32 num, have, sum, crc;
    u32 off, bytes, psum, pcrc;             /* the piece */
    u32 unit, units;
    u32 adl, padl;                          /* the Adler-32 the shared library wants, as crc and pcrc */
} put;
static struct sms_ent put_e;
static u8 put_req[306];                     /* PUT's own words, to know the same one again; the outline at 46 */

#define BLOBS 1300u                         /* at most 1,023 + 127 slots and 8 guests can be wanted, and a run is 64 */
static struct blob { u32 off, bytes, frames; u16 num; u16 part; } blobs[BLOBS];     /* what lies in the pool, by place */
static volatile u32 n_blobs;
static volatile u32 badsum[512], noroom[512];       /* by library number */
static volatile u32 dsp_fresh;              /* the DSP's pool and directory are ours since its last reset */
static volatile u32 dir_on;                 /* its magic is written */
static volatile u32 dir_frame;              /* when an entry last changed: voices on it fade until a little later */
static volatile u32 link_fails, fail_rev;   /* loads in a row that failed: three, and nothing is tried until something
                                               changes or LOAD asks */
static volatile u32 stop_load;              /* another project: the running load ends at its next piece */
static volatile u32 mute;                   /* another project's list, the old directory: no note starts */
static u32 marked, tries;                   /* the +Drive's mark: how many loads after a power-on were begun and did not
                                               end; the running one counted */

#define GUESTS 9u
static volatile struct { u16 num, part; u32 used; } guest[GUESTS];  /* 1..7: samples heard without a slot; 8: a multi-sample */
static volatile u32 gwant;                  /* the number a voice asked for, bit 16: all of it */
static u32 run_guest;                       /* the guest the running load is for, 0 a slot */
static u32 run_rev;                         /* rev_list when it was planned */
static u32 bar_has;                         /* guest 8 is the multi-sample the +Drive browser's bar rests on, not one a voice asked for */
static u32 slots_first;                     /* a guest gave way to a slot, or found no room: no guest is loaded until every slot has what it can have */
static u32 last_turn;                       /* the running guest was picked after the slots: if there is no room for it now, there is none */
static volatile u32 again_at;               /* when a voice last had the loader look once more whether there is room for its guest */
static volatile u32 full_at;                /* when a voice's request found every guest's place in use; 0 never */
/* 1.3: the multi-samples' tables (ZT). zt_num: whose, 0 free. zt_of: by slot n - 1024, its table's place + 1 while the DSP has the
   slot's entry, 0: no note picks a zone from it. The frame interrupt reads zt_of; only the loader writes any of it */
static volatile u16 zt_num[ZT_N], zt_of[SMS_LIST_N - SMS_MULTI];
static u16 dir_num[SMS_LIST_N - SMS_MULTI];         /* the multi-sample whose entry dir_sync gave the DSP for each of those slots: the list may
                                               name another one by the time the DSP has it */
static volatile struct { u32 on, track, raw, word; } hear;

#ifdef SMP_TEST
static volatile u32 x_state, x_addr, x_value;        /* X: a DSP word asked for */
#endif
static volatile u32 kicked;                 /* there is work for the loader */
static volatile u32 save_failed;            /* the +Drive refused the last transaction: tried again at the next change */

static u16 ol_num[64];                      /* whose outlines OUTL has */
static volatile u32 ol_want, ol_next;

static void kick(void)
{
    kicked = 1;
    fw_sem_give(ld_sem);
}

static u32 ext_bytes(u32 frames)            /* a sample's bytes on the +Drive and in the pool: whole sectors */
{
    return (2u * frames + 511u) & ~511u;
}

static u32 bit(const volatile u32 *w, u32 i)
{
    return (w[i >> 5] >> (i & 31u)) & 1u;
}

static void setbit(volatile u32 *w, u32 i, u32 on)
{
    u32 s = irq_off();
    if (on)
        w[i >> 5] |= 1u << (i & 31u);
    else
        w[i >> 5] &= ~(1u << (i & 31u));
    irq_on(s);
}

/* --- the tables: every change marks its sector and moves a revision --- */
static void index_changed(u32 num)
{
    volatile struct sms_ent *e = &INDEX[num];
    e->crc = crc32((const volatile u8 *)e, 60);
    setbit(d_index, num >> 3, 1);
    sms.rev_lib++;
}

static void fold_changed(u32 f)
{
    volatile struct sms_folder *p = &FOLD[f];
    p->crc = crc32((const volatile u8 *)p, 28);
    setbit(&d_fold, f >> 4, 1);
    sms.rev_lib++;
}

static void list_changed(u32 n)
{
    setbit(d_list, n >> 4, 1);
    sms.rev_list++;
}

static u32 num_ok(u32 num)                  /* a sample or a multi-sample of the library */
{
    return num >= 1 && num <= SMS_NUM_MAX && (INDEX[num].kind == 1 || INDEX[num].kind == 2);
}

static u32 num_for(u32 n, u32 num)          /* one that slot n can hold */
{
    return num_ok(num) && INDEX[num].kind == SMS_KIND(n);
}

static u32 slot_lo(u32 kind)                /* the slots of a kind: from slot_lo to before slot_hi */
{
    return kind == 2 ? SMS_MULTI + 1u : 1u;
}

static u32 slot_hi(u32 kind)
{
    return kind == 2 ? SMS_LIST_N : SMS_SLOTS;
}

/* a slot's record of library sample num: by its id, or by its sum while that is not known (0.6's, until loaded) */
static void rec_fill(struct sms_rec *r, u32 num)
{
    zero32(r, 8);
    r->num = (u16)num;
    r->flags = INDEX[num].id ? 3 : 1;
    r->sum = INDEX[num].id ? INDEX[num].id : INDEX[num].sum;
    r->frames = INDEX[num].frames;
    r->hz = INDEX[num].hz;
    put_name(r->name, (const volatile u8 *)INDEX[num].name, 16);
}

/* library sample num has this sound; flags as in a record: bit 1, sum is its id */
static u32 same_sound(u32 num, u32 flags, u32 sum, u32 frames)
{
    const volatile struct sms_ent *e = &INDEX[num];
    return num_ok(num) && frames && e->frames == frames && ((flags & 2u) ? e->id : e->sum) == sum;
}

/* slot n names library sample num (0: n is emptied) */
static void rec_set(u32 n, u32 num)
{
    struct sms_rec r;
    u32 s;
    if (num)
        rec_fill(&r, num);
    else
        zero32(&r, 8);
    s = irq_off();
    copy32(&LIST[n], &r, 8);
    irq_on(s);
    list_changed(n);
}

static u32 slot_n_ok(u32 n)
{
    return n >= 1 && n < SMS_LIST_N && (n & 127u);
}

/* what a list of numbers takes in the pool, each sample counted once. The scratch is the caller's: the loader, the screen
   and the MIDI task can be in here at once */
struct scratch { u16 nums[SMS_LIST_N]; u32 seen[512]; };
static u32 pool_sum(struct scratch *t)
{
    const u16 *nums = t->nums;
    u32 *seen = t->seen;
    u32 n, num, b = 0;
    zero32(seen, 512);
    for (n = 1; n < SMS_LIST_N; n++) {
        num = nums[n];
        if (num && !((seen[num >> 5] >> (num & 31u)) & 1u) && num_ok(num)) {
            seen[num >> 5] |= 1u << (num & 31u);
            b += ext_bytes(INDEX[num].frames);
        }
    }
    return b;
}

static void list_nums(struct scratch *t)
{
    u32 n;
    t->nums[0] = 0;
    for (n = 1; n < SMS_LIST_N; n++)
        t->nums[n] = LIST[n].num;
}

/* (the loader) what the state says of the project */
static void list_count(void)
{
    static struct scratch t;
    u32 n, used = 0;
    list_nums(&t);
    need_bytes = pool_sum(&t);
    for (n = 1; n < SMS_SLOTS; n++)
        used += LIST[n].flags & 1u;
    list_used = used;
}

u32 sms_slot_of(u32 num)
{
    u32 n;
    if (num)
        for (n = 1; n < SMS_LIST_N; n++)
            if (LIST[n].num == num && (n & 127u))
                return n;
    return 0;
}

u32 sms_first_free(u32 from)
{
    u32 n, lo = slot_lo(SMS_KIND(from)), hi = slot_hi(SMS_KIND(from));
    for (n = from < lo ? lo : from; n < hi; n++)
        if ((n & 127u) && !(LIST[n].flags & 1u))
            return n;
    return from > lo ? sms_first_free(lo) : 0;
}

u32 sms_put_slot(u32 n, u32 num)
{
    static struct scratch t;
    if (!sms.ready || !id_seen)             /* no change before the list is this project's */
        return S_BUSY;
    if (!slot_n_ok(n) || !num_for(n, num))
        return S_NONE;
    list_nums(&t);
    t.nums[n] = (u16)num;
    if (pool_sum(&t) > POOL_BYTES - DATA0)
        return S_ROOM;
    rec_set(n, num);
    sms.held = 0;
    kick();
    return S_OK;
}

u32 sms_clear_slot(u32 n)
{
    if (!sms.ready || !id_seen || !slot_n_ok(n))
        return S_BUSY;
    rec_set(n, 0);
    kick();
    return S_OK;
}

void sms_unhold(void)
{
    sms.held = 0;
    link_fails = 0;
    zero32(badsum, 512);
    kick();
}

/* SAMP's word (or MULT's: kind 2) for a sound that is put on a track or into the pool: a library value gets the slot that has the
   sample, or the first empty one. Looked up and taken with interrupts off: two tasks must not take the same */
static u32 adopt(u32 w, u32 kind)
{
    u32 num, n, s;
    if (!SMS_DIRECT(w) || !sms.ready || !id_seen)
        return w;
    num = SMS_NUM(w);
    if (!num_ok(num) || INDEX[num].kind != kind)
        return w;
    s = irq_off();
    n = sms_slot_of(num);
    if (!n) {
        n = sms_first_free(slot_lo(kind));
        if (n)
            LIST[n].flags = 1;
    }
    irq_on(s);
    if (!n)
        return w;
    if (LIST[n].num != num)
        rec_set(n, num);
    sms.held = 0;
    kick();
    return SMS_WORD(n);
}

/* --- the +Drive's units in use --- */
static u32 ones(u32 w)
{
    w -= (w >> 1) & 0x55555555u;
    w = (w & 0x33333333u) + ((w >> 2) & 0x33333333u);
    return (((w + (w >> 4)) & 0x0f0f0f0fu) * 0x01010101u) >> 24;
}

static u32 units_mask(u32 i, u32 end)       /* the bits from i on in its word, below end */
{
    u32 m = 0xffffffffu << (i & 31u);
    return end - (i & ~31u) < 32u ? m & ((1u << (end & 31u)) - 1u) : m;
}

static void units_mark(u32 u, u32 n, u32 on)    /* 1.4: what lies in another firmware's sample is never free */
{
    u32 i, m, w, v, s, end = n > units_n || u > units_n - n ? units_n : u + n;
    for (i = u; i < end; i = (i | 31u) + 1u) {
        m = units_mask(i, end);
        s = irq_off();
        w = BITS[i >> 5];
        v = on ? w | m : w & (~m | FBITS[i >> 5]);
        BITS[i >> 5] = v;
        units_free += ones(w) - ones(v);
        irq_on(s);
    }
}

static u32 units_find(u32 n)                /* the first run of n free units, or ~0 */
{
    u32 i = 0, run = 0;
    while (i < units_n) {
        if (!(i & 31u) && BITS[i >> 5] == 0xffffffffu) {
            run = 0;
            i += 32;
            continue;
        }
        if (!(i & 31u) && BITS[i >> 5] == 0 && i + 32u <= units_n) {
            run += 32;
            i += 32;
        } else {
            run = bit(BITS, i) ? 0 : run + 1;
            i++;
        }
        if (run >= n)
            return i - run;
    }
    return 0xffffffffu;
}

static u32 units_of(u32 frames)
{
    return ((ext_bytes(frames) >> 9) + UNIT - 1u) / UNIT;
}

static void ent_units(u32 num, u32 on)
{
    if (INDEX[num].sector >= DATA5)
        units_mark((INDEX[num].sector - DATA5) / UNIT, units_of(INDEX[num].frames), on);
}

/* sample num leaves the library: its slots keep what they were called, without a number. Its place on the +Drive is free at
   once: put_piece saves this before it writes there */
static void drop_num(u32 num)
{
    u32 n, s;
    ent_units(num, 0);
    for (n = 1; n < GUESTS; n++)
        if (guest[n].num == num)
            guest[n].num = 0;
    s = irq_off();
    if (LOF[num]) {                         /* its entry in the shared library goes first: commit */
        setbit(l_del, LOF[num] - 1u, 1);
        l_del_due = 1;
        LOF[num] = 0;
    }
    zero32(&INDEX[num], 16);
    irq_on(s);
    setbit(l_doubt, num, 0);
    setbit(d_index, num >> 3, 1);
    n_samples--;
    sms.rev_lib++;
    for (n = 1; n < SMS_LIST_N; n++)
        if (LIST[n].num == num) {
            LIST[n].num = 0;
            list_changed(n);
        }
    for (n = 1; n <= 64; n++)
        if (legacy[n] == num) {
            legacy[n] = 0;
            d_misc |= 1u;
        }
}

/* a sample by its sound (or a multi-sample: kind 2): the number a record names, if it is still that one, else any that is */
static u32 num_by_sound(u32 num, u32 flags, u32 sum, u32 frames, u32 kind)
{
    if (same_sound(num, flags, sum, frames) && INDEX[num].kind == kind)
        return num;
    for (num = 1; num <= SMS_NUM_MAX; num++)
        if (same_sound(num, flags, sum, frames) && INDEX[num].kind == kind)
            return num;
    return 0;
}

/* (the loader) the used slots without a number: each looked up by its sound, through a table by the samples' lengths */
static void relink_all(void)
{
    volatile u16 *head = SNDT, *next = SNDT + 2048;
    u32 n, num, s, k, made = 0;
    relink_due = 0;
    for (n = 1; n < SMS_LIST_N; n++) {
        if (!(LIST[n].flags & 1u) || LIST[n].num || !LIST[n].frames)
            continue;
        if (!made) {
            made = 1;
            zero32(head, 1024);
            for (num = SMS_NUM_MAX; num; num--)
                if (num_ok(num)) {
                    k = (INDEX[num].frames ^ (INDEX[num].frames >> 11)) & 2047u;
                    next[num] = head[k];
                    head[k] = (u16)num;
                }
        }
        k = (LIST[n].frames ^ (LIST[n].frames >> 11)) & 2047u;
        for (num = head[k]; num; num = next[num]) {
            s = irq_off();
            k = (LIST[n].flags & 1u) && !LIST[n].num && num_for(n, num)
                && same_sound(num, LIST[n].flags, LIST[n].sum, LIST[n].frames);
            if (k)
                LIST[n].num = (u16)num;
            irq_on(s);
            if (k) {
                list_changed(n);
                break;
            }
        }
    }
}

/* --- saving: a transaction through the journal (loader task) --- */
static u32 jn;                              /* its sectors so far */

static void jput(volatile u32 *w, u32 i, u32 sector, const volatile void *src)
{
    u32 s;
    if (jn >= JMAX)
        return;
    s = irq_off();
    if ((w[i >> 5] >> (i & 31u)) & 1u) {
        w[i >> 5] &= ~(1u << (i & 31u));
        copy32(JBUF + 512u * (1u + jn), src, 128);
        irq_on(s);
        put32(JBUF + 16u + 4u * jn, sector);
        jn++;
    } else {
        irq_on(s);
    }
}

static void seal(volatile u8 *b)            /* a sector's own checksum */
{
    put32(b + 508, crc32(b, 508));
}

static void super_build(volatile u8 *b)
{
    u32 n;
    zero32(b, 128);
    copy8(b, (const u8 *)"DWS5", 4);
    put32(b + 4, 5);
    put32(b + 8, legacy_seq);
    for (n = 1; n <= 64; n++)
        put16(b + 16 + 2 * (n - 1), legacy[n]);
    seal(b);
}

static void act_build(volatile u8 *b)
{
    u32 i;
    zero32(b, 128);
    copy8(b, (const u8 *)"DWSA", 4);
    put32(b + 4, act.gen);
    put32(b + 8, (u32)act.slot);
    for (i = 0; i < 4; i++)
        put32(b + 12 + 4 * i, act.name[i]);
    seal(b);
}

#define L_LOCKED (-20)                      /* the +Drive's last result (STATUS) while l_strange: the page says what helps */
static int32_t cardw(u32 sector, u32 bytes, const void *buf)
{
    int32_t r = l_strange ? L_LOCKED : fw_card_write(sector, bytes, buf);
    if (r)
        card_res = r;
    return r;
}

static int32_t cardr(u32 sector, u32 bytes, void *buf)
{
    int32_t r = fw_card_read(sector, bytes, buf);
    if (r)
        card_res = r;
    return r;
}

static u32 le32(const volatile u8 *p)
{
    return p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

#include "shared.c"

/* the sectors of a journal place (in b) to their places, neighbours in one write */
static int32_t homes(const u8 *b)
{
    u32 n = get32(b + 8), i, k, s;
    int32_t r;
    for (i = 0; i < n; i += k) {
        s = get32(b + 16 + 4 * i);
        for (k = 1; i + k < n && get32(b + 16 + 4 * (i + k)) == s + k; k++)
            ;
        if (s < S5 || s >= SEC_EXTRA || k > SEC_EXTRA - s)
            continue;                       /* never outside the tables */
        r = cardw(s, 512u * k, b + 512u * (1u + i));
        if (r)
            return r;
    }
    return 0;
}

static u32 dirty(void)
{
    u32 i, d = d_misc | d_list[0] | d_list[1] | d_list[2] | d_fold | home_due | l_del_due;
    for (i = 0; i < 64; i++)
        d |= d_index[i];
    return d;
}

/* a sector that did not reach the journal is marked again */
static void jundo(void)
{
    u32 i, s;
    for (i = 0; i < jn; i++) {
        s = get32(JBUF + 16 + 4 * i);
        if (s < SEC_FOLD)
            d_misc |= 1u;
        else if (s < SEC_ACT)
            setbit(&d_fold, s - SEC_FOLD, 1);
        else if (s == SEC_ACT)
            d_misc |= 2u;
        else if (s < SEC_INDEX)
            setbit(d_list, s - SEC_LIST, 1);
        else
            setbit(d_index, s - SEC_INDEX, 1);
    }
}

/* everything marked, a hundred sectors a transaction: whole in the journal first, then in its places. -> 0, or the
   +Drive's error, and what was not saved stays marked */
static void act_follow(void);
static int32_t commit(void)
{
    u32 i, w, m, s;
    int32_t r;
    while (dirty()) {
        sms.step = ST_SAVING;
        act_follow();
        if (l_del_due) {
            r = l_drops();
            if (r)
                return r;
        }
        if (home_due) {                     /* a transaction in the journal that did not reach its places yet */
            r = homes(JBUF);
            if (r)
                return r;
            home_due = 0;
            continue;
        }
        zero32(JBUF, 128);
        jn = 0;
        s = irq_off();
        m = d_misc;
        d_misc = 0;
        irq_on(s);
        if (m & 2u) {
            act_build(JBUF + 512u * (1u + jn));
            put32(JBUF + 16u + 4u * jn, SEC_ACT);
            jn++;
        }
        for (i = 0; i < LIST_SECS; i++)
            jput(d_list, i, SEC_LIST + i, &LIST[16 * i]);
        for (i = 0; i < FOLD_SECS; i++)
            jput(&d_fold, i, SEC_FOLD + i, &FOLD[16 * i]);
        for (w = 0; w < 64 && jn < JMAX; w++)
            if (d_index[w])
                for (i = 32 * w; i < 32 * w + 32; i++)
                    jput(d_index, i, SEC_INDEX + i, &INDEX[8 * i]);
        if (m & 1u) {                       /* it says which state of 0.6's list is in the library: only with the last of the entries */
            for (i = 0, w = d_list[0] | d_list[1] | d_list[2] | d_fold; i < 64; i++)
                w |= d_index[i];
            if (!w && jn + 2u <= JMAX) {
                super_build(JBUF + 512u * (1u + jn));
                super_build(JBUF + 512u * (2u + jn));
                put32(JBUF + 16u + 4u * jn, SEC_SUPER);
                put32(JBUF + 20u + 4u * jn, SEC_SUPER + 8u);
                jn += 2;
            } else {
                s = irq_off();
                d_misc |= 1u;
                irq_on(s);
            }
        }
        if (!jn)
            break;
        if (d_misc & 2u) {                  /* another project came while this was put together: its list may be in here, with the header of the one before */
            jundo();
            continue;
        }
        copy8(JBUF, (const u8 *)"DWSJ", 4);
        put32(JBUF + 4, jseq + 1u);
        put32(JBUF + 8, jn);
        put32(JBUF + 12, crc32(JBUF + 512, 512u * jn));
        seal(JBUF);
        r = l_del_due ? l_drops() : 0;      /* removed since: their entries before ours here too */
        if (!r)
            r = cardw((jseq + 1u) & 1u ? SEC_JB : SEC_JA, 512u * (1u + jn), JBUF);
        if (r) {
            jundo();
            return r;
        }
        jseq++;
        home_due = 1;
        card_res = 0;
    }
    return 0;
}

/* --- a project's list in its own file (notes/SMP16 4): the unused end of each stored kit has ten slots, on their own and
   with their own checksum, so that nothing the OS does to one kit touches the others'. The ends of kits 116 to 128 have no
   slots: they say that the list is whole, and are written last --- */
#define TAIL_MAGIC 0x4457534cu              /* 'DWSL' */
#define P_MARKS 116u
struct ptail {
    struct sms_rec rec[10];                 /* n = 10 k + 1 on, zero for an empty slot */
    u32 magic, crc;                         /* of the byte k and the records */
    u32 hash;                               /* of the kit's own bytes: another one, and a firmware without the list saved it */
    u32 name;                               /* the CRC-32 of the project's name */
};
_Static_assert(sizeof(struct ptail) == P_TAIL_BYTES && 10u * P_MARKS >= SMS_LIST_N - 1u && P_TAIL + P_TAIL_BYTES == 0x2a00u, "ptail");

static u32 tail_crc(u32 k, const struct ptail *t)
{
    u8 b = (u8)k;
    return ~crc_run(crc_run(0xffffffffu, &b, 1), (const u8 *)t->rec, 320);
}

static u32 tail_ok(u32 k, const struct ptail *t)
{
    return t->magic == TAIL_MAGIC && t->crc == tail_crc(k, t);
}

static void tail_seal(u32 k, struct ptail *t)
{
    t->magic = TAIL_MAGIC;
    t->crc = tail_crc(k, t);
}

static u32 kit_hash(const u8 *kit)
{
    const u32 *p = (const u32 *)kit;
    u32 i, h = 0x44575331u;
    for (i = 0; i < 0x28acu / 4u; i++)
        h = ((h << 5) | (h >> 27)) + p[i];
    return h;
}

static u32 rec_n_ok(u32 n)                  /* a record's place: a slot, or one of the 128 for multi-samples */
{
    return n >= 1 && n < SMS_LIST_N && (n >= SMS_SLOTS || (n & 127u));
}

static void tail_live(u32 k, struct ptail *t)       /* kit k's ten, as the active list has them */
{
    u32 j, n, s;
    zero32(t->rec, 80);
    for (j = 0; j < 10; j++) {
        n = 10u * k + j + 1u;
        if (!rec_n_ok(n))
            continue;
        s = irq_off();
        if (LIST[n].flags & 1u)
            copy32(&t->rec[j], &LIST[n], 8);
        irq_on(s);
    }
}

extern u32 (*const wt_type)(const u8 *snd);  /* wide-types-dn2: a stored sound's machine, also from its new number. Weak: 0 without it */

static u32 snd_type(const u8 *snd)
{
    return wt_type ? wt_type(snd) : snd[SND_TYPE];
}

static u32 p_uses_sampler(const u8 *st)
{
    u32 k, i;
    for (k = 0; k < P_KITS; k++)
        for (i = 0; i < 16; i++)
            if (snd_type(st + P_KIT(k) + 0x3c + SND * i) == 5)
                return 1;
    for (i = 0; i < 128; i++)
        if (snd_type(st + P_POOL + SND * i) == 5)
            return 1;
    return 0;
}

/* the OS has packed the project at st and writes it next */
void smps_project_packed(u8 *st)
{
    struct ptail *t;
    u32 k, name = crc32(st + 8, 16);
    if (!sms.ready || !id_seen || take_due)         /* the list is not there yet: the file keeps the one it was loaded with */
        return;
    for (k = 0; k < P_KITS; k++) {
        t = (struct ptail *)(st + P_KIT(k) + P_TAIL);
        tail_live(k, t);
        t->hash = kit_hash(st + P_KIT(k));
        t->name = name;
        tail_seal(k, t);
    }
}

/* Is the list these ends hold this project's? None of the marks: there is none, or it was never finished. A kit whose own hash
   does not fit was saved since by a firmware that does not know the list; still this project's if the name is, but under
   another name it is what that firmware left there from the project before */
struct judged { u32 mark, foreign, other; };

static u32 judge(struct judged *g, u32 k, const struct ptail *t, const u8 *kit, u32 name)       /* kit 0: its bytes not looked at */
{
    if (!tail_ok(k, t)) {
        g->foreign = 1;
        return 0;
    }
    g->mark |= k >= P_MARKS;
    g->other |= t->name != name;
    g->foreign |= kit && t->hash != kit_hash(kit);
    return 1;
}

static u32 ours(const struct judged *g)
{
    return g->mark && !(g->foreign && g->other);
}

/* the OS saves one kit (kit, as kit kk) or a pattern (kit 0) into the project in slot, without the rest: the file's list gets
   the slots as they are now, so that what is saved plays after a load as it does here; what only the file has stays. The kit
   gets its end. -> 0, or the OS's error, and then nothing of the OS's own is written either. The OS's file system is locked */
static u32 to_project(void *fs, u32 slot, u8 *kit, u32 kk)
{
    static struct ptail live;
    struct judged g = { 0, 0, 0 };
    struct ptail *t;
    u32 base = (slot + 11u) << 15, k, j, name, good, ok, ch, r, last;
    if (kit)
        zero32(kit + P_TAIL, P_TAIL_BYTES / 4u);    /* the OS's buffer may hold another project's */
    if (fw_card_read(base, 512, TAILB))
        return 2;
    name = crc32(TAILB + 8, 16);
    if (!sms.ready || !id_seen || take_due || (int32_t)slot != OS_SLOT) {           /* not our list: the kit keeps its end */
        if (!kit)
            return 0;
        if (fw_card_read(base + (P_KIT(kk) >> 9), 0x2a00, TAILB))
            return 2;
        t = (struct ptail *)(TAILB + P_TAIL);
        if (judge(&g, kk, t, TAILB, name) && !(g.foreign && g.other)) {
            copy32(kit + P_TAIL, t, P_TAIL_BYTES / 4u);
            ((struct ptail *)(kit + P_TAIL))->hash = kit_hash(kit);
        }
        return 0;
    }
    for (k = 0; k < P_KITS; k++) {
        if (fw_card_read(base + (P_KIT(k) >> 9) + 20u, 512, ENDB + 512u * k))
            return 2;
        judge(&g, k, (struct ptail *)(ENDB + 512u * k + P_TAIL - 0x2800u), 0, name);
    }
    if (g.mark && g.other && !g.foreign)            /* renamed, or another firmware's: the kits themselves tell */
        for (k = 0; k < P_KITS; k++) {
            if (fw_card_read(base + (P_KIT(k) >> 9), 0x2a00, TAILB))
                return 2;
            judge(&g, k, (struct ptail *)(TAILB + P_TAIL), TAILB, name);
        }
    good = ours(&g);
    if (!good)                                      /* a new list: its marks go first and come last */
        for (k = P_MARKS; k < P_KITS; k++) {
            t = (struct ptail *)(ENDB + 512u * k + P_TAIL - 0x2800u);
            if (t->magic != TAIL_MAGIC)
                continue;
            t->magic = 0;
            r = fw_fs_write(fs, ENDB + 512u * k, slot, (P_KIT(k) >> 9) + 20u, 512);
            if (r)
                return r;
        }
    for (k = 0; k < P_KITS; k++) {
        t = (struct ptail *)(ENDB + 512u * k + P_TAIL - 0x2800u);
        ok = good && tail_ok(k, t);
        ch = !ok || t->name != name;
        tail_live(k, &live);
        if (!ok)
            zero32(t, P_TAIL_BYTES / 4u);
        for (j = 0; j < 10; j++) {
            if (!(live.rec[j].flags & 1u) || (live.rec[j].flags == t->rec[j].flags && live.rec[j].sum == t->rec[j].sum
                                              && live.rec[j].frames == t->rec[j].frames))
                continue;
            copy32(&t->rec[j], &live.rec[j], 8);
            ch = 1;
        }
        last = kit && k == kk;
        if (ch) {
            if (!ok) {
                if (fw_card_read(base + (P_KIT(k) >> 9), 0x2a00, TAILB))
                    return 2;
                t->hash = kit_hash(TAILB);
            }
            t->name = name;
            tail_seal(k, t);
            if (!(last && ok)) {                    /* the kit being saved brings its own, right after this */
                r = fw_fs_write(fs, ENDB + 512u * k, slot, (P_KIT(k) >> 9) + 20u, 512);
                if (r)
                    return r;
            }
        }
        if (last) {
            copy32(kit + P_TAIL, t, P_TAIL_BYTES / 4u);
            ((struct ptail *)(kit + P_TAIL))->hash = kit_hash(kit);
        }
    }
    return 0;
}

/* the two calls of the OS's own "write into a project's file" that save a part of one (0x4003ffca, 0x40044192). Its lock,
   which the same task may take again, is held from our first read to the OS's write */
static u32 part_to_project(void *fs, u8 *buf, u32 slot, u32 sector, u32 bytes, u8 *kit, u32 kk)
{
    void *lock = (u8 *)fs + 0x1e030;
    u32 r = 0;
    fw_lock(lock);
    if (slot < 128u)                                /* 128 is the temp area */
        r = to_project(fs, slot, kit, kk);
    if (!r)
        r = fw_fs_write(fs, buf, slot, sector, bytes);
    fw_unlock(lock);
    return r;
}

u32 smps_kit_to_project(void *fs, u8 *kit, u32 slot, u32 sector, u32 bytes)
{
    u32 k = (sector - (P_KIT(0) >> 9)) / 21u;
    if (bytes != 0x2a00u || k >= P_KITS)
        return fw_fs_write(fs, kit, slot, sector, bytes);
    return part_to_project(fs, kit, slot, sector, bytes, kit, k);
}

u32 smps_pattern_to_project(void *fs, u8 *pattern, u32 slot, u32 sector, u32 bytes)
{
    return part_to_project(fs, pattern, slot, sector, bytes, 0, 0);
}

/* NEWL becomes the project's list */
static void list_install(void)
{
    u32 n, s;
    mute = 1;                               /* no note starts until the DSP's directory is the new list's */
    stop_load = 1;
    for (n = 1; n < SMS_LIST_N; n++) {
        s = irq_off();
        copy32(&LIST[n], &NEWL[n], 8);
        irq_on(s);
    }
    for (n = 0; n < LIST_SECS; n++)
        setbit(d_list, n, 1);
    s = irq_off();
    d_misc |= 2u;
    act.gen++;
    hear.on = 0;
    irq_on(s);
    relink_due = 1;                         /* the loader's: many slots, a long library */
    sms.rev_list++;
    sms.held = 0;
    link_fails = 0;
}

/* 0.6's 64 samples in their slots */
static void list_legacy(void)
{
    u32 n;
    zero32(NEWL, 8u * SMS_LIST_N);
    for (n = 1; n <= 64; n++)
        if (num_ok(legacy[n]))
            rec_fill(&NEWL[n], legacy[n]);
}

/* the list of the stored project at st, whose name is at name */
static void list_take(const u8 *st, const u8 *name)
{
    const struct ptail *t;
    struct sms_rec r;
    struct judged g = { 0, 0, 0 };
    u32 k, j, n, nc = crc32(name, 16);
    zero32(NEWL, 8u * SMS_LIST_N);
    for (k = 0; k < P_KITS; k++) {
        t = (const struct ptail *)(st + P_KIT(k) + P_TAIL);
        if (!judge(&g, k, t, st + P_KIT(k), nc))
            continue;
        for (j = 0; j < 10; j++) {
            n = 10u * k + j + 1u;
            copy32(&r, &t->rec[j], 8);
            if (!(r.flags & 1u) || !rec_n_ok(n))
                continue;
            r.flags &= 3u;
            if (!same_sound(r.num, r.flags, r.sum, r.frames) || !num_for(n, r.num))
                r.num = 0;                  /* the loader looks for it: relink_all */
            copy32(&NEWL[n], &r, 8);
        }
    }
    if (!ours(&g)) {                        /* none: one of 0.6's if it uses SAMPLER */
        if (p_uses_sampler(st))
            list_legacy();
        else
            zero32(NEWL, 8u * SMS_LIST_N);
    }
    list_install();
}

/* from here on the list is another project's, whose slot the OS has not named yet: it is saved as no project's, or it could be taken for
   the one of a project with the same name. A power cut meanwhile: the list is read from the file of the project that comes up */
static void act_hold(u32 frames)
{
    u32 s = irq_off(), to = frame_count + frames;
    act_was = OS_SLOT;
    act_until = to ? to : 1;
    act.slot = -2;
    d_misc |= 2u;
    irq_on(s);
}

/* the OS has unpacked the stored project at st: it is the active one now. It writes a whole working copy before it sets the slot */
void smps_project_unpacked(u8 *st)
{
    if (!id_seen || take_due) {             /* the loader's to do, once it is ready */
        copy32(EARLY, st + P_KIT(0), (P_END - P_KIT(0)) / 4u);
        copy32(early_name, st + 8, 4);
        take_due = 1;
        kick();
        return;
    }
    act_hold(15000);
    list_take(st, st + 8);
    kick();
}

void smps_project_new(void)
{
    if (!id_seen || take_due) {
        take_due = 2;
        kick();
        return;
    }
    act_hold(1500);
    zero32(NEWL, 8u * SMS_LIST_N);
    list_install();
    kick();
}

/* --- presets and kits (notes/SMP16 5): eight words of a stored sound that the OS leaves zero --- */
static const u8 stamp_at[7] = { 0x24, 0x2c, 0x34, 0x3c, 0x44, 0x4c, 0x54 };

static u32 snd_kind(u32 type)               /* what a sound of this machine type plays: 1 samples, 2 multi-samples, 0 neither */
{
    return type == T_SAMPLER ? 1u : type == T_MULTI ? 2u : 0;
}

static u32 snd_word(u32 w, u32 kind)        /* a word names its machine's banks whatever the low byte says (but a library number): the other
                                               machine's may be left in it */
{
    return SMS_DIRECT(w) ? w : kind == 2 ? (w & 0x7f00u) | 8u : w & 0x7f07u;
}

extern void (*const wt_back)(u8 *snd);      /* wide-types-dn2: a stored sound with its old machine number again. Weak: 0 without it */

static void stamp(u8 *snd)
{
    struct sms_rec r;
    u32 w, i, v[7], c = 0, kind;
    if (wt_back)
        wt_back(snd);
    kind = snd_kind(snd[SND_TYPE]);
    if (!kind || !sms.ready)
        return;
    w = snd_word(get16(snd + SND_SAMP), kind);
    zero32(&r, 8);
    if (!SMS_DIRECT(w)) {                   /* the slot's record: right too when its sample is not in the library now */
        if ((SMS_N(w) & 127u) && (LIST[SMS_N(w)].flags & 1u))
            copy32(&r, &LIST[SMS_N(w)], 8);
        if (num_ok(r.num))
            rec_fill(&r, r.num);
    } else if (num_ok(SMS_NUM(w)) && INDEX[SMS_NUM(w)].kind == kind) {
        rec_fill(&r, SMS_NUM(w));
    }
    v[0] = (r.flags & 2u) ? 0x4458 : 0x4457;
    v[1] = r.num;
    v[2] = r.sum >> 16;
    v[3] = r.sum & 0xffffu;
    v[4] = r.frames >> 16;
    v[5] = r.frames & 0xffffu;
    for (i = 0; i < 6; i++)
        c += v[i];
    v[6] = ~c & 0xffffu;
    for (i = 0; i < 7; i++)
        put16(snd + stamp_at[i], v[i]);
}

/* a stored sound just read: SAMP names its sample in this project, by a slot that has it or by the library */
static void resolve(u8 *snd)
{
    u32 w, num, i, v[7], c = 0, n, fl, sum, frames, kind = snd_kind(snd[SND_TYPE]);
    if (!kind || !sms.ready)
        return;
    w = get16(snd + SND_SAMP);
    for (i = 0; i < 7; i++) {
        v[i] = get16(snd + stamp_at[i]);
        put16(snd + stamp_at[i], 0);
        if (i < 6)
            c += v[i];
    }
    if ((v[0] == 0x4457 || v[0] == 0x4458) && v[6] == (~c & 0xffffu)) {
        if (!v[4] && !v[5])
            return;                         /* saved with an empty slot */
        fl = v[0] == 0x4458 ? 2 : 0;
        sum = (v[2] << 16) | v[3];
        frames = (v[4] << 16) | v[5];
        num = num_by_sound(v[1], fl, sum, frames, kind);
        if (!num)                           /* not in the library: a slot that misses the same */
            for (n = slot_lo(kind); n < slot_hi(kind); n++)
                if ((LIST[n].flags & 1u) && (LIST[n].flags & 2u) == fl && LIST[n].sum == sum && LIST[n].frames == frames) {
                    put16(snd + SND_SAMP, SMS_WORD(n));
                    return;
                }
    } else {
        if (kind != 1)
            return;
        n = SMS_N(w);                       /* 0.6's: the slot of its one library */
        if (SMS_DIRECT(w) || n < 1 || n > 64 || !legacy_seq)
            return;
        num = legacy[n];
        if (!num_ok(num))
            return;
    }
    n = sms_slot_of(num);
    put16(snd + SND_SAMP, n ? SMS_WORD(n) : SMS_DWORD(num));
}

void smps_preset_write(u8 *c)               /* c: the +Drive's record: version, 0 for a synth sound, the sound */
{
    if (c && c[4] == 0)
        stamp(c + 5);
}

void smps_preset_read(u8 *c)
{
    if (c && c[4] == 0)
        resolve(c + 5);
}

void smps_kit_write(u8 *k)
{
    u32 i;
    if (k)
        for (i = 0; i < 16; i++)
            stamp(k + 0x3c + SND * i);
}

void smps_kit_read(u8 *k)
{
    u32 i;
    if (k)
        for (i = 0; i < 16; i++)
            resolve(k + 0x3c + SND * i);
}

void smps_sound_in(u8 *s)                   /* a sound on its way onto a track or into the pool */
{
    u32 w, kind = s ? snd_kind(s[LIVE_TYPE]) : 0;
    if (!kind)
        return;
    w = get16(s + LIVE_SAMP);
    if (SMS_DIRECT(w))
        put16(s + LIVE_SAMP, adopt(w, kind));
}

void smps_kit_in(u8 *k)
{
    u32 i;
    if (k)
        for (i = 0; i < 16; i++)
            smps_sound_in(k + 0x34 + LIVE_SND * i);
}

/* --- frames to the DSP --- */
static volatile struct {
    u32 st;                                 /* 0 none, 1 given, 2 running, 3 done, 4 failed */
    u32 kind, a, b;
    u32 seq;                                /* the frame being sent */
    u32 frames, sum, base;                  /* the DSP's counters once it has taken it; its sum before */
    u32 seen_f, seen_s, same;               /* the answer last seen with this sequence, frames in a row */
    u32 ticks, timeouts, tries;
    u32 value;                              /* what the DSP added to its sum: a verify's, a peek's */
} lk;

static u32 next_seq(void)
{
    u32 s = (lk.seq + 1) & 0xffffu;
    return s ? s : 1;
}

/* n pool words from index idx out of IMG, or (n 0) the command cmd. -> what the DSP adds to its sum */
static u32 put_tail(u32 idx, u32 n, u32 cmd)
{
    volatile u16 *t = TAIL;
    const volatile u16 *src = IMG + 2 * idx;
    u32 sum = LK_MAGIC + lk.seq + (idx & 0xffffu) + n + (idx >> 16);
    u32 add = n ? idx : 0, i, w;
    t[0] = LK_MAGIC;
    t[2] = (u16)lk.seq;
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
    u32 sum = LK_MAGIC + lk.seq + (idx & 0xffffu) + cmd + (n & 0xffffu) + (n >> 16) + (idx >> 16);
    u32 i;
    t[0] = LK_MAGIC;
    t[2] = (u16)lk.seq;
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
    u32 sum = LK_MAGIC + lk.seq + (addr & 0xffffu) + 0x8001u + (addr >> 16);
    u32 i;
    t[0] = LK_MAGIC;
    t[2] = (u16)lk.seq;
    t[4] = (u16)addr;
    t[6] = 0x8001u;
    for (i = 4; i < 28; i++)
        t[2 * i] = 0;
    t[56] = (u16)(addr >> 16);
    t[58] = (u16)~sum;
}

/* the frame of the operation (fresh: a new one, with the DSP's counters as they stand) */
static void lk_put(u32 fresh, u32 rframes, u32 rsum)
{
    u32 add;
    if (fresh) {
        lk.seq = next_seq();
        lk.ticks = 0;
        lk.same = 0;
        lk.base = rsum;
        lk.frames = rframes + 1;
        lk.sum = rsum;
    }
    if (lk.kind == Q_RESET) {
        if (fresh) {
            lk.frames = 0;
            lk.sum = 0;
        }
        put_tail(0, 0, 1);
    } else if (lk.kind == Q_WORDS) {
        add = put_tail(lk.a, lk.b, 0);
        if (fresh)
            lk.sum = rsum + add;
    } else if (lk.kind == Q_LPON) {
        if (fresh)
            lk.sum = rsum + LP_ON;
        put_cmd(4, lk.a, lk.b);
    } else if (lk.kind == Q_DRAIN) {
        put_peek(0x30FFF034u);              /* DMA30_XCNT_CUR: the words still to come */
    } else if (lk.kind == Q_LPOFF) {
        if (fresh)
            lk.sum = rsum + LP_OFF;
        put_cmd(5, 0, 0);
    } else if (lk.kind == Q_VERIFY) {
        put_cmd(6, lk.a, lk.b);
    } else if (lk.kind == Q_PEEK) {
        put_peek(lk.a);
    }
}

static void lk_end(u32 st)
{
    lk.st = st;
    fw_sem_give(dq_sem);
}

/* one frame of the operation, in the frame interrupt */
static void lk_frame(u32 have, u32 rseq, u32 rframes, u32 rsum)
{
    if (lk.st == 1) {
        lk.st = 2;
        lk.ticks = lk.timeouts = lk.tries = 0;
        if (lk.kind != Q_WAITDSP) {
            lk_put(1, rframes, rsum);
            return;
        }
    }
    if (lk.kind == Q_WAITDSP) {
        if (have) {
            lk.seq = rseq;
            lk_end(3);
        } else if (++lk.ticks > lk.a) {
            lk_end(4);
        }
        return;
    }
    /* the DSP's answer to this frame, the same in two frames running (one read while the DSP writes it must not
       count) */
    if (have && rseq == lk.seq) {
        if (lk.same && rframes == lk.seen_f && rsum == lk.seen_s)
            lk.same++;
        else
            lk.same = 1;
        lk.seen_f = rframes;
        lk.seen_s = rsum;
        if (lk.same >= 2 && rframes == lk.frames) {
            lk.timeouts = 0;
            lk.value = rsum - lk.base;
            if (lk.kind == Q_DRAIN && lk.value != 0) {      /* words still to come: read the count again */
                if (++lk.tries > 1500)
                    lk_end(4);
                else
                    lk_put(1, rframes, rsum);
            } else if (lk.kind == Q_VERIFY || lk.kind == Q_PEEK || lk.kind == Q_DRAIN) {
                lk_end(3);
            } else {
                lk_end(rsum == lk.sum ? 3 : 4);
            }
            return;
        }
    }
    lk_put(0, rframes, rsum);               /* the same frame again until it is answered */
    if (++lk.ticks > (lk.kind == Q_VERIFY ? (lk.b >> 12) + 3000u : 48u)) {
        lk.ticks = 0;
        if (++lk.timeouts >= 16 || lk.kind == Q_VERIFY)
            lk_end(4);
    }
}

/* --- SAMPLER's knobs (notes/SMP9 2): for each voice slot of machine type 5 the frame's words of SYN slots 25..32 are the
   raw knob plus what stock's modulation added to the smoothed word. Stock's knob block 0x80003af0 (word i), its
   one-pole smoothing's 16.16 state 0x8000de60 + 4 i, the smoothed words 0x800068e4 + 2 i, to which 0x400db390 adds the
   modulation in place, saturated to 0..0x7fff.
   1.1: SAMP's word goes out as slot and bank, nothing else: the modulation moves the slot inside its bank; a library
   value goes out as the guest that has it (slot 0 of a bank), and is asked for when none has --- */
#define FRAME16 ((volatile u16 *)0x80005e60u)
#define RAW16(v, k) (*(const volatile u16 *)(0x80003b12u + 0xcau * (v) + 2u * (k)))
#define SMO32(i) (*(const volatile u32 *)(0x8000de60u + 4u * (i)))
#define MOD16(i) (*(const volatile u16 *)(0x800068e4u + 2u * (i)))

static void ask_again(u32 num)              /* a guest there was no room for: once a second the loader looks again */
{
    if (bit(noroom, num) && frame_count - again_at > 1500u) {
        again_at = frame_count;
        kick();
    }
}

static u32 samp_word(u32 v, u32 raw, int32_t mod)
{
    u32 g, num, part = 0;
    int32_t x;
    if (mute)
        return 0;
    if (hear.on && raw == hear.raw && VOICE_TRACK(v) == (int)hear.track) {
        raw = hear.word;
        part = 1;
        mod = 0;
    }
    if (!SMS_DIRECT(raw)) {
        x = ((int32_t)(raw & 0x7f00u) + mod + 0x80) >> 8;
        if (x < 0)
            x = 0;
        else if (x > 127)
            x = 127;
        return ((u32)x << 8) | (raw & 7u);
    }
    num = SMS_NUM(raw);
    if (!num)
        return 0;
    for (g = 1; g < 8; g++)
        if (guest[g].num == num && (part || !guest[g].part)) {
            guest[g].used = frame_count;
            ask_again(num);
            return g;
        }
    if (!gwant && (part || !full_at || frame_count - full_at > 1500u) && num_ok(num) && INDEX[num].kind == 1) {     /* one that is gone would be asked
                                                                                                           for at every frame */
        gwant = num | (part ? 0 : 0x10000u);
        kick();
    }
    return 0;
}

/* --- 1.3: the voices of MULTI (machine type 6). The DSP plays the zone this names; which zone a note plays is decided here, in the
   frame its trigger goes out in (dn2-cfw notes/MSM1 3, tools/dspsplice/src/smp/multi.h). A voice's row:
     [0] TUNE, [4] STRT and [7] LEV as SAMPLER's (the raw knob and stock's modulation)
     [1] the play mode, 0..3 as SAMPLER's (PLAY 4, "as each zone says", is settled here: 2 if the zone loops, else 3)
     [2] the zone     [3] the multi-sample's entry in the DSP's directory, 0: nothing to play     [5], [6] 0
   The zone: the note's key before portamento (stock's 0x8000dda0, 16.16, and the sound's own transposition, which stock adds before
   the glide: the key is the note that sounds) and its velocity (0x8000dd40, 8.8); from the key map's entry on, the first zone that
   holds both, whose turn it is in its round (a counter a key) and whose share of a random number it is; if none of those, the first
   that holds key and velocity --- */
#define DDA0(v) (*(const volatile u32 *)(0x8000dda0u + 4u * (v)))
#define DD40(v) (*(const volatile u16 *)(0x8000dd40u + 2u * (v)))
#define SOUND_NOTE(v) (*(const volatile signed char *)(0x80007677u + 0x99u * (v)))  /* the sound's own transposition, -60..60 semitones
                                               (its byte 0xe5), in the voice's machine record as the frame handler read it */
#define MSM_MAGIC 0x314D5744u               /* 'DWM1' */
#define MSM_SCAN 64u                        /* zones tried for one note at most (the page packs no key deeper) */
static struct { u16 n, zone, mode; } mv[16];        /* a voice's last choice */
static u32 multi_seed = 0x2545F491u;

/* MULT's word -> the directory's entry, 0 nothing to play: as samp_word, the modulation moving the slot; a library value is the one
   multi-sample that is heard without a slot (entry 1024) */
static u32 multi_entry(u32 v, u32 raw, int32_t mod)
{
    u32 num, bar = 0;
    int32_t x;
    if (mute)
        return 0;
    if (hear.on && raw == hear.raw && VOICE_TRACK(v) == (int)hear.track) {
        raw = hear.word;
        mod = 0;
        bar = 1;
    }
    if (!SMS_DIRECT(raw)) {
        x = ((int32_t)(raw & 0x7f00u) + mod + 0x80) >> 8;
        return x <= 0 ? 0 : SMS_MULTI + (x > 127 ? 127u : (u32)x);
    }
    num = SMS_NUM(raw);
    if (!num)
        return 0;
    if (guest[8].num == num) {
        guest[8].used = frame_count;
        ask_again(num);
        return SMS_MULTI;
    }
    if (!bar && !gwant && num_ok(num) && INDEX[num].kind == 2) {        /* where the bar rests the loader sees by itself */
        gwant = num | 0x10000u;
        kick();
    }
    return 0;
}

/* -> the zone of table z for this note, or ~0; *loops: the zone is a loop */
static u32 multi_pick(u32 z, u32 key, u32 vel, u32 *loops)
{
    const volatile u8 *t = ZT(z), *p;
    volatile u32 *rc = RRC(z);
    u32 nz = le32(t + 8), i = KMAP(z)[key], n, hit = 0xffffffffu, first = 0xffffffffu, round = 0, cnt = rc[key], rnd;
    multi_seed = multi_seed * 1664525u + 1013904223u;
    rnd = ((multi_seed >> 24) * 255u) >> 8;         /* 0..254 */
    for (n = 0; i < nz && n < MSM_SCAN; i++, n++) {
        p = t + 64u + 32u * i;
        if (p[0] > key)
            break;
        if ((p[1] & 0x7fu) < key || p[2] > vel || p[3] < vel)
            continue;
        if (first == 0xffffffffu)
            first = i;
        if (p[17] > 1u) {                   /* a round of p[17] zones, this one its number p[16] (from 1) */
            round = 1;
            if (cnt % p[17] + 1u != p[16])
                continue;
        }
        if ((p[18] | p[19]) && !(p[18] <= rnd && rnd < p[19]))
            continue;
        hit = i;
        break;
    }
    if (hit == 0xffffffffu)
        hit = first;
    if (round)
        rc[key] = cnt + 1u;
    if (hit != 0xffffffffu)
        *loops = (t[64u + 32u * hit + 1u] >> 7) & 1u;
    return hit;
}

static void multi_knobs(volatile u16 *f, u32 v)
{
    volatile u16 *row = f + ((0xdau + 0x92u * v) >> 1);
    u32 k, i, n, z, key, vel, zone, loops = 0, play;
    int32_t x, w[8], mod[8], note;
    for (k = 0; k < 8; k++) {
        i = 42u + 101u * v + k;
        mod[k] = (int32_t)MOD16(i) - (int32_t)((SMO32(i) + 0x8000u) >> 16);
        x = (int32_t)RAW16(v, 25u + k) + mod[k];
        w[k] = x < 0 ? 0 : x > 0x7fff ? 0x7fff : x;
    }
    if ((f[0x22u >> 1] >> v) & 1u) {        /* this frame starts a note on the voice */
        mv[v].n = 0;
        mv[v].zone = 0;
        mv[v].mode = 3;
        MVOICE[2 * v] = 0;
        n = multi_entry(v, RAW16(v, 28u), mod[3]);
        z = n ? zt_of[n - SMS_MULTI] : 0;
        if (z) {
            note = (int32_t)((DDA0(v) + 0x8000u) >> 16) + SOUND_NOTE(v);
            key = note < 0 ? 0 : note > 127 ? 127u : (u32)note;
            vel = ((u32)DD40(v) + 128u) >> 8;
            if (vel > 127u)
                vel = 127u;
            zone = multi_pick(z - 1u, key, vel, &loops);
            if (zone != 0xffffffffu) {
                play = ((u32)w[1] + 128u) >> 8;
                mv[v].n = (u16)n;
                mv[v].zone = (u16)zone;
                mv[v].mode = (u16)(play > 3u ? (loops ? 2u : 3u) : play);
                MVOICE[2 * v + 1] = zone;
                MVOICE[2 * v] = zt_num[z - 1u] | (key << 16);
            }
        }
    }
    row[0] = (u16)w[0];
    row[1] = (u16)(mv[v].mode << 8);
    row[2] = mv[v].zone;
    row[3] = mv[v].n;
    row[4] = (u16)w[4];
    row[5] = 0;
    row[6] = 0;
    row[7] = (u16)w[7];
}

static void knobs(void)
{
    volatile u16 *f = FRAME16;
    u32 v, k, i;
    int32_t x, mod;
    for (v = 0; v < 16; v++)
        if (f[(0x94u >> 1) + v] == T_MULTI)
            multi_knobs(f, v);
        else if (f[(0x94u >> 1) + v] == T_SAMPLER)
            for (k = 0; k < 8; k++) {
                i = 42u + 101u * v + k;
                mod = (int32_t)MOD16(i) - (int32_t)((SMO32(i) + 0x8000u) >> 16);
                if (k == 3) {
                    x = (int32_t)samp_word(v, RAW16(v, 28u), mod);
                } else {
                    x = (int32_t)RAW16(v, 25u + k) + mod;
                    if (x < 0)
                        x = 0;
                    else if (x > 0x7fff)
                        x = 0x7fff;
                }
                f[((0xdau + 0x92u * v) >> 1) + k] = (u16)x;
            }
}

void sms_hear(int track, u32 raw, u32 word)
{
    u32 s = irq_off();
    hear.on = track >= 0;
    hear.track = (u32)track;
    hear.raw = raw;
    hear.word = word;
    irq_on(s);
    if (track >= 0 && SMS_DIRECT(word) && num_ok(SMS_NUM(word))) {      /* on its way before the first note */
        if (INDEX[SMS_NUM(word)].kind == 2) {   /* the loader looks where the bar is (guests) */
            kick();
            return;
        }
        for (s = 1; s < 8; s++)
            if (guest[s].num == SMS_NUM(word))
                return;
        s = irq_off();
        if (!(gwant >> 16))                 /* the last one the bar came to (1.3), but not in place of one a voice waits for */
            gwant = SMS_NUM(word);
        irq_on(s);
        kick();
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

/* the OS's project has another slot or name than the list was saved with */
static u32 id_moved(void)
{
    return PROJECT_UP && (OS_SLOT != act.slot || OS_NAME[0] != act.name[0] || OS_NAME[1] != act.name[1]
                          || OS_NAME[2] != act.name[2] || OS_NAME[3] != act.name[3]);
}

/* the list is the one of the project the OS has: under its slot and name it is saved, or a power cut would lose the slots' changes.
   A project that is loaded has its new name before we get its list, and its slot only after the OS has written a working copy of it: so
   this is looked at before every transaction and all through a load, not once */
static void act_follow(void)
{
    u32 i, s;
    if (!id_seen || take_due || !id_moved())            /* before the first look at the OS's project the list may be another one's */
        return;
    if (act_until && OS_SLOT == act_was && (int32_t)(frame_count - act_until) < 0)
        return;
    s = irq_off();
    act_until = 0;
    act.slot = OS_SLOT;
    for (i = 0; i < 4; i++)
        act.name[i] = OS_NAME[i];
    d_misc |= 2u;
    irq_on(s);
}

void smps_frame(u32 tx_len, u32 tx_buf)
{
    u32 have;
    if (tx_len != 0xa80 || tx_buf != 0x80005e60u)   /* the engine's frame only: the driver's other caller, the
                                                       test mode's handler, sends 0xa80 bytes of its own buffer */
        return;
    frame_count++;
#ifdef SMP_TEST
    prof_frame();
#endif
    knobs();
    if (wake_at && (int32_t)(frame_count - wake_at) >= 0) {
        wake_at = 0;
        fw_sem_give(dq_sem);
    }
    if (!(frame_count & 511u) && sms.ready && (!id_seen || id_moved()))
        kick();
    if (!(DSPI2_SR & (1u << 28)))
        return;
    have = REPLY[0] == LK_REPLY;
    heads(have);
    if (lk.st == 1 || lk.st == 2)
        lk_frame(have, REPLY[1], REPLY[2] | ((u32)REPLY[3] << 16), REPLY[4] | ((u32)REPLY[5] << 16));
}

/* --- the loader task: the DSP --- */
static int32_t dsp(u32 kind, u32 a, u32 b)  /* one operation; -> 0 done, -1 failed */
{
    lk.kind = kind;
    lk.a = a;
    lk.b = b;
    lk.st = 1;
    while (lk.st < 3)
        fw_sem_take(dq_sem);
    return lk.st == 3 ? 0 : -1;
}

static void wait_frames(u32 n)
{
    u32 to = frame_count + n;
    wake_at = to ? to : 1;
    while (wake_at)
        fw_sem_take(dq_sem);
}

static void wait_fade(void)                 /* until no voice plays what an entry no longer names (smp_eng.c) */
{
    u32 d = frame_count - dir_frame;
    if (d < 64u)
        wait_frames(64u - d);
}

/* n bytes over the link, each latched on the clock's fall, with a wait for the DSP's ready line that lets the other tasks
   run (notes/SMP8 3) */
static int32_t __attribute__((noinline, noipa)) sms_feed(const u8 *b, u32 n)
{
    u32 i, k, t0;
    for (i = 0; i < n; i += 4, b += 4) {
        if (!(RGPIO_DATA & 1u)) {
            t0 = frame_count;
            k = 0;
            while (!(RGPIO_DATA & 1u)) {
                if (++k < 2000u)
                    continue;
                k = 0;
                __asm__ volatile("trap #0" : : : "memory");
                if (frame_count - t0 > LD_WAIT_FRAMES)
                    return -1;
            }
        }
        RGPIO_DATA = (u16)((b[0] << 8) | 0x80u);
        RGPIO_DATA = (u16)(b[0] << 8);
        RGPIO_DATA = (u16)((b[1] << 8) | 0x80u);
        RGPIO_DATA = (u16)(b[1] << 8);
        RGPIO_DATA = (u16)((b[2] << 8) | 0x80u);
        RGPIO_DATA = (u16)(b[2] << 8);
        RGPIO_DATA = (u16)((b[3] << 8) | 0x80u);
        RGPIO_DATA = (u16)(b[3] << 8);
    }
    return 0;
}

static void img_word(u32 idx, u32 w)
{
    IMG[2 * idx] = (u16)w;
    IMG[2 * idx + 1] = (u16)(w >> 16);
}

static u32 img_get(u32 idx)
{
    return IMG[2 * idx] | ((u32)IMG[2 * idx + 1] << 16);
}

static struct blob *blob_of(u32 num)
{
    u32 b = num <= SMS_NUM_MAX ? BLOBOF[num] : 0;
    return b ? &blobs[b - 1] : 0;
}

static void blobs_renumber(void)
{
    u32 i;
    for (i = 0; i < n_blobs; i++)
        BLOBOF[blobs[i].num] = (u16)(i + 1u);
}

/* --- 1.3: the multi-samples' tables: the first sectors of each, kept as they go by on their way to the DSP --- */
static u32 zt_find(u32 num)                 /* its table's place + 1, 0 none */
{
    u32 z;
    if (num)
        for (z = 0; z < ZT_N; z++)
            if (zt_num[z] == num)
                return z + 1u;
    return 0;
}

static void zt_free(u32 num)                /* no note picks a zone from it any more */
{
    u32 z = zt_find(num), i;
    if (!z)
        return;
    for (i = 0; i < SMS_LIST_N - SMS_MULTI; i++)
        if (zt_of[i] == z)
            zt_of[i] = 0;
    zt_num[z - 1u] = 0;
}

static u32 zt_left(void)                    /* tables that are free */
{
    u32 z, n = 0;
    for (z = 0; z < ZT_N; z++)
        n += zt_num[z] == 0;
    return n;
}

static u32 zt_take(u32 num, const u8 *b, u32 n)     /* -> its place + 1; not to be picked from yet */
{
    u32 z;
    zt_free(num);
    for (z = 0; z < ZT_N && zt_num[z]; z++)
        ;
    if (z == ZT_N)                          /* recon begins no load without one */
        return 0;
    zt_num[z] = (u16)num;
    copy32(ZT(z), b, (n > 0x4200u ? 0x4200u : n) / 4u);
    return z + 1u;
}

/* a zone's float is a number in its range: by its bits (no float is computed on the main processor here) */
static u32 f_in(u32 bits, u32 max_bits, u32 negative_too, u32 zero_too)
{
    u32 mag = bits & 0x7fffffffu;
    if ((bits >> 31) && !negative_too)
        return mag == 0 && zero_too;
    if (mag == 0)
        return zero_too;
    return mag >= 0x00800000u && mag <= max_bits;       /* not a denormal, not above the range, so no infinity or NaN */
}

/* a table that makes sense, and its key map -> 1. One that does not: its multi-sample is left out as a damaged sample is */
static u32 zt_check(u32 z, u32 frames_all)
{
    u32 bytes = ext_bytes(frames_all), nz, i, k, top, lo = 0, off, frames;
    const u8 *t = ZT(z), *p;
    volatile u16 *km = KMAP(z);
    nz = le32(t + 8);
    top = le32(t + 12);
    if (le32(t) != MSM_MAGIC || nz < 1 || nz > SMS_ZONES || 64u + 32u * nz > bytes || top > bytes)
        return 0;
    for (k = 0; k < 128; k++) {
        km[k] = 0xffffu;
        RRC(z)[k] = 0;
    }
    for (i = 0; i < nz; i++) {
        p = t + 64u + 32u * i;
        off = le32(p + 4);
        frames = le32(p + 8);
        /* its rate above 0 up to 65536, its level 0..16, its tracking -16..16 (the DSP's own limits, multi.h) */
        if (p[0] > 127u || p[0] < lo || (p[1] & 0x7fu) < p[0] || p[2] > p[3] || p[3] > 127u
            || (off & 3u) || off < 64u + 32u * nz || off > top || frames < 2 || frames > (top - off) >> 1
            || !f_in(le32(p + 12), 0x47800000u, 0, 0) || !f_in(le32(p + 20), 0x41800000u, 0, 1)
            || !f_in(le32(p + 28), 0x41800000u, 1, 1))
            return 0;
        lo = p[0];
        for (k = p[0]; k <= (p[1] & 0x7fu); k++)
            if (km[k] == 0xffffu)
                km[k] = (u16)i;
    }
    return 1;
}

static void blob_drop(u32 i)
{
    zt_free(blobs[i].num);
    BLOBOF[blobs[i].num] = 0;
    n_blobs--;
    if (i < n_blobs)
        copy32(&blobs[i], &blobs[i + 1], (n_blobs - i) * (sizeof(struct blob) / 4u));
    blobs_renumber();
}

static void blob_add(u32 num, u32 off, u32 bytes, u32 frames, u32 part)
{
    u32 i, k;
    if (BLOBOF[num])
        blob_drop(BLOBOF[num] - 1u);        /* its first seconds only, until now */
    if (n_blobs >= BLOBS)                   /* recon keeps it below */
        return;
    for (i = 0; i < n_blobs && blobs[i].off < off; i++)
        ;
    for (k = n_blobs; k > i; k--)
        copy32(&blobs[k], &blobs[k - 1], sizeof(struct blob) / 4u);
    blobs[i].off = off;
    blobs[i].bytes = bytes;
    blobs[i].frames = frames;
    blobs[i].num = (u16)num;
    blobs[i].part = (u16)part;
    n_blobs++;
    blobs_renumber();
}

/* what the DSP's entry n should be: nothing, until its sample is in the pool and checked */
static struct blob *want(u32 n)
{
    u32 num = (n & 127u) ? LIST[n].num : n ? guest[n >> 7].num : 0;
    struct blob *b = num_for(n, num) ? blob_of(num) : 0;
    return b && (!b->part || !(n & 127u)) ? b : 0;
}

static void zt_names(void)                  /* the DSP has the directory: the multi-samples' slots name their tables */
{
    u32 i;
    for (i = 0; i < SMS_LIST_N - SMS_MULTI; i++)
        zt_of[i] = (u16)zt_find(dir_num[i]);
}

const volatile u8 *sms_zones(u32 num)
{
    u32 z = zt_find(num), i;
    for (i = 0; z && i < SMS_LIST_N - SMS_MULTI; i++)
        if (zt_of[i] == z)
            return ZT(z - 1u);
    return 0;
}

/* the directory off: no note starts and every voice fades */
static int32_t dir_off(void)
{
    dir_on = 0;
    img_word(0, 0);
    img_word(1, SMS_LIST_N);
    return dsp(Q_WORDS, 0, 2);
}

/* the DSP's directory to what the list says: a few entries as words, more as one stream */
static int32_t dir_sync(void)
{
    static u16 ch[48];
    struct blob *b;
    u32 n, i, k, m = 0, all = 0, w[3], x, j, sum;
    u8 *p;
    for (n = 1; n < SMS_LIST_N; n++) {
        b = want(n);
        w[0] = b ? b->off : 0;
        w[1] = b ? b->frames : 0;
        w[2] = b ? INDEX[b->num].rate : 0;
        if (n >= SMS_MULTI)
            dir_num[n - SMS_MULTI] = (u16)(b ? b->num : 0);
        i = 2u + 4u * n;
        if (img_get(i) == w[0] && img_get(i + 1) == w[1] && img_get(i + 2) == w[2])
            continue;
        if (n >= SMS_MULTI)                 /* no note picks a zone here until the DSP has the new entry */
            zt_of[n - SMS_MULTI] = 0;
        img_word(i, w[0]);
        img_word(i + 1, w[1]);
        img_word(i + 2, w[2]);
        if (m < 48u)
            ch[m++] = (u16)n;
        else
            all = 1;
    }
    if (dir_on && !m && !all) {
        zt_names();
        return 0;
    }
    sms.step = ST_DIR;
    if (all || !dir_on) {
        if ((mute || !dir_on) && dir_off()) /* another project. Else the entries that stay are written over with the same words */
            return -1;
        p = LD_BUF;
        sum = 0;
        for (i = 0; i < 4u * SMS_LIST_N; i++) {
            x = img_get(2u + i);
            for (j = 0; j < 4; j++, x >>= 8)
                *p++ = (u8)x;
            x = img_get(2u + i);
            sum += (x & 0xffffu) + (x >> 16);
        }
        if (dsp(Q_LPON, 2, 4u * SMS_LIST_N) || sms_feed(LD_BUF, 16u * SMS_LIST_N) || dsp(Q_DRAIN, 0, 0) || dsp(Q_LPOFF, 0, 0)
            || dsp(Q_VERIFY, 2, 4u * SMS_LIST_N) || lk.value != sum) {
            dir_off();                      /* it may be anything now */
            return -1;
        }
        if (!dir_on) {
            img_word(0, DIR_MAGIC);
            if (dsp(Q_WORDS, 0, 2))
                return -1;
            dir_on = 1;
        }
    } else {
        for (i = 0; i < m; i += k) {
            for (k = 1; k < 3 && i + k < m && ch[i + k] == ch[i] + k; k++)
                ;
            if (dsp(Q_WORDS, 2u + 4u * ch[i], 4u * k))
                return -1;
        }
    }
    dir_frame = frame_count;
    zt_names();
    return 0;
}

/* the slots' states for the screens and the page */
static void views(u32 from, u32 to, const u16 *loading, u32 n_loading)
{
    struct blob *b;
    u32 n, k, num, st;
    for (n = from; n < to; n++) {
        num = LIST[n].num;
        b = num ? blob_of(num) : 0;
        if (!(LIST[n].flags & 1u))
            st = SMS_EMPTY;
        else if (!num)
            st = SMS_MISSING;
        else if (b && !b->part)
            st = SMS_LOADED;
        else if (bit(badsum, num))
            st = SMS_BAD;
        else if (bit(noroom, num))
            st = SMS_NOROOM;
        else {
            st = SMS_WAITING;
            for (k = 0; k < n_loading; k++)
                if (loading[k] == num)
                    st = SMS_LOADING;
        }
        VIEW[n].off = st == SMS_LOADED ? b->off : 0;
        VIEW[n].frames = num ? INDEX[num].frames : LIST[n].frames;
        VIEW[n].num = (u16)num;
        VIEW[n].state = (u8)st;
        VIEW[n].used = (u8)(LIST[n].flags & 1u);
    }
}

/* the first free place of the pool with room for bytes; *room: how much is free there */
static u32 pool_find(u32 bytes, u32 *room)
{
    u32 i, at = DATA0, end;
    for (i = 0; i <= n_blobs; i++) {
        end = i < n_blobs ? blobs[i].off : POOL_BYTES;
        if (end - at >= bytes) {
            *room = end - at;
            return at;
        }
        if (i < n_blobs)
            at = blobs[i].off + blobs[i].bytes;
    }
    return 0;
}

static u32 wanted(u32 num)                  /* a slot or a guest names it */
{
    u32 g;
    for (g = 1; g < GUESTS; g++)
        if (guest[g].num == num)
            return 1;
    return sms_slot_of(num) != 0;
}

/* what nothing names goes out of the pool (tables: only the multi-samples, for the sake of their tables); -> how many */
static u32 pool_prune(u32 tables)
{
    u32 i, n = 0;
    for (i = n_blobs; i-- > 0;)
        if (!wanted(blobs[i].num) && (!tables || zt_find(blobs[i].num))) {
            blob_drop(i);
            n++;
        }
    return n;
}

/* the one multi-sample that is heard without a slot becomes num (0: none) */
static void multi_guest(u32 num)
{
    if (guest[8].num != num) {
        zt_of[0] = 0;                       /* no note picks a zone of the one before for it */
        guest[8].num = 0;
    }
    guest[8].part = 0;
    guest[8].used = frame_count;
    guest[8].num = (u16)num;
}

static void guest_drop(u32 g)
{
    if (g == 8)
        multi_guest(0);
    else
        guest[g].num = 0;
}

/* room in the pool: first what nothing names, and the guests nobody heard for two seconds. More than that only for a slot, not for
   what is just listened to, and only if it fits beside the other slots' samples: every guest goes; if that was not it, everything is
   placed anew. -> 1 try again, 0 it does not fit, -1 the DSP */
static int32_t pool_make_room(u32 bytes, u32 *compacted)
{
    u32 i, g, used = bytes;
    for (g = 1; g < GUESTS; g++)
        if (g != run_guest && guest[g].num && frame_count - guest[g].used > 3000u)
            guest_drop(g);
    if (!pool_prune(0)) {
        if (run_guest)
            return 0;
        for (i = 0; i < n_blobs; i++)
            if (sms_slot_of(blobs[i].num))
                used += blobs[i].bytes;
        if (used > POOL_BYTES - DATA0)
            return 0;
        for (g = 1; g < GUESTS; g++)
            guest_drop(g);
        slots_first = 1;                    /* or it would be there again before the slot's sample */
        if (!pool_prune(0)) {
            if (*compacted)
                return 0;
            *compacted = 1;
            while (n_blobs)
                blob_drop(n_blobs - 1u);
        }
    }
    if (dir_sync())
        return -1;
    wait_fade();
    return 1;
}

static void put_piece(void);
static void put_finish(void);
static void outlines(void);
static u32 lacks(u32 num, u32 part);

/* the samples of one stream as they were when it was planned: the library may change while it runs */
static struct { u32 num, sector, frames, sum, birth, kind, zt; } run[64];  /* zt: a multi-sample's table's place + 1 */

static u32 run_set(u32 i, u32 num, u32 part)        /* -> its bytes, 0 when it is gone */
{
    u32 s = irq_off();
    run[i].num = num;
    run[i].sector = INDEX[num].sector;
    run[i].frames = num_ok(num) ? INDEX[num].frames : 0;
    run[i].sum = INDEX[num].sum;
    run[i].birth = INDEX[num].birth;
    run[i].kind = INDEX[num].kind;
    run[i].zt = 0;
    irq_on(s);
    if (part && run[i].frames > HEAR_FRAMES)
        run[i].frames = HEAR_FRAMES;
    return ext_bytes(run[i].frames);
}

static void run_zt_drop(u32 i)              /* a table that did not become a multi-sample in the pool */
{
    if (run[i].zt && zt_num[run[i].zt - 1u] == run[i].num)
        zt_num[run[i].zt - 1u] = 0;
    run[i].zt = 0;
}

/* the multi-sample the +Drive browser has its bar on, 0 none */
static u32 bar_multi(void)
{
    u32 w = hear.word;
    return hear.on && SMS_DIRECT(w) && num_ok(SMS_NUM(w)) && INDEX[SMS_NUM(w)].kind == 2 ? SMS_NUM(w) : 0;
}

/* the running load, n of run[], is of no more use: another project; a multi-sample to be heard, and the bar has moved on or a slot
   waits by now; samples no slot has any more */
static u32 run_over(u32 n)
{
    u32 i, bar;
    if (stop_load)
        return 1;
    if (run_guest == 8 && !sms_slot_of(run[0].num)) {
        bar = bar_multi();
        if (bar ? bar != run[0].num : bar_has)
            return 1;
        for (i = 1; run_rev != sms.rev_list && i < SMS_LIST_N; i++)
            if (lacks(LIST[i].num, 0))
                return 1;
        return 0;
    }
    if (run_rev == sms.rev_list)
        return 0;
    for (i = 0; i < n; i++)
        if (wanted(run[i].num))
            return 0;
    return 1;
}

/* between two pieces of a load, which may take a minute: a sample being sent and its end, the changes that go to the +Drive, the
   screen's waveform do not wait for it */
static void meanwhile(void)
{
    static u32 counted;
    if (put.busy)
        put_piece();
    if (put.finish)
        put_finish();
    act_follow();
    if (dirty() && !save_failed)
        save_failed = commit() != 0;
    if (counted != sms.rev_list) {          /* for the page: how many slots are used, how much they take */
        counted = sms.rev_list;
        list_count();
    }
    outlines();
    sms.step = ST_LOADING;
}

/* the first n of run[] one after another to pool offset off: one stream, then their sums. -> 0, 1 stopped (run_over), -1 the DSP or
   the +Drive */
static int32_t load_one(u32 n, u32 off, u32 bytes, u32 part)
{
    u32 i, at, ext, sum = 0, k, o;
    int32_t r = 0;
    sms.step = ST_LOADING;
    if (dsp(Q_LPON, off >> 2, bytes >> 2))
        return -1;
    for (i = 0; i < n && !r; i++) {
        ext = ext_bytes(run[i].frames);
        sum += run[i].sum;
        for (at = 0; at < ext && !r; at += k) {
            k = ext - at > LD_PIECE ? LD_PIECE : ext - at;
            if (cardr(run[i].sector + (at >> 9), k, LD_BUF))
                r = -1;
            if (!r && !at && run[i].kind == 2)
                run[i].zt = zt_take(run[i].num, LD_BUF, k);
            if (!r && sms_feed(LD_BUF, k))
                r = -1;
            sms.done += k;
            if (!r && run_over(n))
                r = 1;
            if (!r)
                meanwhile();
        }
    }
    if (!r && dsp(Q_DRAIN, 0, 0))
        r = -1;
    if (dsp(Q_LPOFF, 0, 0))
        return -1;
    if (r)
        return r;
    sms.step = ST_CHECKING;
    if (!part) {
        if (dsp(Q_VERIFY, off >> 2, bytes >> 2))
            return -1;
        r = lk.value != sum;                /* together; if that is wrong, each by itself */
    }
    for (i = 0, o = off; i < n; i++, o += ext) {
        ext = ext_bytes(run[i].frames);
        k = num_ok(run[i].num) && INDEX[run[i].num].birth == run[i].birth;          /* still that sample */
        if (r) {
            if (dsp(Q_VERIFY, o >> 2, (run[i].frames + 1u) >> 1))
                return -1;
            if (lk.value != run[i].sum) {
                if (k)
                    setbit(badsum, run[i].num, 1);
                continue;
            }
        }
        if (k && run[i].kind == 2) {
            if (!run[i].zt || !zt_check(run[i].zt - 1u, run[i].frames)) {
                setbit(run[i].zt ? badsum : noroom, run[i].num, 1);     /* without a table (it cannot be): not damaged */
                continue;
            }
            run[i].zt = 0;                  /* it stays with its multi-sample from here on */
        }
        if (k)
            blob_add(run[i].num, o, ext, run[i].frames, part);
    }
    return 0;
}

static int32_t load_run(u32 n, u32 off, u32 bytes, u32 part)
{
    int32_t r = load_one(n, off, bytes, part);
    u32 i;
    for (i = 0; i < n; i++)
        run_zt_drop(i);
    return r;
}

static u32 lacks(u32 num, u32 part)         /* it should be in the pool and is not */
{
    struct blob *b;
    if (!num_ok(num) || bit(badsum, num) || bit(noroom, num))
        return 0;
    b = blob_of(num);
    return !b || (b->part && !part);
}

static u32 guest_next(void)                 /* the first of the samples heard without a slot that is not there, 0 none */
{
    u32 g;
    for (g = 1; g < 8; g++)
        if (lacks(guest[g].num, guest[g].part))
            return g;
    return 0;
}

/* the samples to load next, -> how many. A sample that is listened to; then the project's: the playing kit's, then the slots in order, as
   many as lie in one free place, up to 4 MB; at last a multi-sample that is listened to. When a guest finds no room, or gave way to a
   slot (slots_first), the slots come before all guests, once, and then it has its last turn: so each of them is tried a limited number
   of times, whatever the voices ask for meanwhile */
static u32 pick(u16 *nums, u32 max, u32 *part)
{
    u32 g, i, n, w, k = 0, kit = OS_KIT, num, j, bytes = 0, kind;
    *part = 0;
    run_guest = 0;
    last_turn = 0;
    g = slots_first ? 0 : guest_next();
    for (i = 0; !g && i < 16u + SMS_LIST_N && k < max; i++) {
        if (i < 16) {
            if (kit < 0x40000000u || kit >= 0x48000000u)
                continue;
            kind = snd_kind(((const volatile u8 *)kit)[0x34 + LIVE_SND * i + LIVE_TYPE]);
            if (!kind)
                continue;
            w = snd_word(get16((const volatile u8 *)kit + 0x34 + LIVE_SND * i + LIVE_SAMP), kind);
            n = SMS_DIRECT(w) ? 0 : SMS_N(w);
        } else {
            n = i - 16u;
        }
        num = n && (n & 127u) ? LIST[n].num : 0;
        if (!lacks(num, 0))
            continue;
        for (j = 0; j < k && nums[j] != num; j++)
            ;
        if (j < k)
            continue;
        if (k && bytes + ext_bytes(INDEX[num].frames) > 0x400000u)
            break;
        bytes += ext_bytes(INDEX[num].frames);
        nums[k++] = (u16)num;
    }
    if (k)
        return k;
    if (!g) {
        slots_first = 0;
        last_turn = 1;
        g = guest_next();
        if (!g && lacks(guest[8].num, 0))
            g = 8;
        if (!g)
            return 0;
    }
    run_guest = g;
    *part = guest[g].part;
    nums[0] = guest[g].num;
    return 1;
}

static void mark_write(u32 loading)
{
    if (marked == loading)
        return;
    zero32(SECB, 128);
    copy8(SECB, (const u8 *)"DWSM", 4);
    put32(SECB + 4, loading);
    if (!cardw(SEC_MARK, 512, SECB))
        marked = loading;
}

static void to_load(void)                   /* the bytes the list still lacks */
{
    static u32 seen[512];
    u32 n, num, b = 0;
    zero32(seen, 512);
    for (n = 1; n < SMS_LIST_N; n++) {
        num = LIST[n].num;
        if (!lacks(num, 0) || ((seen[num >> 5] >> (num & 31u)) & 1u))
            continue;
        seen[num >> 5] |= 1u << (num & 31u);
        b += ext_bytes(INDEX[num].frames);
    }
    sms.done = 0;
    sms.total = b;
}

/* a voice or a screen asked for a sample that has no slot. Of the multi-samples there is one: where the +Drive browser's bar rests;
   else a voice's, but not in place of one that was played in the last two seconds, or two tracks with two of them would have both
   loaded for ever, in turns. It is loaded whole, or no zone could be picked */
static void guests(void)
{
    u32 w = gwant, g, b = 1, num = w & 0xffffu, bar = bar_multi();
    if (bar)
        multi_guest(bar);
    else if (bar_has && !blob_of(guest[8].num))     /* the bar moved on before it was there */
        multi_guest(0);
    else if (bar_has)                       /* it may stay while nothing else needs its room */
        guest[8].used = frame_count - 3001u;
    bar_has = bar != 0;
    if (!w)
        return;
    if (num_ok(num) && INDEX[num].kind == 2) {
        if (!bar && (!guest[8].num || frame_count - guest[8].used > 3000u))
            multi_guest(num);
    } else if (num_ok(num)) {
        for (g = 1; g < 8; g++)
            if (guest[g].num == num)
                break;
        if (g == 8) {
            for (g = 2; g < 8; g++)
                if (guest[b].num && (!guest[g].num || frame_count - guest[g].used > frame_count - guest[b].used))
                    b = g;
            g = b;
            if ((w >> 16) && guest[g].num && frame_count - guest[g].used <= 3000u) {
                full_at = frame_count | 1u; /* a voice more than there are places: it stays silent, or they would be loaded in turns for ever */
                g = 0;
            } else {
                guest[g].num = 0;
            }
        }
        if (g) {
            guest[g].part = (w >> 16) ? 0 : 1;
            guest[g].used = frame_count;
            guest[g].num = (u16)num;
        }
    }
    g = irq_off();
    if (gwant == w)                         /* the bar may have moved on meanwhile */
        gwant = 0;
    irq_on(g);
}

/* bring the DSP to what the list says. Whatever changed, it is the same: the entries that no longer fit go first, then the
   samples that are missing come in */
static int32_t recon(void)
{
    static u16 nums[64];
    u32 n, i, k, off, room, bytes, part, rev, left, compacted = 0, guest_was = 0;
    int32_t r;
    if (sms.held)
        return 0;
    if (!dsp_fresh) {
        sms.step = ST_WAITDSP;
        if (dsp(Q_WAITDSP, 15000, 0))       /* 10 s: at power-on it boots */
            return -1;
        if (dsp(Q_RESET, 0, 0))
            return -1;
        while (n_blobs)
            blob_drop(n_blobs - 1u);
        zero32(IMG, 2u + 4u * SMS_LIST_N);
        dir_on = 0;
        dsp_fresh = 1;
    }
    rev = ~sms.rev_list;
    for (;;) {
        stop_load = 0;
        act_follow();
        guests();
        if (relink_due)
            relink_all();
        if (rev != sms.rev_list) {
            rev = sms.rev_list;
            compacted = 0;
            zero32(noroom, 512);
            to_load();
        }
        if (dir_sync())
            return -1;
        if (rev == sms.rev_list && !stop_load)
            mute = 0;
        views(0, SMS_LIST_N, 0, 0);
        if (put.busy || put.finish || (dirty() && !save_failed))
            return 1;                       /* the +Drive's work first; then on */
        n = pick(nums, 64, &part);
        if (guest_was && !run_guest)        /* the bytes of the slots again, after a guest's */
            to_load();
        guest_was = run_guest;
        if (!n)
            return 0;
        if (n_blobs + n > BLOBS) {          /* the table is full of what nothing names any more */
            if (!pool_prune(0))
                return 0;
            if (dir_sync())
                return -1;
            wait_fade();
            continue;
        }
        bytes = run_set(0, nums[0], part);
        if (!bytes)
            continue;
        left = zt_left();
        if (run[0].kind == 2 && !left) {    /* every table is taken: those of multi-samples nothing names any more are given up */
            if (!pool_prune(1)) {           /* cannot be: there are as many as 127 slots and one guest can name */
                setbit(noroom, nums[0], 1);
                continue;
            }
            if (dir_sync())
                return -1;
            wait_fade();
            continue;
        }
        left -= run[0].kind == 2;
        off = pool_find(bytes, &room);
        if (!off) {
            r = pool_make_room(bytes, &compacted);
            if (r < 0)
                return r;
            if (!r && run_guest && !last_turn)
                slots_first = 1;            /* not crossed off yet: a slot may have the same sample */
            else if (!r)
                setbit(noroom, nums[0], 1);
            continue;
        }
        for (i = 1; i < n; i++) {
            k = run_set(i, nums[i], 0);
            if (!k || bytes + k > room || (run[i].kind == 2 && !left))
                break;
            left -= run[i].kind == 2;
            bytes += k;
        }
        if (run_guest) {                    /* for the screen: how much of it is there */
            sms.done = 0;
            sms.total = bytes;
        }
        views(0, SMS_LIST_N, nums, i);
        run_rev = rev;
        wait_fade();                        /* that place may still be heard */
        r = load_run(i, off, bytes, part);
        if (r < 0)
            return r;
    }
}

/* --- the loader task: the library --- */
/* whether an entry read from the +Drive holds. A kind this store does not know is a later firmware's: the entry, its data's
   place (frames: 16-bit words) and its folder are kept as they are, and nothing here plays it. Its rate may mean nothing */
static u32 ent_ok(const volatile struct sms_ent *e)
{
    u32 end;
    if (!e->kind || e->crc != crc32((const volatile u8 *)e, 60))
        return 0;
    if (e->frames < 4 || e->frames > (e->kind <= 2 ? (POOL_BYTES - DATA0) / 2u : 0x7fffff00u) || e->sector >= card_end)
        return 0;
    if (e->kind <= 2 && (!e->rate || (e->rate & 0x80000000u)))
        return 0;
    end = e->sector + (ext_bytes(e->frames) >> 9);
    if (e->sector >= DATA5)
        return !((e->sector - DATA5) % UNIT) && end <= card_end;
    return e->sector >= S4_DATA && end <= S4_END;
}

static u32 new_num(void)
{
    u32 i, n = num_next;
    for (i = 0; i < SMS_NUM_MAX; i++) {
        if (n < 1 || n > SMS_NUM_MAX)
            n = 1;
        if (!INDEX[n].kind && !(put.open && put.num == n)) {
            num_next = n + 1u;
            return n;
        }
        n++;
    }
    return 0;
}

/* a new entry, whole at once */
static void ent_put(u32 num, struct sms_ent *e)
{
    u32 s;
    if (BLOBOF[num])                        /* the number's sample of before still lies in the pool */
        blob_drop(BLOBOF[num] - 1u);
    e->birth = birth_next++;
    s = irq_off();
    copy32(&INDEX[num], e, 16);
    setbit(l_due, num, 1);                  /* its entry in the shared library is still to come */
    irq_on(s);
    index_changed(num);
    n_samples++;
    ent_units(num, 1);
}

/* a sample came in: slots that miss it by its sound have it again */
static void relink(u32 num)
{
    u32 n;
    for (n = slot_lo(INDEX[num].kind); n < slot_hi(INDEX[num].kind); n++)
        if ((LIST[n].flags & 1u) && !LIST[n].num && same_sound(num, LIST[n].flags, LIST[n].sum, LIST[n].frames)) {
            LIST[n].num = (u16)num;
            list_changed(n);
        }
}

static int32_t extra_write(u32 num, const volatile u8 *outline)
{
    zero32(SECB, 128);
    copy8(SECB, outline, 256);
    return cardw(SEC_EXTRA + num, 512, SECB);
}

/* 0.6's catalog 'DWS4' (notes/SMP10 2) */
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

/* its valid copy with the higher sequence in LD_BUF, *seq its sequence, 0 none. -> the +Drive's error if a copy could not be
   read, tried three times */
static int32_t cat_read(u32 *seq)
{
    u32 q[2], i, k;
    int32_t r = 0, e = 0;
    for (i = 0; i < 2; i++) {
        q[i] = 0;
        for (k = 0; k < 3; k++) {
            r = cardr(S4 + CAT_B_SEC * i, CAT_BYTES, LD_BUF + 0x8000u * i);
            if (!r)
                break;
        }
        if (r)
            e = r;
        else if (cat_valid(LD_BUF + 0x8000u * i))
            q[i] = get32(LD_BUF + 0x8000u * i + 8);
    }
    if (q[1] > q[0])
        copy32(LD_BUF, LD_BUF + 0x8000u, CAT_BYTES / 4u);
    *seq = q[1] > q[0] ? q[1] : q[0];
    return e;
}

/* 0.6's samples into the library, where they lie; what is the same as before stays, what 0.6 has taken away goes. The
   catalog is in LD_BUF */
static int32_t takeover(u32 seq)
{
    static u32 seen[512];
    static const char fname[24] = "FROM 0.6";
    struct sms_ent e;
    const u8 *c;
    u32 n, num, sector, frames, sum, f = 0, i;
    zero32(seen, 512);
    for (n = 1; n <= 64; n++) {
        legacy[n] = 0;
        c = LD_BUF + 64u + 48u * (n - 1u);
        if (!seq || !(c[3] & 1u))
            continue;
        frames = get32(c + 8);
        sum = get32(c + 16);
        sector = get32(c + 4);
        if (sector < DATA0 || (sector & 511u) || frames < 4 || frames > (POOL_BYTES - DATA0) / 2u
            || sector > POOL_BYTES - ext_bytes(frames))
            continue;
        sector = S4_DATA + ((sector - DATA0) >> 9);
        for (num = 1; num <= SMS_NUM_MAX; num++)
            if (INDEX[num].kind == 1 && INDEX[num].sector == sector && INDEX[num].frames == frames && INDEX[num].sum == sum)
                break;
        if (num > SMS_NUM_MAX) {
            if (!f) {
                for (f = 1; f < SMS_FOLDERS; f++)
                    if (FOLD[f].used && !FOLD[f].parent && FOLD[f].name[5] == '0' && FOLD[f].name[7] == '6'
                        && FOLD[f].name[0] == 'F')
                        break;
                if (f == SMS_FOLDERS) {
                    for (f = 1; f < SMS_FOLDERS && FOLD[f].used; f++)
                        ;
                    if (f == SMS_FOLDERS)
                        f = 0;
                    else {
                        FOLD[f].used = 1;
                        FOLD[f].parent = 0;
                        put_name(FOLD[f].name, (const u8 *)fname, 24);
                        fold_changed(f);
                        n_folders++;
                    }
                }
            }
            num = new_num();
            if (!num)
                break;
            zero32(&e, 16);
            e.kind = 1;
            e.folder = (u16)f;
            e.sector = sector;
            e.frames = frames;
            e.rate = get32(c + 12);
            e.sum = sum;
            put_name(e.name, c + 20, 16);
            e.hz = get32(c + 36);
            if (!e.rate || (e.rate & 0x80000000u))
                continue;
            i = (u32)extra_write(num, LD_BUF + 4096u + 256u * (n - 1u));
            if (i)
                return (int32_t)i;
            ent_put(num, &e);
        }
        legacy[n] = (u16)num;
        seen[num >> 5] |= 1u << (num & 31u);
    }
    for (num = 1; num <= SMS_NUM_MAX; num++)
        if (INDEX[num].kind && INDEX[num].sector < S4_END && !((seen[num >> 5] >> (num & 31u)) & 1u))
            drop_num(num);
    legacy_seq = seq;
    d_misc |= 1u;
    return 0;
}

static u32 sealed(const u8 *b, u32 magic)
{
    return get32(b) == magic && get32(b + 508) == crc32(b, 508);
}

/* entry n names a place on the +Drive that another one has: the older of the two is out of date */
static void overlap(u32 n)
{
    u32 m, a = INDEX[n].sector, b = a + UNIT * units_of(INDEX[n].frames), x, y;
    for (m = 1; m < n && INDEX[n].kind; m++) {
        x = INDEX[m].sector;
        y = x + UNIT * units_of(INDEX[m].frames);
        if (!INDEX[m].kind || x < DATA5 || x >= b || y <= a)
            continue;
        if (INDEX[m].birth < INDEX[n].birth) {
            ent_units(m, 0);
            zero32(&INDEX[m], 16);
            setbit(d_index, m >> 3, 1);
            n_samples--;
        } else {
            zero32(&INDEX[n], 16);
            setbit(d_index, n >> 3, 1);
        }
    }
}

/* our tables written whole, not through the journal, for a place that has none yet: the superblock last, so that a power cut before it starts this again */
static int32_t tables_first(void)
{
    int32_t r;
    zero32(SECB, 128);
    r = cardw(SEC_JA, 512, SECB);
    if (!r)
        r = cardw(SEC_JB, 512, SECB);
    if (!r)
        r = cardw(SEC_MARK, 512, SECB);
    act_build(SECB);
    if (!r)
        r = cardw(SEC_ACT, 512, SECB);
    jseq = home_due = 0;
    return r;
}

static int32_t tables_rest(void)
{
    u32 n;
    int32_t r = cardw(SEC_FOLD, 512u * FOLD_SECS, (const void *)FOLD);
    if (!r)
        r = cardw(SEC_LIST, 512u * LIST_SECS, (const void *)LIST);
    for (n = 0; n < INDEX_SECS && !r; n += 128u)
        r = cardw(SEC_INDEX + n, 0x10000u, (const void *)&INDEX[8 * n]);
    super_build(SECB);
    if (!r)
        r = cardw(SEC_SUPER, 512, SECB);
    if (!r)
        r = cardw(SEC_SUPER + 8u, 512, SECB);
    if (r)
        return r;
    zero32(d_index, 64);
    zero32(d_list, 3);
    d_fold = 0;
    d_misc = 0;
    return 0;
}

/* another firmware's samples lie in our tables (0.7.0 did not look, and they did not know of it): what they cover is not ours any more */
static void tables_clean(void)
{
    const u8 *e;
    u32 k = 0, h, s, b;
    while ((h = l_hit(S5, S5 + TAB_SECS, &k)) != 0) {
        e = LX + 64u * (h - 1u);
        s = le32(e) < S5 ? S5 : le32(e);
        for (b = l_ends(e); s < b && s < SEC_INDEX + INDEX_SECS; s++)
            if (s >= SEC_INDEX)
                zero32(&INDEX[8 * (s - SEC_INDEX)], 128);
            else if (s >= SEC_LIST && s < SEC_LIST + LIST_SECS)
                zero32(&LIST[16 * (s - SEC_LIST)], 128);
            else if (s >= SEC_FOLD && s < SEC_FOLD + FOLD_SECS)
                zero32(&FOLD[16 * (s - SEC_FOLD)], 128);
    }
}

static int32_t tables_place(void)           /* where another firmware's samples lie at 0x888000: up there, or the first free place */
{
    u32 u = l_taken(l_top(), l_top() + TAB_SECS) ? units_find(TAB_SECS / UNIT) : (l_top() - DATA5) / UNIT, i;
    if (u == 0xffffffffu)
        return -1;
    for (i = u; i < u + TAB_SECS / UNIT; i++)
        if (bit(BITS, i)) {                 /* a sample of ours up there: the first free place, then */
            u = units_find(TAB_SECS / UNIT);
            if (u == 0xffffffffu)
                return -1;
            break;
        }
    s5 = DATA5 + UNIT * u;
    l_foreign(S5, S5 + TAB_SECS);
    return 0;
}

static int32_t tables_move(void)            /* from where they lie to there, with the outlines */
{
    const u8 *e;
    u32 old = S5 + 0x1000u, i, k, h, s, b;
    int32_t r = tables_place();
    if (!r)
        r = tables_first();
    for (i = 0; i < TAB_SECS - 0x1000u && !r; i += 128u) {
        r = cardr(old + i, 0x10000u, LD_BUF);
        for (k = 0; (h = l_hit(old + i, old + i + 128u, &k)) != 0; ) {
            e = LX + 64u * (h - 1u);
            s = le32(e) < old + i ? old + i : le32(e);
            for (b = l_ends(e); s < b && s < old + i + 128u; s++)
                zero32(LD_BUF + 512u * (s - old - i), 128);
        }
        if (!r)
            r = cardw(SEC_EXTRA + i, 0x10000u, LD_BUF);
    }
    return r ? r : tables_rest();
}

/* the last transaction's entries, which may not have reached their places, into RAM alone: nothing may be written yet */
static int32_t journal_seen(u32 b)
{
    u32 i, s;
    int32_t r = cardr(b ? SEC_JB : SEC_JA, 512u * (1u + JMAX), JBUF);
    for (i = 0; !r && jseq && i < get32(JBUF + 8); i++) {
        s = get32(JBUF + 16 + 4 * i);
        if (s >= SEC_INDEX && s < SEC_INDEX + INDEX_SECS)
            copy32(&INDEX[8 * (s - SEC_INDEX)], JBUF + 512u * (1u + i), 128);
    }
    return r;
}

/* the library from the +Drive into RAM, at power-on; made new when there is none */
static int32_t lib_read(void)
{
    u32 i, n, seq, sa = 0, sb = 0, max = 0, clash, have, lost = 0;
    int32_t r;
    n_samples = n_folders = 0;
    legacy_seq = 0;
    card_end = CARD_SECTORS < CARD_MAX ? CARD_SECTORS : CARD_MAX;
    if (card_end < DATA5 + TOP_RESERVE + 0x10000u)
        return -1;
    units_n = units_free = (((card_end - TOP_RESERVE) & ~0x7ffu) - DATA5) / UNIT;
    zero32(BITS, units_n / 32u + 1u);
    zero32(INDEX, 16u * SMS_NUMS);
    zero32(FOLD, 8u * SMS_FOLDERS);
    zero32(LIST, 8u * SMS_LIST_N);
    zero32(VIEW, 4u * SMS_LIST_N);
    zero32(BLOBOF, SMS_NUMS / 2u);
    birth_next = num_next = 1;
    r = l_open();                           /* what the other firmwares have, and where our tables lie among it */
    if (!r)
        r = l_tables_at();
    if (r)
        return r;
    clash = !l_tab && !l_strange && l_taken(S5, S5 + TAB_SECS);
    r = l_sealed_at(S5);
    if (r && r != 1)
        return r;
    have = (u32)r;
    if (l_lost == 1 && (clash || !have))
        l_lock();                           /* theirs are among them, or our tables cannot say */
    /* the last transaction, whole in the journal: to its places, in case the power went before they were written. Not where the
       superblocks are gone: what is left of the journal may be its older half */
    r = cardr(SEC_JA, 512u * (1u + JMAX), JBUF);
    if (!r && sealed(JBUF, 0x4457534au) && get32(JBUF + 8) <= JMAX && get32(JBUF + 12) == crc32(JBUF + 512, 512u * get32(JBUF + 8)))
        sa = get32(JBUF + 4);
    if (!r)
        r = cardr(SEC_JB, 512u * (1u + JMAX), LD_BUF);
    if (r)
        return r;
    if (sealed(LD_BUF, 0x4457534au) && get32(LD_BUF + 8) <= JMAX && get32(LD_BUF + 12) == crc32(LD_BUF + 512, 512u * get32(LD_BUF + 8)))
        sb = get32(LD_BUF + 4);
    jseq = sb > sa ? sb : sa;
    if (jseq && have && !clash && !l_strange && l_lost != 1) {
        r = homes(sb > sa ? LD_BUF : JBUF);
        if (r)
            return r;
    }
    r = cardr(SEC_SUPER, 512u * 16u, LD_BUF);
    if (r)
        return r;
    i = sealed(LD_BUF, 0x44575335u) ? 0 : sealed(LD_BUF + 4096, 0x44575335u) ? 4096 : 1;
    if (i == 1 && l_lost == 1)
        l_lock();
    if (i == 1 && l_strange)
        return L_LOCKED;                          /* no library of ours, and a list we do not know: none is made */
    if (i == 1) {                           /* a sample of theirs covers both superblocks, or did: each entry of the index still speaks for itself */
        for (n = 0; n < INDEX_SECS; n += 128u) {
            r = cardr(SEC_INDEX + n, 0x10000u, (void *)&INDEX[8 * n]);
            if (r)
                return r;
        }
        tables_clean();
        for (n = 1; n < SMS_NUMS && !lost; n++)
            lost = INDEX[n].kind && ent_ok(&INDEX[n]);
        if (!lost)
            zero32(INDEX, 16u * SMS_NUMS);
    }
    if (i != 1 || lost) {
        if (!lost)
            legacy_seq = get32(LD_BUF + i + 8);
        for (n = 1; n <= 64; n++)
            legacy[n] = lost ? 0 : (u16)get16(LD_BUF + i + 16 + 2 * (n - 1));
        d_misc |= lost;                     /* the superblocks again */
        r = cardr(SEC_FOLD, 512u * FOLD_SECS, (void *)FOLD);
        if (!r)
            r = cardr(SEC_LIST, 512u * LIST_SECS, (void *)LIST);
        for (n = 0; n < INDEX_SECS && !r; n += 128u)
            r = cardr(SEC_INDEX + n, 0x10000u, (void *)&INDEX[8 * n]);
        if (!r && l_lost == 1)
            r = journal_seen(sb > sa);
        if (!r)
            r = cardr(SEC_ACT, 512, SECB);
        if (r)
            return r;
        if (clash)
            tables_clean();
        act.slot = -2;                      /* no project: the first look at the OS's settles it */
        if (sealed(SECB, 0x44575341u)) {
            act.gen = get32(SECB + 4);
            act.slot = (int32_t)get32(SECB + 8);
            for (n = 0; n < 4; n++)
                act.name[n] = get32(SECB + 12 + 4 * n);
        }
        for (n = 1; n < SMS_FOLDERS; n++)
            if (FOLD[n].used == 1 && FOLD[n].crc == crc32((const volatile u8 *)&FOLD[n], 28))
                n_folders++;
            else
                FOLD[n].used = 0;
        for (n = 1; n < SMS_FOLDERS; n++)       /* a folder whose own is gone: at the top */
            if (FOLD[n].used && FOLD[n].parent && (FOLD[n].parent >= SMS_FOLDERS || !FOLD[FOLD[n].parent].used)) {
                FOLD[n].parent = 0;
                fold_changed(n);
            }
        for (n = 1; n < SMS_NUMS; n++) {
            if (!INDEX[n].kind)
                continue;
            if (n > SMS_NUM_MAX || !ent_ok(&INDEX[n])) {
                INDEX[n].kind = 0;
                continue;
            }
            if (INDEX[n].sector >= DATA5) {
                i = (INDEX[n].sector - DATA5) / UNIT;
                for (seq = 0; seq < units_of(INDEX[n].frames); seq++)
                    if (bit(BITS, i + seq))
                        break;
                if (seq < units_of(INDEX[n].frames)) {
                    overlap(n);
                    if (!INDEX[n].kind)
                        continue;
                }
            }
            n_samples++;
            ent_units(n, 1);
            if (INDEX[n].birth >= max) {
                max = INDEX[n].birth;
                num_next = n + 1u;
            }
            if (INDEX[n].folder >= SMS_FOLDERS || (INDEX[n].folder && !FOLD[INDEX[n].folder].used)) {
                INDEX[n].folder = 0;            /* saved so, with its checksum: a neighbour's change writes this entry too */
                index_changed(n);
            }
        }
        birth_next = max + 1u;
        if (l_strange)
            l_foreign(DATA5, card_end);     /* nobody knows what is free: what is there plays, nothing new comes */
        else
            l_match();
        if (l_lost == 1) {
            if (l_alone()) {                /* the superblock again, and from the start, the journal's transaction this time too */
                r = l_head(L_SUPER, L_MAGIC, 1, L_LOW, L_SALT);
                if (r)
                    return r;               /* not written: ld_task's next try does the same */
                l_lost = 2;
                return lib_read();
            }
            l_lock();
            l_foreign(DATA5, card_end);
        }
        if (clash && !l_strange) {
            r = tables_move();
            if (r)
                return r;
        }
        for (n = 1; n <= 64; n++)               /* 0.6's slots name 0.6's samples: a number that is empty would be given anew */
            if (legacy[n] && (!num_ok(legacy[n]) || INDEX[legacy[n]].sector >= S4_END)) {
                legacy[n] = 0;
                d_misc |= 1u;
            }
        r = cat_read(&seq);
        /* a later sequence: 0.6 ran in between and changed its library. No valid copy, or one that could not be read, says
           nothing about it, and ours stays as it is */
        if (!r && seq > legacy_seq && !l_strange) {     /* (an older one: a short sample of another firmware lies over the newer copy) */
            r = takeover(seq);
            if (r)
                return r;
        }
        for (n = 1; n < SMS_LIST_N; n++)
            if (LIST[n].num && (!num_for(n, LIST[n].num) || !same_sound(LIST[n].num, LIST[n].flags, LIST[n].sum, LIST[n].frames)))
                LIST[n].num = 0;
        relink_all();
        r = l_settle();
        if (r)
            return r;
        return cardr(SEC_MARK, 512, SECB) ? card_res : 0;
    }
    /* no library yet */
    l_match();
    act.slot = -3;                          /* the project of this day keeps 0.6's 64, whatever its name */
    r = clash ? tables_place() : 0;
    if (!r)
        r = tables_first();
    if (r)
        return r;
    r = cat_read(&seq);
    if (r && !seq)
        return r;                           /* not a library without them: the next try */
    r = takeover(seq);
    if (r)
        return r;
    list_legacy();
    copy32(LIST, NEWL, 8u * SMS_LIST_N);
    r = tables_rest();
    if (!r)
        r = l_settle();
    if (r)
        return r;
    zero32(SECB, 128);                      /* no mark */
    return 0;
}

/* once the OS has its project: is it the one the list belongs to? Another firmware may have run in between */
static void identity(void)
{
    u32 i, base;
    if (!PROJECT_UP || frame_count < 300u)
        return;
    while (!id_seen || take_due) {
        i = take_due;
        take_due = 0;
        if (i == 1) {
            list_take(EARLY - P_KIT(0), (const u8 *)early_name);
        } else if (i == 2) {
            zero32(NEWL, 8u * SMS_LIST_N);
            list_install();
        } else if (id_moved() && act.slot != -3) {
            if (OS_SLOT >= 0) {
                base = ((u32)OS_SLOT + 11u) << 15;
                if (cardr(base, 512, SECB) || cardr(base + (P_KIT(0) >> 9), P_END - P_KIT(0), PROJ))
                    return;                 /* the list may be the only copy of the other project's: it stays as it is, nothing is
                                               saved over either, and the frame interrupt asks again */
                card_res = 0;
                list_take(PROJ - P_KIT(0), SECB + 8);
            } else {
                zero32(NEWL, 8u * SMS_LIST_N);
                if (p_uses_sampler(OS_WORK))
                    list_legacy();
                list_install();
            }
        }
        id_seen = 1;
    }
    act_follow();
}

#include "fastusb.c"

/* a piece of a sample being sent, from the write buffer */
static void put_piece(void)
{
    int32_t r = 0;
    u32 all = 2u * put_e.frames;
    if (fast_piece())                       /* it was not a WRITE's (fastusb.c) */
        return;
    if (dirty()) {                          /* its place may have been a removed sample's: that is saved first */
        r = commit();
        save_failed = r != 0;
    }
    if (r == 0)
        r = cardw(DATA5 + UNIT * put.unit + (put.off >> 9), put.bytes, WBUF);
    if (r == 0) {
        put.sum += put.psum;
        put.crc = put.pcrc;
        put.adl = put.padl;
        put.have = put.off + put.bytes > all ? all : put.off + put.bytes;
        card_res = 0;
    }
    put.busy = 0;                           /* not taken on an error: the page sends it again */
}

/* END: the outline first, then the entry that names both */
static void put_finish(void)
{
    u32 s;
    if (extra_write(put.num, put_req + 46) == 0) {
        put_e.sector = DATA5 + UNIT * put.unit;
        ent_put(put.num, &put_e);
        setbit(badsum, put.num, 0);
        relink(put.num);
        save_failed = commit() != 0;        /* ours first, then its entry in the shared library */
        if (!save_failed && !l_strange) {
            s = irq_off();
            setbit(l_due, put.num, 0);
            irq_on(s);
            if (l_enter(put.num, put.adl)) {
                s = irq_off();
                setbit(l_due, put.num, 1);
                irq_on(s);
            }
        }
        put.open = 0;
    }
    put.finish = 0;
}

static void outlines(void)
{
    u32 num = ol_want, i;
    if (!num)
        return;
    if (num <= SMS_NUM_MAX && cardr(SEC_EXTRA + num, 512, SECB) == 0) {
        i = ol_next++ & 63u;
        ol_num[i] = 0;
        copy32(OUTL + 256u * i, SECB, 64);
        ol_num[i] = (u16)num;
    }
    ol_want = 0;
}

const signed char *sms_outline(u32 num)
{
    u32 i;
    if (!num)
        return 0;
    for (i = 0; i < 64; i++)
        if (ol_num[i] == num)
            return (const signed char *)(OUTL + 256u * i);
    if (!ol_want) {
        ol_want = num;
        kick();
    }
    return 0;
}

/* 0.6's samples came in without an id: worked out from the +Drive when there is nothing else to do, one after another. -> 1
   one more is known, 0 none is left, or there is work */
static u32 ids(void)
{
    static u32 at;
    u32 num, n, s, off, k, f, c, sum, birth, sector;
    for (; at < SMS_NUM_MAX; at++) {
        num = at + 1u;
        if (INDEX[num].kind != 1 || INDEX[num].id)
            continue;
        s = irq_off();
        birth = INDEX[num].birth;
        sector = INDEX[num].sector;
        f = 2u * INDEX[num].frames;
        irq_on(s);
        c = 0xffffffffu;
        sum = 0;
        for (off = 0; off < f; off += k) {
            if (kicked)
                return 0;                   /* from its start the next time */
            k = f - off > LD_PIECE ? LD_PIECE : f - off;
            if (fw_card_read(sector + (off >> 9), (k + 511u) & ~511u, LD_BUF))
                break;
            c = crc_run(c, LD_BUF, k);
            for (n = 0; n < k; n += 2)
                sum += LD_BUF[n] | ((u32)LD_BUF[n + 1] << 8);
        }
        if (off < f || sum != INDEX[num].sum)
            continue;                       /* not read, or damaged: it keeps its sum, and its slots know the right one by it */
        s = irq_off();
        n = num_ok(num) && INDEX[num].birth == birth;
        if (n) {
            INDEX[num].id = ~c;
            index_changed(num);
        }
        irq_on(s);
        if (!n)
            continue;
        for (n = 1; n < SMS_SLOTS; n++)     /* its slots say it too */
            if (LIST[n].num == num) {
                s = irq_off();
                if (LIST[n].num == num) {
                    LIST[n].flags |= 2u;
                    LIST[n].sum = ~c;
                }
                irq_on(s);
                list_changed(n);
            }
        relink_due = 1;                     /* a slot may have missed it */
        at++;
        return 1;
    }
    return 0;
}

static void ld_task(void)
{
    int32_t r;
    u32 i;
    wait_frames(150);                       /* not while the OS starts, which reads the +Drive itself then: once the sound engine
                                               runs, as 0.6's loads did */
    r = lib_read();
    for (i = 0; r && i < 4; i++) {          /* a read that failed: once more, a second later */
        wait_frames(1500);
        r = lib_read();
    }
    if (r) {
        card_res = r;
        sms.card = 1;
    } else {
        card_res = l_strange ? L_LOCKED : 0;
        marked = get32(SECB) == 0x4457534du ? get32(SECB + 4) : 0;
        tries = marked;
        sms.held = marked >= 2;             /* two power-ons whose load did not end: wait to be asked */
        list_count();
        views(0, SMS_LIST_N, 0, 0);
        sms.rev_lib = sms.rev_list = 1u + (jseq << 8);
        sms.ready = 1;
    }
    for (;;) {
        fw_sem_take(ld_sem);
        kicked = 0;
        if (!sms.ready)
            continue;
        sms.busy = 1;
        do {
            if (put.busy)
                put_piece();
            if (put.finish)
                put_finish();
            identity();
            if (relink_due)
                relink_all();
            outlines();
            save_failed = commit() != 0;
            sms.step = ST_IDLE;
            list_count();
            views(0, SMS_LIST_N, 0, 0);
            r = 0;
            if (link_fails && fail_rev != sms.rev_lib + sms.rev_list)
                link_fails = 0;
            if (id_seen && link_fails < 3) {
                if (!dsp_fresh && !sms.held && need_bytes)
                    mark_write(tries + 1u); /* the first load since power-on, until it ends */
                r = recon();
                if (r < 0) {
                    dsp_fresh = 0;
                    fail_rev = sms.rev_lib + sms.rev_list;
                    if (++link_fails < 3) {
                        wait_frames(750);
                        r = 1;
                    }
                }
                if (r == 0 && marked && !sms.held) {
                    tries = 0;
                    mark_write(0);
                }
#ifdef SMP_TEST
                if (r == 0 && x_state == 2) {
                    x_state = dsp(Q_WAITDSP, 1500, 0) || dsp(Q_PEEK, x_addr, 0) ? 6 : 3;
                    x_value = lk.value;
                }
#endif
            }
            sms.step = ST_IDLE;
        } while (r > 0);
        sms.busy = 0;
        for (i = 0; i < 32 && !kicked && !save_failed && l_work(); i++)
            ;
        if (i || (!kicked && ids()))
            kick();                         /* to save it */
    }
}

/* power-on: the hook in the init task, once the +Drive answers */
void smps_card_ready(int32_t status)
{
    static u32 made;
    card_res = status;
    if (made)
        return;
    made = 1;
    crc32((const u8 *)"", 0);               /* its table, before two tasks could make it at once */
    sms.magic = 0x44575354u;                /* 'DWST' */
    zero32(LD_TCB, 24);
    zero32(IMG, 2u + 4u * SMS_LIST_N);
    zero32(HEADS, 32);
    zero32(MVOICE, 32);
    zero32(VIEW, 4u * SMS_LIST_N);
    zero32(LIST, 8u * SMS_LIST_N);
    if (status != 0) {
        sms.card = 1;
        return;
    }
    fw_sem_init(ld_sem, 0);
    fw_sem_init(dq_sem, 0);
    fw_task_create(LD_TCB, ld_task, 2, LD_STACK, LD_STACK_BYTES);
    fw_task_resume(LD_TCB);
}

/* --- for the screens --- */
u32 sms_num_of(u32 word)
{
    u32 n = SMS_DIRECT(word) ? SMS_NUM(word) : LIST[SMS_N(word)].num;
    return num_ok(n) ? n : 0;
}

u32 sms_state(u32 n)                        /* the loader's last word on slot n, if the slot is still what it looked at */
{
    if (VIEW[n].num == LIST[n].num && VIEW[n].used == (LIST[n].flags & 1u))
        return VIEW[n].state;
    return (LIST[n].flags & 1u) ? SMS_WAITING : SMS_EMPTY;
}

u32 sms_num_state(u32 num)                  /* the same of a library number, whether a slot has it or not */
{
    struct blob *b;
    if (!num_ok(num))
        return SMS_MISSING;
    b = blob_of(num);
    return b && !b->part ? SMS_LOADED : bit(badsum, num) ? SMS_BAD : bit(noroom, num) ? SMS_NOROOM : SMS_WAITING;
}

u32 sms_place(u32 num)
{
    struct blob *b = blob_of(num);
    return num && b ? b->off : 0;
}

const char *sms_name(u32 word, u32 *max)
{
    u32 n;
    *max = 24;
    if (SMS_DIRECT(word)) {
        n = SMS_NUM(word);
        return num_ok(n) ? (const char *)INDEX[n].name : 0;
    }
    n = SMS_N(word);
    if (!n || !(LIST[n].flags & 1u))
        return 0;
    if (num_ok(LIST[n].num))
        return (const char *)INDEX[LIST[n].num].name;
    *max = 16;
    return (const char *)LIST[n].name;
}

/* --- USB --- */
static u8 out[1024];                        /* LIB's 843 bytes packed are 972 */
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
#define USB_ROOM 0x800u                     /* the writer waits from 0xffb on; an answer is 0x520 at most */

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

/* the state (notes/SMP16 7), and a number after it when num is not ~0 */
static void reply_state(u32 cmd, u32 status, u32 num)
{
    static u8 b[72];
    u32 i;
    zero32(b, 18);
    b[0] = PROTO;
    b[1] = (u8)((put.open ? 1u : 0) | (put.busy || put.finish ? 2u : 0) | (sms.busy ? 4u : 0) | (sms.held ? 8u : 0)
                | (card_res ? 16u : 0) | (sms.ready ? 0 : 32u));
    b[2] = (u8)sms.step;
    b[3] = (u8)card_res;
    put32(b + 4, sms.rev_lib);
    put32(b + 8, sms.rev_list);
    put32(b + 12, UNIT * units_free);
    put32(b + 16, UNIT * units_n);
    put16(b + 20, n_samples);
    put16(b + 22, n_folders);
    put32(b + 24, put.open ? put.have : 0);
    put32(b + 28, sms.done);
    put32(b + 32, sms.total);
    put32(b + 36, need_bytes);
    put32(b + 40, POOL_BYTES - DATA0);
    put16(b + 44, (u32)(int32_t)OS_SLOT);
    put16(b + 46, list_used);
    for (i = 0; i < 4; i++)
        put32(b + 48 + 4 * i, OS_NAME[i]);
    put32(b + 64, act.gen);
    if (num != 0xffffffffu)
        put16(b + 68, num);
    reply(cmd, status, b, num != 0xffffffffu ? 70 : 68);
}

#ifdef SMP_TEST
/* test builds only (they read the unit's memory); -> 1 when the command was one of these */
static u32 test_command(u32 cmd, u32 n)
{
    static u8 pb[136];
    const volatile u8 *a8;
    u32 off, w, k, i, s;
    int32_t r;
    if (cmd == C_CFPEEK) {                  /* an address, a width (1, 2 or 4 bytes a read), a count; at most 48 bytes */
        off = n >= 6 ? get32(plain) : 0;
        w = n >= 6 ? plain[4] : 0;
        k = n >= 6 ? plain[5] : 0;
        if ((w != 1 && w != 2 && w != 4) || k < 1 || w * k > 48 || (off & (w - 1u))) {
            reply(cmd, S_BAD, 0, 0);
            return 1;
        }
        for (i = 0; i < k; i++) {
            a8 = (const volatile u8 *)(off + w * i);
            if (w == 1)
                pb[i] = *a8;
            else if (w == 2)
                put16(pb + 2 * i, *(const volatile u16 *)a8);
            else
                put32(pb + 4 * i, *(const volatile u32 *)a8);
        }
        reply(cmd, S_OK, pb, w * k);
    } else if (cmd == C_CARD) {             /* a sector, an offset in it: the result, the sector's byte sum, 40 bytes */
        off = n >= 6 ? get32(plain) : 0;
        w = n >= 6 ? get16(plain + 4) : 0;
        if (n < 6 || w > 472) {
            reply(cmd, S_BAD, 0, 0);
            return 1;
        }
        r = fw_card_read(off, 512, OUTB);
        for (s = 0, i = 0; i < 512; i++)
            s += OUTB[i];
        put32(pb, (u32)r);
        put32(pb + 4, s);
        copy8(pb + 8, OUTB + w, 40);
        reply(cmd, r == 0 ? S_OK : S_CARD, pb, 48);
    } else if (cmd == C_PROF) {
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
        for (i = 0; i < 16; i++) {
            put32(pb + 4 + 4 * i, pf.prio[i]);
            put16(pb + 72 + 2 * i, pf.wait[i]);
            put16(pb + 104 + 2 * i, pf.hold[i]);
        }
        put32(pb + 68, pf.held);
        reply(cmd, S_OK, pb, 136);
    } else if (cmd == C_X) {                /* 1, a DSP address: one word through the link; nothing: how it stands (state
                                               0 idle, 2 running, 3 done, 6 no answer; 1, 1, 0; done; address; value) */
        w = S_OK;
        if (n >= 5 && plain[0] == 1) {
            if (x_state == 2 || !sms.ready) {
                w = S_BUSY;
            } else {
                x_addr = get32(plain + 1);
                x_state = 2;
                kick();
            }
        } else if (n >= 1) {
            w = S_BAD;
        }
        for (i = 0; i < 24; i++)
            pb[i] = 0;
        pb[0] = (u8)x_state;
        pb[1] = pb[2] = 1;
        put32(pb + 4, x_state == 3);
        put32(pb + 8, x_addr);
        put32(pb + 12, x_value);
        reply(cmd, w, pb, 24);
    } else {
        return 0;
    }
    return 1;
}
#endif

static u32 fold_ok(u32 f)
{
    return f < SMS_FOLDERS && (f == 0 || FOLD[f].used);
}

static u32 fold_empty(u32 f)
{
    u32 i;
    for (i = 1; i < SMS_FOLDERS; i++)
        if (FOLD[i].used && FOLD[i].parent == f)
            return 0;
    for (i = 1; i <= SMS_NUM_MAX; i++)
        if (INDEX[i].kind && INDEX[i].folder == f)
            return 0;
    return 1;
}

/* the commands that only read; -> 1 when it was one */
static u32 ask(u32 cmd, u32 n)
{
    static u8 b[848];
    u32 i, k = 0, c, at;
    if (cmd == C_LIB) {
        i = n >= 3 ? get16(plain) : 0;
        c = n >= 3 ? plain[2] : 0;
        if (i < 1 || c < 1 || c > 14) {
            reply(cmd, S_BAD, 0, 0);
            return 1;
        }
        for (; i <= SMS_NUM_MAX && k < c; i++) {
            if (!INDEX[i].kind)
                continue;
            at = 3u + 60u * k++;
            put16(b + at, i);
            put16(b + at + 2, INDEX[i].kind);
            put16(b + at + 4, INDEX[i].folder);
            copy8(b + at + 6, (const volatile u8 *)&INDEX[i].sector, 40);      /* sector, frames, rate, sum, name */
            copy8(b + at + 46, (const volatile u8 *)&INDEX[i].hz, 10);         /* hz, birth, beats */
            put32(b + at + 56, INDEX[i].id);
        }
        for (; i <= SMS_NUM_MAX && !INDEX[i].kind; i++)
            ;
        put16(b, i <= SMS_NUM_MAX ? i : 0);
        b[2] = (u8)k;
        reply(cmd, S_OK, b, 3u + 60u * k);
    } else if (cmd == C_FOLDERS) {
        i = n >= 2 ? get16(plain) : 0;
        for (i = i ? i : 1; i < SMS_FOLDERS && k < 28; i++)
            if (FOLD[i].used) {
                at = 3u + 28u * k++;
                put16(b + at, i);
                copy8(b + at + 2, (const volatile u8 *)&FOLD[i].parent, 26);
            }
        for (; i < SMS_FOLDERS && !FOLD[i].used; i++)
            ;
        put16(b, i < SMS_FOLDERS ? i : 0);
        b[2] = (u8)k;
        reply(cmd, S_OK, b, 3u + 28u * k);
    } else if (cmd == C_SLOTS) {
        i = n >= 3 ? get16(plain) : SMS_LIST_N;
        c = n >= 3 ? plain[2] : 0;
        if (c < 1 || c > 128 || i + c > SMS_LIST_N) {
            reply(cmd, S_BAD, 0, 0);
            return 1;
        }
        put16(b, i);
        for (k = 0; k < c; k++, i++) {
            put16(b + 2 + 4 * k, LIST[i].num);
            b[4 * k + 4] = (u8)sms_state(i);
            b[4 * k + 5] = (u8)(LIST[i].flags & 1u);
        }
        reply(cmd, S_OK, b, 2u + 4u * c);
    } else if (cmd == C_SLOT) {
        i = n >= 2 ? get16(plain) : 0;
        if (!slot_n_ok(i)) {
            reply(cmd, S_BAD, 0, 0);
            return 1;
        }
        copy8(b, (const volatile u8 *)&LIST[i], 32);
        b[32] = VIEW[i].state;
        reply(cmd, S_OK, b, 33);
    } else if (cmd == C_OUTLINE) {
        i = n >= 2 ? get16(plain) : 0;
        if (i < 1 || i > SMS_NUM_MAX || !INDEX[i].kind) {
            reply(cmd, S_NONE, 0, 0);
        } else {
            k = fw_card_read(SEC_EXTRA + i, 512, OUTB) ? S_CARD : S_OK;
            put16(b, i);
            copy8(b + 2, OUTB, 256);
            reply(cmd, k, b, 258);
        }
    } else if (cmd == C_READ) {
        i = n >= 8 ? get16(plain) : 0;
        at = n >= 8 ? get32(plain + 2) : 0;
        c = n >= 8 ? get16(plain + 6) : 0;
        if (i < 1 || i > SMS_NUM_MAX || !INDEX[i].kind) {
            reply(cmd, S_NONE, 0, 0);
        } else if (c < 1 || c > 384 || at >= INDEX[i].frames || c > INDEX[i].frames - at) {
            reply(cmd, S_BAD, 0, 0);
        } else {
            k = (2u * at) & 511u;
            put16(b, i);
            put32(b + 2, at);
            i = fw_card_read(INDEX[i].sector + (at >> 8), (k + 2u * c + 511u) & ~511u, OUTB) ? S_CARD : S_OK;
            copy8(b + 6, OUTB + k, 2u * c);
            reply(cmd, i, b, 6u + 2u * c);
        }
    } else {
        return 0;
    }
    return 1;
}

/* the commands that change the library or the slots; -> the status */
static u32 change(u32 cmd, u32 n, u32 *num)
{
    static struct scratch t;
    struct sms_rec ra, rb;
    volatile struct sms_folder *f;
    u32 i, a, b, s;
    a = n >= 2 ? get16(plain) : 0xffffu;
    b = n >= 4 ? get16(plain + 2) : 0xffffu;
    if (cmd == C_ASSIGN) {
        if (n < 4 || (n & 3u) || n > 256)
            return S_BAD;
        list_nums(&t);
        for (i = 0; i < n; i += 4) {
            a = get16(plain + i);
            b = get16(plain + i + 2);
            if (!slot_n_ok(a))
                return S_BAD;
            if (b && !num_for(a, b))
                return S_NONE;
            t.nums[a] = (u16)b;
        }
        if (pool_sum(&t) > POOL_BYTES - DATA0)
            return S_ROOM;
        for (i = 0; i < n; i += 4)
            rec_set(get16(plain + i), get16(plain + i + 2));
        return S_OK;
    }
    if (cmd == C_SWAP) {
        if (n != 4 || !slot_n_ok(a) || !slot_n_ok(b) || a == b || SMS_KIND(a) != SMS_KIND(b))
            return S_BAD;
        s = irq_off();
        copy32(&ra, &LIST[a], 8);
        copy32(&rb, &LIST[b], 8);
        copy32(&LIST[a], &rb, 8);
        copy32(&LIST[b], &ra, 8);
        irq_on(s);
        list_changed(a);
        list_changed(b);
        return S_OK;
    }
    if (cmd == C_RENAME) {
        if (n != 26)
            return S_BAD;
        if (a < 1 || a > SMS_NUM_MAX || !INDEX[a].kind)
            return S_NONE;
        s = irq_off();
        put_name(INDEX[a].name, plain + 2, 24);
        index_changed(a);
        setbit(l_due, a, 1);                /* its entry in the shared library too */
        irq_on(s);
        for (i = 1; i < SMS_LIST_N; i++)
            if (LIST[i].num == a) {
                put_name(LIST[i].name, plain + 2, 16);
                list_changed(i);
            }
        return S_OK;
    }
    if (cmd == C_FILE) {
        if (n < 4 || (n & 1u) || n > 258 || !fold_ok(a))
            return S_BAD;
        for (i = 2; i < n; i += 2) {
            b = get16(plain + i);
            if (b < 1 || b > SMS_NUM_MAX || !INDEX[b].kind)
                return S_NONE;
        }
        for (i = 2; i < n; i += 2) {
            b = get16(plain + i);
            s = irq_off();
            INDEX[b].folder = (u16)a;
            index_changed(b);
            irq_on(s);
        }
        return S_OK;
    }
    if (cmd == C_REMOVE) {
        if (n < 2 || (n & 1u) || n > 256)
            return S_BAD;
        for (i = 0; i < n; i += 2) {
            a = get16(plain + i);
            if (a < 1 || a > SMS_NUM_MAX || !INDEX[a].kind)
                return S_NONE;
        }
        for (i = 0; i < n; i += 2)
            if (INDEX[get16(plain + i)].kind)
                drop_num(get16(plain + i));
        return S_OK;
    }
    if (cmd == C_MKDIR) {
        if (n != 26 || !fold_ok(a))
            return S_BAD;
        for (i = 1; i < SMS_FOLDERS && FOLD[i].used; i++)
            ;
        if (i == SMS_FOLDERS)
            return S_FULL;
        *num = i;
        f = &FOLD[i];
        s = irq_off();
        f->parent = (u16)a;
        put_name(f->name, plain + 2, 24);
        f->used = 1;
        fold_changed(i);
        irq_on(s);
        n_folders++;
        return S_OK;
    }
    /* RENDIR, RMDIR, MVDIR */
    if (a < 1 || a >= SMS_FOLDERS || !FOLD[a].used)
        return S_NONE;
    f = &FOLD[a];
    if (cmd == C_RENDIR) {
        if (n != 26)
            return S_BAD;
        s = irq_off();
        put_name(f->name, plain + 2, 24);
        fold_changed(a);
        irq_on(s);
    } else if (cmd == C_MVDIR) {
        if (n != 4 || !fold_ok(b))
            return S_BAD;
        for (i = b, s = 0; i && s < SMS_FOLDERS; i = FOLD[i].parent, s++)
            if (i == a)
                return S_BAD;               /* into itself */
        s = irq_off();
        f->parent = (u16)b;
        fold_changed(a);
        irq_on(s);
    } else {
        if (n != 2)
            return S_BAD;
        if (!fold_empty(a))
            return S_NOTEMPTY;
        s = irq_off();
        zero32(f, 8);
        irq_on(s);
        setbit(&d_fold, a >> 4, 1);
        sms.rev_lib++;
        n_folders--;
    }
    return S_OK;
}

static u32 put_open(u32 n, u32 *num)
{
    struct sms_ent *e = &put_e;
    u32 units, u;
    if (n != sizeof put_req)
        return S_BAD;
    if (put.open || put.busy) {
        for (u = 0; u < n && plain[u] == put_req[u]; u++)
            ;
        if (u < n || put.busy || put.finish || put.have)
            return S_BUSY;
        *num = put.num;                     /* the very same again: its answer was lost */
        return S_OK;
    }
    zero32(e, 16);
    e->kind = (u16)get16(plain);
    e->folder = (u16)get16(plain + 2);
    e->frames = get32(plain + 4);
    e->rate = get32(plain + 8);
    e->sum = get32(plain + 12);
    e->hz = get32(plain + 16);
    put_name(e->name, plain + 20, 24);
    e->beats = (u16)get16(plain + 44);
    e->id = get32(plain + 302);
    /* 1.3: a multi-sample (kind 2): its frames are its 16-bit words, the head and one zone at least; its hz the zones */
    if (e->kind < 1 || e->kind > 2 || !fold_ok(e->folder) || e->frames < (e->kind == 2 ? 48u : 4u) || e->frames > (POOL_BYTES - DATA0) / 2u
        || !e->rate || (e->rate & 0x80000000u))
        return S_BAD;
    units = units_of(e->frames);
    if (units > units_free)
        return S_ROOM;
    u = units_find(units);
    if (u == 0xffffffffu)
        return S_ROOM;
    *num = l_free ? new_num() : 0;          /* it needs an entry in the shared library as well */
    if (!*num)
        return S_FULL;
    units_mark(u, units, 1);
    copy8(put_req, plain, n);
    put.num = *num;
    put.unit = u;
    put.units = units;
    put.have = 0;
    put.sum = 0;
    put.crc = 0xffffffffu;
    put.adl = 1;
    put.finish = 0;
    put.open = 1;
    return S_OK;
}

static u32 put_write(u32 n)
{
    u32 off = n >= 4 ? get32(plain) : 0xffffffffu, words = n >= 4 ? (n - 4u) >> 1 : 0, a = put_e.frames, i, j, s = 0;
    if (put.busy || put.finish)
        return S_BUSY;                      /* a piece is being written: ask again */
    if (!put.open || n < 6 || ((n - 4u) & 1u) || words > 6144u)
        return S_BAD;
    if (put.have != 0 && (2u * (off + words) == put.have || (off + words == a && put.have == 2u * a)))
        return S_OK;                        /* the piece just taken, sent again */
    if (2u * off != put.have || off + words > a)
        return S_ORDER;
    if ((off & 255u) || ((words & 255u) && off + words != a))
        return S_BAD;
    for (i = 0; i < words; i++) {
        j = get16(plain + 4 + 2 * i);
        WBUF[2 * i] = (u8)j;
        WBUF[2 * i + 1] = (u8)(j >> 8);
        s += j;
    }
    for (i = 2 * words; i & 511u; i++)
        WBUF[i] = 0;
    if (put_e.kind == 2 && !off && (words < 48u || le32(WBUF) != MSM_MAGIC || le32(WBUF + 12) > 2u * a))
        return S_BAD;                       /* no multi-sample: it could never be loaded */
    put.off = 2u * off;
    put.bytes = i;
    put.psum = s;
    put.pcrc = crc_run(put.crc, WBUF, 2u * words);
    put.padl = adler(put.adl, WBUF, 2u * words);
    put.busy = 1;
    kick();
    return S_OK;
}

void smps_sysex(const u8 *m, u32 len, u32 source)
{
    u32 cmd, n = 0, i, j, status = S_OK, num = 0xffffffffu;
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
        reply_state(cmd, S_OK, num);
        return;
    }
#ifdef SMP_TEST
    if (test_command(cmd, n))
        return;
#endif
    if (!sms.ready) {                       /* no +Drive at power-on, or the library is not read yet */
        reply_state(cmd, sms.card ? S_CARD : S_BUSY, num);
        return;
    }
    if (fast_message(cmd, plain, n))
        return;
    if (ask(cmd, n))
        return;
    if (cmd == C_PUT) {
        status = put_open(n, &num);
    } else if (cmd == C_WRITE) {
        status = put_write(n);
    } else if (cmd == C_END) {
        if (put.busy || put.finish) {
            status = S_BUSY;
        } else if (!put.open || put.have != 2u * put_e.frames) {
            status = S_ORDER;
        } else if (put.sum != put_e.sum || ~put.crc != put_e.id) {
            status = S_SUM;
        } else {
            num = put.num;
            put.finish = 1;
            sms.busy = 1;
            kick();
        }
    } else if (cmd == C_ABORT) {
        if (put.busy || put.finish) {
            status = S_BUSY;
        } else if (put.open) {
            put.open = 0;
            units_mark(put.unit, put.units, 0);
        }
    } else if (cmd == C_LOAD) {
        if (n >= 1 && plain[0] == 1) {
            sms.busy = 1;
            sms_unhold();
        }
    } else if (cmd == C_CLEAR) {
        if (n != 4 || get32(plain) != 0x434c5235u) {
            status = S_BAD;
        } else if (put.open) {
            status = S_BUSY;
        } else {
            for (i = 1; i <= SMS_NUM_MAX; i++)
                if (INDEX[i].kind)
                    drop_num(i);
            for (i = 1; i < SMS_FOLDERS; i++)
                if (FOLD[i].used) {
                    j = irq_off();
                    zero32(&FOLD[i], 8);
                    irq_on(j);
                    setbit(&d_fold, i >> 4, 1);
                }
            n_folders = 0;
            sms.rev_lib++;
            sms.busy = 1;
            kick();
        }
    } else if (cmd == C_ASSIGN || cmd == C_SWAP || cmd == C_RENAME || cmd == C_FILE || cmd == C_REMOVE || cmd == C_MKDIR
               || cmd == C_RENDIR || cmd == C_RMDIR || cmd == C_MVDIR) {
        status = (cmd == C_ASSIGN || cmd == C_SWAP) && !id_seen ? S_BUSY : change(cmd, n, &num);
        if (status == S_OK) {
            if (cmd == C_ASSIGN)
                sms.held = 0;
            sms.busy = 1;
            kick();
        }
    } else {
        reply(cmd, S_BAD, 0, 0);
        return;
    }
    reply_state(cmd, status, num);
}
