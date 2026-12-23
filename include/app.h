#ifndef XENONOS_APP_H
#define XENONOS_APP_H
#include "fat.h"
#include "xo_app.h"

enum {
    XO_APP_OK, XO_APP_BAD_ARGUMENT, XO_APP_NOT_PROGRAM, XO_APP_BAD_FORMAT,
    XO_APP_BAD_ADDRESS, XO_APP_BAD_HEADER, XO_APP_BAD_VERSION, XO_APP_READ_ERROR,
    XO_APP_NOT_ALONE        /* All rights, while another program is open: it only runs alone. */
};

/* Where a program's 4 MiB are in memory. The first one's are where they are
 * linked (XO_APP_BASE). The second one's are elsewhere, which only a
 * program without rights can do: translation shows it its memory at the
 * same addresses as the first one's. 0 for no such program. */
#define XO_APP_SECOND 0x01a00000u
u32 xo_app_base(u32 program);

/* Platform hooks. xo_app_memory returns where program memory at `address`
 * can be written: the address itself on the console, a buffer on the PC. */
u8 *xo_app_memory(u32 address, u32 bytes);
void xo_flush_code(u32 address, u32 bytes);

/* Checks a program file completely, then copies it into the program area.
 * Nothing is written anywhere unless every check passed, and never outside
 * the program's own area but its stack (XO_APP_STACK_BYTES, the last ones).
 * Returns an XO_APP_* code; on success *entry is the address of the
 * program's main function, as the program sees it. */
u32 xo_app_load(struct xo_fat *, const struct xo_fat_entry *file, u32 program, u32 *entry);
/* How many tasks the program loaded last there asks for: XO_TASKS_MOST at
 * most, 0 for one with all rights. */
u32 xo_app_tasks(u32 program);
/* V1.20.0: the version of the services it needs (its header's second word). */
u32 xo_app_needs(u32 program);
/* Finds a file by name (ASCII, case ignored) in a folder. Returns 0 when found. */
/* V1.22.0 (the user's "un dossier APP (tous les .XOA)"): the folder APP at
 * the key's root, where programs are looked for first; 1 and its cluster
 * when it is there. Then a program by its name, in APP, else at the root:
 * 0 when found, its folder in *directory (as xo_app_find). */
#define XO_APP_FOLDER "APP"
/* V1.26.0 (the user's "pour le dossier Games il faudra un nouvel onglet Jeux", 8 December 2026): the key's
 * folder of games, one folder a game inside it (the game's program and its save side by side). */
#define XO_GAMES_FOLDER "GAMES"
/* V1.22.0 (the user's "si possible un picto des programmes"): a program's
 * pictogram and the name it gives itself, from its file's section
 * ".xo_icone" (made by scripts/make_icones.py, never loaded): "XOIC",
 * version 1, the sides 96 and 40 (the cards' pictograms' own), 0, its name
 * (XO_APP_ICON_LABEL bytes, Latin-1, ended by 0), then the two pictograms
 * in 16 levels, two points a byte. Read from the key into `out`
 * (XO_APP_ICON_BYTES): 1 when it is there and well made. */
#define XO_APP_ICON_LABEL 24u
#define XO_APP_ICON_BYTES (8u + XO_APP_ICON_LABEL + 96u * 96u / 2u + 40u * 40u / 2u)
u32 xo_app_icon(struct xo_fat *, const struct xo_fat_entry *file, u8 *out);
u32 xo_app_folder(struct xo_fat *, u32 *cluster);
/* V1.86.0 (the user's "Dossier XENONOS"): the key's system in XENONOS, a folder each: Programmes (the .XOA and
 * their files), Emulateurs (a folder a console), BIOS, Themes, Langues, Systeme (INTERFACE.DAT, the "Reprendre"
 * list), Sauvegardes (the .SAV). xo_place: that folder, else where it was before (APP; APP\Emulator; APP\Themes;
 * APP\Langues; the root for the saves): 1 and its cluster when there is one. xo_place_new: the new one only. */
#define XO_HOME_FOLDER "XENONOS"
enum { XO_PLACE_PROGRAMS, XO_PLACE_EMULATORS, XO_PLACE_BIOS, XO_PLACE_THEMES, XO_PLACE_LANGUAGES, XO_PLACE_SYSTEM,
       XO_PLACE_SAVES, XO_PLACES };
u32 xo_place(struct xo_fat *, u32 which, u32 *cluster);
u32 xo_place_new(struct xo_fat *, u32 which, u32 *cluster);
/* V1.26.0: the folder `name` (any case) of the folder `parent` (0: the root); 1 when it is there. */
u32 xo_app_folder_in(struct xo_fat *, u32 parent, const char *name, u32 *cluster);
u32 xo_app_locate(struct xo_fat *, const char *name, struct xo_fat_entry *out, u32 *directory);
u32 xo_app_find(struct xo_fat *, u32 directory_cluster, const char *name,
                struct xo_fat_entry *out);
/* 1 when the name ends with ".XOA", the extension of XenonOS programs. */
u32 xo_app_is_program(const char *name);

#endif
