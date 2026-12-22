/* PS1.XOA (GPL-2.0): the whole machine kept, and taken up again where it was (ps1.h), since 18 December 2026 (the
 * user's "le système de reprise comme pour NES et SNES").
 *
 * A state: a head of HEAD words, then four pieces, each packed: the machine's own state (struct ps1 as it is in
 * memory, its pointers put to 0: a state is taken up by the same program on the same console, which its head checks),
 * its main memory, its picture's memory, its sound's memory. The head: "PS1S", the version of this layout, a word
 * that shows the byte order, the machine's size, the disc's sectors, each piece's size before and after packing, and
 * a sum (Adler-32) of everything after the head, checked before anything is changed.
 *
 * The packing: sequences, each a token (its literals' count in the high four bits, its match's length less 4 in the
 * low four; 15: the rest follows in bytes, 255 meaning that more follows again), its literals, then (but for the
 * last sequence, which may end the piece after its literals) the match: how far back (two bytes, the low first, 1 to
 * 65535) and the rest of its length if any. The layout of LZ4's blocks; this is its own code. Read a byte at a time:
 * no word is read where it may not be aligned. */
#include "ps1.h"

#define VERSION 2u                              /* 2: with the film decoder (18 December 2026); 1 refused. */
#define MAGIC_WORD 0x50533153u                  /* "PS1S" */
#define ORDER 0x01020304u
#define PIECES 4u
#define BAD 0xffffffffu
enum { MAGIC, LAYOUT, BYTES_ORDER, MACHINE, SECTORS, SIZE0, PACKED0 = SIZE0 + PIECES, SUM = PACKED0 + PIECES, HEAD };

static struct ps1 copy;                         /* The machine's state, as kept: one at a time. */

static u32 read32(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }

/* A count's rest after its token's 15: 255s, then what is left. The place after it, or BAD past `room`. */
static u32 put_rest(u8 *out, u32 at, u32 room, u32 rest) {
    while (rest >= 255u) {
        if (at >= room) return BAD;
        out[at++] = 255u;
        rest -= 255u;
    }
    if (at >= room) return BAD;
    out[at++] = (u8)rest;
    return at;
}

/* A sequence: `count` literals, then a match (`length` 0: none, the last sequence). */
static u32 sequence(u8 *out, u32 at, u32 room, const u8 *literals, u32 count, u32 distance, u32 length) {
    u32 token = (count < 15u ? count : 15u) << 4;
    if (length) token |= length - 4u < 15u ? length - 4u : 15u;
    if (at >= room) return BAD;
    out[at++] = (u8)token;
    if (count >= 15u && (at = put_rest(out, at, room, count - 15u)) == BAD) return BAD;
    if (count > room - at) return BAD;
    for (u32 i = 0; i < count; ++i) out[at++] = literals[i];
    if (!length) return at;
    if (room - at < 2u) return BAD;
    out[at++] = (u8)distance;
    out[at++] = (u8)(distance >> 8);
    if (length - 4u >= 15u) return put_rest(out, at, room, length - 4u - 15u);
    return at;
}

u32 ps1_pack(const u8 *in, u32 n, u8 *out, u32 room, u32 *table) {
    u32 ip = 0, anchor = 0, at = 0;
    if (!in || !out || !table || !n) return 0;
    for (u32 i = 0; i < PS1_STATE_TABLE; ++i) table[i] = 0;    /* A place + 1 for each hash of four bytes. */
    while (n >= 4u && ip <= n - 4u) {
        u32 v = read32(in + ip), h = (v * 2654435761u) >> 16, ref = table[h];
        table[h] = ip + 1u;
        if (ref && ip - (ref - 1u) <= 65535u && read32(in + ref - 1u) == v) {
            u32 from = ref - 1u, length = 4u;
            while (ip + length < n && in[from + length] == in[ip + length]) ++length;
            at = sequence(out, at, room, in + anchor, ip - anchor, ip - from, length);
            if (at == BAD) return 0;
            ip += length;
            anchor = ip;
        } else {
            ++ip;
        }
    }
    if (anchor < n && (at = sequence(out, at, room, in + anchor, n - anchor, 0, 0)) == BAD) return 0;
    return at;
}

u32 ps1_unpack(const u8 *in, u32 n, u8 *out, u32 room) {
    u32 ip = 0, at = 0;
    if (!in || !out) return BAD;
    while (ip < n) {
        u32 token = in[ip++], count = token >> 4, length = token & 15u, distance, more;
        if (count == 15u) {
            do {
                if (ip >= n) return BAD;
                more = in[ip++];
                count += more;
            } while (more == 255u);
        }
        if (count > n - ip || count > room - at) return BAD;
        for (u32 i = 0; i < count; ++i) out[at++] = in[ip++];
        if (ip == n) break;                             /* The last sequence: its literals alone. */
        if (n - ip < 2u) return BAD;
        distance = (u32)in[ip] | (u32)in[ip + 1u] << 8;
        ip += 2u;
        if (!distance || distance > at) return BAD;
        if (length == 15u) {
            do {
                if (ip >= n) return BAD;
                more = in[ip++];
                length += more;
            } while (more == 255u);
        }
        length += 4u;
        if (length > room - at) return BAD;
        for (u32 i = 0; i < length; ++i, ++at) out[at] = out[at - distance];
    }
    return at;
}

static u32 adler(const u8 *p, u32 n) {
    u32 a = 1, b = 0;
    while (n) {
        u32 k = n < 5552u ? n : 5552u;
        n -= k;
        while (k--) {
            a += *p++;
            b += a;
        }
        a %= 65521u;
        b %= 65521u;
    }
    return (b << 16) | a;
}

static void sizes(u32 size[PIECES]) {
    size[0] = (u32)sizeof(struct ps1);
    size[1] = PS1_RAM_BYTES;
    size[2] = PS1_VRAM_WORDS * 2u;
    size[3] = PS1_SOUND_BYTES;
}

u32 ps1_state_save(const struct ps1 *p, u8 *out, u32 room, u32 *table) {
    const u8 *from[PIECES];
    u32 size[PIECES], *head = (u32 *)out, at = HEAD * 4u;
    if (!p || !out || !table || ((u32)(__SIZE_TYPE__)out & 3u) || room < HEAD * 4u) return 0;
    if (p->gpu.queued || !p->ram || !p->gpu.vram || !p->spu.ram) return 0;     /* Not whole: nothing kept. */
    copy = *p;
    copy.ram = copy.bios = 0;                           /* What the caller gives: never kept. */
    copy.gpu.vram = 0;
    copy.gpu.queue = 0;
    copy.gpu.flush = 0;
    copy.gpu.host = 0;
    copy.disc.host = 0;
    copy.disc.read = 0;
    copy.sio.card[0] = copy.sio.card[1] = 0;
    copy.spu.ram = 0;
    copy.rec = 0;
    copy.code_words = 0;
    sizes(size);
    from[0] = (const u8 *)&copy;
    from[1] = p->ram;
    from[2] = (const u8 *)p->gpu.vram;
    from[3] = p->spu.ram;
    for (u32 k = 0; k < PIECES; ++k) {
        u32 n = ps1_pack(from[k], size[k], out + at, room - at, table);
        if (!n) return 0;
        head[SIZE0 + k] = size[k];
        head[PACKED0 + k] = n;
        at += n;
    }
    head[MAGIC] = MAGIC_WORD;
    head[LAYOUT] = VERSION;
    head[BYTES_ORDER] = ORDER;
    head[MACHINE] = (u32)sizeof(struct ps1);
    head[SECTORS] = p->disc.present ? p->disc.sectors : 0u;
    head[SUM] = adler(out + HEAD * 4u, at - HEAD * 4u);
    return at;
}

u32 ps1_state_load(struct ps1 *p, const u8 *in, u32 bytes) {
    const u32 *head = (const u32 *)in;
    u8 *to[PIECES];
    u32 size[PIECES], at = HEAD * 4u, total = 0;
    if (!p || !in || ((u32)(__SIZE_TYPE__)in & 3u) || bytes < HEAD * 4u) return 0;
    if (head[MAGIC] != MAGIC_WORD || head[LAYOUT] != VERSION || head[BYTES_ORDER] != ORDER
        || head[MACHINE] != (u32)sizeof(struct ps1) || head[SECTORS] != (p->disc.present ? p->disc.sectors : 0u))
        return 0;
    if (!p->ram || !p->gpu.vram || !p->spu.ram) return 0;
    sizes(size);
    for (u32 k = 0; k < PIECES; ++k) {
        if (head[SIZE0 + k] != size[k] || head[PACKED0 + k] > bytes - HEAD * 4u - total) return 0;
        total += head[PACKED0 + k];
    }
    if (total != bytes - HEAD * 4u || adler(in + HEAD * 4u, total) != head[SUM]) return 0;
    to[0] = (u8 *)&copy;
    to[1] = p->ram;
    to[2] = (u8 *)p->gpu.vram;
    to[3] = p->spu.ram;
    for (u32 k = 0; k < PIECES; ++k) {                  /* The machine's own state first: nothing written if it */
        if (ps1_unpack(in + at, head[PACKED0 + k], to[k], size[k]) != size[k]) return 0;     /* is not right. */
        at += head[PACKED0 + k];
    }
    {
        /* What the caller gave stays: its memories, its picture's queue and threads, the disc, the pads, the cards,
         * the recompiler; the settings of the trials. */
        u8 *ram = p->ram, *bios = p->bios, *sound = p->spu.ram, *cards[2], *code_words = p->code_words;
        u16 *vram = p->gpu.vram;
        u32 *queue = p->gpu.queue, queue_most = p->gpu.queue_most, defer = p->gpu.defer, band = p->gpu.band;
        u32 bands = p->gpu.bands, buttons[2], plugged[2], spin_off = p->spin_off, post_stops = p->post_stops;
        void (*flush)(void *) = p->gpu.flush;
        void *host = p->gpu.host;
        struct ps1_disc disc = p->disc;
        struct ps1_rec *rec = p->rec;
        for (u32 k = 0; k < 2u; ++k) {
            cards[k] = p->sio.card[k];
            buttons[k] = p->sio.buttons[k];
            plugged[k] = p->sio.plugged[k];
        }
        *p = copy;
        p->ram = ram;
        p->bios = bios;
        p->spu.ram = sound;
        p->code_words = code_words;
        p->gpu.vram = vram;
        p->gpu.queue = queue;
        p->gpu.queue_most = queue_most;
        p->gpu.queued = p->gpu.dirty = 0;
        p->gpu.defer = defer;
        p->gpu.band = band;
        p->gpu.bands = bands;
        p->gpu.flush = flush;
        p->gpu.host = host;
        p->disc = disc;
        p->rec = rec;
        p->spin_off = spin_off;
        p->post_stops = post_stops;
        for (u32 k = 0; k < 2u; ++k) {
            p->sio.card[k] = cards[k];
            p->sio.buttons[k] = buttons[k];
            p->sio.plugged[k] = plugged[k];
        }
    }
    ps1_rec_forget(p);
    return 1;
}
