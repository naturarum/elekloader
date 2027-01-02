/* SPDX-License-Identifier: GPL-2.0-or-later */
/* what fast-usb-dn2 and sample-store-dn2 are to each other (that mod's README.md) */
#ifndef SMS_FASTUSB_H
#define SMS_FASTUSB_H
#include "store.h"

/* the store's, in fastusb.c */
#define SMS_FAST 0x47120000u                                /* a place in the store's region: two blocks of 64 KiB, then 0x2080 bytes, on whole pages */
#define SMS_FAST_BYTES 0x23000u
u32 smps_fast_open(u32 *bytes);                             /* the MIDI task: a sample is open and nothing of it has come -> 1, and its bytes */
int smps_fast_put(u32 at, u32 n, const u8 *b);              /* its next n bytes, zeros after them to a whole sector -> 0 they are on the +Drive. It waits */
u32 smps_fast_writing(void);                                /* a piece, or END's work, is with the loader */

/* fast-usb-dn2's. A build may leave that mod out: fastusb.c looks */
u32 fast_command(u32 cmd, const u8 *body, u32 n, u8 *answer, u32 *status);  /* -> the answer's bytes, 0: not a message of its */
void fast_answered(u32 cmd);                                /* that answer went out */
u32 fast_running(void);                                     /* blocks are coming */
#endif
