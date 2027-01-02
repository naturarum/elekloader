/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 w0ts
 *
 * remote-dn2 (Digitone II OS 1.12): a computer on USB sees the Digitone's screen, presses its keys and turns its knobs, while the user has
 * REMOTE CONTROL on in SETTINGS > SYSTEM > USB CONFIG. The setting, the messages and what they allow are those of w0ts' firmware Wishes
 * (csrc/devtest), so its tools work as they are:
 *
 *   F0 00 20 3C 7D 01 <7-bit packed: u16 number, u8 command, arguments> F7      the answer: command | 0x80, u8 status, data
 *   33 INFO    38 STATE    40 SCREEN    41 ARM (ask, confirm, stop, status)    42 KEY
 *
 *   rm_rx       every F0 message, in the MIDI task (hooks.s). It checks, answers and puts key events into a queue
 *   rm_tick     30 times a second, in the UI task: plays the queue, lets the keys go in time, ends the control
 *   rm_present, rm_glass   the screen is inverted while a computer has the keys. The OS's two buffers stay as they are
 *   rm_usb_row  the row REMOTE CONTROL
 *   rm_remote   the setting, for multitone-dn2's restart
 *
 * Nothing here runs in the audio interrupt, and nothing is written to the +Drive or the flash but the setting's byte, by the
 * OS's own settings writer. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

/* ---- the OS ---- */
#define FRAMES       (*(const volatile u32 *)0x4058f8d4u)     /* audio frames, 1,500 a second */
#define FB_FRONT     (*(u8 *const volatile *)0x402a10c8u)     /* the frame being drawn */
#define FB_BACK      (*(u8 *const volatile *)0x402a10ccu)     /* the frame on the glass, 1,024 bytes */
#define PANEL_LAST   ((const volatile u8 *)0x445a2e30u)       /* the keys that are down, a byte for each of seven groups */
#define PANEL_KEYS   ((void (*)(u32, u32))0x4011fc8cu)        /* (group, its byte): as the panel's own message comes in */
#define PANEL_KNOB   ((void (*)(u32, int))0x4011ff0cu)        /* (knob 0..8, steps) */
#define PANEL_WHOLE  ((u32 (*)(void))0x40131f54u)             /* every group of the frame to the panel, and the buffers changed */
#define BLIT         ((void (*)(void *, const void *, int, int, int))0x40115adcu)
#define BOXES        (*(const u8 *const volatile *)0x44645d84u)       /* the menus' box: empty, 28 bytes on ticked */
#define KIT          (*(const u8 *const volatile *)0x800052a0u)       /* the kit that plays */
#define START_MENU   (*(const volatile u32 *)0x40287a60u)     /* what was chosen at power-on, for the whole run: bit 1 FACTORY RESET */
#define INVALIDATE   ((void (*)(void *))0x4011ca9au)
#define SET_WRITE    ((void (*)(volatile void *, const void *, long))0x400bb67eu)
#define DW           ((const volatile u8 *)0x405ce940u)       /* Digiwerk's settings, 'D' 'W' 1 flags (arp-modes-dn2/am.c): bit 1 is ours */
#define MIDI_OUT_ON  (*(const volatile u32 *)0x446488d0u)
#define USB_LOCK     ((void (*)(void))0x40004668u)
#define USB_UNLOCK   ((void (*)(void))0x40004678u)
#define USB_PUT      ((void (*)(u32, const u8 *))0x40004734u)
#define USB_SYSEX    (*(const volatile u32 *)0x4058f210u)     /* 0xf0 inside somebody's message */
#define USB_UP       (*(const volatile u32 *)0x4058f220u)
#define USB_QUEUED   (*(const volatile u32 *)0x4058f224u)
#define USB_AT       (*(const volatile u32 *)0x4058f228u)
#define USB_FREE     (*(const volatile u32 *)0x4058f364u)     /* free transfer descriptors, the next one at +52 */
#define USB_ENDPOINT (*(const volatile u32 *)0xfc0b01c4u)     /* 0 after a bus reset */

/* ---- the messages ---- */
enum { OK = 0, ARGS = 2, UNARMED = 3, REFUSED = 4, BUSY = 5, OFF = 7 };
#define HZ       30u                   /* ev_tick: our clock */
#define RQ_MAX   100u                  /* KEY with 16 events */
#define RP_MAX   144u                  /* SCREEN with its 128 bytes */
#define SCREEN_N 1024u
#define CHUNK    128u
#define PIECE    45u                   /* bytes a transfer: 60 on USB. Longer ones than 64 were seen to stop the USB controller */
/* the commands there are, and 11 the inverted screen, 12 the setting, 14 a turn after a pause is taken */
#define CAPS     (1u << 1 | 1u << 6 | 1u << 7 | 1u << 8 | 1u << 9 | 1u << 11 | 1u << 12 | 1u << 14)

static volatile u32 now;               /* ticks */
static u8 rq[RQ_MAX], rp[RP_MAX], out[RP_MAX * 8u / 7u + 10u], snap[SCREEN_N];
static u32 snap_seq, snap_hash;
static u8 snap_ok, snap_tries, snap_which;

/* multitone-dn2's (weak: zeros without it): started from a slot, REMOTE CONTROL is one setting for all firmwares in Multitone's slots. on: that one, or
 * OWN as long as it was never set. turn: the row, 2 when OWN is the one to change. write: does it, 30 times a second asked; 1 on, 2 off: refused, so OWN
 * has to keep it. reset: never set */
extern const struct { u32 (*on)(u32 own), (*turn)(u32 on, u32 shown), (*write)(void); void (*reset)(void); } mt_shared;

static u32 own(void)
{
    return DW[0] == 'D' && DW[1] == 'W' ? DW[3] >> 1 & 1u : 0;
}

static u32 is_on(void)
{
    return mt_shared.on ? mt_shared.on(own()) : own();
}

/* a word with its address: multitone-dn2 imports it weakly, so that without this mod it reads 0 */
u32 (*const rm_remote)(void) = is_on;

static void save(u32 on)
{
    u8 v[4] = {'D', 'W', 1, 0};
    if (on == own())
        return;
    if (DW[0] == 'D' && DW[1] == 'W')
        v[3] = DW[3];
    v[3] = (u8)((v[3] & ~2u) | on << 1);
    SET_WRITE(DW, v, 4);
}

static void set(u32 on)
{
    if (!mt_shared.turn || mt_shared.turn(on, is_on()) == 2u)
        save(on);
}

static u8 *p32(u8 *p, u32 v)
{
    p[0] = (u8)(v >> 24);
    p[1] = (u8)(v >> 16);
    p[2] = (u8)(v >> 8);
    p[3] = (u8)v;
    return p + 4;
}

/* a message to the USB port only. Never waits: when the OS's sender would have to (a computer that does not read), or somebody
 * else's message is half sent, this answer is left out and the computer asks again */
static void usb_send(const u8 *p, u32 n)
{
    static u32 at, since;
    u32 need = (n + PIECE - 1u) / PIECE + 1u, d, m;
    if (!MIDI_OUT_ON)
        return;
    USB_LOCK();
    if (USB_UP != 1u || !USB_ENDPOINT || USB_QUEUED > 0x800u)
        goto no;
    if (USB_SYSEX != 0xf0u) {
        since = now;
    } else {                                    /* a half sent one that has not moved for two seconds was cut off */
        if (USB_AT != at) {
            at = USB_AT;
            since = now;
        }
        if (now - since < 2u * HZ)
            goto no;
    }
    for (d = USB_FREE; need && d >= 0x80000200u && d < 0x80000a00u; d = *(const volatile u32 *)(d + 52u))
        need--;
    if (!need)
        for (; n; n -= m, p += m) {
            m = n > PIECE ? PIECE : n;
            USB_PUT(m, p);
        }
no:
    USB_UNLOCK();
}

static u32 hash(const u8 *p)                    /* FNV-1a */
{
    u32 h = 0x811c9dc5u, k;
    for (k = 0; k < SCREEN_N; k++)
        h = (h ^ p[k]) * 0x01000193u;
    return h;
}

/* a whole frame: read twice, the same both times, and the OS has not changed buffers */
static void take(u32 which)
{
    u32 t, k;
    snap_ok = 0;
    snap_which = (u8)which;
    snap_seq++;
    for (t = 1; t <= 4u && !snap_ok; t++) {
        const u8 *p = which ? FB_FRONT : FB_BACK;
        if ((u32)p < 0x40000000u || (u32)p > 0x48000000u - SCREEN_N)
            return;
        for (k = 0; k < SCREEN_N; k++)
            snap[k] = p[k];
        snap_hash = hash(snap);
        snap_ok = (which ? FB_FRONT : FB_BACK) == p && hash(p) == snap_hash;
        snap_tries = (u8)t;
    }
}

/* ---- the keys ---- */
#define CODES     55u                  /* key codes 1..54 */
#define SETTINGS  8u
#define FUNC      17u
#define PEND      16u
#define MAX_MS    10000u
#define IDLE_S    120u                 /* the control ends this long after the computer's last KEY or ARM */
#define TURN      (HZ * 3u / 2u)

static volatile u32 armed, flags;      /* a computer has the keys; flags 1: SETTINGS, and with FUNC every key, too */
static volatile u32 inverted;          /* what the panel shows */
static u32 nonce;
static volatile u8 ev_kind[PEND];      /* the queue: 0 free, 1 press, 2 turn, 3 let go. The MIDI task fills, the UI task plays */
static u8 ev_code[PEND];
static u16 ev_val[PEND];
static u32 ev_due[PEND], ev_order[PEND], ev_next;
static u8 held[CODES];                 /* 1: pressed by us and not let go */
static u32 up_at[CODES], turned[10];

/* a moment, by two clocks: the audio frames go on while the UI task gets no turn, the ticks when the sound engine has stopped. What is over by
 * one of them is over */
struct when { volatile u32 frames, ticks; };
static struct when used_at, nonce_at;

static void mark(struct when *w)
{
    w->frames = FRAMES;
    w->ticks = now;
}

static u32 gone(const struct when *w)                         /* seconds since. The moment is read first: the other task may set it anew here */
{
    u32 f = w->frames, t = w->ticks;
    f = (FRAMES - f) / 1500u;
    t = (now - t) / HZ;
    return f > t ? f : t;
}

/* asked at every use, by both tasks, and not only in the tick: a UI task that stands still must not make it longer */
static u32 holds(void)
{
    return armed && is_on() && gone(&used_at) < IDLE_S;
}

static u32 irq_off(void)
{
    u32 sr;
    __asm__ volatile("move.w %%sr,%0\n\tmove.w #0x2700,%%sr" : "=d"(sr) : : "memory");
    return sr;
}

static void irq_on(u32 sr)
{
    __asm__ volatile("move.w %0,%%sr" : : "d"(sr) : "memory");
}

static u32 ticks(u32 ms)
{
    return (ms * HZ + 999u) / 1000u;
}

/* a key's place in the panel's bytes: group << 3 | bit */
static u32 wire(u32 code)
{
    static const u8 last[6] = {1, 0, 4, 5, 6, 7};             /* LEVEL, VOICE, ARP, PLUS, STACK, MINUS */
    return code <= 48u ? code - 1u : 48u + last[code - 49u];
}

static int down(u32 code)
{
    u32 w = wire(code);
    return PANEL_LAST[w >> 3] >> (w & 7u) & 1u;
}

/* one key's bit changed in what the panel last said, through the OS's own routine: a key the user holds stays held */
static void key(u32 code, u32 on)
{
    u32 w = wire(code), b = 1u << (w & 7u), sr = irq_off();
    u32 m = PANEL_LAST[w >> 3];
    PANEL_KEYS(w >> 3, on ? m | b : m & ~b);
    irq_on(sr);
    held[code] = (u8)on;
}

/* with FUNC, unless flags has 1: the page keys, the arrows, PLAY, STOP, PAGE and the knobs' push. Not YES, NO, PRESET, RECORD, PTN, SONG, TRK, the
 * trigs: save, copy, clear, paste */
static int func_ok(u32 c)
{
    return (c >= 1u && c <= 6u) || c == 11u || (c >= 13u && c <= 15u) || (c >= 20u && c <= 22u) || (c >= 41u && c <= 48u);
}

static int refused(u32 code)
{
    u32 c;
    if (flags & 1u)
        return 0;
    if (code == SETTINGS)
        return 1;
    if (code != FUNC)
        return down(FUNC) && !func_ok(code);
    for (c = 1; c < CODES; c++)
        if (c != FUNC && held[c] && !func_ok(c))
            return 1;
    return 0;
}

static void play(u32 k)
{
    u32 code = ev_code[k], sr;
    if (ev_kind[k] == 1) {
        if (refused(code))
            return;
        if (!held[code])
            key(code, 1);
        up_at[code] = now + ticks(ev_val[k]);
    } else if (ev_kind[k] == 3) {
        if (held[code])
            key(code, 0);
    } else {
        turned[code] = now | 1u;
        if (code == 8u)                                       /* LEVEL is 9 in a menu */
            turned[9] = now | 1u;
        sr = irq_off();
        PANEL_KNOB(code, (int)(short)ev_val[k]);
        irq_on(sr);
    }
}

/* the OS's knob step (state, knob, steps, table, pushed), hooks.s. After a pause it takes the first turns for a nudge and drops them
 * (a rest that grows to 48, at state + 32 + 20 x knob + 16): a computer's turn, all of it in one message, moved nothing */
extern int rm_knob_os(u8 *state, u32 knob, int steps, const void *table, u32 pushed);
int rm_knob(u8 *state, u32 knob, int steps, const void *table, u32 pushed)
{
    if (armed && knob < 10u && turned[knob] && (int)(now - turned[knob]) < (int)TURN)      /* | 1 may be the next tick */
        *(volatile u32 *)(state + 48u + 20u * knob) = 0;
    return rm_knob_os(state, knob, steps, table, pushed);
}

static u8 keys_in(const u8 *e, u32 n, u8 **r)
{
    u32 m = n ? *e++ : 0, j, k, free = 0;
    if (!holds())
        return UNARMED;
    if (m < 1u || m > PEND || n < 1u + 6u * m)
        return ARGS;
    for (j = 0; j < m; j++) {                                 /* all are checked before one is taken */
        const u8 *x = e + 6u * j;
        u32 at = (u32)x[2] << 8 | x[3], val = (u32)x[4] << 8 | x[5];
        int v = (short)val;
        if (x[0] < 1u || x[0] > 3u || at > MAX_MS || (x[0] == 1u && (val < 1u || val > MAX_MS))
            || (x[0] == 2u ? x[1] > 8u || !v || v < -30 || v > 30 : x[1] < 1u || x[1] >= CODES)) {
            *(*r)++ = (u8)j;
            return ARGS;
        }
        if (x[0] == 1u && x[1] == SETTINGS && !(flags & 1u)) {
            *(*r)++ = (u8)j;
            return REFUSED;
        }
    }
    for (k = 0; k < PEND; k++)
        free += !ev_kind[k];
    if (free < m) {
        *(*r)++ = (u8)free;
        return BUSY;
    }
    for (j = k = 0; j < m; j++, e += 6) {
        while (ev_kind[k])
            k++;
        ev_code[k] = e[1];
        ev_val[k] = (u16)(e[4] << 8 | e[5]);
        ev_due[k] = now + ticks((u32)e[2] << 8 | e[3]);
        ev_order[k] = ev_next++;
        __asm__ volatile("" : : : "memory");
        ev_kind[k] = e[0];                                    /* last: from here on it is played */
    }
    mark(&used_at);
    *(*r)++ = (u8)m;
    *(*r)++ = (u8)(free - m);
    return OK;
}

/* ask -> a number; confirm it -> the keys */
static u8 arm(const u8 *a, u32 n, u8 **r)
{
    u8 st = OK;
    u32 sub = n ? a[0] : 255u;
    if (sub == 0) {
        nonce = ((now * 0x9e3779b1u) ^ (FRAMES << 7) ^ snap_hash) | 1u;
        mark(&nonce_at);
        *r = p32(*r, nonce);
    } else if (sub == 1u) {
        int good = n >= 10u && a[1] == 'A' && a[2] == 'R' && a[3] == 'M' && a[4] == '!' && nonce && gone(&nonce_at) <= 10u
                   && ((u32)a[5] << 24 | (u32)a[6] << 16 | (u32)a[7] << 8 | a[8]) == nonce;
        nonce = 0;                                            /* good for one try */
        if (good) {
            flags = a[9] & 1u;
            mark(&used_at);
            armed = 1;
        } else {
            st = REFUSED;
        }
    } else if (sub == 2u) {
        armed = 0;
    } else if (sub != 3u) {
        st = ARGS;
    } else if (holds()) {
        mark(&used_at);                                       /* a program that asks is still there */
    }
    *(*r)++ = (u8)holds();
    *(*r)++ = holds() ? (u8)flags : 0;
    *r = p32(*r, IDLE_S);
    return st;
}

/* ---- the screen inverted ---- */
/* the OS's sender of eight bytes to the panel (column, page, bytes), and its frame, the changed groups of it, to the panel: hooks.s */
extern void rm_glass_os(u32 column, u32 page, const u8 *p);
extern u32 rm_present_os(void);

void rm_glass(u32 column, u32 page, const u8 *p)
{
    u8 b[8];
    u32 k;
    if (inverted) {
        for (k = 0; k < 8u; k++)
            b[k] = (u8)~p[k];
        p = b;
    }
    rm_glass_os(column, page, p);
}

u32 rm_present(void)
{
    if (armed == inverted)
        return rm_present_os();
    inverted = armed;
    return PANEL_WHOLE();
}

/* the frames, 30 a second */
void rm_tick(void *ctrl)
{
    static u8 begun;
    u32 k, c, best;
    now++;
    if (!begun) {
        begun = 1;
        if (START_MENU & 2u) {                                /* this start was a FACTORY RESET */
            save(0);
            if (mt_shared.reset)
                mt_shared.reset();
        }
    }
    if (mt_shared.write && (k = mt_shared.write()))
        save(k == 1u);
    if (!holds())
        armed = 0;
    for (c = 1; c < CODES; c++)
        if (held[c] && (!armed || (int)(now - up_at[c]) >= 0))
            key(c, 0);
    for (;;) {                                                /* what is due, the earliest first, then as it came: 16 at most */
        for (best = PEND, k = 0; k < PEND; k++) {
            if (!armed)
                ev_kind[k] = 0;
            if (ev_kind[k] && (int)(now - ev_due[k]) >= 0
                && (best == PEND || (int)(ev_due[k] - ev_due[best]) < 0
                    || (ev_due[k] == ev_due[best] && (int)(ev_order[k] - ev_order[best]) < 0)))
                best = k;
        }
        if (best == PEND)
            break;
        play(best);
        ev_kind[best] = 0;
    }
    if (armed != inverted)
        *((volatile u8 *)ctrl + 0x20) = 1;                    /* draw the screen again */
}

static u32 unpack(const u8 *p, u32 n)
{
    u32 i, k, r = 0;
    for (i = 0; i < n; i += 8u)
        for (k = 1; k < 8u && i + k < n && r < RQ_MAX; k++)
            rq[r++] = (u8)(p[i + k] | (p[i] << k & 0x80));
    return r;
}

static void answer(u32 n)
{
    static const u8 head[6] = {0xf0, 0x00, 0x20, 0x3c, 0x7d, 0x01};
    u32 i, k, o = 6;
    for (i = 0; i < 6u; i++)
        out[i] = head[i];
    for (i = 0; i < n; i += 7u) {
        u8 *top = &out[o++];
        *top = 0;
        for (k = 0; k < 7u && i + k < n; k++) {
            *top |= (u8)(rp[i + k] >> 7 << (6u - k));
            out[o++] = rp[i + k] & 0x7f;
        }
    }
    out[o++] = 0xf7;
    usb_send(out, o);
}

/* every F0 message, before Digiwerk's and the OS's own look at it; they still get it */
void rm_rx(const u8 *msg, u32 len, u32 source)
{
    static const char label[16] = "digiwerk-remote";
    u8 *r = rp + 4, st = OK;
    u32 n, k, cmd, sub, on = is_on();
    if ((source != 2u && source != 4u) || len < 11u || len > 7u + (RQ_MAX + 6u) / 7u * 8u || msg[1] != 0 || msg[2] != 0x20
        || msg[3] != 0x3c || msg[4] != 0x7d || msg[5] != 1 || msg[len - 1u] != 0xf7)
        return;
    n = unpack(msg + 6, len - 7u);
    if (n < 3u)
        return;
    cmd = rq[2];
    n -= 3u;
    sub = n ? rq[3] : 255u;
    if (!on && cmd != 33u && cmd != 38u && !(cmd == 41u && (sub == 2u || sub == 3u))) {
        st = OFF;
    } else if (cmd == 33u) {                                  /* INFO: also with OFF, so that a tool can say what to switch on */
        r = p32(r, 0x44544231u);
        r = p32(r, 0x00010112u);                              /* protocol 1, OS 1.12 */
        r = p32(r, CAPS);
        r = p32(r, 0x00804000u | SCREEN_N / CHUNK);           /* no switches, 128 x 64, 8 chunks */
        for (k = 0; k < 16u; k++)
            *r++ = (u8)label[k];
        r = p32(r, HZ);
        *r++ = (u8)on;
    } else if (cmd == 38u) {                                  /* STATE */
        r = p32(r, FRAMES);
        r = p32(r, now);
        r = p32(r, HZ);
        for (k = 0; k < 77u; k++)                             /* what this build does not tell is 0 */
            r[k] = 0;
        k = holds() ? IDLE_S - gone(&used_at) : 0;
        r[0] = (u8)holds();
        r[1] = r[0] ? (u8)flags : 0;
        r[2] = (u8)(k >> 8);
        r[3] = (u8)k;
        for (k = 1; k < CODES; k++)
            if (held[k])                                      /* two words: keys 1 to 32, 33 to 54 */
                r[4u + ((k - 1u) >> 5 << 2) + 3u - ((k - 1u) >> 3 & 3u)] |= (u8)(1u << ((k - 1u) & 7u));
        for (k = 0; k < PEND; k++)
            r[12] += ev_kind[k] != 0;
        for (k = 0; k < 7u; k++)                              /* the keys that are down */
            r[13u + k] = PANEL_LAST[k];
        for (k = 0; k < 16u; k++)                             /* the tracks' machines */
            r[20u + k] = (u32)KIT >= 0x40000000u && (u32)KIT < 0x47ff0000u ? KIT[52u + 1163u * k + 222u] : 0xff;
        p32(r + 68, (u32)FB_FRONT);
        p32(r + 72, (u32)FB_BACK);
        r[76] = (u8)inverted;
        r += 77;
    } else if (cmd == 40u) {                                  /* SCREEN: flags (1 the frame being drawn, 2 a new one), chunk or 255 */
        k = n >= 2u ? rq[4] : 254u;
        if (sub > 3u || (k >= SCREEN_N / CHUNK && k != 255u)) {
            st = ARGS;
        } else {
            if (sub & 2u || !snap_seq || snap_which != (sub & 1u))
                take(sub & 1u);
            *r++ = (u8)k;
            *r++ = SCREEN_N / CHUNK;
            *r++ = snap_tries;
            *r++ = snap_ok;
            r = p32(r, snap_seq);
            r = p32(r, snap_hash);
            if (k != 255u)
                for (n = 0; n < CHUNK; n++)
                    *r++ = snap[k * CHUNK + n];
        }
    } else if (cmd == 41u) {
        st = arm(rq + 3, n, &r);
    } else if (cmd == 42u) {
        st = keys_in(rq + 3, n, &r);
    } else {
        st = ARGS;
    }
    rp[0] = rq[0];
    rp[1] = rq[1];
    rp[2] = (u8)(cmd | 0x80u);
    rp[3] = st;
    answer((u32)(r - rp));
}

/* ---- the row in USB CONFIG, by core's core_additem: the callbacks' first argument points at the menu ---- */
extern void core_additem(void *menu, const void *const row[4]);
extern void rm_label(void);                                   /* hooks.s: "REMOTE CONTROL" */

static void row_yes(void **menu)
{
    set(!is_on());
    INVALIDATE((char *)*menu + 0x38);
}

static void row_draw(void **none, void *item, void *bmp, int x, int y)
{
    (void)none;
    (void)item;
    BLIT(bmp, BOXES + (is_on() ? 28 : 0), x + 11, y, 0);
}

static void row_turn(void **menu, void *item, int steps)
{
    (void)item;
    if (steps)
        set(steps > 0);
    INVALIDATE((char *)*menu + 0x38);
}

void rm_usb_row(void *menu)
{
    static const void *const row[4] = {(const void *)rm_label, (const void *)row_yes, (const void *)row_draw, (const void *)row_turn};
    core_additem(menu, row);
}
