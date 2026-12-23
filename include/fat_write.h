#ifndef XENONOS_FAT_WRITE_H
#define XENONOS_FAT_WRITE_H
#include "xenonos.h"
#include "fatx_write.h"                 /* The codes (XO_FATXW_*), shared with the hard disk's writer. */

/* V1.31.0 (the user's decision of 8 December 2026, "Oui, continue", after the protections were put to them):
 * the USB key's writer (FAT32), kernel/fat_write.c, pure: it reads and writes the key through the functions it
 * is given and touches no device. A new folder, a file deleted, an empty folder deleted, a folder and everything
 * in it deleted (checked whole first), a file moved to another folder, a file or a folder renamed, a file written
 * by pieces (a copy onto the key); nothing else.
 *
 * Never touched, whatever is asked (xo_fatw_protected): at the key's root xenon.elf, NOYAU.ELF, FreeMyXe.ini,
 * the folders BadUpdatePayload, Content and System Volume Information and everything in them; any file named
 * *.SAV anywhere, and a folder holding one is neither renamed nor deleted; nothing is ever created, moved or
 * renamed to such a name or into such a folder. A read-only entry is left alone. Never written: the partition
 * table, the boot sector and its copy, the reserved sectors but the FSInfo's free count and next free cluster.
 * Every sector written goes through a fence that refuses it whole if a single byte outside what the operation
 * may change would change, and is read back. Clusters are taken only when the table says they are free (read
 * just before). New names: 1 to 63 characters of printable ASCII (what the key's reader shows), none of
 * " * / : < > ? \ |, not ending with a dot or a space; a long name and a short name (NAME~N.EXT) are written
 * for each new entry. A file moved keeps its long name's entries as they were. */

typedef u32 (*xo_fatw_read)(u32 lba, u8 *out);              /* 0: done. */
typedef u32 (*xo_fatw_write)(u32 lba, const u8 *data);      /* 0: done. */
/* `count` sectors in a row at once, 16 at most; 0: done. Since V1.31.1 what write_many writes may stay in the
 * key's cache until `sync` (SYNCHRONIZE CACHE), which the writer calls before an entry points at it; `write`
 * (one sector) is written for good, everything before it with it. */
typedef u32 (*xo_fatw_read_many)(u32 lba, u32 count, u8 *out);
typedef u32 (*xo_fatw_write_many)(u32 lba, u32 count, const u8 *data);
typedef u32 (*xo_fatw_sync)(void);

#define XO_FATW_NAME 64u                /* A name and its end. */
#define XO_FATW_PATH 256u
#define XO_FATW_RUN 16u

/* The key, `sectors` long: its first FAT32 volume (at sector 0, or the first FAT32 partition of its table).
 * Hooks for runs of sectors may follow (xo_fatw_bulk); forgotten at the next opening. */
u32 xo_fatw_open(xo_fatw_read read, xo_fatw_write write, u32 sectors);
void xo_fatw_bulk(xo_fatw_read_many read_many, xo_fatw_write_many write_many, xo_fatw_sync sync);

/* 1 when `path` ("Games/A/b.nes", from the root, '/' between names, any case) is, or is inside, what is never
 * touched. */
u32 xo_fatw_protected(const char *path);
/* V1.87.0: NOYAU.ELF at the top writable (1) or protected again (0); kernel/disk.c alone opens it. */
void xo_fatw_kernel_open(u32 open);
/* A name a new entry may take (the rules above), 1 when it may. */
u32 xo_fatw_name_valid(const char *name);

/* `stamp`: date (high 16 bits) and time (low 16 bits) as FAT writes them, from the caller. */
u32 xo_fatw_folder(const char *path, u32 stamp);
/* A file, or an empty folder: its entry marked deleted first, then its clusters given back. */
u32 xo_fatw_delete(const char *path);
/* A file into the folder `folder` ("" the root), with its name: the new entry first, then the old one. */
u32 xo_fatw_move(const char *path, const char *folder);
/* A file or a folder: the new entry in the same folder first, then the old one; its data do not move. */
u32 xo_fatw_rename(const char *path, const char *name);
/* A folder and everything in it: xo_fatw_survey only reads and checks it all (names, chains, nothing protected
 * inside, 8 levels, 256 folders, 16384 entries) and counts; xo_fatw_delete_tree checks the same first, nothing
 * written if anything is wrong, then deletes one entry at a time, the folder last; `tick` may stop it between
 * two (returning nonzero). */
u32 xo_fatw_survey(const char *path, u32 *files, u32 *folders, u32 *kilobytes);
u32 xo_fatw_delete_tree(const char *path, xo_fatxw_tick tick, u32 *deleted);
/* A new file by pieces: _begin checks its path; each _append writes whole clusters (the last piece may end
 * inside one) and, with the hooks for runs, reads them back over `data` (whose bytes are then what the key
 * holds); since V1.31.1 a piece's clusters are taken together (XO_FATW_BATCH at most at once), each sector of
 * the table written once for them, and the sectors in runs across clusters that follow each other; _end
 * empties the key's cache, then writes its entry, with its size, last; _abandon gives back every cluster
 * taken. One at a time; nothing else is written meanwhile. */
#define XO_FATW_BATCH 128u
u32 xo_fatw_cluster_bytes(void);
u32 xo_fatw_begin(const char *path, u32 stamp);
u32 xo_fatw_append(u8 *data, u32 bytes);
u32 xo_fatw_end(void);
u32 xo_fatw_abandon(void);
/* V1.42.0: the file `path` (its last name: `name`) written whole in place of the one before, through `fresh`
 * (the same path and ".new"): `fresh` written, the old file deleted, `fresh` renamed. Cut by the power
 * anywhere, a whole file stands under one of the two names, and the next call puts things right first: a
 * `fresh` left alone takes the name, one left on the same clusters as the file is only taken away. Its folder
 * must be there. */
u32 xo_fatw_replace(const char *path, const char *fresh, const char *name, u8 *data, u32 bytes, u32 stamp);

#endif
