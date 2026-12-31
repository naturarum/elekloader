| SPDX-License-Identifier: GPL-2.0-or-later
| wide-types (Digitone II OS 1.12): the hooks of types.c. ColdFire V4.
	.text
	.globl wt_card_read, wt_card_write, wt_lock, wt_unlock
	.set wt_card_read, 0x4012c87a       | (sector, bytes, buffer) -> d0 = 0 when done
	.set wt_card_write, 0x4012ca60
	.set wt_lock, 0x40001608            | (mutex)
	.set wt_unlock, 0x4000172a

| The OS's sound loader 0x400dd34e(live, stored), for every sound of a project, a kit, a preset or a message, hooked where it has read the
| stored machine (0x400dd412: move.b 0xf4(a3),d0; move.l d0,d1). a3 the stored sound; d2 is the bound that follows; a0, a1 are free.
	.globl wt_h_in
wt_h_in:
	move.b 0xf4(%a3),%d0
	bpl.s 1f                            | below 0x80: as it is
	move.l %a3,-(%sp)
	jsr wt_in
	addq.l #4,%sp
1:	move.l %d0,%d1
	jmp 0x400dd418

| The OS's sound saver 0x400dd80a(stored, live, flag), for all of the same, hooked right after it has stored the machine (0x400dd8b8: move.b
| 0xdf(a3),0xf5(a2)). a2 the stored sound; a0, a1, d0, d1 are free.
	.globl wt_h_out
wt_h_out:
	move.b 0xdf(%a3),0xf5(%a2)
	moveq #0,%d0
	move.b 0xf4(%a2),%d0
	subq.l #5,%d0
	moveq #1,%d1
	cmp.l %d0,%d1
	bcs.s 1f                            | neither 5 nor 6
	move.l %a2,-(%sp)
	jsr wt_out
	addq.l #4,%sp
1:	jmp 0x400dd8be

| 0x4012ef0c(fs, record, slot), which puts a preset's record on the +Drive: the OS's own saves, and what comes in by SysEx (0x400a2140, 0x400a220c,
| 0x400d52e4). Hooked where the record and the slot are known to be good (0x4012ef58: move.l (a2),a0; move.l d2,-(sp); move.l a2,-(sp)). d3 the
| record: byte 4 is 0 for a synth sound, which starts at 5. a0, a1, d0, d1 are free.
	.globl wt_h_rec
wt_h_rec:
	move.l %d3,%a0
	tst.b 4(%a0)
	bne.s 1f
	pea 5(%a0)
	jsr wt_undo
	addq.l #4,%sp
1:	move.l (%a2),%a0
	move.l %d2,-(%sp)
	move.l %a2,-(%sp)
	jmp 0x4012ef5e
