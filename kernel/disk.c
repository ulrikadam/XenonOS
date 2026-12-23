#include "disk.h"
#include "usb.h"
#include "dvd.h"
#include "iso.h"
#include "udf.h"
#include "hfs.h"
#include "hdd.h"
#include "fatx.h"
#include "fatx_write.h"
#include "fat_write.h"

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
static struct xo_fat aside;                 /* M105: the hard disk's folders while the disc is shown. */
static struct xo_dvd_toc toc;
static u32 source, ready, tried, trouble, audio;
/* M100: the disc changed under the volume (`renew`); the drive's count of
 * "disc changed" when the volume was mounted; a mount under way; the tray. */
static u32 renew, seen_changes, mounting, tray_moved, tray_at;
/* V1.7.0: 0 the disc was not tried as UDF, 1 it is read as UDF, 2 it was tried and not read. */
static u32 udf_state;
/* V1.13.0: the same for a Mac's disc (HFS, HFS Plus; kernel/hfs.c). */
static u32 hfs_state;
/* V1.8.0: what a disc neither ISO 9660 nor UDF is (XO_DISK_KIND_*), the
 * first bytes of its sector 16; the tray as the system controller last
 * said it (0: not said since the last order), and the last order. */
static u32 disc_kind;
static u8 disc_sample[8];
static void identify(void);

/* A read of a mounted disc during which the drive said the disc changed:
 * refused, and the volume is to be read again from its root (M100). */
static u32 changed_under(void) {
    if (mounting || xo_dvd_changes() == seen_changes) return 0;
    renew = 1;
    return 1;
}

/* Whether the read went well or not: a sector the new disc has not is refused. */
static u32 disc_sector(u32 sector, u8 *out) {
    u32 code = xo_dvd_read(sector, out);
    return changed_under() | code;
}

static u32 disc_run(u32 sector, u32 count, u8 *out) {
    u32 code = xo_dvd_read_many(sector, count, out);
    return changed_under() | code;
}
static u32 hard_sector(u32 sector, u8 *out) { return xo_hdd_read(sector, out); }
static u32 hard_read_many(u32 sector, u32 count, u8 *out);     /* V1.23.5: a file's sectors by runs too. */

static xo_disk_nas_volume nas_get;             /* V1.36.0. */
static u32 (*nas_why)(void);
void xo_disk_set_nas(xo_disk_nas_volume get, u32 (*why)(void)) {
    nas_get = get;
    nas_why = why;
}
u32 xo_disk_nas_why(void) { return nas_why ? nas_why() : 0u; }

void xo_disk_select(u32 which) {
    source = which <= XO_DISK_NAS ? which : XO_DISK_KEY;
    ready = audio = renew = tray_moved = 0;
    other.mounted = 0;
}

u32 xo_disk_changed(void) { return source == XO_DISK_DISC && ready && renew; }

void xo_disk_renew(void) {
    if (source == XO_DISK_DISC && renew) {
        ready = audio = 0;
        other.mounted = 0;
    }
    renew = 0;
}

void xo_disk_tray(u32 now_ms) {
    tray_moved = 1;
    tray_at = now_ms;
    if (source == XO_DISK_DISC) renew = 1;      /* Whatever was mounted may be gone. */
}

u32 xo_disk_tray_state(u32 now_ms) {
    return !tray_moved ? 0u : now_ms - tray_at < XO_DISK_TRAY_QUIET ? 1u : 2u;
}

void xo_disk_tray_done(void) { tray_moved = 0; }

u32 xo_disk_source(void) { return source; }
u32 xo_disk_on_disc(void) { return source != XO_DISK_KEY; }
u32 xo_disk_audio(void) { return audio; }
const struct xo_dvd_toc *xo_disk_toc(void) { return audio ? &toc : 0; }
u32 xo_disk_disc_problem(void) { return trouble; }
u32 xo_disk_udf(void) { return source == XO_DISK_DISC ? udf_state : 0u; }
u32 xo_disk_hfs(void) { return source == XO_DISK_DISC ? hfs_state : 0u; }
u32 xo_disk_disc_kind(void) { return source == XO_DISK_DISC ? disc_kind : 0u; }
const u8 *xo_disk_disc_sample(void) { return disc_sample; }

u32 xo_disk_disc_tried(void) {
    u32 was = tried;
    tried = 0;
    return was;
}

/* V1.80.0: the tracks' titles, given by kernel/main.c once MusicBrainz said them; none for another disc. */
#define TRACK_NAME_BYTES 48u
static char track_name[XO_DVD_TRACKS][TRACK_NAME_BYTES];

void xo_disk_track_names(const char *names, u32 stride, u32 count) {
    for (u32 t = 0; t < XO_DVD_TRACKS; ++t) {
        u32 n = 0;
        for (; names && t < count && n + 1u < TRACK_NAME_BYTES && n < stride && names[t * stride + n]; ++n) {
            u8 c = (u8)names[t * stride + n];
            track_name[t][n] = (char)(c < 0x20u || c == 0x7fu ? ' ' : c);
        }
        track_name[t][n] = 0;
    }
}

/* V1.82.0: the album's name, given with the titles. */
static char album_name[TRACK_NAME_BYTES];

void xo_disk_album(const char *album) {
    u32 n = 0;
    for (; album && n + 1u < TRACK_NAME_BYTES && album[n]; ++n) {
        u8 c = (u8)album[n];
        album_name[n] = (char)(c < 0x20u || c == 0x7fu ? ' ' : c);
    }
    album_name[n] = 0;
}

/* Latin-1's letters with an accent, from 0xC0, as letters without (two for Æ, ß, æ). */
static const char *const plain_letters[64] = {
    "A", "A", "A", "A", "A", "A", "AE", "C", "E", "E", "E", "E", "I", "I", "I", "I",
    "D", "N", "O", "O", "O", "O", "O", "x", "O", "U", "U", "U", "U", "Y", "T", "ss",
    "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
    "d", "n", "o", "o", "o", "o", "o", "-", "o", "u", "u", "u", "u", "y", "t", "y"};

void xo_disk_title_name(const char *title, char *out, u32 room) {
    u32 k = 0;
    if (!out || !room) return;
    for (u32 i = 0; title && title[i] && k + 1u < room; ++i) {
        u32 c = (u8)title[i];
        char one[2] = {(char)c, 0};
        const char *as = one;
        if (c >= 0xc0u) as = plain_letters[c - 0xc0u];
        else if (c == '\'' || c == '`' || c == 0xb4u) continue;           /* "Don't": "Dont". */
        else if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'
                   || c == '_' || c == '(' || c == ')'))
            as = " ";                           /* What neither disk takes ('.' too: the extension stays one). */
        for (u32 j = 0; as[j] && k + 1u < room; ++j) {
            if (as[j] == ' ' && (!k || out[k - 1u] == ' ')) continue;     /* No space first, none twice. */
            out[k++] = as[j];
        }
    }
    while (k && out[k - 1u] == ' ') --k;
    out[k] = 0;
}

const char *xo_disk_album_folder(void) {
    static char folder[XO_DISK_COPY_NAME];
    xo_disk_title_name(album_name, folder, sizeof(folder));
    return folder;
}

static xo_disk_head_maker copy_heads;
void xo_disk_copy_heads(xo_disk_head_maker make) { copy_heads = make; }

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
        if (track_name[t][0]) {                 /* V1.80.0: "01 Its title.cda". */
            u32 n = 0;
            entry->name[n++] = (char)('0' + (t + 1u) / 10u);
            entry->name[n++] = (char)('0' + (t + 1u) % 10u);
            entry->name[n++] = ' ';
            for (u32 k = 0; track_name[t][k] && n + 5u < sizeof(entry->name); ++k) entry->name[n++] = track_name[t][k];
            entry->name[n++] = '.';
            entry->name[n++] = 'c';
            entry->name[n++] = 'd';
            entry->name[n++] = 'a';
            entry->name[n] = 0;
        }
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
    if (code == XO_DVD_STOPPED) return XO_DISK_DISC_STOPPED;
    if (code) return code == XO_DVD_ABSENT ? XO_DISK_NO_DRIVE : XO_DISK_DRIVE_ERROR;
    udf_state = hfs_state = disc_kind = 0;
    for (u32 i = 0; i < sizeof(disc_sample); ++i) disc_sample[i] = 0;
    mounting = 1;                               /* "Changed" is expected here: a disc just closed in. */
    u32 format = xo_iso_mount(&other, disc_sector);
    mounting = 0;
    seen_changes = xo_dvd_changes();
    if (!format) {
        xo_iso_fast(disc_run);                  /* Files by runs of sectors (M98). */
        return 0;
    }
    /* V1.7.0: no ISO 9660 volume, yet its sectors were read: a UDF disc
     * (kernel/udf.c)? The same READ only. Its last sector and the start of
     * its last session come from the list of tracks, when the drive gives
     * one. A disc both ISO 9660 and UDF stays read as ISO 9660, as before. */
    if (format == XO_FAT_NO_PARTITION && xo_dvd_report()->outcome == XO_DVD_OK) {
        u32 last = 0, session = 0;
        if (!xo_dvd_toc(&toc) && toc.tracks && toc.start[toc.tracks]) {
            last = toc.start[toc.tracks] - 1u;
            session = toc.start[toc.tracks - 1u];
        }
        mounting = 1;
        u32 udf = xo_udf_mount(&other, disc_sector, last, session);
        mounting = 0;
        seen_changes = xo_dvd_changes();
        if (!udf) {
            xo_udf_fast(disc_run);
            udf_state = 1;
            return 0;
        }
        u32 now = xo_dvd_report()->outcome;
        if (now == XO_DVD_STOPPED) return XO_DISK_DISC_STOPPED;
        if (now == XO_DVD_NO_DISC || now == XO_DVD_NOT_READY) return XO_DISK_NO_DISC;
        if (udf != XO_FAT_NO_PARTITION) {
            udf_state = 2;
            return 300u + udf;                  /* A UDF disc not read: 301, or 304. */
        }
        /* V1.13.0 (the user's request): neither ISO 9660 nor UDF, a Mac's
         * disc (kernel/hfs.c)? The same READ only, from sector 0. */
        mounting = 1;
        u32 hfs = xo_hfs_mount(&other, disc_sector, last);
        mounting = 0;
        seen_changes = xo_dvd_changes();
        if (!hfs) {
            xo_hfs_fast(disc_run);
            hfs_state = 1;
            return 0;
        }
        now = xo_dvd_report()->outcome;
        if (now == XO_DVD_STOPPED) return XO_DISK_DISC_STOPPED;
        if (now == XO_DVD_NO_DISC || now == XO_DVD_NOT_READY) return XO_DISK_NO_DISC;
        if (hfs != XO_FAT_NO_PARTITION) {
            hfs_state = 2;
            disc_kind = XO_DISK_KIND_MAC;
            return 400u + hfs;                  /* A Mac's disc not read: 401, 404 or 405. */
        }
        identify();                             /* V1.8.0: what it is, for the screen and the journal. */
    }
    u32 drive = xo_dvd_report()->outcome;
    if (drive == XO_DVD_STOPPED) return XO_DISK_DISC_STOPPED;  /* B (M100). */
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
            xo_disk_track_names(0, 0, 0);       /* V1.80.0: another disc, perhaps: no titles until said again. */
            xo_disk_album(0);
            return 0;
        }
    }
    seen_changes = xo_dvd_changes();
    if (xo_dvd_report()->outcome == XO_DVD_STOPPED) return XO_DISK_DISC_STOPPED;
    if (xo_dvd_report()->outcome == XO_DVD_NO_DISC) return XO_DISK_NO_DISC;
    if (no_data) return 300u + XO_FAT_NO_PARTITION;
    return drive ? XO_DISK_DRIVE_ERROR : 300u + format;
}

static u32 mount_hard_in(struct xo_fat *fs) {
    u32 code = xo_hdd_probe();
    if (code) return code == XO_HDD_ABSENT ? XO_DISK_NO_HARD : XO_DISK_HARD_ERROR;
    u32 sectors = xo_hdd_report()->sectors;
    if (sectors <= XO_FATX_DATA_SECTOR + 64u) return 300u + XO_FAT_NO_PARTITION;
    u32 format = xo_fatx_mount(fs, hard_sector, XO_FATX_DATA_SECTOR, sectors - XO_FATX_DATA_SECTOR);
    if (!format) xo_fatx_runs(hard_read_many);      /* V1.23.5: READ SECTORS EXT, 32 sectors at most (M94). */
    if (format == XO_FAT_READ_ERROR && xo_hdd_report()->outcome) return XO_DISK_HARD_ERROR;
    return format ? 300u + format : 0;
}

static u32 mount_hard(void) { return mount_hard_in(&other); }

/* V1.17.1 (seen on the console with V1.17.0: the player's music stopped
 * when the browser went back to the hard disk, which mounted it again).
 * The document of a program on the hard disk is read through a mount of
 * its own: `aside` (M105's, for the copies' folders, which are never
 * offered with a program open), mounted once, again after
 * xo_disk_hard_forget or if something else left it unmounted. While a
 * program is open nothing is written to the hard disk: what the document
 * reads stays as it was. */
static u32 aside_document;

struct xo_fat *xo_disk_hard_document(u32 *problem) {
    if (problem) *problem = 0;
    if (!aside_document || !aside.mounted) {
        u32 code = mount_hard_in(&aside);
        if (code) {
            aside.mounted = 0;
            aside_document = 0;
            if (problem) *problem = code;
            return 0;
        }
        aside_document = 1;
    }
    return &aside;
}

void xo_disk_hard_forget(void) { aside_document = 0; }

static u32 mounts;
u32 xo_disk_mounts(void) { return mounts; }

struct xo_fat *xo_disk_current(u32 *problem) {
    if (source == XO_DISK_KEY) return xo_disk_volume(problem);
    if (source == XO_DISK_NAS) {                /* V1.36.0: kernel/main.c's, signed in when needed. */
        if (problem) *problem = XO_DISK_NO_NAS;
        return nas_get ? nas_get(problem) : 0;
    }
    if (problem) *problem = 0;
    if (xo_disk_changed()) {                    /* Only the browser reads it again (M100). */
        if (problem) *problem = XO_DISK_DISC_CHANGED;
        return 0;
    }
    if (ready) return &other;
    tried = 1;
    audio = 0;
    renew = 0;          /* M106: read from its root now; a tray moved while nothing was mounted is no change. */
    trouble = source == XO_DISK_DISC ? mount_disc() : mount_hard();
    mounts++;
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
/* V1.23.5: whatever is written, the reader keeps nothing of the last file it read. */
static u32 hard_writes;                         /* V1.47.0: counted (xo_disk_hard_writes). */
static u32 hard_write(u32 sector, const u8 *data) {
    xo_fatx_forget();
    ++hard_writes;
    return xo_hdd_write(sector, data);
}
/* M94: a whole cluster by one command, for the copy. */
static u32 hard_read_many(u32 sector, u32 count, u8 *out) { return xo_hdd_read_many(sector, count, out); }
static u32 hard_write_many(u32 sector, u32 count, const u8 *data) {
    xo_fatx_forget();
    ++hard_writes;
    return xo_hdd_write_many(sector, count, data);
}

u32 xo_disk_hard_writes(void) { return hard_writes; }

/* V1.31.0: the key's writer (kernel/fat_write.c) and its own doors: whatever is written, the key's reader keeps
 * nothing of what it read (its sectors, its place in a chain, a listing under way); the sectors written are
 * counted for the screen. */
static u32 key_written, key_counts[3];        /* V1.31.1: WRITE (10) commands, by runs of them, commits. */
u32 xo_disk_key_writes(void) { return key_written; }

static u32 key_write(u32 lba, const u8 *data) {
    xo_fat_forget(&volume);
    u32 code = xo_usb_storage_write(lba, data);
    if (!code) key_written++;
    key_counts[0]++;
    key_counts[2]++;                            /* Its own SYNCHRONIZE CACHE. */
    return code;
}
/* V1.31.1: the runs stay in the key's cache until key_commit (the writer's flush). */
static u32 key_write_many(u32 lba, u32 count, const u8 *data) {
    xo_fat_forget(&volume);
    u32 code = xo_usb_storage_write_cached(lba, count, data);
    if (!code) key_written += count;
    key_counts[0]++;
    key_counts[1]++;
    return code;
}
static u32 key_commit(void) {
    key_counts[2]++;
    return xo_usb_storage_commit();
}

void xo_disk_key_counts(u32 *out) {
    for (u32 i = 0; i < 3u; ++i) out[i] = key_counts[i];
}
static u32 key_writer(void) {
    u32 problem = 0;
    if (!xo_disk_volume(&problem)) return XO_FATXW_NO_PARTITION;
    u32 code = xo_fatw_open(xo_usb_storage_read, key_write, xo_usb_storage_blocks());
    if (!code) xo_fatw_bulk(xo_usb_storage_read_many, key_write_many, key_commit);
    return code;
}

u32 xo_disk_key_ready(void) {
    u32 problem = 0;
    return xo_disk_volume(&problem) != 0;
}

u32 xo_disk_key_changeable(const char *path) { return path && path[0] && !xo_fatw_protected(path); }

static u32 join_path(char *out, u32 room, const char *a, const char *b, const char *c) {
    u32 n = 0;
    const char *parts[3] = {a, b, c};
    for (u32 p = 0; p < 3u; ++p)
        for (u32 i = 0; parts[p] && parts[p][i]; ++i) {
            if (n + 1u >= room) return 0;
            out[n++] = parts[p][i];
        }
    out[n] = 0;
    return n;
}

u32 xo_disk_key_replace(const char *folder, const char *name, u8 *data, u32 bytes, u32 stamp, u32 *written) {
    char path[XO_FATW_PATH], fresh[XO_FATW_PATH], fresh_name[XO_FATW_NAME];
    u32 before = key_written, code = XO_FATXW_BAD_NAME;
    if (folder && name && (data || !bytes) && join_path(path, sizeof(path), folder, "/", name)
        && join_path(fresh_name, sizeof(fresh_name), name, ".new", 0) && join_path(fresh, sizeof(fresh), folder, "/", fresh_name))
        code = xo_fatw_protected(path) || xo_fatw_protected(folder) ? XO_FATXW_PROTECTED : key_writer();   /* Before anything. */
    if (!code && (code = xo_fatw_folder(folder, stamp)) == XO_FATXW_EXISTS) code = XO_FATXW_OK;
    if (!code) code = xo_fatw_replace(path, fresh, name, data, bytes, stamp);      /* V1.42.0: the writer's own. */
    xo_fat_forget(&volume);
    if (written) *written = key_written - before;
    return code;
}

/* V1.87.0 (the user's "mettre à jour XenonOS via internet"): a signed update's kernel (kernel/update.c has checked
 * it): the kernel there kept as NOYAU-ANCIEN.ELF (`old`, its bytes), then the new one written as NOYAU.ELF.new and
 * put in its place; NOYAU.ELF is writable for that alone. */
u32 xo_disk_key_new_kernel(u8 *old, u32 old_bytes, u8 *data, u32 bytes, u32 stamp, u32 *written) {
    u32 before = key_written, code = key_writer();
    if (!code && old && old_bytes) code = xo_fatw_replace("NOYAU-ANCIEN.ELF", "NOYAU-ANCIEN.ELF.new", "NOYAU-ANCIEN.ELF", old, old_bytes, stamp);
    if (!code) {
        xo_fatw_kernel_open(1);
        code = xo_fatw_replace("NOYAU.ELF", "NOYAU.ELF.new", "NOYAU.ELF", data, bytes, stamp);
        xo_fatw_kernel_open(0);
    }
    xo_fat_forget(&volume);
    if (written) *written = key_written - before;
    return code;
}

/* V1.87.0: a folder of the key made when it is not there (its parent must be): XO_FATXW_OK when it is there after. */
u32 xo_disk_key_folder(const char *path, u32 stamp) {
    u32 code = path && !xo_fatw_protected(path) ? key_writer() : XO_FATXW_PROTECTED;
    if (!code && (code = xo_fatw_folder(path, stamp)) == XO_FATXW_EXISTS) code = XO_FATXW_OK;
    xo_fat_forget(&volume);
    return code;
}

/* One command on the key: 0 delete, 1 move, 2 rename, 3 a new folder. */
static u32 key_change(u32 what, const char *path, const char *other_name, u32 stamp, u32 *written) {
    u32 before = key_written, code = path ? key_writer() : XO_FATXW_BAD_NAME;
    if (!code)
        code = what == 0u ? xo_fatw_delete(path) : what == 1u ? xo_fatw_move(path, other_name)
             : what == 2u ? xo_fatw_rename(path, other_name) : xo_fatw_folder(path, stamp);
    xo_fat_forget(&volume);
    if (written) *written = key_written - before;
    return code;
}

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
/* Shared by the copy and the measure of the disc (M98), which never run
 * together: each is called from thread 0 and runs to its end. */
static u8 piece[COPY_PIECE];

static u32 upper(u32 c) { return c >= 'a' && c <= 'z' ? c - 32u : c; }

/* V1.8.0 (the user's request): a disc neither ISO 9660 nor UDF, named for
 * the screen and the journal; never read further. An Xbox game, original
 * (XDVDFS: "MICROSOFT*XBOX*MEDIA" at sector 32), a Mac's disc (HFS: "BD",
 * "H+" or "HX" 1024 bytes in; an Apple map: "ER" at sector 0), else
 * something else, whose sector 16's first bytes are kept. READ only, three
 * sectors at most, into the copy's piece (no copy runs during a mount). */
static void identify(void) {
    static const char xbox[] = "MICROSOFT*XBOX*MEDIA";
    u32 same = !xo_dvd_read(32, piece);
    for (u32 i = 0; same && xbox[i]; ++i) same = piece[i] == (u8)xbox[i];
    if (same) {
        disc_kind = XO_DISK_KIND_XBOX;
        return;
    }
    if (!xo_dvd_read(0, piece) && ((piece[1024] == 'B' && piece[1025] == 'D') || (piece[1024] == 'H' && (piece[1025] == '+'
        || piece[1025] == 'X')) || (piece[0] == 'E' && piece[1] == 'R'))) {
        disc_kind = XO_DISK_KIND_MAC;
        return;
    }
    disc_kind = XO_DISK_KIND_OTHER;
    if (!xo_dvd_read(16, piece))
        for (u32 i = 0; i < sizeof(disc_sample); ++i) disc_sample[i] = piece[i];
}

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
    /* V1.31.0: onto the key (from the hard disk), the key's own folders when they are at its root. */
    static const char *const key_folders[] = {"PICTURES", "AUDIO", "VIDEO", ""};
    for (u32 k = 0; k < 4u; ++k)
        for (u32 i = 0; kinds[k][i]; ++i)
            if (ends_with(name, kinds[k][i])) {
                u32 problem = 0, cluster = 0, size = 0, folder = 0;
                struct xo_fat *fs = source == XO_DISK_HARD ? xo_disk_volume(&problem) : 0;
                if (source != XO_DISK_HARD) return folders[k];
                return key_folders[k][0] && fs && find_entry(fs, 0, key_folders[k], &cluster, &size, &folder) && folder
                       ? key_folders[k] : "";
            }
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

/* ---- Copies (M92; since M105 from the disc too): one writer for every
 * source. `fill` gives the bytes of the file to write, piece after piece,
 * or an error; it sets *stop when B stopped a read of the disc. */
typedef u32 (*copy_fill)(u32 done, u8 *out, u32 want, u32 *stop);

/* V1.31.0: a file of the hard disk onto the key, the same way through the key's writer (its fence, each run of
 * sectors read back over the piece). */
static u32 key_copy(const char *path, u32 total, copy_fill fill, u32 stamp, xo_disk_tick tick, u32 *written,
                    u32 *stopped) {
    u32 before = key_written, done = 0, stop = 0, code = key_writer();
    if (!code) code = xo_fatw_begin(path, stamp);
    if (!code) {
        u32 cluster = xo_fatw_cluster_bytes();
        u32 size = cluster && cluster <= COPY_PIECE ? COPY_PIECE / cluster * cluster : 0;
        if (!size) code = XO_FATXW_TOO_LARGE;
        while (!code && !stop && done < total) {
            u32 want = total - done < size ? total - done : size;
            code = fill(done, piece, want, &stop);
            if (!code && !stop && (code = xo_fatw_append(piece, want)) == XO_FATXW_OK) {
                done += want;
                if (tick && tick(done, total)) stop = 1;
            }
        }
        if (!code && !stop) code = xo_fatw_end();
        if (code || stop) {                     /* Everything taken given back. */
            u32 back = xo_fatw_abandon();
            if (!code) code = back;
        }
    }
    xo_fat_forget(&volume);
    if (written) *written = key_written - before;
    if (stopped) *stopped = stop;
    return code;
}

static u32 copy_core(const char *path, u32 total, copy_fill fill, u32 stamp, xo_disk_tick tick, u32 *written,
                     u32 *stopped) {
    if (source == XO_DISK_HARD) return key_copy(path, total, fill, stamp, tick, written, stopped);
    u32 before = xo_hdd_written(), done = 0, stop = 0, code;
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
        while (!code && !stop && done < total) {
            u32 want = total - done < size ? total - done : size;
            code = fill(done, piece, want, &stop);
            if (!code && !stop && (code = xo_fatxw_append(piece, want)) == XO_FATXW_OK) {
                done += want;
                if (tick && tick(done, total)) stop = 1;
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

/* A file of the key, or (M105) of a data disc. */
static struct xo_fat *copy_from;
static const struct xo_fat_entry *copy_entry;

static u32 fill_file(u32 done, u8 *out, u32 want, u32 *stop) {
    u32 got = 0;
    if (!xo_fat_read(copy_from, copy_entry->cluster, copy_entry->size, done, out, want, &got) && got == want) return 0;
    if (source == XO_DISK_HARD) return XO_DISK_COPY_HARD_ERROR;
    if (source != XO_DISK_DISC) return XO_DISK_COPY_KEY_ERROR;
    if (xo_disk_changed()) return XO_DISK_DISC_CHANGED;        /* Another disc: nothing of it is written. */
    if (xo_dvd_report()->outcome == XO_DVD_STOPPED) {        /* B, while the drive made us wait. */
        *stop = 1;
        return 0;
    }
    return XO_DISK_COPY_DISC_ERROR;
}

u32 xo_disk_copy(const struct xo_fat_entry *file, const char *path, u32 stamp, xo_disk_tick tick,
                 u32 *written, u32 *stopped) {
    u32 problem = 0;
    struct xo_fat *from = source == XO_DISK_KEY ? xo_disk_volume(&problem)
                        : (source == XO_DISK_DISC && !audio) || source == XO_DISK_HARD ? xo_disk_current(&problem) : 0;
    if (written) *written = 0;
    if (stopped) *stopped = 0;
    if (!from && problem == XO_DISK_DISC_CHANGED) return XO_DISK_DISC_CHANGED;     /* Said as it is (M106). */
    if (!from || !file || !path || file->directory || !xo_disk_copy_allowed(file->name)) return XO_DISK_COPY_REFUSED;
    copy_from = from;
    copy_entry = file;
    return copy_core(path, file->size, fill_file, stamp, tick, written, stopped);
}

/* ---- A track of an audio CD as a WAV file (M105) ---- */

static u32 track_first, track_sectors, copy_run, carry_sector, carry_held;
static u8 carry[XO_DVD_AUDIO_BYTES];        /* A sector cut by the end of a piece. */

static void le32(u8 *p, u32 v) {
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
}

/* RIFF, WAVE: PCM, 2 channels, 44100 samples a second of 16 bits each. */
static void wav_header(u8 *h, u32 sound) {
    static const u8 fixed[XO_DISK_WAV_HEADER] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E',
                                                 'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 2, 0,
                                                 0x44, 0xac, 0, 0, 0x10, 0xb1, 2, 0, 4, 0, 16, 0,
                                                 'd', 'a', 't', 'a', 0, 0, 0, 0};
    for (u32 i = 0; i < XO_DISK_WAV_HEADER; ++i) h[i] = fixed[i];
    le32(h + 4, sound + 36u);
    le32(h + 40, sound);
}

/* Sound read from the disc: by runs when the drive takes them, else one
 * sector at a time (and so on until the end). */
static u32 take_sound(u32 sector, u32 count, u8 *out, u32 *stop) {
    u32 code = count > 1u ? xo_dvd_read_audio_many(sector, count, out) : xo_dvd_read_audio(sector, out);
    if (count > 1u && code == XO_DVD_REFUSED && !changed_under()) {
        copy_run = 1;
        code = XO_DVD_OK;
        for (u32 i = 0; i < count && code == XO_DVD_OK; ++i)
            code = xo_dvd_read_audio(sector + i, out + i * XO_DVD_AUDIO_BYTES);
    }
    if (changed_under()) return XO_DISK_DISC_CHANGED;
    if (code == XO_DVD_STOPPED) {
        *stop = 1;
        return 0;
    }
    return code ? XO_DISK_COPY_DISC_ERROR : 0;
}

/* V1.80.0: the head before the sound: the caller's (with the titles), else the plain WAV's. */
static const u8 *track_head;
static u32 track_head_bytes = XO_DISK_WAV_HEADER;

static u32 fill_track(u32 done, u8 *out, u32 want, u32 *stop) {
    u32 at = 0;
    while (at < want) {
        u32 position = done + at;
        if (position < track_head_bytes) {
            u8 head[XO_DISK_WAV_HEADER];
            if (!track_head) wav_header(head, track_sectors * XO_DVD_AUDIO_BYTES);
            const u8 *from = track_head ? track_head : head;
            for (; at < want && done + at < track_head_bytes; ++at) out[at] = from[done + at];
            continue;
        }
        u32 sound = position - track_head_bytes, sector = sound / XO_DVD_AUDIO_BYTES;
        u32 within = sound % XO_DVD_AUDIO_BYTES;
        if (sector >= track_sectors) return XO_DISK_COPY_DISC_ERROR;
        if (!within && want - at >= XO_DVD_AUDIO_BYTES) {           /* Whole sectors, straight in. */
            u32 count = (want - at) / XO_DVD_AUDIO_BYTES;
            if (count > copy_run) count = copy_run;
            if (count > track_sectors - sector) count = track_sectors - sector;
            u32 code = take_sound(track_first + sector, count, out + at, stop);
            if (code || *stop) return code;
            at += count * XO_DVD_AUDIO_BYTES;
            continue;
        }
        if (!carry_held || carry_sector != sector) {                 /* A sector cut by a piece's end. */
            carry_held = 0;
            u32 code = take_sound(track_first + sector, 1, carry, stop);
            if (code || *stop) return code;
            carry_sector = sector;
            carry_held = 1;
        }
        u32 n = XO_DVD_AUDIO_BYTES - within;
        if (n > want - at) n = want - at;
        for (u32 i = 0; i < n; ++i) out[at + i] = carry[within + i];
        at += n;
    }
    return 0;
}

/* V1.79.0: a sound track as its WAV, for a program's document (include/disk.h). */
/* ---- V1.82.0 (the user's "il faut aussi pouvoir jouer avec un vrai CD de PlayStation dans le lecteur"): the disc
 * mounted, when it is a PlayStation's, read by its sectors for the emulator, as an image of it is. */
u32 xo_disk_playstation(void) {
    u32 problem = 0;
    return source == XO_DISK_DISC && !audio && !udf_state && !hfs_state && xo_disk_current(&problem)
           && xo_iso_playstation();
}

u32 xo_disk_image(u32 *each) {
    static struct xo_dvd_toc table;
    static u8 probe[XO_DVD_AUDIO_BYTES];
    u32 sectors = 0, whole = 1;
    if (!each) return 0;
    *each = 0;
    if (!xo_disk_playstation()) return 0;
    if (!xo_dvd_toc(&table) && table.tracks && table.tracks <= XO_DVD_TRACKS) sectors = table.start[table.tracks];
    if (changed_under() || !sectors) return 0;
    if (xo_dvd_read_raw_many(16, 1, probe) || changed_under()) whole = 0;
    for (u32 i = 1; whole && i < 11u; ++i) whole = probe[i] == 0xffu;   /* The mark: 00, ten FF, 00; mode 2. */
    if (whole) whole = !probe[0] && !probe[11] && probe[15] == 2u;
    *each = whole ? XO_DVD_AUDIO_BYTES : XO_ISO_SECTOR_BYTES;
    return sectors;
}

/* ---- V1.82.4: the PlayStation disc read ahead (include/disk.h). Two windows of `room` whole sectors: the one the
 * emulator read last, and the one after it, filled meanwhile by runs of XO_DVD_RUN sectors, each begun and then
 * taken without waiting. Only once a read went on from where the one before ended (a film, a sound, a file read in
 * order): after a jump to another file nothing is asked ahead, so that the jump after it never waits for a run it
 * does not need (the drive cannot be stopped in the middle of one). A run that fails leaves its window as far as it
 * came: the rest is read as before. ---- */
static struct {
    u8 *memory;
    u32 room, sectors;                          /* Sectors a window holds; the disc's. */
    u32 first[2], wanted[2], filled[2];         /* Each window: where it begins, how far it is to go, how far it came. */
    u32 reading, run;                           /* The window a run fills (2: none), its sectors. */
    u32 last;                                   /* The window read last (2: none yet). */
    u32 next, streak;                           /* Where the last read ended; reads in a row that went on from there. */
    u32 now;                                    /* The kernel's clock, as _turn last gave it. */
    struct xo_disk_ahead counts;
} ahead = {.reading = 2u, .last = 2u};

static u8 *ahead_at(u32 w, u32 index) { return ahead.memory + (w * ahead.room + index) * XO_DVD_AUDIO_BYTES; }

/* The run on its way: looked at once (`settle`: waited for, the milliseconds added to *waited). */
static void ahead_poll(u32 settle, u32 *waited) {
    u32 ms = 0, got = 0;
    if (ahead.reading > 1u) return;
    u32 code = settle ? xo_dvd_whole_settle(&ms) : xo_dvd_whole_step(ahead.now, &got);
    if (waited) *waited += ms;
    if (code == XO_DVD_PENDING) return;
    u32 w = ahead.reading;
    ahead.reading = 2u;
    if (code == XO_DVD_OK && !changed_under()) {
        ahead.filled[w] += ahead.run;
        return;
    }
    ahead.wanted[w] = ahead.filled[w];          /* As far as it came; the rest read as before. */
    ahead.counts.troubles++;
}

/* The next run of window `w`, when the drive is free and the window not full. */
static void ahead_begin(u32 w) {
    u32 n = ahead.wanted[w] - ahead.filled[w];
    if (ahead.reading <= 1u || !n) return;
    if (n > XO_DVD_RUN) n = XO_DVD_RUN;
    if (xo_dvd_whole_begin(ahead.first[w] + ahead.filled[w], n, ahead_at(w, ahead.filled[w]), ahead.now)) {
        ahead.wanted[w] = ahead.filled[w];
        ahead.counts.troubles++;
        return;
    }
    ahead.reading = w;
    ahead.run = n;
    ahead.counts.runs++;
}

/* Window `w` aimed at the sectors from `first`, nothing in it yet. */
static void ahead_aim(u32 w, u32 first) {
    ahead.first[w] = first;
    ahead.filled[w] = 0;
    ahead.wanted[w] = first >= ahead.sectors ? 0u : ahead.sectors - first < ahead.room ? ahead.sectors - first : ahead.room;
}

u32 xo_disk_ahead_start(u8 *memory, u32 bytes, u32 sectors, u32 now_ms) {
    xo_disk_ahead_stop();
    ahead.now = now_ms;
    u32 room = memory ? bytes / (2u * XO_DVD_AUDIO_BYTES) : 0u;
    if (room < XO_DVD_RUN || !sectors) return 0;
    for (u32 i = 0; i < sizeof(ahead.counts); ++i) ((u8 *)&ahead.counts)[i] = 0;
    ahead.memory = memory;
    ahead.room = room;
    ahead.sectors = sectors;
    ahead.first[0] = ahead.first[1] = ahead.wanted[0] = ahead.wanted[1] = ahead.filled[0] = ahead.filled[1] = 0;
    ahead.reading = ahead.last = 2u;
    ahead.next = 0xffffffffu;
    ahead.streak = 0;
    return 1;
}

void xo_disk_ahead_stop(void) {
    ahead_poll(1, 0);                           /* The drive never left with a run for memory given back. */
    ahead.memory = 0;
    ahead.reading = ahead.last = 2u;
}

void xo_disk_ahead_counts(struct xo_disk_ahead *out) {
    if (out) *out = ahead.counts;
    for (u32 i = 0; i < sizeof(ahead.counts); ++i) ((u8 *)&ahead.counts)[i] = 0;
}

/* Between the kernel's other work: the window read last filled to its end, then the one after it. */
void xo_disk_ahead_turn(u32 now_ms) {
    ahead.now = now_ms;
    if (!ahead.memory) return;
    ahead_poll(0, 0);
    if (ahead.reading <= 1u || ahead.last > 1u || !ahead.streak) return;     /* Only reads in order. */
    u32 w = ahead.last, then = 1u - w, next = ahead.first[w] + ahead.wanted[w];
    if (ahead.filled[w] < ahead.wanted[w]) {
        ahead_begin(w);
        return;
    }
    if (next >= ahead.sectors || ahead.wanted[w] < ahead.room) return;    /* The disc's end, or a window cut short. */
    if (ahead.first[then] != next) ahead_aim(then, next);
    ahead_begin(then);
}

/* `count` whole sectors from `first` through the windows: 0, or an XO_DISK_* code. */
static u32 image_direct(u32 first, u32 count, u32 each, u8 *out);
static u32 ahead_read(u32 first, u32 count, u8 *out) {
    u32 waited = 0, at_once = 1;
    if (changed_under() != 0u) return XO_DISK_DISC_CHANGED;   /* Another disc since. */
    ahead.counts.asked++;
    ahead.streak = first == ahead.next ? ahead.streak + 1u : 0u;
    ahead.next = first + count;
    while (count) {
        u32 w = 2u;
        for (u32 k = 0; k < 2u; ++k)
            if (first >= ahead.first[k] && first - ahead.first[k] < ahead.wanted[k]) w = k;
        if (w > 1u) {                           /* A jump: a window aimed there, not the one read last. */
            at_once = 0;
            ahead.counts.jumps++;
            ahead_poll(1, &waited);             /* The run on its way ends first (the drive does one thing). */
            w = ahead.last == 0u ? 1u : 0u;
            ahead_aim(w, first);
            if (!ahead.wanted[w]) return XO_DISK_COPY_REFUSED;          /* Beyond the disc. */
        }
        u32 index = first - ahead.first[w];
        while (ahead.filled[w] <= index && ahead.filled[w] < ahead.wanted[w]) {     /* On its way: waited for. */
            at_once = 0;
            if (ahead.reading > 1u) ahead_begin(w);
            if (ahead.reading <= 1u) ahead_poll(1, &waited);
        }
        if (ahead.filled[w] <= index) {         /* A run failed there: read as before, from there to the end. */
            ahead.last = w;
            ahead.counts.waited++;
            u32 code = image_direct(first, count, XO_DVD_AUDIO_BYTES, out);
            return code;
        }
        u32 n = ahead.filled[w] - index;
        if (n > count) n = count;
        const u8 *from = ahead_at(w, index);
        for (u32 i = 0; i < n * XO_DVD_AUDIO_BYTES; ++i) out[i] = from[i];
        ahead.last = w;
        first += n;
        count -= n;
        out += n * XO_DVD_AUDIO_BYTES;
    }
    if (at_once) {
        ahead.counts.ready++;
    } else {
        ahead.counts.waited++;
        ahead.counts.waited_ms += waited;
        if (waited > ahead.counts.longest_ms) ahead.counts.longest_ms = waited;
    }
    return 0;
}

u32 xo_disk_image_read(u32 first, u32 count, u32 each, u8 *out) {
    if (!out || (each != XO_DVD_AUDIO_BYTES && each != XO_ISO_SECTOR_BYTES)) return XO_DISK_COPY_REFUSED;
    if (ahead.memory && each == XO_DVD_AUDIO_BYTES) return ahead_read(first, count, out);   /* V1.82.4. */
    return image_direct(first, count, each, out);
}

/* V1.82.0: the sectors read from the drive at once, a run at a time. */
static u32 image_direct(u32 first, u32 count, u32 each, u8 *out) {
    while (count) {
        u32 n = count > XO_DVD_RUN ? XO_DVD_RUN : count;
        u32 code = each == XO_DVD_AUDIO_BYTES ? xo_dvd_read_raw_many(first, n, out) : xo_dvd_read_many(first, n, out);
        if (changed_under()) return XO_DISK_DISC_CHANGED;     /* Another disc meanwhile. */
        if (code == XO_DVD_STOPPED) return XO_DISK_DISC_STOPPED;
        if (code) return XO_DISK_COPY_DISC_ERROR;
        first += n;
        count -= n;
        out += n * each;
    }
    return 0;
}

u32 xo_disk_track_size(u32 track) {
    u32 problem = 0;
    if (source != XO_DISK_DISC || !audio || !xo_disk_current(&problem) || !track || track > toc.tracks
        || toc.data[track - 1u])
        return 0;
    u32 sectors = toc.start[track] - toc.start[track - 1u];
    if (!sectors || sectors > (0xffffffffu - XO_DISK_WAV_HEADER) / XO_DVD_AUDIO_BYTES) return 0;
    return XO_DISK_WAV_HEADER + sectors * XO_DVD_AUDIO_BYTES;
}

u32 xo_disk_track_read(u32 track, u32 offset, u8 *out, u32 bytes) {
    u32 size = xo_disk_track_size(track), stop = 0;
    if (!size || !out || offset > size || bytes > size - offset) return XO_DISK_COPY_REFUSED;
    if (!copy_run || track_first != toc.start[track - 1u] || track_sectors != toc.start[track] - toc.start[track - 1u]) {
        copy_run = XO_DVD_RUN;                  /* Another track: by runs again, nothing kept of the one before. */
        carry_held = 0;
    }
    track_first = toc.start[track - 1u];
    track_sectors = toc.start[track] - track_first;
    track_head = 0;
    track_head_bytes = XO_DISK_WAV_HEADER;
    u32 code = fill_track(offset, out, bytes, &stop);
    return code ? code : stop ? XO_DISK_DISC_STOPPED : 0;
}

u32 xo_disk_track_read_with(u32 track, const u8 *head, u32 head_bytes, u32 offset, u8 *out, u32 bytes) {
    u32 plain = xo_disk_track_size(track), stop = 0;
    if (!head || head_bytes < 12u || head_bytes > 4096u) return xo_disk_track_read(track, offset, out, bytes);
    if (!plain || !out) return XO_DISK_COPY_REFUSED;
    u32 size = plain - XO_DISK_WAV_HEADER + head_bytes;
    if (offset > size || bytes > size - offset) return XO_DISK_COPY_REFUSED;
    if (!copy_run || track_first != toc.start[track - 1u] || track_sectors != toc.start[track] - toc.start[track - 1u]) {
        copy_run = XO_DVD_RUN;
        carry_held = 0;
    }
    track_first = toc.start[track - 1u];
    track_sectors = toc.start[track] - track_first;
    track_head = head;
    track_head_bytes = head_bytes;
    u32 code = fill_track(offset, out, bytes, &stop);
    track_head = 0;
    track_head_bytes = XO_DISK_WAV_HEADER;
    return code ? code : stop ? XO_DISK_DISC_STOPPED : 0;
}

u32 xo_disk_copy_track(u32 track, const char *path, u32 stamp, xo_disk_tick tick, u32 *written, u32 *stopped) {
    u32 problem = 0;
    if (written) *written = 0;
    if (stopped) *stopped = 0;
    copy_run = XO_DVD_RUN;
    carry_held = 0;
    if (source == XO_DISK_DISC && audio && !xo_disk_current(&problem) && problem == XO_DISK_DISC_CHANGED)
        return XO_DISK_DISC_CHANGED;                                    /* Said as it is (M106). */
    if (source != XO_DISK_DISC || !audio || !xo_disk_current(&problem) || !path || !track || track > toc.tracks
        || toc.data[track - 1u])
        return XO_DISK_COPY_REFUSED;
    track_first = toc.start[track - 1u];
    track_sectors = toc.start[track] - track_first;
    if (!track_sectors || track_sectors > (0xffffffffu - 4096u) / XO_DVD_AUDIO_BYTES)
        return XO_DISK_COPY_REFUSED;
    const u8 *head = 0;                         /* V1.82.0: its titles in its head, when they are known. */
    u32 head_bytes = copy_heads ? copy_heads(track, &head) : 0;
    if (head && head_bytes >= 12u && head_bytes <= 4096u) {
        track_head = head;
        track_head_bytes = head_bytes;
    }
    u32 code = copy_core(path, track_head_bytes + track_sectors * XO_DVD_AUDIO_BYTES, fill_track, stamp, tick, written,
                         stopped);
    track_head = 0;
    track_head_bytes = XO_DISK_WAV_HEADER;
    return code;
}

u32 xo_disk_copy_run(void) { return copy_run; }

void xo_disk_copy_target(const struct xo_fat_entry *file, char *out) {
    if (!out) return;
    out[0] = 0;
    if (!file) return;
    if (source == XO_DISK_DISC && audio) {
        static const char wav[] = "Piste 00.wav";
        u32 t = file->cluster;
        char title[XO_DISK_COPY_NAME - 7u];     /* "01 " and ".wav" around it. */
        xo_disk_title_name(t && t <= XO_DVD_TRACKS ? track_name[t - 1u] : 0, title, sizeof(title));
        if (title[0]) {                         /* V1.82.0: "01 Its title.wav". */
            u32 n = 0;
            out[n++] = (char)('0' + t / 10u % 10u);
            out[n++] = (char)('0' + t % 10u);
            out[n++] = ' ';
            for (u32 k = 0; title[k]; ++k) out[n++] = title[k];
            for (u32 k = 0; k < 5u; ++k) out[n++] = ".wav"[k];
            return;
        }
        for (u32 i = 0; i < sizeof(wav); ++i) out[i] = wav[i];
        out[6] = (char)('0' + t / 10u % 10u);
        out[7] = (char)('0' + t % 10u);
        return;
    }
    xo_disk_copy_name(file->name, out);
}

u32 xo_disk_copy_size(const struct xo_fat_entry *file) {
    const u8 *head = 0;
    if (!file) return 0;
    if (!(source == XO_DISK_DISC && audio)) return file->size;
    u32 head_bytes = copy_heads ? copy_heads(file->cluster, &head) : 0;
    return (head && head_bytes >= 12u && head_bytes <= 4096u ? head_bytes : XO_DISK_WAV_HEADER) + file->size;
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
    if (source == XO_DISK_KEY) return key_change(0, path, 0, 0, written);       /* V1.31.0. */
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
    if (source == XO_DISK_KEY) return key_change(1, path, folder, 0, written);  /* V1.31.0. */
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

/* M110: a folder and everything in it. The check only reads: the gate
 * stays closed. */
u32 xo_disk_survey(const char *path, u32 *files, u32 *folders, u32 *kilobytes) {
    if (source == XO_DISK_KEY) {                /* V1.31.0: read only too. */
        u32 code = path ? key_writer() : XO_FATXW_BAD_NAME;
        return code ? code : xo_fatw_survey(path, files, folders, kilobytes);
    }
    u32 code = path ? hard_writer() : XO_FATXW_BAD_NAME;
    if (!code) code = xo_fatxw_survey(path, files, folders, kilobytes);
    return code;
}

u32 xo_disk_delete_tree(const char *path, xo_disk_tick tick, u32 *deleted, u32 *written) {
    if (source == XO_DISK_KEY) {                /* V1.31.0. */
        u32 before = key_written, code = path ? key_writer() : XO_FATXW_BAD_NAME;
        if (deleted) *deleted = 0;
        if (!code) code = xo_fatw_delete_tree(path, tick, deleted);
        xo_fat_forget(&volume);
        if (written) *written = key_written - before;
        return code;
    }
    u32 before = xo_hdd_written(), code = path ? hard_writer() : XO_FATXW_BAD_NAME;
    if (deleted) *deleted = 0;
    if (!code) {
        xo_hdd_write_gate(1);
        code = xo_fatxw_delete_tree(path, tick, deleted);
        xo_hdd_write_gate(0);
    }
    if (source == XO_DISK_HARD) ready = 0;     /* What is shown is read again. */
    if (written) *written = xo_hdd_written() - before;
    return code;
}

/* M109: the same way, the writer's own renaming. */
u32 xo_disk_rename(const char *path, const char *name, u32 *written) {
    if (source == XO_DISK_KEY) return key_change(2, path, name, 0, written);    /* V1.31.0. */
    u32 before = xo_hdd_written(), code = path && name ? hard_writer() : XO_FATXW_BAD_NAME;
    if (!code) {
        xo_hdd_write_gate(1);
        code = xo_fatxw_rename(path, name);
        xo_hdd_write_gate(0);
    }
    if (source == XO_DISK_HARD) ready = 0;     /* What is shown is read again. */
    if (written) *written = xo_hdd_written() - before;
    return code;
}

/* V1.8.0 (the user's request): an empty folder the user named, inside
 * XENONOS, the writer's own, the same way. */
u32 xo_disk_new_folder(const char *path, u32 stamp, u32 *written) {
    if (source == XO_DISK_KEY) return key_change(3, path, 0, stamp, written);   /* V1.31.0. */
    u32 before = xo_hdd_written(), code = path ? hard_writer() : XO_FATXW_BAD_NAME;
    if (!code) {
        xo_hdd_write_gate(1);
        code = xo_fatxw_folder(path, stamp);
        xo_hdd_write_gate(0);
    }
    if (source == XO_DISK_HARD) ready = 0;     /* What is shown is read again. */
    if (written) *written = xo_hdd_written() - before;
    return code;
}

static u32 join(char *out, u32 n, u32 room, const char *text) {
    while (text && *text && n + 1u < room) out[n++] = *text++;
    out[n] = 0;
    return n;
}

/* "name.ext" as "name (k).ext", the hard disk's 42 characters at most. */
static void numbered(const char *name, u32 k, char *out) {
    char tag[6];
    u32 t = 0, n = 0, dot = 0, dotted = 0, o = 0;
    tag[t++] = ' ';
    tag[t++] = '(';
    if (k >= 10u) tag[t++] = (char)('0' + k / 10u % 10u);
    tag[t++] = (char)('0' + k % 10u);
    tag[t++] = ')';
    while (name[n] && n + 1u < XO_DISK_COPY_NAME) ++n;
    for (u32 i = 0; i < n; ++i)
        if (name[i] == '.') {
            dot = i;
            dotted = 1;
        }
    u32 tail = dotted && dot && n - dot + t < XO_DISK_COPY_NAME ? n - dot : 0, head = n - tail;
    while (head && head + t + tail > XO_DISK_COPY_NAME - 1u) --head;
    for (u32 i = 0; i < head; ++i) out[o++] = name[i];
    for (u32 i = 0; i < t; ++i) out[o++] = tag[i];
    for (u32 i = 0; i < tail; ++i) out[o++] = name[dot + i];
    out[o] = 0;
}

/* V1.82.0: "name", then "name (2)" to "name (99)": a folder's, the end of `name` given up to keep 42 characters. */
static void folder_numbered(const char *name, u32 k, char *out) {
    u32 n = 0, o = 0;
    while (name[n] && n + 1u < XO_DISK_COPY_NAME) ++n;
    if (k > 1u) {
        u32 tag = k >= 10u ? 5u : 4u;
        if (n + tag > XO_DISK_COPY_NAME - 1u) n = XO_DISK_COPY_NAME - 1u - tag;
        while (n && name[n - 1u] == ' ') --n;
    }
    for (u32 i = 0; i < n; ++i) out[o++] = name[i];
    if (k > 1u) {
        out[o++] = ' ';
        out[o++] = '(';
        if (k >= 10u) out[o++] = (char)('0' + k / 10u);
        out[o++] = (char)('0' + k % 10u);
        out[o++] = ')';
    }
    out[o] = 0;
}

/* V1.8.0 (the user's request: several files at once, a whole CD, and a
 * name already taken no longer stops a copy): the files of `list` one
 * after the other, each by xo_disk_copy (or xo_disk_copy_track), into
 * XENONOS/`folder` ("": XENONOS itself; 0: each file into its kind's
 * folder). A name taken becomes "name (2)", up to (99): nothing is ever
 * replaced. `rip`: a new folder "CD 01" to "CD 99" is made first inside
 * `folder` (0: MUSIQUE), and every track goes there; V1.82.0: when the
 * album is known, the folder is its name ("Album (2)" to "(99)" when taken). B stops the file under
 * way (everything it took is given back) and the rest; the first problem
 * stops too. What was copied stays. */
u32 xo_disk_copy_many(const struct xo_fat_entry *list, u32 count, const char *folder, u32 rip, u32 stamp,
                      xo_disk_tick tick, struct xo_disk_many *r) {
    char name[XO_DISK_COPY_NAME], taken[XO_DISK_COPY_NAME], base[XO_DISK_MANY_PATH], path[XO_DISK_MANY_PATH];
    if (!r) return XO_DISK_COPY_REFUSED;
    r->total = count;
    r->index = r->done = r->renamed = r->written = r->stopped = r->code = 0;
    r->made[0] = 0;
    if (!list || !count) return r->code = XO_DISK_COPY_REFUSED;
    u32 b = join(base, 0, sizeof(base), source == XO_DISK_HARD ? "" : "XENONOS");     /* V1.31.0: onto the key. */
    if (rip) {
        b = join(base, b, sizeof(base), "/");
        b = join(base, b, sizeof(base), folder ? folder : "MUSIQUE");
        if (folder && !folder[0]) b = join(base, 0, sizeof(base), "XENONOS");
        u32 code = XO_FATXW_EXISTS;
        const char *album = xo_disk_album_folder();
        for (u32 k = 1; k <= 99u && code == XO_FATXW_EXISTS; ++k) {
            char cd[XO_DISK_COPY_NAME];                 /* Filled by hand: the kernel has no memset. */
            if (album[0]) folder_numbered(album, k, cd);
            else {
                cd[0] = 'C';
                cd[1] = 'D';
                cd[2] = ' ';
                cd[3] = (char)('0' + k / 10u);
                cd[4] = (char)('0' + k % 10u);
                cd[5] = 0;
            }
            u32 written = 0, p = join(path, 0, sizeof(path), base);
            p = join(path, p, sizeof(path), "/");
            join(path, p, sizeof(path), cd);
            code = xo_disk_new_folder(path, stamp, &written);
            r->written += written;
            if (!code) join(r->made, 0, sizeof(r->made), cd);
        }
        if (code) return r->code = code;
        b = join(base, 0, sizeof(base), path);
    }
    for (u32 i = 0; i < count; ++i) {
        const struct xo_fat_entry *file = &list[i];
        r->index = i;
        xo_disk_copy_target(file, name);
        u32 d = b;
        const char *kind = rip ? "" : folder ? folder : xo_disk_copy_folder(name);
        char dir[XO_DISK_MANY_PATH];
        d = join(dir, 0, sizeof(dir), base);
        if (kind[0]) {
            if (d) d = join(dir, d, sizeof(dir), "/");
            d = join(dir, d, sizeof(dir), kind);
        }
        u32 code = XO_FATXW_EXISTS, stopped = 0;
        for (u32 k = 1; k <= 99u && code == XO_FATXW_EXISTS; ++k) {
            u32 written = 0;
            if (k == 1u) join(taken, 0, sizeof(taken), name);
            else numbered(name, k, taken);
            u32 p = join(path, 0, sizeof(path), dir);
            if (p) p = join(path, p, sizeof(path), "/");
            if (p + 1u >= sizeof(path)) return r->code = XO_FATXW_BAD_NAME;
            join(path, p, sizeof(path), taken);
            u32 track = source == XO_DISK_DISC && audio ? file->cluster : 0u;
            code = track ? xo_disk_copy_track(track, path, stamp, tick, &written, &stopped)
                         : xo_disk_copy(file, path, stamp, tick, &written, &stopped);
            r->written += written;
            if (!code && k > 1u) r->renamed++;
        }
        if (code) return r->code = code;
        if (stopped) {
            r->stopped = 1;
            return 0;
        }
        r->done++;
    }
    return 0;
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
    else if (source == XO_DISK_DISC && !mount_hard_in(&aside)) fs = &aside;    /* M105: the disc stays mounted. */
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

/* V1.31.0: the key's root and the folders at its root that may be written in, read only. */
u32 xo_disk_key_folders(struct xo_fat_entry *out, u32 most) {
    static struct xo_fat_entry seen[16];
    u32 problem = 0, count = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    if (!fs || !out || !most) return 0;
    folder_entry(&out[count++], "CLE USB", 0);
    for (u32 skip = 0; skip < 4096u && count < most; skip += 16u) {
        u32 listed = 0, more = 0;
        if (xo_fat_list(fs, 0, skip, seen, 16u, &listed, &more)) break;
        for (u32 i = 0; i < listed && count < most; ++i)
            if (seen[i].directory && !xo_fatw_protected(seen[i].name) && !(seen[i].attributes & 0x01u))
                folder_entry(&out[count++], seen[i].name, seen[i].cluster);
        if (!more) break;
    }
    return count;
}

/* The reading speed of the disc (M98): the start of `file`, `most` bytes at
 * most, `per_command` sectors a READ (1: one READ a sector, as before M98),
 * into a piece that is thrown away; `tick` may stop it. Read only: nothing
 * is written anywhere. */
u32 xo_disk_measure(const struct xo_fat_entry *file, u32 per_command, u32 most, xo_disk_tick tick,
                    u32 *read, u32 *stopped) {
    u32 problem = 0;
    if (read) *read = 0;
    if (stopped) *stopped = 0;
    if (source != XO_DISK_DISC || !file || file->directory || !file->size || !per_command || per_command > XO_DVD_RUN)
        return XO_DVD_REFUSED;
    if (!xo_disk_current(&problem) || audio) return XO_DVD_REFUSED;
    u32 size = file->size < most ? file->size : most, first = file->cluster, room = 0;
    if (udf_state == 1u || hfs_state == 1u) {      /* V1.7.0, V1.13.0: the file's first piece, in a row. */
        if ((udf_state == 1u ? xo_udf_place(file->cluster, &first, &room) : xo_hfs_place(file->cluster, &first, &room))
            || !room)
            return XO_DVD_REFUSED;
        if (size > room * XO_DVD_SECTOR_BYTES) size = room * XO_DVD_SECTOR_BYTES;
    } else {
        u32 disc = xo_iso_sectors();
        if (!first || first >= disc) return XO_DVD_REFUSED;
        room = disc - first;
    }
    u32 sectors = (size + XO_DVD_SECTOR_BYTES - 1u) / XO_DVD_SECTOR_BYTES;
    if (sectors > room) return XO_DVD_REFUSED;
    for (u32 s = 0; s < sectors;) {                 /* XO_DVD_RUN sectors fit in the piece. */
        u32 count = sectors - s < per_command ? sectors - s : per_command;
        u32 code = per_command == 1u ? xo_dvd_read(first + s, piece)
                                     : xo_dvd_read_many(first + s, count, piece);
        if (code) return code;
        s += count;
        u32 done = s * XO_DVD_SECTOR_BYTES < size ? s * XO_DVD_SECTOR_BYTES : size;
        if (read) *read = done;
        if (tick && (s % 32u == 0u || s == sectors) && tick(done, size)) {
            if (stopped) *stopped = 1;
            break;
        }
    }
    return XO_DVD_OK;
}

/* The highest read speed (M99, the user's decision): one SET CD SPEED, on a
 * data disc only, from the measure only. */
u32 xo_disk_disc_speed(void) {
    u32 problem = 0;
    if (source != XO_DISK_DISC || !xo_disk_current(&problem) || audio) return XO_DVD_REFUSED;
    return xo_dvd_set_speed();
}

/* V1.5.3: the same, `count` sectors at once (kernel/backup.c). */
u32 xo_disk_write_many(u32 lba, u32 count, const u8 *data) {
    u32 problem = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    if (!fs || !data || !count) return 1;
    u32 sectors = fs->cluster_count * fs->sectors_per_cluster;
    if (lba < fs->data_lba || lba - fs->data_lba >= sectors || count > sectors - (lba - fs->data_lba)) return 1;
    return xo_usb_storage_write_many(lba, count, data);
}

u32 xo_disk_write(u32 lba, const u8 *data) {
    u32 problem = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    if (!fs || !data) return 1;
    u32 sectors = fs->cluster_count * fs->sectors_per_cluster;
    if (lba < fs->data_lba || lba - fs->data_lba >= sectors) return 1;
    return xo_usb_storage_write(lba, data);
}
