/* SPDX-License-Identifier: GPL-2.0-or-later
 * multitone-dn2: the files of Multitone's kit and what they ask of a firmware, compiled as ONE unit. With -fwhole-program (mod.json) the
 * compiler then drops every kit function Digiwerk never calls. The kit's files stay as they are. */
#include "multitone/kit/csrc/multitone/guest.h"
#include "multitone/kit/csrc/mtdata/services.h"

/* the kit puts every variable into .data, for firmwares whose loader has no .bss. elekloader zeroes one: what starts as 0 goes there
 * and takes no place in the OS image */
#define section(name) unused

/* used from outside this unit, so kept: by hooks.s and mod.json */
#define USED __attribute__((externally_visible))
extern int mt_rx(const uint8_t *msg, uint32_t len, uint32_t source) USED;
extern const struct mt_sv_head *mt_sv(mt_u32 f) USED;
extern void mt_tick(void) USED;

/* the report of a good start is guest-ok's (../guest-ok-dn2/guest.c). INFO shows how it went: its codes are the kit's, 1 to 6 */
#define mtg_state gok_state
#define mtg_calls mt_no_calls
uint32_t mt_no_calls = 0;
extern volatile uint32_t gok_waits;

/* the receiver (7D 03) and the notice box, of which only mt1_panel_quiet is used: the panel link quiet before a restart */
#include "multitone/kit/csrc/multitone/guestrx.c"
#include "multitone/kit/csrc/multitone/msg.c"
/* the working project written before that restart, as at power-off */
#undef MT_READ
#undef MT_WRITE
#include "multitone/kit/csrc/multitone/wstore.c"
#include "multitone/kit/csrc/mtdata/stamp.c"
#define be32 boot_be32                      /* both files have one */
#include "multitone/kit/csrc/mtdata/boot.c"
#undef be32
/* the check of the services in Multitone's own memory (not started by Multitone: every answer is "nothing") */
#include "multitone/kit/csrc/mtdata/svstub.c"

/* what guestrx.c asks. Digiwerk has no erase of its own data: nothing is ever held */
int smp_er_lock = 0, smp_er_req = 0, smp_er_mode = 0, smp_er_state = 0;

/* the kit's RESTART calls a restart a good start and reports it here. guest-ok asks for more, half a minute of sound engine, so that
 * stays the only report, and mt_tick waits for it */
int mt_healthy(void)
{
    return 0;
}

/* ev_tick (the UI task's 30 Hz compose check), after guest-ok: LOCK, and a RESTART that was asked for. Started from a slot and not
 * reported yet, a restart would count as a failed start: it waits. Should the sound engine have stopped, it waits for ever, and the
 * power switch is what is left; that start then counts as failed, as it should */
void mt_tick(void)
{
    if (rx_restart && gok_waits) {
        if (lk_state)
            lock_run();
        return;
    }
    mt_rx_poll();
}
