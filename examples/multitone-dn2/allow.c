/* SPDX-License-Identifier: GPL-2.0-or-later
 * multitone-dn2: a RESTART over USB needs REMOTE CONTROL on (allow.h), as in w0ts' firmware Wishes. It is asked for in front of the kit's receiver, and in
 * a file of its own, so that mt_rx is the same code with it and without it (tools/brickcheck in dn2-cfw knows that code by its sum). */
#include "allow.h"

#define USED     __attribute__((externally_visible))
#define SEND(p, n) ((int (*)(const uint8_t *, uint32_t, void *, uint32_t))0x401236D2u)(p, n, 0, 2u)      /* to USB, as the kit's MT_SEND */
#define LONGEST  (7u + 520u * 8u / 7u)          /* the longest message mt_rx takes: its RQ_MAX, packed */
#define RESTART  10u

extern int mt_rx(const uint8_t *msg, uint32_t len, uint32_t source);

/* the answer while it is off: number and command as they came, status 1, as the kit refuses one. It begins with the head they all have */
static uint8_t no[12] = {0xF0, 0x00, 0x20, 0x3C, 0x7D, 0x03, 0, 0, 0, 0, 1, 0xF7};

/* does mt_rx take it for one of its messages? By its own rules: from USB, F0 .. F7, the six bytes of its head, at least number and command after them,
 * no longer than its buffer */
static int is_ours(const uint8_t *m, uint32_t len, uint32_t source)
{
    uint32_t k;
    if (source != 2u || len < 11u || len > LONGEST || m[len - 1u] != 0xF7)
        return 0;
    for (k = 0; k < 6u; k++)
        if (m[k] != no[k])
            return 0;
    return 1;
}

/* hooks.s, the MIDI task: every message of the SysEx router. A RESTART while it is off is answered here and mt_rx never sees it. Everything else
 * goes on as it came. The command is the request's third byte, its top bit in bit 4 of the byte before the first seven */
void mt_ask(const uint8_t *msg, uint32_t len, uint32_t source) USED;
void mt_ask(const uint8_t *msg, uint32_t len, uint32_t source)
{
    if (is_ours(msg, len, source) && (msg[9] | (msg[6] << 3 & 0x80)) == RESTART && !mt_remote()) {
        no[6] = (msg[6] & 0x60) | 0x10;         /* the top bits: the number's two, the answer's */
        no[7] = msg[7] & 0x7F;
        no[8] = msg[8] & 0x7F;
        no[9] = msg[9];
        SEND(no, 12u);
        return;
    }
    mt_rx(msg, len, source);
}
