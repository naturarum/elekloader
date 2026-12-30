| SPDX-License-Identifier: GPL-2.0-or-later
| guest-ok: Elektron's two routines for the +Drive (OS 1.12): (sector, bytes, buffer) -> d0 = 0 when done
	.globl gok_read, gok_write
	.set gok_read, 0x4012c87a
	.set gok_write, 0x4012ca60
