#include "backup.h"
#include "app.h"
#include "crypto.h"
#include "dvd.h"                        /* Four bytes in the order of the data stream. */
#include "usb.h"

/* M130 (V1.5.0). The user's decision, 5 December 2026: "Si il faut
 * sauvegarder les key et nand sur la clé usb je l'autorise et ajoute un
 * écran d'avertissement et mets un garde-fou pour [éviter] la lecture via
 * le réseau", then "Oui" to the plan. Everything read here is the console's
 * secret: nothing of it is ever logged, shown or handed to anyone but the
 * two files; the caller wipes its work area, this file wipes its own.
 *
 * Read only for the console, as libxenon reads it (work/libxenon):
 * - the fuses: xenon_secotp_read_line (xo_fuse_line), and the CPU key from
 *   them as cpu_get_key makes it (lines 3 | 4, then 5 | 6);
 * - the keyvault: read by the controller as libxenon's sfcx_read_page
 *   with raw 0 (command 02, a logical page to the buffer), its place and
 *   size from the flash's header (0x6C, 0x60), decrypted as kv_read. Not
 *   through the logical window (0xC8000000) as xenon_get_logical_nand_data
 *   does: the table of thread 0's translations has no such segment, and
 *   V1.5.0 stopped there on the console (exception 300). Decrypted as kv_read
 *   (RC4 with the first 16 bytes of HMAC-SHA1(CPU key, its first 16
 *   bytes), checked with HMAC-SHA1(CPU key, the rest and 07 12)); the
 *   drive's key at 0x100 (kv_get_key, XEKEY_DVD_KEY);
 * - the NAND, raw: sfcx_read_page(raw) page by page: its status cleared,
 *   the address, command 03 (physical page to the buffer), the status
 *   waited for, the address 0, then command 00 (buffer to the register)
 *   and the data register, 132 times. Only those three commands, never
 *   01, 04, 05 (write, erase), 06 to 08 (DMA), 55/AA (unlock). The
 *   configuration is written only by xo_backup_quiet, as libxenon's
 *   sfcx_init writes it, when the controller's interrupt is on (the
 *   console's system leaves it on; XeLL's second stage turns it off: V1.5.0
 *   and V1.5.1 left such a controller alone), then given back by
 *   xo_backup_restore (V1.5.2, the user's decision). The size taken is
 *   libxenon's 16 MiB small block only; an eMMC (Corona 4 GB: bridge
 *   revision 0x70 or more and SFCX_PHISON not zero) is refused, as XeLL
 *   skips it.
 * The USB key: each file found at the root with its exact size, not
 * read-only, blank or already ours, rewritten sector by sector along its
 * own chain of clusters (xo_disk_write keeps every sector inside the data
 * area), then read back. */
#define FLASH_MAGIC 0xff4fu
#define FLASH_VAULT_SIZE 0x60u
#define FLASH_VAULT_PLACE 0x6cu
#define FLASH_WINDOW 0x4000000u
#define VAULT_MOST 0x4000u
#define VAULT_DRIVE_KEY 0x100u
#define SFC 0xea00c000u
#define SFC_CONFIG 0x00u
#define SFC_STATUS 0x04u
#define SFC_COMMAND 0x08u
#define SFC_ADDRESS 0x0cu
#define SFC_DATA 0x10u
#define SFC_PHISON 0xfcu
#define SFC_PAGE_BUF_TO_REG 0x00u
#define SFC_LOG_PAGE_TO_BUF 0x02u
#define SFC_PHY_PAGE_TO_BUF 0x03u
#define SFC_BUSY 0x1u
#define SFC_ERROR 0x8feu                /* Illegal logical, address, bad block, no replacement, ECC, write. */
#define SFC_INT_EN 0x4u
#define SFC_QUIET 0x3ccu                /* sfcx_init: CONFIG_INT_EN | CONFIG_WP_EN | CONFIG_DMA_LEN off. */
#define BRIDGE_REVISION 0xd0000008u
#define WAIT_MOST 200000u
#define KEYS_TITLE "XENONOS - SAUVEGARDE DES CLES"

static void wipe(volatile u8 *at, u32 bytes) {
    for (u32 i = 0; i < bytes; ++i) at[i] = 0;
}

/* ---- the keys ---- */
static void cpu_key(u32 fuse[12][2], u8 key[16]) {
    u32 words[4] = {fuse[3][0] | fuse[4][0], fuse[3][1] | fuse[4][1], fuse[5][0] | fuse[6][0], fuse[5][1] | fuse[6][1]};
    for (u32 i = 0; i < 4u; ++i) {
        key[4u * i] = (u8)(words[i] >> 24);
        key[4u * i + 1u] = (u8)(words[i] >> 16);
        key[4u * i + 2u] = (u8)(words[i] >> 8);
        key[4u * i + 3u] = (u8)words[i];
        words[i] = 0;
    }
}

static u32 be32(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }

/* sfcx_read_page: raw, a physical page and its spare (command 03); else a
 * logical page (command 02). 0, 1 when the controller marked the page, 2
 * when it never answered. */
static u32 page_read(u32 address, u8 *out, u32 raw) {
    xo_mmio_write32le(SFC + SFC_STATUS, xo_mmio_read32le(SFC + SFC_STATUS));
    xo_mmio_write32le(SFC + SFC_ADDRESS, address);
    xo_mmio_write32le(SFC + SFC_COMMAND, raw ? SFC_PHY_PAGE_TO_BUF : SFC_LOG_PAGE_TO_BUF);
    u32 status, waited = 0;
    while ((status = xo_mmio_read32le(SFC + SFC_STATUS)) & SFC_BUSY)
        if (++waited >= WAIT_MOST) return 2;
    xo_mmio_write32le(SFC + SFC_ADDRESS, 0);
    for (u32 i = 0; i < (raw ? XO_BACKUP_PAGE_RAW : XO_BACKUP_PAGE); i += 4u) {
        xo_mmio_write32le(SFC + SFC_COMMAND, SFC_PAGE_BUF_TO_REG);
        u32 word = xo_mmio_read32le(SFC + SFC_DATA);
        out[i] = (u8)word;
        out[i + 1u] = (u8)(word >> 8);
        out[i + 2u] = (u8)(word >> 16);
        out[i + 3u] = (u8)(word >> 24);
    }
    return (status & SFC_ERROR) ? 1u : 0u;
}

/* Bytes of the logical flash, page by page through `page` (512 bytes); 1
 * when a page could not be read. */
static u32 logical_read(u32 offset, u8 *out, u32 bytes, u8 *page) {
    for (u32 done = 0; done < bytes;) {
        u32 at = offset + done, start = at & ~(XO_BACKUP_PAGE - 1u), skip = at - start;
        u32 take = XO_BACKUP_PAGE - skip < bytes - done ? XO_BACKUP_PAGE - skip : bytes - done;
        if (page_read(start, page, 0)) return 1;
        for (u32 i = 0; i < take; ++i) out[done + i] = page[skip + i];
        done += take;
    }
    return 0;
}

/* Which flash: 0 for libxenon's 16 MiB small block; else the reason. */
static u32 which_flash(u32 *config) {
    if ((xo_mmio_read32le(BRIDGE_REVISION) & 0xffu) >= 0x70u && xo_mmio_read32le(SFC + SFC_PHISON))
        return XO_BACKUP_NAND_MMC;
    *config = xo_mmio_read32le(SFC + SFC_CONFIG);
    u32 kind = (*config >> 17) & 3u, size = (*config >> 4) & 3u;
    if (!((kind == 0u && size == 1u) || (kind == 1u && size == 1u) || (kind == 2u && size == 0u)))
        return XO_BACKUP_NAND_SIZE;
    return XO_BACKUP_OK;
}

/* The controller, read only: which flash, and whether it may interrupt.
 * 0 when it may be read; else the reason (XO_BACKUP_NAND_*). */
static u32 controller(struct xo_backup_report *report) {
    u32 code = which_flash(&report->config);
    if (code) return code;
    if (report->config & SFC_INT_EN) return XO_BACKUP_NAND_INTERRUPTS;
    return XO_BACKUP_OK;
}

u32 xo_backup_quiet(struct xo_backup_report *report) {
    u32 config = 0;
    if (!report) return XO_BACKUP_BAD_ARGUMENT;
    report->original = report->quiet = report->quieted = report->restored = 0;
    u32 code = which_flash(&config);
    if (code) return code;                          /* Not ours to touch: nothing written. */
    report->original = report->quiet = config;
    if (!(config & SFC_INT_EN)) return XO_BACKUP_OK;    /* As XeLL leaves it: nothing to write. */
    xo_mmio_write32le(SFC + SFC_CONFIG, config & ~SFC_QUIET);
    report->quieted = 1;
    report->quiet = xo_mmio_read32le(SFC + SFC_CONFIG);
    return (report->quiet & SFC_INT_EN) ? XO_BACKUP_NAND_INTERRUPTS : XO_BACKUP_OK;
}

void xo_backup_restore(struct xo_backup_report *report) {
    if (!report || !report->quieted) return;
    xo_mmio_write32le(SFC + SFC_STATUS, xo_mmio_read32le(SFC + SFC_STATUS));   /* What the reads left, first. */
    xo_mmio_write32le(SFC + SFC_CONFIG, report->original);
    report->quieted = 0;
    report->restored = xo_mmio_read32le(SFC + SFC_CONFIG) == report->original ? 1u : 2u;
}

static void rc4(const u8 key[16], u8 *data, u32 bytes) {
    u8 s[256];
    u32 i, j = 0;
    for (i = 0; i < 256u; ++i) s[i] = (u8)i;
    for (i = 0; i < 256u; ++i) {
        j = (j + s[i] + key[i % 16u]) & 0xffu;
        u8 t = s[i];
        s[i] = s[j];
        s[j] = t;
    }
    i = j = 0;
    for (u32 k = 0; k < bytes; ++k) {
        i = (i + 1u) & 0xffu;
        j = (j + s[i]) & 0xffu;
        u8 t = s[i];
        s[i] = s[j];
        s[j] = t;
        data[k] ^= s[(s[i] + s[j]) & 0xffu];
    }
    wipe(s, sizeof(s));
}

/* The drive's key, from the keyvault; 1 when it cannot be had. */
static u32 drive_key(const u8 cpu[16], u8 *vault, u8 *page, u8 out[16]) {
    u8 header[0x70], digest[20], rc4_key[16];
    static const u8 tail[2] = {0x07, 0x12};
    for (u32 i = 0; i < 16u; ++i) out[i] = 0;
    if (logical_read(0, header, sizeof(header), page)) return 1;
    u32 size = be32(header + FLASH_VAULT_SIZE), place = be32(header + FLASH_VAULT_PLACE);
    u32 bad = ((u32)header[0] << 8 | header[1]) != FLASH_MAGIC || size < VAULT_DRIVE_KEY + 16u || size > VAULT_MOST
              || (size & 3u) || (place & 3u) || place >= FLASH_WINDOW || size > FLASH_WINDOW - place;
    wipe(header, sizeof(header));
    if (bad) return 1;
    if (logical_read(place, vault, size, page)) {
        wipe(vault, size);
        wipe(page, XO_BACKUP_PAGE);
        return 1;
    }
    wipe(page, XO_BACKUP_PAGE);
    xo_hmac_sha1(cpu, 16, vault, 16, 0, 0, 0, 0, digest);
    for (u32 i = 0; i < 16u; ++i) rc4_key[i] = digest[i];
    rc4(rc4_key, vault + 16, size - 16u);
    xo_hmac_sha1(cpu, 16, vault + 16, size - 16u, tail, sizeof(tail), 0, 0, digest);
    for (u32 i = 0; i < 16u; ++i) bad |= digest[i] != vault[i];
    for (u32 i = 0; i < 16u; ++i) out[i] = bad ? 0 : vault[VAULT_DRIVE_KEY + i];
    wipe(rc4_key, sizeof(rc4_key));
    wipe(digest, sizeof(digest));
    wipe(vault, size);
    return bad;
}

static u32 text(u8 *out, u32 n, const char *words) {
    while (*words && n < XO_BACKUP_KEYS_BYTES) out[n++] = (u8)*words++;
    return n;
}

static u32 hex(u8 *out, u32 n, const u8 *bytes, u32 count) {
    static const char digits[] = "0123456789ABCDEF";
    for (u32 i = 0; i < count && n + 2u <= XO_BACKUP_KEYS_BYTES; ++i) {
        out[n++] = (u8)digits[bytes[i] >> 4];
        out[n++] = (u8)digits[bytes[i] & 15u];
    }
    return n;
}

/* A file of the root, checked: its first cluster and its first sector. */
static u32 locate(struct xo_fat *fs, const char *name, u32 size, struct xo_fat_entry *file, u8 first[512]) {
    u32 done = 0, kept = 0;
    /* V1.86.0 (the user's "Dossier XENONOS"): in XENONOS\Sauvegardes when it is there, else at the root. */
    if ((!xo_place_new(fs, XO_PLACE_SAVES, &kept) || xo_app_find(fs, kept, name, file)) && xo_app_find(fs, 0, name, file))
        return XO_BACKUP_ABSENT;
    if (file->directory || file->size != size) return XO_BACKUP_WRONG_SIZE;
    if (file->attributes & 0x01u) return XO_BACKUP_READ_ONLY;
    if (xo_fat_read(fs, file->cluster, file->size, 0, first, 512, &done) || done != 512u) return XO_BACKUP_IO_ERROR;
    return XO_BACKUP_OK;
}

static u32 blank(const u8 *sector) {
    for (u32 i = 0; i < 512u; ++i)
        if (sector[i]) return 0;
    return 1;
}

u32 xo_backup_keys(struct xo_fat *fs, xo_sector_write write, u8 *work, struct xo_backup_report *report) {
    struct xo_fat_entry file;
    u8 sector[512], check[512], cpu[16], drive[16];
    u32 fuse[12][2], lba = 0;
    if (!fs || !write || !work || !report) return XO_BACKUP_BAD_ARGUMENT;
    report->keys = XO_BACKUP_NOT_DONE;
    report->vault = 0;
    u32 code = locate(fs, XO_BACKUP_KEYS_FILE, XO_BACKUP_KEYS_BYTES, &file, sector);
    if (!code && !blank(sector)) {                  /* Blank, or a backup of ours. */
        for (u32 i = 0; KEYS_TITLE[i]; ++i)
            if (sector[i] != (u8)KEYS_TITLE[i]) code = XO_BACKUP_FOREIGN;
    }
    if (!code && xo_fat_file_sector(fs, file.cluster, &lba)) code = XO_BACKUP_IO_ERROR;
    if (code) return report->keys = code;
    for (u32 i = 0; i < 12u; ++i) xo_fuse_line(i, fuse[i]);
    cpu_key(fuse, cpu);
    u32 refused = controller(report);             /* The same checks as for the NAND, first. */
    report->vault = !refused && !drive_key(cpu, work + XO_BACKUP_BLOCK_PAGES * XO_BACKUP_PAGE_RAW, work, drive);
    for (u32 i = 0; i < 512u; ++i) sector[i] = 0;
    u32 n = text(sector, 0, KEYS_TITLE " (V1)\r\nA GARDER SECRET : NE JAMAIS PUBLIER NI ENVOYER.\r\nCLE CPU : ");
    n = hex(sector, n, cpu, 16);
    n = text(sector, n, "\r\nCLE DU LECTEUR : ");
    n = report->vault ? hex(sector, n, drive, 16)
      : text(sector, n, refused ? "NON LUE (CONTROLEUR DE LA NAND PAS PRIS)" : "ILLISIBLE (KEYVAULT)");
    n = text(sector, n, "\r\nFUSIBLES :\r\n");
    for (u32 i = 0; i < 12u; ++i) {
        u8 line[8] = {(u8)(fuse[i][0] >> 24), (u8)(fuse[i][0] >> 16), (u8)(fuse[i][0] >> 8), (u8)fuse[i][0],
                      (u8)(fuse[i][1] >> 24), (u8)(fuse[i][1] >> 16), (u8)(fuse[i][1] >> 8), (u8)fuse[i][1]};
        char number[3] = {(char)('0' + i / 10u), (char)('0' + i % 10u), 0};
        n = text(sector, n, number);
        n = text(sector, n, " : ");
        n = hex(sector, n, line, 8);
        n = text(sector, n, "\r\n");
        wipe(line, sizeof(line));
        fuse[i][0] = fuse[i][1] = 0;
    }
    wipe(cpu, sizeof(cpu));
    wipe(drive, sizeof(drive));
    code = write(lba, sector) ? XO_BACKUP_IO_ERROR : XO_BACKUP_OK;
    xo_fat_forget(fs);
    if (!code && fs->read(lba, check)) code = XO_BACKUP_IO_ERROR;
    for (u32 i = 0; !code && i < 512u; ++i)
        if (check[i] != sector[i]) code = XO_BACKUP_VERIFY_FAILED;
    wipe(sector, sizeof(sector));
    wipe(check, sizeof(check));
    wipe(work, XO_BACKUP_WORK_BYTES);
    return report->keys = code;
}

/* ---- the NAND ---- */
/* Where the file's sectors are, one after the other, along its chain. */
struct walk { struct xo_fat *fs; u32 cluster, index, left; };

static u32 walk_next(struct walk *w, u32 *lba) {
    if (!w->left) return 1;
    if (w->index == w->fs->sectors_per_cluster) {
        u32 next = 0;
        if (xo_fat_next_cluster(w->fs, w->cluster, &next) || !next) return 1;
        w->cluster = next;
        w->index = 0;
    }
    if (xo_fat_file_sector(w->fs, w->cluster, lba)) return 1;
    *lba += w->index++;
    --w->left;
    return 0;
}

static u32 fnv(u32 hash, const u8 *data, u32 bytes) {
    for (u32 i = 0; i < bytes; ++i) hash = (hash ^ data[i]) * 16777619u;
    return hash;
}

/* The next sectors that follow on the key, inside the file's current
 * cluster: up to `most` more. */
static u32 run_on(struct walk *w, u32 most) {
    u32 more = 0, lba = 0;
    while (more < most && w->left && w->index < w->fs->sectors_per_cluster && !walk_next(w, &lba)) ++more;
    return more;
}

u32 xo_backup_nand(struct xo_fat *fs, xo_backup_write_many write, u8 *work, xo_backup_progress progress,
                   struct xo_backup_report *report) {
    struct xo_fat_entry file;
    struct walk w;
    u8 first[512];
    if (!fs || !write || !work || !report) return XO_BACKUP_BAD_ARGUMENT;
    report->nand = XO_BACKUP_NOT_DONE;
    report->pages = report->page_errors = 0;
    u32 code = locate(fs, XO_BACKUP_NAND_FILE, XO_BACKUP_NAND_BYTES, &file, first);
    if (!code && !blank(first) && (first[0] != 0xffu || first[1] != 0x4fu)) code = XO_BACKUP_FOREIGN;
    wipe(first, sizeof(first));
    if (code) return report->nand = code;
    code = controller(report);                     /* Read only: which flash, may it interrupt. */
    if (code) return report->nand = code;
    u32 sectors = XO_BACKUP_BLOCK_PAGES * XO_BACKUP_PAGE_RAW / 512u, written = 2166136261u;
    w.fs = fs;
    w.cluster = file.cluster;
    w.index = 0;
    w.left = XO_BACKUP_NAND_BYTES / 512u;
    for (u32 page = 0; page < XO_BACKUP_NAND_PAGES && !code; page += XO_BACKUP_BLOCK_PAGES) {
        for (u32 p = 0; p < XO_BACKUP_BLOCK_PAGES && !code; ++p) {
            u32 read = page_read((page + p) * XO_BACKUP_PAGE, work + p * XO_BACKUP_PAGE_RAW, 1);
            if (read == 2u) code = XO_BACKUP_NAND_TIMEOUT;
            if (read == 1u) ++report->page_errors;
        }
        for (u32 s = 0; s < sectors && !code;) {     /* V1.5.3: by runs of the key's sectors. */
            u32 lba = 0;
            if (walk_next(&w, &lba)) {
                code = XO_BACKUP_IO_ERROR;
                break;
            }
            u32 run = 1u + run_on(&w, (sectors - s - 1u < XO_BACKUP_RUN - 1u) ? sectors - s - 1u : XO_BACKUP_RUN - 1u);
            if (write(lba, run, work + s * 512u)) code = XO_BACKUP_IO_ERROR;
            else written = fnv(written, work + s * 512u, run * 512u);
            s += run;
        }
        if (!code) report->pages = page + XO_BACKUP_BLOCK_PAGES;
        if (!code && progress && progress(report->pages, XO_BACKUP_NAND_PAGES)) code = XO_BACKUP_STOPPED;
    }
    xo_fat_forget(fs);
    if (!code) {                                    /* Read back whole, the same sum. */
        u32 again = 2166136261u;
        w.cluster = file.cluster;
        w.index = 0;
        w.left = XO_BACKUP_NAND_BYTES / 512u;
        for (u32 s = 0; s < XO_BACKUP_NAND_BYTES / 512u && !code;) {
            u32 lba = 0;
            if (walk_next(&w, &lba)) {
                code = XO_BACKUP_IO_ERROR;
                break;
            }
            u32 left = XO_BACKUP_NAND_BYTES / 512u - s - 1u;
            u32 run = 1u + run_on(&w, left < XO_BACKUP_RUN - 1u ? left : XO_BACKUP_RUN - 1u), bad = 0;
            if (fs->read_run) bad = fs->read_run(lba, run, work);
            else
                for (u32 k = 0; k < run && !bad; ++k) bad = fs->read(lba + k, work + k * 512u);
            if (bad) code = XO_BACKUP_IO_ERROR;
            else again = fnv(again, work, run * 512u);
            s += run;
        }
        if (!code && again != written) code = XO_BACKUP_VERIFY_FAILED;
    }
    xo_fat_forget(fs);
    wipe(work, XO_BACKUP_WORK_BYTES);
    return report->nand = code;
}
