/* SPDX-License-Identifier: GPL-2.0-or-later */
/* guest-ok (Digitone II OS 1.12): a build that was started from one of Multitone's slots says that it runs.
 *
 * Multitone (github.com/w0ts/multitone) keeps firmwares on the +Drive and starts the one that was picked. Its record of that, sector 0x4D8000
 * ('MTRO'), has the pick marked "pending"; a pick that is still pending at the next power-on counts a try, and after two tries Elektron's OS
 * comes instead. So a build has to say once that it runs: pending and tries to 0, that sector written back. Nothing else is written, and
 * nothing at all on a build that is flashed, or when the record is not whole or not pending.
 *
 * "It runs" means the sound engine too. Every reply of Digiwerk's engine carries the count of the blocks its reverb has finished (mrb2_glue.c, MB2_CRUMB;
 * the reply lies at 0x80001A20). This looks at it in every pass of the screen's loop, 30 a second; 900 passes in which it moved are half a
 * minute of screen and of sound. A build whose sound engine stops, our usual fault, never says so, and the slot gives way to Elektron's OS.
 *
 * Whoever switches off or restarts before that has a failed start on the record, and after two of them Elektron's OS opens the project, with
 * SAMPLER and MULTI tracks as FM TONE. So gok_waits is 1 for as long as a start from a slot has not been reported, for a mod that restarts the
 * unit to wait for. (The kernel's head stays in memory over a reset that is not Multitone's: a build that is flashed from the STARTUP menu right
 * after a guest has run, without the power going, may still see it. Then this clears a record that is whole and pending, Multitone's own.)
 *
 * The record, the kernel's head and the conditions are those of kit/csrc/sampler/mtguest.c of w0ts/multitone (the same in 1.2.1 and in the
 * tree of 29 Dec 2026), Copyright (c) 2026 w0ts, used under the MIT License: see LICENSE.kit. */
typedef unsigned int u32;
typedef unsigned char u8;

extern int gok_read(u32 sector, u32 bytes, void *to);           /* Elektron's: they take the +Drive's mutex themselves; 0: done */
extern int gok_write(u32 sector, u32 bytes, const void *from);

#define CARD_ON      (*(volatile const u32 *)0x4461C68Cu)
#define CARD_SECTORS (*(volatile const u32 *)0x4461C6B0u)
#define HEART        (*(volatile const u32 *)0x80001A2Cu)       /* the reply's word 3 */
#define ENOUGH       900u

#define KERNEL       0x47F00000u
#define KERNEL_END   0x47F0FF00u
#define K_MAGIC      0x4D544B54u                                /* 'MTKT' */
#define K_STARTED    1u                                         /* the kernel started this firmware */
struct kernel { u32 magic, build; const volatile u32 *state; u32 spare; };

#define ROOT         0x4D8000u
#define ROOT_END     0x5D8000u                                  /* Multitone's part of the +Drive */
#define R_MAGIC      0x4D54524Fu                                /* 'MTRO' */
struct root { u32 magic, version, pick, pending, tries, last_why, spare, crc; };

#define TRIES        5u                                         /* when the +Drive does not answer: again three seconds later */
#define AGAIN        90u

/* what came of it: 0 not yet, 1 not started from a slot, 2 no +Drive, 3 it could not be read, 4 the record is not whole or not pending,
 * 5 said, 6 it could not be written, 7 at it */
volatile u32 gok_state = 0;
volatile u32 gok_waits = 0;                                     /* 1: started from a slot, and not said yet */
static u32 beats = 0, last = 0, tries = 0, looked = 0;
static u8 sector[512] __attribute__((aligned(16)));             /* the driver's DMA wants it so */

static u32 crc32(const u8 *b, u32 n)
{
    u32 c = 0xFFFFFFFFu, k;
    while (n--) {
        c ^= *b++;
        for (k = 0; k < 8u; k++)
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

static int from_a_slot(void)
{
    const volatile struct kernel *k = (const volatile struct kernel *)KERNEL;
    u32 at = (u32)k->state;
    return k->magic == K_MAGIC && at >= KERNEL && at < KERNEL_END && !(at & 3u) && *k->state == K_STARTED;
}

static u32 say(void)
{
    struct root *r = (struct root *)sector;
    if (!CARD_ON || CARD_SECTORS < ROOT_END)
        return 2;
    if (gok_read(ROOT, 512u, sector))
        return 3;
    if (r->magic != R_MAGIC || r->version != 1u || r->crc != crc32(sector, 28u) || !r->pending)
        return 4;
    r->pending = 0;
    r->tries = 0;
    r->crc = crc32(sector, 28u);
    return gok_write(ROOT, 512u, sector) ? 6u : 5u;
}

/* every pass of the screen's loop */
void gok_tick(void)
{
    u32 h, s;
    if (!looked) {                                              /* the first pass: the kernel is as it left things */
        looked = 1;
        if (from_a_slot())
            gok_waits = 1;
        else
            gok_state = 1;
    }
    if (gok_state)
        return;
    h = HEART;
    if (h == last)
        return;
    last = h;
    if (++beats < ENOUGH)
        return;
    gok_state = 7;                                              /* say() waits for the +Drive: nobody else comes in here meanwhile */
    s = say();
    if ((s == 2u || s == 3u || s == 6u) && ++tries < TRIES) {
        beats = ENOUGH - AGAIN;
        s = 0;
    } else
        gok_waits = 0;
    gok_state = s;
}
