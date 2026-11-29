#include "video.h"

/* Must survive BSS clearing: assembly fills this before entering 32-bit C. */
struct xo_video_snapshot xenonos_video_snapshot
    __attribute__((section(".data.boot_video"), aligned(16))) = {0};

static u32 dimensions(u32 base, u32 width, u32 height, u32 pitch) {
    /* Deliberately narrow: only the stock libxenon framebuffer reservation. */
    if (base != 0x1e000000u) return 0;
    if (width < 320 || width > 1920 || height < 240 || height > 1200) return 0;
    if (pitch < width || pitch > 2048 || (pitch & 31)) return 0;
    u32 bytes = pitch * ((height + 31u) & ~31u) * 4u;
    if (bytes > 0x02000000u) return 0;
    return bytes;
}

u32 xo_video_validate(const struct xo_video_snapshot *s, struct xo_video_config *c) {
    if (!s || !c) return 1;
    c->base = c->width = c->height = c->pitch = c->bytes = 0;
    if (s->enable != 1 || s->control != 2) return 2;
    if (s->offset_x || s->offset_y || s->start_x || s->start_y) return 3;
    u32 bytes = dimensions(s->base, s->width, s->height, s->pitch);
    if (!bytes) return 4;
    c->base = s->base;
    c->width = s->width;
    c->height = s->height;
    c->pitch = s->pitch;
    c->bytes = bytes;
    return 0;
}

/* Xenos 32x32 tiled pixel addressing, adapted from libxenon console.c.
 * Returns a word index, not a byte offset. See THIRD_PARTY.md.
 */
u32 xo_video_offset(u32 x, u32 y, u32 pitch) {
    u32 tile = (y / 32u) * (pitch * 32u) + (x / 32u) * 1024u;
    u32 local = (x & 3u) + ((y & 1u) * 4u)
              + (((x & 31u) / 4u) * 8u) + (((y & 31u) / 2u) * 64u);
    return (tile + local) ^ ((y & 8u) * 4u);
}

/* Original minimal 5x7 uppercase font. One byte per row, high pixel at bit 4. */
static const u8 font[26][7] = {
    {14,17,17,31,17,17,17}, {30,17,17,30,17,17,30},
    {14,17,16,16,16,17,14}, {30,17,17,17,17,17,30},
    {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16},
    {14,17,16,23,17,17,14}, {17,17,17,31,17,17,17},
    {14,4,4,4,4,4,14}, {7,2,2,2,18,18,12},
    {17,18,20,24,20,18,17}, {16,16,16,16,16,16,31},
    {17,27,21,21,17,17,17}, {17,25,25,21,19,19,17},
    {14,17,17,17,17,17,14}, {30,17,17,30,16,16,16},
    {14,17,17,17,21,18,13}, {30,17,17,30,20,18,17},
    {15,16,16,14,1,1,30}, {31,4,4,4,4,4,4},
    {17,17,17,17,17,17,14}, {17,17,17,17,17,10,4},
    {17,17,17,21,21,21,10}, {17,17,10,4,10,17,17},
    {17,17,10,4,4,4,4}, {31,1,2,4,8,16,31}
};

static const u8 digits[10][7] = {
    {14,17,19,21,25,17,14}, {4,12,4,4,4,4,14}, {14,17,1,2,4,8,31},
    {14,17,1,6,1,17,14}, {2,6,10,18,31,2,2}, {31,16,30,1,1,17,14},
    {6,8,16,30,17,17,14}, {31,1,2,4,8,8,8}, {14,17,17,14,17,17,14},
    {14,17,17,15,1,2,12}
};

/* Original punctuation, same 5x7 convention. Unknown characters draw a box. */
static const struct { char ch; u8 rows[7]; } marks[] = {
    {' ', {0,0,0,0,0,0,0}}, {'.', {0,0,0,0,0,12,12}}, {',', {0,0,0,0,12,4,8}},
    {':', {0,12,12,0,12,12,0}}, {'-', {0,0,0,31,0,0,0}}, {'=', {0,0,31,0,31,0,0}},
    {'/', {1,1,2,4,8,16,16}}, {'(', {2,4,8,8,8,4,2}}, {')', {8,4,2,2,2,4,8}},
    {'*', {0,21,14,31,14,21,0}}, {'\'', {4,4,8,0,0,0,0}}, {'?', {14,17,1,2,4,0,4}},
    {'+', {0,4,4,31,4,4,0}}, {'_', {0,0,0,0,0,0,31}}, {'%', {24,25,2,4,8,19,3}},
    {'!', {4,4,4,4,4,0,4}}, {'>', {8,4,2,1,2,4,8}}, {'<', {2,4,8,16,8,4,2}}
};

static u8 glyph(char ch, u32 row) {
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    if (ch >= 'A' && ch <= 'Z') return font[ch - 'A'][row];
    if (ch >= '0' && ch <= '9') return digits[ch - '0'][row];
    for (u32 i = 0; i < sizeof(marks) / sizeof(marks[0]); ++i)
        if (marks[i].ch == ch) return marks[i].rows[row];
    return (row == 0 || row == 6) ? 31 : 17;
}

u32 xo_video_check(const struct xo_video_config *c, u32 capacity_bytes) {
    if (!c) return 1;
    u32 bytes = dimensions(c->base, c->width, c->height, c->pitch);
    if (!bytes || c->bytes != bytes || capacity_bytes < bytes) return 2;
    return 0;
}

/* Target words are BGRA bytes on the big-endian CPU, not RGBA. */
void xo_video_fill(const struct xo_video_config *c, volatile u32 *fb, u32 color) {
    for (u32 i = 0; i < c->bytes / 4u; ++i) fb[i] = color;
}

void xo_video_cell(const struct xo_video_config *c, volatile u32 *fb,
                   u32 x, u32 y, u32 scale, char ch, u32 color, u32 background) {
    for (u32 row = 0; row < XO_CELL_HEIGHT; ++row) {
        u8 bits = (row >= 1 && row <= 7) ? glyph(ch, row - 1) : 0;
        for (u32 col = 0; col < XO_CELL_WIDTH; ++col) {
            u32 value = (bits & (16u >> col)) ? color : background;
            for (u32 dy = 0; dy < scale; ++dy) {
                u32 py = y + row * scale + dy;
                if (py >= c->height) continue;
                for (u32 dx = 0; dx < scale; ++dx) {
                    u32 px = x + col * scale + dx;
                    if (px < c->width) fb[xo_video_offset(px, py, c->pitch)] = value;
                }
            }
        }
    }
}
