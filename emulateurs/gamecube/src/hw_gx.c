/* GC.XOA (GPL-2.0): the graphics processor as the processor sees it: CP and PE registers, the FIFO the gather pipe
 * fills, and its commands read, kept and counted (nothing is drawn in this step).
 *
 * The gather pipe's 32-byte bursts go to MEM1 at the PI's FIFO write pointer, which goes back to the FIFO's base
 * after the packet at the end's address (the end rounded down to 32 bytes; the SDK's FIFOs end 4 bytes before their
 * last byte: a ring of the FIFO's whole size). While the CP's control register links the FIFO to the graphics
 * processor (GP read enable and link enable), the burst is also read at once as commands: the registers they load
 * are kept (CP's VCD and VAT, XF, BP), draws are counted with their vertices (each vertex's size from VCD and VAT),
 * display lists called are read from MEM1, the PE's tokens and "draw done" answer with their interrupts, and a copy
 * of the EFB to the XFB fills its destination with the clear colour (the screen then shows it).
 *
 * Unlinked, the bursts are not the GP's (a display list being built, or the "multi-buffer" mode where the processor
 * fills another FIFO): the GP reads its own FIFO, the CP's base, end, write and read pointers (0x20 to 0x3A), as the
 * program set them while its reading was off (GXSetGPFifo writes them, then turns reading on): each time the
 * control register starts it reading, or changes its link while it reads, every packet from the read pointer to the
 * write pointer is read at once (wrapping after the packet at the end's address, as the PI does), then the read
 * pointer is the write pointer and the distance 0. When a link ends, the GP had read everything the processor wrote:
 * both pointers are the PI's write pointer then.
 *
 * A reader (struct gc_gx_parser) keeps a command cut anywhere between two bursts: its state is one of the codes
 * below, `head` the command's bytes so far (the opcode first), `want` their number, `left` the vertex bytes to
 * skip or the XF words to come, `address` the next XF word's place. */
#include "gc.h"

enum { READ_OPCODE = 0, READ_ARGUMENTS = 1, READ_SKIP = 2, READ_XF = 3 };

#define CP_READ 0x01u                   /* CP control: GP read enable */
#define CP_LINK 0x10u                   /*   link enable (the GP reads what the processor writes, as it comes) */
#define CP_LINKED (CP_READ | CP_LINK)
#define GP_PACKET 0x03FFFFE0u           /* a FIFO's pointer: 26 bits, in 32-byte packets */
#define PE_TOKEN_ON 0x1u                /* PE 0x0A */
#define PE_FINISH_ON 0x2u
#define PE_TOKEN 0x4u
#define PE_FINISH 0x8u
#define GP_ADDRESS 0x03FFFFFFu          /* the 26 address bits the graphics processor sees */

static void pe_lines(struct gc *g) {
    u32 c = g->gx.pe[0x0Au >> 1];
    gc_pi_set(g, GC_INT_PE_TOKEN, (c & PE_TOKEN) && (c & PE_TOKEN_ON));
    gc_pi_set(g, GC_INT_PE_FINISH, (c & PE_FINISH) && (c & PE_FINISH_ON));
}

void gc_gx_reset(struct gc *g) {
    __builtin_memset(&g->gx, 0, sizeof(g->gx));
    g->gx.cp[0] = 0x000C;
    g->gx.bp_mask = 0xFFFFFFu;
    pe_lines(g);
}

/* ---- the registers ---- */

u32 gc_cp_read16(struct gc *g, u32 offset) {
    const struct gc_gx *x = &g->gx;
    offset &= 0x7Eu;
    if (offset == 0x00u) return 0x000Cu;                /* GP idle for reading and for commands; never a fault */
    if ((x->cp[1] & CP_LINKED) == CP_LINKED) {          /* linked: the FIFO's pointers are the PI's */
        u32 wp = g->pi.fifo_wp & GP_PACKET;
        switch (offset) {
        case 0x30: case 0x32: return 0;                 /* distance: everything already read */
        case 0x34: case 0x38: return wp & 0xFFFFu;      /* write and read pointers, low half first */
        case 0x36: case 0x3A: return wp >> 16;
        default: break;
        }
    }
    return x->cp[offset >> 1];
}

/* A pair of CP registers (its low half at `offset`, its high half next) as one value, and back. */
static u32 cp_pair(const struct gc_gx *x, u32 offset) {
    return (u32)x->cp[offset >> 1] | ((u32)x->cp[(offset >> 1) + 1u] << 16);
}

static void cp_pair_set(struct gc_gx *x, u32 offset, u32 value) {
    x->cp[offset >> 1] = (u16)value;
    x->cp[(offset >> 1) + 1u] = (u16)(value >> 16);
}

/* The GP reads its own FIFO (CP 0x20 base, 0x24 end, 0x34 write pointer, 0x38 read pointer) from the read pointer to
 * the write pointer: each packet that lies in MEM1 goes to the commands' reader, and the pointer goes back to the base
 * after the packet at the end's address. Once round the FIFO at most (never more packets than MEM1 holds), whatever
 * the pointers say; a FIFO whose end is below its base gives nothing. Then the read pointer is the write pointer and
 * the distance (0x30) 0: nothing is left to read. */
static void gp_read(struct gc *g) {
    struct gc_gx *x = &g->gx;
    u32 base = cp_pair(x, 0x20) & GP_PACKET, end = cp_pair(x, 0x24) & GP_PACKET;
    u32 wp = cp_pair(x, 0x34) & GP_PACKET, rp = cp_pair(x, 0x38) & GP_PACKET, t = gc_clock(g);
    if (end >= base && rp != wp) {
        u32 most = (end - base) / 32u + 2u;
        if (most > GC_MEM1_BYTES / 32u + 1u) most = GC_MEM1_BYTES / 32u + 1u;
        for (u32 n = 0; rp != wp && n < most; ++n) {
            const u8 *p = gc_mem1(g, rp, 32);
            if (p) gc_gx_feed(g, p, 32);
            rp = rp >= end ? base : rp + 32u;
        }
    }
    cp_pair_set(x, 0x38, wp);
    cp_pair_set(x, 0x30, 0);
    if (g->host.clock) g->spent[GC_SPENT_GX] += gc_clock(g) - t;
}

void gc_cp_write16(struct gc *g, u32 offset, u32 value) {
    struct gc_gx *x = &g->gx;
    u32 was;
    offset &= 0x7Eu;
    if (offset == 0x00u || offset == 0x04u) return;     /* the status (read only), the clear (nothing to clear) */
    was = x->cp[0x02u >> 1];
    x->cp[offset >> 1] = (u16)value;
    if (offset != 0x02u) return;
    if ((was & CP_LINKED) == CP_LINKED && (value & CP_LINKED) != CP_LINKED) {
        u32 wp = g->pi.fifo_wp & GP_PACKET;             /* a link ends: the GP had read all the processor wrote */
        cp_pair_set(x, 0x34, wp);
        cp_pair_set(x, 0x38, wp);
        cp_pair_set(x, 0x30, 0);
    }
    if ((value & CP_READ) && (!(was & CP_READ) || ((was ^ value) & CP_LINK))) gp_read(g);
}

u32 gc_pe_read16(struct gc *g, u32 offset) {
    offset &= 0x3Eu;
    if (offset == 0x0Eu) return g->gx.token & 0xFFFFu;
    return g->gx.pe[offset >> 1];
}

void gc_pe_write16(struct gc *g, u32 offset, u32 value) {
    struct gc_gx *x = &g->gx;
    offset &= 0x3Eu;
    value &= 0xFFFFu;
    if (offset == 0x0Au) {
        u32 c = x->pe[0x0Au >> 1];
        c &= ~(value & (PE_TOKEN | PE_FINISH));         /* the two status bits: a 1 clears */
        c = (c & (PE_TOKEN | PE_FINISH)) | (value & ~(u32)(PE_TOKEN | PE_FINISH));
        x->pe[0x0Au >> 1] = (u16)c;
        pe_lines(g);
        return;
    }
    x->pe[offset >> 1] = (u16)value;
}

/* ---- the commands' effects ---- */

static void cp_load(struct gc *g, u32 address, u32 value) {
    address &= 0xFFu;
    if ((address & 0xF0u) == 0x50u) address = 0x50u;   /* VCD low */
    else if ((address & 0xF0u) == 0x60u) address = 0x60u;                  /* VCD high */
    g->gx.cpr[address] = value;
}

static void xf_word(struct gc *g, u32 address, u32 value) {
    if (address < 0x800u) g->gx.xf[address] = value;
    else if (address - 0x1000u < 0x60u) g->gx.xfr[address - 0x1000u] = value;
}

/* LOAD_INDX_A to D (n 0 to 3): words of an array in MEM1 (arrays 12 + n) into XF memory. */
static void index_load(struct gc *g, u32 n, u32 word) {
    const struct gc_gx *x = &g->gx;
    u32 index = word >> 16, count = ((word >> 12) & 0xFu) + 1u, to = word & 0xFFFu;
    u32 at = (x->cpr[0xA0u + 12u + n] & GP_ADDRESS) + index * x->cpr[0xB0u + 12u + n];
    for (u32 k = 0; k < count; ++k) {
        const u8 *p = gc_mem1(g, at + 4u * k, 4);
        if (p && to + k < 0x800u) g->gx.xf[to + k] = gc_be32(p);
    }
}

/* A copy of the EFB to the XFB: its destination filled with the clear colour (YUV 4:2:2, BT.601). */
static void xfb_fill(struct gc *g) {
    const u32 *bp = g->gx.bp;
    u32 width = ((bp[0x4A] & 0x3FFu) + 2u) & ~1u, lines = ((bp[0x4A] >> 10) & 0x3FFu) + 1u;
    u32 to = (bp[0x4B] & 0xFFFFFFu) << 5, stride = (bp[0x4D] & 0x3FFu) << 5;
    u32 r = bp[0x4F] & 0xFFu, gr = (bp[0x50] >> 8) & 0xFFu, b = bp[0x50] & 0xFFu;
    u32 y = ((66u * r + 129u * gr + 25u * b + 128u) >> 8) + 16u;
    u32 u = (112u * b + 128u + 32768u - 38u * r - 74u * gr) >> 8;
    u32 v = (112u * r + 128u + 32768u - 94u * gr - 18u * b) >> 8;
    u32 pair = (y << 24) | (u << 16) | (y << 8) | v;
    for (u32 line = 0; line < lines; ++line) {
        u8 *p = gc_mem1(g, to + line * stride, width * 2u);
        if (!p) continue;                               /* only whole lines inside MEM1 */
        for (u32 i = 0; i < width / 2u; ++i) gc_put_be32(p + 4u * i, pair);
    }
}

static void bp_load(struct gc *g, u32 word) {
    struct gc_gx *x = &g->gx;
    u32 r = word >> 24, v = word & 0xFFFFFFu;
    if (r == 0xFEu) {                                   /* the mask of the next write */
        x->bp[0xFE] = v;
        x->bp_mask = v;
        return;
    }
    x->bp[r] = (x->bp[r] & ~x->bp_mask) | (v & x->bp_mask);
    x->bp_mask = 0xFFFFFFu;
    switch (r) {
    case 0x45:                                          /* draw done */
        x->pe[0x0Au >> 1] |= PE_FINISH;
        x->finishes++;
        pe_lines(g);
        break;
    case 0x47:                                          /* a token, no interrupt */
        x->token = x->bp[0x47] & 0xFFFFu;
        x->tokens++;
        break;
    case 0x48:                                          /* a token with its interrupt */
        x->token = x->bp[0x48] & 0xFFFFu;
        x->tokens++;
        x->pe[0x0Au >> 1] |= PE_TOKEN;
        pe_lines(g);
        break;
    case 0x52:                                          /* an EFB copy: to the XFB (bit 14) or a texture */
        if (x->bp[0x52] & 0x4000u) {
            x->xfb_copies++;
            xfb_fill(g);
        } else {
            x->copies++;
        }
        break;
    default: break;
    }
}

/* ---- the readers ---- */

static void opcode(struct gc *g, struct gc_gx_parser *r, u32 op) {
    struct gc_gx *x = &g->gx;
    x->trail[x->commands & 31u] = (u8)op;
    x->commands++;
    r->head[0] = (u8)op;
    r->have = 1;
    r->want = 0;
    switch (op) {
    case 0x00: case 0x44: x->nops++; return;
    case 0x48: return;                                  /* invalidate the vertex cache */
    case 0x08: x->cp_loads++; r->want = 6; break;      /* address byte, 4-byte value */
    case 0x10: x->xf_loads++; r->want = 5; break;      /* 4-byte header, then its words */
    case 0x20: case 0x28: case 0x30: case 0x38: x->index_loads++; r->want = 5; break;
    case 0x40: r->want = 9; break;                      /* address, size (counted as a list in gc_gx_list) */
    case 0x61: x->bp_loads++; r->want = 5; break;
    default:
        if (op >= 0x80u && op < 0xC0u) {               /* a draw: 2-byte vertex count, then the vertices */
            x->draws++;
            r->want = 3;
            break;
        }
        x->unknown++;
        return;
    }
    r->state = READ_ARGUMENTS;
}

static void command(struct gc *g, struct gc_gx_parser *r, u32 in_list) {
    const u8 *h = r->head;
    u32 op = h[0];
    r->state = READ_OPCODE;
    switch (op) {
    case 0x08: cp_load(g, h[1], gc_be32(h + 2)); break;
    case 0x10: {
        u32 w = gc_be32(h + 1);
        r->left = ((w >> 16) & 0xFu) + 1u;
        r->address = w & 0xFFFFu;
        r->have = 0;
        r->state = READ_XF;
        break;
    }
    case 0x20: case 0x28: case 0x30: case 0x38: index_load(g, (op - 0x20u) >> 3, gc_be32(h + 1)); break;
    case 0x40:
        if (in_list) g->gx.lists++;                     /* lists do not nest: counted, not read */
        else gc_gx_list(g, gc_be32(h + 1) & GP_ADDRESS, gc_be32(h + 5));
        break;
    case 0x61: bp_load(g, gc_be32(h + 1)); break;
    default: {                                          /* a draw */
        u32 count = gc_be16(h + 1);
        g->gx.vertices += count;
        r->left = count * gc_gx_vertex_bytes(g, op & 7u);
        if (r->left) r->state = READ_SKIP;
        break;
    }
    }
}

static void parse(struct gc *g, struct gc_gx_parser *r, const u8 *p, u32 n, u32 in_list) {
    while (n) {
        switch (r->state) {
        case READ_SKIP: {
            u32 k = r->left < n ? r->left : n;
            p += k;
            n -= k;
            r->left -= k;
            if (!r->left) r->state = READ_OPCODE;
            break;
        }
        case READ_XF:
            r->head[r->have & 3u] = *p++;
            n--;
            if (++r->have >= 4u) {
                xf_word(g, r->address++, gc_be32(r->head));
                r->have = 0;
                if (!--r->left) r->state = READ_OPCODE;
            }
            break;
        case READ_ARGUMENTS: {
            u32 k = r->want - r->have;
            if (r->want > sizeof(r->head) || r->have >= r->want) {   /* never: a reader in a state of its own */
                r->state = READ_OPCODE;
                break;
            }
            if (k > n) k = n;
            for (u32 i = 0; i < k; ++i) r->head[r->have + i] = p[i];
            r->have += k;
            p += k;
            n -= k;
            if (r->have == r->want) command(g, r, in_list);
            break;
        }
        default:
            r->state = READ_OPCODE;
            opcode(g, r, *p++);
            n--;
            break;
        }
    }
}

void gc_gx_feed(struct gc *g, const u8 *bytes, u32 n) { parse(g, &g->gx.fifo, bytes, n, 0); }

void gc_gx_list(struct gc *g, u32 physical, u32 bytes) {
    struct gc_gx_parser *r = &g->gx.list;
    g->gx.lists++;
    __builtin_memset(r, 0, sizeof(*r));
    if (physical >= GC_MEM1_BYTES) return;
    if (bytes > GC_MEM1_BYTES - physical) bytes = GC_MEM1_BYTES - physical;
    parse(g, r, g->mem1 + physical, bytes, 1);
}

void gc_fifo_burst(struct gc *g, const u8 *burst) {
    struct gc_pi *pi = &g->pi;
    u32 at = pi->fifo_wp & GP_PACKET;
    u8 *p = gc_mem1(g, at, 32);
    if (p) __builtin_memcpy(p, burst, 32);
    /* the packet at the end's address written, the pointer goes back to the base (and says it did) */
    if (at >= (pi->fifo_end & GP_PACKET)) pi->fifo_wp = (pi->fifo_base & GP_PACKET) | GC_PI_FIFO_WRAP;
    else pi->fifo_wp = ((at + 32u) & GP_PACKET) | (pi->fifo_wp & GC_PI_FIFO_WRAP);
    g->gx.bytes += 32u;
    if ((g->gx.cp[1] & CP_LINKED) != CP_LINKED) return; /* a display list being built: nothing read now */
    if (g->host.clock) {
        u32 t = gc_clock(g);
        gc_gx_feed(g, burst, 32);
        g->spent[GC_SPENT_GX] += gc_clock(g) - t;
    } else {
        gc_gx_feed(g, burst, 32);
    }
}

/* ---- a vertex's bytes, from VCD (CP 0x50, 0x60) and the format's VAT (CP 0x70, 0x80, 0x90 + vat) ---- */

static u32 component(u32 format) { return format < 2u ? 1u : format < 4u ? 2u : 4u; }

static u32 indexed(u32 mode) { return mode == 2u ? 1u : mode == 3u ? 2u : 0u; }

u32 gc_gx_vertex_bytes(const struct gc *g, u32 vat) {
    static const u8 colour[8] = {2, 3, 4, 2, 3, 4, 4, 4};
    static const u8 texture[8][3] = {   /* each coordinate: its VAT word (0 A, 1 B, 2 C), components bit, format */
        {0, 21, 22}, {1, 0, 1}, {1, 9, 10}, {1, 18, 19}, {1, 27, 28}, {2, 5, 6}, {2, 14, 15}, {2, 23, 24}};
    const u32 *c = g->gx.cpr;
    u32 low = c[0x50], high = c[0x60], word[3], size = 0, mode;
    vat &= 7u;
    word[0] = c[0x70u + vat];
    word[1] = c[0x80u + vat];
    word[2] = c[0x90u + vat];
    for (u32 i = 0; i < 9u; ++i) size += (low >> i) & 1u;                 /* matrix indices */
    mode = (low >> 9) & 3u;                                                 /* position */
    size += mode == 1u ? ((word[0] & 1u) ? 3u : 2u) * component((word[0] >> 1) & 7u) : indexed(mode);
    mode = (low >> 11) & 3u;                                                /* normal */
    if (mode == 1u) size += (((word[0] >> 9) & 1u) ? 9u : 3u) * component((word[0] >> 10) & 7u);
    else size += indexed(mode) * ((((word[0] >> 9) & 1u) && (word[0] >> 31)) ? 3u : 1u);
    for (u32 k = 0; k < 2u; ++k) {                                          /* colours 0 and 1 */
        mode = (low >> (13u + 2u * k)) & 3u;
        size += mode == 1u ? colour[(word[0] >> (14u + 4u * k)) & 7u] : indexed(mode);
    }
    for (u32 t = 0; t < 8u; ++t) {                                          /* texture coordinates */
        u32 w = word[texture[t][0]];
        mode = (high >> (2u * t)) & 3u;
        size += mode == 1u ? (((w >> texture[t][1]) & 1u) ? 2u : 1u) * component((w >> texture[t][2]) & 7u)
                           : indexed(mode);
    }
    return size;
}
