#ifndef XENONOS_FILES_H
#define XENONOS_FILES_H
#include "fat.h"

/* Keys understood by the file browser; each call passes new presses only. */
#define XO_KEY_UP 1u
#define XO_KEY_DOWN 2u
#define XO_KEY_OK 4u
#define XO_KEY_BACK 8u
#define XO_KEY_PREVIOUS 16u      /* Pages of a text. */
#define XO_KEY_NEXT 32u
#define XO_KEY_MAKE 64u         /* Y: the folder XENONOS on the hard disk (M88). */
#define XO_KEY_FOLDERS 128u     /* X: the four folders inside it (M90); another folder for a copy (M97). */
#define XO_KEY_MENU 256u        /* START: delete or move, inside XENONOS on the hard disk (M97). */
#define XO_KEY_MARK 512u        /* V1.8.0, RB: a file marked to be copied with others, or not any more. */
#define XO_KEY_MARK_ALL 1024u   /* V1.8.0, LB: every file of the folder marked, or none. */
#define XO_KEY_NEW 2048u        /* V1.8.0, BACK: a new folder, inside XENONOS on the hard disk. */

/* Read-only browser for the USB key: folders, file sizes, and the text of
 * a file, page by page. */
void xo_files_open(void);
/* The same browser on the disc in the drive (docs/DISQUE.md). Reading a
 * disc that has just been closed in can take about ten seconds. */
void xo_files_open_disc(void);
/* V1.82.0: the disc shown is a PlayStation's, to play (kernel/disk.c, xo_disk_playstation). */
u32 xo_files_disc_game(void);
/* V1.80.0: the audio CD's tracks were named: its list shown again where it was (1), if it is on the screen. */
u32 xo_files_names_changed(void);
/* The same browser on the internal hard disk, read only (docs/DISQUE-DUR.md). */
void xo_files_open_hard(void);
void xo_files_open_nas(void);                   /* V1.36.0: the network drive (read only). */
/* V1.39.0: the network drive's search (X): what was typed last, "" when none; the words typed (0: the
 * keyboard let go), the folder shown again with only what holds each word. */
const char *xo_files_search_text(void);
void xo_files_search(const char *typed);
/* M124: the browser on the key at its root's program `name`, its launch
 * already asked; 1 when found, else 0 (the root's list is shown). */
u32 xo_files_open_program(const char *name);
/* V1.26.0: the same for a game: the program `name` of the folder `folder` of the key's folder Games. */
u32 xo_files_open_game(const char *folder, const char *name);
/* V1.77.0 ("Reprendre": a film, a sound): the folders shown, from the volume's top, separated by '/' ("" at the
 * top): 1 when they fit `room`. And the browser on `source` (XO_DISK_*) in those folders, the file `name` chosen:
 * 1 when it is there (xo_files_selected is that file: the caller plays it), else 0 and the folder reached is shown.
 * B goes back to the section either way. */
u32 xo_files_path(char *out, u32 room);
u32 xo_files_open_file(u32 source, const char *path, const char *name);
/* V1.27.0: 1 when the browser was opened by a section's card (B goes back to the section). */
u32 xo_files_direct(void);
/* M125: the browser on the hard disk's XENONOS/`name` (Multimédia), B there
 * leaving it; 1 when shown, else the disk's problem or a page saying the
 * folder is not there yet (B leaves it too). */
u32 xo_files_open_hard_folder(const char *name);
/* V1.28.0: Multimédia's kind (0 images, 1 music, 2 videos): where it is (1 the hard disk's XENONOS folder,
 * 2 the key's root, both or none), and opened there (B leaves the browser). */
u32 xo_files_media_places(u32 kind);
u32 xo_files_open_media(u32 kind, u32 place);
/* Returns 1 when the user left the browser (BACK at the top level), 2 when
 * the user confirmed the launch of the selected program, 3 when the user
 * opened a picture (BMP, PNG, JPEG) that the caller should display, 4 when
 * the user chose a track of an audio CD that the caller should play, 5 for
 * a sound file (.WAV) to play, 6 when the user confirmed the creation of
 * the folder XENONOS on the hard disk (M88): the caller writes it, then
 * calls xo_files_after_home. V1.39.0: 20 when X asks, on the network
 * drive, for the words to look for (xo_files_search). */
u32 xo_files_input(u32 keys);
/* The outcome of that creation: an XO_FATXW_* code and the sectors written. */
void xo_files_after_home(u32 code, u32 written);
/* 7 (M89): the user confirmed the file BONJOUR.TXT inside XENONOS; the
 * caller writes it and reads it back (`same`: read back as written). */
void xo_files_after_note(u32 code, u32 written, u32 same);
/* 8 (M90): the user confirmed the four folders IMAGES, MUSIQUE, VIDEOS and
 * TEXTES inside XENONOS; the caller writes those not there yet. */
void xo_files_after_folders(u32 code, u32 written, u32 made, u32 already);
/* 9 (M92): the user confirmed the copy of the selected file of the USB key
 * to the hard disk (xo_files_selected); the caller copies it. */
void xo_files_after_copy(u32 code, u32 written, u32 stopped);
/* The folder the selected file of the key is copied in (M97): the one
 * chosen with X, else the folder of its kind ("" for XENONOS itself). */
const char *xo_files_copy_folder(void);
/* 10 (M97): the user confirmed deleting the entry xo_files_target names
 * (XENONOS/...); 11: moving it to the folder xo_files_destination names.
 * 0 when nothing is confirmed. */
const char *xo_files_target(void);
const char *xo_files_destination(void);
void xo_files_after_delete(u32 code, u32 written);
void xo_files_after_move(u32 code, u32 written);
/* 13 (M109): RENOMMER chosen; the keyboard is open on the entry's name and
 * the menu types in it, then calls xo_files_named (1: typed, 0: cancelled),
 * which takes the text, erases the keyboard and draws the confirmation.
 * 14: the user confirmed renaming the entry xo_files_target names to
 * xo_files_new_name (a name alone). */
void xo_files_named(u32 done);
const char *xo_files_new_name(void);
void xo_files_after_rename(u32 code, u32 written);
/* 15 (M110): the user confirmed deleting the folder xo_files_target names
 * and everything in it, counted and checked when the confirmation was
 * drawn; xo_files_erase_total: the entries, the folder included. */
u32 xo_files_erase_total(void);
void xo_files_after_delete_all(u32 code, u32 written, u32 deleted);
/* 12 (M98): X on a file of a data disc; the caller measures the reading
 * (xo_files_selected): since M99 a pass at the drive's own speed, then one
 * after asking for its highest. */
struct xo_files_measure {
    u32 code, stopped;              /* XO_DVD_* of the reads; stopped with B. */
    u32 speed;                      /* XO_DVD_* of the speed asked; 0xffffffff: not asked. */
    u32 bytes[2], ms[2], pauses[2]; /* Per pass. */
};
void xo_files_after_measure(const struct xo_files_measure *m);
/* M100: called by the main loop, never from inside a read: when the tray
 * moved while the disc's page is shown, says so, then reads the disc again
 * from its root once the tray has been still. 1 when it drew. */
u32 xo_files_watch(u32 now_ms);
/* After xo_files_input returned 2: the program file and its folder. */
const struct xo_fat_entry *xo_files_selected(void);
u32 xo_files_directory(void);
/* Shows the outcome for the program `name` (0: the one selected): failed
 * != 0 with an XO_APP_* code, else the value the program returned
 * (0xffffffff: stopped from the pad), or XO_FILES_WAITING: it waits behind. */
#define XO_FILES_WAITING 0xfffffff9u
void xo_files_resume(const char *name, u32 failed, u32 code);
/* After a picture or a sound: back to the list, or a message when
 * `problem` is an XO_IMAGE_* error code or one of these. */
enum { XO_FILES_PICTURE_UNSUPPORTED = 7, XO_FILES_PICTURE_MEMORY, XO_FILES_SOUND_BAD,
       XO_FILES_SOUND_UNSUPPORTED, XO_FILES_TOO_BIG, XO_FILES_NO_MEMORY, XO_FILES_NO_PLAYER,
       XO_FILES_NO_VIDEO_PLAYER, XO_FILES_PLAYER_BUSY,        /* V1.19.0 */
       XO_FILES_DVD_PROTECTED, XO_FILES_DVD_UNREADABLE };    /* V1.40.0: a DVD's film refused. */
void xo_files_after_picture(u32 problem);
/* V1.17.0: 1 for a sound LECTEUR.XOA plays (MP3, AAC, FLAC, OGG, AIFF, WAV...). */
u32 xo_files_playable(const char *name);
/* V1.19.0: 1 for a film VIDEO.XOA plays (MP4, MKV, WEBM, AVI, MOV, MPG, TS...). */
u32 xo_files_watchable(const char *name);

/* V1.8.0: what a copy takes: the marked files (and whether it is the whole
 * CD), else the file under the cursor; their number, 0 when none. The
 * folder chosen with X: 0 when none (each file by its kind), "" for
 * XENONOS itself. */
struct xo_disk_many;
u32 xo_files_copy_list(const struct xo_fat_entry **list, u32 *rip);
const char *xo_files_copy_destination(void);
void xo_files_after_copy_many(const struct xo_disk_many *r);
/* V1.8.0: a new folder made. */
const char *xo_files_new_folder(void);
void xo_files_after_new_folder(u32 code, u32 written);

#endif
