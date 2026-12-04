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

/* Read-only browser for the USB key: folders, file sizes, and the text of
 * a file, page by page. */
void xo_files_open(void);
/* The same browser on the disc in the drive (docs/DISQUE.md). Reading a
 * disc that has just been closed in can take about ten seconds. */
void xo_files_open_disc(void);
/* The same browser on the internal hard disk, read only (docs/DISQUE-DUR.md). */
void xo_files_open_hard(void);
/* Returns 1 when the user left the browser (BACK at the top level), 2 when
 * the user confirmed the launch of the selected program, 3 when the user
 * opened a picture (BMP, PNG, JPEG) that the caller should display, 4 when
 * the user chose a track of an audio CD that the caller should play, 5 for
 * a sound file (.WAV) to play, 6 when the user confirmed the creation of
 * the folder XENONOS on the hard disk (M88): the caller writes it, then
 * calls xo_files_after_home. */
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
       XO_FILES_SOUND_UNSUPPORTED, XO_FILES_TOO_BIG };
void xo_files_after_picture(u32 problem);

#endif
