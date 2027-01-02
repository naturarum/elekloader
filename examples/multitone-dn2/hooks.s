| SPDX-License-Identifier: GPL-2.0-or-later
| multitone-dn2 (Digitone II OS 1.12). ColdFire V4.
| The SysEx router 0x4012194e(message, length, source), on the MIDI task, at its entry (8 bytes: lea -16(sp),sp;
| movem.l d2-d3/a2-a3,(sp)): mt_rx sees the message first (by way of allow.c's mt_ask), then the stock routing goes on as if nothing were there.
| (sample-store owns the site inside the router, 0x4012197a: both mods stay as they are.)
	.text
	.globl mt_h_sysex
mt_h_sysex:
	move.l 12(%sp),-(%sp)           | source
	move.l 12(%sp),-(%sp)           | length
	move.l 12(%sp),-(%sp)           | message
	jsr mt_ask
	lea 12(%sp),%sp
	lea -16(%sp),%sp
	movem.l %d2-%d3/%a2-%a3,(%sp)
	jmp 0x40121956

| mt_sp_cmd (SIDECAR, entry 11 of the services in Multitone's own memory): the kit's svstub.S forwarder, the only one this needs
	.globl mt_sp_cmd
mt_sp_cmd:
	pea 11
	jsr mt_sv
	addq.l #4,%sp
	tst.l %d0
	beq.s 1f
	movea.l %d0,%a0
	movea.l 24+8*11(%a0),%a0        | the entry's fn
	jmp (%a0)
1:	rts

| Another firmware's project (project.c). The working project at power-on: 0x400cf0f8, right after the card is up (sample-store's
| site) and before the OS tests the start-up menu's flags and reads the project (0x400cf102). The replay sets the flags.
	.globl mt_h_boot
mt_h_boot:
	jsr mt_boot
	moveq #64,%d0
	and.l 0x40287a60,%d0
	rts

| the OS's project switches, counted when they have succeeded: 0x40042ed2 a LOAD, 0x40042af0 a NEW (d0 is dead after both)
	.globl mt_h_loaded
mt_h_loaded:
	move.l %d5,-(%sp)
	move.l %d3,-(%sp)
	jsr 0x4003eb62
	addq.l #1,mt_pj_switches
	jmp 0x40042eda
	.globl mt_h_new
mt_h_new:
	move.l 12(%fp),(%sp)
	move.l %a2,-(%sp)
	jsr 0x4003eb62
	addq.l #1,mt_pj_switches
	jmp 0x40042afa
