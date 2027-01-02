/* SPDX-License-Identifier: GPL-2.0-or-later
 * multitone-dn2: the files of Multitone's kit and what they ask of a firmware, compiled as ONE unit. With -fwhole-program (mod.json) the
 * compiler then drops every kit function Digiwerk never calls. The kit's files stay as they are. */
#include "multitone/kit/csrc/multitone/guest.h"
#include "multitone/kit/csrc/mtdata/services.h"

/* the kit puts every variable into .data, for firmwares whose loader has no .bss. elekloader zeroes one: what starts as 0 goes there
 * and takes no place in the OS image */
#define section(name) unused

/* used from outside this unit, so kept: by hooks.s, the kit's boot112.S and slotchk112.S, and mod.json, */
#define USED __attribute__((externally_visible))
extern int mt_rx(const uint8_t *msg, uint32_t len, uint32_t source) USED;
extern const struct mt_sv_head *mt_sv(mt_u32 f) USED;
extern void mt_tick(void) USED;
extern void mt_pj_tick(void *screen) USED;
extern void mt112_boot(void);
extern void mt_boot(void) USED;
extern void mt112_slot_written(mt_u32 slot, mt_u32 ok) USED;
extern mt_u32 mt_slotchk_load(const mt_u32 *args) USED;
extern volatile mt_u32 mt112_armed USED, mt112_mram_d0 USED, mt112_mram_held USED, mt112_next_held USED;
extern mt_u32 mt_pj_switches USED, mt_ro_bits[] USED, mt_ro_refusals USED;
/* and by dn2-cfw's scripts/foreign_project_unit.py */
extern volatile mt_u32 mt112_state USED, mt112_asked USED;
extern mt_u32 mt_sc_asks USED;

/* the report of a good start is guest-ok's (../guest-ok-dn2/guest.c). INFO shows how it went: its codes are the kit's, 1 to 6 */
#define mtg_state gok_state
#define mtg_calls mt_no_calls
uint32_t mt_no_calls = 0;
extern volatile uint32_t gok_waits;

#include "allow.h"                          /* REMOTE CONTROL; allow.c looks at it in front of mt_rx */

/* the receiver (7D 03) and the notice box, of which only mt1_panel_quiet is used: the panel link quiet before a restart */
#include "multitone/kit/csrc/multitone/guestrx.c"
#include "multitone/kit/csrc/multitone/msg.c"
/* the working project written before that restart, as at power-off */
#undef MT_READ
#undef MT_WRITE
#include "multitone/kit/csrc/multitone/wstore.c"
/* the rule for shared projects: records, stamps, the two checks. Names that several of these files have get another one */
#include "multitone/kit/csrc/mtdata/record.c"
#define be16 stamp_be16
#define be32 stamp_be32
#define put16 stamp_put16
#define put32 stamp_put32
#include "multitone/kit/csrc/mtdata/stamp.c"
#undef be32
#define be32 boot_be32
#include "multitone/kit/csrc/mtdata/boot.c"
#undef be32
#define be32 slotchk_be32
#include "multitone/kit/csrc/mtdata/slotchk.c"
/* the check of the services in Multitone's own memory (not started by Multitone: every answer is "nothing") */
#include "multitone/kit/csrc/mtdata/svstub.c"

/* another firmware's project: what the kit asks of this one, and its two questions on the screen of OS 1.12 */
#define drive_ok boot112_drive_ok
#include "project.c"
#undef Q_BLOCK_VT
#undef Q_BYTES
#define rd slotchk_rd
#define ram_ok slotchk_ram_ok
#define answer slotchk_answer
#define manage slotchk_manage
#define ask slotchk_ask
#include "multitone/kit/csrc/mtdata/slotchk112.c"
#undef rd
/* a slot opened read-only stays so over a power-off */
#undef FRAMES
#include "multitone/kit/csrc/mtdata/roboot.c"
#undef ram_ok
#define ram_ok quest_ram_ok
#include "multitone/kit/csrc/multitone/s1quest.c"

/* REMOTE CONTROL, one setting for all firmwares in the slots: its sector is read at power-on, before the working project, and written by the row */
#define sum remote_sum
#define look remote_look
#include "multitone/kit/csrc/multitone/remote.c"
#undef sum
#undef look
static uint32_t rc_sector[128] __attribute__((aligned(16)));

void mt_boot(void)
{
    mt_remote_load(rc_sector, 0);
    mt112_boot();
}

static uint32_t rc_on(uint32_t own)
{
    return mt_remote_state == MT_RC_NEVER ? own : mt_remote_state == MT_RC_ON;
}

static uint32_t rc_write(void)
{
    uint32_t want = mt_remote_want;
    return mt_remote_poll(rc_sector) ? want : 0;
}

/* remote-dn2 asks through these (../remote-dn2/remote.c) */
extern const struct { uint32_t (*on)(uint32_t), (*turn)(uint32_t, uint32_t), (*write)(void); void (*reset)(void); } mt_shared USED;
const __typeof__(mt_shared) mt_shared = {rc_on, mt_remote_turn, rc_write, mt_remote_reset};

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
    if (rx_restart && !mt_remote())         /* switched off while one waits: it does not come */
        rx_restart = 0;
    if (rx_restart && gok_waits) {
        if (lk_state)
            lock_run();
        return;
    }
    mt_rx_poll();
}
