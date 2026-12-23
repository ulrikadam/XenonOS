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
#define XO_DISK_DISC_STOPPED 106u   /* M100: B stopped the reading of the disc. */
#define XO_DISK_DISC_CHANGED 107u   /* M100: the disc changed, or the tray moved: read it again. */
#define XO_DISK_NO_NAS 108u         /* V1.36.0: no network drive given (Réglages › Réseau). */
#define XO_DISK_NAS_PROBLEM 400u    /* V1.36.0: + an XO_SMB_* result (include/smb.h). */

/* The FAT32 volume of the attached USB key, mounted on first use and again
 * whenever the key changes. Returns 0 when there is none; *problem then
 * holds XO_DISK_NO_KEY or an XO_FAT_* code. */
struct xo_fat *xo_disk_volume(u32 *problem);
/* What the file browser and the programs it starts read from: the USB key
 * (0, the default) or the disc in the drive (1). Choosing the disc reads
 * it afresh the next time it is needed. Everything else in the kernel
 * (saved networks, saves) keeps using the key through xo_disk_volume. */
enum { XO_DISK_KEY, XO_DISK_DISC, XO_DISK_HARD, XO_DISK_NAS };
/* V1.36.0: the network drive's volume (include/nas.h), the caller's: signed in when needed; 0 with *problem
 * when it cannot be (XO_DISK_NO_NAS, XO_DISK_NAS_PROBLEM + a result); and why its last listing failed. */
typedef struct xo_fat *(*xo_disk_nas_volume)(u32 *problem);
void xo_disk_set_nas(xo_disk_nas_volume get, u32 (*why)(void));
u32 xo_disk_nas_why(void);
void xo_disk_select(u32 source);
u32 xo_disk_source(void);
/* 1 for anything but the key: nothing can be written there. */
u32 xo_disk_on_disc(void);
/* 1 when the disc is an audio CD: its tracks stand for files, and
 * xo_disk_toc gives where each one starts. */
u32 xo_disk_audio(void);
const struct xo_dvd_toc *xo_disk_toc(void);
struct xo_fat *xo_disk_current(u32 *problem);
/* V1.15.0: how many times a disc or the hard disk was mounted since power-on:
 * a document opened from one is read only while it is the same mount. */
u32 xo_disk_mounts(void);
/* V1.17.1: the hard disk for a program's document (the player), whatever
 * the browser shows: mounted apart, once; again after xo_disk_hard_forget. */
struct xo_fat *xo_disk_hard_document(u32 *problem);
void xo_disk_hard_forget(void);
/* 1 once after each attempt to read a disc, for the log. */
u32 xo_disk_disc_tried(void);
/* 0 when the last attempt mounted the disc, else its problem code. */
u32 xo_disk_disc_problem(void);
/* V1.8.0: what a disc neither ISO 9660 nor UDF is, and its sector 16's first eight bytes. */
enum { XO_DISK_KIND_NONE, XO_DISK_KIND_XBOX, XO_DISK_KIND_MAC, XO_DISK_KIND_OTHER };
u32 xo_disk_disc_kind(void);
const u8 *xo_disk_disc_sample(void);
/* V1.8.0: the tray as the system controller says it moved (its message's
 * code: 0x60 open, 0x61 opening, 0x62 closed, 0x63 and 0x64 on the way);
 * then open it if closed, close it if open (*opened: what was asked). */
/* V1.7.0: 0 the disc was not tried as UDF, 1 it is read as UDF, 2 tried and not read. */
u32 xo_disk_udf(void);
/* V1.13.0: the same for a Mac's disc (HFS, HFS Plus). */
u32 xo_disk_hfs(void);
/* M100: the disc changed under a mounted volume (the drive said so, or the
 * tray moved). Until xo_disk_renew, xo_disk_current gives no volume
 * (XO_DISK_DISC_CHANGED): nothing of the old disc is mixed with the new. */
u32 xo_disk_changed(void);
void xo_disk_renew(void);
/* M100: a tray message of the system controller (read only, kernel/smc.c);
 * then 1 while the tray moved less than XO_DISK_TRAY_QUIET ms ago, 2 once
 * it has been still that long, 0 when it has not moved (or done). */
#define XO_DISK_TRAY_QUIET 3000u
void xo_disk_tray(u32 now_ms);
u32 xo_disk_tray_state(u32 now_ms);
void xo_disk_tray_done(void);

/* Writes one sector of the USB key's volume, for kernel/save.c only. Refused
 * (non-zero) unless the sector lies in the volume's data area: the boot
 * sector, the partition table and the FAT can never be reached. */
u32 xo_disk_write(u32 lba, const u8 *data);
u32 xo_disk_write_many(u32 lba, u32 count, const u8 *data);    /* V1.5.3: the backup's runs. */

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
#define XO_DISK_COPY_DISC_ERROR 102u    /* M105: the disc could not be read: everything given back. */
#define XO_DISK_WAV_HEADER 44u          /* M105: a track copied as WAV: this header, then its sound. */
const char *xo_disk_copy_folder(const char *name);
u32 xo_disk_copy_allowed(const char *name);
void xo_disk_copy_name(const char *name, char *out);
/* M105: the name and the size a copy takes. A track of an audio CD (its
 * entry's `cluster` is its number) becomes "Piste NN.wav", its sound behind
 * a WAV header; anything else keeps its name (xo_disk_copy_name). */
void xo_disk_copy_target(const struct xo_fat_entry *file, char *out);
u32 xo_disk_copy_size(const struct xo_fat_entry *file);
/* Sectors of sound read by one command in the last track copied: XO_DVD_RUN,
 * or 1 when the drive refused more. */
u32 xo_disk_copy_run(void);
/* After each piece: non-zero to stop (everything taken is given back). */
typedef u32 (*xo_disk_tick)(u32 done, u32 size);
/* Copies `file` of the key to `path` (XENONOS/...), the date `stamp` in its
 * entry: an XO_FATXW_* or XO_DISK_COPY_* code, the sectors written, and
 * whether it was stopped. Called only after the confirmation on screen. */
/* Since M105 from the files of a data disc too. */
u32 xo_disk_copy(const struct xo_fat_entry *file, const char *path, u32 stamp, xo_disk_tick tick,
                 u32 *written, u32 *stopped);
/* M105: the track `track` (from 1) of the audio CD shown, copied as a WAV
 * file to `path`: 44.1 kHz, 16 bits, stereo, the sound as the disc holds
 * it. The same writer, gate and stop as xo_disk_copy. */
u32 xo_disk_copy_track(u32 track, const char *path, u32 stamp, xo_disk_tick tick, u32 *written, u32 *stopped);
/* V1.79.0 (the user's "quand un CD audio est dans le lecteur ce n'est pas Pulsar qui lit la musique"): a sound
 * track of the audio disc the browser shows, read as the WAV file its copy would be (XO_DISK_WAV_HEADER bytes,
 * then its sound), for a program's document. Its size (0: no such track, or the disc is not the one mounted any
 * more); a piece of it: 0 when read, else an XO_DISK_* code. Nothing is written anywhere. */
u32 xo_disk_track_size(u32 track);
u32 xo_disk_track_read(u32 track, u32 offset, u8 *out, u32 bytes);
/* V1.80.0: the same with a head of the caller's (a WAV head that carries the titles: include/cdinfo.h): `head_bytes`
 * bytes of it, then the track's sound. */
u32 xo_disk_track_read_with(u32 track, const u8 *head, u32 head_bytes, u32 offset, u8 *out, u32 bytes);
/* V1.80.0: the audio CD's rows named by their titles ("01 Title.cda"), the table's tracks in order, `stride` bytes
 * each ("" or a data track: its number only); forgotten when another disc is mounted. */
void xo_disk_track_names(const char *names, u32 stride, u32 count);
/* V1.82.0 (the user's "il faut aussi pouvoir jouer avec un vrai CD de PlayStation dans le lecteur"): the disc
 * shown is a PlayStation's (ISO 9660, its system "PLAYSTATION"). xo_disk_image: its sectors (the end of its last
 * track; 0: not one, or no table) and how each is read, *each 2352 when the drive gives whole sectors (mark,
 * headers, data: what the films and sounds need), else 2048 (the data alone). xo_disk_image_read: `count`
 * sectors from `first`, `each` bytes each; 0 when read, else an XO_DISK_* code. Nothing is written anywhere. */
u32 xo_disk_playstation(void);
u32 xo_disk_image(u32 *each);
u32 xo_disk_image_read(u32 first, u32 count, u32 each, u8 *out);
/* V1.82.4 (the user's "les 2", 18 December 2026; a game played from a CD-R waited for the drive at every 32
 * sectors, up to 0.3 s): its whole sectors read ahead while the emulator computes. _start: two windows of them in
 * `memory` (`bytes`, at least 2 * XO_DVD_RUN sectors of 2352 bytes; kept until _stop), for a disc of `sectors`,
 * `now_ms` the kernel's clock; 0 when it cannot. xo_disk_image_read then copies what it is asked for from a window, waits for it when it is on
 * its way, else aims a window there (a jump). _turn, between the kernel's other work: the next sectors asked of the
 * drive, a run of XO_DVD_RUN at a time, never waiting (xo_dvd_whole_*). _stop: the drive let finish, the memory no
 * longer used. _counts: what happened since it was last asked, for the journal; set back to 0. */
struct xo_disk_ahead {
    u32 asked;              /* Reads asked for. */
    u32 ready;              /* Copied at once: every sector already there. */
    u32 waited, waited_ms;  /* The others, and how long they waited for the drive (1 ms pauses). */
    u32 longest_ms;         /* The longest of those waits. */
    u32 jumps;              /* Asked where no window was: a window aimed there. */
    u32 runs;               /* READ CD sent ahead. */
    u32 troubles;           /* Runs that failed: read as before instead. */
};
u32 xo_disk_ahead_start(u8 *memory, u32 bytes, u32 sectors, u32 now_ms);
void xo_disk_ahead_turn(u32 now_ms);
void xo_disk_ahead_stop(void);
void xo_disk_ahead_counts(struct xo_disk_ahead *out);
/* V1.82.0 (the user's "si on rip un CD audio il faut créer un dossier avec le nom de l'album et le titre des
 * tracks"): the album's name, given with the titles (Latin-1; 0 or "": none); forgotten with them. A whole CD
 * copied then goes into a folder of that name ("Album (2)" when it is taken), each track as "01 Its title.wav".
 * xo_disk_album_folder: the folder's name as it will be made ("": none known, "CD 01" as before). */
void xo_disk_album(const char *album);
const char *xo_disk_album_folder(void);
/* A title as a file's or folder's name: accented letters without their accent, the signs neither disk takes
 * left out, at most `room` - 1 bytes; "" when nothing is left. */
void xo_disk_title_name(const char *title, char *out, u32 room);
/* V1.82.0: the head a track copied as WAV gets, its titles in it (kernel/main.c, include/cdinfo.h): its bytes,
 * *head set; 0 for the plain head of XO_DISK_WAV_HEADER bytes. */
typedef u32 (*xo_disk_head_maker)(u32 track, const u8 **head);
void xo_disk_copy_heads(xo_disk_head_maker make);

/* Deleting a file or an empty folder, and moving a file to another folder,
 * inside XENONOS (M97, the writer's own of M96): an XO_FATXW_* code and the
 * sectors written. Called only after the confirmation on screen. */
#define XO_DISK_PROGRAM_OPEN 102u       /* A program is open: nothing done. */
u32 xo_disk_delete(const char *path, u32 *written);
u32 xo_disk_move(const char *path, const char *folder, u32 *written);
/* M109: renaming a file or a folder inside XENONOS, `name` its new name
 * alone. The same gate, after the confirmation on screen. */
u32 xo_disk_rename(const char *path, const char *name, u32 *written);
/* M110: a folder inside XENONOS and everything in it: counted and checked
 * first (read only, the gate closed), then deleted entry by entry behind
 * the gate, `tick` after each (B stops it between two: XO_FATXW_STOPPED).
 * `deleted`: the entries deleted, the folder included. */
u32 xo_disk_survey(const char *path, u32 *files, u32 *folders, u32 *kilobytes);
u32 xo_disk_delete_tree(const char *path, xo_disk_tick tick, u32 *deleted, u32 *written);
/* The folders of XENONOS on the hard disk, read only (M97): XENONOS itself
 * first, then the folders directly inside it, `most` in all at most. While
 * the key is shown, the hard disk is read aside. 0: XENONOS not read. */
#define XO_DISK_FOLDERS_MOST 12u

/* V1.8.0 (the user's request): an empty folder inside XENONOS ("XENONOS/..."). */
u32 xo_disk_new_folder(const char *path, u32 stamp, u32 *written);
/* V1.8.0: several files (or every track of the CD into a new folder "CD
 * NN"), a name already taken becoming "name (2)"; see kernel/disk.c. */
#define XO_DISK_MANY_PATH 160u
struct xo_disk_many {
    u32 total, index, done, renamed, written, stopped, code;
    char made[XO_DISK_COPY_NAME];       /* The CD's new folder: "CD 01", or its album's name (V1.82.0). */
};
u32 xo_disk_copy_many(const struct xo_fat_entry *list, u32 count, const char *folder, u32 rip, u32 stamp,
                      xo_disk_tick tick, struct xo_disk_many *r);
u32 xo_disk_home_folders(struct xo_fat_entry *out, u32 most);

/* V1.31.0 (the user's decision, "Oui, continue"): the same commands on the USB key (kernel/fat_write.c). While
 * the key is shown, xo_disk_delete, _move, _rename, _new_folder, _survey and _delete_tree write on it, `path` from
 * its root ("Games/A/b.nes", "" the root itself); while the hard disk is shown, xo_disk_copy and
 * xo_disk_copy_many copy its files onto the key (`folder` from the key's root, "" the root; 0: by its kind,
 * xo_disk_copy_folder). Nothing protected is ever touched (xo_fatw_protected). The key's root first (its
 * cluster 0, named "CLE USB"), then the folders directly at its root that are not protected, `most` in all at
 * most; 0: the key not read. */
#define XO_DISK_COPY_HARD_ERROR 103u    /* The hard disk could not be read: everything given back. */
u32 xo_disk_key_folders(struct xo_fat_entry *out, u32 most);
/* 1 when a key is plugged in and its FAT32 volume read (the copy onto it is offered). */
u32 xo_disk_key_ready(void);
/* V1.47.0 (lot 5): the write commands given to the hard disk since power-on, counted, so that the kernel knows
 * when the last one was: the disk is given no command to empty its cache (none was ever sent), it is left
 * alone for 30 seconds before the console is switched off from the menu. */
u32 xo_disk_hard_writes(void);
/* V1.31.1: since power-on, the WRITE (10) commands sent to the key by its writer, those of them by runs (left
 * in the key's cache), and the SYNCHRONIZE CACHE commands (each single write has its own). For the journal. */
void xo_disk_key_counts(u32 *out);
/* V1.32.0: a file of the key written whole in place of the one there (the favourites, a game's state): the
 * folder `folder` (made when it is not there; its parent must be), then `name` + ".new" written (`data`, `bytes`:
 * read back over itself), the old `name` deleted, the new one renamed `name`. A cut leaves the old file, or the
 * new one under its ".new" name (readers take it when `name` is missing). Through the key's writer: nothing
 * protected. An XO_FATXW_* code; the sectors written. */
u32 xo_disk_key_replace(const char *folder, const char *name, u8 *data, u32 bytes, u32 stamp, u32 *written);
/* V1.87.0: a signed update's kernel: the old one (`old`) kept as NOYAU-ANCIEN.ELF, the new one as NOYAU.ELF. */
u32 xo_disk_key_new_kernel(u8 *old, u32 old_bytes, u8 *data, u32 bytes, u32 stamp, u32 *written);
/* V1.87.0: a folder of the key made when it is not there (its parent must be); XO_FATXW_OK when it is there. */
u32 xo_disk_key_folder(const char *path, u32 stamp);
/* V1.51.1: the sectors the key's writer (its own doors above) has written since power-on: a folder or a file of
 * the key changed when it moves (the saves rewritten in place, xo_disk_write, do not count). */
u32 xo_disk_key_writes(void);
/* 1 when an entry of the key, by its path from the root, may be changed (nothing protected). */
u32 xo_disk_key_changeable(const char *path);

/* The reading speed of the disc in the drive (M98): `file` read from its
 * start, `most` bytes at most, `per_command` sectors a READ (1, or up to
 * XO_DVD_RUN); nothing kept, nothing written. An XO_DVD_* code, the bytes
 * read, and whether `tick` stopped it. */
u32 xo_disk_measure(const struct xo_fat_entry *file, u32 per_command, u32 most, xo_disk_tick tick,
                    u32 *read, u32 *stopped);
/* M99: the drive asked for its highest read speed, on a data disc only; an
 * XO_DVD_* code (refused off a data disc). */
u32 xo_disk_disc_speed(void);

#endif
