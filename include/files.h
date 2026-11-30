#ifndef XENONOS_FILES_H
#define XENONOS_FILES_H
#include "fat.h"

/* Keys understood by the file browser; each call passes new presses only. */
#define XO_KEY_UP 1u
#define XO_KEY_DOWN 2u
#define XO_KEY_OK 4u
#define XO_KEY_BACK 8u

/* Read-only browser for the USB key: folders, file sizes, start of a file. */
void xo_files_open(void);
/* The same browser on the disc in the drive (docs/DISQUE.md). Reading a
 * disc that has just been closed in can take about ten seconds. */
void xo_files_open_disc(void);
/* Returns 1 when the user left the browser (BACK at the top level), 2 when
 * the user confirmed the launch of the selected program, 3 when the user
 * opened a picture (.BMP) that the caller should display. */
u32 xo_files_input(u32 keys);
/* After xo_files_input returned 2: the program file and its folder. */
const struct xo_fat_entry *xo_files_selected(void);
u32 xo_files_directory(void);
/* Shows the outcome: failed != 0 with an XO_APP_* code, else the value the
 * program returned (0xffffffff: stopped from the pad). */
void xo_files_resume(u32 failed, u32 code);
/* After a picture: back to the list, or a message when `problem` is an
 * XO_IMAGE_* error code. */
void xo_files_after_picture(u32 problem);

#endif
