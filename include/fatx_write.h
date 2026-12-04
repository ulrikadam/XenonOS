#ifndef XENONOS_FATX_WRITE_H
#define XENONOS_FATX_WRITE_H
#include "xenonos.h"

/* Writer for the folder XENONOS of the Xbox 360 hard disk's data partition
 * (FATX, "XTAF"): the first step of the writing series (M87,
 * docs/DISQUE-DUR.md, "L'écriture"). PC ONLY in this step: scripts/build.py
 * does not build it into the console's kernel, and tests/test_fatx_write.py
 * checks that xenon.elf holds none of it. The disk driver still has no
 * command that writes.
 *
 * It creates the folder XENONOS at the root, folders inside it and files
 * inside them, nothing else: it never deletes, renames or changes an entry
 * it did not just create, takes only clusters the table says are free
 * (read again just before they are taken), and every sector it writes goes
 * through a fence that refuses the whole write if a single byte outside
 * its own clusters, their entries of the table and the one new entry of a
 * folder would change. What it wrote is read back. One volume at a time. */

typedef u32 (*xo_fatxw_read)(u32 sector, u8 *out);           /* 0: done. */
typedef u32 (*xo_fatxw_write)(u32 sector, const u8 *data);   /* 0: done. */
/* M94: `count` sectors at once, 32 at most; 0: done. */
typedef u32 (*xo_fatxw_read_many)(u32 sector, u32 count, u8 *out);
typedef u32 (*xo_fatxw_write_many)(u32 sector, u32 count, const u8 *data);

enum {
    XO_FATXW_OK,
    XO_FATXW_READ_ERROR,
    XO_FATXW_WRITE_ERROR,       /* Refused by the disk, or not read back as written. */
    XO_FATXW_NO_PARTITION,      /* The letters XTAF are not there. */
    XO_FATXW_BAD_GEOMETRY,
    XO_FATXW_BAD_CHAIN,         /* A folder or the table makes no sense: nothing written. */
    XO_FATXW_OUTSIDE,           /* Not inside XENONOS. */
    XO_FATXW_BAD_NAME,
    XO_FATXW_EXISTS,
    XO_FATXW_NOT_FOUND,         /* The folder to write in does not exist. */
    XO_FATXW_NOT_FOLDER,
    XO_FATXW_FOLDER_FULL,       /* No free place at the end of the folder's clusters. */
    XO_FATXW_NO_SPACE,
    XO_FATXW_FENCE,             /* A write would have changed a byte it must not. */
    XO_FATXW_CHANGED,           /* A cluster taken was no longer free when read again. */
    XO_FATXW_TOO_LARGE,
    XO_FATXW_NOT_OPEN,
    XO_FATXW_BUSY,              /* A file by pieces is under way (M91). */
    XO_FATXW_SCATTERED,         /* Its clusters would make too many runs: free space too scattered. */
    XO_FATXW_BAD_CHUNK,         /* A piece after a short one, or after a failure. */
    XO_FATXW_NOT_EMPTY,         /* A folder with something in it is not deleted (M96). */
    XO_FATXW_IS_FOLDER,         /* Only files are moved (M96). */
};

/* The partition: `sectors` sectors from sector `first` of the disk. */
u32 xo_fatxw_open(xo_fatxw_read read, xo_fatxw_write write, u32 first, u32 sectors);
/* "XENONOS", "XENONOS/MUSIQUE", ...: the last name is created, the folders
 * before it must exist. `stamp`: the date and time written in the entry,
 * as the caller makes them. */
u32 xo_fatxw_folder(const char *path, u32 stamp);
/* "XENONOS/NOTES.TXT", ...: a new file; an existing one is never replaced. */
u32 xo_fatxw_file(const char *path, const u8 *data, u32 size, u32 stamp);

/* A file by pieces (M91), up to 4 GiB - 1: _begin checks its path and the
 * place of its entry; each _append writes whole clusters (only the last
 * piece may end inside one: xo_fatxw_cluster_bytes); _end writes the entry,
 * with the size, last. After any failure, or to stop, _abandon gives every
 * cluster taken back to the table (not if an entry already stands in its
 * place). One at a time; nothing else is written meanwhile. */
u32 xo_fatxw_cluster_bytes(void);
u32 xo_fatxw_begin(const char *path, u32 stamp);
u32 xo_fatxw_append(const u8 *data, u32 bytes);
u32 xo_fatxw_end(void);
u32 xo_fatxw_abandon(void);
/* M94: after xo_fatxw_open, hooks that move several sectors at once: a
 * file by pieces then writes each whole cluster with them, and reads it
 * back the same way. Forgotten at the next opening. */
void xo_fatxw_bulk(xo_fatxw_read_many read_many, xo_fatxw_write_many write_many);

/* M96, inside XENONOS only, never XENONOS itself. Deleting a file or an
 * empty folder: its entry marked deleted first, then its clusters given
 * back to the table (not when another entry still starts there). Its chain
 * is checked before anything is written. */
u32 xo_fatxw_delete(const char *path);
/* Moving a file to another folder inside XENONOS ("XENONOS", "XENONOS/
 * MUSIQUE", ...), with its name: the new entry first, then the old one
 * marked deleted. The data do not move. */
u32 xo_fatxw_move(const char *path, const char *folder_path);

#endif
