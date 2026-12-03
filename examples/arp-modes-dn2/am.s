| SPDX-License-Identifier: GPL-2.0-or-later
| arp-modes-dn2 0.4 (Digitone II OS 1.12): the arpeggiator's SHUF, RAND and TM. Stock names eight modes (OFF TRUE UP
| DOWN CYCL SHUF RAND CHRD) but its step, FUN_4002a0bc, plays four: TRUE, UP, DOWN, and CYCL for everything else, and
| the menu, FUNC + ARP and the project loader keep MODE to 0..4. (Research findings of dn2_firmware_explore,
| angellinares, on OS 1.11; 1.12 has the same code at the same addresses, read here instruction by instruction. Our own
| code.) TM (0.2) is MODE 7..107, its LOOP CHANGE MODE - 7, so a kit keeps its format (am.c has the engine and the menu).
| ColdFire V4; assemble with -mcpu=54455. dn2-cfw's scripts/ba04_make_arp.py checks every site against the stock bytes.
| (0.2 also hooked the step's rest test, 0x4002a108, for its shift register; 0.3's loop needs nothing at a rest.)
|
|   0x4002a13c  moveq #3,d0; cmp.l d4,d0; beq.w DOWN; bra.w CYCL (12 bytes)  -> jmp am_mode + 3 nops
|   0x4004befa, 0x4004bf00  setMode's clamp to 4                     -> 107 (0.1: 6)
|   0x4004bfb4, 0x4004bfc6  FUNC + ARP's restore of a parked MODE, to 1..4  -> 1..107 (0.1: 6)
|   0x400dd694  the project loader: a MODE above 4 becomes 0 (OFF)   -> above 107 (0.1: 6)
| A stock OS loads a kit saved with SHUF, RAND or TM with its arp OFF (the loader above, unchanged there), and BA02
| (0.1) one saved with TM.
|
| At 0x4002a13c: d1 = the track, a0 = the track's arp state (0x405994a8 + 40 t: +0 the step, +0x0c the last note,
| +0x18 the arp's id, +0x1c the octave), a1 = the track's sound (MODE +0x15f, RANGE +0x161, LEN - 1 +0x163, the steps
| that are on +0x164), d4 = MODE and d3 = the step. The common tail 0x4002a376 takes the note in d0 (negative: a rest),
| adds 12 x the octave (+0x1c) and the step's offset, and returns; 0x4002a39c returns d0 as it is, restoring
| d2-d7/a2-a4 from the routine's frame.
        .section .run, "ax"
        .globl  am_mode

am_mode:
        moveq   #3, %d0
        cmp.l   %d4, %d0
        bne.s   1f
        jmp     0x4002a208              | DOWN, as stock
1:      moveq   #5, %d0
        cmp.l   %d4, %d0
        beq.s   2f
        moveq   #6, %d0
        cmp.l   %d4, %d0
        beq.s   2f
        moveq   #7, %d0
        cmp.l   %d0, %d4
        blt.s   9f
        moveq   #107, %d0
        cmp.l   %d0, %d4
        ble.s   3f
9:      jmp     0x4002a28a              | CYCL and anything else, as stock
2:      move.l  %a0, -(%sp)
        move.l  %a1, -(%sp)
        move.l  %d4, -(%sp)             | MODE
        move.l  %a1, -(%sp)             | the sound
        move.l  %a0, -(%sp)             | the arp state
        move.l  %d1, -(%sp)             | the track
        jsr     am_pick
        lea     16(%sp), %sp
        move.l  (%sp)+, %a1
        move.l  (%sp)+, %a0
        jmp     0x4002a376              | the common tail: + 12 x octave + the step's offset
3:      move.l  %d4, -(%sp)             | MODE
        move.l  %a1, -(%sp)             | the sound
        move.l  %a0, -(%sp)             | the arp state
        move.l  %d1, -(%sp)             | the track
        jsr     am_tm
        lea     16(%sp), %sp
        jmp     0x4002a39c              | the routine's end with d0: TM adds no step offset

| ---- 0.4: ARP OFS IN SCALE (am.c) ----------------------------------------------------------------------------------
| 0x4002a390  add.l d1,d0; add.l d2,d0; bra.s 0x4002a39c (6 bytes) -> jmp am_tail. d0 = the note, d1 = 12 x the
| octave, d2 = the step's offset (signed), a0 = the arp state (0x405994a8 + 40 t). am_ofs returns the note to play;
| 0x4002a39c returns it, restoring d2-d7/a2-a4 from the routine's frame (am_ofs keeps them anyway, as C does).
        .globl  am_tail
am_tail:
        move.l  %a0, -(%sp)             | the arp state
        move.l  %d2, -(%sp)             | the step's offset
        move.l  %d1, -(%sp)             | 12 x the octave
        move.l  %d0, -(%sp)             | the note
        jsr     am_ofs
        lea     16(%sp), %sp
        jmp     0x4002a39c

| am_addrow(menu, row, payload): a PERSONALIZE (or SETTINGS) row, core_additem's MenuItem (core settings.s) with one
| payload in all four std::function objects, as elekloader's core-dt2 1.1 core_addrow (rows.s, GPL-2.0-or-later,
| irpina, Toon Stegen and the elekloader contributors), with the Digitone II's routines (core-dn2 0.2's): operator new
| 0x40120544, MenuItem 0x401173b8, Menu::addItem 0x40116bee, the std::function manager 0x4018de3e.
        .globl  am_addrow, am_row_label
am_addrow:
        link    %a6, #-64
        lea     -12(%sp), %sp
        movem.l %d2/%a2-%a3, (%sp)
        movea.l 8(%a6), %a2             | the menu
        movea.l 12(%a6), %a3            | the row's four callbacks
        lea     -64(%a6), %a0
        moveq   #3, %d2
1:      move.l  16(%a6), (%a0)          | label, select, draw, change: the payload
        clr.l   4(%a0)
        move.l  #0x4018de3e, %d0
        move.l  %d0, 8(%a0)
        move.l  (%a3)+, %d0
        move.l  %d0, 12(%a0)
        lea     16(%a0), %a0
        subq.l  #1, %d2
        bpl.s   1b
        pea     0x54.w
        jsr     0x40120544
        addq.l  #4, %sp
        move.l  %d0, %d2
        pea     8.w
        pea     -1.w
        pea     -16(%a6)
        pea     -32(%a6)
        pea     -48(%a6)
        pea     -64(%a6)
        move.l  %d2, -(%sp)
        jsr     0x401173b8
        lea     28(%sp), %sp
        move.l  %d2, -(%sp)
        move.l  %a2, -(%sp)
        jsr     0x40116bee
        addq.l  #8, %sp
        movem.l -76(%a6), %d2/%a2-%a3
        unlk    %a6
        rts

| The row's label: called as a std::function returning a std::string, built at a0 (the return slot), d0 returning
| a0; its storage at 4(sp) holds the payload, a cell whose first word is the row, whose first word is the label. As
| core-dt2's core_value_label, with the Digitone II's std::string(this, const char *, alloc) 0x401ceab8 (the one its
| own PERSONALIZE labels call, 0x40096528).
am_row_label:
        link    %a6, #-4
        move.l  %d2, -(%sp)
        move.l  %a0, %d2
        movea.l 8(%a6), %a1             | the storage
        movea.l (%a1), %a1              | the cell
        movea.l (%a1), %a1              | the row
        pea     -1(%a6)                 | the allocator, a byte on the frame
        move.l  (%a1), -(%sp)           | its label
        move.l  %d2, -(%sp)
        jsr     0x401ceab8
        lea     12(%sp), %sp
        move.l  %d2, %d0
        move.l  -8(%a6), %d2
        unlk    %a6
        rts
