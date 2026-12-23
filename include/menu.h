#ifndef XENONOS_MENU_H
#define XENONOS_MENU_H
#include "screen.h"

enum { XO_MENU_MAIN, XO_MENU_PAD, XO_MENU_INFO, XO_MENU_ASK_FAULT, XO_MENU_ASK_OFF,
       XO_MENU_FILES, XO_MENU_ASK_WIFI, XO_MENU_ASK_SCAN, XO_MENU_WIFI_LIST,
       XO_MENU_KEYBOARD, XO_MENU_WIFI_RESULT, XO_MENU_WIFI_PASSWORD,
       XO_MENU_ASK_FORGET, XO_MENU_CORES, XO_MENU_HARDWARE, XO_MENU_PROCESSOR, XO_MENU_MEMORY, XO_MENU_POWER, XO_MENU_GPU, XO_MENU_GPU3D, XO_MENU_VM,
       XO_MENU_COPIES, XO_MENU_BRIDGE, XO_MENU_NETWORK, XO_MENU_ASK_INTERNET, XO_MENU_RENAME,
       XO_MENU_ASK_VIDEO, XO_MENU_ASK_ATA, XO_MENU_ASK_SOUND,
       XO_MENU_WORKSHOP, XO_MENU_ABOUT, XO_MENU_SYSTEM, XO_MENU_ASK_CHIP_UI, XO_MENU_ASK_DISC_IRQ,
       XO_MENU_ADVANCED, XO_MENU_LEDS, XO_MENU_ASK_BACKUP, XO_MENU_BACKUP, XO_MENU_HD, XO_MENU_ASK_HD,
       XO_MENU_HD_KEEP, XO_MENU_RESOLUTION, XO_MENU_ASK_FILM,       /* V1.24.0 */
       XO_MENU_GAME_LIST, XO_MENU_GAME_CARD,                         /* V1.26.0 */
       XO_MENU_GROUP, XO_MENU_MEDIA_CHOICE,                          /* V1.28.0 */
       XO_MENU_PLATFORM,                                             /* V1.32.0 */
       XO_MENU_ASK_TEXT,                                             /* V1.34.0 */
       XO_MENU_EMUS, XO_MENU_EMU, XO_MENU_EMU_KEYS,                  /* V1.72.0: Réglages › Émulateurs. */
       XO_MENU_ASK_DISC,                                             /* V1.79.0: a disc was put in the drive. */
       XO_MENU_ASK_RESUME };                                         /* V1.83.0: the PlayStation disc's game kept. */
enum { XO_ACTION_NONE, XO_ACTION_FAULT, XO_ACTION_POWER_OFF, XO_ACTION_RUN, XO_ACTION_SOUND,
       XO_ACTION_PICTURE, XO_ACTION_WIFI, XO_ACTION_WIFI_SCAN, XO_ACTION_WIFI_JOIN,
       XO_ACTION_WIFI_CONNECT, XO_ACTION_WIFI_REMEMBER, XO_ACTION_WIFI_FORGET, XO_ACTION_CORES,
       XO_ACTION_REST, XO_ACTION_TRACK, XO_ACTION_SOUND_FILE,
       XO_ACTION_HARDWARE, XO_ACTION_RAM_TEST, XO_ACTION_IRQ_TEST, XO_ACTION_SLEEP,
       XO_ACTION_USB_FAST, XO_ACTION_MEMORY, XO_ACTION_HEAP_TRIAL, XO_ACTION_POWER_PAGE, XO_ACTION_GPU_PAGE, XO_ACTION_GPU_SYNC, XO_ACTION_GPU_FLIP,
       XO_ACTION_GPU3D_PAGE, XO_ACTION_GPU3D_STEP, XO_ACTION_VM_PAGE, XO_ACTION_VM_STEP,
       XO_ACTION_COPIES_PAGE, XO_ACTION_COPIES_TRIAL, XO_ACTION_COPIES_SWITCH, XO_ACTION_SIGNAL, XO_ACTION_BRIDGE, XO_ACTION_CLOCK,
       XO_ACTION_SMC, XO_ACTION_SMC_SERVE, XO_ACTION_BRIDGE_ORIENT,
       XO_ACTION_HDD_LOOK, XO_ACTION_HDD_IRQ, XO_ACTION_HDD_SERVE, XO_ACTION_HDD_HOME, XO_ACTION_HDD_NOTE,
       XO_ACTION_HDD_FOLDERS, XO_ACTION_HDD_COPY, XO_ACTION_HDD_DELETE, XO_ACTION_HDD_MOVE,
       XO_ACTION_DISC_MEASURE, XO_ACTION_NET_PAGE, XO_ACTION_NET_RENEW,
       XO_ACTION_NET_SWITCH, XO_ACTION_NET_OPEN, XO_ACTION_NET_LOOKUP, XO_ACTION_NET_REMOTE,
       XO_ACTION_HDD_RENAME, XO_ACTION_HDD_DELETE_ALL, XO_ACTION_VIDEO_ASK, XO_ACTION_VIDEO_TRIAL,
       XO_ACTION_ATA_ASK, XO_ACTION_ATA_TRIAL, XO_ACTION_SOUND_TRIAL,
       XO_ACTION_PROGRAMS, XO_ACTION_PROGRAM, XO_ACTION_SETTINGS, XO_ACTION_SYSTEM_PAGE, XO_ACTION_CHIP_UI,
       XO_ACTION_DISC_IRQ, XO_ACTION_LEDS, XO_ACTION_BACKUP, XO_ACTION_HDD_NEW_FOLDER,
       XO_ACTION_CHIP_DRAW, XO_ACTION_DEVICE_IRQ, XO_ACTION_HD_TRIAL,
       XO_ACTION_HD_SET, XO_ACTION_HD_KEEP, XO_ACTION_HD_BACK, XO_ACTION_RESOLUTION, XO_ACTION_MEDIA,
       XO_ACTION_VIDEO,                                    /* V1.19.0 */
       XO_ACTION_FILM_TRIAL,                               /* V1.24.0 */
       XO_ACTION_GAMES, XO_ACTION_GAME,                    /* V1.26.0: the section Jeux looked at; a game chosen; */
       XO_ACTION_CONSOLE, XO_ACTION_GAME_CARD, XO_ACTION_GAME_PLAY,   /* a console, a game's card, a game to play. */
       XO_ACTION_MEDIA_PLACES, XO_ACTION_MEDIA_OPEN,       /* V1.28.0: where a kind of media is; one of them opened. */
       XO_ACTION_FAVORITES, XO_ACTION_GAME_FAVORITE,       /* V1.32.0: the favourites' list; a game made one, or not. */
       XO_ACTION_NAS_TEXT, XO_ACTION_NAS_FORGET, XO_ACTION_NAS_OPEN,    /* V1.36.0: the network drive. */
       XO_ACTION_NAS_SLOT,                                 /* V1.38.0: another of its servers shown. */
       XO_ACTION_RESUME,                                   /* V1.54.0: the last game played, its card. */
       XO_ACTION_FORGET_RECENTS, XO_ACTION_WEATHER_PLACE,  /* V1.78.0: "Reprendre" forgotten; a place typed for the weather. */
       XO_ACTION_DISC_GAME,                                /* V1.82.0: the PlayStation disc in the drive, to play. */
       XO_ACTION_UPDATE,                                   /* V1.87.0: Système › Mise à jour (MAJ.XOA). */
       XO_ACTION_RADIO };                                  /* V1.88.0: Multimédia › Radio (RADIO.XOA). */

#define XO_MENU_ITEMS 13u               /* The launcher of M34 (kernel/launcher.c): its tiles. */
/* M124: the main menu in sections (docs/INTERFACE.md), LB and RB between them. */
#define XO_MENU_SECTIONS 7u             /* V1.26.0: Jeux, after Programmes; V1.28.0: Réseau inside Réglages. */
#define XO_MENU_ENTRIES_MOST 11u        /* In a section: ten programs and "all the files" (V1.22.0; eight before). */
#define XO_MENU_PROGRAMS_MOST 10u
#define XO_MENU_PROGRAM_NAME 16u        /* "COMETE.XOA" and its end, rounded up. */
#define XO_MENU_PROGRAM_LABEL 24u       /* V1.22.0: the name a program gives itself ("Cin\xe9ma"), Latin-1. */
#define XO_MENU_GAME_FOLDER 32u         /* V1.26.0: a game's folder inside Games, and its end. */
/* First row of the text screen below the main menu, where messages go. */
#define XO_MENU_MESSAGE_ROW (XO_MENU_ENTRIES_MOST + 6u)
/* The settings the interface keeps (REGLAGES.SAV): the background's style
 * (paint.h, XO_BACKDROP_*) and whether pages move when they change; since
 * M125 the interface's colour (violet, blue, green, orange, pink) and its
 * rest (after 5 minutes, 15 minutes, never). */
#define XO_MENU_ACCENTS 5u
#define XO_MENU_RESTS 3u
enum { XO_MENU_SECTION_HOME, XO_MENU_SECTION_PROGRAMS, XO_MENU_SECTION_GAMES, XO_MENU_SECTION_MEDIA, XO_MENU_SECTION_FILES,
       XO_MENU_SECTION_SETTINGS, XO_MENU_SECTION_SYSTEM };
/* V1.28.0 (the user's "Multimédia : noté Disque dur, ou que ça scanne le hdd et les usb"): Images, Musique,
 * Vidéos are looked for on the hard disk (XENONOS\IMAGES...) and on the key (Pictures, Audio, Video...).
 * The kind asked (XO_ACTION_MEDIA_PLACES); where it is, from the caller (XO_MEDIA_HARD, XO_MEDIA_KEY): both,
 * a choice; the place chosen (XO_ACTION_MEDIA_OPEN). */
enum { XO_MEDIA_IMAGES, XO_MEDIA_MUSIC, XO_MEDIA_VIDEOS, XO_MEDIA_KINDS };
#define XO_MEDIA_HARD 1u
#define XO_MEDIA_KEY 2u
u32 xo_menu_media_kind(void);
void xo_menu_media_choice(u32 places);
u32 xo_menu_media_place(void);
/* V1.29.0 (the user's "si tu me garantis que l'on ne craint pas de piratage, il faut ouvrir de base Internet et
 * synchroniser l'horloge", his choice "Ouvert, réglable"): Internet opened at power-on, yes at first; kept by the
 * caller in REGLAGES.SAV (version 6). */
void xo_menu_set_net_boot(u32 on);
u32 xo_menu_net_boot(void);
/* V1.30.0 (the user's "changer Langue en Langue et région, avec dans ce menu : langue de l'interface, fuseau
 * horaire, langue du clavier ; et Manette en Manette/clavier/souris ; et pour la souris pouvoir changer la vitesse
 * de déplacement et si clic droit ou gauche"). The time zones: their names, their offset from universal time in
 * minutes, their summer time (XO_SUMMER_*). Kept by the caller in REGLAGES.SAV (version 7). */
enum { XO_SUMMER_NONE, XO_SUMMER_EUROPE, XO_SUMMER_AMERICA };
struct xo_timezone {
    const char *text, *label;
    int minutes;
    u32 summer;
};
#define XO_TIMEZONES 11u
const struct xo_timezone *xo_menu_timezone_info(u32 zone);
u32 xo_menu_timezone(void);
#define XO_MOUSE_SPEEDS 4u                      /* Lente, Normale, Rapide, Très rapide: half, once, 1.5, twice. */
u32 xo_menu_mouse_speed(void);
u32 xo_menu_mouse_left_handed(void);            /* 1: the right button is the main one. */
void xo_menu_set_region(u32 zone, u32 keyboard, u32 mouse_speed, u32 left_handed);
/* V1.51.0 (the user's "Oui, commence" for the interface in other languages): the languages found on the key
 * (APP\Langues\*.TXT, kernel/main.c): `count` names (XO_MENU_LANGUAGE_NAME bytes each, Latin-1, as each file
 * names itself) and the one in use (0: French, k: the k-th); its page is shown again in it. Réglages › Langue et
 * région › Langue de l'interface goes from one to the next, French first (XO_ACTION_SETTINGS); the one asked. */
#define XO_MENU_LANGUAGES 24u              /* V1.51.0: every language the letters of the fonts can write. */
#define XO_MENU_LANGUAGE_NAME 24u
void xo_menu_set_languages(const char *names, u32 count, u32 chosen);
u32 xo_menu_language(void);
/* V1.52.0 (docs/THEMES.md): the themes found on the key (APP\Themes\<folder>\THEME.TXT, kernel/main.c), named
 * as each file names itself, and the one in use (0: Classique, built in). Réglages › Personnalisation › Thème
 * goes from one to the next (XO_ACTION_SETTINGS), as the language does. */
#define XO_MENU_THEMES 16u
/* V1.54.0 (the user's "écris-les", the drafts B and C): the last game played (its name, its console), or "" for
 * none; when the theme's layout is not Classique's, Accueil begins with a card "Reprendre" (XO_ACTION_RESUME). */
void xo_menu_set_resume(const char *label, const char *console, u32 index);   /* V1.54.1: its console's index. */
/* V1.76.0 (the interface "Arc", its row "Reprendre"): the games played before the last one too, the latest
 * first: `at` 0 is the last game (xo_menu_set_resume), "" ends the list there. The arc's Accueil begins with a
 * card for each (xo_menu_recents of them; the other layouts keep the one card); A on one is XO_ACTION_RESUME,
 * and xo_menu_recent_chosen says which. */
#define XO_MENU_RECENTS 5u
void xo_menu_set_recent(u32 at, const char *label, const char *console, u32 index);
u32 xo_menu_recents(void);
const char *xo_menu_recent_label(u32 at);
const char *xo_menu_recent_console(u32 at);
const u32 *xo_menu_recent_logo(u32 at, u32 *width, u32 *height);
u32 xo_menu_recent_chosen(void);
/* V1.77.0: what each is (1 a game, 2 a film, 3 a sound: include/games.h's XO_RECENT_*) and how far it was left, in
 * thousandths (0: not known, no line under its card). A on a film or a sound leaves the menu on the files' screen:
 * the caller opens the browser on it (XO_ACTION_RESUME). */
void xo_menu_set_recent_more(u32 at, u32 kind, u32 part);
u32 xo_menu_recent_kind(u32 at);
u32 xo_menu_recent_part(u32 at);
/* V1.78.0 (the user's "sons de démarrage et de menu", "les petites options", "la météo"): Réglages › Son: the
 * menu's sounds (0 none, 1 soft, 2 loud) and the start's; Personnalisation: the top bar without the console's
 * measures, and "Reprendre" forgotten (XO_ACTION_FORGET_RECENTS); Langue et région: the weather's place, typed
 * (XO_ACTION_WEATHER_PLACE, then xo_menu_answer: XO_TEXT_WEATHER) and shown as the caller found it, and its
 * degrees. The caller keeps them all. xo_menu_pressed: the buttons the last input saw pressed, for the sounds. */
void xo_menu_set_sounds(u32 sounds, u32 boot_sound, u32 bare_bar);
u32 xo_menu_sounds(void);
u32 xo_menu_boot_sound(void);
u32 xo_menu_bare_bar(void);
/* V1.86.0 (the user's "fichiers cachés activable ou non dans Réglages"): the key's system files in the browser:
 * 0 hidden (at first), 1 shown. */
void xo_menu_set_system_files(u32 shown);
u32 xo_menu_system_files(void);
void xo_menu_set_weather(const char *place, u32 fahrenheit);
u32 xo_menu_fahrenheit(void);
u32 xo_menu_pressed(void);
const char *xo_menu_resume_console(void);
const u32 *xo_menu_resume_logo(u32 *width, u32 *height);             /* V1.54.1: that console's logo, or 0. */
u32 xo_menu_resume_shown(void);
void xo_menu_set_themes(const char *names, u32 count, u32 chosen);
u32 xo_menu_theme(void);
/* V1.51.1 (the user's "s'il y a deux lignes d'icônes ou plus, il faut passer par la droite ou la gauche pour
 * atteindre la deuxième ligne : il faut pouvoir se déplacer dans les 4 directions"): how `count` cards are laid out,
 * a section's (tiles 0) or a platform's page's (tiles 1): their rows, and how many in each row but the last (each
 * row centred). The drawing (kernel/shell.c) and the cross both ask here. */
void xo_menu_grid(u32 count, u32 tiles, u32 *rows, u32 *per_row);

/* What the information screen shows; copied by xo_menu_start. */
struct xo_menu_info {
    u32 selftest_error, msr, pir;
    struct xo_video_config video;
};

/* Text and decisions only: draws through the console, touches no hardware.
 * The caller carries out the action returned by xo_menu_input. */
void xo_menu_start(const struct xo_menu_info *);
/* Call whenever the pad state changed. pad may be 0 (no pad). */
u32 xo_menu_input(const struct xo_pad_state *pad);
/* V1.72.0 (the user's "dans le menu Réglages ajouter une section pour les émulateurs avec divers réglages et
 * surtout le mapping des touches"): Réglages › Émulateurs: the consoles that have an emulator; for one, its keys,
 * its picture's size and smoothing (include/games.h). Changed from the pad (XO_ACTION_SETTINGS: the caller keeps
 * them in REGLAGES.SAV), given back by the caller at power-on. `index`: the console's number (xo_emu_count). */
struct xo_emu_settings;
const struct xo_emu_settings *xo_menu_emu(u32 index);
void xo_menu_set_emu(u32 index, const struct xo_emu_settings *settings);
/* V1.23.9: deaf (1) while the start-up screen still shows: no button, key or click moves a menu nobody
 * sees. Hearing again (0), a button acts only once released and pressed again. */
void xo_menu_deaf(u32 on);
/* M125: the buttons held now taken as seen, nothing done. */
void xo_menu_hold(const struct xo_pad_state *pad);
u32 xo_menu_screen(void);
/* The file browser is on the screen again: the caller has drawn it (a
 * program brought back from another page ended there). */
void xo_menu_files(void);
/* M103: the question "open the Internet?" drawn, from the network's page. */
void xo_menu_ask_internet(void);
/* M111: the question "set the screen up without XeLL?", from the chip's page. */
void xo_menu_ask_video(void);
/* M114: the question "prepare the disk and the drive without XeLL?", from
 * the hardware page. */
void xo_menu_ask_ata(void);
/* V1.8.0: the interface drawn by the chip: what the user wants (the row of
 * Réglages › Avancé, kept in REGLAGES.SAV) and whether it does now. */
void xo_menu_set_chip(u32 wanted, u32 on);
u32 xo_menu_chip_wanted(void);
/* V1.9.0: the devices served by interrupt (Réglages › Avancé), wanted, and how many are. */
void xo_menu_set_devices(u32 wanted, u32 joined);
u32 xo_menu_devices_wanted(void);
/* V1.12.0: back to the 1080's page (after the 1080p's trial). */
void xo_menu_hd_page(void);
/* M129: the row of the lights' page A was pressed on (XO_ACTION_LEDS). */
#define XO_MENU_LED_CHOICES 11u
u32 xo_menu_led_choice(void);
/* 1 while the screen shows something that must not be sent to the PC: the
 * text being typed on the keyboard (a name too, M109), the names of the
 * networks heard. */
u32 xo_menu_private(void);
u32 xo_menu_list_row(void);              /* Row pointed at in the Wi-Fi network list. */
u32 xo_menu_selection(void);
/* M124: the sections, for the drawing (kernel/shell.c). Labels are Latin-1,
 * in proper case; icons are XO_ICON_* (ui_assets.h). */
u32 xo_menu_section(void);
const char *xo_menu_section_label(u32 section);
u32 xo_menu_entries(u32 section);
const char *xo_menu_entry_label(u32 section, u32 entry);
const char *xo_menu_entry_detail(u32 section, u32 entry);  /* A setting's value, or 0. */
u32 xo_menu_entry_icon(u32 section, u32 entry);
/* 0 when what the entry opens is not there: the key's entries while the
 * caller says no key is plugged in (xo_menu_set_key; plugged in until told). */
u32 xo_menu_entry_ready(u32 section, u32 entry);
void xo_menu_set_key(u32 present);
/* The programs found on the key (names as "COMETE.XOA", each in
 * XO_MENU_PROGRAM_NAME bytes), and the one chosen (XO_ACTION_PROGRAM).
 * V1.22.0: in the folder APP first, then at the root; with the name each
 * gives itself (`labels`, XO_MENU_PROGRAM_LABEL bytes each, "" for none)
 * and its pictogram (`pictures`: the cards' size, then the small one; 0
 * for none), both read from its file (kernel/main.c, programs_scan). */
void xo_menu_set_programs(const char *names, const char *labels, const u8 *const *pictures, u32 count);
/* The pictogram of the card's program at `size` points (96 or 40), or 0. */
const u8 *xo_menu_entry_picture(u32 section, u32 entry, u32 size);
const char *xo_menu_program(void);
/* V1.26.0: the games found in the key's folder Games (main.c's games_scan): each one's program, its
 * folder, the name it gives itself and its pictogram; the one chosen. */
void xo_menu_set_games(const char *names, const char *folders, const char *labels, const u8 *const *pictures, u32 count);
const char *xo_menu_game(void);
const char *xo_menu_game_folder(void);
/* V1.26.0 (the user's "si dans un dossier Games\Emulator il y a des ROM, elles s'affichent dans le nouvel
 * onglet Jeux"): the consoles found (main.c's games_scan), first in the section Jeux; the one chosen. */
#define XO_MENU_CONSOLES_MOST 16u        /* V1.32.0: 16 (Emulator's and HomeBrew's together). */
#define XO_MENU_CONSOLE_LABEL 40u
/* V1.27.0: a label "name · detail" is shown as the name, the detail ("365 jeux") under it. */
void xo_menu_set_consoles(const char *labels, const char *texts, u32 count);
u32 xo_menu_console(void);
/* V1.32.0 (the user's "dans l'onglet Jeux ne mets pas NES et SNES mais d'abord la plateforme puis le modèle
 * de console, pareil pour HomeBrew"): each console's platform (its folder's parent, XO_MENU_CONSOLE_LABEL
 * bytes each, "" for none) and whether it is HomeBrew's (a byte each), for the consoles given last. The
 * section shows a card for each platform of Games\Emulator (its consoles on the page it opens), a console
 * without one on its own card, then the games, then one card for HomeBrew (its platforms, then their
 * consoles). Favourites: their number (a card first when there are some, XO_ACTION_FAVORITES); in a list,
 * a byte for each row (1: a favourite, the caller's memory, 0: none), set before the list is shown; Y on a
 * row or a card: XO_ACTION_GAME_FAVORITE. */
void xo_menu_set_console_places(const char *makers, const u8 *homebrew, u32 count);
void xo_menu_set_favorites(u32 count);
void xo_menu_game_list_marked(const char *heading, const char *labels, u32 stride, u32 count, u32 first, const u8 *marks);
/* V1.32.0: a card whose game has a saved state (A resumes it, X starts anew); after XO_ACTION_GAME_PLAY, 1
 * when X asked for a new game. */
void xo_menu_game_card_saved(const char *heading, const char *place, const char *lines, u32 count, u32 saved);
u32 xo_menu_game_fresh(void);
/* V1.33.0 (the user's "je préfère des tuiles", "à côté de Nintendo il n'y a pas HomeBrew, [son jeu] doit se
 * trouver dedans", "logo.png doit s'afficher sur la tuile"): the XenonOS games of Games are inside HomeBrew's
 * card (its page shows them first, then HomeBrew's platforms), beside the platforms; a platform's page is drawn
 * in tiles. Each console's logo and its platform's (points whose top byte says how transparent they are, the
 * caller's memory, width | height << 16; 0: none), and HomeBrew's. For the drawing: a card's logo, and the page's
 * tiles (their number, the one chosen, each one's label, detail, logo or pictogram, the page's heading). */
void xo_menu_set_logos(const u32 *const *console_logos, const u32 *console_sizes, const u32 *const *maker_logos,
                       const u32 *maker_sizes, u32 count);
void xo_menu_set_homebrew_logo(const u32 *points, u32 size);
const u32 *xo_menu_entry_logo(u32 section, u32 entry, u32 *width, u32 *height);
u32 xo_menu_page_count(void);
u32 xo_menu_page_row(void);
const char *xo_menu_page_heading(void);
/* V1.34.0 (the user's "une touche pour ouvrir le clavier et lancer une recherche, on la reutilisera pour les
 * connexions"): a text asked with the keyboard on the screen (XO_MENU_ASK_TEXT), for what `XO_TEXT_*` says;
 * today the search in a list of games (X): the rows whose name holds every word typed, the case and the
 * accents aside. Its room (`most` rows) is the caller's; without it X does nothing. */
enum { XO_TEXT_NONE, XO_TEXT_SEARCH,
       XO_TEXT_NAS_ADDRESS, XO_TEXT_NAS_SHARE, XO_TEXT_NAS_USER, XO_TEXT_NAS_PASSWORD,      /* V1.36.0. */
       XO_TEXT_FILES_SEARCH,                      /* V1.39.0: words looked for in a network drive's folder. */
       XO_TEXT_WEATHER };                         /* V1.78.0: the weather's place (taken by xo_menu_answer too). */
#define XO_MENU_SEARCH_BYTES 32u
void xo_menu_set_search_room(u32 *room, u32 most);
const char *xo_menu_search(void);       /* The list's search, "" when none. */
u32 xo_menu_text_for(void);             /* What the keyboard on the screen is asked for (XO_TEXT_*). */
/* V1.79.0 (the user's "quand un CD/DVD est détecté il faudrait une notif ou un pop-up"): a disc was put in the
 * drive (`audio`: it has sound tracks). On the main menu, the question "A : play (or open), B : close" is
 * shown (A on an audio disc gives XO_ACTION_TRACK, its first track chosen): 1. Anywhere else nothing changes: 0, and the caller says it with a note. */
u32 xo_menu_disc(u32 audio);
/* V1.83.0: the PlayStation disc in the drive has a game kept: "A : Reprendre, X : Nouvelle partie, B : Annuler", as a
 * game's card asks; A or X gives XO_ACTION_DISC_GAME again, xo_menu_game_fresh saying which. Whether it was answered
 * since it was asked (said once). */
void xo_menu_ask_resume(void);
u32 xo_menu_resume_answered(void);
/* V1.80.0: the album and its artist, as MusicBrainz said them, in the window when it is shown (1). */
u32 xo_menu_disc_titles(const char *album, const char *artist);
/* V1.80.0: Réglages › Son › Titres des CD (Internet): 1 yes (the default), 0 no. The caller keeps it. */
void xo_menu_set_cd_titles(u32 on);
u32 xo_menu_cd_titles(void);
/* V1.80.0: a game's own picture for its tile (include/view.h's size), for that row of the list shown; row
 * 0xffffffff: every one forgotten (their memory is given back). The rows of the page of tiles shown: how many. */
void xo_menu_game_tile(u32 row, const u32 *points);
u32 xo_menu_game_page(u32 *rows, u32 most);
/* 1 while the keyboard on the screen is shown (the trial, the Wi-Fi's password, a name, a text asked). */
u32 xo_menu_typing(void);
/* V1.36.0: the network drive as Réglages › Réseau › Lecteur réseau shows it, the caller's (the password never,
 * only whether one is kept). V1.38.0: the server shown (xo_menu_nas_slot), `ready`: its address given; `any`:
 * one server at least given. What was typed for it (XO_TEXT_NAS_*), once: copied, then erased from the menu;
 * XO_TEXT_NONE when nothing waits. */
void xo_menu_set_nas(const char *address, const char *share, const char *user, u32 password, u32 ready, u32 any);
u32 xo_menu_nas_slot(void);             /* V1.38.0: the server the page shows, 0 to 3. */
/* V1.38.0: what XO_ACTION_NAS_OPEN opens: every server (0xffffffff, from Fichiers and Multimédia), or the one
 * the page shows. */
u32 xo_menu_nas_target(void);
u32 xo_menu_answer(char *out, u32 capacity);
/* The game shown `step` rows from the chosen one (those found while searching), or 0xffffffff. */
u32 xo_menu_game_near(int step);
const char *xo_menu_page_label(u32 tile);
const char *xo_menu_page_detail(u32 tile);
const u32 *xo_menu_page_logo(u32 tile, u32 *width, u32 *height);
const u8 *xo_menu_page_picture(u32 tile, u32 size);
/* A console's games: `count` labels (Latin-1), each `stride` bytes after the one before, kept by the
 * caller while the list is up; shown at once, from `first`. The one chosen. Back to the list (a game
 * ended). */
void xo_menu_game_list(const char *heading, const char *labels, u32 stride, u32 count, u32 first);
u32 xo_menu_game_row(void);
void xo_menu_game_list_again(void);
/* V1.27.0: the sections again, at the one shown last (a program started from its card ended). */
void xo_menu_sections(void);
/* A game's card: its title, a line under it, `count` lines of text (each XO_MENU_CARD_WIDTH bytes, Latin-1),
 * kept by the caller; shown at once. A note (a game that cannot start), under the lines; 0: none. */
#define XO_MENU_CARD_LINES 18u
#define XO_MENU_CARD_WIDTH 64u
void xo_menu_game_card(const char *heading, const char *place, const char *lines, u32 count);
void xo_menu_game_note(const char *note);
/* V1.27.0 (the user's "revoir l'affichage des rom ce n'est pas beau et pas de photo du jeux"): the picture of
 * the game of the list's row `row` (kept by the caller until another is given: its points, its size, its
 * state, XO_VIEW_PICTURE_*), and the lines shown under it (each XO_MENU_CARD_WIDTH bytes, three at most).
 * Each is shown only while that row is the one chosen; meanwhile the picture is waited for. */
#define XO_MENU_SIDE_LINES 3u
void xo_menu_game_picture(u32 row, const u32 *points, u32 width, u32 height, u32 state);
void xo_menu_game_side(u32 row, const char *lines, u32 count);
/* V1.50.0 (the user's "améliore l'affichage des fiches ROM et pour les favoris aussi, et affiche de quelle
 * console elles viennent"): a game's card with its facts and its console: `facts` pairs of XO_MENU_CARD_WIDTH
 * bytes (the fact's name, then its value; XO_MENU_CARD_FACTS pairs at most), `console` the console it comes from,
 * as given to xo_menu_set_consoles (said under the title, its logo and its name under the picture;
 * XO_MENU_CONSOLES_MOST or more: none), then its lines (its summary) as xo_menu_game_card_saved's. A list of the
 * games of several consoles (the favourites): each row's console, a byte a row (the caller's), named on its row
 * and above its picture's lines; 0: a console's list, as xo_menu_game_list_marked's. */
#define XO_MENU_CARD_FACTS 8u
void xo_menu_game_card_facts(const char *heading, const char *place, const char *facts, u32 facts_count, u32 console,
                             const char *lines, u32 count, u32 saved);
void xo_menu_game_list_consoles(const char *heading, const char *labels, u32 stride, u32 count, u32 first,
                                const u8 *marks, const u8 *consoles);
/* Settings: kept by the caller in REGLAGES.SAV (XO_ACTION_SETTINGS). */
void xo_menu_set_settings(u32 backdrop, u32 motion);
u32 xo_menu_backdrop(void);
u32 xo_menu_motion(void);
void xo_menu_set_look(u32 accent, u32 rest);
u32 xo_menu_accent(void);
u32 xo_menu_rest(void);
u32 xo_menu_rest_minutes(void);         /* 0: never. */

/* V1.14.0 (M144): Réglages › Résolution. The mode now and the one kept for
 * the power-ons (0 720p, 1 1080p); the row A was pressed on; the page, and
 * the 1080p's "keep it?" page for the choice made there. */
void xo_menu_set_resolution(u32 now_1080, u32 kept_1080);
u32 xo_menu_resolution_choice(void);
void xo_menu_resolution_page(void);
void xo_menu_resolution_keep_page(void);

#endif
