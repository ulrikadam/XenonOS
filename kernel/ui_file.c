/* V1.85.0 (the user's "Libérer de la place", 23 December 2026): the large letters and three sizes of
 * pictograms live in APP\INTERFACE.DAT instead of the kernel (scripts/make_ui_assets.py writes both).
 *
 * The file is taken only when it is exactly the one this kernel was built with: its length and its SHA-256
 * (kernel/ui_assets.c) must match, and every place it gives must lie inside it. Its u32 arrays are big-endian;
 * once checked, they are turned to the processor's order in place, so the same file serves the console and the
 * PC tests. The fonts and pictograms are then pointed at it; until then, or when it is refused, they keep the
 * body's letters and the tiny pictograms (kernel/ui_assets.c).
 *
 * V1.86.0 (the user's "Changer toutes les petites images par de vraies", 23 December 2026): the file holds the
 * real objects of the cards too (scripts/make_objets.py). A tile's picture (the Arc) is made words in place; a
 * card's picture is made in the theme's colour in memory given by the kernel (xo_ui_objects_room), again when
 * that colour changes. */
#include "ui_assets.h"
#include "digest.h"

static u32 taken;
static const u8 *file_at;
static struct {
    u32 *room, words, accent, made;
} cards;

static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }

static void native(u8 *p, u32 count) {
    for (u32 i = 0; i < count; ++i) {
        u32 v = be32(p + 4u * i);
        *(u32 *)(void *)(p + 4u * i) = v;
    }
}

u32 xo_ui_assets_taken(void) { return taken; }

u32 xo_ui_assets_take(u8 *file, u32 bytes) {
    static const u8 magic[8] = {'X', 'O', 'U', 'I', '0', '0', '0', '1'};
    u8 sum[32];
    struct xo_digest h;
    if (taken || !file || bytes != xo_ui_file_bytes || bytes < 8u || ((unsigned long long)(void *)file & 3u)) return 0;
    for (u32 i = 0; i < 8u; ++i)
        if (file[i] != magic[i]) return 0;
    xo_digest_start(&h, XO_SHA256);
    xo_digest_add(&h, file, bytes);
    xo_digest_finish(&h, sum);
    u8 differ = 0;
    for (u32 i = 0; i < 32u; ++i) differ |= (u8)(sum[i] ^ xo_ui_file_sha256[i]);
    if (differ) return 0;
    /* Every array wholly inside the file, the u32 ones (the last of each) on 4 bytes. */
    for (u32 k = 0; k < xo_ui_place_count; ++k) {
        const struct xo_ui_place *p = &xo_ui_places[k];
        u32 parts = p->font ? 5u : 4u;
        for (u32 j = 0; j < parts; ++j) {
            u32 each = j == parts - 1u ? 4u : 1u;
            if (p->at[j] < 8u || p->at[j] > bytes || p->count[j] > (bytes - p->at[j]) / each) return 0;
        }
        if (p->at[parts - 1u] & 3u) return 0;
    }
    /* V1.86.0: every object's two pictures inside the file and inside their squares, the tile's on 4 bytes. */
    for (u32 k = 0; k < xo_ui_object_count; ++k) {
        const struct xo_ui_object *o = &xo_ui_objects[k];
        u32 cx = o->card_box & 255u, cy = o->card_box >> 8 & 255u, cw = o->card_box >> 16 & 255u, ch = o->card_box >> 24;
        u32 tx = o->tile_box & 255u, ty = o->tile_box >> 8 & 255u, tw = o->tile_box >> 16 & 255u, th = o->tile_box >> 24;
        if (o->icon >= XO_ICON_COUNT || cx + cw > XO_UI_CARD_SIZE || cy + ch > XO_UI_CARD_SIZE || tx + tw > XO_UI_TILE_SIZE
            || ty + th > XO_UI_TILE_SIZE || o->card_at < 8u || o->card_at > bytes || cw * ch * 5u > bytes - o->card_at
            || o->tile_at < 8u || (o->tile_at & 3u) || o->tile_at > bytes || tw * th * 4u > bytes - o->tile_at)
            return 0;
    }
    for (u32 k = 0; k < xo_ui_object_count; ++k) {      /* R G B A bytes: words, the top byte how clear. */
        const struct xo_ui_object *o = &xo_ui_objects[k];
        u8 *q = file + o->tile_at;
        for (u32 i = 0, n = (o->tile_box >> 16 & 255u) * (o->tile_box >> 24); i < n; ++i, q += 4) {
            u32 w = (u32)(255u - q[3]) << 24 | (u32)q[0] << 16 | (u32)q[1] << 8 | q[2];
            *(u32 *)(void *)q = w;
        }
    }
    for (u32 k = 0; k < xo_ui_place_count; ++k) {
        const struct xo_ui_place *p = &xo_ui_places[k];
        u32 last = p->font ? 4u : 3u;
        native(file + p->at[last], p->count[last]);
    }
    for (u32 k = 0; k < xo_ui_place_count; ++k) {
        const struct xo_ui_place *p = &xo_ui_places[k];
        if (p->font) {
            struct xo_font *f = (struct xo_font *)p->target;
            f->glyphs = file + p->at[0];
            f->advance = file + p->at[1];
            f->slot = file + p->at[2];
            f->box = file + p->at[3];
            f->offset = (const u32 *)(const void *)(file + p->at[4]);
            f->width = p->a;                /* Its sizes last: the old drawings and sizes stay together until then. */
            f->height = p->b;
            f->baseline = p->c;
        } else {
            struct xo_icons *s = (struct xo_icons *)p->target;
            s->data = file + p->at[0];
            s->slot = file + p->at[1];
            s->box = file + p->at[2];
            s->offset = (const u32 *)(const void *)(file + p->at[3]);
            s->size = p->a;
            s->count = p->b;
        }
    }
    file_at = file;
    taken = 1;
    return 1;
}

void xo_ui_objects_room(u32 *room, u32 words) {
    cards.room = room && words >= xo_ui_card_words ? room : 0;
    cards.words = cards.room ? words : 0u;
    cards.made = 0;
}

static const struct xo_ui_object *object_of(u32 icon) {
    for (u32 k = 0; k < xo_ui_object_count; ++k)
        if (xo_ui_objects[k].icon == icon) return &xo_ui_objects[k];
    return 0;
}

static u32 lighter(u32 base, u32 adds, u32 accent) {
    u32 v = base + (adds * accent >> 7);
    return v > 255u ? 255u : v;
}

const u32 *xo_ui_card_object(u32 icon, u32 accent, u32 *box) {
    const struct xo_ui_object *o = taken && cards.room ? object_of(icon) : 0;
    if (!o) return 0;
    accent &= 0xffffffu;
    if (!cards.made || cards.accent != accent) {        /* Every card's picture in this colour. */
        u32 r = accent >> 16, g = accent >> 8 & 255u, b = accent & 255u, *out = cards.room;
        for (u32 k = 0; k < xo_ui_object_count; ++k) {
            const struct xo_ui_object *e = &xo_ui_objects[k];
            const u8 *q = file_at + e->card_at;
            for (u32 i = 0, n = (e->card_box >> 16 & 255u) * (e->card_box >> 24); i < n; ++i, q += 5)
                *out++ = (u32)(255u - q[4]) << 24 | lighter(q[0], q[3], r) << 16 | lighter(q[1], q[3], g) << 8
                       | lighter(q[2], q[3], b);
        }
        cards.accent = accent;
        cards.made = 1;
    }
    u32 at = 0;
    for (const struct xo_ui_object *e = xo_ui_objects; e != o; ++e) at += (e->card_box >> 16 & 255u) * (e->card_box >> 24);
    if (box) *box = o->card_box;
    return cards.room + at;
}

const u32 *xo_ui_tile_object(u32 icon, u32 *box) {
    const struct xo_ui_object *o = taken ? object_of(icon) : 0;
    if (!o) return 0;
    if (box) *box = o->tile_box;
    return (const u32 *)(const void *)(file_at + o->tile_at);
}
