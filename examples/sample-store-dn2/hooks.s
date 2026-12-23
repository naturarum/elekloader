| SPDX-License-Identifier: GPL-2.0-or-later
| sample-store-dn2 0.1 (Digitone II OS 1.12): the three hooks of store.c. ColdFire V4.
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
