/* SPDX-License-Identifier: GPL-2.0-or-later
 * multitone-dn2, part of member.c: another firmware's project. The kit's checks (boot112.c: the working project at power-on;
 * slotchk112.c: a LOAD from a slot; roboot.c: a slot opened read-only is so again after a power-off) and its stamps on what is saved
 * here; this file is what they ask of the firmware. */
#define MT112_DMA mt_pj_sector
static unsigned char mt_pj_sector[512] __attribute__((aligned(16)));
#include "multitone/kit/csrc/mtdata/boot112.c"

extern const u8 mtfw_desc[];                    /* desc.s; its size is in it, at 6 */
u32 mt_pj_switches = 0;                         /* the OS's LOADs and NEWs that succeeded (hooks.s) */

int mt112_self(struct mt_self *s)
{
    return mt_desc_self(mtfw_desc, (u32)mtfw_desc[6] << 8 | mtfw_desc[7], s);
}

int mt_me(struct mt_self *s)
{
    return mt112_self(s);
}

u32 mt112_switched(void)
{
    return mt_pj_switches;
}

/* the machine types of the live kits' sounds: 129 kits of 0x5d71 bytes, 16 sounds of 0x48b from 0x34 */
void mt112_uses(struct mt_uses *u)
{
    u32 k, t, type;
    mt_uses_clear(u);
    for (k = 0; k < 129u; k++)
        for (t = 0; t < 16u; t++) {
            type = *(volatile const u8 *)(0x4210D08Cu + 0x5d71u * k + 0x34u + 0x48bu * t + 0xdeu);
            if (type < 0x80u)
                mt_uses_type(u, type);
        }
}

extern int mt1_quest_poll(void *screen, int dirty);     /* s1quest.c: the question on a quiet main page */
extern void mt_slotchk_poll(void);
extern void mt_ro_boot_poll(void);

void mt_pj_tick(void *screen)
{
    mt_ro_boot_poll();                                  /* first: before anything of this pass could save */
    mt1_quest_poll(screen, ((u8 *)screen)[0x20]);
    mt_slotchk_poll();
}
