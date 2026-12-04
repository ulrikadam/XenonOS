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

/* Small letters: eight rows, the last one for the tails of g j p q y. */
static const u8 small[26][8] = {
    {0,0,14,1,15,17,15,0}, {16,16,22,25,17,17,30,0}, {0,0,14,16,16,17,14,0},
    {1,1,13,19,17,17,15,0}, {0,0,14,17,31,16,14,0}, {6,9,8,28,8,8,8,0},
    {0,0,15,17,17,15,1,14}, {16,16,22,25,17,17,17,0}, {4,0,12,4,4,4,14,0},
    {2,0,6,2,2,2,18,12}, {16,16,18,20,24,20,18,0}, {12,4,4,4,4,4,14,0},
    {0,0,26,21,21,17,17,0}, {0,0,22,25,17,17,17,0}, {0,0,14,17,17,17,14,0},
    {0,0,30,17,17,30,16,16}, {0,0,13,19,17,15,1,1}, {0,0,22,25,16,16,16,0},
    {0,0,14,16,14,1,30,0}, {8,8,28,8,8,9,6,0}, {0,0,17,17,17,19,13,0},
    {0,0,17,17,17,10,4,0}, {0,0,17,17,21,21,10,0}, {0,0,17,10,4,10,17,0},
    {0,0,17,17,17,15,1,14}, {0,0,31,2,4,8,31,0}
};

/* Accented small letters (ISO 8859-1 codes): the letter above, with its
 * two top rows replaced by the accent, or a cedilla below. */
enum { GRAVE, ACUTE, CIRCUMFLEX, DIAERESIS, TILDE, CEDILLA };
static const struct { u8 code; char base; u8 accent; } accented[] = {
    {0xe0, 'a', GRAVE}, {0xe2, 'a', CIRCUMFLEX}, {0xe4, 'a', DIAERESIS}, {0xe7, 'c', CEDILLA},
    {0xe8, 'e', GRAVE}, {0xe9, 'e', ACUTE}, {0xea, 'e', CIRCUMFLEX}, {0xeb, 'e', DIAERESIS},
    {0xee, 'i', CIRCUMFLEX}, {0xef, 'i', DIAERESIS}, {0xf4, 'o', CIRCUMFLEX}, {0xf6, 'o', DIAERESIS},
    {0xf9, 'u', GRAVE}, {0xfb, 'u', CIRCUMFLEX}, {0xfc, 'u', DIAERESIS},
    {0xe1, 'a', ACUTE}, {0xe3, 'a', TILDE}, {0xec, 'i', GRAVE}, {0xed, 'i', ACUTE}, {0xf1, 'n', TILDE},
    {0xf2, 'o', GRAVE}, {0xf3, 'o', ACUTE}, {0xf5, 'o', TILDE}, {0xfa, 'u', ACUTE}, {0xfd, 'y', ACUTE},
    {0xff, 'y', DIAERESIS}
};
static const u8 accents[5][2] = {{8, 4}, {2, 4}, {4, 10}, {10, 0}, {9, 22}};

/* Original punctuation, same 5x7 convention. Unknown characters draw a box. */
static const struct { char ch; u8 rows[7]; } marks[] = {
    {' ', {0,0,0,0,0,0,0}}, {'.', {0,0,0,0,0,12,12}}, {',', {0,0,0,0,12,4,8}},
    {':', {0,12,12,0,12,12,0}}, {'-', {0,0,0,31,0,0,0}}, {'=', {0,0,31,0,31,0,0}},
    {'/', {1,1,2,4,8,16,16}}, {'(', {2,4,8,8,8,4,2}}, {')', {8,4,2,2,2,4,8}},
    {'*', {0,21,14,31,14,21,0}}, {'\'', {4,4,8,0,0,0,0}}, {'?', {14,17,1,2,4,0,4}},
    {'+', {0,4,4,31,4,4,0}}, {'_', {0,0,0,0,0,0,31}}, {'%', {24,25,2,4,8,19,3}},
    {'!', {4,4,4,4,4,0,4}}, {'>', {8,4,2,1,2,4,8}}, {'<', {2,4,8,16,8,4,2}},
    {'"', {10,10,10,0,0,0,0}}, {'#', {10,10,31,10,31,10,10}}, {'$', {4,15,20,14,5,30,4}},
    {'&', {12,18,20,8,21,18,13}}, {';', {0,12,12,0,12,4,8}}, {'@', {14,17,1,13,21,21,14}},
    {'[', {14,8,8,8,8,8,14}}, {'\\', {16,16,8,4,2,1,1}}, {']', {14,2,2,2,2,2,14}},
    {'^', {4,10,17,0,0,0,0}}, {'`', {8,4,2,0,0,0,0}}, {'{', {2,4,4,8,4,4,2}},
    {'|', {4,4,4,4,4,4,4}}, {'}', {8,4,4,2,4,4,8}}, {'~', {0,0,8,21,2,0,0}},
    {(char)0xb0, {6,9,9,6,0,0,0}}, {(char)0xab, {0,5,10,20,10,5,0}}, {(char)0xbb, {0,20,10,5,10,20,0}},
    /* Signs of the other keyboards of Europe. */
    {(char)0xa1, {4,0,4,4,4,4,4}}, {(char)0xbf, {4,0,4,8,16,17,14}}, {(char)0xa3, {6,9,8,28,8,8,31}},
    {(char)0xa7, {14,16,14,17,14,1,14}}, {(char)0xb2, {12,18,4,8,30,0,0}}, {(char)0xb3, {28,2,12,2,28,0,0}},
    {(char)0xb5, {0,17,17,17,25,22,16}}, {(char)0xac, {0,0,31,1,1,0,0}}, {(char)0xa6, {4,4,4,0,4,4,4}},
    {(char)0xa4, {0,17,14,10,14,17,0}}, {(char)0xb7, {0,0,0,4,0,0,0}}, {(char)0xba, {6,9,9,6,0,15,0}},
    {(char)0xaa, {6,1,7,9,7,0,15}}, {(char)0xb4, {2,4,8,0,0,0,0}}, {(char)0xa8, {10,0,0,0,0,0,0}},
    {(char)0xdf, {12,18,18,22,17,17,22}}
};

/* Row 0 to 7 of a character; row 7 is below the base line. */
static u8 glyph(char character, u32 row) {
    u8 ch = (u8)character;
    if (ch >= 'a' && ch <= 'z') return small[ch - 'a'][row];
    if (ch >= 0xc0 && ch <= 0xde) {         /* Accented capitals: drawn without the accent. */
        for (u32 i = 0; i < sizeof(accented) / sizeof(accented[0]); ++i)
            if (accented[i].code == ch + 0x20u) ch = (u8)(accented[i].base - 'a' + 'A');
    }
    for (u32 i = 0; ch >= 0xe0 && i < sizeof(accented) / sizeof(accented[0]); ++i) {
        if (accented[i].code != ch) continue;
        if (accented[i].accent == CEDILLA) return row == 7 ? 12 : small[accented[i].base - 'a'][row];
        return row < 2 ? accents[accented[i].accent][row] : small[accented[i].base - 'a'][row];
    }
    if (row == 7) return 0;
    if (ch >= 'A' && ch <= 'Z') return font[ch - 'A'][row];
    if (ch >= '0' && ch <= '9') return digits[ch - '0'][row];
    for (u32 i = 0; i < sizeof(marks) / sizeof(marks[0]); ++i)
        if ((u8)marks[i].ch == ch) return marks[i].rows[row];
    return (row == 0 || row == 6) ? 31 : 17;
}

u32 xo_video_printable(u32 code) {
    if (code >= ' ' && code <= '~') return 1;
    if (code < 0xa0u || code > 0xffu) return 0;
    for (u32 i = 0; i < sizeof(marks) / sizeof(marks[0]); ++i)
        if ((u8)marks[i].ch == code) return 1;
    for (u32 i = 0; i < sizeof(accented) / sizeof(accented[0]); ++i)
        if (accented[i].code == code || (code <= 0xdeu && accented[i].code == code + 0x20u)) return 1;
    return 0;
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
        u8 bits = row >= 1 ? glyph(ch, row - 1) : 0;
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
