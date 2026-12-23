#include "app.h"

/* Loader for XenonOS programs. The file comes from removable media and is
 * treated as untrusted data: every offset, size and address is checked
 * before any byte of memory is written. This protects the kernel from a
 * damaged or wrong file (xenon.elf itself is refused: wrong addresses); it
 * does not make running a program safe, since a loaded program has full
 * control of the machine.
 */
#define IMAGE_END (XO_APP_END - XO_APP_STACK_BYTES)
#define MAX_SEGMENTS 8u
#define CHUNK 4096u

static u32 be16(const u8 *p) { return ((u32)p[0] << 8) | p[1]; }
static u32 be32(const u8 *p) { return (be16(p) << 16) | be16(p + 2); }

static char upper(char ch) { return (ch >= 'a' && ch <= 'z') ? (char)(ch - 'a' + 'A') : ch; }

u32 xo_app_is_program(const char *name) {
    u32 length = 0;
    if (!name) return 0;
    while (name[length]) ++length;
    return length > 4u && name[length - 4u] == '.' && upper(name[length - 3u]) == 'X'
           && upper(name[length - 2u]) == 'O' && upper(name[length - 1u]) == 'A';
}

u32 xo_app_find(struct xo_fat *fs, u32 directory, const char *name, struct xo_fat_entry *out) {
    struct xo_fat_entry page[8];
    if (!fs || !name || !out || !name[0]) return 1;
    for (u32 skip = 0;;) {
        u32 count = 0, more = 0;
        if (xo_fat_list(fs, directory, skip, page, 8, &count, &more)) return 1;
        for (u32 i = 0; i < count; ++i) {
            u32 k = 0;
            while (name[k] && upper(name[k]) == upper(page[i].name[k])) ++k;
            if (name[k] || page[i].name[k] || page[i].directory) continue;
            for (u32 n = 0; n < XO_FAT_NAME_BYTES; ++n) out->name[n] = page[i].name[n];
            out->directory = 0;
            out->size = page[i].size;
            out->cluster = page[i].cluster;
            out->attributes = page[i].attributes;
            return 0;
        }
        if (!more || !count) return 1;
        skip += count;
    }
}

/* V1.86.0 (the user's "réorganiser la structure de la clé", then "Dossier XENONOS", 23 December 2026): the key's
 * system in one folder, XENONOS, each kind of thing in its own folder there; a key still laid out as before (APP,
 * APP\Emulator, the root) is read as it is: the new place first, then the old one. */
static const char *const new_places[XO_PLACES] = {"PROGRAMMES", "EMULATEURS", "BIOS", "THEMES", "LANGUES", "SYSTEME",
                                                  "SAUVEGARDES"};

static u32 old_app(struct xo_fat *fs, u32 *cluster);

u32 xo_place(struct xo_fat *fs, u32 which, u32 *cluster) {
    u32 home = 0, app = 0;
    if (!fs || !cluster || which >= XO_PLACES) return 0;
    if (xo_app_folder_in(fs, 0, XO_HOME_FOLDER, &home) && xo_app_folder_in(fs, home, new_places[which], cluster)) return 1;
    switch (which) {                                    /* The old places. */
    case XO_PLACE_PROGRAMS: case XO_PLACE_BIOS: case XO_PLACE_SYSTEM: return old_app(fs, cluster);
    case XO_PLACE_EMULATORS: return old_app(fs, &app) && xo_app_folder_in(fs, app, "EMULATOR", cluster);
    case XO_PLACE_THEMES: return old_app(fs, &app) && xo_app_folder_in(fs, app, "THEMES", cluster);
    case XO_PLACE_LANGUAGES: return old_app(fs, &app) && xo_app_folder_in(fs, app, "LANGUES", cluster);
    default: *cluster = 0; return 1;                    /* The saves: the root. */
    }
}

u32 xo_place_new(struct xo_fat *fs, u32 which, u32 *cluster) {
    u32 home = 0;
    return fs && cluster && which < XO_PLACES && xo_app_folder_in(fs, 0, XO_HOME_FOLDER, &home)
           && xo_app_folder_in(fs, home, new_places[which], cluster);
}

/* The programs' folder: XENONOS\Programmes, else APP (V1.22.0). */
u32 xo_app_folder(struct xo_fat *fs, u32 *cluster) {
    return xo_place(fs, XO_PLACE_PROGRAMS, cluster);
}

static u32 old_app(struct xo_fat *fs, u32 *cluster) {
    struct xo_fat_entry page[8];
    if (!fs || !cluster) return 0;
    for (u32 skip = 0; skip < 4096u;) {
        u32 count = 0, more = 0;
        if (xo_fat_list(fs, 0, skip, page, 8, &count, &more)) return 0;
        for (u32 i = 0; i < count; ++i) {
            const char *n = page[i].name;
            if (page[i].directory && upper(n[0]) == 'A' && upper(n[1]) == 'P' && upper(n[2]) == 'P' && !n[3]) {
                *cluster = page[i].cluster;
                return 1;
            }
        }
        if (!more || !count) return 0;
        skip += count;
    }
    return 0;
}

u32 xo_app_folder_in(struct xo_fat *fs, u32 parent, const char *name, u32 *cluster) {
    struct xo_fat_entry page[8];
    if (!fs || !name || !cluster) return 0;
    for (u32 skip = 0; skip < 4096u;) {
        u32 count = 0, more = 0;
        if (xo_fat_list(fs, parent, skip, page, 8, &count, &more)) return 0;
        for (u32 i = 0; i < count; ++i) {
            u32 k = 0;
            if (!page[i].directory) continue;
            while (k + 1u < XO_FAT_NAME_BYTES && name[k] && upper(page[i].name[k]) == upper(name[k])) ++k;
            if (!name[k] && !page[i].name[k]) {
                *cluster = page[i].cluster;
                return 1;
            }
        }
        if (!more || !count) return 0;
        skip += count;
    }
    return 0;
}

u32 xo_app_locate(struct xo_fat *fs, const char *name, struct xo_fat_entry *out, u32 *directory) {
    u32 app = 0;
    if (!directory) return 1;
    if (xo_app_folder(fs, &app) && !xo_app_find(fs, app, name, out)) {
        *directory = app;
        return 0;
    }
    *directory = 0;
    return xo_app_find(fs, 0, name, out);
}

/* Everything comes from the key: each place and length is checked against
 * the file before it is read, the sections' table is read where the
 * pictogram goes (at most XO_APP_ICON_BYTES), and only a section of the
 * exact size, name and header is taken. */
u32 xo_app_icon(struct xo_fat *fs, const struct xo_fat_entry *file, u8 *out) {
    u8 head[52];
    u32 done = 0, size = file ? file->size : 0;
    if (!fs || !out || size < 52u || xo_fat_read(fs, file->cluster, size, 0, head, 52u, &done) || done != 52u) return 0;
    if (head[0] != 0x7fu || head[1] != 'E' || head[2] != 'L' || head[3] != 'F' || head[4] != 1u || head[5] != 2u) return 0;
    u32 table = be32(head + 32), each = be16(head + 46), count = be16(head + 48), names = be16(head + 50);
    if (each != 40u || !count || count > XO_APP_ICON_BYTES / 40u || names >= count || table > size
        || count * 40u > size - table)
        return 0;
    if (xo_fat_read(fs, file->cluster, size, table, out, count * 40u, &done) || done != count * 40u) return 0;
    u32 words = be32(out + names * 40u + 16u), words_size = be32(out + names * 40u + 20u);
    if (words > size || words_size > size - words) return 0;
    for (u32 i = 0; i < count; ++i) {
        const u8 *s = out + i * 40u;
        u32 name = be32(s), at = be32(s + 16), bytes = be32(s + 20);
        u8 seen[10];
        if (bytes != XO_APP_ICON_BYTES || at > size || bytes > size - at || name >= words_size || words_size - name < 10u)
            continue;
        if (xo_fat_read(fs, file->cluster, size, words + name, seen, 10u, &done) || done != 10u) continue;
        static const u8 wanted[10] = ".xo_icone";
        u32 same = 1;
        for (u32 k = 0; k < 10u; ++k) same &= seen[k] == wanted[k];
        if (!same) continue;
        if (xo_fat_read(fs, file->cluster, size, at, out, XO_APP_ICON_BYTES, &done) || done != XO_APP_ICON_BYTES) return 0;
        if (out[0] != 'X' || out[1] != 'O' || out[2] != 'I' || out[3] != 'C' || out[4] != 1u || out[5] != 96u
            || out[6] != 40u || out[7] != 0u || out[8u + XO_APP_ICON_LABEL - 1u] != 0u)
            return 0;
        return 1;
    }
    return 0;
}

struct segment { u32 offset, address, file_bytes, memory_bytes; };

static u32 fetch(struct xo_fat *fs, const struct xo_fat_entry *file, u32 offset, u8 *out, u32 bytes) {
    u32 done = 0;
    if (xo_fat_read(fs, file->cluster, file->size, offset, out, bytes, &done) || done != bytes)
        return XO_APP_READ_ERROR;
    return XO_APP_OK;
}

_Static_assert(!(XO_APP_SECOND & 0xffffu) && XO_APP_SECOND >= XO_APP_END, "whole pages, after the first one's");

u32 xo_app_base(u32 program) { return program == 0 ? XO_APP_BASE : program < XO_PROGRAMS ? XO_APP_SECOND : 0; }

static u32 tasks[XO_PROGRAMS];

u32 xo_app_tasks(u32 program) { return program < XO_PROGRAMS ? tasks[program] : 0; }

static u32 needs[XO_PROGRAMS];                 /* V1.20.0: from 13, the vector unit. */

u32 xo_app_needs(u32 program) { return program < XO_PROGRAMS ? needs[program] : 0; }

u32 xo_app_load(struct xo_fat *fs, const struct xo_fat_entry *file, u32 program, u32 *entry) {
    u8 head[52u + MAX_SEGMENTS * 32u];
    struct segment load[MAX_SEGMENTS];
    if (program >= XO_PROGRAMS) return XO_APP_BAD_ARGUMENT;
    tasks[program] = 0;
    needs[program] = 0;
    if (!fs || !file || !entry || file->directory) return XO_APP_BAD_ARGUMENT;
    *entry = 0;
    if (file->size < 52u + 32u || file->size > IMAGE_END - XO_APP_BASE) return XO_APP_NOT_PROGRAM;
    u32 have = file->size < sizeof(head) ? file->size : (u32)sizeof(head);
    if (fetch(fs, file, 0, head, have)) return XO_APP_READ_ERROR;
    /* ELF32, big-endian, version 1, executable, PowerPC. */
    if (head[0] != 0x7f || head[1] != 'E' || head[2] != 'L' || head[3] != 'F')
        return XO_APP_NOT_PROGRAM;
    if (head[4] != 1 || head[5] != 2 || head[6] != 1 || be16(head + 16) != 2u
        || be16(head + 18) != 20u) return XO_APP_BAD_FORMAT;
    u32 table = be32(head + 28), size = be16(head + 42), number = be16(head + 44);
    if (size != 32u || !number || number > MAX_SEGMENTS || table < 52u
        || table > have || number * 32u > have - table) return XO_APP_BAD_FORMAT;

    /* A program without rights is linked XO_APP_USER_SHIFT higher: that is
     * where translation shows it its memory, which is the same program
     * area. Every one of its segments must then be up there; from here on
     * the addresses are the memory's. */
    u32 count = 0, shift = 0, first = 1;
    for (u32 i = 0; i < number; ++i) {
        const u8 *p = head + table + i * 32u;
        if (be32(p) != 1u) continue;                         /* Only PT_LOAD matters. */
        struct segment s = {be32(p + 4), be32(p + 12), be32(p + 16), be32(p + 20)};
        if (be32(p + 8) != s.address) return XO_APP_BAD_FORMAT;
        if (first && s.address >= XO_APP_USER_SHIFT) shift = XO_APP_USER_SHIFT;
        first = 0;
        if (s.address < shift) return XO_APP_BAD_ADDRESS;
        s.address -= shift;
        if (!s.memory_bytes || s.file_bytes > s.memory_bytes) return XO_APP_BAD_FORMAT;
        if (s.offset > file->size || s.file_bytes > file->size - s.offset) return XO_APP_BAD_FORMAT;
        /* Entirely inside the program area, below its stack; no wrap-around. */
        if (s.address < XO_APP_BASE || s.address >= IMAGE_END
            || s.memory_bytes > IMAGE_END - s.address) return XO_APP_BAD_ADDRESS;
        for (u32 k = 0; k < count; ++k)
            if (s.address < load[k].address + load[k].memory_bytes
                && load[k].address < s.address + s.memory_bytes) return XO_APP_BAD_ADDRESS;
        load[count++] = s;
    }
    if (!count) return XO_APP_BAD_FORMAT;
    /* One with all rights only runs where it is linked. */
    if (program && !shift) return XO_APP_NOT_ALONE;

    /* The header is read from the file, so it is judged before any copy. */
    u8 header[16];
    u32 found = 0;
    for (u32 k = 0; k < count && !found; ++k) {
        if (load[k].address != XO_APP_BASE || load[k].file_bytes < 16u) continue;
        if (fetch(fs, file, load[k].offset, header, 16)) return XO_APP_READ_ERROR;
        found = 1;
    }
    if (!found || be32(header) != (shift ? XO_APP_USER_MAGIC : XO_APP_MAGIC)) return XO_APP_BAD_HEADER;
    /* Services are only ever added: older programs keep working. */
    if (!be32(header + 4) || be32(header + 4) > XO_API_VERSION) return XO_APP_BAD_VERSION;
    u32 start = be32(header + 8), inside = 0;
    if (start < shift) return XO_APP_BAD_HEADER;
    start -= shift;
    for (u32 k = 0; k < count; ++k)
        if (start >= load[k].address && start - load[k].address < load[k].file_bytes) inside = 1;
    if (!inside || (start & 3u) || start < XO_APP_BASE + 16u) return XO_APP_BAD_HEADER;

    u32 move = xo_app_base(program) - XO_APP_BASE;      /* From where it is linked to where it is. */
    for (u32 k = 0; k < count; ++k) {
        u8 *memory = xo_app_memory(load[k].address + move, load[k].memory_bytes);
        if (!memory) return XO_APP_BAD_ADDRESS;
        for (u32 done = 0; done < load[k].file_bytes;) {
            u32 chunk = load[k].file_bytes - done;
            if (chunk > CHUNK) chunk = CHUNK;
            if (fetch(fs, file, load[k].offset + done, memory + done, chunk)) return XO_APP_READ_ERROR;
            done += chunk;
        }
        for (u32 i = load[k].file_bytes; i < load[k].memory_bytes; ++i) memory[i] = 0;
        /* Instructions were written as data: publish them to the CPU. */
        u32 from = load[k].address & ~127u;
        xo_flush_code(from + move, ((load[k].address + load[k].memory_bytes + 127u) & ~127u) - from);
    }
    /* That word was zero, "reserved", before version 9. */
    if (shift) tasks[program] = be32(header + 12) < XO_TASKS_MOST ? be32(header + 12) : XO_TASKS_MOST;
    needs[program] = be32(header + 4);
    *entry = start + shift;                 /* XO_APP_USER_SHIFT or above: to be run without rights. */
    return XO_APP_OK;
}
