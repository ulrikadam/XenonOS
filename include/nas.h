#ifndef XENONOS_NAS_H
#define XENONOS_NAS_H
#include "fat.h"
#include "smb.h"

/* V1.36.0: a shared folder of a NAS or a PC as a volume of the file browser
 * and of the programs' documents (xo_fat_list and xo_fat_read, as a disc):
 * a folder or a file is named by a number, which stands for its path from
 * the volume's top (kept in a table of every name seen, so that the numbers
 * stay the same while the browser goes up and down). The listing of the
 * last folder is kept, folders first, by name. Signed in again by itself
 * when the connection was lost. Read only (include/smb.h).
 *
 * V1.38.0 (the user's "si je ne mets pas de nom de partage ça ne fonctionne
 * pas, la plupart des serveurs ont plusieurs partages", "comment enregistrer
 * plusieurs serveurs ?", "fait toutes les améliorations"):
 * - up to XO_NAS_SERVERS servers. The volume's top shows the servers when
 *   more than one is shown (xo_nas_focus: all, or one), else that server;
 * - a server without a share given shows its shares (xo_smb_shares), each a
 *   folder; one with a share given shows that share, as before;
 * - a file is read by blocks of XO_NAS_BLOCK bytes, kept; when the program
 *   reads on from where it stopped, the next block is asked at once
 *   (xo_smb_read_ask) and comes while the program uses this one.
 *
 * What the user gave is kept in NAS.SAV on the key (xo_nas_save): for each
 * server its address, share, user and NTOWFv2 (xo_smb_secret), NOT the
 * password. NOT encrypted: whoever reads the key can sign in to that NAS as
 * that user. Never show, log or send it.
 *
 * Pure: the connection is the caller's (struct xo_smb_io, struct
 * xo_nas_link); the memory is lent (XO_NAS_MEMORY bytes).
 */
#define XO_NAS_SERVERS 4u
#define XO_NAS_ALL 0xffffffffu                  /* xo_nas_focus: every server given. */
#define XO_NAS_TEXT 40u                         /* Bytes of a share or user name, with the zero (64 until V1.37). */
#define XO_NAS_ADDRESS 16u                      /* "255.255.255.255" and the zero. */
#define XO_NAS_LIST_MOST 4096u                  /* Entries of one folder kept; more are left out. */
#define XO_NAS_NODES (2u * 1024u * 1024u)       /* The table of names seen. */
#define XO_NAS_BUCKETS 4096u
#define XO_NAS_BLOCK XO_SMB_READ_MOST           /* A file's bytes asked at once, and kept. */
#define XO_NAS_FILE_WAIT_MS 2000u               /* V1.40.1: a file's read, then signed in again (8 s then). */
#define XO_NAS_PATH (2u * XO_SMB_PATH_MOST)     /* A path, in UTF-16. */
#define XO_NAS_SAVE_BYTES (8u + XO_NAS_SERVERS * (XO_NAS_ADDRESS + 2u * XO_NAS_TEXT + 16u))
#define XO_NAS_SAVE_V1_BYTES (8u + XO_NAS_ADDRESS + 3u * 64u + 16u)      /* V1.36.0's NAS.SAV: one server. */

struct xo_nas_entry {
    u32 id, size, directory;
    char name[XO_FAT_NAME_BYTES];               /* As shown: ASCII, '?' for anything else. */
};
#define XO_NAS_MEMORY (XO_SMB_BUFFER + XO_NAS_BLOCK + XO_NAS_PATH + XO_NAS_NODES + 4u * XO_NAS_BUCKETS \
                       + XO_NAS_LIST_MOST * (sizeof(struct xo_nas_entry) + 4u))

/* The caller's: the TCP connection to port 445 of `address`, opened (waiting until it is: 1) or hung up;
 * unpredictable bytes; the time, Windows' way (100 ns since 1601), little end first. */
struct xo_nas_link {
    void *self;
    u32 (*connect)(void *self, const char *address);
    void (*hang_up)(void *self);
    void (*random)(void *self, u8 *out, u32 bytes);
    void (*filetime)(void *self, u8 out[8]);
};

/* What to reach: an address, a share (empty: its shares are shown), a user (empty: as a guest) and its
 * NTOWFv2 (all zeros: none kept). The domain is always empty. */
struct xo_nas_server {
    char address[XO_NAS_ADDRESS], share[XO_NAS_TEXT], user[XO_NAS_TEXT];
    u8 secret[16];
};

/* What was read since the caller last asked (xo_nas_take_stats): bytes given, blocks asked and waited for,
 * blocks that had come ahead, milliseconds spent reading. */
struct xo_nas_stats {
    u32 bytes, asked, ahead, wait_ms;
    u32 longest_ms, dropped;                    /* V1.40.0: one read's longest wait; blocks asked ahead, let go. */
};

struct xo_nas {
    struct xo_fat volume;                       /* First: the volume is the NAS. */
    struct xo_smb smb;
    struct xo_smb_io io;
    struct xo_nas_link link;
    struct xo_nas_server server[XO_NAS_SERVERS];
    u32 focus;                                  /* XO_NAS_ALL or a server's number. */
    u32 connected, at;                          /* Signed in to server `at`. */
    u32 tree_open, tree_pipe, tree_chars;       /* The share opened on it (tree_name, UTF-16). */
    u8 tree_name[2u * XO_SMB_NAME_MOST], share16[2u * XO_NAS_TEXT];
    u32 result, generation, full;
    u8 *buffer, *block, *path, *nodes;
    u32 nodes_used, *buckets;
    struct xo_nas_entry *entries;
    u32 *order, count, listed, parent, truncated;
    u32 open;                                   /* The open file's number + 1. */
    u8 handle[16];
    u32 block_file, block_at, block_bytes;      /* The block kept: its file's number + 1 (0: none), where. */
    u32 ahead_file, ahead_at, ahead_bytes;      /* The block asked ahead, the same way. */
    u32 last_file, last_end;                    /* Where the last read stopped: on from there, read ahead. */
    struct xo_nas_stats stats;
};

/* `memory`: XO_NAS_MEMORY bytes, or 0 until xo_nas_attach (what to reach can be given before). */
void xo_nas_init(struct xo_nas *nas, u8 *memory, const struct xo_smb_io *io, const struct xo_nas_link *link);
void xo_nas_attach(struct xo_nas *nas, u8 *memory);
/* Server `index` (0 to XO_NAS_SERVERS - 1): what to reach (address "" forgets it); every number seen before
 * means nothing any more (xo_nas_generation changes). */
void xo_nas_set(struct xo_nas *nas, u32 index, const char *address, const char *share, const char *user,
                const u8 secret[16]);
const struct xo_nas_server *xo_nas_server(const struct xo_nas *nas, u32 index);
u32 xo_nas_ready(const struct xo_nas *nas);     /* 1 when one server at least has an address. */
u32 xo_nas_server_ready(const struct xo_nas *nas, u32 index);
u32 xo_nas_secret_kept(const struct xo_nas *nas, u32 index);   /* 1 when that server's NTOWFv2 is kept. */
/* What the volume's top shows: every server given (XO_NAS_ALL), or one. */
void xo_nas_focus(struct xo_nas *nas, u32 which);
/* When the volume shows one server: signed in now, and its share opened when one is given (an XO_SMB_*
 * result). When it shows several: nothing yet (XO_SMB_OK), each one is reached when opened. */
u32 xo_nas_connect(struct xo_nas *nas);
void xo_nas_hang_up(struct xo_nas *nas);
struct xo_fat *xo_nas_volume(struct xo_nas *nas);
u32 xo_nas_result(const struct xo_nas *nas);    /* The last operation's XO_SMB_*. */
u32 xo_nas_generation(const struct xo_nas *nas);
u32 xo_nas_left_out(const struct xo_nas *nas);  /* 1 when the last folder had more than XO_NAS_LIST_MOST. */
u32 xo_nas_guest(const struct xo_nas *nas);     /* 1 when signed in as a guest. */
u32 xo_nas_dialect(const struct xo_nas *nas);   /* 0x0202 or 0x0210 once signed in. */
void xo_nas_take_stats(struct xo_nas *nas, struct xo_nas_stats *out);  /* And back to zero. */

/* NAS.SAV's payload (XO_NAS_SAVE_BYTES), and back: 1 when it is one (V1.36.0's, one server, is taken as the
 * first server). */
u32 xo_nas_save(const struct xo_nas *nas, u8 *out);
u32 xo_nas_load(struct xo_nas *nas, const u8 *in, u32 length);

#endif
