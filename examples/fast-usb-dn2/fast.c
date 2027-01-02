/* SPDX-License-Identifier: GPL-2.0-or-later */
/* fast-usb-dn2 0.1 (Digitone II OS 1.12): a sample's bytes as raw USB blocks instead of SysEx. PUT and END stay sample-store's
 * messages; between them the page may send the frames over a USB channel of its own (README.md has the whole way).
 *
 * This file joins the Multitone kit's two parts (xfer.c, mode.c) to sample-store: two messages of its SysEx protocol,
 *   44 (0x2C)  the USB mode    op 0 how it is, 1 to the fast one, 2 back       the kit's command 87
 *   45 (0x2D)  the blocks      op 0 how far they are, 1 start, 2 stop          the kit's command 101
 * with the kit's bodies after its u16 seq and command byte (github.com/w0ts/multitone, spec/fast-transfer.md, 2), and the 30 Hz tick.
 *
 * Who runs what: the messages are the MIDI task's; the tick is the UI task's, which makes the switch; the USB interrupt takes the
 * blocks in; the kit's own task (priority 4) checks their sums and hands them to sample-store's loader (priority 2). */
#include "../sample-store-dn2/fastusb.h"
#include "kit/usbxfer.h"

enum { C_USB = 44, C_BLOCKS = 45 };
enum { KIT_USB = 87, KIT_BLOCKS = 101 };
enum { S_OK = 0, S_BAD = 1, S_BUSY = 5 };                   /* store.c's */
#define BODY_MAX 9u                                         /* op and arguments, the longest: READ's */
#define USB_MODE (*(const volatile u32 *)0x4058f2a8u)       /* the OS's USB mode: 2 USB MIDI, which the fast one is a kind of */

/* the MIDI task. An answer without a body (sample-store's, for a message nobody knows) tells the page that there is no fast USB */
u32 fast_command(u32 cmd, const u8 *body, u32 n, u8 *answer, u32 *status)
{
    static u8 rq[3u + BODY_MAX];
    u32 i, len;
    u8 st = 0;
    if (cmd != C_USB && cmd != C_BLOCKS)
        return 0;
    if (n > BODY_MAX)
        n = 0;                                              /* the kit answers "bad arguments" */
    for (i = 0; i < n; i++)
        rq[3 + i] = body[i];
    rq[2] = cmd == C_USB ? KIT_USB : KIT_BLOCKS;
    len = cmd == C_USB ? ut_rx(rq, 3 + n, answer, 0, &st) : xf_rx(rq, 3 + n, answer, 0, &st);
    *status = st == 0 ? S_OK : st == 4 ? S_BUSY : S_BAD;
    return len;
}

/* the switch waits for this: one whose answer could not go out is no switch */
void fast_answered(u32 cmd)
{
    if (cmd == C_USB)
        ut_sent(KIT_USB);
}

/* ev_tick */
void fast_tick(void)
{
    /* USB MULTI/MIDI chosen by hand while the fast mode is on: usb-multi-dn2 saves its choice without the OS's setter, where the kit
     * would have seen it. Without this the lease's end would connect the USB once more, in the middle of a recording */
    if (xf_on && USB_MODE != 2u) {
        xf_on = 0;
        ut_hand();
    }
    ut_poll();
}
