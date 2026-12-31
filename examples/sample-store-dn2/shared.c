/* SPDX-License-Identifier: GPL-2.0-or-later */
/* sample-store-dn2 1.4: the part of the +Drive that dn2mk2, RIFT and Wishes share (dn2-cfw notes/SMP17). They keep one library, 'DN2L': a list of up to
 * 16,384 entries of 64 bytes, and each of them puts a new sample where no entry of the list lies. So every sample of ours has an entry in it, and our tables
 * have one, and what the others have is taken for us. Written from the format as notes/SMP17 describes it. Part of store.c; all of it runs in the loader.
 *
 * Their list is never in our journal: that is written again at every power-on, and would undo what another firmware did in between. A change there is one
 * sector, from the copy in RAM that was read at this power-on. Adding: ours is saved first, then the entry; removing: the entry goes first, then ours. */
#define L_SUPER 0x700000u
#define L_INDEX 0x700001u                   /* entries 0 to 2,047, eight a sector */
#define L_FOLD 0x700101u                    /* folders 0 to 63, sixteen a sector */
#define L_DATA 0x700105u                    /* the first sector a sample can have */
#define L_XHEAD 0x6f0000u                   /* entries 2,048 to 16,383: a header, then they */
#define L_XINDEX 0x6f0001u
#define L_FHEAD1 0x6ff800u                  /* the headers of the folders past 63 and past 127 */
#define L_FHEAD2 0x6ff808u
#define L_LOW 2048u
#define L_MAGIC 0x444e324cu                 /* 'DN2L' */
#define L_XMAGIC 0x444e3258u                /* 'DN2X' */
#define L_SALT 0x5aa5c33cu
#define L_XSALT 0xa55ac33cu
#define L_MONO16 1u                         /* a format: 16-bit, one side, low byte first */

static const char l_tab_name[36] = "DIGIWERK LIBRARY - DO NOT DELETE";
static const char l_folders[2][32] = { "DIGIWERK", "DIGIWERK MULTI" };
static u32 l_have, l_ext, l_tab;            /* their library is there; entries past 2,047 too; the entry of our tables + 1 */
static u32 l_lost;                          /* entries that count, but no superblock: 1 to be looked at, 2 it was written again at this power-on */
static u32 l_used[L_N / 32u];               /* the entries that count */
static volatile u32 l_free;                 /* how many do not */
static u32 l_shut;                          /* entries that count past 2,047, but no header: their samples stay, no entry goes there */
static u32 sealed(const u8 *b, u32 magic);
static void seal(volatile u8 *b);
static int32_t commit(void);
static u32 l_ends(const u8 *e);
static u32 l_taken(u32 a, u32 b);

static void le32_put(volatile u8 *p, u32 v)
{
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
}

static u32 adler(u32 s, const volatile u8 *p, u32 n)            /* Adler-32; it starts with 1 */
{
    u32 a = s & 0xffffu, b = s >> 16, k;
    while (n) {
        k = n > 5552u ? 5552u : n;
        n -= k;
        while (k--) {
            a += *p++;
            b += a;
        }
        a %= 65521u;
        b %= 65521u;
    }
    return b << 16 | a;
}

static u32 l_check(const u8 *e)
{
    return adler(1, e, 60) ^ 0x4c494245u;
}

static u32 l_counts(const u8 *e)            /* as they ask: its format does not matter */
{
    return le32(e) >= L_DATA && e[13] < 128u && le32(e + 60) == l_check(e);
}

static int32_t l_write(u32 k)               /* the sector entry k is in */
{
    k &= ~7u;
    return cardw(k < L_LOW ? L_INDEX + (k >> 3) : L_XINDEX + ((k - L_LOW) >> 3), 512, LX + 64u * k);
}

static int32_t l_head(u32 sector, u32 magic, u32 version, u32 n, u32 salt)
{
    zero32(SECB, 128);
    if (magic) {
        put32(SECB, magic);
        put32(SECB + 4, version);
        put32(SECB + 8, n);
        put32(SECB + 12, ~magic ^ version ^ n ^ salt);
    }
    return cardw(sector, 512, SECB);
}

/* 1 a header as we know it, 0 none, -1 something of that name that we do not know */
static int32_t l_head_ok(const u8 *b, u32 magic, u32 n, u32 salt)
{
    if (get32(b) != magic)
        return 0;
    return get32(b + 4) == 1u && get32(b + 8) == n && get32(b + 12) == (~magic ^ 1u ^ n ^ salt) ? 1 : -1;
}

/* a library where the card has none, as they make one: the superblock last */
static int32_t l_make(void)
{
    u32 i;
    int32_t r;
    zero32(LX, L_N * 16u);
    zero32(LF, 512);
    copy8(LF, (const u8 *)"INCOMING", 8);
    copy8(LF + 32, (const u8 *)"RECORDED", 8);
    r = l_head(L_XHEAD, 0, 0, 0, 0);
    if (!r)
        r = l_head(L_FHEAD1, 0, 0, 0, 0);
    if (!r)
        r = l_head(L_FHEAD2, 0, 0, 0, 0);
    for (i = 0; i < L_LOW / 8u && !r; i += 128u)
        r = cardw(L_INDEX + i, 0x10000u, LX + 512u * i);
    if (!r)
        r = cardw(L_FOLD, 2048, LF);
    if (!r)
        r = l_head(L_SUPER, L_MAGIC, 1, L_LOW, L_SALT);
    l_have = r == 0;
    l_ext = 0;
    return r;
}

static int32_t l_extend(void)               /* room for entries past 2,047: empty, then the header that makes them count */
{
    u32 i;
    int32_t r = 0;
    for (i = 0; i < (L_N - L_LOW) / 8u && !r; i += 128u)
        r = cardw(L_XINDEX + i, 0x10000u, LX + 64u * L_LOW + 512u * i);
    if (!r)
        r = l_head(L_XHEAD, L_XMAGIC, 1, L_N, L_XSALT);
    l_ext = r == 0;
    return r;
}

/* the folder of ours for this kind over there, made when it is not there; without a free one INCOMING */
static u32 l_folder(u32 kind)
{
    const char *name = l_folders[kind == 2];
    u32 f, i, at = 0;
    for (f = 63; f > 1u; f--) {
        if (!LF[32u * f])
            at = f;
        for (i = 0; i < 32 && LF[32u * f + i] == (u8)name[i]; i++)
            ;
        if (i == 32)
            return f;
    }
    if (at) {
        copy8(LF + 32u * at, (const u8 *)name, 32);
        if (cardw(L_FOLD + (at >> 4), 512, LF + 512u * (at >> 4))) {
            zero32(LF + 32u * at, 8);
            at = 0;
        }
    }
    return at;
}

/* a free entry -> its number + 1 at *at, 0 when there is none; or the +Drive's error */
static int32_t l_slot(u32 *at)
{
    u32 k;
    int32_t r;
    *at = 0;
    for (k = 0; k < L_N && l_used[k >> 5] == 0xffffffffu; k += 32u)
        ;
    for (; k < L_N && bit(l_used, k); k++)
        ;
    if (k >= L_N || (k >= L_LOW && l_shut))
        return 0;
    if (k >= L_LOW && !l_ext) {
        r = l_extend();
        if (r)
            return r;
    }
    *at = k + 1u;
    return 0;
}

static void l_fill(u32 k, u32 sector, u32 secs, u32 frames, u32 rate, u32 sum, u32 folder, const volatile char *name, u32 max)
{
    u8 *e = LX + 64u * k;
    u32 i;
    zero32(e, 16);
    le32_put(e, sector);
    le32_put(e + 4, frames);
    le32_put(e + 8, rate);
    e[12] = L_MONO16;
    e[13] = (u8)folder;
    le32_put(e + 16, sum);                  /* 0: not worked out yet; an Adler-32 is never that */
    le32_put(e + 20, secs);
    for (i = 0; i < max && name[i]; i++)
        e[24 + i] = (u8)name[i];
    le32_put(e + 60, l_check(e));
    setbit(l_used, k, 1);
    l_free--;
}

static void l_empty(u32 k)                  /* it did not reach the +Drive */
{
    zero32(LX + 64u * k, 16);
    setbit(l_used, k, 0);
    l_free++;
}

static void l_sample(u32 k, const struct sms_ent *e, u32 sum)
{
    l_fill(k, e->sector, e->sector < DATA5 ? ext_bytes(e->frames) >> 9 : UNIT * units_of(e->frames), e->frames, e->rate, sum, l_folder(e->kind), e->name, 24);
}

/* sample num, whose Adler-32 this is, into their list */
static int32_t l_enter(u32 num, u32 sum)
{
    struct sms_ent e;
    u32 k, s;
    int32_t r;
    s = irq_off();
    copy32(&e, &INDEX[num], 16);
    irq_on(s);
    if (!e.kind || LOF[num] || bit(l_doubt, num))
        return 0;
    r = l_slot(&k);
    if (r || !k)
        return r;
    l_sample(k - 1u, &e, sum);
    r = l_write(k - 1u);
    if (r) {
        l_empty(k - 1u);
        return r;
    }
    s = irq_off();
    if (INDEX[num].kind && INDEX[num].birth == e.birth) {
        LOF[num] = (u16)k;
    } else {                                /* removed meanwhile */
        setbit(l_del, k - 1u, 1);
        l_del_due = 1;
    }
    irq_on(s);
    return 0;
}

/* at power-on, while nobody else changes anything: every sample without an entry gets one at once, its sum to follow (l_work). Eight at a time */
static int32_t l_enter_all(void)
{
    static u16 nums[8];
    struct sms_ent e;
    u32 num, k = 0, n = 0, i, last = 0;
    int32_t r = 0;
    for (num = 1; num <= SMS_NUM_MAX + 1u; num++) {
        if (num <= SMS_NUM_MAX && (!INDEX[num].kind || LOF[num] || bit(l_doubt, num)))
            continue;
        if (num <= SMS_NUM_MAX) {
            r = l_slot(&k);
            if (r || !k)
                num = SMS_NUM_MAX + 1u;     /* what is filled is still written */
        }
        if (n && (num > SMS_NUM_MAX || (k - 1u) >> 3 != last >> 3)) {
            i = (u32)l_write(last);
            if (i)
                r = (int32_t)i;
            for (; n; n--)
                if (i) {
                    l_empty(LOF[nums[n - 1u]] - 1u);
                    LOF[nums[n - 1u]] = 0;
                }
        }
        if (num > SMS_NUM_MAX || r)
            break;
        copy32(&e, &INDEX[num], 16);
        l_sample(k - 1u, &e, 0);
        LOF[num] = (u16)k;
        setbit(l_due, num, 1);
        nums[n++] = (u16)num;
        last = k - 1u;
    }
    return r;
}

/* its entry with the name it has here, and its sum when that is known now */
static int32_t l_renew(u32 num, u32 sum)
{
    u32 k = LOF[num], i, s;
    u8 *e = LX + 64u * (k - 1u);
    if (!k)
        return 0;
    s = irq_off();
    for (i = 0; i < 24; i++)
        e[24 + i] = (u8)INDEX[num].name[i];
    irq_on(s);
    for (; i < 36; i++)
        e[24 + i] = 0;
    if (sum)
        le32_put(e + 16, sum);
    le32_put(e + 60, l_check(e));
    return l_write(k - 1u);
}

/* the entries of what was removed, before our own tables say so */
static int32_t l_drops(void)
{
    u32 w, i, j, m, s, k;
    int32_t r;
    l_del_due = 0;
    for (w = 0; w < L_N / 32u; w++) {
        if (!l_del[w])
            continue;
        s = irq_off();
        m = l_del[w];
        l_del[w] = 0;
        irq_on(s);
        for (i = 0; i < 4; i++) {
            k = 32u * w + 8u * i;
            if (!(m >> (8u * i) & 0xffu))
                continue;
            for (j = 0; j < 8; j++)
                if (m >> (8u * i + j) & 1u)
                    zero32(LX + 64u * (k + j), 16);
            r = l_write(k);
            if (r) {
                s = irq_off();
                l_del[w] |= m & ~((1u << (8u * i)) - 1u);
                l_del_due = 1;
                irq_on(s);
                return r;
            }
            for (j = 0; j < 8; j++)
                if (m >> (8u * i + j) & 1u) {
                    setbit(l_used, k + j, 0);
                    l_free++;
                }
        }
    }
    return 0;
}

/* --- at power-on --- */
static void l_lock(void)                    /* a list we do not know: cardw refuses everything from here on */
{
    l_strange = 1;
    l_have = l_tab = 0;
    zero32(LOF, SMS_NUMS / 2u);
    zero32(l_used, L_N / 32u);
}

/* the superblock is gone, and l_match has been through the entries: whether every one of them is ours or our tables' */
static u32 l_alone(void)
{
    u32 num, n = l_tab != 0;
    for (num = 1; num <= SMS_NUM_MAX; num++)
        n += LOF[num] != 0;
    return n == L_N - l_free - (l_shut ? L_N - L_LOW : 0);
}

/* the header of the second part is blank or spoiled. Entries behind it are of a write cut short, or left from an older library (l_make leaves them, theirs
 * does too): nobody can say which. So they do not close the library, but where one lies that none of the first 2,048 touches, nothing of ours goes, and
 * nothing is written behind that header. None of those: the second part is empty */
static void l_behind(void)
{
    static u32 kept[(L_N - L_LOW) / 32u];
    const u8 *e;
    u32 k, z;
    zero32(kept, (L_N - L_LOW) / 32u);
    for (k = L_LOW; k < L_N; k++) {
        e = LX + 64u * k;
        if (l_counts(e) && !l_taken(le32(e), l_ends(e))) {
            setbit(kept, k - L_LOW, 1);
            l_shut = 1;
        }
    }
    if (!l_shut) {
        zero32(LX + 64u * L_LOW, (L_N - L_LOW) * 16u);
        return;
    }
    for (z = 0; z < (L_N - L_LOW) / 32u; z++)       /* only now: they may lie on one another */
        l_used[L_LOW / 32u + z] = kept[z];
    l_free -= L_N - L_LOW;
}

static int32_t l_open(void)
{
    u32 i, k;
    int32_t r, h, x;
    l_shut = l_have = l_ext = l_tab = l_del_due = l_strange = 0;
    zero32(LOF, SMS_NUMS / 2u);
    zero32(FBITS, (CARD_MAX - DATA5) / UNIT / 32u + 1u);
    zero32(l_del, L_N / 32u);
    zero32(l_due, SMS_NUMS / 32u);
    zero32(l_doubt, SMS_NUMS / 32u);
    zero32(l_used, L_N / 32u);
    zero32(LX, L_N * 16u);
    l_free = L_N;
    r = cardr(L_SUPER, 512, SECB);
    if (r)
        return r;
    h = l_head_ok(SECB, L_MAGIC, L_LOW, L_SALT);
    if (h < 0 || (!h && get16(SECB) == 0x444eu)) {      /* 'DN': a later one of theirs, or a damaged one */
        l_strange = 1;
        return 0;
    }
    for (i = 0; i < L_LOW / 8u && !r; i += 128u)
        r = cardr(L_INDEX + i, 0x10000u, LX + 512u * i);
    if (!r)
        r = cardr(L_FOLD, 2048, LF);
    if (!r)
        r = cardr(L_XHEAD, 512, SECB);
    if (r)
        return r;
    x = l_head_ok(SECB, L_XMAGIC, L_N, L_XSALT);
    for (i = 0; i < (L_N - L_LOW) / 8u && (x >= 0 || !h) && !r; i += 128u)
        r = cardr(L_XINDEX + i, 0x10000u, LX + 64u * L_LOW + 512u * i);
    if (r)
        return r;
    l_ext = x > 0;
    l_have = (u32)h;
    for (k = 0; k < (x ? L_N : L_LOW); k++)
        if (l_counts(LX + 64u * k)) {       /* what does not count is free, and stays as it is until its place is used */
            setbit(l_used, k, 1);
            l_free--;
        }
    for (i = 0; i < 8 && LF[i] == (u8)"INCOMING"[i]; i++)
        ;                                   /* 8: their first folder is there */
    if ((x < 0 && (h || i == 8 || l_free < L_N)) || (!h && l_free < L_N && l_lost == 2u)) {
        l_lock();                           /* a second part we do not know; a superblock that does not stay */
        return 0;
    }
    if (!h && l_free < L_N)
        l_lost = 1;                         /* entries, but another head, or a blank one: lib_read looks whose they are */
    else if (l_lost == 1u)
        l_lost = 0;                         /* an earlier try's */
    if (!h && l_free == L_N && i == 8) {    /* no entry, but their first folder: theirs, still empty, and the folders stay */
        r = l_head(L_SUPER, L_MAGIC, 1, L_LOW, L_SALT);
        l_have = r == 0;
    }
    if (!x)
        l_behind();
    return r;                               /* neither, whatever the sector holds: l_settle makes a library */
}

static u32 l_ends(const u8 *e)              /* the sector behind entry e */
{
    u32 a = le32(e), n = le32(e + 20);
    return n > card_end || a > card_end - n ? card_end : a + n;
}

/* whether an entry of theirs lies in these sectors; from entry *k on, which it leaves behind that one */
static u32 l_hit(u32 a, u32 b, u32 *k)
{
    const u8 *e;
    u32 i;
    for (i = *k; i < L_N; i++) {
        if (!l_used[i >> 5]) {
            i |= 31u;
            continue;
        }
        e = LX + 64u * i;
        if (bit(l_used, i) && i + 1u != l_tab && le32(e) < b && l_ends(e) > a) {
            *k = i + 1u;
            return i + 1u;
        }
    }
    *k = L_N;
    return 0;
}

static u32 l_taken(u32 a, u32 b)
{
    u32 k = 0;
    return l_hit(a, b, &k);
}

/* where our tables go when a sample of theirs lies at 0x888000: right below the part of the card nobody fills, which theirs reach last */
static u32 l_top(void)
{
    return ((card_end - TOP_RESERVE) & ~0x7ffu) - TAB_SECS;
}

static int32_t l_sealed_at(u32 sector)      /* 1 our tables are there, 0 not, or the +Drive's error (never 1) */
{
    int32_t r = cardr(sector, 512u * 16u, LD_BUF);
    return r ? (r == 1 ? -1 : r) : sealed(LD_BUF, 0x44575335u) || sealed(LD_BUF + 4096, 0x44575335u);
}

/* where our tables lie: their entry says so. Without one: up there, then where 0.7.0 has them */
static int32_t l_tables_at(void)
{
    const u8 *e;
    u32 k, i, lost = 0;
    int32_t r;
    s5 = S5_HOME;
    for (k = 0; k < L_N; k++) {
        e = LX + 64u * k;
        if (!bit(l_used, k) || le32(e + 20) != TAB_SECS || le32(e) > card_end - TAB_SECS)
            continue;                       /* its name does not matter: they can change it */
        r = l_sealed_at(le32(e));
        if (r == 1) {
            s5 = le32(e);
            l_tab = k + 1u;
            if (l_shut && k >= L_LOW) {     /* ours, but nobody else sees that entry: they get another */
                setbit(l_used, k, 0);
                l_tab = 0;
            }
        }
        if (r)
            return r == 1 ? 0 : r;
        for (i = 0; i < 36 && e[24 + i] == (u8)l_tab_name[i]; i++)
            ;
        if (i == 36 && !lost && !(l_shut && k >= L_LOW))
            lost = k + 1u;
    }
    if (lost) {                             /* the place is ours, what lay there is gone */
        s5 = le32(LX + 64u * (lost - 1u));
        l_tab = lost;
        return 0;
    }
    if (l_taken(l_top(), l_top() + TAB_SECS))
        return 0;
    r = l_sealed_at(l_top());
    if (r == 1)
        s5 = l_top();
    return r == 1 ? 0 : r;
}

/* sample num read whole: 1 it is what it was, 2 it is not, 0 not read, or (may: it may be stopped) there is other work. *sum its Adler-32 */
static u32 l_whole(u32 num, u32 *sum, u32 may)
{
    struct sms_ent e;
    u32 s, off, k, n, all, c = 0xffffffffu, t = 0, a = 1;
    s = irq_off();
    copy32(&e, &INDEX[num], 16);
    irq_on(s);
    all = 2u * e.frames;
    for (off = 0; off < all; off += k) {
        if (may && kicked)
            return 0;
        k = all - off > LD_PIECE ? LD_PIECE : all - off;
        if (fw_card_read(e.sector + (off >> 9), (k + 511u) & ~511u, LD_BUF))
            return 0;
        a = adler(a, LD_BUF, k);
        c = crc_run(c, LD_BUF, k);
        for (n = 0; n < k; n += 2)
            t += LD_BUF[n] | ((u32)LD_BUF[n + 1] << 8);
    }
    *sum = a;
    return t == e.sum && (!e.id || e.id == ~c) ? 1 : 2;
}

static void l_foreign(u32 a, u32 b)         /* these sectors are not ours to use */
{
    u32 u, v;
    if (b <= DATA5)
        return;
    u = a < DATA5 ? 0 : (a - DATA5) / UNIT;
    v = (b - DATA5 + UNIT - 1u) / UNIT;
    if (v > units_n)
        v = units_n;
    if (u >= v)
        return;
    units_mark(u, v - u, 1);
    for (; u < v; u = (u | 31u) + 1u)
        FBITS[u >> 5] |= units_mask(u, v);
}

static u32 l_named(u32 num, const u8 *e)    /* whether entry e has sample num's name */
{
    u32 i;
    u8 c;
    for (i = 0; i < 24; i++) {
        c = (u8)INDEX[num].name[i];
        if (e[24 + i] != c)
            return 0;
        if (!c)
            return 1;
    }
    return !e[48];
}

/* samples of ours that another firmware renamed and that were read once, so that not every power-on reads them again: a sector of its own, up to 63 pairs of
 * the checksums of our entry and of theirs. Any change to either of the two, and the sample is read again. What it says is only ever "this is ours".
 * On 16 bytes and a whole sector, so the +Drive's driver reads and writes them in place, after a cpushl of each of their lines (0x4012c92a, 0x4012cb4a) */
static u32 l_seen[128] __attribute__((aligned(16))), l_next[128] __attribute__((aligned(16))), l_next_n;

static void l_seen_read(void)
{
    zero32(l_next, 128);
    l_next_n = 0;
    if (fw_card_read(SEC_NAMES, 512, l_seen) || !sealed((const u8 *)l_seen, 0x4457534eu))
        zero32(l_seen, 128);
}

static void l_seen_write(void)
{
    u32 i, new = 0;
    l_next[0] = 0x4457534eu;                /* 'DWSN' */
    seal((u8 *)l_next);
    for (i = 0; i < 128; i++)
        new |= l_next[i] ^ l_seen[i];
    if (new && (l_next_n || l_seen[0]) && !l_strange)
        (void)fw_card_write(SEC_NAMES, 512, l_next);    /* it failed: they are read again the next time */
}

static void l_know(u32 num, const u8 *e)
{
    if (l_next_n >= 126u)
        return;
    l_next[++l_next_n] = INDEX[num].crc;
    l_next[++l_next_n] = le32(e + 60);
}

static u32 l_known(u32 num, const u8 *e)
{
    u32 i;
    for (i = 1; i < 127u; i += 2)
        if (l_seen[i] == INDEX[num].crc && l_seen[i + 1u] == le32(e + 60)) {
            l_know(num, e);
            return 1;
        }
    return 0;
}

/* entry e has sample num's place and length: 0 it is ours, 1 another's all the same, 2 nobody knows. Ours was deleted over there, and a new one went to the
 * same place. Only the frames tell, so one with another name is read: ours renamed over there stays ours. With the same name it is taken for ours unread */
static u32 l_another(u32 num, const u8 *e)
{
    u32 sum, theirs = le32(e + 16), r;
    if (l_named(num, e) || (theirs && l_known(num, e)))
        return 0;
    r = l_whole(num, &sum, 0);
    if (r == 1) {
        if (theirs)                         /* without a sum it would not show that the frames are others by now; l_work puts it in */
            l_know(num, e);
        return 0;
    }
    return r == 2 && (!theirs || sum == theirs) ? 1 : 2;    /* (a sum of 0: they have not worked it out) */
}

/* their list against ours: which entry is which sample's, what is theirs, what was taken away over there */
static void l_match(void)
{
    volatile u16 *head = SNDT, *next = SNDT + 2048;
    const u8 *e;
    u32 k, num, a, b, sum, r, here = 0;
    l_seen_read();
    zero32(head, 1024);
    for (num = SMS_NUM_MAX; num; num--)
        if (INDEX[num].kind) {
            k = (INDEX[num].sector ^ (INDEX[num].sector >> 11)) & 2047u;
            next[num] = head[k];
            head[k] = (u16)num;
            here = 1;
        }
    for (k = 0; k < L_N; k++) {
        if (!bit(l_used, k) || k + 1u == l_tab || (l_shut && k >= L_LOW))
            continue;
        e = LX + 64u * k;
        a = le32(e);
        for (num = head[(a ^ (a >> 11)) & 2047u]; num; num = next[num])
            if (INDEX[num].sector == a && INDEX[num].frames == le32(e + 4) && e[12] == L_MONO16 && !LOF[num])
                break;
        r = num ? l_another(num, e) : 1;
        if (r == 2)
            setbit(l_doubt, num, 1);
        if (!r) {
            LOF[num] = (u16)(k + 1u);
            if (!le32(e + 16))
                setbit(l_due, num, 1);
        }
    }
    for (num = 1; num <= SMS_NUM_MAX && here; num++) {
        if (!INDEX[num].kind || LOF[num] || bit(l_doubt, num))
            continue;
        a = INDEX[num].sector;
        b = a + (ext_bytes(INDEX[num].frames) >> 9);
        if (!l_taken(a, b) || INDEX[num].kind > 2u)
            continue;
        r = l_whole(num, &sum, 0);
        if (r == 2)
            drop_num(num);                  /* another's sample lies there now. All others get an entry: l_enter_all */
        else if (!r)
            setbit(l_doubt, num, 1);
    }
    for (k = 0; k < L_N; k++) {             /* only now: until here the units in use were ours alone */
        if (!bit(l_used, k))
            continue;
        e = LX + 64u * k;
        a = le32(e);
        for (num = k + 1u == l_tab ? 0 : head[(a ^ (a >> 11)) & 2047u]; num; num = next[num])
            if (LOF[num] == k + 1u)
                break;
        if (!num)
            l_foreign(a, l_ends(e));
    }
    if (S5 >= DATA5)
        l_foreign(S5, S5 + TAB_SECS);       /* our own tables, found without an entry */
}

/* our tables, and their library if there is none, get what makes the others go round us */
static int32_t l_settle(void)
{
    u32 k;
    int32_t r = l_strange || l_have ? 0 : l_make();
    if (r || l_strange)
        return r;
    if (!l_tab) {
        r = l_slot(&k);
        if (r)
            return r;
        if (k) {
            l_fill(k - 1u, S5, TAB_SECS, TAB_SECS * 256u, 0x3f800000u, 1, l_folder(1), l_tab_name, 35);
            r = l_write(k - 1u);
            if (r) {
                l_empty(k - 1u);
                return r;
            }
            l_tab = k;
        }
    }
    r = l_enter_all();
    if (!r)
        l_seen_write();
    return r;
}

/* one sample whose entry is still without its sum, or has another name; or that has none after an error -> 1 done, 0 nothing to do or not now */
static u32 l_work(void)
{
    static u32 at;
    u32 i, w = 0, num, s, sum, h, birth, bare;
    int32_t r = 0;
    if (!l_have)
        return 0;
    for (i = 0; i < SMS_NUMS / 32u; i++, at = (at + 1u) & (SMS_NUMS / 32u - 1u)) {
        w = l_due[at];
        if (w)
            break;
    }
    if (!w)
        return 0;
    for (num = 32u * at; !bit(l_due, num); num++)       /* bit by bit: GCC makes FF1 of a shift, which the emulator does not have */
        ;
    s = irq_off();
    setbit(l_due, num, 0);
    birth = INDEX[num].birth;
    bare = LOF[num] && !le32(LX + 64u * (LOF[num] - 1u) + 16);
    irq_on(s);
    if (LOF[num] && !bare) {
        r = l_renew(num, 0);
    } else if (INDEX[num].kind) {
        h = l_whole(num, &sum, 1);
        if (!h && kicked) {
            r = 1;
        } else if (h) {                     /* whole or damaged: its place is its own. One that cannot be read waits for the next power-on */
            if (LOF[num] && INDEX[num].birth == birth)
                r = l_renew(num, sum);
            else if (!LOF[num] && !bare)
                r = l_enter(num, sum);
        }
    }
    if (r) {
        s = irq_off();
        setbit(l_due, num, 1);
        irq_on(s);
        return 0;
    }
    return 1;
}
