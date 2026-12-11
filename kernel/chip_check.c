/* V1.49.0: what a program gives the graphics chip, checked before libxenon's code sees it (include/chip_check.h,
 * docs/PUCE-PROGRAMMES.md). Pure: nothing here touches the chip or the program; built as it is for the PC. */
#include "chip_check.h"
#include "xo_app.h"

static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | (u32)p[3]; }
static u32 be16(const u8 *p) { return (u32)p[0] << 8 | (u32)p[1]; }

/* libxenon's vertex element types (XE_TYPE_*) and their bytes, as Xe_VBFCalcSize knows them. */
static u32 element_bytes(u32 type) {
    switch (type) {
    case 6u: return 4u;                 /* XE_TYPE_UBYTE4 */
    case 37u: return 8u;                /* XE_TYPE_FLOAT2 */
    case 38u: return 16u;               /* XE_TYPE_FLOAT4 */
    case 57u: return 12u;               /* XE_TYPE_FLOAT3 */
    default: return 0u;
    }
}

/* ---- libxenon's shader file ----
 * Each read libxenon makes of it, bounded: Xe_LoadShaderFromMemory (the header, its data), Xe_InstantiateShader
 * (the code), Xe_pUploadShaderConstants (the constants, at every Xe_SetShader), Xe_ShaderApplyVFetchPatches
 * (the vertex fetches it rewrites). */
u32 xo_chip_shader_layout(const u8 *blob, u32 bytes, u32 kind, const u32 *format, u32 elements,
                          struct xo_chip_layout *out) {
    if (!blob || !out || bytes < 36u || bytes > XO_CHIP_BLOB_MOST || (bytes & 3u) || kind > XO_CHIP_KIND_PIXEL)
        return XO_CHIP_BAD_HEADER;
    if ((be32(blob) >> 16) != 0x102au) return XO_CHIP_BAD_HEADER;
    u32 offset = be32(blob + 4u), constants = be32(blob + 20u), data = be32(blob + 24u);
    if ((data & 3u) || data > bytes - 32u) return XO_CHIP_BAD_HEADER;
    u32 code_off = be32(blob + data), code_bytes = be32(blob + data + 4u);
    if (!code_bytes || code_bytes % 12u || code_bytes > XO_CHIP_CODE_MOST) return XO_CHIP_BAD_CODE;
    if (offset > bytes || code_off > bytes - offset || code_bytes > bytes - offset - code_off) return XO_CHIP_BAD_HEADER;
    out->code_at = offset + code_off;
    out->code_bytes = code_bytes;
    out->program_control = be32(blob + data + 8u);
    out->context_misc = be32(blob + data + 12u);
    out->stride = 0;

    if (constants) {
        if (constants > bytes || bytes - constants < 24u) return XO_CHIP_BAD_CONSTANTS;
        u32 at = constants + 20u;
        for (u32 n = 0;; ++n) {         /* The numbers: first and count, where they lie. */
            if (n > 256u || at > bytes - 4u) return XO_CHIP_BAD_CONSTANTS;
            u32 first = be16(blob + at), count = be16(blob + at + 2u);
            at += 4u;
            if (!count) break;
            if (at > bytes - 4u) return XO_CHIP_BAD_CONSTANTS;
            u32 from = be32(blob + at);
            at += 4u;
            /* memcpy(alu_constants + first * 4, the blob + offset + from, count * 4 bytes), and the dirty bits
             * of Xe_DirtyAluConstant(first, count): 256 * 4 * 2 numbers, 32 bits of 16. */
            if (first * 4u + count > 2048u || first + count > 512u) return XO_CHIP_BAD_CONSTANTS;
            if (from > bytes - offset || count * 4u > bytes - offset - from) return XO_CHIP_BAD_CONSTANTS;
        }
        for (u32 n = 0;; ++n) {         /* The integers: copied from the table itself. */
            if (n > 64u || at > bytes - 4u) return XO_CHIP_BAD_CONSTANTS;
            u32 first = be16(blob + at), count = be16(blob + at + 2u);
            at += 4u;
            if (!count) break;
            /* memcpy(&integer_constants[(first - 0x2300) / 4], here, count * 4): forty words. */
            if (first < 0x2300u || count > 40u || (first - 0x2300u) / 4u + count > 40u) return XO_CHIP_BAD_CONSTANTS;
            if (count * 4u + 4u > bytes - at) return XO_CHIP_BAD_CONSTANTS;
            at += count * 4u + 4u;
        }
    }

    if (kind == XO_CHIP_KIND_PIXEL) return elements ? XO_CHIP_BAD_FORMAT : XO_CHIP_OK;
    /* A vertex shader: its format, then the fetches libxenon will patch for it. */
    if (!format || !elements || elements > XO_CHIP_ELEMENTS_MOST) return XO_CHIP_BAD_FORMAT;
    for (u32 i = 0; i < elements; ++i) {
        u32 size = element_bytes(format[3u * i + 2u]);
        if (format[3u * i] > 12u || format[3u * i + 1u] > 15u || !size) return XO_CHIP_BAD_FORMAT;
        out->stride += size;
    }
    u32 skip = be32(blob + data + 24u), count = be32(blob + data + 28u);
    if (skip > 64u || count > 64u) return XO_CHIP_BAD_PATCHES;
    u32 at = data + 32u + skip * 8u;
    if (at > bytes || count * 4u > bytes - at) return XO_CHIP_BAD_PATCHES;
    for (u32 i = 0; i < count; ++i) {
        u32 patch = be32(blob + at + i * 4u), usage = (patch >> 12) & 15u, stream = (patch >> 16) & 15u;
        if ((patch & 0xfffu) * 12u + 12u > code_bytes) return XO_CHIP_BAD_PATCHES;
        u32 found = 0;
        for (u32 e = 0; e < elements && !found; ++e)
            found = format[3u * e] == usage && format[3u * e + 1u] == stream;
        if (!found) return XO_CHIP_BAD_PATCHES;     /* libxenon would stop (Xe_Fatal): the chip with it. */
    }
    return XO_CHIP_OK;
}

/* ---- the code ---- */
static u32 refuse_at(u32 *at, u32 where, u32 code) {
    if (at) *at = where;
    return code;
}

/* One ALU or fetch instruction of an exec (three words). `full`: a whole vertex fetch was seen before in this
 * exec (a "mini" fetch takes its constant from the last whole one). */
static u32 instruction(const u8 *word, u32 fetch, u32 kind, u32 *full) {
    u32 i0 = be32(word), i1 = be32(word + 4u);
    if (fetch) {
        u32 op = i0 & 31u, constant = (i0 >> 20) & 31u;
        switch (op) {
        case 0u:                        /* Vertex fetch: constant * 3 + its selector. */
            if (kind != XO_CHIP_KIND_VERTEX) return XO_CHIP_FETCH;
            if ((i1 >> 30) & 1u) return *full ? XO_CHIP_OK : XO_CHIP_FETCH;
            if (((i0 >> 25) & 3u) == 3u || constant * 3u + ((i0 >> 25) & 3u) != XO_CHIP_VERTEX_CONSTANT)
                return XO_CHIP_FETCH;
            *full = 1;
            return XO_CHIP_OK;
        case 1u:                        /* Texture fetch, and what reads a texture's constant to answer. */
        case 16u:
        case 17u:
        case 18u:
        case 19u:
            return constant < XO_CHIP_TEXTURES ? XO_CHIP_OK : XO_CHIP_FETCH;
        case 24u:                       /* Set a level of detail or gradients: no constant read. */
        case 25u:
        case 26u:
            return XO_CHIP_OK;
        default:
            return XO_CHIP_FETCH;
        }
    }
    if (!((i0 >> 15) & 1u)) return XO_CHIP_OK;     /* Into the shader's own registers. */
    u32 dest = i0 & 63u;
    if (dest >= 32u && dest <= 37u) return XO_CHIP_MEMORY_EXPORT;   /* eA, eM0 to eM4. */
    if ((i0 >> 6) & 1u) return XO_CHIP_EXPORT;                      /* An export cannot be relative. */
    if (kind == XO_CHIP_KIND_PIXEL) return dest <= 3u || dest == 61u ? XO_CHIP_OK : XO_CHIP_EXPORT;
    return dest <= 15u || dest == 62u || dest == 63u ? XO_CHIP_OK : XO_CHIP_EXPORT;
}

u32 xo_chip_microcode(const u8 *code, u32 bytes, u32 kind, u32 *at) {
    if (at) *at = 0;
    if (!code || !bytes || bytes % 12u || bytes > XO_CHIP_CODE_MOST || kind > XO_CHIP_KIND_PIXEL)
        return XO_CHIP_BAD_CODE;
    u32 slots = bytes / 12u, limit = slots, target_most = 0, jumps = 0;
    /* The control words come first, two in each three words, up to the first exec's code: all of them are
     * read, whatever ends where, since a jump may lead past an end. */
    for (u32 pair = 0; pair < limit; ++pair) {
        const u8 *p = code + pair * 12u;
        u32 d0 = be32(p), d1 = be32(p + 4u), d2 = be32(p + 8u);
        u32 w0[2] = {d0, (d1 >> 16) | (d2 << 16)}, w1[2] = {d1 & 0xffffu, d2 >> 16};
        for (u32 half = 0; half < 2u; ++half) {
            u32 op = (w1[half] >> 12) & 15u, where = pair * 2u + half;
            switch (op) {
            case 0u:                    /* Nothing. */
            case 15u:                   /* The vertices' fetches are done. */
                break;
            case 12u:                   /* An allocation of exports: never of memory. */
                if (((w1[half] >> 9) & 3u) == 3u) return refuse_at(at, where, XO_CHIP_MEMORY_EXPORT);
                break;
            case 11u:                   /* A jump on a boolean constant or the predicate: forward or back, but to
                                         * a control word that was read (checked below, once all are known). */
                if ((w0[half] & 0x1fffu) > target_most) target_most = w0[half] & 0x1fffu;
                jumps++;
                break;
            case 1u: case 2u: case 3u: case 4u: case 5u: case 6u: case 13u: case 14u: {
                u32 address = w0[half] & 0xfffu, count = (w0[half] >> 12) & 7u, sequence = (w0[half] >> 16) & 0xfffu;
                u32 full = 0;
                if (count > 6u || address + count > slots) return refuse_at(at, where, XO_CHIP_RANGE);
                if (count && address < limit) limit = address;
                for (u32 i = 0; i < count; ++i) {
                    u32 code_word = instruction(code + (address + i) * 12u, (sequence >> (2u * i)) & 1u, kind, &full);
                    if (code_word) return refuse_at(at, 0x10000u | (address + i), code_word);
                }
                break;
            }
            default:                    /* Loops, calls, returns: not taken yet. */
                return refuse_at(at, where, XO_CHIP_FLOW);
            }
        }
    }
    /* The flow, read up to `limit` pairs: a jump lands inside it; its last word that does something is an
     * exec_end without condition, so that no way through it runs on into the instructions. */
    if (jumps && target_most >= limit * 2u) return refuse_at(at, target_most, XO_CHIP_FLOW);
    for (u32 where = limit * 2u; where-- > 0u;) {
        const u8 *p = code + (where / 2u) * 12u;
        u32 w1 = where & 1u ? be32(p + 8u) >> 16 : be32(p + 4u) & 0xffffu, op = (w1 >> 12) & 15u;
        if (op == 0u) continue;
        return op == 2u ? XO_CHIP_OK : refuse_at(at, where, XO_CHIP_FLOW);
    }
    return refuse_at(at, 0, XO_CHIP_FLOW);
}

/* ---- a list of orders ---- */
u32 xo_chip_vertices(u32 type, u32 count) {
    if (!count || count > 0x100000u) return 0;
    switch (type) {
    case 1u: return count;                      /* XE_PRIMTYPE_POINTLIST */
    case 2u: return count * 2u;                 /* LINELIST */
    case 3u: return count + 1u;                 /* LINESTRIP */
    case 4u: return count * 3u;                 /* TRIANGLELIST */
    case 5u:                                    /* TRIANGLEFAN */
    case 6u: return count + 2u;                 /* TRIANGLESTRIP */
    case 8u: return count * 3u;                 /* RECTLIST */
    case 13u: return count * 4u;                /* QUADLIST */
    default: return 0;
    }
}

/* Each order: how many words follow it, at least and at most (0: unknown). */
static u32 order_words(u32 order, u32 *most) {
    static const u8 fixed[] = {0, 7, 2, 2, 0, 0, 3, 6, 3, 3, 1, 2, 5, 2, 3, 1};
    *most = 0;
    if (order == XO_CHIP_VS_CONSTANTS || order == XO_CHIP_PS_CONSTANTS) {
        *most = 2u + 4u * 256u;
        return 6u;
    }
    if (!order || order >= sizeof(fixed)) return 0;
    *most = fixed[order];
    return fixed[order];
}

u32 xo_chip_list(u32 *list, u32 words, const struct xo_chip_rules *rules, u32 *at) {
    u32 stride = 0, stream_bytes = 0, shaders = 0, stream = 0;
    if (at) *at = 0;
    if (!list || !words || words > XO_CHIP_LIST_MOST || !rules || !rules->memory || !rules->shader)
        return XO_CHIP_LIST;
    for (u32 i = 0; i < words;) {
        u32 order = list[i] >> 24, n = list[i] & 0xffffffu, most, least = order_words(order, &most);
        u32 *v = list + i + 1u;
        if (!least || n < least || n > most || n > words - i - 1u) return refuse_at(at, i, XO_CHIP_LIST);
        switch (order) {
        case XO_CHIP_TEXTURE: {         /* slot, address, width, height, points a row, format, settings */
            if (v[0] >= XO_CHIP_TEXTURES) return refuse_at(at, i, XO_CHIP_VALUE);
            if (!v[1]) break;           /* The slot empty again. */
            if (!v[2] || !v[3] || v[2] > 4096u || v[3] > 4096u || v[4] < v[2] || v[4] > 4096u || (v[4] & 31u)
                || v[5] > XO_CHIP_FORMAT_BGRA || (v[6] & ~XO_CHIP_SETTINGS))
                return refuse_at(at, i, XO_CHIP_VALUE);
            u32 place = rules->memory(rules->context, v[1], v[4] * 4u * ((v[3] + 31u) & ~31u), 4096u);
            if (!place) return refuse_at(at, i, XO_CHIP_ADDRESS);
            v[1] = place;
            break;
        }
        case XO_CHIP_STREAM: {          /* address, bytes */
            if (v[1] < 4u || v[1] > 0x4000000u) return refuse_at(at, i, XO_CHIP_VALUE);
            u32 place = rules->memory(rules->context, v[0], v[1], 4u);
            if (!place) return refuse_at(at, i, XO_CHIP_ADDRESS);
            v[0] = place;
            stream_bytes = v[1];
            stream = 1;
            break;
        }
        case XO_CHIP_SHADERS: {         /* vertex shader, pixel shader */
            u32 unused = 0;
            if (!rules->shader(rules->context, v[0], XO_CHIP_KIND_VERTEX, &stride) || !stride
                || !rules->shader(rules->context, v[1], XO_CHIP_KIND_PIXEL, &unused))
                return refuse_at(at, i, XO_CHIP_VALUE);
            shaders = 1;
            break;
        }
        case XO_CHIP_VS_CONSTANTS:      /* first, count, the numbers */
        case XO_CHIP_PS_CONSTANTS:
            if (!v[1] || v[0] >= 256u || v[1] > 256u - v[0] || n != 2u + 4u * v[1])
                return refuse_at(at, i, XO_CHIP_VALUE);
            break;
        case XO_CHIP_BOOL:              /* kind, index, value */
            if (v[0] > 1u || v[1] >= 128u || v[2] > 1u) return refuse_at(at, i, XO_CHIP_VALUE);
            break;
        case XO_CHIP_BLEND:             /* colour: source, operation, destination; then alpha's */
            if (v[0] >= 32u || v[1] >= 8u || v[2] >= 32u || v[3] >= 32u || v[4] >= 8u || v[5] >= 32u)
                return refuse_at(at, i, XO_CHIP_VALUE);
            break;
        case XO_CHIP_DEPTH:             /* test, write, function */
            if (v[0] > 1u || v[1] > 1u || v[2] >= 8u) return refuse_at(at, i, XO_CHIP_VALUE);
            break;
        case XO_CHIP_ALPHA:             /* test, function, reference (a number's bits) */
            if (v[0] > 1u || v[1] >= 8u) return refuse_at(at, i, XO_CHIP_VALUE);
            break;
        case XO_CHIP_CULL:
            if (v[0] >= 8u) return refuse_at(at, i, XO_CHIP_VALUE);
            break;
        case XO_CHIP_FILL:
            if (v[0] >= 8u || v[1] >= 8u) return refuse_at(at, i, XO_CHIP_VALUE);
            break;
        case XO_CHIP_SCISSOR:           /* on, left, top, right, bottom */
            if (v[0] > 1u || v[3] >= 8192u || v[4] >= 8192u || v[1] > v[3] || v[2] > v[4])
                return refuse_at(at, i, XO_CHIP_VALUE);
            break;
        case XO_CHIP_CLEAR:             /* colour, what */
            if (!v[1] || v[1] > 3u) return refuse_at(at, i, XO_CHIP_VALUE);
            break;
        case XO_CHIP_DRAW: {            /* type, first vertex, primitives */
            u32 vertices = xo_chip_vertices(v[0], v[2]);
            if (!vertices) return refuse_at(at, i, XO_CHIP_VALUE);
            if (!shaders || !stream) return refuse_at(at, i, XO_CHIP_STATE);
            /* Every vertex it reads, inside the stream: (first + vertices) * stride bytes. */
            u32 whole = stream_bytes / stride;
            if (v[1] > whole || vertices > whole - v[1]) return refuse_at(at, i, XO_CHIP_ADDRESS);
            break;
        }
        case XO_CHIP_SHOW:              /* the colour the next image starts from; the list's last order */
            if (i + 1u + n != words) return refuse_at(at, i, XO_CHIP_LIST);
            break;
        default:
            return refuse_at(at, i, XO_CHIP_LIST);
        }
        i += 1u + n;
    }
    return XO_CHIP_OK;
}
