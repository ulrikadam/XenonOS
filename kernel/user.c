#include "user.h"
#include "app.h"
#include "vm.h"
#include "xe.h"
#include "chip_check.h"                    /* V1.49.0 */
#include "zones.h"
#include "update.h"                       /* V1.87.0 */

/* The checks of what a program without rights asks (include/user.h). A
 * request that does not pass does nothing at all: no part of it is carried
 * out. */

_Static_assert(XO_LEND_BASE + XO_USER_HEAP_SHIFT >= XO_APP_USER_SHIFT + XO_APP_END, "lent memory above the program");
_Static_assert(XO_HEAP_END + XO_USER_HEAP_SHIFT <= XO_VM_USER_END, "lent memory within the user pages");
_Static_assert(XO_BLOCK_BYTES == XO_VM_USER_PAGE, "a block handed out is one page");

u32 xo_user_memory(u32 program, u32 address, u32 bytes, u32 align) {
    if (program >= XO_PROGRAMS || !bytes || !align || (address & (align - 1u))) return 0;
    if (address < XO_VM_USER_BASE || address >= XO_VM_USER_END || bytes > XO_VM_USER_END - address) return 0;
    u32 first = (address - XO_VM_USER_BASE) / XO_VM_USER_PAGE;
    u32 last = (address + (bytes - 1u) - XO_VM_USER_BASE) / XO_VM_USER_PAGE;
    u32 word = xo_vm_user_pages[program][first];
    if ((word & 0xffffu) != XO_VM_CACHED) return 0;     /* Nothing there, or not to be written. */
    for (u32 page = first + 1u; page <= last; ++page)
        if (xo_vm_user_pages[program][page] != word + (page - first) * XO_VM_USER_PAGE) return 0;
    return (word & 0xffff0000u) | (address & (XO_VM_USER_PAGE - 1u));
}

u32 xo_user_text_long(u32 program, u32 address, u32 *length) {
    u32 start = xo_user_memory(program, address, 1, 1);
    if (length) *length = 0;
    if (!start) return 0;
    for (u32 i = 0; i < XO_USER_TEXT; ++i) {
        /* From the start, so that the whole text lies in one piece. */
        u32 place = xo_user_memory(program, address, i + 1u, 1);
        const u8 *at = place ? xo_app_memory(place + i, 1) : 0;
        if (!at) return 0;
        if (!*at) {
            if (length) *length = i;
            return start;
        }
    }
    return 0;
}

u32 xo_user_text(u32 program, u32 address) { return xo_user_text_long(program, address, 0); }

u32 xo_user_check(u32 program, const u32 *request, u32 *values) {
    u32 a = request[1], b = request[2], c = request[3], d = request[4], e = request[5], f = request[6];
    for (u32 i = 0; i < 6u; ++i) values[i] = request[i + 1u];
    switch (request[0]) {
    case XO_REQUEST_CLEAR:
    case XO_REQUEST_LOCATE:
    case XO_REQUEST_DEC:
    case XO_REQUEST_HEX:
    case XO_REQUEST_SLEEP:
    case XO_REQUEST_UPTIME:
    case XO_REQUEST_GFX_START:
    case XO_REQUEST_GFX_FILL:               /* Clipped to the image by the service itself. */
    case XO_REQUEST_GFX_PRESENT:
    case XO_REQUEST_GFX_END:
    case XO_REQUEST_NOTE:
    case XO_REQUEST_SOUND_STOP:
    case XO_REQUEST_G3D_START:
    case XO_REQUEST_G3D_SHOW:
    case XO_REQUEST_G3D_END:
        return 1;
    case XO_REQUEST_COLOR:
        return a <= XO_COLOR_GREY;
    case XO_REQUEST_PUTS:
        /* V1.23.4: with its length. This request is allowed while the program's tasks run (kernel/team.c,
         * V1.23.0), and a task could take the text's end away after this check: the kernel then shows
         * no more than what was checked here (found by the review of 7 December 2026: V1.23.0 to V1.23.3
         * read the text again to its zero, wherever that was). */
        values[0] = xo_user_text_long(program, a, &values[1]);
        return values[0] != 0;
    case XO_REQUEST_PAD:
        values[0] = xo_user_memory(program, a, sizeof(struct xo_pad_state), 4);
        return values[0] != 0;
    case XO_REQUEST_PLAYER_PAD:             /* V1.14.0: player, pad */
        values[1] = xo_user_memory(program, b, sizeof(struct xo_pad_state), 4);
        return a >= 1u && a <= 4u && values[1] != 0;
    case XO_REQUEST_MOUSE:                  /* V1.14.0 */
        values[0] = xo_user_memory(program, a, sizeof(struct xo_app_mouse), 4);
        return values[0] != 0;
    case XO_REQUEST_DOC_NAME:               /* V1.15.0: name, capacity */
        if (b > 4096u) return 0;
        values[0] = xo_user_memory(program, a, b, 1);
        return values[0] != 0;
    case XO_REQUEST_DOC_READ:               /* where in it, out, bytes */
        values[1] = xo_user_memory(program, b, c, 1);
        return values[1] != 0;
    case XO_REQUEST_DOC_SIZE_FAR:           /* V1.40.0: where its high word goes */
        values[0] = xo_user_memory(program, a, 4, 4);
        return values[0] != 0;
    case XO_REQUEST_DOC_READ_FAR:           /* V1.40.0: where in it (low, high), out, bytes */
        values[2] = xo_user_memory(program, c, d, 1);
        return values[2] != 0;
    case XO_REQUEST_CHIP_START:             /* V1.49.0 (docs/PUCE-PROGRAMMES.md): the background */
    case XO_REQUEST_CHIP_END:
    case XO_REQUEST_PAD_RUMBLE:             /* V1.85.0: player, big, small: numbers only, bounded by the kernel */
    case XO_REQUEST_UPDATE_BEGIN:           /* V1.87.0: bytes, bounded by kernel/update.c */
    case XO_REQUEST_NET_ASK_OPEN:           /* V1.87.2: nothing given; the kernel looks at the pads itself */
    case XO_REQUEST_PROGRAM_BEHIND:         /* V1.88.0: nothing given */
        return 1;
    case XO_REQUEST_UPDATE_PART:            /* where, its bytes, how many */
        if (c > XO_UPDATE_PART_MOST) return 0;
        values[1] = c ? xo_user_memory(program, b, c, 1) : 0;
        return values[1] != 0;
    case XO_REQUEST_UPDATE_CHECK:           /* the version's place, its room, where the size goes */
        if (!b || b > 64u) return 0;
        values[0] = xo_user_memory(program, a, b, 1);
        values[2] = xo_user_memory(program, c, 4, 4);
        return values[0] && values[2];
    case XO_REQUEST_UPDATE_INSTALL:         /* where the count goes */
        values[0] = xo_user_memory(program, a, 4, 4);
        return values[0] != 0;
    case XO_REQUEST_CHIP_SHADER:            /* shader, bytes, kind, format, elements: all checked again by thread 0 */
        if (b < 36u || b > XO_CHIP_BLOB_MOST || c > XO_CHIP_KIND_PIXEL || e > XO_CHIP_ELEMENTS_MOST) return 0;
        values[0] = xo_user_memory(program, a, b, 4);
        values[3] = e ? xo_user_memory(program, d, e * 12u, 4) : 0;
        return values[0] && (!e || values[3]);
    case XO_REQUEST_CHIP_RUN:               /* list, words: the addresses in it are the program's, checked by thread 0 */
        if (!b || b > XO_CHIP_LIST_MOST) return 0;
        values[0] = xo_user_memory(program, a, b * 4u, 4);
        return values[0] != 0;
    case XO_REQUEST_SOUND_PCM:              /* samples, frames, rate, channels; no frames: the end */
        if (b > XO_PCM_MOST) return 0;
        if (!b) return 1;
        if (c < XO_PCM_RATE_LEAST || c > XO_PCM_RATE_MOST || (d != 1u && d != 2u)) return 0;
        values[0] = xo_user_memory(program, a, b * d * 2u, 2);
        return values[0] != 0;
    case XO_REQUEST_SOUND_WAITING:
    case XO_REQUEST_ORDERS:                 /* V1.17.0 */
        return 1;
    case XO_REQUEST_DOC_NEXT:               /* step, name, capacity, where */
        if ((a != 0u && a != 1u && a != 0xffffffffu) || !c || c > 4096u) return 0;
        values[1] = xo_user_memory(program, b, c, 1);
        values[3] = xo_user_memory(program, d, 8, 4);
        return values[1] && values[3];
    case XO_REQUEST_NET_OPEN:               /* V1.21.0: host, port */
        if (!b || b > 0xffffu) return 0;
        values[0] = xo_user_text(program, a);
        return values[0] != 0;
    case XO_REQUEST_NET_STATE:              /* connection */
    case XO_REQUEST_NET_CLOSE:
        return a >= 1u && a <= XO_NET_CONNECTIONS;
    case XO_REQUEST_NET_SEND:               /* connection, data, bytes */
    case XO_REQUEST_NET_RECEIVE:            /* connection, out, capacity */
        if (a < 1u || a > XO_NET_CONNECTIONS || !c || c > XO_NET_MOST) return 0;
        values[1] = xo_user_memory(program, b, c, 1);
        return values[1] != 0;
    case XO_REQUEST_NET_RANDOM:             /* out, bytes */
        if (!b || b > XO_NET_RANDOM_MOST) return 0;
        values[0] = xo_user_memory(program, a, b, 1);
        return values[0] != 0;
    case XO_REQUEST_CLOCK:
        return 1;
    case XO_REQUEST_FILM_SHOW:              /* picture, width, height, a row's points, shown width and height */
        /* V1.25.0: the chip reads the picture: all of it lies in the program's own memory, in one piece
         * (the rows up to the next 32 too), its start on a page of the chip. */
        if (b < 16u || b > 1920u || c < 16u || c > 1088u || d < b || d > 2048u || (d & 31u) || !e || !f) return 0;
        values[0] = xo_user_memory(program, a, d * 4u * ((c + 31u) & ~31u), 4096);
        return values[0] != 0;
    case XO_REQUEST_GAME_STORE:             /* V1.32.0: kind, data, bytes */
    case XO_REQUEST_GAME_FETCH:             /* kind, out, room */
        if (a > XO_GAME_BATTERY || !c || c > XO_GAME_STORE_MOST) return 0;
        values[1] = xo_user_memory(program, b, c, 1);
        return values[1] != 0;
    case XO_REQUEST_FILE_READ:              /* name, offset, out, bytes */
        values[0] = xo_user_text(program, a);
        values[2] = xo_user_memory(program, c, d, 1);
        return values[0] && values[2];
    case XO_REQUEST_GFX_BLIT:               /* x, y, w, h, pixels: all w * h of them, even those out of the image */
        if (!c || !d || c > 8192u || d > 8192u) return 0;
        values[4] = xo_user_memory(program, e, c * d * 4u, 4);
        return values[4] != 0;
    case XO_REQUEST_GFX_TEXT:               /* x, y, scale, colour, background, text */
        values[5] = xo_user_text(program, f);
        return values[5] != 0;
    case XO_REQUEST_IMAGE_LOAD:             /* name, pixels, how many, width, height */
        if (!c || c > 0x02000000u) return 0;
        values[0] = xo_user_text(program, a);
        values[1] = xo_user_memory(program, b, c * 4u, 4);
        values[3] = xo_user_memory(program, d, 4, 4);
        values[4] = xo_user_memory(program, e, 4, 4);
        return values[0] && values[1] && values[3] && values[4];
    case XO_REQUEST_SAVE_READ:
    case XO_REQUEST_SAVE_WRITE:
        values[0] = xo_user_memory(program, a, b, 1);
        return values[0] != 0;
    case XO_REQUEST_G3D_MESH:               /* corners, how many, indices, how many */
        if (!b || b > XO_SCENE_VERTICES || !d || d > XO_SCENE_INDICES) return 0;
        values[0] = xo_user_memory(program, a, b * 48u, 4);
        values[2] = xo_user_memory(program, c, d * 2u, 2);
        return values[0] && values[2];
    case XO_REQUEST_G3D_DRAW:               /* mesh, pose, light */
        values[1] = xo_user_memory(program, b, 128, 4);
        values[2] = xo_user_memory(program, c, 16, 4);
        return values[1] && values[2];
    default:
        return 0;
    }
}

u32 xo_user_result(u32 code) { return code < XO_USER_CODES ? code : XO_USER_CODES - 1u; }

/* ---- memory on request ---- */
static struct { u32 address, bytes; } loans[XO_PROGRAMS][XO_USER_LOANS];

static u32 whole(u32 bytes) { return (bytes + XO_VM_USER_PAGE - 1u) & ~(XO_VM_USER_PAGE - 1u); }

static u32 free_loan(u32 program) {
    u32 i = 0;
    while (i < XO_USER_LOANS && loans[program][i].bytes) ++i;
    return i;
}

u32 xo_user_can_lend(u32 program, u32 bytes) {
    return program < XO_PROGRAMS && bytes && bytes <= XO_HEAP_END - XO_LEND_BASE
        && free_loan(program) < XO_USER_LOANS;
}

u32 xo_user_lend(u32 program, u32 place, u32 bytes) {
    if (!xo_user_can_lend(program, bytes)) return 0;
    u32 i = free_loan(program);
    if (place < XO_LEND_BASE || place >= XO_HEAP_END || whole(bytes) > XO_HEAP_END - place) return 0;   /* M126. */
    if (xo_vm_user_map(program, place + XO_USER_HEAP_SHIFT, place, whole(bytes), XO_VM_CACHED)) return 0;
    loans[program][i].address = place + XO_USER_HEAP_SHIFT;
    loans[program][i].bytes = whole(bytes);
    return loans[program][i].address;
}

u32 xo_user_take_back(u32 program, u32 address) {
    for (u32 i = 0; program < XO_PROGRAMS && i < XO_USER_LOANS; ++i) {
        if (!loans[program][i].bytes || loans[program][i].address != address) continue;
        xo_vm_user_unmap(program, address, loans[program][i].bytes);
        loans[program][i].bytes = 0;
        return address - XO_USER_HEAP_SHIFT;
    }
    return 0;
}

void xo_user_reset(u32 program) {
    if (program >= XO_PROGRAMS) return;
    for (u32 i = 0; i < XO_USER_LOANS; ++i) loans[program][i].bytes = 0;
    xo_vm_user_clear(program);
}

/* ---- names ---- */
static u32 same(const char *name, const char *upper) {
    for (;; ++name, ++upper) {
        char ch = (*name >= 'a' && *name <= 'z') ? (char)(*name - 'a' + 'A') : *name;
        if (ch != *upper) return 0;
        if (!ch) return 1;
    }
}

u32 xo_user_is_save(const char *name) {
    u32 length = 0;
    if (!name) return 0;
    while (name[length]) ++length;
    return length >= 4u && same(name + length - 4u, ".SAV");
}

/* The kernel's own saves: never a program's (REGLAGES.SAV since M124). */
u32 xo_user_is_kernel_save(const char *name) { return name && (same(name, "WIFI.SAV") || same(name, "REGLAGES.SAV")); }
