#ifndef XENONOS_DISK_H
#define XENONOS_DISK_H
#include "fat.h"
#include "dvd.h"

#define XO_DISK_NO_KEY 100u
/* Problems of the disc drive (kernel/dvd.c); disc format problems are
 * 300 + an XO_FAT_* code. */
#define XO_DISK_NO_DRIVE 101u
#define XO_DISK_NO_DISC 102u
#define XO_DISK_DRIVE_ERROR 103u
#define XO_DISK_NO_HARD 104u
#define XO_DISK_HARD_ERROR 105u

/* The FAT32 volume of the attached USB key, mounted on first use and again
 * whenever the key changes. Returns 0 when there is none; *problem then
 * holds XO_DISK_NO_KEY or an XO_FAT_* code. */
struct xo_fat *xo_disk_volume(u32 *problem);
/* What the file browser and the programs it starts read from: the USB key
 * (0, the default) or the disc in the drive (1). Choosing the disc reads
 * it afresh the next time it is needed. Everything else in the kernel
 * (saved networks, saves) keeps using the key through xo_disk_volume. */
enum { XO_DISK_KEY, XO_DISK_DISC, XO_DISK_HARD };
void xo_disk_select(u32 source);
u32 xo_disk_source(void);
/* 1 for anything but the key: nothing can be written there. */
u32 xo_disk_on_disc(void);
/* 1 when the disc is an audio CD: its tracks stand for files, and
 * xo_disk_toc gives where each one starts. */
u32 xo_disk_audio(void);
const struct xo_dvd_toc *xo_disk_toc(void);
struct xo_fat *xo_disk_current(u32 *problem);
/* 1 once after each attempt to read a disc, for the log. */
u32 xo_disk_disc_tried(void);
/* 0 when the last attempt mounted the disc, else its problem code. */
u32 xo_disk_disc_problem(void);

/* Writes one sector of the USB key's volume, for kernel/save.c only. Refused
 * (non-zero) unless the sector lies in the volume's data area: the boot
 * sector, the partition table and the FAT can never be reached. */
u32 xo_disk_write(u32 lba, const u8 *data);

/* Creates the empty folder XENONOS at the root of the hard disk's data
 * partition (M88), the date `stamp` in its entry: an XO_FATXW_* code, and
 * the sectors written. Called only after the confirmation on screen. */
u32 xo_disk_make_home(u32 stamp, u32 *written);
/* Writes the file BONJOUR.TXT (at most 512 bytes) inside XENONOS (M89),
 * then reads it back as any file is read: *same is 1 when it came back as
 * written. Called only after the confirmation on screen. */
u32 xo_disk_make_note(u32 stamp, const u8 *text, u32 size, u32 *written, u32 *same);
/* Creates IMAGES, MUSIQUE, VIDEOS and TEXTES inside XENONOS (M90), those
 * not there yet. Called only after the confirmation on screen. */
u32 xo_disk_make_folders(u32 stamp, u32 *written, u32 *made, u32 *already);

/* Copying a file of the USB key into XENONOS (M92). The folder its kind
 * goes in ("IMAGES", "MUSIQUE", "VIDEOS", "TEXTES", or "" for XENONOS
 * itself); whether it may be copied (never a .SAV); the name it gets
 * there, XO_DISK_COPY_NAME bytes with its end. */
#define XO_DISK_COPY_NAME 43u
#define XO_DISK_COPY_KEY_ERROR 100u     /* The key could not be read: everything given back. */
#define XO_DISK_COPY_REFUSED 101u       /* Not a file of the key that may be copied. */
const char *xo_disk_copy_folder(const char *name);
u32 xo_disk_copy_allowed(const char *name);
void xo_disk_copy_name(const char *name, char *out);
/* After each piece: non-zero to stop (everything taken is given back). */
typedef u32 (*xo_disk_tick)(u32 done, u32 size);
/* Copies `file` of the key to `path` (XENONOS/...), the date `stamp` in its
 * entry: an XO_FATXW_* or XO_DISK_COPY_* code, the sectors written, and
 * whether it was stopped. Called only after the confirmation on screen. */
u32 xo_disk_copy(const struct xo_fat_entry *file, const char *path, u32 stamp, xo_disk_tick tick,
                 u32 *written, u32 *stopped);

/* Deleting a file or an empty folder, and moving a file to another folder,
 * inside XENONOS (M97, the writer's own of M96): an XO_FATXW_* code and the
 * sectors written. Called only after the confirmation on screen. */
#define XO_DISK_PROGRAM_OPEN 102u       /* A program is open: nothing done. */
u32 xo_disk_delete(const char *path, u32 *written);
u32 xo_disk_move(const char *path, const char *folder, u32 *written);
/* The folders of XENONOS on the hard disk, read only (M97): XENONOS itself
 * first, then the folders directly inside it, `most` in all at most. While
 * the key is shown, the hard disk is read aside. 0: XENONOS not read. */
#define XO_DISK_FOLDERS_MOST 12u
u32 xo_disk_home_folders(struct xo_fat_entry *out, u32 most);

#endif
