/* V1.36.0: a shared folder of a NAS as a volume (include/nas.h). */
#include "nas.h"

/* A name seen, in the table: its folder's number, the next one in its bucket, its length in bytes (UTF-16),
 * then the name, padded to four bytes. Its number: where it starts / 4, + 1 (0 is the share's top). */
#define NODE_HEAD 12u
#define DEPTH_MOST 64u

static u32 get32(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }
static void put32(u8 *p, u32 v) {
    for (u32 i = 0; i < 4u; ++i) p[i] = (u8)(v >> (8u * i));
}
static void wipe(void *at, u32 bytes) {
    volatile u8 *p = (volatile u8 *)at;
    for (u32 i = 0; i < bytes; ++i) p[i] = 0;
}
static void text_copy(char *to, const char *from, u32 size) {
    u32 i = 0;
    for (; from && from[i] && i + 1u < size; ++i) to[i] = from[i];
    for (; i < size; ++i) to[i] = 0;
}

static u32 nas_list(struct xo_fat *fs, u32 directory, u32 skip, struct xo_fat_entry *out, u32 max, u32 *count,
                    u32 *more);
static u32 nas_file(struct xo_fat *fs, u32 first, u32 size, u32 offset, u8 *out, u32 bytes, u32 *done);

static void forget_names(struct xo_nas *nas) {
    for (u32 i = 0; nas->buckets && i < XO_NAS_BUCKETS; ++i) nas->buckets[i] = 0;
    nas->nodes_used = 0;
    nas->listed = nas->count = nas->truncated = nas->full = 0;
    nas->generation += 1u;
}

void xo_nas_init(struct xo_nas *nas, u8 *memory, const struct xo_smb_io *io, const struct xo_nas_link *link) {
    wipe(nas, sizeof(*nas));
    nas->io.self = io->self;
    nas->io.send = io->send;
    nas->io.receive = io->receive;
    nas->io.pump = io->pump;
    nas->io.now_ms = io->now_ms;
    nas->link.self = link->self;
    nas->link.connect = link->connect;
    nas->link.hang_up = link->hang_up;
    nas->link.random = link->random;
    nas->link.filetime = link->filetime;
    nas->volume.list = nas_list;
    nas->volume.file = nas_file;
    xo_nas_attach(nas, memory);
}

void xo_nas_attach(struct xo_nas *nas, u8 *memory) {
    xo_nas_hang_up(nas);
    nas->buffer = memory;
    nas->nodes = memory ? memory + XO_SMB_BUFFER : 0;
    nas->buckets = memory ? (u32 *)(nas->nodes + XO_NAS_NODES) : 0;
    nas->entries = memory ? (struct xo_nas_entry *)(nas->buckets + XO_NAS_BUCKETS) : 0;
    nas->order = memory ? (u32 *)(nas->entries + XO_NAS_LIST_MOST) : 0;
    forget_names(nas);
    nas->volume.mounted = memory && xo_nas_ready(nas);
}

void xo_nas_hang_up(struct xo_nas *nas) {
    if (nas->connected || nas->open) nas->link.hang_up(nas->link.self);
    nas->connected = nas->open = 0;
}

void xo_nas_set(struct xo_nas *nas, const char *address, const char *share, const char *user, const char *domain,
                const u8 secret[16]) {
    xo_nas_hang_up(nas);
    text_copy(nas->address, address, XO_NAS_ADDRESS);
    text_copy(nas->share, share, XO_NAS_TEXT);
    text_copy(nas->user, user, XO_NAS_TEXT);
    text_copy(nas->domain, domain, XO_NAS_TEXT);
    for (u32 i = 0; i < 16u; ++i) nas->secret[i] = secret ? secret[i] : 0;
    forget_names(nas);
    nas->volume.mounted = nas->buffer && xo_nas_ready(nas);
}

u32 xo_nas_ready(const struct xo_nas *nas) { return nas->address[0] && nas->share[0]; }
u32 xo_nas_secret_kept(const struct xo_nas *nas) {
    u32 any = 0;
    for (u32 i = 0; i < 16u; ++i) any |= nas->secret[i];
    return any != 0;
}
struct xo_fat *xo_nas_volume(struct xo_nas *nas) { return nas->buffer && xo_nas_ready(nas) ? &nas->volume : 0; }
u32 xo_nas_result(const struct xo_nas *nas) { return nas->result; }
u32 xo_nas_generation(const struct xo_nas *nas) { return nas->generation; }
u32 xo_nas_left_out(const struct xo_nas *nas) { return nas->truncated; }

u32 xo_nas_connect(struct xo_nas *nas) {
    u8 random[40], filetime[8];
    if (nas->connected) return nas->result = XO_SMB_OK;
    if (!xo_nas_ready(nas) || !nas->buffer) return nas->result = XO_SMB_NO_SHARE;
    xo_nas_hang_up(nas);
    if (!nas->link.connect(nas->link.self, nas->address)) return nas->result = XO_SMB_NO_ANSWER;
    xo_smb_start(&nas->smb, &nas->io, nas->buffer);
    nas->link.random(nas->link.self, random, sizeof(random));
    nas->link.filetime(nas->link.self, filetime);
    u32 error = xo_smb_negotiate(&nas->smb, random);
    if (!error) error = xo_smb_login(&nas->smb, nas->user, nas->domain, nas->secret, random + 16, filetime);
    if (!error) error = xo_smb_tree(&nas->smb, nas->address, nas->share);
    wipe(random, sizeof(random));
    if (error) {
        nas->link.hang_up(nas->link.self);
        return nas->result = error;
    }
    nas->connected = 1;
    return nas->result = XO_SMB_OK;
}

/* What a new connection may cure: the old one lost, or out of step. */
static u32 worth_again(u32 error) {
    return error == XO_SMB_CLOSED || error == XO_SMB_NO_ANSWER || error == XO_SMB_BAD_ANSWER
           || error == XO_SMB_TOO_BIG || error == XO_SMB_SIGNATURE;
}

/* ---- The names seen ---- */

static u32 bucket(u32 parent, const u8 *name, u32 bytes) {
    u32 h = 2166136261u ^ parent;
    for (u32 i = 0; i < bytes; ++i) h = (h ^ name[i]) * 16777619u;
    return (h ^ (h >> 15)) & (XO_NAS_BUCKETS - 1u);
}

static u8 *node_at(struct xo_nas *nas, u32 id) { return nas->nodes + (id - 1u) * 4u; }

/* The number of `name` in folder `parent`, added when new; 0 when the table is full. */
static u32 node(struct xo_nas *nas, u32 parent, const u8 *name, u32 bytes) {
    u32 b = bucket(parent, name, bytes);
    for (u32 id = nas->buckets[b]; id;) {
        u8 *n = node_at(nas, id);
        u32 same = get32(n) == parent && get32(n + 8) == bytes;
        for (u32 i = 0; same && i < bytes; ++i) same = n[NODE_HEAD + i] == name[i];
        if (same) return id;
        id = get32(n + 4);
    }
    u32 size = (NODE_HEAD + bytes + 3u) & ~3u;
    if (size > XO_NAS_NODES - nas->nodes_used) return 0;
    u8 *n = nas->nodes + nas->nodes_used;
    u32 id = nas->nodes_used / 4u + 1u;
    put32(n, parent);
    put32(n + 4, nas->buckets[b]);
    put32(n + 8, bytes);
    for (u32 i = 0; i < bytes; ++i) n[NODE_HEAD + i] = name[i];
    nas->buckets[b] = id;
    nas->nodes_used += size;
    return id;
}

/* The path of number `id` from the share's top, in UTF-16 with '\' between names: its characters, or
 * XO_SMB_PATH_MOST + 1 when it does not fit or `id` is not one. */
static u32 path_of(struct xo_nas *nas, u32 id, u8 *out) {
    u32 chain[DEPTH_MOST], depth = 0, chars = 0;
    for (; id; id = get32(node_at(nas, id))) {
        if (depth == DEPTH_MOST || id - 1u >= nas->nodes_used / 4u) return XO_SMB_PATH_MOST + 1u;
        chain[depth++] = id;
    }
    while (depth) {
        const u8 *n = node_at(nas, chain[--depth]);
        u32 bytes = get32(n + 8);
        if (chars + 1u + bytes / 2u > XO_SMB_PATH_MOST) return XO_SMB_PATH_MOST + 1u;
        if (chars) {
            out[2u * chars] = '\\';
            out[2u * chars + 1u] = 0;
            chars += 1u;
        }
        for (u32 i = 0; i < bytes; ++i) out[2u * chars + i] = n[NODE_HEAD + i];
        chars += bytes / 2u;
    }
    return chars;
}

/* ---- A folder's listing ---- */

static u32 is_ascii_name(const u8 *name, u32 bytes, const char *text) {
    u32 i = 0;
    for (; text[i]; ++i)
        if (2u * i + 1u >= bytes || name[2u * i] != (u8)text[i] || name[2u * i + 1u]) return 0;
    return 2u * i == bytes;
}

static void take(void *self, const u8 *name, u32 bytes, u32 attributes, u32 size_low, u32 size_high) {
    struct xo_nas *nas = (struct xo_nas *)self;
    if (attributes & 6u) return;                /* Hidden, or the system's. */
    if (name[0] == '.' && !name[1]) return;     /* Hidden the Unix way. */
    if (is_ascii_name(name, bytes, "@eaDir") || is_ascii_name(name, bytes, "#recycle")
        || is_ascii_name(name, bytes, "#snapshot"))
        return;                                 /* A NAS's own: thumbnails, its bin, its snapshots. */
    if (nas->count >= XO_NAS_LIST_MOST) {
        nas->truncated = 1;
        return;
    }
    u32 id = node(nas, nas->parent, name, bytes);
    if (!id) {
        nas->full = 1;
        return;
    }
    struct xo_nas_entry *e = &nas->entries[nas->count];
    e->id = id;
    e->directory = (attributes & 0x10u) != 0;
    e->size = e->directory ? 0 : size_high ? 0xffffffffu : size_low;    /* 4 GiB and more: its first 4. */
    u32 n = 0;
    for (u32 i = 0; i + 1u < bytes && n + 1u < XO_FAT_NAME_BYTES; i += 2u) {
        u32 c = name[i] | ((u32)name[i + 1u] << 8);
        if (c >= 0xdc00u && c < 0xe000u) continue;     /* The second half of a pair: one '?' for both. */
        e->name[n++] = c >= 0x20u && c <= 0x7eu ? (char)c : '?';
    }
    e->name[n] = 0;
    nas->order[nas->count] = nas->count;
    nas->count += 1u;
}

static u32 lower(u32 c) { return c >= 'A' && c <= 'Z' ? c + 32u : c; }

/* Folders first, then by name, capitals aside. */
static u32 before(const struct xo_nas_entry *a, const struct xo_nas_entry *b) {
    if (a->directory != b->directory) return a->directory;
    for (u32 i = 0; i < XO_FAT_NAME_BYTES; ++i) {
        u32 x = lower((u8)a->name[i]), y = lower((u8)b->name[i]);
        if (x != y) return x < y;
        if (!x) return 0;
    }
    return 0;
}

static void sort(struct xo_nas *nas) {
    static const u32 gaps[8] = {1750, 701, 301, 132, 57, 23, 10, 1};      /* Shell sort (Ciura's gaps). */
    for (u32 g = 0; g < 8u; ++g) {
        u32 gap = gaps[g];
        for (u32 i = gap; i < nas->count; ++i) {
            u32 held = nas->order[i], j = i;
            for (; j >= gap && before(&nas->entries[held], &nas->entries[nas->order[j - gap]]); j -= gap)
                nas->order[j] = nas->order[j - gap];
            nas->order[j] = held;
        }
    }
}

static u32 fill(struct xo_nas *nas, u32 directory) {
    u8 handle[16];
    u8 *path = nas->buffer + XO_SMB_BUFFER - 2u * XO_SMB_PATH_MOST;     /* Past any message it is sent in. */
    u32 chars = path_of(nas, directory, path), error = XO_SMB_OK;
    if (chars > XO_SMB_PATH_MOST) return XO_SMB_NOT_FOUND;
    for (u32 attempt = 0; attempt < 2u; ++attempt) {
        error = xo_nas_connect(nas);
        if (!error) error = xo_smb_open(&nas->smb, path, chars, 1, handle, 0, 0);
        if (!error) {
            nas->count = nas->truncated = nas->full = 0;
            nas->parent = directory;
            for (u32 restart = 1;; restart = 0) {
                error = xo_smb_list(&nas->smb, handle, restart, take, nas);
                if (error) break;
            }
            if (error == XO_SMB_END) error = XO_SMB_OK;
            u32 closed = xo_smb_close(&nas->smb, handle);
            if (!error) error = closed;
        }
        if (!worth_again(error) || attempt) break;
        xo_nas_hang_up(nas);                    /* Lost: signed in again, once. */
    }
    if (error) {
        nas->listed = nas->count = 0;
        if (worth_again(error)) xo_nas_hang_up(nas);
        return error;
    }
    if (nas->full) {                            /* So many names seen: they start again, from the top. */
        forget_names(nas);
        return XO_SMB_TOO_BIG;
    }
    sort(nas);
    nas->listed = directory + 1u;
    return XO_SMB_OK;
}

static u32 nas_list(struct xo_fat *fs, u32 directory, u32 skip, struct xo_fat_entry *out, u32 max, u32 *count,
                    u32 *more) {
    struct xo_nas *nas = (struct xo_nas *)fs;
    if (nas->listed != directory + 1u) {
        nas->result = fill(nas, directory);
        if (nas->result) return XO_FAT_READ_ERROR;
    }
    u32 i = skip;
    for (; i < nas->count && *count < max; ++i) {
        const struct xo_nas_entry *e = &nas->entries[nas->order[i]];
        struct xo_fat_entry *o = &out[*count];
        for (u32 k = 0; k < XO_FAT_NAME_BYTES; ++k) o->name[k] = e->name[k];
        o->directory = e->directory;
        o->size = e->size;
        o->cluster = e->id;
        o->attributes = 0x01;                   /* Read only. */
        *count += 1u;
    }
    *more = i < nas->count;
    nas->result = XO_SMB_OK;
    return XO_FAT_OK;
}

/* ---- A file's bytes ---- */

static u32 open_file(struct xo_nas *nas, u32 id) {
    if (nas->open == id + 1u) return XO_SMB_OK;
    if (nas->open) {
        u32 closed = xo_smb_close(&nas->smb, nas->handle);
        nas->open = 0;
        if (worth_again(closed)) return closed;
    }
    u8 *path = nas->buffer + XO_SMB_BUFFER - 2u * XO_SMB_PATH_MOST;
    u32 chars = path_of(nas, id, path);
    if (!id || chars > XO_SMB_PATH_MOST) return XO_SMB_NOT_FOUND;
    u32 error = xo_smb_open(&nas->smb, path, chars, 0, nas->handle, 0, 0);
    if (!error) nas->open = id + 1u;
    return error;
}

static u32 nas_file(struct xo_fat *fs, u32 first, u32 size, u32 offset, u8 *out, u32 bytes, u32 *done) {
    struct xo_nas *nas = (struct xo_nas *)fs;
    u32 error = XO_SMB_OK;
    *done = 0;
    if (offset >= size) return XO_FAT_OK;
    if (bytes > size - offset) bytes = size - offset;
    for (u32 attempt = 0; attempt < 2u; ++attempt) {
        error = xo_nas_connect(nas);
        if (!error) error = open_file(nas, first);
        while (!error && *done < bytes) {
            u32 got = 0;
            error = xo_smb_read(&nas->smb, nas->handle, offset + *done, out + *done, bytes - *done, &got);
            if (error == XO_SMB_END || (!error && !got)) {
                error = XO_SMB_OK;
                break;
            }
            *done += got;
        }
        if (!worth_again(error) || attempt) break;
        xo_nas_hang_up(nas);                    /* Lost: signed in again, once, and on from where it was. */
    }
    nas->result = error;
    if (error && worth_again(error)) xo_nas_hang_up(nas);
    return error ? XO_FAT_READ_ERROR : XO_FAT_OK;
}

/* ---- NAS.SAV ---- */

u32 xo_nas_save(const struct xo_nas *nas, u8 *out) {
    u32 at = 8;
    out[0] = 'X';
    out[1] = 'N';
    out[2] = 'A';
    out[3] = 'S';
    put32(out + 4, 1);                          /* Its layout's number. */
    for (u32 i = 0; i < XO_NAS_ADDRESS; ++i) out[at++] = (u8)nas->address[i];
    for (u32 i = 0; i < XO_NAS_TEXT; ++i) out[at++] = (u8)nas->share[i];
    for (u32 i = 0; i < XO_NAS_TEXT; ++i) out[at++] = (u8)nas->user[i];
    for (u32 i = 0; i < XO_NAS_TEXT; ++i) out[at++] = (u8)nas->domain[i];
    for (u32 i = 0; i < 16u; ++i) out[at++] = nas->secret[i];
    return at;
}

u32 xo_nas_load(struct xo_nas *nas, const u8 *in, u32 length) {
    char address[XO_NAS_ADDRESS], share[XO_NAS_TEXT], user[XO_NAS_TEXT], domain[XO_NAS_TEXT];
    if (!in || length != XO_NAS_SAVE_BYTES || in[0] != 'X' || in[1] != 'N' || in[2] != 'A' || in[3] != 'S'
        || get32(in + 4) != 1u)
        return 0;
    const u8 *p = in + 8;
    for (u32 i = 0; i < XO_NAS_ADDRESS; ++i) address[i] = (char)*p++;
    for (u32 i = 0; i < XO_NAS_TEXT; ++i) share[i] = (char)*p++;
    for (u32 i = 0; i < XO_NAS_TEXT; ++i) user[i] = (char)*p++;
    for (u32 i = 0; i < XO_NAS_TEXT; ++i) domain[i] = (char)*p++;
    if (address[XO_NAS_ADDRESS - 1u] || share[XO_NAS_TEXT - 1u] || user[XO_NAS_TEXT - 1u]
        || domain[XO_NAS_TEXT - 1u])
        return 0;
    xo_nas_set(nas, address, share, user, domain, p);
    return 1;
}
