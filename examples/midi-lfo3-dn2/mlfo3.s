| SPDX-License-Identifier: GPL-2.0-or-later
| MIDI-track LFO3 (OS 1.12). vitel2's midi-lfo3 1.0 (digitone2-mods, Vijay), ported to dn2-cfw's core-dn2 0.2.
	.text
ids:	.long 0x23, 0x24, 0x26            | MIDI LFO views: LFO1, LFO2, new id 38
	.long 0                           | pad

| dn2-cfw port (2026-12): the page record of view 38 goes to core-dn2 0.2's table core_pagerecs (mod.json), as
| comp-ui-dn2's pages do, instead of a hook in the page routine (0x400c25e4), which core 0.2 owns from its entry
| (so a hook inside it never runs). The two names are COW std::strings of our own with refcount -1 (unshareable:
| the OS copies the text and never frees it), the text of the stock records it copied: "LFO3" (view 6's short
| name) and "LFO" (view 0x24's long name).
	.balign 4
s_short: .long 4, 4, -1
	.ascii "LFO3\0"
	.balign 4
s_long:	.long 3, 3, -1
	.ascii "LFO\0"
	.balign 4
| the record of view 38: +0 name, +4 title, then the eight rows A..H and LEVEL (44 bytes)
rec:	.long s_short + 12, s_long + 12
	.long 95, 104, 97, 98, 99, 101, 102, 103, 0

| --- MidiParameterSet value-validity: add the LFO3 DEST branch (record flag bit 16, mask 0x600),
| hooked at 0x40039d86 (12 bytes: push d2; jsr (a3); addq #4; btst #17; beq.s)
valid:
	move.l %d2,-(%sp)
	jsr (%a3)
	addq.l #4,%sp
	btst #17,%d0
	bne.s 2f
	move.l %d2,-(%sp)
	jsr (%a3)
	addq.l #4,%sp
	btst #16,%d0
	beq.s 3f
	asr.l #8,%d3
	movea.l (%a2),%a0
	move.l %d3,-(%sp)
	move.l %a2,-(%sp)
	movea.l 80(%a0),%a0
	jsr (%a0)
	pea 0x600
	move.l %d0,-12(%fp)
	jmp 0x40039da8
2:	jmp 0x40039d92
3:	jmp 0x40039de4

| --- MidiParameterSet value stepper (vtable +0x20, 0x40039eb8): pick the LFO3 DEST mask too,
| hooked at 0x40039f00 (12 bytes: movew #0xe00,d0; btst #17,d2; bnes; clrl d0)
step:
	move.w #0xe00,%d0
	btst #17,%d2
	bne.s 4f
	move.w #0x600,%d0
	btst #16,%d2
	bne.s 4f
	clr.l %d0
4:	jmp 0x40039f0c

| exported names for the sites (mod.json)
	.globl ml3_ids
	.set ml3_ids, ids
	.globl ml3_rec
	.set ml3_rec, rec
	.globl ml3_valid
	.set ml3_valid, valid
	.globl ml3_step
	.set ml3_step, step
