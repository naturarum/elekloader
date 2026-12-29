| SPDX-License-Identifier: GPL-2.0-or-later
| sample-store-dn2 1.2 (Digitone II OS 1.12): the hooks of store.c. ColdFire V4.
| The stock routines, by the names upstream elekloader's core-dn2 0.5 gives them (its mod.json:
| CARD_READ, CARD_WRITE); the SysEx hook is its sysex.s with one handler.
	.text
	.globl fw_card_read, fw_card_write
| 1.0: the USB MIDI output's own lock, and its packet writer (store.c, usb_send)
	.globl fw_usb_lock, fw_usb_unlock, fw_usb_put
	.set fw_usb_lock, 0x40004668        | (): the output's mutex 0x4664bde4, not counted
	.set fw_usb_unlock, 0x40004678
	.set fw_usb_put, 0x40004734         | (length, bytes): packets into the output's ring; keeps the SysEx state
	.set fw_card_read, 0x4012c87a
	.set fw_card_write, 0x4012ca60
| 1.1: "write into a project's file" (fs, buffer, slot, sector in the file, bytes) -> 0, 3 write-protected; it keeps its
| lock for the write
	.globl fw_fs_write, fw_lock, fw_unlock
	.set fw_lock, 0x40001608            | (mutex): counted for the task that has it; the file system's is at fs + 0x1e030
	.set fw_unlock, 0x4000172a
	.set fw_fs_write, 0x4012ee4c
| 0.6: the kernel's task and semaphore calls (dn2-cfw notes/SMP8 5; arguments on the stack, C convention)
	.globl fw_task_create, fw_task_resume, fw_sem_init, fw_sem_take, fw_sem_give
	.set fw_task_create, 0x400012c8     | (tcb, entry, prio, stack, size): prepares only
	.set fw_task_resume, 0x40001314     | (tcb): ready from the next switch
	.set fw_sem_init, 0x40001398        | (sem, count): {count, waiter}, one waiter
	.set fw_sem_take, 0x400013a6        | (sem): counting, blocks, no timeout
	.set fw_sem_give, 0x4000148c        | (sem): counting, safe from an interrupt
	.globl smps_h_frame, smps_h_sysex, smps_h_card

| The DSPI2 driver FUN_400cf922(tx_len, tx_buf, rx_len, rx_buf), which the frame interrupt calls for every frame to
| the DSP (through comp-link's tail writer, when that mod is linked, which jumps here when it is done), hooked at its
| entry (8 bytes: lea -12(sp),sp; movem.l d2/a2-a3,(sp)). d0, d1, a0 and a1 are free there (a C call).
smps_h_frame:
	move.l 8(%sp),-(%sp)            | tx_buf
	move.l 8(%sp),-(%sp)            | tx_len (4(sp) before the push above)
	jsr smps_frame
	addq.l #8,%sp
	lea -12(%sp),%sp
	movem.l %d2/%a2-%a3,(%sp)
	jmp 0x400cf92a

| The SysEx router, on the MIDI task, hooked at 0x4012197a (lea 0x40207f9e,a3): a1 the message, d1 its length, d2
| where it came from (2, 4 USB; 8, 16 DIN). Stock routing goes on.
smps_h_sysex:
	lea -32(%sp),%sp
	movem.l %d0-%d3/%a0-%a3,(%sp)
	move.l %d2,-(%sp)
	move.l %d1,-(%sp)
	move.l %a1,-(%sp)
	jsr smps_sysex
	lea 12(%sp),%sp
	movem.l (%sp),%d0-%d3/%a0-%a3
	lea 32(%sp),%sp
	lea 0x40207f9e,%a3
	rts

| The init task stores the card bring-up's status (0x400cf0f2: move.l d0,0x4243989c): 0 the card is up
smps_h_card:
	move.l %d0,0x4243989c
	lea -16(%sp),%sp
	movem.l %d0-%d1/%a0-%a1,(%sp)
	move.l %d0,-(%sp)
	jsr smps_card_ready
	addq.l #4,%sp
	movem.l (%sp),%d0-%d1/%a0-%a1
	lea 16(%sp),%sp
	rts

| --- 1.1 (dn2-cfw notes/SMP16 4 and 5): projects, presets and kits. Each site was a call; ours makes it and then ours, or
| the other way round, with the caller's arguments where they were. d0 is what the OS's routine returned.
	.globl smps_h_pack, smps_h_unpack, smps_h_unpack2, smps_h_new
	.globl smps_h_preset_w, smps_h_preset_r, smps_h_kit_w, smps_h_kit_r
	.globl smps_h_track, smps_h_pool, smps_h_kit, smps_h_kits

| 0x4004023e: jsr 0x400e15f8(stored, live, 0, -1, progress): the project packed, before it is written
smps_h_pack:
	move.l 20(%sp),-(%sp)
	move.l 20(%sp),-(%sp)
	move.l 20(%sp),-(%sp)
	move.l 20(%sp),-(%sp)
	move.l 20(%sp),-(%sp)
	jsr 0x400e15f8
	lea 20(%sp),%sp
	tst.b %d0
	beq.s 1f
	move.l %d0,-(%sp)
	move.l 8(%sp),-(%sp)            | the stored project
	jsr smps_project_packed
	addq.l #4,%sp
	move.l (%sp)+,%d0
1:	rts

| 0x400f6c98: jsr 0x400e18e6(live, stored, progress): a project unpacked from the +Drive's image: it is the active one
smps_h_unpack:
	move.l 12(%sp),-(%sp)
	move.l 12(%sp),-(%sp)
	move.l 12(%sp),-(%sp)
	jsr 0x400e18e6
	bra.s 2f
| 0x40040478: jsr 0x400e2be6(live, stored, 0): the same for one that came over USB (upgraded when it is an older one's)
smps_h_unpack2:
	move.l 12(%sp),-(%sp)
	move.l 12(%sp),-(%sp)
	move.l 12(%sp),-(%sp)
	jsr 0x400e2be6
2:	lea 12(%sp),%sp
	tst.b %d0
	beq.s 1f
	move.l %d0,-(%sp)
	move.l 12(%sp),-(%sp)           | the stored project
	jsr smps_project_unpacked
	addq.l #4,%sp
	move.l (%sp)+,%d0
1:	rts

| 0x40042968: jsr 0x400e7aa4(live): a new project
smps_h_new:
	move.l 4(%sp),-(%sp)
	jsr 0x400e7aa4
	addq.l #4,%sp
	move.l %d0,-(%sp)
	jsr smps_project_new
	move.l (%sp)+,%d0
	rts

| The next four sites are 8 bytes: jsr (pc) and the caller's lea 12(sp),sp, so the three arguments go here.
| 0x40130180: 0x4012ef0c(fs, record, slot), a synth sound saved as a preset
smps_h_preset_w:
	move.l 8(%sp),-(%sp)
	jsr smps_preset_write
	addq.l #4,%sp
	move.l #0x4012ef0c,%d0
	bra.s 3f
| 0x401316b6: 0x40130ff2(fs, stored kit, slot), a kit saved
smps_h_kit_w:
	move.l 8(%sp),-(%sp)
	jsr smps_kit_write
	addq.l #4,%sp
	move.l #0x40130ff2,%d0
3:	movea.l %d0,%a0
	move.l 12(%sp),-(%sp)
	move.l 12(%sp),-(%sp)
	move.l 12(%sp),-(%sp)
	jsr (%a0)
	lea 12(%sp),%sp
	bra.s 4f
| 0x4012f4b4: 0x4012e194(fs, record, slot), a preset read
smps_h_preset_r:
	move.l 12(%sp),-(%sp)
	move.l 12(%sp),-(%sp)
	move.l 12(%sp),-(%sp)
	jsr 0x4012e194
	lea 12(%sp),%sp
	tst.b %d0
	beq.s 4f
	move.l %d0,-(%sp)
	move.l 12(%sp),-(%sp)
	jsr smps_preset_read
	addq.l #4,%sp
	move.l (%sp)+,%d0
	bra.s 4f
| 0x40131590: 0x40130be2(fs, stored kit, slot), a kit read
smps_h_kit_r:
	move.l 12(%sp),-(%sp)
	move.l 12(%sp),-(%sp)
	move.l 12(%sp),-(%sp)
	jsr 0x40130be2
	lea 12(%sp),%sp
	tst.b %d0
	beq.s 4f
	move.l %d0,-(%sp)
	move.l 12(%sp),-(%sp)
	jsr smps_kit_read
	addq.l #4,%sp
	move.l (%sp)+,%d0
| back to the caller with its three arguments gone
4:	movea.l (%sp),%a0
	lea 16(%sp),%sp
	jmp (%a0)

| KitActive's "a sound onto a track", 0x40031ba4(kit, sound, track), at its entry (link fp,#-48; movem.l d2-d7/a2-a5,(sp))
smps_h_track:
	move.l 8(%sp),-(%sp)
	jsr smps_sound_in
	addq.l #4,%sp
	link.w %fp,#-48
	movem.l %d2-%d7/%a2-%a5,(%sp)
	jmp 0x40031bac
| SoundPool's "a sound into the pool", 0x4004ddf0(pool, sound, place), at its entry (lea -24(sp),sp; movem.l d2-d3/a2-a5,(sp))
smps_h_pool:
	move.l 8(%sp),-(%sp)
	jsr smps_sound_in
	addq.l #4,%sp
	lea -24(%sp),%sp
	movem.l %d2-%d3/%a2-%a5,(%sp)
	jmp 0x4004ddf8
| KitActive's "a kit into the pattern", 0x40031cd6(kit, new), at its entry (move.l a2,-(sp); move.l d2,-(sp); movea.l 12(sp),a2)
smps_h_kit:
	move.l 8(%sp),-(%sp)
	jsr smps_kit_in
	addq.l #4,%sp
	move.l %a2,-(%sp)
	move.l %d2,-(%sp)
	movea.l 12(%sp),%a2
	jmp 0x40031cde
| the kit manager's "a kit into every pattern", 0x4008474c(job), at its entry (link fp,#-48; movea.l 8(fp),a0); the job's
| fourth word is the kit
smps_h_kits:
	movea.l 4(%sp),%a0
	movea.l (%a0),%a0
	move.l 12(%a0),-(%sp)
	jsr smps_kit_in
	addq.l #4,%sp
	link.w %fp,#-48
	movea.l 8(%fp),%a0
	jmp 0x40084754
