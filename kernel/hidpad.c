/* V1.85.0 (the user's "Manettes d'abord", 23 December 2026): USB pads of other makers (include/hidpad.h).
 * Written from the USB HID 1.11 specification (6.2.2: the short items of a report descriptor, their prefix
 * byte bSize / bType / bTag) and the HID Usage Tables (Generic Desktop page 01: game pad 05, joystick 04,
 * X 30 to Rz 35, hat switch 39; Simulation page 02: accelerator C4, brake C5; Button page 09).
 *
 * The buttons are taken in the order most "DirectInput" pads number them, the PlayStation's: 1 the left face
 * button (X on an Xbox pad), 2 the bottom one (A), 3 the right one (B), 4 the top one (Y), then LB, RB, LT,
 * RT, Select, Start, the sticks' clicks and the home button. Réglages › Émulateurs gives each console its own
 * keys on top of that. The right stick is Z and Rz when the pad has them (Rx and Ry then its triggers, as the
 * DualShock 4 and DualSense have it), else Rx and Ry. Up is positive, as on the Xbox 360 pad. */
#include "hidpad.h"

enum { PAGE_DESKTOP = 0x01u, PAGE_SIMULATION = 0x02u, PAGE_BUTTON = 0x09u };
#define USAGES 32u
#define IDS 8u

static const u32 face_order[XO_HIDPAD_BUTTONS] = {
    XO_PAD_X, XO_PAD_A, XO_PAD_B, XO_PAD_Y, XO_PAD_LB, XO_PAD_RB, 0u, 0u,
    XO_PAD_BACK, XO_PAD_START, XO_PAD_LS, XO_PAD_RS, XO_PAD_GUIDE, XO_PAD_BACK, 0u, 0u};

static int signed_of(u32 v, u32 size) {
    if (size == 1u) return (int)(signed char)(u8)v;
    if (size == 2u) return (int)(short)(v & 0xffffu);
    return (int)v;
}

static void wipe(struct xo_hidpad *out) {
    u8 *p = (u8 *)out;
    for (u32 i = 0; i < sizeof(*out); ++i) p[i] = 0;
}

static struct xo_hidpad_field *field_of(struct xo_hidpad *out, u32 usage) {
    u32 page = usage >> 16, use = usage & 0xffffu;
    if (page == PAGE_BUTTON) return use >= 1u && use <= XO_HIDPAD_BUTTONS ? &out->button[use - 1u] : 0;
    if (page == PAGE_SIMULATION) return use == 0xc4u ? &out->accelerator : use == 0xc5u ? &out->brake : 0;
    if (page != PAGE_DESKTOP) return 0;
    switch (use) {
    case 0x30u: return &out->x;
    case 0x31u: return &out->y;
    case 0x32u: return &out->z;
    case 0x33u: return &out->rx;
    case 0x34u: return &out->ry;
    case 0x35u: return &out->rz;
    case 0x39u: return &out->hat;
    default: return 0;
    }
}

u32 xo_hidpad_parse(const u8 *d, u32 n, u32 vendor, struct xo_hidpad *out) {
    u32 page = 0, size = 0, count = 0, id = 0, numbered = 0;
    int least = 0, most = 0;
    u32 usage[USAGES], usages = 0, low = 0, high = 0, ranged = 0;
    u32 depth = 0, inside = 0, chosen = 0;       /* inside: the depth of the pad's collection; chosen: id + 1 */
    u32 ids[IDS], at[IDS], kinds = 0;
    if (!d || !out) return 0;
    wipe(out);
    for (u32 i = 0; i < n;) {
        u32 b = d[i];
        if (b == 0xfeu) {                       /* A long item: skipped whole. */
            if (i + 1u >= n) break;
            i += 3u + d[i + 1];
            continue;
        }
        u32 s = b & 3u;
        if (s == 3u) s = 4u;
        if (i + 1u + s > n) break;              /* Cut short: what came before is kept. */
        u32 v = 0;
        for (u32 k = 0; k < s; ++k) v |= (u32)d[i + 1u + k] << (8u * k);
        u32 type = (b >> 2) & 3u, tag = b >> 4;
        i += 1u + s;
        if (type == 1u) {                       /* Global. */
            if (tag == 0u) page = v;
            else if (tag == 1u) least = signed_of(v, s);
            else if (tag == 2u) {
                most = signed_of(v, s);
                if (least >= 0 && most < least) most = (int)v;     /* 0 to 255 written on one byte. */
            } else if (tag == 7u) size = v;
            else if (tag == 8u) { id = v & 0xffu; numbered = 1; }
            else if (tag == 9u) count = v;
            continue;
        }
        if (type == 2u) {                       /* Local. */
            u32 full = s == 4u ? v : (page << 16) | (v & 0xffffu);
            if (tag == 0u && usages < USAGES) usage[usages++] = full;
            else if (tag == 1u) { low = full; ranged |= 1u; }
            else if (tag == 2u) { high = full; ranged |= 2u; }
            continue;
        }
        if (type != 0u) continue;
        if (tag == 0xau) {                      /* A collection: the pad's when it is a game pad or joystick. */
            ++depth;
            u32 what = usages ? usage[0] : 0u;
            if (!inside && v == 1u && (what == ((PAGE_DESKTOP << 16) | 5u) || what == ((PAGE_DESKTOP << 16) | 4u)))
                inside = depth;
        } else if (tag == 0xcu) {
            if (depth && depth == inside) inside = 0;
            if (depth) --depth;
        } else if (tag == 0x8u) {               /* Input. */
            u32 slot = 0;
            while (slot < kinds && ids[slot] != id) ++slot;
            if (slot == kinds) {
                if (kinds == IDS) break;
                ids[kinds] = id;
                at[kinds++] = 0;
            }
            if (size && size <= 32u && count <= 64u && inside && !(v & 1u) && (v & 2u) && (!chosen || chosen == id + 1u))
                for (u32 k = 0; k < count; ++k) {
                    u32 u = ranged == 3u ? (low + k <= high ? low + k : 0u) : usages ? usage[k < usages ? k : usages - 1u] : 0u;
                    struct xo_hidpad_field *f = u ? field_of(out, u) : 0;
                    if (!f || f->bits) continue;
                    f->at = at[slot] + k * size;
                    f->bits = size;
                    f->least = least;
                    f->most = most;
                    chosen = id + 1u;
                }
            at[slot] += size * count;
        }
        usages = ranged = 0;                    /* Every main item ends the locals. */
    }
    if (!chosen) return 0;
    u32 slot = 0;
    while (slot < kinds && ids[slot] != chosen - 1u) ++slot;
    out->report = numbered ? chosen - 1u : 0u;
    out->bytes = (slot < kinds ? (at[slot] + 7u) / 8u : 0u) + (numbered ? 1u : 0u);
    out->sony = vendor == 0x054cu;
    u32 buttons = 0;
    for (u32 k = 0; k < XO_HIDPAD_BUTTONS; ++k) buttons += out->button[k].bits != 0;
    return buttons >= 4u && ((out->x.bits && out->y.bits) || out->hat.bits);
}

static u32 bits_of(const u8 *r, u32 length, u32 at, u32 bits) {
    u32 v = 0;
    for (u32 k = 0; k < bits && k < 32u; ++k) {
        u32 byte = (at + k) >> 3;
        if (byte >= length) break;
        v |= (u32)((r[byte] >> ((at + k) & 7u)) & 1u) << k;
    }
    return v;
}

static int value_of(const struct xo_hidpad_field *f, const u8 *r, u32 length) {
    u32 v = bits_of(r, length, f->at, f->bits);
    if (f->least < 0 && f->bits < 32u && (v >> (f->bits - 1u)) & 1u) v |= ~0u << f->bits;
    return (int)v;
}

/* Where the value is between its least and most, out of `top` (65535 or 255). */
static u32 scaled(const struct xo_hidpad_field *f, const u8 *r, u32 length, u32 top) {
    if (!f->bits || f->most <= f->least) return top / 2u;
    int v = value_of(f, r, length);
    if (v < f->least) v = f->least;
    if (v > f->most) v = f->most;
    u32 range = (u32)(f->most - f->least), done = (u32)(v - f->least);
    while (range > 0xffffu) { range >>= 1; done >>= 1; }
    return done * top / range;
}

static u32 stick(const struct xo_hidpad_field *f, const u8 *r, u32 length, u32 flip) {
    int v = (int)scaled(f, r, length, 65535u) - 32768;
    if (flip) v = v == -32768 ? 32767 : -v;
    return (u32)v & 0xffffu;
}

u32 xo_hidpad_decode(const struct xo_hidpad *pad, const u8 *report, u32 length, struct xo_pad_state *state) {
    if (!pad || !report || !state || !length) return XO_PAD_IGNORED;
    if (pad->report) {
        if (report[0] != pad->report) return XO_PAD_IGNORED;
        ++report;
        --length;
    }
    u32 buttons = 0;
    for (u32 k = 0; k < XO_HIDPAD_BUTTONS; ++k)
        if (pad->button[k].bits && bits_of(report, length, pad->button[k].at, 1u)) buttons |= face_order[k];
    if (pad->hat.bits) {                        /* 0 north, then clockwise; anything else: centred. */
        static const u32 eight[8] = {XO_PAD_UP, XO_PAD_UP | XO_PAD_RIGHT, XO_PAD_RIGHT, XO_PAD_DOWN | XO_PAD_RIGHT,
                                     XO_PAD_DOWN, XO_PAD_DOWN | XO_PAD_LEFT, XO_PAD_LEFT, XO_PAD_UP | XO_PAD_LEFT};
        static const u32 four[4] = {XO_PAD_UP, XO_PAD_RIGHT, XO_PAD_DOWN, XO_PAD_LEFT};
        int v = value_of(&pad->hat, report, length) - pad->hat.least, span = pad->hat.most - pad->hat.least;
        if (span == 7 && v >= 0 && v <= 7) buttons |= eight[v];
        else if (span == 3 && v >= 0 && v <= 3) buttons |= four[v];
    }
    state->connected = 1;
    state->buttons = buttons;
    state->lx = pad->x.bits ? stick(&pad->x, report, length, 0) : 0u;
    state->ly = pad->y.bits ? stick(&pad->y, report, length, 1) : 0u;
    state->lt = state->rt = 0;
    if (pad->z.bits && pad->rz.bits) {
        state->rx = stick(&pad->z, report, length, 0);
        state->ry = stick(&pad->rz, report, length, 1);
        if (pad->rx.bits) state->lt = scaled(&pad->rx, report, length, 255u);
        if (pad->ry.bits) state->rt = scaled(&pad->ry, report, length, 255u);
    } else {
        state->rx = pad->rx.bits ? stick(&pad->rx, report, length, 0) : 0u;
        state->ry = pad->ry.bits ? stick(&pad->ry, report, length, 1) : 0u;
    }
    if (pad->brake.bits) state->lt = scaled(&pad->brake, report, length, 255u);
    if (pad->accelerator.bits) state->rt = scaled(&pad->accelerator, report, length, 255u);
    /* Triggers that are only buttons (7 and 8): all the way when pressed. */
    if (!state->lt && pad->button[6].bits && bits_of(report, length, pad->button[6].at, 1u)) state->lt = 255u;
    if (!state->rt && pad->button[7].bits && bits_of(report, length, pad->button[7].at, 1u)) state->rt = 255u;
    return XO_PAD_INPUT;
}
