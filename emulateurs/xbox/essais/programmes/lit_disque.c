/* XBOX.XOA (GPL-2.0): trial program lit_disque (essais/essai_xiso.py): the whole disc D: read through the kernel.
 *
 * Every directory from the root, depth first (NtOpenFile with FILE_DIRECTORY_FILE, NtQueryDirectoryFile with the
 * mask "*"), every file opened (NtOpenFile) and read to its end by NtReadFile at its position, in pieces of 1000,
 * 4096, 65536 and 333 bytes in turn, its CRC-32 computed. For each entry a line, never printed whole (too many for
 * DbgPrint's 4 KiB): "D path\n" for a directory, "F path size CRC\n" for a file (the path from the root, '\'
 * between its names; the CRC in 8 hexadecimal capitals); the CRC-32 of each line summed. Then by DbgPrint:
 *   LIT_DISQUE : n DOSSIERS, n FICHIERS, n OCTETS, SOMME XXXXXXXX
 *   LIT_DISQUE : PLUS GRAND path size CRC
 *   LIT_DISQUE : PLUS PROFOND path
 *   LIT_DISQUE : ERREURS n
 * essai_xiso.py computes the same from the files it put in the image. Returns the errors met (a status that is not
 * the one expected, a size that differs from the listing's). */
#include "xboxkrnl.h"

#define PATH_MOST 600u
#define STACK_MOST 48u
#define PREFIX "\\??\\D:"

static char pending[STACK_MOST][PATH_MOST];     /* the directories still to list (their full path) */
static u32 pending_n;
static u8 buffer[65536];
static u8 info[0x40 + 256];
static u32 crc_table[256];
static struct { u16 length, maximum; u32 buffer; } ostring, mask_string;
static struct { u32 root, name, attributes; } oattr;
static char line[PATH_MOST + 40];
static char biggest[PATH_MOST + 40], deepest[PATH_MOST];
static u32 biggest_size, deepest_depth;
static u32 directories, files, total_bytes, sum, errors;

static u32 length_of(const char *s) {
    u32 n = 0;
    while (s[n]) ++n;
    return n;
}

static void copy_text(char *to, const char *from, u32 room) {
    u32 n = 0;
    while (from[n] && n + 1u < room) {
        to[n] = from[n];
        ++n;
    }
    to[n] = 0;
}

static u32 crc_update(u32 crc, const u8 *p, u32 n) {
    for (u32 i = 0; i < n; ++i) crc = crc_table[(crc ^ p[i]) & 0xFFu] ^ (crc >> 8);
    return crc;
}

static u32 attributes_of(const char *path) {
    ostring.length = (u16)length_of(path);
    ostring.maximum = (u16)(ostring.length + 1u);
    ostring.buffer = (u32)path;
    oattr.root = 0;
    oattr.name = (u32)&ostring;
    oattr.attributes = XBOX_OBJ_CASE_INSENSITIVE;
    return (u32)&oattr;
}

static u32 open_path(u32 *h, const char *path, u32 options) {
    u32 iosb[2] = {0, 0};
    *h = 0;
    return NtOpenFile((u32)h, XBOX_GENERIC_READ | XBOX_SYNCHRONIZE, attributes_of(path), (u32)iosb,
                      XBOX_FILE_SHARE_READ, options | XBOX_FILE_SYNCHRONOUS_IO_NONALERT);
}

/* "text" + number in decimal, or in 8 hexadecimal capitals. */
static u32 put_text(char *to, u32 at, const char *text) {
    while (*text && at + 1u < sizeof(line)) to[at++] = *text++;
    to[at] = 0;
    return at;
}
static u32 put_dec(char *to, u32 at, u32 v) {
    char d[10];
    u32 n = 0;
    do {
        d[n++] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v);
    while (n && at + 1u < sizeof(line)) to[at++] = d[--n];
    to[at] = 0;
    return at;
}
static u32 put_hex(char *to, u32 at, u32 v) {
    for (u32 k = 0; k < 8u && at + 1u < sizeof(line); ++k) to[at++] = "0123456789ABCDEF"[(v >> (28u - 4u * k)) & 15u];
    to[at] = 0;
    return at;
}

/* The path from the root (without the "\??\D:" prefix and its '\'). */
static const char *relative(const char *full) {
    const char *p = full + length_of(PREFIX);
    return *p == '\\' ? p + 1 : p;
}

static void count_line(void) {
    sum += ~crc_update(0xFFFFFFFFu, (const u8 *)line, length_of(line));
}

static void read_file(const char *full, u32 listed) {
    static const u32 pieces[4] = {1000u, 4096u, 65536u, 333u};
    u32 h, status, crc = 0xFFFFFFFFu, size = 0, turn = 0, at;
    status = open_path(&h, full, XBOX_FILE_NON_DIRECTORY_FILE);
    if (status) {
        DbgPrint("LIT_DISQUE : FICHIER %s : OUVERTURE %08X\n", relative(full), status);
        errors++;
        return;
    }
    for (u32 guard = 0; guard < 100000u; ++guard) {
        u32 iosb[2] = {0, 0}, want = pieces[turn++ & 3u];
        status = NtReadFile(h, 0, 0, 0, (u32)iosb, (u32)buffer, want, 0);
        if (status == XBOX_STATUS_END_OF_FILE) break;
        if (status || iosb[1] == 0u || iosb[1] > want) {
            DbgPrint("LIT_DISQUE : FICHIER %s : LECTURE %08X (%u)\n", relative(full), status, iosb[1]);
            errors++;
            break;
        }
        crc = crc_update(crc, buffer, iosb[1]);
        size += iosb[1];
    }
    NtClose(h);
    crc = ~crc;
    if (size != listed) {
        DbgPrint("LIT_DISQUE : FICHIER %s : %u OCTETS LUS, %u DANS LA LISTE\n", relative(full), size, listed);
        errors++;
    }
    files++;
    total_bytes += size;
    at = put_text(line, 0, "F ");
    at = put_text(line, at, relative(full));
    at = put_text(line, at, " ");
    at = put_dec(line, at, size);
    at = put_text(line, at, " ");
    at = put_hex(line, at, crc);
    put_text(line, at, "\n");
    count_line();
    if (size > biggest_size || !biggest[0]) {
        biggest_size = size;
        line[length_of(line) - 1u] = 0;
        copy_text(biggest, line + 2, sizeof(biggest));
    }
}

static void list_directory(const char *full, u32 depth) {
    u32 h, status, restart = 1;
    status = open_path(&h, full, XBOX_FILE_DIRECTORY_FILE);
    if (status) {
        DbgPrint("LIT_DISQUE : DOSSIER %s : OUVERTURE %08X\n", relative(full), status);
        errors++;
        return;
    }
    mask_string.length = 1;
    mask_string.maximum = 2;
    mask_string.buffer = (u32)"*";
    for (u32 guard = 0; guard < 100000u; ++guard, restart = 0) {
        u32 iosb[2] = {0, 0}, n, attributes, size, at;
        static char child[PATH_MOST];
        status = NtQueryDirectoryFile(h, 0, 0, 0, (u32)iosb, (u32)info, sizeof(info), XBOX_FILE_DIRECTORY_INFORMATION,
                                      (u32)&mask_string, restart);
        if (status == XBOX_STATUS_NO_MORE_FILES || (restart && status == XBOX_STATUS_NO_SUCH_FILE)) break;
        if (status) {
            DbgPrint("LIT_DISQUE : DOSSIER %s : LISTE %08X\n", relative(full), status);
            errors++;
            break;
        }
        n = *(u32 *)(info + 0x3C);
        attributes = *(u32 *)(info + 0x38);
        size = *(u32 *)(info + 0x28);
        at = put_text(child, 0, full);
        if (at + n + 2u >= PATH_MOST) {
            errors++;
            continue;
        }
        if (at && child[at - 1u] != '\\') child[at++] = '\\';     /* (the root's path ends with it) */
        for (u32 i = 0; i < n; ++i) child[at++] = (char)info[0x40 + i];
        child[at] = 0;
        if (attributes & XBOX_FILE_ATTRIBUTE_DIRECTORY) {
            directories++;
            at = put_text(line, 0, "D ");
            at = put_text(line, at, relative(child));
            put_text(line, at, "\n");
            count_line();
            if (depth + 1u > deepest_depth) {
                deepest_depth = depth + 1u;
                copy_text(deepest, relative(child), sizeof(deepest));
            }
            if (pending_n < STACK_MOST) copy_text(pending[pending_n++], child, PATH_MOST);
            else errors++;
        } else {
            read_file(child, size);
        }
    }
    NtClose(h);
}

int main(void) {
    static u32 depth_of[STACK_MOST];
    for (u32 i = 0; i < 256u; ++i) {
        u32 c = i;
        for (u32 k = 0; k < 8u; ++k) c = (c & 1u) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crc_table[i] = c;
    }
    copy_text(pending[0], PREFIX "\\", PATH_MOST);
    pending_n = 1;
    depth_of[0] = 0;
    while (pending_n) {
        static char here[PATH_MOST];
        u32 depth;
        --pending_n;
        copy_text(here, pending[pending_n], PATH_MOST);
        depth = depth_of[pending_n];
        {
            u32 before = pending_n;
            list_directory(here, depth);
            for (u32 k = before; k < pending_n; ++k) depth_of[k] = depth + 1u;
        }
    }
    DbgPrint("LIT_DISQUE : %u DOSSIERS, %u FICHIERS, %u OCTETS, SOMME %08X\n", directories, files, total_bytes, sum);
    DbgPrint("LIT_DISQUE : PLUS GRAND %s\n", biggest);
    DbgPrint("LIT_DISQUE : PLUS PROFOND %s\n", deepest);
    DbgPrint("LIT_DISQUE : ERREURS %u\n", errors);
    return (int)errors;
}
