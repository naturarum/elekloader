/* SPDX-License-Identifier: GPL-2.0-or-later */
/* fast-usb-dn2 0.1 (Digitone II OS 1.12): there and back again, the switch between the USB CONFIG in use and the device with the
 * fast channel. The code is the Multitone kit's (usbtmp.c, by w0ts, used under its MIT option: kit/LICENSE.kit). It
 * refuses a switch by itself while USB audio or Overbridge streams, on a full-speed port, and inside a SysEx message; this
 * file adds what only Digiwerk knows */
#include "../sample-store-dn2/fastusb.h"
#include "kit/usbxfer.h"

/* no switch while blocks come, or while the loader writes the last piece or END's entry: the page waits for that answer */
#define UT_BUSY() (xf_busy() || smps_fast_writing() ? (u32)R_LINK : (u32)R_NONE)
/* a page that went away in the middle of a sample leaves its PUT open, as it does today; the next page sends ABORT */
#define UT_HOST_GONE() ((void)0)
#include "kit/usbtmp.c"
