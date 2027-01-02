/* SPDX-License-Identifier: GPL-2.0-or-later */
/* sample-store-dn2: the bytes of a sample that PUT has opened may also come as blocks of 64 KiB over USB, from fast-usb-dn2 (its README.md). Part of
 * store.c, which calls fast_piece and fast_message. A build that leaves fast-usb-dn2 out needs nothing else changed: its names are weak
 * imports here (mod.json), and without it both answer 0 and the store does what it did before.
 *
 * A block goes the way of a WRITE's piece: into put, to the loader, onto the +Drive, taken or not taken as a whole. PUT, END and ABORT, the sums and the
 * journal stay in charge. A transfer that breaks off leaves what a WRITE that never came leaves, an open PUT with have bytes, and the page goes on from
 * there with WRITE or gives up with ABORT. */
#include "fastusb.h"

extern const u8 core_zero[];                /* where elekloader sends a weak import that no mod provides */

/* whether fast-usb-dn2 is in the build. Through a register: the compiler takes a function and a table for two places and would drop the question */
static u32 fast_there(void)
{
    const void *p = (const void *)fast_command;
    __asm__("" : "+a"(p));
    return p != core_zero;
}

ENDS(SMS_FAST, SMS_FAST_BYTES, 0x47400000u);                /* in what the map above calls left free */

static u32 fast_sem[2];                     /* {count, waiter}: the loader is done with the block */
static const u8 * volatile fast_from;       /* where the piece the loader has lies, 0: in WBUF, it is a WRITE's */

static void reply(u32 cmd, u32 status, const u8 *body, u32 n);
static void reply_state(u32 cmd, u32 status, u32 num);

u32 smps_fast_open(u32 *bytes)
{
    if (!put.open || put.busy || put.finish || put.have)
        return 0;
    fw_sem_init(fast_sem, 0);               /* nobody waits: the last block is done, or put would be busy */
    *bytes = 2u * put_e.frames;
    return 1;
}

int smps_fast_put(u32 at, u32 n, const u8 *b)
{
    u32 s = irq_off(), all = 2u * put_e.frames, ok;
    ok = put.open && !put.busy && !put.finish && at == put.have && at < all && n && n <= all - at && (!(n & 511u) || n == all - at);
    if (ok && !at && put_e.kind == 2)       /* as put_write: no multi-sample could never be loaded */
        ok = n >= 96u && le32(b) == MSM_MAGIC && le32(b + 12) <= all;
    if (ok) {
        put.off = at;
        put.bytes = (n + 511u) & ~511u;
        fast_from = b;
        put.busy = 1;
    }
    irq_on(s);
    if (!ok)
        return -1;
    kick();
    fw_sem_take(fast_sem);
    return put.have == at + n ? 0 : -1;
}

u32 smps_fast_writing(void)
{
    return put.busy || put.finish;
}

/* the loader has a piece to write -> 1: it was a block, and is done. As put_piece; the sums are made here, not in the task that brings it, which would keep
   the OS's screen waiting for 64 KiB of them */
static u32 fast_piece(void)
{
    const u8 *b = fast_from;
    u32 all = 2u * put_e.frames, n = put.bytes > all - put.off ? all - put.off : put.bytes, i, sum = 0;
    int32_t r = 0;
    if (!b)
        return 0;
    if (dirty()) {
        r = commit();
        save_failed = r != 0;
    }
    if (r == 0) {
        for (i = 0; i < n; i += 2)
            sum += b[i] | (u32)b[i + 1] << 8;
        put.pcrc = crc_run(put.crc, b, n);
        put.padl = adler(put.adl, b, n);
        r = cardw(DATA5 + UNIT * put.unit + (put.off >> 9), put.bytes, b);
    }
    if (r == 0) {
        put.sum += sum;
        put.crc = put.pcrc;
        put.adl = put.padl;
        put.have = put.off + n;
        card_res = 0;
    }
    fast_from = 0;
    put.busy = 0;                           /* not taken on an error: the page goes on with WRITE */
    fw_sem_give(fast_sem);
    return 1;
}

/* the MIDI task: a message, before the store looks at it -> 1: answered */
static u32 fast_message(u32 cmd, const u8 *body, u32 n)
{
    static u8 b[40];
    const volatile u32 *at = (const volatile u32 *)0x4058f228u;     /* USB_AT: where the writer is in its ring */
    u32 len, was, status = S_OK;
    if (!fast_there())
        return 0;
    if ((cmd == C_WRITE || cmd == C_ABORT) && fast_running()) {
        reply_state(cmd, S_BUSY, 0xffffffffu);      /* blocks are coming: their STOP first */
        return 1;
    }
    len = fast_command(cmd, body, n, b, &status);
    if (!len)
        return 0;
    was = *at;
    reply(cmd, status, b, len);
    if (*at != was)                         /* reply drops an answer nobody would read */
        fast_answered(cmd);
    return 1;
}
