| SPDX-License-Identifier: GPL-2.0-or-later
| multitone-dn2 (Digitone II OS 1.12). ColdFire V4.
| The SysEx router 0x4012194e(message, length, source), on the MIDI task, at its entry (8 bytes: lea -16(sp),sp;
| movem.l d2-d3/a2-a3,(sp)): mt_rx sees the message first, then the stock routing goes on as if nothing were there.
| (sample-store owns the site inside the router, 0x4012197a: both mods stay as they are.)
	.text
	.globl mt_h_sysex
mt_h_sysex:
	move.l 12(%sp),-(%sp)           | source
	move.l 12(%sp),-(%sp)           | length
	move.l 12(%sp),-(%sp)           | message
	jsr mt_rx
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
