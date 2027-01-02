/* SPDX-License-Identifier: GPL-2.0-or-later
 * multitone-dn2: may a computer restart the Digitone? With remote-dn2 in the build while REMOTE CONTROL is on in USB CONFIG (../remote-dn2/remote.c);
 * without it always */
#include <stdint.h>
extern uint32_t (*const rm_remote)(void);       /* weak in mod.json: reads 0 without remote-dn2 */

static inline uint32_t mt_remote(void)
{
    return rm_remote ? rm_remote() : 1u;
}
