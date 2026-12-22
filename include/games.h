#ifndef XENONOS_GAMES_H
#define XENONOS_GAMES_H
#include "xenonos.h"
#include "fat.h"

/* V1.26.0 (the user's decision of 8 December 2026: "si dans un dossier Games\Emulator il y a des ROM, elles
 * s'affichent dans le nouvel onglet Jeux"): the consoles of the key's folder Games\Emulator\<maker>\<console>,
 * their games, the cards a scraping tool wrote beside them (gamelist.xml, EmulationStation's way), and a game
 * taken out of its .zip. kernel/games.c, pure: it reads the key through `struct xo_fat` and memory it is
 * given, and touches no device. Every file read here is untrusted: nothing is read or written past what it
 * was given, whatever the file says. Texts are Latin-1 (the interface's letters). */

/* ---- the consoles ---- */
#define XO_GAMES_EXTENSIONS 4u
struct xo_console_kind {
    const char *folder;                         /* The folder's name (any case). */
    const char *label;                          /* As the interface says it. */
    const char *extension[XO_GAMES_EXTENSIONS]; /* Its games' own (".nes"); a .zip holding one counts too. */
    const char *emulator;                       /* The program that plays them, or 0 (none yet). */
};
/* The kind of the console whose folder is `folder`, or 0 when it is not one XenonOS knows. */
const struct xo_console_kind *xo_games_kind(const char *folder);
/* 1 when `name` is a game of that console: one of its extensions, or .zip. */
u32 xo_games_is_game(const struct xo_console_kind *kind, const char *name);
u32 xo_games_is_zip(const char *name);

#define XO_GAMES_CONSOLES 16u
struct xo_console {
    const struct xo_console_kind *kind;         /* 0: a folder of games XenonOS does not know. */
    char folder[XO_FAT_NAME_BYTES], maker[XO_FAT_NAME_BYTES];
    u32 cluster, games;                         /* Its folder; how many games (XO_GAMES_MOST at most). */
};
/* The folders of `emulator` (the cluster of Games\Emulator) two levels down (a maker, then its consoles)
 * that hold at least one game; at most `most`. Folders of a kind XenonOS does not know count with the
 * extensions of none: only their .zip. Their number. */
u32 xo_games_consoles(struct xo_fat *fs, u32 emulator, struct xo_console *out, u32 most);

/* ---- the games of a console ---- */
#define XO_GAMES_MOST 2048u
#define XO_GAMES_LABEL 64u
struct xo_game {
    char file[XO_FAT_NAME_BYTES];               /* As the key lists it (long names cut at 63, '?' past ASCII). */
    char label[XO_GAMES_LABEL];                 /* What the interface shows: its card's name, else the file's. */
    u32 cluster, size;
    u32 card;                                   /* Its card's number + 1; 0: none. */
};
/* The games of the folder `folder`, at most `most`, their labels made from their names. */
u32 xo_games_list(struct xo_fat *fs, u32 folder, const struct xo_console_kind *kind, struct xo_game *out, u32 most);
/* A file's name as a title: no extension, nothing between brackets or parentheses, spaces tidied. */
void xo_games_title(const char *file, char *out, u32 room);
/* In label order (Latin-1, accents and case put aside), the same labels keeping their order. */
void xo_games_sort(struct xo_game *games, u32 count);
/* Upper case, plain ASCII, as the text screen writes it. */
void xo_games_plain(const char *latin1, char *out, u32 room);
/* V1.34.0: 1 when `label` holds every word of `query` (words apart by spaces), the case and the accents aside
 * (as xo_games_plain); an empty query holds nothing to find: 1. Both Latin-1, 63 characters looked at. */
u32 xo_games_match(const char *label, const char *query);

/* ---- the cards (gamelist.xml) ---- */
enum { XO_CARD_PATH, XO_CARD_NAME, XO_CARD_DESC, XO_CARD_IMAGE, XO_CARD_DATE, XO_CARD_GENRE, XO_CARD_PLAYERS,
       XO_CARD_DEVELOPER, XO_CARD_PUBLISHER, XO_CARD_FIELDS };
struct xo_card {
    u32 at[XO_CARD_FIELDS], length[XO_CARD_FIELDS];     /* Each field's text in the file; length 0: none. */
};
/* The <game> entries of a gamelist.xml held in memory, at most `most`: where each field's text lies. */
u32 xo_cards_index(const u8 *xml, u32 bytes, struct xo_card *out, u32 most);
/* A field as Latin-1 text: entities and UTF-8 decoded, a code past Latin-1 written as near as it goes
 * ('?' else), control characters but the line's end left out. Its length. */
u32 xo_cards_text(const u8 *xml, u32 bytes, const struct xo_card *card, u32 field, char *out, u32 room);
/* Each game given the card whose path names its file (the key's way of writing names, cut at 63); the
 * games with one take its name as their label. How many have one. */
u32 xo_cards_match(const u8 *xml, u32 bytes, const struct xo_card *cards, u32 count, struct xo_game *games,
                   u32 games_count);
/* V1.27.0: a card's picture (<image>, "./images/x.png") as the folders and the file to go through from the
 * console's folder, each as the key writes names (cut at 63, '?' past ASCII): "." and empty pieces left out;
 * ".." or more than `most` pieces refused. Their number (0: none, or refused). */
#define XO_CARD_IMAGE_PARTS 4u
u32 xo_cards_image(const u8 *xml, u32 bytes, const struct xo_card *card, char parts[][XO_FAT_NAME_BYTES], u32 most);

/* ---- V1.27.0: a game's picture, at the size it is shown ---- */
/* The size a `width` x `height` picture takes in a room of `room_w` x `room_h`: its proportions kept;
 * a larger one reduced to fit, a smaller one enlarged a whole number of times (two, three...) while it fits. */
void xo_games_fit(u32 width, u32 height, u32 room_w, u32 room_h, u32 *out_w, u32 *out_h);
/* `from` (`width` x `height` words, 0x00RRGGBB) made `out_w` x `out_h` into `out`: each point the average of
 * the points it covers (the nearest one when it covers less than one). Refused (0) when a side is 0 or
 * more than 4096, or the picture holds more than 4 million points. 1 when done. */
u32 xo_games_scale(const u32 *from, u32 width, u32 height, u32 *out, u32 out_w, u32 out_h);
/* V1.33.0: the same for a logo whose points say how transparent they are (their top byte, xo_png_transparency):
 * each colour weighed by how much of it shows, the transparency averaged too. */
u32 xo_games_scale_clear(const u32 *from, u32 width, u32 height, u32 *out, u32 out_w, u32 out_h);
/* V1.80.0: a picture made to fill out_w x out_h, what is past its sides cut off evenly (a tile's), each point
 * the mean of those it covers, its corners rounded by `radius` (their transparency in the top byte). 1 when made. */
u32 xo_games_cover(const u32 *from, u32 width, u32 height, u32 *out, u32 out_w, u32 out_h, u32 radius);

/* A text cut into lines of `width` characters at most, at spaces where it can: each line's start and
 * length; `most` lines at most (the last ending "..." when the text goes on). Their number. */
u32 xo_games_wrap(const char *text, u32 width, u32 *start, u32 *length, u32 most, u32 *cut);

/* ---- a game in its .zip ---- */
enum { XO_ZIP_OK, XO_ZIP_NOT_ZIP, XO_ZIP_NONE, XO_ZIP_TOO_LARGE, XO_ZIP_UNSUPPORTED, XO_ZIP_BAD, XO_ZIP_CRC };
struct xo_zip_member {
    u32 method, at, packed, size, crc;          /* 0 stored, 8 deflated; where its data starts. */
    char name[XO_FAT_NAME_BYTES];
};
/* The first member of `zip` (the whole file in memory) whose name ends with one of the console's
 * extensions (its central directory, not the local headers). */
u32 xo_zip_find(const u8 *zip, u32 bytes, const struct xo_console_kind *kind, struct xo_zip_member *out);
/* That member into `out` (`room` bytes), its CRC-32 checked. */
u32 xo_zip_extract(const u8 *zip, u32 bytes, const struct xo_zip_member *m, u8 *out, u32 room);
u32 xo_crc32(const u8 *data, u32 bytes);

/* ---- V1.32.0 (the user's "mettre des jeux en favoris"): the favourites, a text file of the key ----
 * A line a game: its console's folder from Games ("Emulator/Nintendo/Nes"), '|', its file, '|', its label (Latin-1),
 * then a line's end (CR LF, or LF). Every line read is checked: a field empty (the label may be), too long, holding
 * a control character or a '|' more, and the line is left out; XO_FAVORITES_MOST at most. Written the same way. */
#define XO_FAVORITES_MOST 64u
#define XO_FAVORITE_PLACE 160u
struct xo_favorite {
    char place[XO_FAVORITE_PLACE];
    char file[XO_FAT_NAME_BYTES];
    char label[XO_GAMES_LABEL];
};
u32 xo_favorites_read(const u8 *text, u32 bytes, struct xo_favorite *out, u32 most);
/* The list as the file holds it, into `out` (`room` bytes): its length, 0 when it does not fit. */
u32 xo_favorites_write(const struct xo_favorite *list, u32 count, u8 *out, u32 room);

/* ---- V1.77.0 (the draft "Arc", its row "Reprendre": "les films et la musique", after the games of V1.76.0) ----
 * What was played last, the latest first, of every kind: a game (its console's place and its file, as a favourite),
 * a film or a sound (the volume it is on, its folders from that volume's top, its file, its size). Kept in the
 * key's APP\DERNIERS.TXT, a line each:
 *     J|place|file|label
 *     F|source|size|folders|file          (a film; "M": a sound; `source`: 0 the key, 2 the hard disk, 3 the network)
 * A line that says anything else is passed over. The folders are separated by '/'; "" is the volume's top. */
enum { XO_RECENT_GAME = 1, XO_RECENT_FILM, XO_RECENT_MUSIC };
struct xo_recent {
    u32 kind, source, size;
    char place[XO_FAVORITE_PLACE];
    char file[XO_FAT_NAME_BYTES];
    char label[XO_GAMES_LABEL];
};
u32 xo_recents_read(const u8 *text, u32 bytes, struct xo_recent *out, u32 most);
/* The list as the file holds it, into `out` (`room` bytes): its length, 0 when it does not fit. */
u32 xo_recents_write(const struct xo_recent *list, u32 count, u8 *out, u32 room);
/* `fresh` goes to the head of the list (`count` of `most`): the same thing already there moves up, the last one
 * leaves when the list is full. The new count; 0xffffffff when it was the head already (nothing to write). */
u32 xo_recents_note(struct xo_recent *list, u32 count, u32 most, const struct xo_recent *fresh);
/* How far a film was left, from the film player's own save (apps/video/reprise.c: "XVR1", how many, then for each
 * film a sum of its name, its size, the second it was left at and its length in seconds, as the console writes
 * them: the high byte first): thousandths of the film; 0 when it is not there or its length is not known. */
u32 xo_film_part(const u8 *save, u32 bytes, const char *name, u32 size);

/* V1.32.0: the name of a game's file of the key's writer (its state, its battery memory): the game's file name
 * without its extension, every sign the key's writer does not write made '_', 48 characters at most, nothing
 * ending with a space or a dot, then `ending` (".sta"). "jeu" for a name left empty. */
void xo_games_save_name(const char *file, const char *ending, char *out, u32 room);
/* V1.83.0: a PlayStation disc's own number, from its SYSTEM.CNF (`text`, `length` bytes): the file its BOOT line
 * starts ("BOOT = cdrom:\SLES_123.45;1"), written "SLES-12345" (the number every copy of that game shares), or for
 * another name its letters, digits, '-' and '_' (a dot made '-'). Its length, 0 when there is none (no BOOT line, a
 * name of another sign, or longer than 32). `room`: 33 at least. */
u32 xo_games_disc_number(const char *text, u32 length, char *out, u32 room);

/* ---- V1.72.0 (the user's "pour tous les émulateurs, dans le menu Réglages, ajouter une section pour les émulateurs
 * avec divers réglages et surtout le mapping des touches", 16 December 2026): Réglages › Émulateurs ----
 * For each console that has an emulator: which key of the pad is each of the console's buttons, how large its
 * picture is shown, smoothed or not. The kernel does it all between the pad and the emulator, and between the
 * emulator and the screen: no emulator has to know, none is built again.
 *
 * The keys. An emulator reads the pad's own keys and gives each a button of its console, its own way: that way
 * is written here for each console (`native`, and `also` when it reads other keys for the same button), from the
 * emulators' sources. When the keys asked for are the emulator's own, the pad is given untouched. Otherwise every
 * key of the pad an emulator's button reads, or that was chosen for one, is taken out of the pad's state, and
 * each button whose chosen key is held is given as its native key: the emulator sees the pad the user means.
 * The cross, the sticks and the guide button are never changed. `usual` is what XenonOS asks for at first: the
 * emulator's own way but for the Super Nintendo, whose four buttons are laid as on its own pad (B below, A on the
 * right, Y on the left, X above).
 *
 * The picture: as the emulator asks, in whole points (the largest whole number of times that fits), as a 4:3
 * screen as high as the image, or the whole image; smoothed as the emulator asks, never, or always. */
enum { XO_PADKEY_A, XO_PADKEY_B, XO_PADKEY_X, XO_PADKEY_Y, XO_PADKEY_LB, XO_PADKEY_RB, XO_PADKEY_LT, XO_PADKEY_RT, XO_PADKEY_BACK, XO_PADKEY_START,
       XO_PADKEY_LS, XO_PADKEY_RS, XO_PADKEY_SOURCES };
#define XO_EMU_KEYS 8u                          /* A console's buttons, at most (the cross apart). */
#define XO_EMU_MOST 8u                          /* Consoles with settings, at most. */
#define XO_EMU_ALSO_LT 0x10000u                 /* In `also`, beside the pad's bits: the left trigger, the right one. */
#define XO_EMU_ALSO_RT 0x20000u
#define XO_EMU_TRIGGER 100u                     /* A trigger held: beyond this (0 to 255). */
enum { XO_EMU_IMAGE_OWN, XO_EMU_IMAGE_WHOLE, XO_EMU_IMAGE_4_3, XO_EMU_IMAGE_FULL, XO_EMU_IMAGES };
enum { XO_EMU_SMOOTH_OWN, XO_EMU_SMOOTH_NO, XO_EMU_SMOOTH_YES, XO_EMU_SMOOTHS };
struct xo_emu_key {
    const char *text, *label;                   /* The console's button: on the text screen, drawn (Latin-1). */
    u8 native, usual;                           /* XO_PADKEY_*: the key its emulator reads for it; the one asked at first. */
    u32 also;                                   /* The other keys its emulator reads for it too (XO_PAD_*, XO_EMU_ALSO_*). */
};
struct xo_emu_console {
    const char *folder;                         /* Its kind's folder, as kinds[] of kernel/games.c says it. */
    u8 keys;
    struct xo_emu_key key[XO_EMU_KEYS];
};
struct xo_emu_settings {
    u8 image, smooth;                           /* XO_EMU_IMAGE_*, XO_EMU_SMOOTH_*. */
    u8 key[XO_EMU_KEYS];                        /* For each of the console's buttons, the pad's key: XO_PADKEY_*. */
};
struct xo_pad_state;
u32 xo_emu_count(void);
const struct xo_emu_console *xo_emu_console(u32 index);
const struct xo_console_kind *xo_emu_kind(u32 index);              /* Its name, as the interface says it. */
u32 xo_emu_of(const struct xo_console_kind *kind);                  /* Its number + 1; 0: a console without settings. */
const char *xo_emu_source_text(u32 source);                         /* "A", "LB", "LT", "BACK"...: both screens' way. */
const char *xo_emu_source_label(u32 source);
void xo_emu_usual(u32 index, struct xo_emu_settings *s);            /* As at first. */
u32 xo_emu_plain(u32 index, const struct xo_emu_settings *s);       /* 1: the keys are the emulator's own. */
u32 xo_emu_changed(u32 index, const struct xo_emu_settings *s);     /* 1: something differs from the first settings. */
/* The pad as the console's emulator must see it (untouched when the keys are its own). */
void xo_emu_pad(u32 index, const struct xo_emu_settings *s, struct xo_pad_state *pad);
/* A picture `width` x `height` asked to be shown `*shown_width` x `*shown_height` (`*sharp`: not smoothed) on an
 * image `screen_width` x `screen_height`: how it is shown instead, never larger than the image. */
void xo_emu_picture(const struct xo_emu_settings *s, u32 width, u32 height, u32 screen_width, u32 screen_height,
                    u32 *shown_width, u32 *shown_height, u32 *sharp);
/* REGLAGES.SAV: XO_EMU_SAVED bytes a console, in the consoles' order (never changed: new ones at the end). Bytes
 * all zero (an older file), or a number out of its range: the first settings, for that part. */
#define XO_EMU_SAVED 5u
void xo_emu_pack(const struct xo_emu_settings *s, u8 *out);
void xo_emu_unpack(u32 index, const u8 *in, struct xo_emu_settings *s);

#endif
