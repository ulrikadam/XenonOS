#ifndef XENONOS_BACKUP_H
#define XENONOS_BACKUP_H
#include "fat.h"
#include "save.h"

/* M130 (V1.5.0, the user's decision): the console's keys and its NAND
 * copied onto the USB key, into two files the user put there first, blank
 * and of the right size; they are rewritten in place, never created,
 * resized or renamed (docs/SAUVEGARDE.md). Read only for the console. */
#define XO_BACKUP_KEYS_FILE "CLES.SAV"
#define XO_BACKUP_NAND_FILE "NAND.SAV"
#define XO_BACKUP_KEYS_BYTES 512u
#define XO_BACKUP_PAGE 512u                 /* A page of the NAND... */
#define XO_BACKUP_PAGE_RAW 528u             /* ...and its 16 bytes of spare, as XeLL's flashdmp.bin. */
#define XO_BACKUP_BLOCK_PAGES 32u           /* A block of 16 KiB: 33 sectors raw. */
#define XO_BACKUP_NAND_PAGES 0x8000u        /* 16 MiB, the only size taken. */
#define XO_BACKUP_NAND_BYTES (XO_BACKUP_NAND_PAGES * XO_BACKUP_PAGE_RAW)
/* The caller's work area: a raw block, then the keyvault. */
#define XO_BACKUP_WORK_BYTES (XO_BACKUP_BLOCK_PAGES * XO_BACKUP_PAGE_RAW + 0x4000u)

enum {
    XO_BACKUP_OK, XO_BACKUP_ABSENT, XO_BACKUP_WRONG_SIZE, XO_BACKUP_READ_ONLY, XO_BACKUP_FOREIGN,
    XO_BACKUP_IO_ERROR, XO_BACKUP_VERIFY_FAILED, XO_BACKUP_NAND_MMC, XO_BACKUP_NAND_SIZE,
    XO_BACKUP_NAND_INTERRUPTS, XO_BACKUP_NAND_TIMEOUT, XO_BACKUP_STOPPED, XO_BACKUP_BAD_ARGUMENT,
    XO_BACKUP_NOT_DONE
};

struct xo_backup_report {
    u32 keys;                   /* XO_BACKUP_* of the keys' file. */
    u32 vault;                  /* 1: the keyvault's check passed, the drive's key is in the file. */
    u32 nand;                   /* XO_BACKUP_* of the NAND's file. */
    u32 config;                 /* The NAND controller's configuration, read. */
    u32 pages, page_errors;     /* Pages copied; pages the controller marked (counted, copied as read). */
    u32 original, quiet;        /* V1.5.2: the configuration found, and as written for the backup. */
    u32 quieted, restored;      /* 1 when it was written; 1 when given back exactly (2: read back other). */
};

/* V1.5.3: sectors of the key written several at a time (1 to XO_BACKUP_RUN,
 * one after the other on the key). */
#define XO_BACKUP_RUN 16u
typedef u32 (*xo_backup_write_many)(u32 lba, u32 count, const u8 *data);

/* Called after each block of the NAND; non-zero stops the copy. */
typedef u32 (*xo_backup_progress)(u32 pages_done, u32 pages_total);

/* The fuses, the CPU key and, when the keyvault decrypts, the drive's key,
 * as text in CLES.SAV (blank, or a backup of ours), read back after. The
 * work area (XO_BACKUP_WORK_BYTES) is wiped before returning. */
u32 xo_backup_keys(struct xo_fat *fs, xo_sector_write write, u8 *work, struct xo_backup_report *report);
/* The whole NAND (16 MiB and its spare) into NAND.SAV (blank, or a NAND
 * already: it starts with FF 4F), read back after. */
u32 xo_backup_nand(struct xo_fat *fs, xo_backup_write_many write, u8 *work, xo_backup_progress progress,
                   struct xo_backup_report *report);

/* V1.5.2 (the user's decision): a controller whose interrupt is on gets
 * the configuration libxenon's sfcx_init writes (its interrupt, write
 * protection and DMA length off) for the time of the backup; then its own
 * value back, read again. Nothing else is ever written to it. */
u32 xo_backup_quiet(struct xo_backup_report *report);
void xo_backup_restore(struct xo_backup_report *report);

/* One line of the fuses, as libxenon's xenon_secotp_read_line reads it
 * (arch/powerpc/fuses.S; the PC tests give their own). */
void xo_fuse_line(u32 line, u32 out[2]);

#endif
