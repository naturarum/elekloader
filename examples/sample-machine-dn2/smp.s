| SPDX-License-Identifier: GPL-2.0-or-later
| sample-machine-dn2 1.3 (dn2-cfw notes/MSM1-multi-sample-study.md section 11): a second machine, MULTI, machine type 6: the
| multi-sample machine. It is hosted by WaveTone as SAMPLER is, has its own SYN page (page.c) and its own rows (0x15d on), and
| goes through every hook below beside SAMPLER. What it brought is marked MSM.
|
| 1.0 (dn2-cfw notes/SMP1-sample-machine-plan.md, step 3, and notes/SMP6): SAMPLER, machine type 5,
| in MACHINE SEL on OS 1.12. The DSP plays type 5 with dn2-cfw's own voice (SM1B and later; 0.2's knobs are the
| engine's of SM4A); with a stock DSP it plays FM Tone.
|
| On the main processor SAMPLER is hosted by WaveTone. The sound's type byte (sound + 0xde) holds 5, so it is saved
| and loaded by the stock code and sent to the DSP as it is; every stock routine that asks what a machine is made
| of is answered for WaveTone (1): its permissions, and the parameters of every slot SAMPLER does not own. 0.2: the
| SYN page is SAMPLER's own (page.c: one page, seven knobs after the Digitakt II's Oneshot page, on rows of their
| own through param-grow): the descriptor, the page count, the page and the slot-to-row routine answer for SAMPLER
| itself.
|
| The sites, and the scheme of answering the type reader's callers with a host type except the ones that need the
| machine's identity, follow upstream elekloader's machines-dn2 0.5 (GPL-2.0-or-later), cut down to this one
| machine. The identity callers (RC0..RC8) are its list.
	.text
	.globl smp_list, smp_list_end, smp_group, smp_name, smp_label, smp_hint, smp_permit
	.globl smp_desc, smp_pagecount, smp_page, smp_param, smp_reader, smp_real_reader, smp_owner
	.globl smp_body, smp_tick, smp_enc_thunk, smp_rowtype

	.set SAMPLER, 5
	.set MULTI, 6                   | MSM
	.set HOST, 1                    | WaveTone

| MACHINE SEL's list (stock {0, 2, 1, 3, 4} at 0x401de168, copied into a vector at 0x4004d8e0..): SAMPLER and MULTI
| before MIDI
	.balign 4
smp_list:
	.long 0, 2, 1, 3, SAMPLER, MULTI, 4
smp_list_end:
s_name:	.asciz "Sampler"
s_label: .asciz "SMP"
m_name:	.asciz "Multi"
m_label: .asciz "MLT"
	.balign 2

| the list's group (0x40059274: 1 the synths, 2 MIDI), hooked at 0x4005927a (moveq #3,d1; cmp.l d0,d1; bge.s): d0 the
| type. SAMPLER is a synth
smp_group:
	cmpi.l #SAMPLER,%d0
	beq.s 3f
	cmpi.l #MULTI,%d0
	bne.s 1f
3:	moveq #1,%d0
	rts
1:	moveq #3,%d1
	cmp.l %d0,%d1
	bge.s 2f
	jmp 0x40059280
2:	jmp 0x4005928a

| the three name accessors (0x400dc496 long, 0x400dc4bc short, 0x400dc4e2 the third column; each moveq #4,d1;
| move.l 4(sp),d0, then a bound of 4 and 12-byte rows at 0x401f7c04, the third pointer 0 in every stock row)
smp_name:
	moveq #SAMPLER,%d1
	cmp.l 4(%sp),%d1
	bne.s 2f
	move.l #s_name,%d0
	rts
2:	moveq #MULTI,%d1
	cmp.l 4(%sp),%d1
	bne.s 1f
	move.l #m_name,%d0
	rts
1:	moveq #4,%d1
	move.l 4(%sp),%d0
	jmp 0x400dc49c
smp_label:
	moveq #SAMPLER,%d1
	cmp.l 4(%sp),%d1
	bne.s 2f
	move.l #s_label,%d0
	rts
2:	moveq #MULTI,%d1
	cmp.l 4(%sp),%d1
	bne.s 1f
	move.l #m_label,%d0
	rts
1:	moveq #4,%d1
	move.l 4(%sp),%d0
	jmp 0x400dc4c2
smp_hint:
	moveq #SAMPLER,%d1
	cmp.l 4(%sp),%d1
	beq.s 2f
	moveq #MULTI,%d1
	cmp.l 4(%sp),%d1
	bne.s 1f
2:	clr.l %d0
	rts
1:	moveq #4,%d1
	move.l 4(%sp),%d0
	jmp 0x400dc4e8

| The routines below take a machine type as an argument and are bounded at 4. Each hook sets the routine's own
| argument slot from SAMPLER to WaveTone, runs the instructions it replaced and goes on.

| may this type go on this track (0x400dc2fe(type, track): move.l d2,-(sp); moveq #4,d2; move.l 8(sp),d0)
smp_permit:
	moveq #SAMPLER,%d0
	cmp.l 4(%sp),%d0
	beq.s 2f
	moveq #MULTI,%d0
	cmp.l 4(%sp),%d0
	bne.s 1f
2:	moveq #HOST,%d0
	move.l %d0,4(%sp)
1:	move.l %d2,-(%sp)
	moveq #4,%d2
	move.l 8(%sp),%d0
	jmp 0x400dc306

| the type's descriptor (0x400c25f2(type): moveq #4,d1; move.l 4(sp),d0; 44-byte records at 0x42433b24): 0.2: SAMPLER's
| own (page.c)
smp_desc:
	moveq #SAMPLER,%d1
	cmp.l 4(%sp),%d1
	bne.s 2f
	move.l #smp_typedesc,%d0
	rts
2:	moveq #MULTI,%d1
	cmp.l 4(%sp),%d1
	bne.s 1f
	move.l #msm_typedesc,%d0
	rts
1:	moveq #4,%d1
	move.l 4(%sp),%d0
	jmp 0x400c25f8

| its number of SYN pages (0x400c2636(type): the same six bytes): 0.4: one
smp_pagecount:
	moveq #SAMPLER,%d1
	cmp.l 4(%sp),%d1
	beq.s 2f
	moveq #MULTI,%d1
	cmp.l 4(%sp),%d1
	bne.s 1f
2:	moveq #1,%d0
	rts
1:	moveq #4,%d1
	move.l 4(%sp),%d0
	jmp 0x400c263c

| one of its SYN pages (0x400c2652(type, page), hooked at 0x400c2656 after its push of d2: move.l 8(sp),d1;
| move.l 12(sp),d0): 0.4: SAMPLER's page, and for any other index the record stock answers out of range
| (0x42433bd4, as upstream's machines-dn2 does); the routine's own way out (d2 back, rts)
smp_page:
	moveq #SAMPLER,%d1
	cmp.l 8(%sp),%d1
	bne.s 3f
	move.l #smp_pagedesc,%d0
	bra.s 4f
3:	moveq #MULTI,%d1
	cmp.l 8(%sp),%d1
	bne.s 1f
	move.l #msm_pagedesc,%d0
4:	tst.l 12(%sp)
	beq.s 2f
	move.l #0x42433bd4,%d0
2:	move.l (%sp)+,%d2
	rts
1:	move.l 8(%sp),%d1
	move.l 12(%sp),%d0
	jmp 0x400c265e

| a sound slot's parameter (param_set_slot_to_id(slot, type, filter), 0x400dc18e), hooked at 0x400dc196 after its
| first eight bytes (move.l d2,-(sp); moveq #100,d1; movea.l 8(sp),a0), which vitel2's POOL takes and hands back
| here: move.l 12(sp),d0; movea.l 16(sp),a1. d1 and a0 are live; d0 is loaded next
smp_param:
	lea smp_slotrow,%a1
	moveq #SAMPLER,%d0
	cmp.l 12(%sp),%d0
	beq.s 6f
	lea msm_slotrow,%a1             | MSM: the same for a MULTI sound, with its own rows
	moveq #MULTI,%d0
	cmp.l 12(%sp),%d0
	bne.s 5f
6:
	| 0.2: a SYN slot (25..64) of a SAMPLER sound: SAMPLER's own row (page.c's smp_slotrow, slots 25..32), or none; the
	| routine's own way out (d2 back, rts), as upstream elekloader's machines-dn2 leaves it. Any other slot: WaveTone's
	move.l %a0,%d0
	subi.l #25,%d0
	cmpi.l #39,%d0
	bhi.s 3f
	cmpi.l #7,%d0
	bhi.s 2f
	mvz.b (%a1,%d0.l),%d0
	tst.l %d0
	beq.s 4f
	addi.l #0x100,%d0
4:	move.l (%sp)+,%d2
	rts
2:	moveq #0,%d0
	move.l (%sp)+,%d2
	rts
3:	moveq #HOST,%d0
	move.l %d0,12(%sp)
	bra.s 1f
	| 1.0: WaveTone's own slots 25 to 32. The OS builds its table (type, slot) -> row at power-on from every row
	| (0x400dc634); SAMPLER's rows stand under WaveTone, come later, and take WaveTone's places there. That table
	| gives a machine its starting values, the DEST lists and the randomiser their rows: so WaveTone's are named here
5:	moveq #HOST,%d0
	cmp.l 12(%sp),%d0
	bne.s 1f
	move.l %a0,%d0
	subi.l #25,%d0
	cmpi.l #7,%d0
	bhi.s 1f
	lea smp_waverow(%pc),%a1
	mvz.b (%a1,%d0.l),%d0
	move.l (%sp)+,%d2
	rts
1:	move.l 12(%sp),%d0
	movea.l 16(%sp),%a1
	jmp 0x400dc19e
smp_waverow:                            | stock 1.12: TUN1 WAV1 TBL1 OFS1 PD1 LEV1 TUN2 WAV2
	.byte 0xee, 0xef, 0xf7, 0xf6, 0xf0, 0xf1, 0xf2, 0xf3
	.balign 2

| The sound's type reader (0x4004b7f2(track object) -> sound + 0xde, or -1), hooked at its load, 0x4004b816 (mvs.b
| 0xde(a0),d0; bra.s to the epilogue 0x4004b81e). 0.1 answered WaveTone to every caller but the ones that need the
| machine itself (machines-dn2's RC0..RC8), so that the SYN page code showed WaveTone's pages. 0.2: every caller gets
| the machine itself, as upstream's machines-dn2 answers for a synth with pages of its own: the page code then asks
| the descriptor, page-count, page and slot routines for type 5, which the hooks above answer, and the routines that
| know only the stock types (permission, the parameter owner below) still map 5 to WaveTone in their own argument
smp_reader:
	mvs.b 0xde(%a0),%d0
	jmp 0x4004b81e

| the reader for the callers that go through the thunk at 0x40031394 (jmp 0x4004b7f2): the machine itself
smp_real_reader:
	move.l 4(%sp),-(%sp)
	jsr 0x4004b7f2
smp_real_return:
	addq.l #4,%sp
	rts

| a reader of the type byte on its own (0x40036c24: mvs.b 0xde(a0),d3; move.l d2,-(sp)), which goes on to look the
| type's parameters up: WaveTone's. It asks whether the sound has the row in d2 (SoundParameterSet::vslot21).
| 1.0: SAMPLER's own rows, which stand under WaveTone, are no other sound's
smp_owner:
	mvs.b 0xde(%a0),%d3
	move.l %d2,%d0
	subi.l #0x156,%d0               | 0..6: SAMPLER's rows; 7..11: MULTI's (0x15d to 0x161)
	cmpi.l #SAMPLER,%d3
	bne.s 1f
	moveq #HOST,%d3
	subq.l #7,%d0                   | MSM: a SAMPLER sound has none of MULTI's rows
	cmpi.l #4,%d0
	bls.s 4f
	bra.s 2f
1:	cmpi.l #MULTI,%d3               | MSM: and a MULTI sound none of SAMPLER's
	bne.s 3f
	moveq #HOST,%d3
	cmpi.l #6,%d0
	bls.s 4f
	bra.s 2f
3:	cmpi.l #11,%d0                  | any other sound: neither machine's (6 in 1.0: SAMPLER's seven)
	bhi.s 2f
4:	moveq #-1,%d3
2:	move.l %d2,-(%sp)
	jmp 0x40036c2a

| 1.0: a row's machine type, for the loop that collects a machine's rows (0x400394be: Reload Page on a track whose saved
| sound has another machine): SAMPLER for its own rows, else stock's 0x400dc37c(row)
smp_rowtype:
	move.l 4(%sp),%d0
	subi.l #0x156,%d0
	cmpi.l #6,%d0
	bhi.s 2f
	moveq #SAMPLER,%d0
	rts
2:	cmpi.l #11,%d0                  | MSM: 0x15d to 0x161 are MULTI's
	bhi.s 1f
	moveq #MULTI,%d0
	rts
1:	jmp 0x400dc37c

| 0.4: the SYN view's draw, MultiSourcePageView::vslot04 0x40018118(view, bmp), hooked at 0x4001817c (clr.b d1;
| move.b d1,0x1c0(a2), six bytes no branch lands in): d0 the shown sound's machine type, a2 the view, d2 the frame's
| Bitmap; sp at the routine's frame base. For SAMPLER our own body, then the routine's exit 0x400182c6; for anything
| else stock's switch from 0x40018182, d0 as it was
smp_body:
	clr.b %d1
	move.b %d1,0x1c0(%a2)
	moveq #SAMPLER,%d1
	cmp.l %d0,%d1
	beq.s 1f
	moveq #MULTI,%d1                | MSM
	cmp.l %d0,%d1
	beq.s 2f
	clr.b smp_showing
	jmp 0x40018182
1:	move.l %d2,-(%sp)
	move.l %a2,-(%sp)
	jsr smp_draw
	addq.l #8,%sp
	jmp 0x400182c6
2:	move.l %d2,-(%sp)
	move.l %a2,-(%sp)
	jsr msm_draw
	addq.l #8,%sp
	jmp 0x400182c6

| the SYN view's tick (its vtable's slot 11, 0x401d4ddc -> 0x40016130): ours first (page.c: a redraw while the
| library loads and SAMPLER's page shows), then stock's with the stack as it came
smp_tick:
	move.l 4(%sp),-(%sp)
	jsr smp_pre_tick
	addq.l #4,%sp
	jmp 0x40016130

| 0.5: knob turns reach the SYN view through its second base (the one at view + 4), whose vtable entry 0x401d4eb0 is a
| thunk (0x4001730e: subq.l #4,4(sp); bra 0x4001704e). The same for ours (page.c)
smp_enc_thunk:
	subq.l #4,4(%sp)
	jmp smp_enc
