#include "disk.h"
#include "usb.h"
#include "dvd.h"
#include "iso.h"
#include "hdd.h"
#include "fatx.h"
#include "fatx_write.h"

static struct xo_fat volume;
static u32 mounted_generation, mount_result;

struct xo_fat *xo_disk_volume(u32 *problem) {
    u32 generation = xo_usb_storage_generation();
    if (!generation) {
        mounted_generation = 0;
        volume.mounted = 0;
        if (problem) *problem = XO_DISK_NO_KEY;
        return 0;
    }
    if (generation != mounted_generation) {
        mount_result = xo_fat_mount(&volume, xo_usb_storage_read);
        if (!mount_result) xo_fat_fast(&volume, xo_usb_storage_read_many);
        mounted_generation = generation;
    }
    if (problem) *problem = mount_result;
    return mount_result ? 0 : &volume;
}

/* ---- the disc in the drive, and the internal hard disk ---- */

static struct xo_fat other;                 /* The disc or the hard disk, whichever is chosen. */
static struct xo_dvd_toc toc;
static u32 source, ready, tried, trouble, audio;

static u32 disc_sector(u32 sector, u8 *out) { return xo_dvd_read(sector, out); }
static u32 hard_sector(u32 sector, u8 *out) { return xo_hdd_read(sector, out); }

void xo_disk_select(u32 which) {
    source = which <= XO_DISK_HARD ? which : XO_DISK_KEY;
    ready = audio = 0;
    other.mounted = 0;
}

u32 xo_disk_source(void) { return source; }
u32 xo_disk_on_disc(void) { return source != XO_DISK_KEY; }
u32 xo_disk_audio(void) { return audio; }
const struct xo_dvd_toc *xo_disk_toc(void) { return audio ? &toc : 0; }
u32 xo_disk_disc_problem(void) { return trouble; }

u32 xo_disk_disc_tried(void) {
    u32 was = tried;
    tried = 0;
    return was;
}

/* An audio CD shown as a folder: one entry a track, named by its number.
 * `cluster` is the track number; the size is that of its sound. */
static u32 tracks(struct xo_fat *fs, u32 directory, u32 skip, struct xo_fat_entry *out, u32 max,
                  u32 *count, u32 *more) {
    (void)fs;
    if (directory) return XO_FAT_BAD_CHAIN;
    u32 seen = 0;
    for (u32 t = 0; t < toc.tracks; ++t) {
        if (toc.data[t]) continue;
        if (seen++ < skip) continue;
        if (*count >= max) {
            *more = 1;
            return XO_FAT_OK;
        }
        struct xo_fat_entry *entry = &out[(*count)++];
        static const char name[] = "Piste 00.cda";
        for (u32 i = 0; i < sizeof(name); ++i) entry->name[i] = name[i];
        entry->name[6] = (char)('0' + (t + 1u) / 10u);
        entry->name[7] = (char)('0' + (t + 1u) % 10u);
        entry->directory = 0;
        entry->size = (toc.start[t + 1u] - toc.start[t]) * XO_DVD_AUDIO_BYTES;
        entry->cluster = t + 1u;
        entry->attributes = 0x01;
    }
    return XO_FAT_OK;
}

static u32 no_file(struct xo_fat *fs, u32 first, u32 size, u32 offset, u8 *out, u32 bytes, u32 *done) {
    (void)fs; (void)first; (void)size; (void)offset; (void)out; (void)bytes; (void)done;
    return XO_FAT_READ_ERROR;               /* Sound is played, not read as a file. */
}

static u32 mount_disc(void) {
    u32 code = xo_dvd_probe();
    if (code) return code == XO_DVD_ABSENT ? XO_DISK_NO_DRIVE : XO_DISK_DRIVE_ERROR;
    u32 format = xo_iso_mount(&other, disc_sector);
    if (!format) return 0;
    u32 drive = xo_dvd_report()->outcome;
    if (drive == XO_DVD_NO_DISC || drive == XO_DVD_NOT_READY) return XO_DISK_NO_DISC;
    if (drive == XO_DVD_TIMEOUT) return XO_DISK_DRIVE_ERROR;
    /* "Illegal mode for this track": what the drive answers when asked for
     * data where there is none (observed on a Trinity with an audio CD). */
    u32 no_data = drive == XO_DVD_REFUSED && (xo_dvd_report()->sense >> 8) == 0x0564u;
    /* Not a data disc: an audio CD, if its list of tracks has sound. */
    if (!xo_dvd_toc(&toc)) {
        for (u32 t = 0; t < toc.tracks; ++t) {
            if (toc.data[t] || toc.start[t + 1u] <= toc.start[t]) continue;
            for (u32 i = 0; i < sizeof(other); ++i) ((u8 *)&other)[i] = 0;
            other.list = tracks;
            other.file = no_file;
            other.mounted = 1;
            audio = 1;
            return 0;
        }
    }
    if (xo_dvd_report()->outcome == XO_DVD_NO_DISC) return XO_DISK_NO_DISC;
    if (no_data) return 300u + XO_FAT_NO_PARTITION;
    return drive ? XO_DISK_DRIVE_ERROR : 300u + format;
}

static u32 mount_hard(void) {
    u32 code = xo_hdd_probe();
    if (code) return code == XO_HDD_ABSENT ? XO_DISK_NO_HARD : XO_DISK_HARD_ERROR;
    u32 sectors = xo_hdd_report()->sectors;
    if (sectors <= XO_FATX_DATA_SECTOR + 64u) return 300u + XO_FAT_NO_PARTITION;
    u32 format = xo_fatx_mount(&other, hard_sector, XO_FATX_DATA_SECTOR, sectors - XO_FATX_DATA_SECTOR);
    if (format == XO_FAT_READ_ERROR && xo_hdd_report()->outcome) return XO_DISK_HARD_ERROR;
    return format ? 300u + format : 0;
}

struct xo_fat *xo_disk_current(u32 *problem) {
    if (source == XO_DISK_KEY) return xo_disk_volume(problem);
    if (problem) *problem = 0;
    if (ready) return &other;
    tried = 1;
    audio = 0;
    trouble = source == XO_DISK_DISC ? mount_disc() : mount_hard();
    if (!trouble) {
        ready = 1;
        return &other;
    }
    other.mounted = 0;
    if (problem) *problem = trouble;
    return 0;
}

/* The folder XENONOS at the root of the hard disk's data partition (M88,
 * the user's decision: step 2 of the writing series, docs/DISQUE-DUR.md).
 * The one write the kernel makes to the hard disk, after a confirmation
 * on screen: the driver's gate is open only around this call, and every
 * sector goes through the writer's fence (kernel/fatx_write.c). */
static u32 hard_write(u32 sector, const u8 *data) { return xo_hdd_write(sector, data); }
/* M94: a whole cluster by one command, for the copy. */
static u32 hard_read_many(u32 sector, u32 count, u8 *out) { return xo_hdd_read_many(sector, count, out); }
static u32 hard_write_many(u32 sector, u32 count, const u8 *data) { return xo_hdd_write_many(sector, count, data); }

u32 xo_disk_make_home(u32 stamp, u32 *written) {
    u32 before = xo_hdd_written(), code = xo_hdd_probe();
    if (!code) {
        u32 sectors = xo_hdd_report()->sectors;
        code = sectors <= XO_FATX_DATA_SECTOR + 64u
               ? XO_FATXW_NO_PARTITION
               : xo_fatxw_open(hard_sector, hard_write, XO_FATX_DATA_SECTOR, sectors - XO_FATX_DATA_SECTOR);
        if (!code) {
            xo_hdd_write_gate(1);
            code = xo_fatxw_folder("XENONOS", stamp);
            xo_hdd_write_gate(0);
        }
    } else {
        code = XO_FATXW_READ_ERROR;
    }
    if (source == XO_DISK_HARD) ready = 0;     /* What is shown is read again. */
    if (written) *written = xo_hdd_written() - before;
    return code;
}

/* The file BONJOUR.TXT inside XENONOS (M89, step 3): written as the folder
 * was, then read back through the reader, as any file is read. */
#define NOTE_MOST 512u

/* No structure is copied: the kernel has no memcpy. */
static u32 find_entry(struct xo_fat *fs, u32 directory, const char *name, u32 *cluster, u32 *size, u32 *folder) {
    static struct xo_fat_entry seen[16];
    for (u32 skip = 0; skip < 4096u; skip += 16u) {
        u32 count = 0, more = 0;
        if (xo_fat_list(fs, directory, skip, seen, 16u, &count, &more)) return 0;
        for (u32 i = 0; i < count; ++i) {
            u32 k = 0;
            for (; name[k]; ++k) {
                u32 c = (u8)seen[i].name[k];
                if ((c >= 'a' && c <= 'z' ? c - 32u : c) != (u8)name[k]) break;
            }
            if (!name[k] && !seen[i].name[k]) {
                *cluster = seen[i].cluster;
                *size = seen[i].size;
                *folder = seen[i].directory;
                return 1;
            }
        }
        if (!more) return 0;
    }
    return 0;
}

static u32 read_back(const u8 *text, u32 size) {
    static u8 back[NOTE_MOST];
    u32 problem = 0, done = 0, home = 0, cluster = 0, length = 0, folder = 0;
    struct xo_fat *fs = source == XO_DISK_HARD ? xo_disk_current(&problem) : 0;
    if (!fs || !find_entry(fs, 0, "XENONOS", &home, &length, &folder) || !folder) return 0;
    if (!find_entry(fs, home, "BONJOUR.TXT", &cluster, &length, &folder) || folder || length != size) return 0;
    if (xo_fat_read(fs, cluster, length, 0, back, size, &done) || done != size) return 0;
    for (u32 i = 0; i < size; ++i)
        if (back[i] != text[i]) return 0;
    return 1;
}

u32 xo_disk_make_note(u32 stamp, const u8 *text, u32 size, u32 *written, u32 *same) {
    u32 before = xo_hdd_written(), code = xo_hdd_probe();
    if (same) *same = 0;
    if (!text || size > NOTE_MOST) {
        code = XO_FATXW_TOO_LARGE;
    } else if (!code) {
        u32 sectors = xo_hdd_report()->sectors;
        code = sectors <= XO_FATX_DATA_SECTOR + 64u
               ? XO_FATXW_NO_PARTITION
               : xo_fatxw_open(hard_sector, hard_write, XO_FATX_DATA_SECTOR, sectors - XO_FATX_DATA_SECTOR);
        if (!code) {
            xo_hdd_write_gate(1);
            code = xo_fatxw_file("XENONOS/BONJOUR.TXT", text, size, stamp);
            xo_hdd_write_gate(0);
        }
    } else {
        code = XO_FATXW_READ_ERROR;
    }
    if (source == XO_DISK_HARD) ready = 0;     /* What is shown is read again. */
    if (written) *written = xo_hdd_written() - before;
    if (!code && same) *same = read_back(text, size);
    return code;
}

/* The four folders inside XENONOS (M90, step 4a), those not there yet:
 * one already there, in any case, is left as it is. */
u32 xo_disk_make_folders(u32 stamp, u32 *written, u32 *made, u32 *already) {
    static const char *const paths[] = {"XENONOS/IMAGES", "XENONOS/MUSIQUE", "XENONOS/VIDEOS", "XENONOS/TEXTES"};
    u32 before = xo_hdd_written(), code = xo_hdd_probe(), count = 0, there = 0;
    if (!code) {
        u32 sectors = xo_hdd_report()->sectors;
        code = sectors <= XO_FATX_DATA_SECTOR + 64u
               ? XO_FATXW_NO_PARTITION
               : xo_fatxw_open(hard_sector, hard_write, XO_FATX_DATA_SECTOR, sectors - XO_FATX_DATA_SECTOR);
        if (!code) {
            xo_hdd_write_gate(1);
            for (u32 i = 0; i < 4u && !code; ++i) {
                u32 one = xo_fatxw_folder(paths[i], stamp);
                if (one == XO_FATXW_OK) ++count;
                else if (one == XO_FATXW_EXISTS) ++there;
                else code = one;
            }
            xo_hdd_write_gate(0);
        }
    } else {
        code = XO_FATXW_READ_ERROR;
    }
    if (source == XO_DISK_HARD) ready = 0;     /* What is shown is read again. */
    if (written) *written = xo_hdd_written() - before;
    if (made) *made = count;
    if (already) *already = there;
    return code;
}

/* Copying a file of the USB key into XENONOS (M92, step 4b): the folder by
 * the kind of file, a name the hard disk takes, then the file by pieces,
 * through the driver's gate and the writer's fence (kernel/fatx_write.c).
 * Stopped (`tick` says so) or failed, every cluster taken is given back. */
#define COPY_PIECE 65536u

static u32 upper(u32 c) { return c >= 'a' && c <= 'z' ? c - 32u : c; }

static u32 ends_with(const char *name, const char *tail) {
    u32 n = 0, t = 0;
    while (name[n]) ++n;
    while (tail[t]) ++t;
    if (t > n) return 0;
    for (u32 i = 0; i < t; ++i)
        if (upper((u8)name[n - t + i]) != (u8)tail[i]) return 0;
    return 1;
}

const char *xo_disk_copy_folder(const char *name) {
    /* Since M95, many more kinds (the user's wish): a file only goes in the
     * folder of its kind, whether XenonOS can open it or not. */
    static const char *const images[] = {".BMP", ".PNG", ".JPG", ".JPEG", ".JFIF", ".GIF", ".TIF", ".TIFF", ".WEBP",
        ".HEIC", ".HEIF", ".AVIF", ".ICO", ".TGA", ".PSD", ".SVG", ".RAW", ".DNG", ".CR2", ".CR3", ".NEF", ".ARW",
        ".ORF", ".RW2", ".PCX", ".PPM", ".PGM", ".XCF", 0};
    static const char *const sounds[] = {".WAV", ".MP3", ".WMA", ".OGG", ".OGA", ".FLAC", ".M4A", ".M4B", ".AAC",
        ".OPUS", ".AIFF", ".AIF", ".ALAC", ".APE", ".WV", ".MKA", ".MID", ".MIDI", ".AC3", ".DTS", ".AMR", ".AU",
        ".MP2", ".MPC", ".XM", ".MOD", ".S3M", ".IT", ".VGM", ".SPC", ".NSF", 0};
    static const char *const videos[] = {".MP4", ".M4V", ".AVI", ".MKV", ".WEBM", ".WMV", ".MOV", ".QT", ".MPG",
        ".MPEG", ".M2V", ".VOB", ".TS", ".M2TS", ".MTS", ".FLV", ".F4V", ".3GP", ".3G2", ".OGV", ".DIVX", ".XVID",
        ".ASF", ".RM", ".RMVB", ".DV", 0};
    static const char *const texts[] = {".TXT", ".LOG", ".INI", ".CFG", ".CONF", ".CSV", ".TSV", ".MD", ".NFO",
        ".DIZ", ".JSON", ".XML", ".YAML", ".YML", ".HTML", ".HTM", ".RTF", ".PDF", ".DOC", ".DOCX", ".ODT", ".SRT",
        ".SUB", ".ASS", ".SSA", ".VTT", ".TEX", ".EPUB", 0};
    static const char *const *const kinds[] = {images, sounds, videos, texts};
    static const char *const folders[] = {"IMAGES", "MUSIQUE", "VIDEOS", "TEXTES"};
    for (u32 k = 0; k < 4u; ++k)
        for (u32 i = 0; kinds[k][i]; ++i)
            if (ends_with(name, kinds[k][i])) return folders[k];
    return "";
}

/* A save of the key (WIFI.SAV holds the Wi-Fi's key) is never copied. */
u32 xo_disk_copy_allowed(const char *name) { return name && name[0] && !ends_with(name, ".SAV"); }

void xo_disk_copy_name(const char *name, char *out) {
    u32 n = 0, dot = 0, dotted = 0, k = 0;
    while (name[n] && n < XO_FAT_NAME_BYTES) ++n;
    for (u32 i = 0; i < n; ++i)
        if (name[i] == '.') {
            dot = i;
            dotted = 1;
        }
    u32 tail = dotted && dot && n - dot <= 10u ? n - dot : 0;          /* The extension, its dot first. */
    u32 head = n - tail < XO_DISK_COPY_NAME - 1u - tail ? n - tail : XO_DISK_COPY_NAME - 1u - tail;
    for (u32 i = 0; i < head; ++i) out[k++] = name[i];
    for (u32 i = 0; i < tail; ++i) out[k++] = name[dot + i];
    for (u32 i = 0; i < k; ++i) {
        u32 c = (u8)out[i];
        u32 fine = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
                   || c == ' ' || c == '-' || c == '_' || c == '.' || c == '(' || c == ')';
        if (!fine) out[i] = '_';                /* The key's reader shows every other sign as '?'. */
    }
    if (!k) {
        static const char nameless[] = "FICHIER";
        for (; nameless[k]; ++k) out[k] = nameless[k];
    }
    if (out[0] == ' ' || out[0] == '.') out[0] = '_';
    if (out[k - 1u] == ' ' || out[k - 1u] == '.') out[k - 1u] = '_';
    out[k] = 0;
}

u32 xo_disk_copy(const struct xo_fat_entry *file, const char *path, u32 stamp, xo_disk_tick tick,
                 u32 *written, u32 *stopped) {
    static u8 piece[COPY_PIECE];
    u32 problem = 0, before = xo_hdd_written(), done = 0, stop = 0, code;
    struct xo_fat *key = source == XO_DISK_KEY ? xo_disk_volume(&problem) : 0;
    if (written) *written = 0;
    if (stopped) *stopped = 0;
    if (!key || !file || !path || file->directory || !xo_disk_copy_allowed(file->name)) return XO_DISK_COPY_REFUSED;
    if (xo_hdd_probe()) return XO_FATXW_READ_ERROR;
    u32 sectors = xo_hdd_report()->sectors;
    code = sectors <= XO_FATX_DATA_SECTOR + 64u
           ? XO_FATXW_NO_PARTITION
           : xo_fatxw_open(hard_sector, hard_write, XO_FATX_DATA_SECTOR, sectors - XO_FATX_DATA_SECTOR);
    if (!code) {
        xo_fatxw_bulk(hard_read_many, hard_write_many);
        xo_hdd_write_gate(1);
        code = xo_fatxw_begin(path, stamp);
        u32 cluster = xo_fatxw_cluster_bytes();
        u32 size = cluster && cluster <= COPY_PIECE ? COPY_PIECE / cluster * cluster : 0;
        if (!code && !size) code = XO_FATXW_TOO_LARGE;
        while (!code && !stop && done < file->size) {
            u32 want = file->size - done < size ? file->size - done : size, got = 0;
            if (xo_fat_read(key, file->cluster, file->size, done, piece, want, &got) || got != want) {
                code = XO_DISK_COPY_KEY_ERROR;
            } else if ((code = xo_fatxw_append(piece, want)) == XO_FATXW_OK) {
                done += want;
                if (tick && tick(done, file->size)) stop = 1;
            }
        }
        if (!code && !stop) code = xo_fatxw_end();
        if (code || stop) {                     /* Everything taken given back. */
            u32 back = xo_fatxw_abandon();
            if (!code) code = back;
        }
        xo_hdd_write_gate(0);
    }
    if (written) *written = xo_hdd_written() - before;
    if (stopped) *stopped = stop;
    return code;
}

/* ---- Deleting and moving inside XENONOS (M97, step 5's second part):
 * the writer's own (M96), after the confirmation on screen; the gate is
 * open only around the call. */
static u32 hard_writer(void) {
    if (xo_hdd_probe()) return XO_FATXW_READ_ERROR;
    u32 sectors = xo_hdd_report()->sectors;
    return sectors <= XO_FATX_DATA_SECTOR + 64u
           ? XO_FATXW_NO_PARTITION
           : xo_fatxw_open(hard_sector, hard_write, XO_FATX_DATA_SECTOR, sectors - XO_FATX_DATA_SECTOR);
}

u32 xo_disk_delete(const char *path, u32 *written) {
    u32 before = xo_hdd_written(), code = path ? hard_writer() : XO_FATXW_BAD_NAME;
    if (!code) {
        xo_hdd_write_gate(1);
        code = xo_fatxw_delete(path);
        xo_hdd_write_gate(0);
    }
    if (source == XO_DISK_HARD) ready = 0;     /* What is shown is read again. */
    if (written) *written = xo_hdd_written() - before;
    return code;
}

u32 xo_disk_move(const char *path, const char *folder, u32 *written) {
    u32 before = xo_hdd_written(), code = path && folder ? hard_writer() : XO_FATXW_BAD_NAME;
    if (!code) {
        xo_hdd_write_gate(1);
        code = xo_fatxw_move(path, folder);
        xo_hdd_write_gate(0);
    }
    if (source == XO_DISK_HARD) ready = 0;     /* What is shown is read again. */
    if (written) *written = xo_hdd_written() - before;
    return code;
}

/* No structure is copied: the kernel has no memcpy. */
static void folder_entry(struct xo_fat_entry *out, const char *name, u32 cluster) {
    u32 k = 0;
    for (; name[k] && k + 1u < XO_FAT_NAME_BYTES; ++k) out->name[k] = name[k];
    out->name[k] = 0;
    out->directory = 1;
    out->size = out->attributes = 0;
    out->cluster = cluster;
}

u32 xo_disk_home_folders(struct xo_fat_entry *out, u32 most) {
    static struct xo_fat_entry seen[16];
    u32 problem = 0, home = 0, size = 0, folder = 0, count = 0;
    struct xo_fat *fs = 0;
    if (source == XO_DISK_HARD) fs = xo_disk_current(&problem);
    else if (source == XO_DISK_KEY && !mount_hard()) fs = &other;  /* Aside: `ready` stays 0, the key is shown. */
    if (!fs || !out || !most || !find_entry(fs, 0, "XENONOS", &home, &size, &folder) || !folder) return 0;
    folder_entry(&out[count++], "XENONOS", home);
    for (u32 skip = 0; skip < 4096u && count < most; skip += 16u) {
        u32 listed = 0, more = 0;
        if (xo_fat_list(fs, home, skip, seen, 16u, &listed, &more)) break;
        for (u32 i = 0; i < listed && count < most; ++i)
            if (seen[i].directory) folder_entry(&out[count++], seen[i].name, seen[i].cluster);
        if (!more) break;
    }
    return count;
}

u32 xo_disk_write(u32 lba, const u8 *data) {
    u32 problem = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    if (!fs || !data) return 1;
    u32 sectors = fs->cluster_count * fs->sectors_per_cluster;
    if (lba < fs->data_lba || lba - fs->data_lba >= sectors) return 1;
    return xo_usb_storage_write(lba, data);
}
