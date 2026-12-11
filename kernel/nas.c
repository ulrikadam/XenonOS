/* V1.36.0: a shared folder of a NAS as a volume (include/nas.h). V1.38.0: several servers, their shares,
 * a file read ahead. */
#include "nas.h"

/* A name seen, in the table: its folder's number, the next one in its bucket, its length in bytes (UTF-16),
 * then the name, padded to four bytes. Its number: where it starts / 4, + 1 (0 is the volume's top). */
#define NODE_HEAD 12u
#define DEPTH_MOST 64u

enum { LEVEL_SERVERS, LEVEL_SHARES, LEVEL_FOLDER };

static const u8 ipc16[8] = {'I', 0, 'P', 0, 'C', 0, '$', 0};

static u32 get32(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }
static void put32(u8 *p, u32 v) {
    for (u32 i = 0; i < 4u; ++i) p[i] = (u8)(v >> (8u * i));
}
static void wipe(void *at, u32 bytes) {
    volatile u8 *p = (volatile u8 *)at;
    for (u32 i = 0; i < bytes; ++i) p[i] = 0;
}
static void copy(u8 *to, const u8 *from, u32 bytes) {
    for (u32 i = 0; i < bytes; ++i) to[i] = from[i];
}
static void text_copy(char *to, const char *from, u32 size) {
    u32 i = 0;
    for (; from && from[i] && i + 1u < size; ++i) to[i] = from[i];
    for (; i < size; ++i) to[i] = 0;
}
static u32 text_length(const char *text) {
    u32 n = 0;
    while (text && text[n]) ++n;
    return n;
}
static u32 least(u32 a, u32 b) { return a < b ? a : b; }

static u32 nas_list(struct xo_fat *fs, u32 directory, u32 skip, struct xo_fat_entry *out, u32 max, u32 *count,
                    u32 *more);
static u32 nas_file(struct xo_fat *fs, u32 first, u32 size, u32 offset, u8 *out, u32 bytes, u32 *done);

static void forget_names(struct xo_nas *nas) {
    for (u32 i = 0; nas->buckets && i < XO_NAS_BUCKETS; ++i) nas->buckets[i] = 0;
    nas->nodes_used = 0;
    nas->listed = nas->count = nas->truncated = nas->full = 0;
    nas->block_file = nas->ahead_file = nas->last_file = 0;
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
    nas->focus = XO_NAS_ALL;
    xo_nas_attach(nas, memory);
}

void xo_nas_attach(struct xo_nas *nas, u8 *memory) {
    xo_nas_hang_up(nas);
    nas->buffer = memory;
    nas->block = memory ? memory + XO_SMB_BUFFER : 0;
    nas->path = memory ? nas->block + XO_NAS_BLOCK : 0;
    nas->nodes = memory ? nas->path + XO_NAS_PATH : 0;
    nas->buckets = memory ? (u32 *)(nas->nodes + XO_NAS_NODES) : 0;
    nas->entries = memory ? (struct xo_nas_entry *)(nas->buckets + XO_NAS_BUCKETS) : 0;
    nas->order = memory ? (u32 *)(nas->entries + XO_NAS_LIST_MOST) : 0;
    forget_names(nas);
    nas->volume.mounted = memory && xo_nas_ready(nas);
}

void xo_nas_hang_up(struct xo_nas *nas) {
    if (nas->connected || nas->open) nas->link.hang_up(nas->link.self);
    nas->connected = nas->open = nas->tree_open = 0;
    nas->ahead_file = 0;
    nas->smb.pending = 0;
}

void xo_nas_set(struct xo_nas *nas, u32 index, const char *address, const char *share, const char *user,
                const u8 secret[16]) {
    if (index >= XO_NAS_SERVERS) return;
    struct xo_nas_server *s = &nas->server[index];
    xo_nas_hang_up(nas);
    text_copy(s->address, address, XO_NAS_ADDRESS);
    text_copy(s->share, s->address[0] ? share : "", XO_NAS_TEXT);
    text_copy(s->user, s->address[0] ? user : "", XO_NAS_TEXT);
    for (u32 i = 0; i < 16u; ++i) s->secret[i] = secret && s->address[0] ? secret[i] : 0;
    forget_names(nas);
    nas->volume.mounted = nas->buffer && xo_nas_ready(nas);
}

const struct xo_nas_server *xo_nas_server(const struct xo_nas *nas, u32 index) {
    return index < XO_NAS_SERVERS ? &nas->server[index] : 0;
}

u32 xo_nas_server_ready(const struct xo_nas *nas, u32 index) {
    return index < XO_NAS_SERVERS && nas->server[index].address[0];
}

u32 xo_nas_ready(const struct xo_nas *nas) {
    u32 any = 0;
    for (u32 i = 0; i < XO_NAS_SERVERS; ++i) any |= xo_nas_server_ready(nas, i);
    return any;
}

u32 xo_nas_secret_kept(const struct xo_nas *nas, u32 index) {
    u32 any = 0;
    for (u32 i = 0; index < XO_NAS_SERVERS && i < 16u; ++i) any |= nas->server[index].secret[i];
    return any != 0;
}

void xo_nas_focus(struct xo_nas *nas, u32 which) {
    if (which != XO_NAS_ALL && which >= XO_NAS_SERVERS) which = XO_NAS_ALL;
    if (which == nas->focus) return;
    nas->focus = which;
    forget_names(nas);                          /* The top shows something else: its numbers too. */
}

struct xo_fat *xo_nas_volume(struct xo_nas *nas) { return nas->buffer && xo_nas_ready(nas) ? &nas->volume : 0; }
u32 xo_nas_result(const struct xo_nas *nas) { return nas->result; }
u32 xo_nas_generation(const struct xo_nas *nas) { return nas->generation; }
u32 xo_nas_left_out(const struct xo_nas *nas) { return nas->truncated; }
u32 xo_nas_guest(const struct xo_nas *nas) { return nas->smb.guest; }
u32 xo_nas_dialect(const struct xo_nas *nas) { return nas->smb.dialect; }

void xo_nas_take_stats(struct xo_nas *nas, struct xo_nas_stats *out) {
    out->bytes = nas->stats.bytes;
    out->asked = nas->stats.asked;
    out->ahead = nas->stats.ahead;
    out->wait_ms = nas->stats.wait_ms;
    out->longest_ms = nas->stats.longest_ms;
    out->dropped = nas->stats.dropped;
    nas->stats.bytes = nas->stats.asked = nas->stats.ahead = nas->stats.wait_ms = 0;
    nas->stats.longest_ms = nas->stats.dropped = 0;
}

/* The servers the top shows: how many, the first one's number. */
static u32 shown(const struct xo_nas *nas, u32 *first) {
    u32 count = 0;
    for (u32 i = XO_NAS_SERVERS; i-- > 0;) {
        if ((nas->focus == XO_NAS_ALL || nas->focus == i) && nas->server[i].address[0]) {
            *first = i;
            count += 1u;
        }
    }
    return count;
}

/* What a server is called on the top, in UTF-16: its address, and " - " and its share when one is given. */
static u32 label(const struct xo_nas *nas, u32 index, u8 *out) {
    const struct xo_nas_server *s = &nas->server[index];
    u32 n = xo_smb_utf16(s->address, out, XO_NAS_ADDRESS);
    if (s->share[0]) {
        n += xo_smb_utf16(" - ", out + 2u * n, 3u);
        n += xo_smb_utf16(s->share, out + 2u * n, XO_NAS_TEXT);
    }
    return 2u * n;
}

/* ---- Signed in, and in a share ---- */

/* What a new connection may cure: the old one lost, or out of step. */
static u32 worth_again(u32 error) {
    return error == XO_SMB_CLOSED || error == XO_SMB_NO_ANSWER || error == XO_SMB_BAD_ANSWER
           || error == XO_SMB_TOO_BIG || error == XO_SMB_SIGNATURE || error == XO_SMB_DROPPED;
}

static u32 sign_in(struct xo_nas *nas, u32 index) {
    u8 random[40], filetime[8];
    if (nas->connected && nas->at == index) return XO_SMB_OK;
    xo_nas_hang_up(nas);
    const struct xo_nas_server *s = &nas->server[index];
    if (!s->address[0] || !nas->buffer) return XO_SMB_NO_SHARE;
    if (!nas->link.connect(nas->link.self, s->address)) return XO_SMB_NO_ANSWER;
    xo_smb_start(&nas->smb, &nas->io, nas->buffer);
    nas->link.random(nas->link.self, random, sizeof(random));
    nas->link.filetime(nas->link.self, filetime);
    u32 error = xo_smb_negotiate(&nas->smb, random);
    if (!error) error = xo_smb_login(&nas->smb, s->user, "", s->secret, random + 16, filetime);
    wipe(random, sizeof(random));
    if (error) {
        nas->link.hang_up(nas->link.self);
        return error;
    }
    nas->connected = 1;
    nas->at = index;
    nas->tree_open = 0;
    return XO_SMB_OK;
}

/* The open file closed (its handle belongs to the share) and the block asked ahead let go. */
static u32 drop_file(struct xo_nas *nas) {
    u32 error = XO_SMB_OK;
    nas->ahead_file = 0;
    if (nas->open) {
        nas->open = 0;
        error = xo_smb_close(&nas->smb, nas->handle);
    }
    return worth_again(error) ? error : XO_SMB_OK;
}

static u32 into_tree(struct xo_nas *nas, const u8 *share, u32 chars, u32 pipe) {
    u32 same = nas->tree_open && nas->tree_pipe == pipe && nas->tree_chars == chars;
    for (u32 i = 0; same && i < 2u * chars; ++i) same = nas->tree_name[i] == share[i];
    if (same) return XO_SMB_OK;
    if (chars > XO_SMB_NAME_MOST) return XO_SMB_NO_SHARE;
    u32 error = drop_file(nas);
    if (!error && nas->tree_open) {
        nas->tree_open = 0;
        error = xo_smb_tree_close(&nas->smb);
        if (!worth_again(error)) error = XO_SMB_OK;
    }
    if (!error) error = xo_smb_tree16(&nas->smb, nas->server[nas->at].address, share, chars, pipe);
    if (error) return error;
    copy(nas->tree_name, share, 2u * chars);
    nas->tree_chars = chars;
    nas->tree_pipe = pipe;
    nas->tree_open = 1;
    return XO_SMB_OK;
}

static u32 reach(struct xo_nas *nas, u32 index, const u8 *share, u32 chars, u32 pipe) {
    u32 error = sign_in(nas, index);
    return error ? error : into_tree(nas, share, chars, pipe);
}

u32 xo_nas_connect(struct xo_nas *nas) {
    u32 first = 0, count = shown(nas, &first);
    if (!count || !nas->buffer) return nas->result = XO_SMB_NO_SHARE;
    if (count > 1u) return nas->result = XO_SMB_OK;
    u32 error = sign_in(nas, first);
    if (!error && nas->server[first].share[0]) {
        u32 chars = xo_smb_utf16(nas->server[first].share, nas->share16, XO_NAS_TEXT);
        error = into_tree(nas, nas->share16, chars, 0);
    }
    if (error && worth_again(error)) xo_nas_hang_up(nas);
    return nas->result = error;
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

/* The server whose name on the top is node `id`'s. */
static u32 server_of(struct xo_nas *nas, u32 id, u32 *index) {
    u8 name[2u * (XO_NAS_ADDRESS + 3u + XO_NAS_TEXT)];
    const u8 *n = node_at(nas, id);
    for (u32 i = 0; i < XO_NAS_SERVERS; ++i) {
        if (!((nas->focus == XO_NAS_ALL || nas->focus == i) && nas->server[i].address[0])) continue;
        u32 bytes = label(nas, i, name), same = bytes == get32(n + 8);
        for (u32 k = 0; same && k < bytes; ++k) same = n[NODE_HEAD + k] == name[k];
        if (same) {
            *index = i;
            return 1;
        }
    }
    return 0;
}

/* Where number `id` is: its server, what it is (the servers, a server's shares, or a folder or a file of a
 * share: then the share's name and the path from its top, in UTF-16 with '\' between names, into
 * nas->path). 0 when it is not one, or its path does not fit. */
static u32 resolve(struct xo_nas *nas, u32 id, u32 *index, u32 *level, const u8 **share, u32 *share_chars,
                   u32 *path_chars) {
    u32 chain[DEPTH_MOST], depth = 0, chars = 0, count = shown(nas, index);
    for (; id; id = get32(node_at(nas, id))) {
        if (depth == DEPTH_MOST || id - 1u >= nas->nodes_used / 4u) return 0;
        chain[depth++] = id;
    }
    if (!count) return 0;
    if (count > 1u) {
        if (!depth) {
            *level = LEVEL_SERVERS;
            return 1;
        }
        if (!server_of(nas, chain[--depth], index)) return 0;
    }
    const struct xo_nas_server *s = &nas->server[*index];
    if (s->share[0]) {
        *share_chars = xo_smb_utf16(s->share, nas->share16, XO_NAS_TEXT);
        *share = nas->share16;
    } else {
        if (!depth) {
            *level = LEVEL_SHARES;
            return 1;
        }
        const u8 *n = node_at(nas, chain[--depth]);
        *share = n + NODE_HEAD;
        *share_chars = get32(n + 8) / 2u;
    }
    *level = LEVEL_FOLDER;
    while (depth) {
        const u8 *n = node_at(nas, chain[--depth]);
        u32 bytes = get32(n + 8);
        if (chars + 1u + bytes / 2u > XO_SMB_PATH_MOST) return 0;
        if (chars) {
            nas->path[2u * chars] = '\\';
            nas->path[2u * chars + 1u] = 0;
            chars += 1u;
        }
        copy(nas->path + 2u * chars, n + NODE_HEAD, bytes);
        chars += bytes / 2u;
    }
    *path_chars = chars;
    return 1;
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

static void take_share(void *self, const u8 *name, u32 bytes) { take(self, name, bytes, 0x10u, 0, 0); }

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
    u8 handle[16], name[2u * (XO_NAS_ADDRESS + 3u + XO_NAS_TEXT)];
    u32 index = 0, level = 0, share_chars = 0, chars = 0, error = XO_SMB_OK;
    const u8 *share = 0;
    if (!resolve(nas, directory, &index, &level, &share, &share_chars, &chars)) return XO_SMB_NOT_FOUND;
    nas->parent = directory;
    if (level == LEVEL_SERVERS) {               /* The servers given: nothing to ask. */
        nas->count = nas->truncated = nas->full = 0;
        for (u32 i = 0; i < XO_NAS_SERVERS; ++i)
            if ((nas->focus == XO_NAS_ALL || nas->focus == i) && nas->server[i].address[0])
                take(nas, name, label(nas, i, name), 0x10u, 0, 0);
    } else {
        for (u32 attempt = 0; attempt < 2u; ++attempt) {
            nas->count = nas->truncated = nas->full = 0;
            if (level == LEVEL_SHARES) {        /* Its shares, from IPC$ (the block's room lent). */
                error = reach(nas, index, ipc16, 4, 1);
                nas->block_file = 0;
                if (!error)
                    error = xo_smb_shares(&nas->smb, nas->server[index].address, nas->block, XO_NAS_BLOCK,
                                          take_share, nas);
            } else {
                error = reach(nas, index, share, share_chars, 0);   /* A block asked ahead is let go. */
                if (!error) error = xo_smb_open(&nas->smb, nas->path, chars, 1, handle, 0, 0);
                if (!error) {
                    for (u32 restart = 1;; restart = 0) {
                        error = xo_smb_list(&nas->smb, handle, restart, take, nas);
                        if (error) break;
                    }
                    if (error == XO_SMB_END) error = XO_SMB_OK;
                    u32 closed = xo_smb_close(&nas->smb, handle);
                    if (!error) error = closed;
                }
            }
            if (!worth_again(error) || attempt) break;
            xo_nas_hang_up(nas);                /* Lost: signed in again, once. */
        }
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
    u32 index = 0, level = 0, share_chars = 0, chars = 0;
    const u8 *share = 0;
    if (!id || !resolve(nas, id, &index, &level, &share, &share_chars, &chars) || level != LEVEL_FOLDER || !chars)
        return XO_SMB_NOT_FOUND;
    u32 error = reach(nas, index, share, share_chars, 0);
    if (error) return error;
    if (nas->open == id + 1u) return XO_SMB_OK;
    error = drop_file(nas);
    if (!error) error = xo_smb_open(&nas->smb, nas->path, chars, 0, nas->handle, 0, 0);
    if (!error) nas->open = id + 1u;
    return error;
}

/* The block holding byte `at` of file `id` into nas->block: the one asked ahead when it is that one, else
 * asked now. XO_SMB_END past the end. */
static u32 fetch(struct xo_nas *nas, u32 id, u32 size, u32 at) {
    u32 got = 0, error;
    if (nas->ahead_file == id + 1u && at >= nas->ahead_at && at - nas->ahead_at < nas->ahead_bytes) {
        u32 from = nas->ahead_at;
        nas->ahead_file = nas->block_file = 0;
        error = xo_smb_read_take(&nas->smb, nas->block, &got);
        if (!error) {
            if (!got) return XO_SMB_END;
            nas->block_file = id + 1u;
            nas->block_at = from;
            nas->block_bytes = got;
            nas->stats.ahead += 1u;
            return XO_SMB_OK;
        }
        if (error != XO_SMB_DROPPED) return error;
    }
    if (nas->ahead_file) nas->stats.dropped += 1u;  /* V1.40.0: asked ahead, then elsewhere. */
    nas->ahead_file = 0;
    error = open_file(nas, id);
    if (error) return error;
    nas->block_file = 0;
    error = xo_smb_read(&nas->smb, nas->handle, at, nas->block, least(XO_NAS_BLOCK, size - at), &got);
    if (error) return error;
    if (!got) return XO_SMB_END;
    nas->block_file = id + 1u;
    nas->block_at = at;
    nas->block_bytes = got;
    nas->stats.asked += 1u;
    return XO_SMB_OK;
}

/* Read on from where it stopped: the next block asked now, to come while this one is used. */
static void ask_ahead(struct xo_nas *nas, u32 id, u32 size) {
    if (nas->ahead_file || nas->block_file != id + 1u || nas->open != id + 1u || !nas->connected) return;
    u32 next = nas->block_at + nas->block_bytes;
    if (next < nas->block_at || next >= size) return;
    if (!xo_smb_read_ask(&nas->smb, nas->handle, next, least(XO_NAS_BLOCK, size - next))) {
        nas->ahead_file = id + 1u;
        nas->ahead_at = next;
        nas->ahead_bytes = least(XO_NAS_BLOCK, size - next);
    }
}

static u32 nas_file(struct xo_fat *fs, u32 first, u32 size, u32 offset, u8 *out, u32 bytes, u32 *done) {
    struct xo_nas *nas = (struct xo_nas *)fs;
    u32 error = XO_SMB_OK, began = nas->io.now_ms(nas->io.self);
    u32 onward = nas->last_file == first + 1u && nas->last_end == offset;
    *done = 0;
    if (offset >= size) return XO_FAT_OK;
    if (bytes > size - offset) bytes = size - offset;
    for (u32 attempt = 0; attempt < 2u; ++attempt) {
        error = XO_SMB_OK;
        /* V1.40.1: an answer that does not come within 2 s will not come (seen on the console: the drive's
         * answer to a read elsewhere in a film lost for good, 8 s waited each time): signed in again sooner,
         * then the whole wait, in case the drive is only slow (its disks waking up). */
        nas->smb.wait_ms = attempt ? 0u : XO_NAS_FILE_WAIT_MS;
        while (!error && *done < bytes) {
            u32 at = offset + *done;
            if (nas->block_file == first + 1u && at >= nas->block_at && at - nas->block_at < nas->block_bytes) {
                u32 n = least(nas->block_bytes - (at - nas->block_at), bytes - *done);
                copy(out + *done, nas->block + (at - nas->block_at), n);
                *done += n;
                continue;
            }
            error = fetch(nas, first, size, at);
            if (error == XO_SMB_END) {
                error = XO_SMB_OK;
                break;
            }
        }
        if (!worth_again(error) || attempt) break;
        xo_nas_hang_up(nas);                    /* Lost: signed in again, once, and on from where it was. */
    }
    nas->smb.wait_ms = 0;
    nas->result = error;
    if (error && worth_again(error)) xo_nas_hang_up(nas);
    if (!error && onward) ask_ahead(nas, first, size);
    nas->last_file = first + 1u;
    nas->last_end = offset + *done;
    nas->stats.bytes += *done;
    u32 took = nas->io.now_ms(nas->io.self) - began;
    nas->stats.wait_ms += took;
    if (took > nas->stats.longest_ms) nas->stats.longest_ms = took;       /* V1.40.0. */
    return error ? XO_FAT_READ_ERROR : XO_FAT_OK;
}

/* ---- NAS.SAV ---- */

u32 xo_nas_save(const struct xo_nas *nas, u8 *out) {
    u32 at = 8;
    out[0] = 'X';
    out[1] = 'N';
    out[2] = 'A';
    out[3] = 'S';
    put32(out + 4, 2);                          /* Its layout's number (V1.38.0: four servers). */
    for (u32 k = 0; k < XO_NAS_SERVERS; ++k) {
        const struct xo_nas_server *s = &nas->server[k];
        for (u32 i = 0; i < XO_NAS_ADDRESS; ++i) out[at++] = (u8)s->address[i];
        for (u32 i = 0; i < XO_NAS_TEXT; ++i) out[at++] = (u8)s->share[i];
        for (u32 i = 0; i < XO_NAS_TEXT; ++i) out[at++] = (u8)s->user[i];
        for (u32 i = 0; i < 16u; ++i) out[at++] = s->secret[i];
    }
    return at;
}

/* V1.36.0's layout: one server, texts of 64 bytes and a domain. Taken as the first server; a user name too
 * long for 40 bytes, or a domain, loses the password's NTOWFv2 (it holds them). */
static u32 load_first(struct xo_nas *nas, const u8 *in) {
    char address[XO_NAS_ADDRESS], share[64], user[64], domain[64];
    const u8 *p = in + 8;
    for (u32 i = 0; i < XO_NAS_ADDRESS; ++i) address[i] = (char)*p++;
    for (u32 i = 0; i < 64u; ++i) share[i] = (char)*p++;
    for (u32 i = 0; i < 64u; ++i) user[i] = (char)*p++;
    for (u32 i = 0; i < 64u; ++i) domain[i] = (char)*p++;
    if (address[XO_NAS_ADDRESS - 1u] || share[63] || user[63] || domain[63]) return 0;
    u32 keep = text_length(user) < XO_NAS_TEXT && !domain[0];
    for (u32 k = 0; k < XO_NAS_SERVERS; ++k) xo_nas_set(nas, k, "", "", "", 0);
    xo_nas_set(nas, 0, address, share, user, keep ? p : 0);
    wipe(user, sizeof(user));
    return 1;
}

u32 xo_nas_load(struct xo_nas *nas, const u8 *in, u32 length) {
    const u32 each = XO_NAS_ADDRESS + 2u * XO_NAS_TEXT + 16u;
    if (!in || length < 8u || in[0] != 'X' || in[1] != 'N' || in[2] != 'A' || in[3] != 'S') return 0;
    if (length == XO_NAS_SAVE_V1_BYTES && get32(in + 4) == 1u) return load_first(nas, in);
    if (length != XO_NAS_SAVE_BYTES || get32(in + 4) != 2u) return 0;
    for (u32 k = 0; k < XO_NAS_SERVERS; ++k) {
        const u8 *p = in + 8 + k * each;
        if (p[XO_NAS_ADDRESS - 1u] || p[XO_NAS_ADDRESS + XO_NAS_TEXT - 1u] || p[XO_NAS_ADDRESS + 2u * XO_NAS_TEXT - 1u])
            return 0;
    }
    for (u32 k = 0; k < XO_NAS_SERVERS; ++k) {
        const u8 *p = in + 8 + k * each;
        xo_nas_set(nas, k, (const char *)p, (const char *)p + XO_NAS_ADDRESS,
                   (const char *)p + XO_NAS_ADDRESS + XO_NAS_TEXT, p + XO_NAS_ADDRESS + 2u * XO_NAS_TEXT);
    }
    return 1;
}
