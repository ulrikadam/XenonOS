/* V1.87.0 (the user's "pouvoir mettre à jour XenonOS via internet", 23 December 2026): the update package
 * (include/update.h, docs/MISE-A-JOUR.md). Everything in it comes from the network and is treated as hostile
 * until its signature is checked: every length is bounded, every path checked, every file's SHA-256 compared,
 * before the first byte is written. */
#include "update.h"
#include "sign.h"
#include "digest.h"
#include "disk.h"
#include "fat.h"
#include "fat_write.h"
#include "zones.h"
#include "version.h"

#define HEAD 12u                                /* "XOMAJ001" and the list's length. */
#define LIST_MOST (256u * 1024u)

/* The project's key, its public half (scripts/maj.py cle; the secret one stays on the user's computer). */
static const u8 project_key[32] = {0x4c, 0x48, 0x53, 0xb6, 0x2b, 0x18, 0xb5, 0x77, 0x43, 0x6d, 0x75, 0x79, 0xe2, 0x66, 0x01, 0xc7, 0xeb, 0xf4, 0x85, 0xdf, 0x4c, 0x2c, 0xf8, 0xb5, 0x99, 0xd9, 0x11, 0x6f, 0xed, 0xbf, 0x50, 0x7b};
#ifdef XO_UPDATE_TEST_KEY
static u8 test_key[32];
static u32 test_key_set;
/* The PC's tests only (tests/native_video.py builds this file so): another key, theirs. */
void xo_update_test_key(const u8 *key) {
    for (u32 i = 0; i < 32u; ++i) test_key[i] = key[i];
    test_key_set = 1;
}
static const u8 *key_now(void) { return test_key_set ? test_key : project_key; }
/* And memory of theirs (the heap's addresses are the console's): taken in turn, all given back at once. */
static u8 *test_room;
static u32 test_room_bytes, test_used;
void xo_update_test_memory(u8 *room, u32 bytes) {
    test_room = room;
    test_room_bytes = bytes;
    test_used = 0;
}
static void *take(u32 bytes) {
    bytes = (bytes + 15u) & ~15u;
    if (!test_room || bytes > test_room_bytes - test_used) return 0;
    void *p = test_room + test_used;
    test_used += bytes;
    return p;
}
static void give(void *p) { (void)p; }
static void give_all(void) { test_used = 0; }
#else
static const u8 *key_now(void) { return project_key; }
static void *take(u32 bytes) { return xo_heap_take(bytes, XO_OWNER_KERNEL); }
static void give(void *p) { xo_heap_give(p); }
static void give_all(void) {}
#endif

static struct {
    u8 *data;
    u32 bytes, filled;
} up;

void xo_update_forget(void) {
    if (up.data) give(up.data);
    give_all();
    up.data = 0;
    up.bytes = up.filled = 0;
}

u32 xo_update_begin(u32 bytes) {
    xo_update_forget();
    if (bytes < HEAD + 64u || bytes > XO_UPDATE_MOST) return 0;
    up.data = (u8 *)take(bytes);
    if (!up.data) return 0;
    up.bytes = bytes;
    return 1;
}

u32 xo_update_part(u32 offset, const u8 *data, u32 bytes) {
    if (!up.data || !data || offset != up.filled || bytes > XO_UPDATE_PART_MOST || bytes > up.bytes - up.filled) return 0;
    for (u32 i = 0; i < bytes; ++i) up.data[offset + i] = data[i];
    up.filled += bytes;
    return 1;
}

/* ---- the list ---- */
struct entry {
    u32 bytes;
    u8 sha[32];
    const char *path;                           /* In the list, ended by its "\n". */
    u32 path_n;
};

static u32 hex(u8 c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10u : 0xffu;
}

static u32 upper(u32 c) { return c >= 'a' && c <= 'z' ? c - 32u : c; }

/* What an update may write: NOYAU.ELF, or under XENONOS/ (no save, no "..", no name Windows would refuse). */
static u32 allowed(const char *p, u32 n) {
    static const char kernel[] = "NOYAU.ELF", home[] = "XENONOS/";
    if (n == 9u) {
        u32 k = 0;
        while (k < 9u && p[k] == kernel[k]) ++k;
        if (k == 9u) return 1;
    }
    if (n <= 8u || n + 8u >= XO_FATW_PATH) return 0;
    for (u32 k = 0; k < 8u; ++k)
        if (p[k] != home[k]) return 0;
    if (n >= 4u && p[n - 4u] == '.' && upper((u8)p[n - 3u]) == 'S' && upper((u8)p[n - 2u]) == 'A' && upper((u8)p[n - 1u]) == 'V')
        return 0;
    u32 part = 0;
    for (u32 i = 8; i <= n; ++i) {
        if (i == n || p[i] == '/') {
            if (!part || (part == 2u && p[i - 1u] == '.' && p[i - 2u] == '.') || (part == 1u && p[i - 1u] == '.'))
                return 0;
            if (part >= XO_FATW_NAME - 4u) return 0;
            part = 0;
            continue;
        }
        u32 c = (u8)p[i];
        if (c < 32u || c > 126u || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
            return 0;
        part++;
    }
    return 1;
}

/* "V1.87.0" -> 1 87 0 (each below 1000); 0 when it is not so written. */
static u32 version_of(const char *v, u32 n, u32 out[3]) {
    u32 at = 0, k = 0;
    if (!n || v[0] != 'V') return 0;
    for (u32 i = 1; i <= n; ++i) {
        if (i == n || v[i] == '.') {
            if (k >= 3u || i == at + 1u) return 0;
            k++;
            at = i;
            continue;
        }
        if (v[i] < '0' || v[i] > '9') return 0;
        out[k] = out[k] * 10u + (u32)(v[i] - '0');
        if (out[k] >= 1000u) return 0;
    }
    return k == 3u;
}

/* The head, the list and its signature, from what has come: the list's place and its entries (`entries` may be
 * 0: only counted). 0 when it is not all there, not well made, or not signed by the project's key. */
static u32 read_list(const char **version, u32 *version_n, struct entry *entries, u32 *count, u32 *total) {
    static const u8 magic[8] = {'X', 'O', 'M', 'A', 'J', '0', '0', '1'};
    if (!up.data || up.filled < HEAD) return 0;
    for (u32 i = 0; i < 8u; ++i)
        if (up.data[i] != magic[i]) return 0;
    u32 n = (u32)up.data[8] << 24 | (u32)up.data[9] << 16 | (u32)up.data[10] << 8 | up.data[11];
    if (!n || n > LIST_MOST || up.filled < HEAD + n + 64u) return 0;
    const char *list = (const char *)up.data + HEAD;
    if (list[n - 1u] != '\n' || !xo_sign_check(up.data + HEAD + n, up.data + HEAD, n, key_now())) return 0;
    u32 sum = HEAD + n + 64u, files = 0, seen_version = 0;
    for (u32 at = 0; at < n;) {
        u32 end = at;
        while (list[end] != '\n') ++end;
        const char *line = list + at;
        u32 len = end - at;
        if (len > 8u && line[0] == 'v' && line[1] == 'e' && line[2] == 'r' && line[3] == 's' && line[4] == 'i'
            && line[5] == 'o' && line[6] == 'n' && line[7] == ' ' && !seen_version && len - 8u < 16u) {
            *version = line + 8;
            *version_n = len - 8u;
            seen_version = 1;
        } else if (len > 8u && line[0] == 'f' && line[1] == 'i' && line[2] == 'c' && line[3] == 'h' && line[4] == 'i'
                   && line[5] == 'e' && line[6] == 'r' && line[7] == ' ') {
            u32 i = 8, bytes = 0;
            if (files >= XO_UPDATE_FILES_MOST) return 0;
            for (; i < len && line[i] >= '0' && line[i] <= '9'; ++i) {
                if (bytes > (XO_UPDATE_MOST - (u32)(line[i] - '0')) / 10u) return 0;
                bytes = bytes * 10u + (u32)(line[i] - '0');
            }
            if (i == 8u || i + 66u >= len || line[i] != ' ' || line[i + 65u] != ' ') return 0;
            u8 sha[32];
            for (u32 k = 0; k < 32u; ++k) {
                u32 hi = hex((u8)line[i + 1u + 2u * k]), lo = hex((u8)line[i + 2u + 2u * k]);
                if (hi > 15u || lo > 15u) return 0;
                sha[k] = (u8)(hi << 4 | lo);
            }
            const char *path = line + i + 66u;
            u32 path_n = len - (i + 66u);
            if (!allowed(path, path_n) || bytes > XO_UPDATE_MOST - sum) return 0;
            if (entries) {
                entries[files].bytes = bytes;
                for (u32 k = 0; k < 32u; ++k) entries[files].sha[k] = sha[k];
                entries[files].path = path;
                entries[files].path_n = path_n;
            }
            sum += bytes;
            files++;
        } else {
            return 0;
        }
        at = end + 1u;
    }
    if (!seen_version || !files) return 0;
    *count = files;
    *total = sum;
    return 1;
}

static u32 newer(const char *v, u32 n) {
    u32 theirs[3] = {0, 0, 0}, ours[3] = {0, 0, 0};
    static const char mine[] = XO_VERSION;
    if (!version_of(v, n, theirs) || !version_of(mine, sizeof(mine) - 1u, ours)) return XO_UPDATE_NONE;
    for (u32 k = 0; k < 3u; ++k)
        if (theirs[k] != ours[k]) return theirs[k] > ours[k] ? XO_UPDATE_NEWER : XO_UPDATE_OLDER;
    return XO_UPDATE_SAME;
}

u32 xo_update_check(char *version, u32 capacity, u32 *total) {
    const char *v = 0;
    u32 v_n = 0, count = 0, sum = 0;
    if (version && capacity) version[0] = 0;
    if (!read_list(&v, &v_n, 0, &count, &sum)) return XO_UPDATE_NONE;
    if (version && capacity) {
        u32 k = 0;
        for (; k < v_n && k + 1u < capacity; ++k) version[k] = v[k];
        version[k] = 0;
    }
    if (total) *total = sum;
    return newer(v, v_n);
}

/* ---- the install ---- */
static u32 write_one(const struct entry *e, const u8 *data, u32 stamp) {
    char folder[XO_FATW_PATH], name[XO_FATW_NAME];
    u32 cut = 0, written = 0;
    for (u32 i = 0; i < e->path_n; ++i)
        if (e->path[i] == '/') cut = i;
    for (u32 i = 0; i < cut; ++i) folder[i] = e->path[i];
    folder[cut] = 0;
    u32 k = 0;
    for (u32 i = cut + 1u; i < e->path_n; ++i) name[k++] = e->path[i];
    name[k] = 0;
    for (u32 i = 0; i <= cut; ++i) {            /* Each folder of its way, made when it is not there. */
        if (i != cut && folder[i] != '/') continue;
        char c = folder[i];
        folder[i] = 0;
        u32 code = xo_disk_key_folder(folder, stamp);
        folder[i] = c;
        if (code) return code;
    }
    return xo_disk_key_replace(folder, name, (u8 *)data, e->bytes, stamp, &written);
}

static u32 old_kernel(u8 **out, u32 *bytes) {
    struct xo_fat_entry page[8];
    u32 problem = 0, done = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    *out = 0;
    *bytes = 0;
    if (!fs) return 0;
    for (u32 skip = 0; skip < 4096u;) {
        u32 count = 0, more = 0;
        if (xo_fat_list(fs, 0, skip, page, 8, &count, &more)) return 0;
        for (u32 i = 0; i < count; ++i) {
            static const char want[] = "NOYAU.ELF";
            u32 k = 0;
            while (k < 9u && upper((u8)page[i].name[k]) == (u8)want[k]) ++k;
            if (k != 9u || page[i].name[9] || page[i].directory || !page[i].size || page[i].size > (16u << 20)) continue;
            u8 *copy = (u8 *)take(page[i].size);
            if (!copy) return 0;
            if (xo_fat_read(fs, page[i].cluster, page[i].size, 0, copy, page[i].size, &done) || done != page[i].size) {
                give(copy);
                return 0;
            }
            *out = copy;
            *bytes = page[i].size;
            return 1;
        }
        if (!more || !count) return 0;
        skip += count;
    }
    return 0;
}

u32 xo_update_install(u32 stamp, u32 *files) {
    const char *v = 0;
    u32 v_n = 0, count = 0, sum = 0, kernel = 0xffffffffu, done = 0;
    if (files) *files = 0;
    if (!up.data) return XO_UPDATE_INCOMPLETE;
    if (!read_list(&v, &v_n, 0, &count, &sum)) return up.filled < up.bytes ? XO_UPDATE_INCOMPLETE : XO_UPDATE_SIGNATURE;
    if (sum != up.bytes || up.filled != up.bytes) return XO_UPDATE_INCOMPLETE;
    if (newer(v, v_n) != XO_UPDATE_NEWER) return XO_UPDATE_NOT_NEWER;
    struct entry *list = (struct entry *)take(count * (u32)sizeof(struct entry));
    if (!list) return XO_UPDATE_MEMORY;
    read_list(&v, &v_n, list, &count, &sum);
    u32 n = (u32)up.data[8] << 24 | (u32)up.data[9] << 16 | (u32)up.data[10] << 8 | up.data[11];
    u32 at = HEAD + n + 64u, code = XO_UPDATE_OK;
    for (u32 i = 0; i < count && !code; ++i) {   /* Every file first: nothing is written for a damaged one. */
        struct xo_digest h;
        u8 sum256[32], differ = 0;
        xo_digest_start(&h, XO_SHA256);
        xo_digest_add(&h, up.data + at, list[i].bytes);
        xo_digest_finish(&h, sum256);
        for (u32 k = 0; k < 32u; ++k) differ |= (u8)(sum256[k] ^ list[i].sha[k]);
        if (differ) code = XO_UPDATE_DAMAGED;
        if (list[i].path_n == 9u && list[i].path[0] == 'N') kernel = i;
        at += list[i].bytes;
    }
    at = HEAD + n + 64u;
    for (u32 i = 0; i < count && !code; ++i) {   /* Then XENONOS's files; the kernel last. */
        if (i != kernel && write_one(&list[i], up.data + at, stamp)) code = XO_UPDATE_WRITE;
        if (!code && i != kernel) done++;
        at += list[i].bytes;
    }
    if (!code && kernel != 0xffffffffu) {
        u8 *old = 0;
        u32 old_bytes = 0, written = 0;
        at = HEAD + n + 64u;
        for (u32 i = 0; i < kernel; ++i) at += list[i].bytes;
        old_kernel(&old, &old_bytes);
        if (xo_disk_key_new_kernel(old, old_bytes, up.data + at, list[kernel].bytes, stamp, &written)) code = XO_UPDATE_WRITE;
        else done++;
        if (old) give(old);
    }
    give(list);
    if (files) *files = done;
    return code;
}
