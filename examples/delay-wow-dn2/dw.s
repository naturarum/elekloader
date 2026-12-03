| SPDX-License-Identifier: GPL-2.0-or-later
| delay-wow-dn2 0.1 (Digitone II OS 1.12): the frame handler's call of the FX smoother. ColdFire V4; -mcpu=54455.
|   0x4002717e  jsr 0x400db28e (the smoother; its argument, the raw mirror 0x80003af0, pushed just before)
|                                                    -> jsr dw_smooth
| dw_smooth calls the smoother with the same argument, then dw_frame (dw.c), and returns the smoother's d0 (the
| smoothed rows, 0x800068e4), which the handler passes on to 0x400db390. The handler sets d1, a0 and a1 again before
| reading them (as the smoother leaves them changed too).
        .section .run, "ax"
        .globl  dw_smooth
dw_smooth:
        move.l  4(%sp), -(%sp)
        jsr     0x400db28e
        addq.l  #4, %sp
        move.l  %d0, -(%sp)
        jsr     dw_frame
        move.l  (%sp)+, %d0
        rts
