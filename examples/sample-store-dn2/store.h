/* SPDX-License-Identifier: GPL-2.0-or-later */
/* sample-store-dn2 1.3: what sample-machine-dn2 reads and calls (dn2-cfw notes/SMP16-library-format-and-design.md has the
 * format, notes/MSM1-multi-sample-study.md section 11 the multi-samples). All of it lies in the store's region, 0x46800000 to
 * 0x47800000. */
#ifndef SMS_STORE_H
#define SMS_STORE_H
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

#define SMS_SLOTS 1024u                 /* the slots' index n = bank * 128 + slot; slot 0 of a bank is none */
#define SMS_LIST_N 1152u                /* 1.3: and the multi-samples' 127, bank 8: n = 1024 + slot */
#define SMS_MULTI 1024u                 /* their bank's slot 0 */
#define SMS_KIND(n) ((n) >= SMS_SLOTS ? 2u : 1u)        /* what slot n holds: a sample, a multi-sample */
#define SMS_NUMS 16384u
#define SMS_NUM_MAX 16255u              /* the highest library number: SAMP's word for it stays below 0x7f00 */
#define SMS_FOLDERS 512u

/* a record of a project's list, as on the +Drive */
struct sms_rec {
    u16 num;                            /* the library number; 0: none, or no longer in the library */
    u16 flags;                          /* 1: the slot is used; 2: sum is the sample's id */
    u32 sum, frames, hz;
    char name[16];
};
/* a library entry, as on the +Drive */
struct sms_ent {
    u16 kind;                           /* 0 unused, 1 a sample, 2 a multi-sample; others: a later firmware's, kept */
    u16 folder;
    u32 sector, frames, rate, sum;
    char name[24];
    u32 hz, birth;                      /* hz of a multi-sample: its zones */
    u16 beats, zero;
    u32 id;                             /* CRC-32 of its words, low byte first; 0: not known yet (0.6's) */
    u32 crc;
};
struct sms_folder {
    u16 used, parent;
    char name[24];
    u32 crc;
};
/* a slot in the sound memory */
struct sms_view {
    u32 off;                            /* its pool offset, when it is loaded */
    u32 frames;
    u16 num;
    u8 state;                           /* SMS_EMPTY .. */
    u8 used;
    u32 zero;
};
enum { SMS_EMPTY, SMS_WAITING, SMS_LOADING, SMS_LOADED, SMS_BAD, SMS_MISSING, SMS_NOROOM };

struct sms_status {
    u32 magic;                          /* 'DWST' once the store runs */
    u32 ready;                          /* the library is read */
    u32 step, busy;
    u32 done, total;                    /* bytes of the running load */
    u32 held;                           /* the boot guard: the last power-on's load did not end */
    u32 rev_lib, rev_list;
    u32 card;                           /* 1: no +Drive */
};
extern volatile struct sms_status sms;

#define SMS_HEADS ((volatile u32 *)0x46801080u)                         /* the voices' positions, two words each */
#define SMS_LIST ((volatile struct sms_rec *)0x46840000u)
#define SMS_VIEW ((volatile struct sms_view *)0x4684a000u)
#define SMS_FOLD ((volatile struct sms_folder *)0x46850000u)
#define SMS_INDEX ((volatile struct sms_ent *)0x46900000u)

/* 1.3: MULTI (machine type 6). The table of a multi-sample in the sound memory, as it lies there (little-endian words; dn2-cfw
   tools/dspsplice/src/smp/multi.h): its number of zones at + 8, a zone's 32 bytes from + 64 on: low key, high key (bit 7: it
   loops), low and high velocity, ... */
#define SMS_ZT(z) ((u8 *)(0x46e80000u + 0x5000u * (z)))
#define SMS_ZONES 512u                  /* zones a multi-sample has at most */
/* what the voices of MULTI play, 16 x 2 words: the multi-sample's library number (0 none) | the key << 16; the zone */
#define SMS_MVOICE ((volatile u32 *)0x46801100u)

/* SAMP's word: the slot h in the high byte, the bank in bits 0 to 2; or, with bit 7, a library number. MULT's: the same with bank 8 */
#define SMS_DIRECT(w) (((w) & 0x80u) != 0)
#define SMS_N(w) (((w) & 8u ? SMS_MULTI : ((w) & 7u) << 7) | (((w) >> 8) & 0x7fu))
#define SMS_WORD(n) ((((n) & 0x7fu) << 8) | ((n) >> 7))
#define SMS_NUM(w) (((((w) >> 8) & 0x7fu) << 7) | ((w) & 0x7fu))
#define SMS_DWORD(num) ((((num) >> 7) << 8) | 0x80u | ((num) & 0x7fu))

/* for the screens (the OS's screen task) */
u32 sms_num_of(u32 word);                                   /* the library number behind SAMP's word, 0 none */
const char *sms_name(u32 word, u32 *max);                   /* its name and that field's length; 0: none */
u32 sms_state(u32 n);                                       /* slot n: SMS_EMPTY .. */
u32 sms_num_state(u32 num);                                 /* library sample num: SMS_WAITING, _LOADED, _BAD, _MISSING or _NOROOM */
u32 sms_place(u32 num);                                     /* its pool offset, 0 when it is not in the sound memory */
const signed char *sms_outline(u32 num);                    /* 128 x (min, max), or 0: asked for, look again later */
u32 sms_slot_of(u32 num);                                   /* the first slot n that has it, 0 none */
u32 sms_first_free(u32 from);                               /* the first empty slot of n's kind from n on, 0 none */
u32 sms_put_slot(u32 n, u32 num);                           /* 0 done, 5 the store is not ready, 6 no room in the sound memory, 7 no such sample (or not of the slot's kind) */
const volatile u8 *sms_zones(u32 num);                      /* the table of a multi-sample that can play now, 0: it cannot */
u32 sms_clear_slot(u32 n);                                  /* 0 done */
void sms_hear(int track, u32 raw, u32 word);                /* notes of track whose SAMP is raw play word instead; track -1: off */
void sms_unhold(void);
#endif
