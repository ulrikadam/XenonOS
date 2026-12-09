#ifndef XENONOS_NAS_H
#define XENONOS_NAS_H
#include "fat.h"
#include "smb.h"

/* V1.36.0: a shared folder of a NAS or a PC as a volume of the file browser
 * and of the programs' documents (xo_fat_list and xo_fat_read, as a disc):
 * a folder or a file is named by a number, which stands for its path from
 * the share's top (kept in a table of every name seen, so that the numbers
 * stay the same while the browser goes up and down). The listing of the
 * last folder is kept, folders first, by name. Signed in again by itself
 * when the connection was lost. Read only (include/smb.h).
 *
 * What the user gave is kept in NAS.SAV on the key (xo_nas_save): the
 * address, the share, the user, the domain and NTOWFv2 (xo_smb_secret),
 * NOT the password. NOT encrypted: whoever reads the key can sign in to
 * that NAS as that user. Never show, log or send it.
 *
 * Pure: the connection is the caller's (struct xo_smb_io, struct
 * xo_nas_link); the memory is lent (XO_NAS_MEMORY bytes).
 */
#define XO_NAS_TEXT 64u                         /* Bytes of a share, user or domain name, with the zero. */
#define XO_NAS_ADDRESS 16u                      /* "255.255.255.255" and the zero. */
#define XO_NAS_LIST_MOST 4096u                  /* Entries of one folder kept; more are left out. */
#define XO_NAS_NODES (2u * 1024u * 1024u)       /* The table of names seen. */
#define XO_NAS_BUCKETS 4096u
#define XO_NAS_SAVE_BYTES (8u + XO_NAS_ADDRESS + 3u * XO_NAS_TEXT + 16u)

struct xo_nas_entry {
    u32 id, size, directory;
    char name[XO_FAT_NAME_BYTES];               /* As shown: ASCII, '?' for anything else. */
};
#define XO_NAS_MEMORY (XO_SMB_BUFFER + XO_NAS_NODES + 4u * XO_NAS_BUCKETS \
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

struct xo_nas {
    struct xo_fat volume;                       /* First: the volume is the NAS. */
    struct xo_smb smb;
    struct xo_smb_io io;
    struct xo_nas_link link;
    char address[XO_NAS_ADDRESS], share[XO_NAS_TEXT], user[XO_NAS_TEXT], domain[XO_NAS_TEXT];
    u8 secret[16];
    u32 connected, result, generation, full;
    u8 *buffer, *nodes;
    u32 nodes_used, *buckets;
    struct xo_nas_entry *entries;
    u32 *order, count, listed, parent, truncated;
    u32 open;                                   /* The open file's number + 1. */
    u8 handle[16];
};

/* `memory`: XO_NAS_MEMORY bytes, or 0 until xo_nas_attach (what to reach can be given before). */
void xo_nas_init(struct xo_nas *nas, u8 *memory, const struct xo_smb_io *io, const struct xo_nas_link *link);
void xo_nas_attach(struct xo_nas *nas, u8 *memory);
/* What to reach; every number seen before means nothing any more (xo_nas_generation changes). */
void xo_nas_set(struct xo_nas *nas, const char *address, const char *share, const char *user, const char *domain,
                const u8 secret[16]);
u32 xo_nas_ready(const struct xo_nas *nas);     /* 1 when an address and a share were given. */
u32 xo_nas_secret_kept(const struct xo_nas *nas);   /* 1 when a password's NTOWFv2 is kept. */
/* Signs in and opens the share now, when not done yet: an XO_SMB_* result. */
u32 xo_nas_connect(struct xo_nas *nas);
void xo_nas_hang_up(struct xo_nas *nas);
struct xo_fat *xo_nas_volume(struct xo_nas *nas);
u32 xo_nas_result(const struct xo_nas *nas);    /* The last operation's XO_SMB_*. */
u32 xo_nas_generation(const struct xo_nas *nas);
u32 xo_nas_left_out(const struct xo_nas *nas);  /* 1 when the last folder had more than XO_NAS_LIST_MOST. */

/* NAS.SAV's payload (XO_NAS_SAVE_BYTES), and back: 1 when it is one. */
u32 xo_nas_save(const struct xo_nas *nas, u8 *out);
u32 xo_nas_load(struct xo_nas *nas, const u8 *in, u32 length);

#endif
