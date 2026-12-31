/* SPDX-License-Identifier: GPL-2.0-or-later */
/* wide-types (Digitone II OS 1.12): the machine numbers that several firmwares agreed on, read beside Digiwerk's own.
 *
 * A stored sound names its machine in one byte. Digiwerk's 5 (SAMPLER) and 6 (MULTI) are other firmwares' numbers too. Multitone's
 * "wide" types (github.com/w0ts/multitone, spec/envelope.md 3.1) are not: owner, a firmware's number in their registry, and machine.
 * The byte is then 0x80 and up, and a record of the sound has the rest. The sound names its record with 14 bytes, the link, in seven
 * words that the OS leaves zero. Ours are owner 7, machine 0 (SAMPLER) and 1 (MULTI); in the sound that plays they are 5 and 6 as before.
 *
 * A record with nothing but the type is always the same ten bytes, so its link is always the same: those two are known here, without the
 * +Drive, and so also in a project that came from another Digitone. A record that has another firmware's fields as well is read from its
 * place on the +Drive. Every other number is left as it is, and the OS makes FM TONE of it.
 *
 * Nothing is written with a new number: the OS's saver writes 5 and 6, and a preset record that comes in with a new one (SysEx) is put on the
 * +Drive with the old one.
 *
 * kit/ is Multitone's kit, unchanged, under its MIT option (kit/LICENSE.kit). It is compiled here as one unit (-fwhole-program), so that
 * what is not used takes no room; the names that two of its files use for themselves get another one around the #include. */
#include "kit/cell.h"
#include "kit/record.c"
#define be16 wtype_be16
#define be32 wtype_be32
#define put16 wtype_put16
#include "kit/wtype.c"
#undef be16
#undef be32
#undef put16
#define put32 cell_put32
#include "kit/cell.c"
#undef put32

#define USED __attribute__((externally_visible))

/* Elektron's: the +Drive's two take its mutex themselves, 0: done; a mutex is counted for the task that has it */
extern int wt_card_read(mt_u32 sector, mt_u32 bytes, void *to);
extern void wt_lock(void *mutex), wt_unlock(void *mutex);

#define CARD_ON      (*(const volatile mt_u32 *)0x4461C68Cu)
#define CARD_SECTORS (*(const volatile mt_u32 *)0x4461C6B0u)

#define SND_TYPE     0xF4u                  /* a stored sound's machine */
#define OWNER        7u                     /* Digiwerk in the registry */
#define BYTE         (MT_WIDE_FLAG | OWNER >> 7)
#define T_FIRST      5u                     /* machine 0 plays as type 5, machine 1 as 6 */
#define MACHINES     2u
#define REC_LEN      10u                    /* a record with the type alone: section 1, 6 bytes; field 0x4006, 2 bytes; the type */
#define READS        3u                     /* a read that failed: so often */

/* those records' links; scripts/wide_unit.py of dn2-cfw works them out again */
static const mt_u32 own[MACHINES][2] = { { 0x636AC27Bu, 0xD43172BDu }, { 0xE13343F4u, 0x02BF1BA5u } };
static const mt_u8 link_at[MT_LINK_BYTES / 2u] = { 0x24, 0x2C, 0x34, 0x3C, 0x44, 0x4C, 0x54 };

static mt_u32 busy[4];                      /* the mutex of what follows: two tasks may load a sound each */
static mt_u8 sector[512] __attribute__((aligned(16)));          /* the driver's DMA wants it so */
static struct mt_link last;                 /* the record looked up last, and what it was: a project repeats them */
static mt_u32 last_type;

static int card_get(mt_u32 at, mt_u8 *buf)
{
    return wt_card_read(at, 512u, buf);
}

static const struct mt_io card = { card_get, 0 };

static int card_there(void)
{
    return CARD_ON && CARD_SECTORS >= MT_CELL0 + MT_CELLS;
}

/* the record named by k -> the type that plays, or BYTE: not ours, or not found */
static mt_u32 looked_up(const struct mt_link *k)
{
    mt_u32 owner, machine, i, type = BYTE;
    int r = -1;
    if (k->h0 == last.h0 && k->h1 == last.h1 && k->len == last.len && k->version == last.version)
        return last_type;
    if (!card_there())
        return BYTE;
    for (i = 0; i < READS && r < 0; i++)
        r = mt_cell_read(&card, k, sector);
    if (r <= 0)                             /* refused, or not there (yet): asked for again the next time */
        return BYTE;
    if (mt_wtype_read(BYTE, sector + MT_CELL_REC, k->len, k->version, &owner, &machine) == MT_WIDE
        && owner == OWNER && machine < MACHINES)
        type = T_FIRST + machine;
    last.h0 = k->h0;                        /* one by one: a copy of the whole would call memcpy, which a mod does not have */
    last.h1 = k->h1;
    last.len = k->len;
    last.version = k->version;
    last_type = type;
    return type;
}

/* a stored sound's link -> its version, 0: none */
static int link_of(const mt_u8 *snd, struct mt_link *k)
{
    mt_u8 b[MT_LINK_BYTES];
    mt_u32 i;
    for (i = 0; i < MT_LINK_BYTES; i++)
        b[i] = snd[link_at[i >> 1] + (i & 1u)];
    return mt_link_decode(b, k);
}

/* the type that plays for one of the two links known here, else the stored one. Not the +Drive's */
static mt_u32 type_of(const mt_u8 *snd)
{
    struct mt_link k;
    mt_u32 i;
    if (snd[SND_TYPE] == BYTE && link_of(snd, &k))
        for (i = 0; i < MACHINES; i++)
            if (k.h0 == own[i][0] && k.h1 == own[i][1] && k.len == REC_LEN && k.version == 2u)
                return T_FIRST + i;
    return snd[SND_TYPE];
}

/* a stored sound on its way into memory -> the type the OS's loader is to see */
USED mt_u32 wt_in(const mt_u8 *snd)
{
    struct mt_link k;
    mt_u32 type = type_of(snd);
    if (type == BYTE && link_of(snd, &k)) {
        wt_lock(busy);
        type = looked_up(&k);
        wt_unlock(busy);
    }
    return type;
}

/* a stored sound with the old number again: for a preset, or a kit saved on its own */
USED void wt_undo(mt_u8 *snd)
{
    mt_u32 i, type = type_of(snd);
    if (type == snd[SND_TYPE])
        return;
    for (i = 0; i < MT_LINK_BYTES; i++)
        snd[link_at[i >> 1] + (i & 1u)] = 0;
    snd[SND_TYPE] = (mt_u8)type;
}

/* sample-store's, which has it as a weak import: it reads as 0 in a build without this mod */
USED mt_u32 (*const wt_type)(const mt_u8 *snd) = type_of;
