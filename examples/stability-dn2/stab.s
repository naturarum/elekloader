| SPDX-License-Identifier: GPL-2.0-or-later
| stability-dn2 0.1 (Digitone II OS 1.12): two small fixes to stock code, ColdFire V4 (-mcpu=54455).
| Inspired by research findings from dn2_firmware_explore (angellinares): that a song's stored row count is
| never checked on load, and that the frame send's copy loop is a large share of the audio interrupt. The code
| below is ours.
|
| 1. Song guard. The song LOAD (FUN_400debca) reads the stored song's row count, a signed word at stored +2891
|    (a3), and stores it in the live song at +3679 (a2); after clearing the live rows it reloads that count
|    (0x400dec4c, move.l 3679(a2),d1) as the bound of the loop that copies 29-byte stored rows into 37-byte
|    live rows. Both songs hold 99 rows ((2891 - 20) / 29 = (3679 - 16) / 37 = 99) and nothing checks the
|    count, so a damaged project (a count of 21,503 is on record) overwrites memory and stops the unit.
|      0x400dec26  mvs.w 2891(a3),d0 ; move.l d0,3679(a2)   -> jsr sg_count ; nop
|    sg_count stores the count if it is 0..99 and 0 (an empty song) otherwise. Because the stored value is
|    what the copy loop reloads, the loop is bounded too, and a later save keeps the repaired 0. d0 is dead
|    after the site (the clear routine's call and a clr.l follow).
|
| 2. Send loop. The frame send (called from the audio interrupt with the whole 0xa80-byte frame) copies each
|    16-bit frame word into the SRAM transfer buffer 0x80002510 behind the command word 0x8001, one 4-byte
|    entry per word, in a 7-instruction loop with two 16-bit stores per entry:
|      0x400cfa76  clr.l d2 ; movea.l a0,a1 ; asr.l #1,d0 ; the loop ... (24 bytes, up to 0x400cfa8e)
|                                                        -> jmp sl_copy (then nops, never run)
|    sl_copy builds each entry in one register (the command word in the high half, set once) and stores it
|    with one 32-bit write, four entries per pass, then jumps back to 0x400cfa8e. It leaves what the code
|    after the loop reads as stock leaves it: a1 = the buffer's start, a0 = past the last entry, a3 = past
|    the last frame word, d0 = the word count. d1 and a2 are untouched; d2 (stock's counter, saved by the
|    routine's prologue and not read again) ends as -1; d3 and d4 are saved here.

        .section .run, "ax"
        .globl  sg_count, sl_copy

sg_count:
        mvs.w   2891(%a3), %d0
        cmpi.l  #99, %d0
        bls.s   1f                      | 0..99 (unsigned: a negative count is out of range too)
        moveq   #0, %d0
1:      move.l  %d0, 3679(%a2)
        rts

sl_copy:
        movea.l %a0, %a1
        asr.l   #1, %d0                 | bytes -> words, as stock
        lea     -8(%sp), %sp
        movem.l %d3-%d4, (%sp)
        move.l  #0x80010000, %d3        | the command word, in the high half
        moveq   #3, %d4
        and.l   %d0, %d4                | the words over a multiple of four
        move.l  %d0, %d2
        lsr.l   #2, %d2                 | passes of four
        bra.s   2f
1:      move.w  (%a3)+, %d3
        move.l  %d3, (%a0)+
2:      subq.l  #1, %d4
        bpl.s   1b
        bra.s   4f
3:      move.w  (%a3)+, %d3
        move.l  %d3, (%a0)+
        move.w  (%a3)+, %d3
        move.l  %d3, (%a0)+
        move.w  (%a3)+, %d3
        move.l  %d3, (%a0)+
        move.w  (%a3)+, %d3
        move.l  %d3, (%a0)+
4:      subq.l  #1, %d2
        bpl.s   3b
        movem.l (%sp), %d3-%d4
        lea     8(%sp), %sp
        jmp     0x400cfa8e
