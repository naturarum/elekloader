/* SPDX-License-Identifier: GPL-2.0-or-later */
/* fast-usb-dn2 0.1 (Digitone II OS 1.12): the USB device with one fast channel. The code is the Multitone kit's (usbxfer.c, by
 * w0ts, used under its MIT option: kit/LICENSE.kit); this file only says what it asks of a firmware (usbxfer.h):
 * - its two blocks, its task's stack, its headers and its transfer descriptors lie in the place sample-store keeps for them;
 * - a transfer may start when PUT has opened a sample and no byte of it has come (smps_fast_open);
 * - a block goes to the loader, which writes it as it writes a WRITE (smps_fast_put);
 * - when one breaks off there is nothing to drop: the PUT stays open, as after a pulled cable today, and the page goes on with
 *   WRITE or gives up with ABORT;
 * - reading back (its READ) is not offered: every sector is refused, with 1, "outside the bounds" */
#include "../sample-store-dn2/fastusb.h"

#define MT_XF_BUF0 SMS_FAST
#define MT_XF_BUF1 (SMS_FAST + 0x10000u)
#define MT_XF_WORK (SMS_FAST + 0x20000u)
#define MT_XF_OPEN(bytes) smps_fast_open(bytes)
#define MT_XF_PUT(at, n, buf) smps_fast_put(at, n, buf)
#define MT_XF_DROP() ((void)0)
#define MT_XF_MAY(sector, n) ((void)(sector), (void)(n), 1u)
#include "kit/usbxfer.c"

/* xf_busy also says yes when the USB controller does not let go of the channel's buffers (xf_dead). They are nobody else's here, so
 * that is no reason to refuse a WRITE or an ABORT, which have buffers of their own: only blocks that are really coming are */
u32 fast_running(void)
{
    return xf_state == X_RUN || writing;
}

_Static_assert(MT_XF_WORK + STACK_BYTES + 128u + 64u * DTDS <= SMS_FAST + SMS_FAST_BYTES, "sample-store's place for it");
