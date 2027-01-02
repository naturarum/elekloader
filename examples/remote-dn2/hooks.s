| SPDX-License-Identifier: MIT
| Copyright (c) 2026 w0ts
| remote-dn2 (Digitone II OS 1.12). ColdFire V4.
        .section .run, "ax"

| The OS's list of what handles a system message (0x40207fa4, F0 first) points here for F0: (message, length, source), on the
| MIDI task. rm_rx looks at it, then the OS's SysEx router goes on at its own first instruction as if nothing were there. So
| the router itself, and every mod's place in it (0x4012194e, 0x4012197a), stays as it is.
        .globl  rm_sysex
rm_sysex:
        move.l  12(%sp), -(%sp)         | source
        move.l  12(%sp), -(%sp)         | length
        move.l  12(%sp), -(%sp)         | message
        jsr     rm_rx
        lea     12(%sp), %sp
        jmp     0x4012194e

| The OS's knob step 0x4011364e, whose first two instructions are a jmp to rm_knob now: those two, and on
        .globl  rm_knob_os
rm_knob_os:
        lea     -48(%sp), %sp
        movem.l %d2-%d7/%a2-%a6, (%sp)
        jmp     0x40113656

| The OS's sender of eight bytes to the panel, 0x40131f04, and its frame to the panel, 0x40131fd2. The same
        .globl  rm_glass_os
rm_glass_os:
        lea     -16(%sp), %sp
        movem.l %d2-%d4/%a2, (%sp)
        jmp     0x40131f0c
        .globl  rm_present_os
rm_present_os:
        lea     -40(%sp), %sp
        movem.l %d2-%d6/%a2-%a4, (%sp)
        jmp     0x40131fda

| The USB CONFIG menu's builder 0x40104f42 at 0x40105226 (jsr), its rows added (usb-multi's too, which comes in right before): our row, then what was here:
| move.l a2,-(sp); movea.l 28(a0),a0, the call that puts the cursor back. a2 the menu, a0 its vtable. d0, d1 and a1 are dead: that call may change them
        .globl  rm_usb
rm_usb:
        move.l  (%sp), -(%sp)           | the way back, and under it the menu, as it was pushed here
        move.l  %a2, 4(%sp)
        move.l  %a2, -(%sp)
        jsr     rm_usb_row
        addq.l  #4, %sp
        movea.l (%a2), %a0
        movea.l 28(%a0), %a0
        rts

| The row's name, called as a std::function that returns a std::string: built at a0 by the OS's
| std::string(this, text, allocator), and returned in d0
        .globl  rm_label
rm_label:
        link    %a6, #-4
        move.l  %a0, -(%sp)
        pea     -1(%a6)                 | the allocator: a byte on the frame
        pea     name
        move.l  %a0, -(%sp)
        jsr     0x401ceab8
        lea     12(%sp), %sp
        move.l  (%sp), %d0
        unlk    %a6
        rts
name:   .asciz  "REMOTE CONTROL"
        .balign 4
