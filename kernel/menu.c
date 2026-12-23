#include "games.h"
#include "keymap.h"                     /* V1.30.0: Réglages › Langue et région. */
#include "menu.h"
#include "theme.h"
#include "files.h"
#include "usb.h"
#include "keyboard.h"
#include "wifi.h"
#include "ui_assets.h"
#include "paint.h"
#include "version.h"
#include "view.h"

/* Stick pushed past half its travel counts as the cross, in these extra bits. */
#define STICK_UP 0x10000u
#define STICK_DOWN 0x20000u

/* M124 (the user's decision, 5 December 2026, "Oui, écris M124"): the main
 * menu in seven sections, LB and RB between them, the cross among a
 * section's entries, A to open. Every entry of the menu of M34 is still
 * here; the trials of the information pages live in the Workshop
 * (Réglages). M125 (V1.0.0, "oui ok pour M125"): Multimédia opens the
 * hard disk's folders, the disc and the key; the sound's trial went to the
 * Workshop; the interface's colour and its rest are settings; B goes
 * straight back to the section from a page a card opened. What an entry
 * does: */
enum {
    DO_PAD, DO_KEY, DO_DISC, DO_HARD, DO_WIFI_SCAN, DO_KEYBOARD,
    DO_FORGET, DO_OFF, DO_PROGRAMS, DO_PROGRAM, DO_NETWORK, DO_BACKDROP, DO_MOTION, DO_SYSTEM, DO_ABOUT,
    DO_HARD_IMAGES, DO_HARD_MUSIC, DO_HARD_VIDEOS, DO_ACCENT, DO_REST,
    DO_ADVANCED, DO_LEDS, DO_BACKUP, DO_CHIP_DRAW, DO_DEVICE_IRQ, DO_RESOLUTION,
                                               /* V1.24.0 */
    DO_GAME, DO_CONSOLE,                                /* V1.26.0 */
    DO_GROUP_NETWORK, DO_GROUP_DISPLAY, DO_GROUP_LOOK, DO_GROUP_LANGUAGE, DO_GROUP_PADS,  /* V1.28.0 */
    DO_GROUP_SOUND,                                     /* V1.78.0: with the groups, in their order. */
    DO_LANGUAGE,
    DO_NET_BOOT,                                        /* V1.29.0 */
    DO_TIMEZONE, DO_KEYMAP, DO_MOUSE_SPEED, DO_MOUSE_HAND,  /* V1.30.0 */
    DO_PLATFORM, DO_HOMEBREW, DO_FAVORITES,             /* V1.32.0 */
    DO_GROUP_NAS, DO_NAS, DO_NAS_ADDRESS, DO_NAS_SHARE, DO_NAS_USER, DO_NAS_PASSWORD, DO_NAS_OPEN,
    DO_NAS_FORGET,                                      /* V1.36.0 */
    DO_NAS_SLOT,                                        /* V1.38.0 */
    DO_THEME,                                           /* V1.52.0 */
    DO_RESUME,                                          /* V1.54.0 */
    DO_EMULATORS,                                       /* V1.72.0 */
    DO_SOUNDS, DO_BOOT_SOUND, DO_BAR, DO_FORGET_RECENTS, DO_WEATHER_PLACE, DO_WEATHER_UNIT,    /* V1.78.0 */
    DO_SYSTEM_FILES,                                    /* V1.86.0: the key's system files shown or not. */
    DO_UPDATE,                                          /* V1.87.0: XenonOS updated through the Internet. */
    DO_RADIO,                                           /* V1.88.0: the radios of the web. */
    DO_CD_TITLES                                                                              /* V1.80.0 */
};
struct entry {
    const char *text;           /* On the text screen: what the PC reads. */
    const char *label;          /* Drawn: Latin-1, proper case. */
    u8 icon, what;
};
struct section {
    const char *text, *label;
    u8 count;
    struct entry entry[9];
};
static const struct section sections[XO_MENU_SECTIONS] = {
    {"ACCUEIL", "Accueil", 5, {
        {"FICHIERS DE LA CLE USB", "Cl\xe9 USB", XO_ICON_USB, DO_KEY},
        {"PROGRAMMES", "Programmes", XO_ICON_PROGRAMS, DO_PROGRAMS},
        {"RESEAUX WIFI", "Wi-Fi", XO_ICON_WIFI, DO_WIFI_SCAN},
        {"MATERIEL ET TEMPERATURES", "Syst\xe8me", XO_ICON_CPU, DO_SYSTEM},
        {"ETEINDRE LA CONSOLE", "\xc9teindre", XO_ICON_POWER, DO_OFF}}},
    {"PROGRAMMES", "Programmes", 1, {                   /* Then the programs found on the key. */
        {"TOUS LES FICHIERS DE LA CLE", "Tous les fichiers", XO_ICON_FOLDER, DO_KEY}}},
    /* V1.26.0 (the user's "il faudra un nouvel onglet Jeux"): the games found in the key's folder Games. */
    {"JEUX", "Jeux", 1, {
        {"TOUS LES FICHIERS DE LA CLE", "Tous les fichiers", XO_ICON_FOLDER, DO_KEY}}},
    {"MULTIMEDIA", "Multim\xe9" "dia", 7, {             /* M125: the hard disk's folders first. */
        /* V1.28.0: each looked for on the hard disk and on the key (xo_menu_media_choice). */
        {"IMAGES DU DISQUE DUR ET DE LA CLE", "Images", XO_ICON_IMAGE, DO_HARD_IMAGES},
        {"MUSIQUE DU DISQUE DUR ET DE LA CLE", "Musique", XO_ICON_MUSIC, DO_HARD_MUSIC},
        {"VIDEOS DU DISQUE DUR ET DE LA CLE", "Vid\xe9os", XO_ICON_VIDEO, DO_HARD_VIDEOS},
        /* V1.88.0 (the user's "dans l'onglet Multimédia il faut créer un lecteur de radio via le web"). */
        {"RADIO PAR INTERNET", "Radio", XO_ICON_GLOBE, DO_RADIO},
        {"CD ET DVD", "CD et DVD", XO_ICON_DISC, DO_DISC},
        {"FICHIERS DE LA CLE USB", "Cl\xe9 USB", XO_ICON_USB, DO_KEY},
        {"LECTEUR RESEAU (NAS)", "Lecteur r\xe9seau", XO_ICON_NETWORK, DO_NAS}}},          /* V1.36.0. */
    {"FICHIERS", "Fichiers", 4, {
        {"FICHIERS DE LA CLE USB", "Cl\xe9 USB", XO_ICON_USB, DO_KEY},
        {"FICHIERS DU DISQUE DUR", "Disque dur", XO_ICON_HARDDISK, DO_HARD},
        {"FICHIERS DU DISQUE", "Disque", XO_ICON_DISC, DO_DISC},
        {"FICHIERS DU LECTEUR RESEAU", "Lecteur r\xe9seau", XO_ICON_NETWORK, DO_NAS}}},  /* V1.36.0. */
    /* V1.28.0 (the user's "l'onglet Réseau me dérange : ses paramètres devraient se trouver dans Réglages ›
     * Réseau", "il faut revoir tout l'onglet Réglages avec des sous-menus (Réseau, Affichage, Son, Paramètres
     * linguistiques, Personnalisation, etc.)"): Réglages holds sub-menus (groups, below), then the Workshop
     * and Avancé as before. */
    {"REGLAGES", "R\xe9glages", 8, {
        {"RESEAU", "R\xe9seau", XO_ICON_NETWORK, DO_GROUP_NETWORK},
        {"AFFICHAGE", "Affichage", XO_ICON_IMAGE, DO_GROUP_DISPLAY},          /* Pictograms the cards have big. */
        {"PERSONNALISATION", "Personnalisation", XO_ICON_PALETTE, DO_GROUP_LOOK},
        {"LANGUE ET REGION", "Langue et r\xe9gion", XO_ICON_GLOBE, DO_GROUP_LANGUAGE},          /* V1.30.0. */
        {"MANETTE, CLAVIER ET SOURIS", "Manette", XO_ICON_GAMEPAD, DO_GROUP_PADS},       /* "Clavier, souris" under. */
        {"SON", "Son", XO_ICON_VOLUME, DO_GROUP_SOUND},                 /* V1.78.0: the interface's own sounds. */
        {"AVANCE", "Avanc\xe9", XO_ICON_CPU, DO_ADVANCED},             /* M129: the console itself. */
        {"EMULATEURS", "\xc9mulateurs", XO_ICON_PLAY, DO_EMULATORS}}},   /* V1.72.0: each console's keys and picture. */
    {"SYSTEME", "Syst\xe8me", 4, {
        {"MATERIEL ET TEMPERATURES", "Mat\xe9riel", XO_ICON_CPU, DO_SYSTEM},
        /* V1.87.0 (the user's "pouvoir mettre à jour XenonOS via internet"): MAJ.XOA fetches the signed
         * package, the kernel checks and installs it (docs/MISE-A-JOUR.md). */
        {"MISE A JOUR PAR INTERNET", "Mise \xe0 jour", XO_ICON_GLOBE, DO_UPDATE},
        {"A PROPOS", "\xc0 propos", XO_ICON_INFO, DO_ABOUT},
        {"ETEINDRE LA CONSOLE", "\xc9teindre", XO_ICON_POWER, DO_OFF}}},
};
/* V1.28.0: Réglages' sub-menus, in the order of DO_GROUP_NETWORK and after. */
#define GROUP_MOST 7u                           /* V1.38.0: the network drive's page has seven rows. */
struct group {
    const char *text, *label, *place;
    u8 icon, count;
    struct entry entry[GROUP_MOST];
};
static const struct group groups[] = {
    {"RESEAU", "R\xe9seau", "Le r\xe9seau de la console : son \xe9tat, Internet, le Wi-Fi.", XO_ICON_NETWORK, 5, {
        {"ETAT DU RESEAU", "\xc9tat du r\xe9seau", XO_ICON_NETWORK, DO_NETWORK},
        {"INTERNET AU DEMARRAGE", "Internet au d\xe9marrage", XO_ICON_GLOBE, DO_NET_BOOT},     /* V1.29.0. */
        {"RESEAUX WIFI", "R\xe9seaux Wi-Fi", XO_ICON_WIFI, DO_WIFI_SCAN},
        {"OUBLIER LES RESEAUX WIFI", "Oublier les r\xe9seaux Wi-Fi", XO_ICON_FORGET, DO_FORGET},
        {"LECTEUR RESEAU (NAS)", "Lecteur r\xe9seau (NAS)", XO_ICON_FOLDER, DO_GROUP_NAS}}},      /* V1.36.0. */

    {"AFFICHAGE", "Affichage", "L'\xe9" "cran : sa r\xe9solution, sa veille.", XO_ICON_DESKTOP, 2, {
        {"RESOLUTION", "R\xe9solution", XO_ICON_IMAGE, DO_RESOLUTION},          /* V1.14.0. */
        {"VEILLE", "Veille", XO_ICON_MOON, DO_REST}}},
    {"PERSONNALISATION", "Personnalisation", "L'allure de l'interface.", XO_ICON_PALETTE, 7, {
        {"FOND ANIME", "Fond anim\xe9", XO_ICON_SPARKLES, DO_BACKDROP},
        {"ANIMATIONS DES PAGES", "Animations des pages", XO_ICON_PLAY, DO_MOTION},
        {"COULEUR DE L'INTERFACE", "Couleur de l'interface", XO_ICON_PALETTE, DO_ACCENT},
        {"THEME", "Th\xe8me", XO_ICON_IMAGE, DO_THEME},               /* V1.52.0. */
        /* V1.78.0 (the user's "les petites options que tu vas réfléchir"): a top bar without the console's
         * measures (the guide's panel has them); what was played last forgotten. */
        {"MESURES DANS LA BARRE DU HAUT", "Mesures dans la barre du haut", XO_ICON_MEMORY, DO_BAR},
        {"OUBLIER CE QUI A ETE LANCE", "Oublier \xab Reprendre \xbb", XO_ICON_FORGET, DO_FORGET_RECENTS},
        /* V1.86.0 (the user's "un système de fichiers cachés activable ou non dans Réglages, de base cacher le
         * noyau, les .sav, etc."): in the browser, the key's system files (kernel/files.c) hidden or shown. */
        {"FICHIERS SYSTEME", "Fichiers syst\xe8me", XO_ICON_FOLDER, DO_SYSTEM_FILES}}},
    /* V1.30.0: Langue et région; Manette, clavier et souris. */
    {"LANGUE ET REGION", "Langue et r\xe9gion", "La langue, l'heure du pays, le clavier. Gauche et droite : changer.",
     XO_ICON_GLOBE, 5, {
        {"LANGUE DE L'INTERFACE", "Langue de l'interface", XO_ICON_GLOBE, DO_LANGUAGE},
        {"FUSEAU HORAIRE", "Fuseau horaire", XO_ICON_GLOBE, DO_TIMEZONE},
        {"LANGUE DU CLAVIER", "Langue du clavier", XO_ICON_KEYBOARD, DO_KEYMAP},
        /* V1.78.0 (the user's "la météo (avec une option de localisation dans Réglages)"): the place whose weather
         * the top bar shows ("": none, nothing asked of anyone), and its degrees. */
        {"LIEU DE LA METEO", "Lieu de la m\xe9t\xe9o", XO_ICON_GLOBE, DO_WEATHER_PLACE},
        {"DEGRES", "Temp\xe9rature en", XO_ICON_THERMOMETER, DO_WEATHER_UNIT}}},
    {"MANETTE, CLAVIER ET SOURIS", "Manette, clavier et souris", "Les essayer ; la souris \xe0 sa main. Gauche et "
     "droite : changer.", XO_ICON_GAMEPAD, 4, {
        {"ESSAI DE LA MANETTE", "Essai de la manette", XO_ICON_GAMEPAD, DO_PAD},
        {"ESSAI DU CLAVIER", "Essai du clavier", XO_ICON_KEYBOARD, DO_KEYBOARD},
        {"VITESSE DE LA SOURIS", "Vitesse de la souris", XO_ICON_PLAY, DO_MOUSE_SPEED},
        {"BOUTON PRINCIPAL DE LA SOURIS", "Bouton principal de la souris", XO_ICON_CHECK, DO_MOUSE_HAND}}},
    /* V1.78.0 (the user's "sons de démarrage et de menu"): the interface's own sounds (kernel/chime.c). */
    {"SON", "Son", "Les sons de l'interface. Gauche et droite : changer.", XO_ICON_VOLUME, 3, {
        {"SONS DU MENU", "Sons du menu", XO_ICON_VOLUME, DO_SOUNDS},
        {"SON DU DEMARRAGE", "Son du d\xe9marrage", XO_ICON_PLAY, DO_BOOT_SOUND},
        {"TITRES DES CD (INTERNET)", "Titres des CD (Internet)", XO_ICON_DISC, DO_CD_TITLES}}},     /* V1.80.0. */
    /* V1.36.0 (the user's "un module pour lire les lecteurs réseau, NAS, etc.", then "SMB", "garder sur la
     * clé"): what to reach and how; opened from Réseau, or by Fichiers and Multimédia when none is given. */
    /* V1.38.0 (the user's "comment enregistrer plusieurs serveurs ?"): four servers, one shown at a time;
     * a share left empty shows them all. */
    {"LECTEUR RESEAU", "Lecteur r\xe9seau", "Les dossiers partag\xe9s d'un NAS ou d'un PC (SMB), en lecture "
     "seule. Gauche et droite : un autre serveur.",
     XO_ICON_NETWORK, 7, {
        {"SERVEUR", "Serveur", XO_ICON_NETWORK, DO_NAS_SLOT},
        {"ADRESSE DU NAS", "Adresse du NAS", XO_ICON_NETWORK, DO_NAS_ADDRESS},
        {"DOSSIER PARTAGE", "Dossier partag\xe9", XO_ICON_FOLDER, DO_NAS_SHARE},
        {"UTILISATEUR", "Utilisateur", XO_ICON_INFO, DO_NAS_USER},
        {"MOT DE PASSE", "Mot de passe", XO_ICON_KEYBOARD, DO_NAS_PASSWORD},
        {"OUVRIR LE LECTEUR RESEAU", "Ouvrir le lecteur r\xe9seau", XO_ICON_FOLDER, DO_NAS_OPEN},
        {"OUBLIER LE LECTEUR RESEAU", "Oublier le lecteur r\xe9seau", XO_ICON_FORGET, DO_NAS_FORGET}}},
};
#define GROUP_COUNT (sizeof(groups) / sizeof(groups[0]))
#define NAS_GROUP GROUP_COUNT                   /* V1.36.0: the last one, opened from Réseau (menu.group). */
/* Réglages › Avancé (M129, the user's request, "tweets sauf si ta une
 * meilleure idée"): the console itself. The lights first; the fans wait. */
static const struct entry advanced[] = {
    {"VOYANTS (ESSAI)", "Voyants (essai)", XO_ICON_SPARKLES, DO_LEDS},
    {"SAUVEGARDE DES CLES ET DE LA NAND", "Sauvegarde des cl\xe9s et de la NAND", XO_ICON_LOCK, DO_BACKUP},  /* M130. */
    {"DESSIN PAR LA PUCE", "Dessin par la puce", XO_ICON_CPU, DO_CHIP_DRAW},                      /* V1.8.0. */
    {"INTERRUPTIONS DES APPAREILS", "Interruptions des appareils", XO_ICON_CPU, DO_DEVICE_IRQ},     /* V1.9.0. */
};
#define ADVANCED_COUNT (sizeof(advanced) / sizeof(advanced[0]))
/* Its lights, in the order kernel/main.c sends them (led_choice). */
static const char *const led_text[XO_MENU_LED_CHOICES] = {      /* V1.5.1: the Slim's are green only. */
    "QUATRE LUMIERES : COMME LA CONSOLE", "QUATRE LUMIERES : ALLUMEES", "QUATRE LUMIERES : ETEINTES",
    "QUATRE LUMIERES : SEULEMENT LA 1", "QUATRE LUMIERES : SEULEMENT LA 2", "QUATRE LUMIERES : SEULEMENT LA 3",
    "QUATRE LUMIERES : SEULEMENT LA 4", "QUATRE LUMIERES : UNE PAR UNE", "QUATRE LUMIERES : LE MOTIF DE LINUX",
    "LUMIERE CENTRALE : ALLUMEE", "LUMIERE CENTRALE : ETEINTE"};
static const char *const led_label[XO_MENU_LED_CHOICES] = {
    "Quatre lumi\xe8res : comme la console", "Quatre lumi\xe8res : allum\351es", "Quatre lumi\xe8res : \xe9teintes",
    "Quatre lumi\xe8res : seulement la 1", "Quatre lumi\xe8res : seulement la 2", "Quatre lumi\xe8res : seulement la 3",
    "Quatre lumi\xe8res : seulement la 4", "Quatre lumi\xe8res : une par une", "Quatre lumi\xe8res : le motif de Linux",
    "Lumi\xe8re centrale : allum\351e", "Lumi\xe8re centrale : \xe9teinte"};
static const char *const backdrop_text[XO_BACKDROP_STYLES] = {"LES DEUX", "VAGUES", "LUMIERES", "AURORE", "ARRETE"};
static const char *const backdrop_label[XO_BACKDROP_STYLES] = {"Les deux", "Vagues", "Lumi\xe8res", "Aurore", "Arr\xeat\xe9"};
static const char *const accent_text[XO_MENU_ACCENTS] = {"VIOLET", "BLEU", "VERT", "ORANGE", "ROSE"};
static const char *const accent_label[XO_MENU_ACCENTS] = {"Violet", "Bleu", "Vert", "Orange", "Rose"};
static const char *const rest_text[XO_MENU_RESTS] = {"5 MIN", "15 MIN", "JAMAIS"};
static const char *const rest_label[XO_MENU_RESTS] = {"5 min", "15 min", "Jamais"};

static struct {
    struct xo_menu_info info;
    u32 screen, selection, previous, shown_buttons, list_row;
    u32 section, advanced_row, led_row;
    u32 resolution_row, resolution_now, resolution_kept;   /* V1.14.0: 0 720p, 1 1080p. */
    u32 chip_wanted, chip_on;                   /* V1.8.0: the interface drawn by the chip. */
    u32 devices_wanted, devices_joined;         /* V1.9.0: the devices served by interrupt. */
    u32 programs, program;                      /* Found at the key's root; the one chosen. */
    char program_name[XO_MENU_PROGRAMS_MOST][XO_MENU_PROGRAM_NAME];
    char program_label[XO_MENU_PROGRAMS_MOST][XO_MENU_PROGRAM_LABEL];
    const u8 *program_picture[XO_MENU_PROGRAMS_MOST];             /* V1.22.0. */
    char program_text[XO_MENU_PROGRAMS_MOST][XO_MENU_PROGRAM_NAME + 8u];
    u32 games, game;                            /* V1.26.0: found in the key's folder Games; the one chosen. */
    char game_name[XO_MENU_PROGRAMS_MOST][XO_MENU_PROGRAM_NAME];
    char game_folder[XO_MENU_PROGRAMS_MOST][XO_MENU_GAME_FOLDER];
    char game_label[XO_MENU_PROGRAMS_MOST][XO_MENU_GAME_FOLDER];
    const u8 *game_picture[XO_MENU_PROGRAMS_MOST];
    char game_text[XO_MENU_PROGRAMS_MOST][XO_MENU_GAME_FOLDER + 8u];
    u32 consoles, console;                      /* V1.26.0: found in Games\Emulator; the one chosen. */
    char console_label[XO_MENU_CONSOLES_MOST][XO_MENU_CONSOLE_LABEL];
    char console_text[XO_MENU_CONSOLES_MOST][XO_MENU_CONSOLE_LABEL];
    char console_detail[XO_MENU_CONSOLES_MOST][XO_MENU_CONSOLE_LABEL];     /* V1.27.0: "365 jeux". */
    /* V1.32.0: each console's platform ("" none) and HomeBrew's; the cards before the games (a favourites' card,
     * a platform's: its first console, a console's); HomeBrew's card; a platform's page and its rows (a
     * platform: its first console; a console). */
    char console_maker[XO_MENU_CONSOLES_MOST][XO_MENU_CONSOLE_LABEL];
    u8 console_homebrew[XO_MENU_CONSOLES_MOST];
    u32 tops, homebrew, favorites;
    u8 top_what[XO_MENU_CONSOLES_MOST + 1u], top_index[XO_MENU_CONSOLES_MOST + 1u];
    char top_text[XO_MENU_CONSOLES_MOST + 1u][XO_MENU_CONSOLE_LABEL];
    char top_detail[XO_MENU_CONSOLES_MOST + 1u][XO_MENU_CONSOLE_LABEL];
    char homebrew_text[XO_MENU_CONSOLE_LABEL], homebrew_detail[XO_MENU_CONSOLE_LABEL];
    u32 page_homebrew, page_maker, page_row, page_back, page_count, from_page;
    u8 page_what[XO_MENU_CONSOLES_MOST], page_index[XO_MENU_CONSOLES_MOST];
    char page_text[XO_MENU_CONSOLES_MOST][XO_MENU_CONSOLE_LABEL], page_detail[XO_MENU_CONSOLES_MOST][XO_MENU_CONSOLE_LABEL];
    const u8 *marks;                            /* The list's favourites (the caller's). */
    /* V1.33.0: the logos (the caller's): each console's, its platform's, HomeBrew's; width | height << 16. */
    const u32 *console_logo[XO_MENU_CONSOLES_MOST], *maker_logo[XO_MENU_CONSOLES_MOST], *homebrew_logo;
    u32 console_logo_size[XO_MENU_CONSOLES_MOST], maker_logo_size[XO_MENU_CONSOLES_MOST], homebrew_logo_size;
    char page_heading[XO_MENU_CONSOLE_LABEL * 2u];
    u32 saved, fresh;                           /* The card's game has a state; X asked for a new game. */
    const char *rows, *rows_heading;            /* V1.26.0: a console's games (the caller's), their step. */
    u32 rows_stride, rows_count, row;
    /* V1.34.0: the search: the rows found (the caller's room), where the cursor is among those shown. */
    u32 *found;
    u32 found_most, found_count, at, searching, text_for, text_back;
    u32 tab_focus, tab_at;                      /* V1.77.0: the cursor among the tabs of a list in tiles; on which. */
    /* V1.78.0: the menu's sounds (0 none, 1 soft, 2 loud) and the start's; the top bar without its measures; the
     * weather's place as it was found ("": none) and its degrees; the buttons the last input saw pressed. */
    u32 sounds, boot_sound, bare_bar, fahrenheit, pressed_last;
    u32 system_files;                           /* V1.86.0: 1 when the browser shows the key's system files. */
    u32 disc_audio;                             /* V1.79.0: the disc just put in has sound tracks. */
    u32 resume_answered;                        /* V1.83.0: the PlayStation disc's question answered (A or X). */
    char disc_album[48], disc_artist[48];       /* V1.80.0: as MusicBrainz said them ("": not yet). */
    u32 cd_titles;                              /* V1.80.0: Réglages › Son: ask MusicBrainz. */
    char weather_place[32];
    char search[XO_MENU_SEARCH_BYTES];
    /* V1.36.0: the network drive as shown (the caller's copy); what was typed for it, until taken. */
    char nas_address[16], nas_share[64], nas_user[64];
    u32 nas_password, nas_ready, nas_from_network, answer_for;
    u32 nas_any, nas_slot, nas_target;          /* V1.38.0. */
    char answer[XO_KEYBOARD_MAX + 1u];
    const char *card_heading, *card_place, *card_lines, *card_note;
    u32 card_count;
    const char *card_facts;                     /* V1.50.0: the card's facts (the caller's), its console. */
    u32 card_facts_count, card_console;
    const u8 *row_consoles;                     /* V1.50.0: each row's console (the favourites; the caller's). */
    const u32 *picture;                         /* V1.27.0: the picture of the row picture_row (the caller's). */
    u32 picture_row, picture_width, picture_height, picture_state;
    u32 side_row, side_count;                   /* V1.27.0: the lines under it, for the row side_row. */
    char side[XO_MENU_SIDE_LINES][XO_MENU_CARD_WIDTH];
    u32 backdrop, motion, accent, rest;
    u32 group, group_row;                       /* V1.28.0: the sub-menu of Réglages open + 1 (0: none); its row. */
    /* V1.72.0: Réglages › Émulateurs: the row of the consoles' list, the console open, its page's row, its
     * keys' row; every console's settings. */
    u32 emus_row, emu, emu_row, emu_key_row;
    struct xo_emu_settings emu_settings[XO_EMU_MOST];
    u32 emus_ready;
    u32 net_boot;                               /* V1.29.0: Internet opened at power-on (the caller keeps it). */
    u32 timezone, mouse_speed, left_handed;     /* V1.30.0: kept by the caller too. */
    u32 languages, language;                    /* V1.51.0: found on the key; the one asked (0: French). */
    char language_name[XO_MENU_LANGUAGES][XO_MENU_LANGUAGE_NAME], language_text[XO_MENU_LANGUAGES][XO_MENU_LANGUAGE_NAME];
    u32 themes, theme;                          /* V1.52.0: found on the key; the one asked (0: Classique). */
    /* V1.54.0: the last game played; V1.76.0: the ones before it too (the arc's row "Reprendre"), the latest first. */
    u32 resumes, resume_chosen;
    u32 resume_index[XO_MENU_RECENTS];          /* V1.54.1: its console (XO_MENU_CONSOLES_MOST: not known). */
    u32 resume_kind[XO_MENU_RECENTS], resume_part[XO_MENU_RECENTS];     /* V1.77.0: a game, a film, a sound; how far. */
    char resume_label[XO_MENU_RECENTS][XO_MENU_LANGUAGE_NAME * 2], resume_text[XO_MENU_RECENTS][XO_MENU_LANGUAGE_NAME * 3];
    char resume_console[XO_MENU_RECENTS][XO_MENU_LANGUAGE_NAME * 2];
    char theme_name[XO_MENU_THEMES][XO_MENU_LANGUAGE_NAME], theme_text[XO_MENU_THEMES][XO_MENU_LANGUAGE_NAME];
    u32 media_kind, media_places, media_row;    /* V1.28.0: Multimédia's kind asked, where it is, the row chosen. */
    u32 key_absent;                             /* The caller's word: the key's cards greyed. */
} menu = {.motion = 1, .net_boot = 1, .mouse_speed = 1, .sounds = 1, .boot_sound = 1, .cd_titles = 1};

#define GAME_ROWS 14u                    /* V1.26.0: a console's games on one page. */
/* V1.77.0 (the draft "Arc": "les pages en grille avec leurs onglets"): in that layout a console's games are tiles,
 * four across and three rows a page; the cross goes both ways among them, and to the left of the first column are
 * the tabs: the favourites and every console, each a list one goes to from here. */
#define GRID_ACROSS 4u
#define GRID_ROWS 12u
static u32 list_grid(void) { return xo_theme_value(XO_THEME_LAYOUT) == 3u; }
static u32 game_rows(void) { return list_grid() ? GRID_ROWS : GAME_ROWS; }
static const u32 *tile_of(u32 row);             /* V1.80.0, below. */
/* V1.34.0: the rows shown (those found while searching), and the game of the one shown at `k`. */
static u32 shown_rows(void) { return menu.searching ? menu.found_count : menu.rows_count; }
static u32 real_row(u32 k) { return !menu.searching ? k : k < menu.found_count ? menu.found[k] : 0u; }
enum { TOP_FAVORITES, TOP_PLATFORM, TOP_CONSOLE };      /* V1.32.0 */
/* V1.26.0: the games of Games shown after the consoles, as many as the section has room for (V1.32.0: after
 * the cards before them, before HomeBrew's). */
static u32 games_shown(void) { return 0; }            /* V1.33.0: inside HomeBrew's card. */
static u32 homebrew_card(void) { return menu.homebrew || menu.games; }

/* V1.54.0: the card "Reprendre" first in Accueil, with a last game, when the theme lays Accueil out its own way. */
u32 xo_menu_resume_shown(void) { return menu.resumes && xo_theme_value(XO_THEME_LAYOUT) != 0u; }
/* V1.76.0: the arc's Accueil begins with every game kept; the other layouts with the last one. */
u32 xo_menu_recents(void) { return xo_theme_value(XO_THEME_LAYOUT) == 3u ? menu.resumes : xo_menu_resume_shown(); }

static u32 entry_count(u32 s) {
    if (s >= XO_MENU_SECTIONS) return 0;
    return sections[s].count + (s == XO_MENU_SECTION_HOME ? xo_menu_recents() : 0u)
           + (s == XO_MENU_SECTION_PROGRAMS ? menu.programs : 0u)
           + (s == XO_MENU_SECTION_GAMES ? menu.tops + games_shown() + homebrew_card() : 0u);
}

/* ---- V1.32.0: platforms ---- */
static u32 any_case(const char *a, const char *b) {
    u32 k = 0;
    for (; a[k] && b[k]; ++k) {
        u32 x = (u8)a[k], y = (u8)b[k];
        if ((x >= 'a' && x <= 'z' ? x - 32u : x) != (y >= 'a' && y <= 'z' ? y - 32u : y)) return 0;
    }
    return !a[k] && !b[k];
}

/* V1.77.0: the tabs of a list in tiles: the favourites when there are some, then every console; the one whose list
 * is shown (its number; past the last: none of them, as the last game's card). */
static u32 tabs_count(void) { return (menu.favorites ? 1u : 0u) + menu.consoles; }
static u32 tab_now(void) {
    u32 fav = menu.favorites ? 1u : 0u;
    if (menu.row_consoles) return fav && menu.rows_heading && any_case(menu.rows_heading, "Favoris") ? 0u : tabs_count();
    return menu.console < menu.consoles ? menu.console + fav : tabs_count();
}

static u32 words(char *out, u32 n, const char *text) {
    while (text && *text && n + 1u < XO_MENU_CONSOLE_LABEL) out[n++] = *text++;
    out[n] = 0;
    return n;
}

static u32 number(char *out, u32 n, u32 value) {
    char digits[10];
    u32 d = 0;
    do {
        digits[d++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value && d < 10u);
    while (d && n + 1u < XO_MENU_CONSOLE_LABEL) out[n++] = digits[--d];
    out[n] = 0;
    return n;
}

/* V1.34.0: the same for an array of `room` bytes. */
static u32 text_in(char *out, u32 room, u32 n, const char *text) {
    while (text && *text && n + 1u < room) out[n++] = *text++;
    out[n] = 0;
    return n;
}

static u32 number_in(char *out, u32 room, u32 n, u32 value) {
    char digits[10];
    u32 d = 0;
    do {
        digits[d++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value && d < 10u);
    while (d && n + 1u < room) out[n++] = digits[--d];
    out[n] = 0;
    return n;
}

/* The first console of the platform of console `c` (the same folder, the same side: Emulator or HomeBrew). */
static u32 platform_first(u32 c) {
    for (u32 k = 0; k < c; ++k)
        if (menu.console_homebrew[k] == menu.console_homebrew[c] && menu.console_maker[k][0]
            && any_case(menu.console_maker[k], menu.console_maker[c]))
            return k;
    return c;
}

static u32 platform_consoles(u32 c) {
    u32 count = 0;
    for (u32 k = 0; k < menu.consoles; ++k)
        count += menu.console_homebrew[k] == menu.console_homebrew[c] && menu.console_maker[k][0]
                 && any_case(menu.console_maker[k], menu.console_maker[c]);
    return count;
}

/* "NINTENDO : 2 CONSOLES" and "2 consoles". */
static void platform_words(u32 c, char *text, char *detail) {
    char plain[XO_MENU_CONSOLE_LABEL];
    u32 count = platform_consoles(c);
    xo_games_plain(menu.console_maker[c], plain, sizeof(plain));
    u32 n = words(text, 0, plain);
    n = words(text, n, " : ");
    n = number(text, n, count);
    words(text, n, count == 1u ? " CONSOLE" : " CONSOLES");
    n = number(detail, 0, count);
    words(detail, n, count == 1u ? " console" : " consoles");
}

static void tops_make(void) {
    menu.tops = menu.homebrew = 0;
    if (menu.favorites) {
        u32 n = words(menu.top_text[0], 0, "FAVORIS : ");
        n = number(menu.top_text[0], n, menu.favorites);
        words(menu.top_text[0], n, menu.favorites == 1u ? " JEU" : " JEUX");
        n = number(menu.top_detail[0], 0, menu.favorites);
        words(menu.top_detail[0], n, menu.favorites == 1u ? " jeu" : " jeux");
        menu.top_what[0] = TOP_FAVORITES;
        menu.tops = 1;
    }
    for (u32 c = 0; c < menu.consoles; ++c) {
        if (menu.console_homebrew[c]) {
            menu.homebrew++;
            continue;
        }
        if (menu.tops + 2u >= XO_MENU_ENTRIES_MOST) continue;   /* Room for HomeBrew's card and the files. */
        if (menu.console_maker[c][0] && platform_first(c) != c) continue;
        u32 t = menu.tops++;
        menu.top_index[t] = (u8)c;
        menu.top_what[t] = menu.console_maker[c][0] ? TOP_PLATFORM : TOP_CONSOLE;
        if (menu.top_what[t] == TOP_PLATFORM) platform_words(c, menu.top_text[t], menu.top_detail[t]);
    }
    /* V1.33.0: "1 jeu, 2 consoles". */
    u32 n = words(menu.homebrew_text, 0, "HOMEBREW : "), d = 0;
    if (menu.games) {
        n = number(menu.homebrew_text, n, menu.games);
        n = words(menu.homebrew_text, n, menu.games == 1u ? " JEU" : " JEUX");
        d = number(menu.homebrew_detail, 0, menu.games);
        d = words(menu.homebrew_detail, d, menu.games == 1u ? " jeu" : " jeux");
    }
    if (menu.homebrew || !menu.games) {
        if (menu.games) {
            n = words(menu.homebrew_text, n, ", ");
            d = words(menu.homebrew_detail, d, ", ");
        }
        n = number(menu.homebrew_text, n, menu.homebrew);
        words(menu.homebrew_text, n, menu.homebrew == 1u ? " CONSOLE" : " CONSOLES");
        d = number(menu.homebrew_detail, d, menu.homebrew);
        words(menu.homebrew_detail, d, menu.homebrew == 1u ? " console" : " consoles");
    }
}

/* A platform's page: its consoles; HomeBrew's (page_maker 0): its platforms, and its consoles without one. */
static void page_make(void) {
    u32 maker = menu.page_maker ? menu.page_maker - 1u : 0u;
    menu.page_count = 0;
    /* V1.33.0: HomeBrew's page: the XenonOS games of Games first. */
    for (u32 g = 0; menu.page_homebrew && !menu.page_maker && g < menu.games && menu.page_count < XO_MENU_CONSOLES_MOST; ++g) {
        u32 r = menu.page_count++;
        menu.page_what[r] = 2u;
        menu.page_index[r] = (u8)g;
        words(menu.page_text[r], 0, menu.game_text[g]);
        words(menu.page_detail[r], 0, "Jeu XenonOS");
    }
    for (u32 c = 0; c < menu.consoles && menu.page_count < XO_MENU_CONSOLES_MOST; ++c) {
        if (menu.console_homebrew[c] != menu.page_homebrew) continue;
        u32 r = menu.page_count, platform = 0;
        if (menu.page_maker) {
            if (maker >= menu.consoles || !menu.console_maker[c][0] || !any_case(menu.console_maker[c], menu.console_maker[maker]))
                continue;
        } else if (menu.console_maker[c][0]) {
            if (platform_first(c) != c) continue;
            platform = 1;
        }
        menu.page_what[r] = (u8)platform;
        menu.page_index[r] = (u8)c;
        if (platform) {
            platform_words(c, menu.page_text[r], menu.page_detail[r]);
        } else {
            words(menu.page_text[r], 0, menu.console_text[c]);
            words(menu.page_detail[r], 0, menu.console_detail[c]);
        }
        menu.page_count++;
    }
    if (menu.page_row >= menu.page_count) menu.page_row = 0;
}

/* The entry, or 0. In the programs' section the programs come first. */
static const struct entry *entry_of(u32 s, u32 i, struct entry *spare) {
    if (i >= entry_count(s)) return 0;
    if (s == XO_MENU_SECTION_HOME && xo_menu_recents()) {          /* V1.54.0; V1.76.0: one card a game kept. */
        if (i < xo_menu_recents()) {
            spare->text = menu.resume_text[i];
            spare->label = "Reprendre";
            spare->icon = XO_ICON_PLAY;
            spare->what = DO_RESUME;
            return spare;
        }
        i -= xo_menu_recents();
    }
    if (s == XO_MENU_SECTION_PROGRAMS && i < menu.programs) {
        spare->text = menu.program_text[i];
        spare->label = menu.program_label[i];
        spare->icon = XO_ICON_PLAY;
        spare->what = DO_PROGRAM;
        return spare;
    }
    if (s == XO_MENU_SECTION_PROGRAMS) i -= menu.programs;
    if (s == XO_MENU_SECTION_GAMES && i < menu.tops) {      /* V1.26.0: the consoles first (V1.32.0: platforms), */
        u32 c = menu.top_index[i];
        spare->icon = menu.top_what[i] == TOP_FAVORITES ? XO_ICON_SPARKLES : XO_ICON_GAMEPAD;
        spare->what = menu.top_what[i] == TOP_FAVORITES ? DO_FAVORITES : menu.top_what[i] == TOP_PLATFORM ? DO_PLATFORM
                                                                                                      : DO_CONSOLE;
        spare->text = menu.top_what[i] == TOP_CONSOLE ? menu.console_text[c] : menu.top_text[i];
        spare->label = menu.top_what[i] == TOP_FAVORITES ? "Favoris"
                       : menu.top_what[i] == TOP_PLATFORM ? menu.console_maker[c] : menu.console_label[c];
        return spare;
    }
    if (s == XO_MENU_SECTION_GAMES) i -= menu.tops;
    if (s == XO_MENU_SECTION_GAMES && i < games_shown()) {  /* then the games, as the programs. */
        spare->text = menu.game_text[i];
        spare->label = menu.game_label[i];
        spare->icon = XO_ICON_GAMEPAD;
        spare->what = DO_GAME;
        return spare;
    }
    if (s == XO_MENU_SECTION_GAMES) i -= games_shown();
    if (s == XO_MENU_SECTION_GAMES && homebrew_card() && i == 0) {  /* V1.32.0: HomeBrew, after the games. */
        spare->text = menu.homebrew_text;
        spare->label = "HomeBrew";
        spare->icon = XO_ICON_GAMEPAD;
        spare->what = DO_HOMEBREW;
        return spare;
    }
    if (s == XO_MENU_SECTION_GAMES && homebrew_card()) i -= 1u;
    return &sections[s].entry[i];
}

static void game_picture_view(void);
static const u32 *logo_of(const u32 *points, u32 size, u32 *width, u32 *height);

/* V1.50.0: where console `c` is ("Nintendo · Super Nintendo", "HomeBrew · NES"), `between` the parts (" - " for
 * the text screen, which has no "·"); 0 when there is no such console. */
static u32 console_where(u32 c, char *out, u32 room, const char *between) {
    out[0] = 0;
    if (c >= menu.consoles) return 0;
    u32 n = menu.console_homebrew[c] ? text_in(out, room, 0, "HomeBrew") : 0u;
    if (menu.console_maker[c][0]) {
        if (n) n = text_in(out, room, n, between);
        n = text_in(out, room, n, menu.console_maker[c]);
    }
    if (n) n = text_in(out, room, n, between);
    return text_in(out, room, n, menu.console_label[c]);
}

/* The console of the list's row `i`: the favourites' own, else XO_MENU_CONSOLES_MOST. */
static u32 row_console(u32 i) {
    return menu.row_consoles && i < menu.rows_count && menu.row_consoles[i] < menu.consoles ? menu.row_consoles[i]
                                                                                               : XO_MENU_CONSOLES_MOST;
}

/* V1.30.0: the time zones (include/menu.h). */
static const struct xo_timezone zones[XO_TIMEZONES] = {
    {"PARIS, BRUXELLES (UTC+1)", "Paris, Bruxelles (UTC+1)", 60, XO_SUMMER_EUROPE},
    {"LONDRES, LISBONNE (UTC)", "Londres, Lisbonne (UTC)", 0, XO_SUMMER_EUROPE},
    {"ATHENES, HELSINKI (UTC+2)", "Ath\xe8nes, Helsinki (UTC+2)", 120, XO_SUMMER_EUROPE},
    {"TEMPS UNIVERSEL (UTC)", "Temps universel (UTC)", 0, XO_SUMMER_NONE},
    {"MONTREAL, NEW YORK (UTC-5)", "Montr\xe9" "al, New York (UTC-5)", -300, XO_SUMMER_AMERICA},
    {"GUADELOUPE, MARTINIQUE (UTC-4)", "Guadeloupe, Martinique (UTC-4)", -240, XO_SUMMER_NONE},
    {"GUYANE (UTC-3)", "Guyane (UTC-3)", -180, XO_SUMMER_NONE},
    {"MAYOTTE (UTC+3)", "Mayotte (UTC+3)", 180, XO_SUMMER_NONE},
    {"LA REUNION (UTC+4)", "La R\xe9union (UTC+4)", 240, XO_SUMMER_NONE},
    {"NOUVELLE-CALEDONIE (UTC+11)", "Nouvelle-Cal\xe9" "donie (UTC+11)", 660, XO_SUMMER_NONE},
    {"POLYNESIE (UTC-10)", "Polyn\xe9sie (UTC-10)", -600, XO_SUMMER_NONE},
};
static const char *const keymap_label[XO_KEYMAP_LAYOUTS] = {
    "AZERTY France", "AZERTY Belgique", "QWERTY \xc9tats-Unis", "QWERTY Royaume-Uni", "QWERTZ Allemagne",
    "QWERTY Espagne", "QWERTY Italie"};
static const char *const speed_text[XO_MOUSE_SPEEDS] = {"LENTE", "NORMALE", "RAPIDE", "TRES RAPIDE"};
static const char *const speed_label[XO_MOUSE_SPEEDS] = {"Lente", "Normale", "Rapide", "Tr\xe8s rapide"};

const struct xo_timezone *xo_menu_timezone_info(u32 zone) { return &zones[zone < XO_TIMEZONES ? zone : 0u]; }
u32 xo_menu_timezone(void) { return menu.timezone; }
u32 xo_menu_mouse_speed(void) { return menu.mouse_speed; }
u32 xo_menu_mouse_left_handed(void) { return menu.left_handed; }

/* V1.28.0: a setting's value as the text screen writes it, and as it is drawn; 0 when it has none. */
static const char *value_text(u32 what) {
    static char slot_text[] = "1 SUR 4";
    if (what == DO_NAS_SLOT) {                                      /* V1.38.0. */
        slot_text[0] = (char)('1' + menu.nas_slot);
        return slot_text;
    }
    if (what == DO_NAS_ADDRESS) return menu.nas_address[0] ? menu.nas_address : "AUCUNE";      /* V1.36.0. */
    if (what == DO_NAS_SHARE) return menu.nas_share[0] ? menu.nas_share : "TOUS";
    if (what == DO_NAS_USER) return menu.nas_user[0] ? menu.nas_user : "INVITE";
    if (what == DO_NAS_PASSWORD) return menu.nas_password ? "GARDE" : "AUCUN";
    if (what == DO_TIMEZONE) return zones[menu.timezone].text;                 /* V1.30.0. */
    if (what == DO_KEYMAP) return xo_keymap_name(xo_keymap_selected());
    if (what == DO_MOUSE_SPEED) return speed_text[menu.mouse_speed];
    if (what == DO_MOUSE_HAND) return menu.left_handed ? "DROIT" : "GAUCHE";
    if (what == DO_LANGUAGE) return menu.language ? menu.language_text[menu.language - 1u] : "FRANCAIS";     /* V1.51.0. */
    if (what == DO_THEME) return menu.theme ? menu.theme_text[menu.theme - 1u] : "CLASSIQUE";               /* V1.52.0. */
    if (what == DO_SOUNDS) return menu.sounds == 2u ? "FORTS" : menu.sounds ? "DOUX" : "NON";               /* V1.78.0. */
    if (what == DO_BOOT_SOUND) return menu.boot_sound ? "OUI" : "NON";
    if (what == DO_CD_TITLES) return menu.cd_titles ? "OUI" : "NON";               /* V1.80.0. */
    if (what == DO_BAR) return menu.bare_bar ? "NON" : "OUI";
    if (what == DO_SYSTEM_FILES) return menu.system_files ? "AFFICHES" : "CACHES";     /* V1.86.0. */
    if (what == DO_WEATHER_UNIT) return menu.fahrenheit ? "FAHRENHEIT" : "CELSIUS";
    if (what == DO_WEATHER_PLACE) return menu.weather_place[0] ? "CHOISI" : "AUCUN";    /* Never written out: the user's. */
    return what == DO_BACKDROP ? backdrop_text[menu.backdrop] : what == DO_MOTION ? (menu.motion ? "OUI" : "NON")
         : what == DO_ACCENT ? accent_text[menu.accent] : what == DO_REST ? rest_text[menu.rest]
         : what == DO_RESOLUTION ? (menu.resolution_now ? "1080P" : "720P") : what == DO_LANGUAGE ? "CHOISIE"
         : what == DO_NET_BOOT ? (menu.net_boot ? "OUI" : "NON") : 0;
}
static const char *value_label(u32 what) {
    static char slot_label[] = "1 sur 4";
    if (what == DO_NAS_SLOT) {                                      /* V1.38.0. */
        slot_label[0] = (char)('1' + menu.nas_slot);
        return slot_label;
    }
    if (what == DO_NAS_ADDRESS) return menu.nas_address[0] ? menu.nas_address : "Aucune";     /* V1.36.0. */
    if (what == DO_NAS_SHARE) return menu.nas_share[0] ? menu.nas_share : "Tous";
    if (what == DO_NAS_USER) return menu.nas_user[0] ? menu.nas_user : "Invit\xe9";
    if (what == DO_NAS_PASSWORD) return menu.nas_password ? "Gard\xe9" : "Aucun";
    if (what == DO_TIMEZONE) return zones[menu.timezone].label;                /* V1.30.0. */
    if (what == DO_KEYMAP) return keymap_label[xo_keymap_selected() % XO_KEYMAP_LAYOUTS];
    if (what == DO_MOUSE_SPEED) return speed_label[menu.mouse_speed];
    if (what == DO_MOUSE_HAND) return menu.left_handed ? "Droit" : "Gauche";
    if (what == DO_LANGUAGE) return menu.language ? menu.language_name[menu.language - 1u] : "Fran\xe7" "ais";
    if (what == DO_THEME) return menu.theme ? menu.theme_name[menu.theme - 1u] : "Classique";
    if (what == DO_SOUNDS) return menu.sounds == 2u ? "Forts" : menu.sounds ? "Doux" : "Non";               /* V1.78.0. */
    if (what == DO_BOOT_SOUND) return menu.boot_sound ? "Oui" : "Non";
    if (what == DO_CD_TITLES) return menu.cd_titles ? "Oui" : "Non";               /* V1.80.0. */
    if (what == DO_BAR) return menu.bare_bar ? "Non" : "Oui";
    if (what == DO_SYSTEM_FILES) return menu.system_files ? "Affich\xe9s" : "Cach\xe9s";     /* V1.86.0. */
    if (what == DO_WEATHER_UNIT) return menu.fahrenheit ? "\xb0" "F" : "\xb0" "C";
    if (what == DO_WEATHER_PLACE) return menu.weather_place[0] ? menu.weather_place : "Aucun";
    return what == DO_BACKDROP ? backdrop_label[menu.backdrop] : what == DO_MOTION ? (menu.motion ? "Oui" : "Non")
         : what == DO_ACCENT ? accent_label[menu.accent] : what == DO_REST ? rest_label[menu.rest]
         : what == DO_RESOLUTION ? (menu.resolution_now ? "1080p" : "720p") : what == DO_LANGUAGE ? "Choisie"
         : what == DO_NET_BOOT ? (menu.net_boot ? "Oui" : "Non") : 0;
}

/* V1.30.0: a setting one step on (`forward`) or back; 1 when it is one, then the caller keeps it. */
static u32 cycle(u32 what, u32 forward) {
    u32 step;
    switch (what) {
    case DO_BACKDROP: step = forward ? 1u : XO_BACKDROP_STYLES - 1u; menu.backdrop = (menu.backdrop + step) % XO_BACKDROP_STYLES; return 1;
    case DO_MOTION: menu.motion = !menu.motion; return 1;
    case DO_ACCENT: step = forward ? 1u : XO_MENU_ACCENTS - 1u; menu.accent = (menu.accent + step) % XO_MENU_ACCENTS; return 1;
    case DO_REST: step = forward ? 1u : XO_MENU_RESTS - 1u; menu.rest = (menu.rest + step) % XO_MENU_RESTS; return 1;
    case DO_NET_BOOT: menu.net_boot = !menu.net_boot; return 1;
    case DO_TIMEZONE: step = forward ? 1u : XO_TIMEZONES - 1u; menu.timezone = (menu.timezone + step) % XO_TIMEZONES; return 1;
    case DO_KEYMAP:
        step = forward ? 1u : XO_KEYMAP_LAYOUTS - 1u;
        xo_keymap_select((xo_keymap_selected() + step) % XO_KEYMAP_LAYOUTS);
        return 1;
    case DO_MOUSE_SPEED:
        step = forward ? 1u : XO_MOUSE_SPEEDS - 1u;
        menu.mouse_speed = (menu.mouse_speed + step) % XO_MOUSE_SPEEDS;
        return 1;
    case DO_MOUSE_HAND: menu.left_handed = !menu.left_handed; return 1;
    case DO_SOUNDS: menu.sounds = (menu.sounds + (forward ? 1u : 2u)) % 3u; return 1;         /* V1.78.0. */
    case DO_BOOT_SOUND: menu.boot_sound = !menu.boot_sound; return 1;
    case DO_CD_TITLES: menu.cd_titles = !menu.cd_titles; return 1;                  /* V1.80.0. */
    case DO_BAR: menu.bare_bar = !menu.bare_bar; return 1;
    case DO_SYSTEM_FILES: menu.system_files = !menu.system_files; return 1;         /* V1.86.0. */
    case DO_WEATHER_UNIT: menu.fahrenheit = !menu.fahrenheit; return 1;
    case DO_NAS_SLOT: menu.nas_slot = (menu.nas_slot + (forward ? 1u : 3u)) % 4u; return 1;      /* V1.38.0. */
    case DO_LANGUAGE:                                   /* V1.51.0: French, then those of the key. */
        if (!menu.languages) return 0;
        menu.language = (menu.language + (forward ? 1u : menu.languages)) % (menu.languages + 1u);
        return 1;
    case DO_THEME:                                      /* V1.52.0: Classique, then those of the key. */
        if (!menu.themes) return 0;
        menu.theme = (menu.theme + (forward ? 1u : menu.themes)) % (menu.themes + 1u);
        return 1;
    default: return 0;
    }
}

static void show(u32 screen);

void xo_menu_set_languages(const char *names, u32 count, u32 chosen) {
    menu.languages = names ? (count < XO_MENU_LANGUAGES ? count : XO_MENU_LANGUAGES) : 0u;
    for (u32 k = 0; k < menu.languages; ++k) {
        u32 n = 0;
        for (; n + 1u < XO_MENU_LANGUAGE_NAME && names[k * XO_MENU_LANGUAGE_NAME + n]; ++n)
            menu.language_name[k][n] = names[k * XO_MENU_LANGUAGE_NAME + n];
        menu.language_name[k][n] = 0;
        xo_games_plain(menu.language_name[k], menu.language_text[k], XO_MENU_LANGUAGE_NAME);
    }
    menu.language = chosen <= menu.languages ? chosen : 0u;
    if (menu.screen == XO_MENU_GROUP || menu.screen == XO_MENU_MAIN) show(menu.screen);     /* In it at once. */
}

u32 xo_menu_language(void) { return menu.language; }

void xo_menu_set_themes(const char *names, u32 count, u32 chosen) {
    menu.themes = names ? (count < XO_MENU_THEMES ? count : XO_MENU_THEMES) : 0u;
    for (u32 k = 0; k < menu.themes; ++k) {
        u32 n = 0;
        for (; n + 1u < XO_MENU_LANGUAGE_NAME && names[k * XO_MENU_LANGUAGE_NAME + n]; ++n)
            menu.theme_name[k][n] = names[k * XO_MENU_LANGUAGE_NAME + n];
        menu.theme_name[k][n] = 0;
        xo_games_plain(menu.theme_name[k], menu.theme_text[k], XO_MENU_LANGUAGE_NAME);
    }
    menu.theme = chosen <= menu.themes ? chosen : 0u;
    if (menu.screen == XO_MENU_GROUP) show(menu.screen);
}

u32 xo_menu_theme(void) { return menu.theme; }

void xo_menu_grid(u32 count, u32 tiles, u32 *rows, u32 *per_row) {
    u32 r = count <= 5u ? 1u : !tiles || count <= 10u ? 2u : 3u;
    if (!tiles && xo_theme_value(XO_THEME_LAYOUT) == 3u) r = 1u;        /* V1.76.0: the arc's cards are one row, that slides. */
    *rows = r;
    *per_row = count ? (count + r - 1u) / r : 1u;
}

/* V1.51.1: the card above (step -1) or below (+1) card `at` of `count`, the nearest as they are drawn (each row
 * centred); past the first or the last row, round to the other end; on one row, the one before or after as before. */
static u32 grid_step(u32 at, u32 count, u32 tiles, int step) {
    u32 rows = 1, per = 1;
    if (!count) return 0;
    xo_menu_grid(count, tiles, &rows, &per);
    if (rows < 2u) return (at + (step > 0 ? 1u : count - 1u)) % count;
    u32 row = at / per, to = (row + (step > 0 ? 1u : rows - 1u)) % rows;
    u32 in_row = row + 1u < rows ? per : count - row * per, n = to + 1u < rows ? per : count - to * per;
    int here = 2 * (int)(at % per) - ((int)in_row - 1), best = 0, gap = 0x7fffffff;
    for (u32 k = 0; k < n; ++k) {
        int d = 2 * (int)k - ((int)n - 1) - here;
        if (d < 0) d = -d;
        if (d < gap) {
            gap = d;
            best = (int)k;
        }
    }
    return to * per + (u32)best;
}

void xo_menu_set_region(u32 zone, u32 keyboard, u32 mouse_speed, u32 left_handed) {
    menu.timezone = zone < XO_TIMEZONES ? zone : 0u;
    xo_keymap_select(keyboard < XO_KEYMAP_LAYOUTS ? keyboard : 0u);
    menu.mouse_speed = mouse_speed < XO_MOUSE_SPEEDS ? mouse_speed : 1u;
    menu.left_handed = left_handed == 1u;
}

/* V1.28.0: where a page opened from a sub-menu of Réglages goes back to: that sub-menu. */
static u32 home(void) { return menu.group ? XO_MENU_GROUP : XO_MENU_MAIN; }

/* ---- V1.72.0: Réglages › Émulateurs ---- */
#define EMU_ROWS 4u
/* Every console's first settings, until the caller gives REGLAGES.SAV's. */
static void emus_first(void) {
    if (menu.emus_ready) return;
    for (u32 i = 0; i < XO_EMU_MOST; ++i) xo_emu_usual(i, &menu.emu_settings[i]);
    menu.emus_ready = 1;
}

static u32 emu_open(void) {
    emus_first();
    return menu.emu < xo_emu_count() && menu.emu < XO_EMU_MOST ? menu.emu : 0u;
}

const struct xo_emu_settings *xo_menu_emu(u32 index) {
    emus_first();
    return &menu.emu_settings[index < XO_EMU_MOST ? index : 0u];
}

void xo_menu_set_emu(u32 index, const struct xo_emu_settings *settings) {
    emus_first();
    if (index < XO_EMU_MOST && settings) menu.emu_settings[index] = *settings;
}

static void title(const char *text) {
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts(text);
    xo_console_puts("\n\n");
    xo_console_color(XO_WHITE);
}

static void hint(const char *text) {
    xo_console_color(XO_GREY);
    xo_console_putc('\n');
    xo_console_puts(text);
    xo_console_putc('\n');
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
}

static void show(u32 screen) {
    menu.screen = screen;
    switch (screen) {
    case XO_MENU_MAIN: {
        menu.group = 0;                                 /* V1.28.0: the sections: no sub-menu open. */
        title("XENONOS " XO_VERSION);
        xo_console_color(XO_TITLE);
        xo_console_puts(sections[menu.section].text);
        xo_console_color(XO_GREY);
        xo_console_puts("   LB : ");
        xo_console_puts(sections[(menu.section + XO_MENU_SECTIONS - 1u) % XO_MENU_SECTIONS].text);
        xo_console_puts("   RB : ");
        xo_console_puts(sections[(menu.section + 1u) % XO_MENU_SECTIONS].text);
        xo_console_puts("\n\n");
        struct entry spare;
        u32 count = entry_count(menu.section);
        for (u32 i = 0; i < XO_MENU_ENTRIES_MOST; ++i) {
            const struct entry *e = entry_of(menu.section, i, &spare);
            if (e) {
                xo_console_color(i == menu.selection ? XO_TITLE : XO_WHITE);
                xo_console_puts(i == menu.selection ? "> " : "  ");
                xo_console_puts(e->text);
                if (e->what == DO_BACKDROP) {
                    xo_console_puts(" : ");
                    xo_console_puts(backdrop_text[menu.backdrop]);
                } else if (e->what == DO_MOTION) {
                    xo_console_puts(menu.motion ? " : OUI" : " : NON");
                } else if (e->what == DO_ACCENT) {
                    xo_console_puts(" : ");
                    xo_console_puts(accent_text[menu.accent]);
                } else if (e->what == DO_REST) {
                    xo_console_puts(" : ");
                    xo_console_puts(rest_text[menu.rest]);
                }
            }
            xo_console_putc('\n');
        }
        (void)count;
        hint("LB RB : SECTIONS   CROIX : CHOISIR   A : OUVRIR");
        break;
    }
    case XO_MENU_GROUP: {                               /* V1.28.0: a sub-menu of Réglages. */
        const struct group *g = &groups[menu.group ? menu.group - 1u : 0u];
        title(g->text);
        xo_view_begin(XO_VIEW_LIST, g->icon, g->label);
        xo_view_place(g->place);
        for (u32 i = 0; i < g->count; ++i) {
            const struct entry *e = &g->entry[i];
            const char *value = value_text(e->what);
            xo_console_color(i == menu.group_row ? XO_TITLE : XO_WHITE);
            xo_console_puts(i == menu.group_row ? "> " : "  ");
            xo_console_puts(e->text);
            if (value) {
                xo_console_puts(" : ");
                xo_console_puts(value);
            }
            xo_console_putc('\n');
            const char *label = value_label(e->what);
            xo_view_row(e->icon, e->label, label ? label : "", i == menu.group_row ? XO_VIEW_CHOSEN : 0u);
        }
        if (menu.group - 1u == DO_GROUP_LANGUAGE - DO_GROUP_NETWORK && menu.group_row == 0u && !menu.languages) {
            xo_console_puts("\nAUTRES LANGUES : LEURS FICHIERS DANS APP\\LANGUES, SUR LA CLE.\n");   /* V1.51.0. */
            xo_view_line("Autres langues : leurs fichiers dans APP\\Langues, sur la cl\xe9.", XO_TONE_DIM);
        }
        /* V1.78.0: whose data the weather is (Open-Meteo's, under CC BY 4.0: its licence asks that it be said) and
         * what leaves the console for it, said where the place is chosen. */
        if (menu.group - 1u == DO_GROUP_LANGUAGE - DO_GROUP_NETWORK && (menu.group_row == 3u || menu.group_row == 4u)) {
            xo_console_puts("\nMETEO : OPEN-METEO (CC BY 4.0). SEUL LE LIEU LUI EST ENVOYE.\n");
            xo_view_line("M\xe9t\xe9o : donn\xe9" "es d'Open-Meteo (open-meteo.com, CC BY 4.0). Seul le lieu lui est envoy\xe9.",
                         XO_TONE_DIM);
        }
        /* V1.80.0: whose the titles of the CDs are and what leaves the console for them, said on their row. */
        if (menu.group - 1u == DO_GROUP_SOUND - DO_GROUP_NETWORK && menu.group_row == 2u) {
            xo_console_puts("\nTITRES DES CD : MUSICBRAINZ. SEUL L'ID DU DISQUE EST ENVOYE.\n");
            xo_view_line("Titres des CD : MusicBrainz (musicbrainz.org). Seul l'identifiant du disque lui est envoy\xe9.",
                         XO_TONE_DIM);
        }
        if (menu.group - 1u == DO_GROUP_LOOK - DO_GROUP_NETWORK && menu.group_row == 3u && !menu.themes) {
            xo_console_puts("\nAUTRES THEMES : LEURS DOSSIERS DANS APP\\THEMES, SUR LA CLE.\n");   /* V1.52.0. */
            xo_view_line("Autres th\xe8mes : leurs dossiers dans APP\\Themes, sur la cl\xe9.", XO_TONE_DIM);
        }
        /* V1.78.0 (the user's "les sous-menus"): the other sub-menus of Réglages are a press of LB or RB away; the
         * layout "arc" shows them as tabs down the left (the network drive's page is Réseau's own). */
        if (list_grid()) {
            const struct section *settings = &sections[XO_MENU_SECTION_SETTINGS];
            u32 shown = menu.group == NAS_GROUP ? 1u : menu.group;
            for (u32 i = 0; i < settings->count; ++i) {
                u32 what = settings->entry[i].what;
                if (what < DO_GROUP_NETWORK || what - DO_GROUP_NETWORK + 1u >= NAS_GROUP) continue;
                xo_view_tab(settings->entry[i].label, "", what - DO_GROUP_NETWORK + 1u == shown ? XO_VIEW_CHOSEN : 0u);
            }
        }
        hint("CROIX : CHOISIR   A : OUVRIR   LB RB : SOUS-MENU   B : RETOUR");
        xo_view_key(XO_BUTTON_CROSS, "Choisir");
        xo_view_key(XO_BUTTON_A, "Ouvrir");
        if (menu.group != NAS_GROUP) xo_view_key(XO_VIEW_BUTTONS | 1u << XO_BUTTON_LB | 1u << XO_BUTTON_RB, "Sous-menu");
        xo_view_key(XO_BUTTON_B, "Retour");
        break;
    }
    case XO_MENU_MEDIA_CHOICE: {                        /* V1.28.0: on the hard disk and on the key. */
        static const char *const kind_text[XO_MEDIA_KINDS] = {"IMAGES", "MUSIQUE", "VIDEOS"};
        static const char *const kind_label[XO_MEDIA_KINDS] = {"Images", "Musique", "Vid\xe9os"};
        static const char *const place_text[2] = {"DISQUE DUR", "CLE USB"};
        static const char *const place_label[2] = {"Disque dur", "Cl\xe9 USB"};
        u32 kind = menu.media_kind < XO_MEDIA_KINDS ? menu.media_kind : 0u;
        title(kind_text[kind]);
        xo_console_puts("SUR LE DISQUE DUR ET SUR LA CLE USB.\n\n");
        xo_view_begin(XO_VIEW_LIST, kind == 0u ? XO_ICON_IMAGE : kind == 1u ? XO_ICON_MUSIC : XO_ICON_VIDEO, kind_label[kind]);
        xo_view_place("Sur le disque dur et sur la cl\xe9 USB.");
        for (u32 i = 0; i < 2u; ++i) {
            xo_console_color(i == menu.media_row ? XO_TITLE : XO_WHITE);
            xo_console_puts(i == menu.media_row ? "> " : "  ");
            xo_console_puts(place_text[i]);
            xo_console_putc('\n');
            xo_view_row(i ? XO_ICON_USB : XO_ICON_HARDDISK, place_label[i], "", i == menu.media_row ? XO_VIEW_CHOSEN : 0u);
        }
        hint("CROIX : CHOISIR   A : OUVRIR   B : RETOUR");
        xo_view_key(XO_BUTTON_CROSS, "Choisir");
        xo_view_key(XO_BUTTON_A, "Ouvrir");
        xo_view_key(XO_BUTTON_B, "Retour");
        break;
    }
    /* ---- V1.72.0: Réglages › Émulateurs ---- */
    case XO_MENU_EMUS: {
        char plain[40];
        emus_first();
        title("EMULATEURS");
        xo_console_puts("LES REGLAGES DE CHAQUE CONSOLE : SES TOUCHES, SON IMAGE.\n\n");
        xo_view_begin(XO_VIEW_LIST, XO_ICON_PLAY, "\xc9mulateurs");
        xo_view_place("Les r\xe9glages de chaque console : ses touches, son image.");
        for (u32 i = 0; i < xo_emu_count() && i < XO_EMU_MOST; ++i) {
            const struct xo_console_kind *kind = xo_emu_kind(i);
            const char *name = kind ? kind->label : "?";
            u32 changed = xo_emu_changed(i, &menu.emu_settings[i]);
            xo_games_plain(name, plain, sizeof(plain));
            xo_console_color(i == menu.emus_row ? XO_TITLE : XO_WHITE);
            xo_console_puts(i == menu.emus_row ? "> " : "  ");
            xo_console_puts(plain);
            if (changed) xo_console_puts(" : MODIFIE");
            xo_console_putc('\n');
            xo_view_row(XO_ICON_GAMEPAD, name, changed ? "Modifi\xe9" : "", i == menu.emus_row ? XO_VIEW_CHOSEN : 0u);
        }
        hint("CROIX : CHOISIR   A : OUVRIR   B : RETOUR");
        xo_view_key(XO_BUTTON_CROSS, "Choisir");
        xo_view_key(XO_BUTTON_A, "Ouvrir");
        xo_view_key(XO_BUTTON_B, "Retour");
        break;
    }
    case XO_MENU_EMU: {
        static const char *const row_text[EMU_ROWS] = {"TOUCHES", "TAILLE DE L'IMAGE", "LISSAGE DE L'IMAGE",
                                                       "REMETTRE LES REGLAGES D'ORIGINE"};
        static const char *const row_label[EMU_ROWS] = {"Touches", "Taille de l'image", "Lissage de l'image",
                                                        "Remettre les r\xe9glages d'origine"};
        static const u8 row_icon[EMU_ROWS] = {XO_ICON_GAMEPAD, XO_ICON_IMAGE, XO_ICON_SPARKLES, XO_ICON_FORGET};
        static const char *const image_text[XO_EMU_IMAGES] = {"COMME L'EMULATEUR", "POINTS ENTIERS", "ECRAN 4:3", "PLEIN ECRAN"};
        static const char *const image_label[XO_EMU_IMAGES] = {"Comme l'\xe9mulateur", "Points entiers", "\xc9" "cran 4:3",
                                                               "Plein \xe9" "cran"};
        static const char *const smooth_text[XO_EMU_SMOOTHS] = {"COMME L'EMULATEUR", "NON", "OUI"};
        static const char *const smooth_label[XO_EMU_SMOOTHS] = {"Comme l'\xe9mulateur", "Non", "Oui"};
        u32 c = emu_open();
        const struct xo_emu_settings *s = &menu.emu_settings[c];
        const struct xo_console_kind *kind = xo_emu_kind(c);
        char plain[40];
        xo_games_plain(kind ? kind->label : "?", plain, sizeof(plain));
        title(plain);
        xo_view_begin(XO_VIEW_LIST, XO_ICON_GAMEPAD, kind ? kind->label : "?");
        xo_view_place("Les r\xe9glages de cette console. Gauche et droite : changer.");
        u32 keys_usual = 1;                             /* Its keys as XenonOS asks for them at first. */
        for (u32 i = 0; xo_emu_console(c) && i < xo_emu_console(c)->keys; ++i)
            if (s->key[i] != xo_emu_console(c)->key[i].usual) keys_usual = 0;
        for (u32 i = 0; i < EMU_ROWS; ++i) {
            const char *value = i == 0u ? (keys_usual ? "D'ORIGINE" : "CHOISIES")
                                : i == 1u ? image_text[s->image < XO_EMU_IMAGES ? s->image : 0u]
                                : i == 2u ? smooth_text[s->smooth < XO_EMU_SMOOTHS ? s->smooth : 0u] : 0;
            const char *label = i == 0u ? (keys_usual ? "D'origine" : "Choisies")
                                : i == 1u ? image_label[s->image < XO_EMU_IMAGES ? s->image : 0u]
                                : i == 2u ? smooth_label[s->smooth < XO_EMU_SMOOTHS ? s->smooth : 0u] : "";
            xo_console_color(i == menu.emu_row ? XO_TITLE : XO_WHITE);
            xo_console_puts(i == menu.emu_row ? "> " : "  ");
            xo_console_puts(row_text[i]);
            if (value) {
                xo_console_puts(" : ");
                xo_console_puts(value);
            }
            xo_console_putc('\n');
            xo_view_row(row_icon[i], row_label[i], label, i == menu.emu_row ? XO_VIEW_CHOSEN : 0u);
        }
        hint("CROIX : CHOISIR   A : OUVRIR OU CHANGER   B : RETOUR");
        xo_view_key(XO_BUTTON_CROSS, "Choisir");
        xo_view_key(XO_BUTTON_A, "Ouvrir ou changer");
        xo_view_key(XO_BUTTON_B, "Retour");
        break;
    }
    case XO_MENU_EMU_KEYS: {
        u32 c = emu_open();
        const struct xo_emu_console *console = xo_emu_console(c);
        const struct xo_emu_settings *s = &menu.emu_settings[c];
        const struct xo_console_kind *kind = xo_emu_kind(c);
        char plain[40];
        xo_games_plain(kind ? kind->label : "?", plain, sizeof(plain));
        title(plain);
        xo_console_puts("LES TOUCHES DE LA CONSOLE : POUR CHACUNE, CELLE DE LA MANETTE.\n\n");
        xo_view_begin(XO_VIEW_LIST, XO_ICON_GAMEPAD, kind ? kind->label : "?");
        xo_view_place("Pour chaque touche de la console, celle de la manette. Gauche et droite : changer.");
        for (u32 i = 0; console && i < console->keys; ++i) {
            xo_console_color(i == menu.emu_key_row ? XO_TITLE : XO_WHITE);
            xo_console_puts(i == menu.emu_key_row ? "> " : "  ");
            xo_console_puts(console->key[i].text);
            xo_console_puts(" : ");
            xo_console_puts(xo_emu_source_text(s->key[i]));
            xo_console_putc('\n');
            xo_view_row(XO_ICON_GAMEPAD, console->key[i].label, xo_emu_source_label(s->key[i]),
                        i == menu.emu_key_row ? XO_VIEW_CHOSEN : 0u);
        }
        xo_console_puts("\nLA CROIX ET LES STICKS NE CHANGENT PAS.\n");
        hint("CROIX : CHOISIR   GAUCHE, DROITE, A : CHANGER   B : RETOUR");
        xo_view_key(XO_BUTTON_CROSS, "Choisir");
        xo_view_key(XO_BUTTON_A, "Changer");
        xo_view_key(XO_BUTTON_B, "Retour");
        break;
    }
    case XO_MENU_ADVANCED:                              /* M129 (V1.4.0). */
        title("AVANCE");
        xo_console_puts("LES REGLAGES DE LA CONSOLE ELLE-MEME.\n\n");
        for (u32 i = 0; i < ADVANCED_COUNT; ++i) {
            xo_console_color(i == menu.advanced_row ? XO_TITLE : XO_WHITE);
            xo_console_puts(i == menu.advanced_row ? "> " : "  ");
            xo_console_puts(advanced[i].text);
            if (advanced[i].what == DO_CHIP_DRAW)
                xo_console_puts(!menu.chip_wanted ? " : NON" : menu.chip_on ? " : OUI" : " : OUI (LE PROCESSEUR DESSINE)");
            if (advanced[i].what == DO_DEVICE_IRQ) {
                xo_console_puts(!menu.devices_wanted ? " : NON" : " : OUI (");
                if (menu.devices_wanted) {
                    xo_console_dec(menu.devices_joined);
                    xo_console_puts(" RELIES)");
                }
            }
            xo_console_putc('\n');
        }
        hint("CROIX : CHOISIR   A : OUVRIR   B : RETOUR");
        xo_view_begin(XO_VIEW_LIST, XO_ICON_SETTINGS, "Avanc\xe9");
        xo_view_place("Les r\xe9glages de la console elle-m\xeame.");
        for (u32 i = 0; i < ADVANCED_COUNT; ++i)
            xo_view_row(advanced[i].icon, advanced[i].label,
                        advanced[i].what == DO_DEVICE_IRQ ? (menu.devices_wanted ? "Oui" : "Non")
                        : advanced[i].what != DO_CHIP_DRAW ? "" : !menu.chip_wanted ? "Non"
                        : menu.chip_on ? "Oui" : "Oui (le processeur dessine)", i == menu.advanced_row ? XO_VIEW_CHOSEN : 0u);
        xo_view_key(XO_BUTTON_CROSS, "Choisir");
        xo_view_key(XO_BUTTON_A, "Ouvrir");
        xo_view_key(XO_BUTTON_B, "Retour");
        break;
    case XO_MENU_LEDS:                                  /* M129 (V1.4.0). */
        title("VOYANTS (ESSAI)");
        xo_console_puts("A ESSAIE LE CHOIX. RIEN N'EST GARDE : AU DEMARRAGE SUIVANT,\n");
        xo_console_puts("LA CONSOLE REPREND SES PROPRES LUMIERES.\n\n");
        for (u32 i = 0; i < XO_MENU_LED_CHOICES; ++i) {
            xo_console_color(i == menu.led_row ? XO_TITLE : XO_WHITE);
            xo_console_puts(i == menu.led_row ? "> " : "  ");
            xo_console_puts(led_text[i]);
            xo_console_putc('\n');
        }
        hint("CROIX : CHOISIR   A : ESSAYER   B : RETOUR");
        xo_view_begin(XO_VIEW_LIST, XO_ICON_SPARKLES, "Voyants (essai)");
        xo_view_place("A essaie le choix. Rien n'est gard\xe9 : au d\xe9marrage suivant, la console reprend ses "
                      "propres lumi\xe8res.");
        for (u32 i = 0; i < XO_MENU_LED_CHOICES; ++i)
            xo_view_row(XO_ICON_SPARKLES, led_label[i], "", i == menu.led_row ? XO_VIEW_CHOSEN : 0u);
        xo_view_key(XO_BUTTON_CROSS, "Choisir");
        xo_view_key(XO_BUTTON_A, "Essayer");
        xo_view_key(XO_BUTTON_B, "Retour");
        break;
    case XO_MENU_ASK_BACKUP:                            /* M130 (V1.5.0): the warning. */
        title("SAUVEGARDER LES CLES ET LA NAND ?");
        xo_console_puts("LA CLE CPU, LA CLE DU LECTEUR, LES FUSIBLES ET TOUTE LA NAND\n");
        xo_console_puts("VONT DANS CLES.SAV ET NAND.SAV, SUR LA CLE USB (A Y METTRE\n");
        xo_console_puts("VIDES D'ABORD). RIEN N'EST ECRIT DANS LA CONSOLE.\n\n");
        xo_console_puts("CES FICHIERS SONT SECRETS : GARDE-LES SUR LE PC, NE LES\n");
        xo_console_puts("PUBLIE JAMAIS, NE LES ENVOIE A PERSONNE. RIEN NE PART PAR\n");
        xo_console_puts("LE RESEAU ; REFUSE SI INTERNET OU LES COMMANDES DU PC SONT\n");
        xo_console_puts("OUVERTS. ENVIRON UNE MINUTE ; B ARRETE LA COPIE DE LA NAND.\n");
        hint("A : SAUVEGARDER     B : ANNULER");
        xo_view_begin(XO_VIEW_DIALOG, XO_ICON_LOCK, "Sauvegarder les cl\xe9s et la NAND ?");
        xo_view_line("La cl\xe9 CPU, la cl\xe9 du lecteur, les fusibles et toute la NAND vont dans CLES.SAV et "
                     "NAND.SAV, sur la cl\xe9 USB (\xe0 y mettre vides d'abord). Rien n'est \xe9" "crit dans la "
                     "console.", XO_TONE_NORMAL);
        xo_view_line("Environ une minute ; B arr\xeate la copie de la NAND. Refus\xe9 si Internet ou les commandes "
                     "du PC sont ouverts : rien ne part par le r\xe9seau.", XO_TONE_NORMAL);
        xo_view_line("Ces fichiers sont secrets : garde-les sur le PC, ne les publie jamais, ne les envoie \xe0 "
                     "personne.", XO_TONE_ALERT);
        xo_view_key(XO_BUTTON_A, "Sauvegarder");
        xo_view_key(XO_BUTTON_B, "Annuler");
        break;
    case XO_MENU_BACKUP:                                /* M130: kernel/main.c writes the page. */
        title("SAUVEGARDE DES CLES ET DE LA NAND");
        hint("B : RETOUR");
        break;
    case XO_MENU_ABOUT:
        title("A PROPOS DE XENONOS");
        xo_console_puts("XENONOS " XO_VERSION ", UN SYSTEME LIBRE POUR LA XBOX 360 (GPL-2.0).\n");
        xo_console_puts("SON LOGO : LA CASE DU XENON, ELEMENT 54.\n\n");
        xo_console_puts("SON CODE : GITHUB.COM/ULRIKADAM/XENONOS\n\n");
        xo_console_puts("EMPRUNTS (THIRD_PARTY.MD) :\n");
        xo_console_puts("  CODE DE LIBXENON (BSD) ET DE LINUX (MIT)\n");
        xo_console_puts("  LETTRES : AILERON, SORA SAGANO (CC0, DOMAINE PUBLIC)\n");
        xo_console_puts("  DEMARRAGE : PREMIERE PARTIE DE XELL RELOADED\n");
        hint("B : RETOUR");
        xo_view_begin(XO_VIEW_INFO, XO_ICON_INFO, "\xc0 propos de XenonOS");     /* M125. */
        xo_view_place("Un syst\xe8me libre pour la Xbox 360");
        xo_view_row(XO_ICON_SPARKLES, "Version", XO_VERSION, 0);
        xo_view_row(XO_ICON_LINK, "Code source", XO_PROJECT_LINK, 0);
        xo_view_row(XO_ICON_INFO, "Licence", "GPL-2.0", 0);
        xo_view_row(XO_ICON_CPU, "Logo", "La case du x\xe9non, \xe9l\xe9ment 54", 0);
        xo_view_line("Emprunts (THIRD_PARTY.md) : le code de libxenon (BSD) et de Linux (MIT) ;", XO_TONE_DIM);
        xo_view_line("les lettres Aileron, de Sora Sagano (CC0, domaine public) ;", XO_TONE_DIM);
        xo_view_line("le d\xe9marrage : la premi\xe8re partie de XeLL Reloaded.", XO_TONE_DIM);
        xo_view_key(XO_BUTTON_B, "Retour");
        break;
    case XO_MENU_PAD:
        title("ESSAI DE LA MANETTE");
        menu.shown_buttons = 0;
        hint("BACK ET START ENSEMBLE : RETOUR AU MENU");
        break;
    case XO_MENU_GAME_LIST: {                           /* V1.26.0: a console's games. */
        char plain[XO_MENU_CARD_WIDTH];
        u32 per = game_rows();                          /* V1.77.0: twelve tiles, or fourteen rows. */
        u32 total = shown_rows(), first = menu.at / per * per, shown = 0;
        u32 pages = (total + per - 1u) / per;
        xo_games_plain(menu.rows_heading ? menu.rows_heading : "", plain, sizeof(plain));
        title(plain);
        xo_view_begin(XO_VIEW_LIST, XO_ICON_GAMEPAD, menu.rows_heading ? menu.rows_heading : "");
        /* "40 JEUX   PAGE 1 SUR 3"; while searching, what was typed, then "3 JEUX SUR 40". */
        char place[100], line[100];
        u32 n = 0, t = 0;
        if (menu.searching) {
            xo_games_plain(menu.search, plain, sizeof(plain));
            t = text_in(line, sizeof(line), t, "RECHERCHE : ");
            t = text_in(line, sizeof(line), t, plain);
            line[t++] = '\n';
            line[t] = 0;
            xo_console_puts(line);
            t = 0;
            n = text_in(place, sizeof(place), n, "\xab ");
            n = text_in(place, sizeof(place), n, menu.search);
            n = text_in(place, sizeof(place), n, " \xbb : ");
        }
        t = number_in(line, sizeof(line), t, total);
        t = text_in(line, sizeof(line), t, total == 1u ? " JEU" : " JEUX");
        n = number_in(place, sizeof(place), n, total);
        n = text_in(place, sizeof(place), n, total == 1u ? " jeu" : " jeux");
        if (menu.searching) {
            t = text_in(line, sizeof(line), t, " SUR ");
            t = number_in(line, sizeof(line), t, menu.rows_count);
            n = text_in(place, sizeof(place), n, " sur ");
            n = number_in(place, sizeof(place), n, menu.rows_count);
        }
        if (pages > 1u) {                               /* V1.34.0: LB and RB go from page to page. */
            t = text_in(line, sizeof(line), t, "   PAGE ");
            t = number_in(line, sizeof(line), t, first / per + 1u);
            t = text_in(line, sizeof(line), t, " SUR ");
            t = number_in(line, sizeof(line), t, pages);
            n = text_in(place, sizeof(place), n, " \xb7 page ");
            n = number_in(place, sizeof(place), n, first / per + 1u);
            n = text_in(place, sizeof(place), n, " sur ");
            n = number_in(place, sizeof(place), n, pages);
        }
        if (menu.row_consoles) {                        /* V1.50.0: the favourites: of how many consoles. */
            u32 seen = 0, kinds = 0;
            for (u32 i = 0; i < menu.rows_count; ++i) {
                u32 c = row_console(i);
                if (c < 32u && !(seen & 1u << c)) {
                    seen |= 1u << c;
                    kinds++;
                }
            }
            if (kinds) {
                n = text_in(place, sizeof(place), n, " \xb7 ");
                n = number_in(place, sizeof(place), n, kinds);
                n = text_in(place, sizeof(place), n, kinds == 1u ? " console" : " consoles");
            }
        }
        xo_console_puts(line);
        xo_console_puts("\n\n");
        xo_view_place(place);
        for (u32 k = first; k < total && shown < per; ++k, ++shown) {
            u32 i = real_row(k), c = row_console(i);
            const char *label = menu.rows + i * menu.rows_stride;
            u32 favorite = menu.marks && menu.marks[i];         /* V1.32.0. */
            xo_games_plain(label, plain, sizeof(plain));
            xo_console_color(i == menu.row ? XO_TITLE : XO_WHITE);
            xo_console_puts(i == menu.row ? "> " : "  ");
            if (favorite) xo_console_puts("* ");
            xo_console_puts(plain);
            if (c < menu.consoles) {                    /* V1.50.0: the console it comes from. */
                xo_games_plain(menu.console_label[c], plain, sizeof(plain));
                xo_console_puts("  -  ");
                xo_console_puts(plain);
            }
            xo_console_putc('\n');
            xo_view_row(favorite ? XO_ICON_SPARKLES : XO_ICON_GAMEPAD, label,
                        c < menu.consoles ? menu.console_label[c] : favorite ? "Favori" : "", i == menu.row ? XO_VIEW_CHOSEN : 0u);
            if (list_grid()) xo_view_tile(tile_of(i));          /* V1.80.0: its own picture, once made. */
        }
        xo_view_scroll(first, total, first + shown < total);
        if (list_grid()) {                              /* V1.77.0: tiles, and the tabs beside them. */
            u32 tabs = tabs_count(), now = tab_now(), fav = menu.favorites ? 1u : 0u;
            u32 near = menu.tab_focus ? menu.tab_at : now < tabs ? now : 0u;
            u32 from = tabs <= XO_VIEW_TABS || near < XO_VIEW_TABS / 2u ? 0u
                       : near - XO_VIEW_TABS / 2u > tabs - XO_VIEW_TABS ? tabs - XO_VIEW_TABS : near - XO_VIEW_TABS / 2u;
            xo_view_grid(GRID_ACROSS);
            for (u32 k = from; k < tabs && k < from + XO_VIEW_TABS; ++k) {
                char count[12];
                u32 c = k - fav, d = 0;
                if (fav && !k) {
                    d = number_in(count, sizeof(count), 0, menu.favorites);
                } else {                                /* "365 jeux": its number. */
                    for (; d + 1u < sizeof(count) && menu.console_detail[c][d] >= '0' && menu.console_detail[c][d] <= '9'; ++d)
                        count[d] = menu.console_detail[c][d];
                }
                count[d] = 0;
                xo_view_tab(fav && !k ? "Favoris" : menu.console_label[c], count,
                            (k == now ? XO_VIEW_CHOSEN : 0u) | (menu.tab_focus && k == menu.tab_at ? XO_VIEW_POINTED : 0u));
            }
            if (menu.tab_focus && menu.tab_at < tabs) {
                xo_games_plain(fav && !menu.tab_at ? "Favoris" : menu.console_label[menu.tab_at - fav], plain, sizeof(plain));
                xo_console_color(XO_TITLE);
                xo_console_puts("ONGLET : ");
                xo_console_puts(plain);
                xo_console_putc('\n');
            }
        }
        if (!total) {
            xo_console_puts(menu.searching ? "AUCUN JEU NE CORRESPOND A LA RECHERCHE.\n" : "");
            xo_view_empty(menu.searching ? "Aucun jeu ne correspond \xe0 la recherche." : "Aucun jeu dans ce dossier.");
        }
        if (total) {                                    /* V1.27.0: the chosen game's picture and its lines. */
            char where[XO_VIEW_LINE_BYTES];
            game_picture_view();
            if (console_where(row_console(menu.row), where, sizeof(where), " \xb7 ")) xo_view_line(where, XO_TONE_STRONG);
            for (u32 i = 0; menu.side_row == menu.row && i < menu.side_count; ++i)
                xo_view_line(menu.side[i], i ? XO_TONE_DIM : XO_TONE_NORMAL);
        }
        xo_console_color(XO_GREY);                      /* V1.34.0, above the keys' line, which stays the last. */
        xo_console_puts(menu.found ? "\nLB RB : PAGE   X : CHERCHER\n" : "\nLB RB : PAGE\n");
        hint(menu.searching ? "A : FICHE   START : JOUER   Y : FAVORI   B : TOUTE LA LISTE"
                            : "A : FICHE   START : JOUER   Y : FAVORI   B : RETOUR");
        xo_view_key(XO_BUTTON_A, "Fiche");
        xo_view_key(XO_BUTTON_START, "Jouer");
        xo_view_key(XO_BUTTON_Y, "Favori");
        if (menu.found) xo_view_key(XO_BUTTON_X, "Chercher");
        xo_view_key(XO_VIEW_BUTTONS | 1u << XO_BUTTON_LB | 1u << XO_BUTTON_RB, "Page");
        xo_view_key(XO_BUTTON_B, menu.searching ? "Toute la liste" : "Retour");
        break;
    }
    case XO_MENU_GAME_CARD: {                           /* V1.26.0: a game's card. */
        char plain[XO_MENU_CARD_WIDTH + 2u], where[XO_VIEW_LINE_BYTES];
        u32 c = menu.card_console, known = console_where(c, where, sizeof(where), " \xb7 ");
        u32 favorite = menu.marks && menu.row < menu.rows_count && menu.marks[menu.row];
        xo_games_plain(menu.card_heading ? menu.card_heading : "", plain, sizeof(plain));
        title(plain);
        xo_view_begin(XO_VIEW_TEXT, XO_ICON_GAMEPAD, menu.card_heading ? menu.card_heading : "");
        xo_view_place(known ? where : menu.card_place ? menu.card_place : "");
        if (known) {                                    /* V1.50.0: the console it comes from, its facts. */
            u32 lw = 0, lh = 0;
            const u32 *logo = logo_of(menu.console_logo[c], menu.console_logo_size[c], &lw, &lh);
            if (!logo) logo = logo_of(menu.maker_logo[c], menu.maker_logo_size[c], &lw, &lh);
            xo_view_badge(logo, lw, lh, menu.console_label[c], favorite);
            console_where(c, where, sizeof(where), " - ");
            xo_games_plain(where, plain, sizeof(plain));
            xo_console_puts("CONSOLE : ");
            xo_console_puts(plain);
            xo_console_puts(favorite ? "   * FAVORI\n" : "\n");
        }
        for (u32 i = 0; i < menu.card_facts_count; ++i) {
            const char *name = menu.card_facts + 2u * i * XO_MENU_CARD_WIDTH, *value = name + XO_MENU_CARD_WIDTH;
            xo_games_plain(name, plain, sizeof(plain));
            xo_console_puts(plain);
            xo_console_puts(" : ");
            xo_games_plain(value, plain, sizeof(plain));
            xo_console_puts(plain);
            xo_console_putc('\n');
            xo_view_row(XO_ICON_COUNT, value, name, 0);
        }
        if (menu.card_facts_count && menu.card_count) xo_console_putc('\n');
        for (u32 i = 0; menu.card_lines && i < menu.card_count && i < XO_MENU_CARD_LINES; ++i) {
            const char *line = menu.card_lines + i * XO_MENU_CARD_WIDTH;
            xo_games_plain(line, plain, sizeof(plain));
            xo_console_puts(plain);
            xo_console_putc('\n');
            xo_view_line(line, i < 2u && !menu.card_facts_count ? XO_TONE_STRONG : XO_TONE_NORMAL);
        }
        if (menu.card_note) {
            xo_games_plain(menu.card_note, plain, sizeof(plain));
            xo_console_color(XO_AMBER);
            xo_console_puts("\n");
            xo_console_puts(plain);
            xo_console_putc('\n');
            xo_console_color(XO_WHITE);
            xo_view_line("", XO_TONE_NORMAL);
            xo_view_line(menu.card_note, XO_TONE_ALERT);
        }
        game_picture_view();                            /* V1.27.0. */
        if (menu.saved) {                               /* V1.32.0: a game left with its state kept. */
            xo_console_puts("\nPARTIE SAUVEGARDEE\n");
            xo_view_line("Partie sauvegard\xe9" "e : A la reprend, X recommence.", XO_TONE_GOOD);
            hint("A : REPRENDRE   X : NOUVELLE PARTIE   Y : FAVORI   B : RETOUR");
            xo_view_key(XO_BUTTON_A, "Reprendre");
            xo_view_key(XO_BUTTON_X, "Nouvelle partie");
        } else {
            hint("A : JOUER   Y : FAVORI   B : RETOUR");
            xo_view_key(XO_BUTTON_A, "Jouer");
        }
        xo_view_key(XO_BUTTON_Y, "Favori");
        xo_view_key(XO_BUTTON_B, "Retour");
        break;
    }
    case XO_MENU_PLATFORM: {                            /* V1.32.0: a platform's consoles, or HomeBrew's. */
        char heading[XO_MENU_CONSOLE_LABEL * 2u], plain[XO_MENU_CONSOLE_LABEL * 2u];
        u32 maker = menu.page_maker ? menu.page_maker - 1u : 0u;
        page_make();
        u32 n = words(heading, 0, menu.page_homebrew ? "HomeBrew" : "");
        if (menu.page_maker && maker < menu.consoles) {
            if (n) n = words(heading, n, " / ");
            words(heading, n, menu.console_maker[maker]);
        }
        xo_games_plain(heading, plain, sizeof(plain));
        title(plain);
        words(menu.page_heading, 0, heading);           /* V1.33.0: the tiles' heading. */
        xo_view_begin(XO_VIEW_LIST, XO_ICON_GAMEPAD, heading);
        xo_view_place(menu.page_maker ? "Ses consoles" : "Ses plateformes");
        for (u32 i = 0; i < menu.page_count; ++i) {
            u32 c = menu.page_index[i];
            xo_console_color(i == menu.page_row ? XO_TITLE : XO_WHITE);
            xo_console_puts(i == menu.page_row ? "> " : "  ");
            xo_console_puts(menu.page_text[i]);
            xo_console_putc('\n');
            xo_view_row(XO_ICON_GAMEPAD, xo_menu_page_label(i), menu.page_detail[i], i == menu.page_row ? XO_VIEW_CHOSEN : 0u);
            (void)c;
        }
        if (!menu.page_count) xo_view_empty("Aucune console avec des jeux.");
        hint("CROIX : CHOISIR   A : OUVRIR   B : RETOUR");   /* Drawn in tiles (kernel/shell.c, V1.33.0). */
        xo_view_key(XO_BUTTON_CROSS, "Choisir");
        xo_view_key(XO_BUTTON_A, "Ouvrir");
        xo_view_key(XO_BUTTON_B, "Retour");
        break;
    }
    case XO_MENU_RESOLUTION: {                          /* V1.14.0 (the user's request: "un menu RESOLUTION"). */
        static const char *const text[2] = {"720P : LE MODE DE LIBXENON", "1080P : LE MODE DU TABLEAU DE BORD"};
        static const char *const label[2] = {"720p", "1080p"};
        static const char *const said[2] = {"Le mode de libxenon", "Le mode du tableau de bord"};
        title("RESOLUTION");
        xo_console_puts("A CHOISIT LE MODE. LE 1080P EST D'ABORD ESSAYE : SANS A DANS\n");
        xo_console_puts("LES 15 SECONDES, LE 720P REVIENT. GARDE, IL REVIENT A CHAQUE\n");
        xo_console_puts("DEMARRAGE. SECOURS : LB + RB + B TENUS 3 SECONDES.\n\n");
        for (u32 i = 0; i < 2u; ++i) {
            xo_console_color(i == menu.resolution_row ? XO_TITLE : XO_WHITE);
            xo_console_puts(i == menu.resolution_row ? "> " : "  ");
            xo_console_puts(text[i]);
            xo_console_puts(i == menu.resolution_now ? (i == menu.resolution_kept ? " (ACTUEL, AU DEMARRAGE)" : " (ACTUEL)")
                            : i == menu.resolution_kept ? " (AU DEMARRAGE)" : "");
            xo_console_putc('\n');
        }
        hint("CROIX : CHOISIR   A : CHOISIR CE MODE   B : RETOUR");
        xo_view_begin(XO_VIEW_LIST, XO_ICON_DESKTOP, "R\xe9solution");
        xo_view_place("A choisit le mode. Le 1080p est d'abord essay\xe9 : sans A dans les 15 secondes, le 720p "
                      "revient. Secours : LB + RB + B tenus 3 secondes.");
        for (u32 i = 0; i < 2u; ++i) {
            char detail[48];
            u32 n = 0;
            const char *bits[3] = {said[i], i == menu.resolution_now ? ", actuel" : "",
                                   i == menu.resolution_kept ? ", au d\xe9marrage" : ""};
            for (u32 b = 0; b < 3u; ++b)
                for (u32 k = 0; bits[b][k] && n + 1u < sizeof(detail); ++k) detail[n++] = bits[b][k];
            detail[n] = 0;
            xo_view_row(XO_ICON_DESKTOP, label[i], detail, i == menu.resolution_row ? XO_VIEW_CHOSEN : 0u);
        }
        xo_view_key(XO_BUTTON_CROSS, "Choisir");
        xo_view_key(XO_BUTTON_A, "Choisir ce mode");
        xo_view_key(XO_BUTTON_B, "Retour");
        break;
    }
    case XO_MENU_FILES:
        xo_files_open();
        break;
    case XO_MENU_KEYBOARD:
        xo_keyboard_open("ESSAI DU CLAVIER (RIEN N'EST GARDE NI TRANSMIS)", 8);
        xo_keyboard_accents(1);
        break;
    case XO_MENU_ASK_FORGET:
        title("OUBLIER LES RESEAUX WIFI");
        xo_console_puts("LES RESEAUX RETENUS SUR LA CLE (FICHIER WIFI.SAV) VONT\n");
        xo_console_puts("ETRE EFFACES. LA CONSOLE NE S'Y RECONNECTERA PLUS SEULE.\n");
        hint("A : EFFACER     B : ANNULER");
        break;
    case XO_MENU_ASK_SCAN:
        title("RESEAUX WIFI");
        xo_console_puts("LE NOYAU VA LANCER LE MICROLOGICIEL DU MODULE WIFI S'IL NE\n");
        xo_console_puts("TOURNE PAS, PUIS LUI FAIRE ECOUTER LES RESEAUX VOISINS.\n");
        xo_console_puts("LE MODULE ECOUTE SANS EMETTRE ; RIEN N'Y EST ECRIT.\n");
        xo_console_puts("SI LE WIFI EST CONNECTE, IL EST D'ABORD DECONNECTE.\n");
        xo_console_puts("L'ECRAN PEUT RESTER FIGE UNE DIZAINE DE SECONDES.\n");
        hint("A : CONTINUER     B : ANNULER");
        break;
    case XO_MENU_ASK_DISC:                              /* V1.79.0: a disc was put in the drive. */
        title(menu.disc_audio ? "CD AUDIO" : "CD ET DVD");
        xo_console_puts("UN DISQUE EST DANS LE LECTEUR.\n");
        hint(menu.disc_audio ? "A : JOUER     B : FERMER" : "A : OUVRIR     B : FERMER");
        if (menu.disc_album[0]) xo_console_puts("TITRES : TROUVES (MUSICBRAINZ).\n");     /* V1.80.0: never which. */
        xo_view_begin(XO_VIEW_DIALOG, XO_ICON_DISC, menu.disc_album[0] ? menu.disc_album : menu.disc_audio ? "CD audio" : "CD et DVD");
        xo_view_line(menu.disc_artist[0] ? menu.disc_artist : "Un disque est dans le lecteur.", XO_TONE_NORMAL);
        if (menu.disc_album[0]) xo_view_line("Titres : MusicBrainz", XO_TONE_DIM);
        xo_view_key(XO_BUTTON_A, menu.disc_audio ? "Jouer" : "Ouvrir");
        xo_view_key(XO_BUTTON_B, "Fermer");
        break;
    case XO_MENU_ASK_RESUME:                            /* V1.83.0: the PlayStation disc's game is kept. */
        title("DISQUE PLAYSTATION");
        xo_console_puts("UNE PARTIE DE CE JEU EST GARDEE SUR LA CLE.\n");
        xo_console_puts("NOUVELLE PARTIE : LA CARTE MEMOIRE RESTE COMME ELLE EST.\n");
        hint("A : REPRENDRE     X : NOUVELLE PARTIE     B : ANNULER");
        xo_view_begin(XO_VIEW_DIALOG, XO_ICON_DISC, "Disque PlayStation");
        xo_view_line("Une partie de ce jeu est gard\xe9" "e sur la cl\xe9.", XO_TONE_NORMAL);
        xo_view_line("Nouvelle partie : la carte m\xe9moire reste comme elle est.", XO_TONE_DIM);
        xo_view_key(XO_BUTTON_A, "Reprendre");
        xo_view_key(XO_BUTTON_X, "Nouvelle partie");
        xo_view_key(XO_BUTTON_B, "Annuler");
        break;
    default:
        title("ETEINDRE LA CONSOLE");
        xo_console_puts("LA CONSOLE VA S'ETEINDRE.\n");
        hint("A : ETEINDRE     B : ANNULER");
        xo_view_begin(XO_VIEW_DIALOG, XO_ICON_POWER, "\xc9teindre la console ?");   /* M125. */
        xo_view_line("La console va s'\xe9teindre. Pour la rallumer : son bouton.", XO_TONE_NORMAL);
        xo_view_key(XO_BUTTON_A, "\xc9teindre");
        xo_view_key(XO_BUTTON_B, "Annuler");
        break;
    }
}

void xo_menu_start(const struct xo_menu_info *info) {
    menu.info.selftest_error = info->selftest_error;
    menu.info.msr = info->msr;
    menu.info.pir = info->pir;
    menu.info.video.base = info->video.base;
    menu.info.video.width = info->video.width;
    menu.info.video.height = info->video.height;
    menu.info.video.pitch = info->video.pitch;
    menu.info.video.bytes = info->video.bytes;
    menu.selection = menu.previous = 0;
    menu.section = XO_MENU_SECTION_HOME;
    menu.from_page = 0;                         /* V1.42.0: started at the main menu, not from a platform's page. */
    show(XO_MENU_MAIN);
}

u32 xo_menu_screen(void) { return menu.screen; }
void xo_menu_files(void) { menu.screen = XO_MENU_FILES; }

void xo_menu_ask_internet(void) {
    menu.screen = XO_MENU_ASK_INTERNET;
    title("OUVRIR INTERNET ?");
    xo_console_puts("XENONOS POURRA ALORS DEMANDER L'ADRESSE D'UN SEUL NOM :\n");
    xo_console_puts("GNUDB.GNUDB.ORG, LE SERVICE DES TITRES DES CD.\n");
    xo_console_puts("RIEN D'AUTRE NE SORT DE LA MAISON.\n\n");
    xo_console_puts("INTERNET SE REFERME AVEC START, OU EN ETEIGNANT.\n");
    xo_console_puts("SEULE LA MANETTE PEUT L'OUVRIR, JAMAIS LE PC.\n");
    hint("A : OUVRIR     B : ANNULER");
}

void xo_menu_ask_video(void) {
    menu.screen = XO_MENU_ASK_VIDEO;
    title("PREPARER L'ECRAN SANS XELL ?");
    xo_console_puts("XENONOS VA REGLER L'ECRAN LUI-MEME, AVEC LE CODE DE\n");
    xo_console_puts("LIBXENON QUE XELL UTILISE A CHAQUE DEMARRAGE.\n\n");
    xo_console_puts("L'IMAGE VA S'ETEINDRE QUELQUES SECONDES.\n");
    xo_console_puts("SI ELLE NE REVIENT PAS : ETEINS LA CONSOLE.\n");
    xo_console_puts("RIEN N'EST ECRIT DANS LA CONSOLE : NI LA NAND, NI LE DISQUE.\n");
    hint("A : PREPARER     B : ANNULER");
}

void xo_menu_ask_ata(void) {
    menu.screen = XO_MENU_ASK_ATA;
    title("PREPARER LE DISQUE ET LE LECTEUR SANS XELL ?");
    xo_console_puts("XENONOS VA PREPARER LUI-MEME LE DISQUE DUR ET LE LECTEUR,\n");
    xo_console_puts("COMME LE CODE DE LIBXENON QUE XELL UTILISE A CHAQUE DEMARRAGE :\n");
    xo_console_puts("REGLAGES, QUESTION D'IDENTITE, REMISE A ZERO DES CONTROLEURS.\n\n");
    xo_console_puts("RIEN N'EST LU NI ECRIT DANS LE DISQUE OU UN CD.\n");
    xo_console_puts("LE SERVICE DU DISQUE S'ARRETE (Y SUR LA PAGE ALIMENTATION\n");
    xo_console_puts("LE REMET). ENVIRON DEUX SECONDES.\n");
    hint("A : PREPARER     B : ANNULER");
}
u32 xo_menu_selection(void) { return menu.selection; }
/* V1.28.0: Multimédia's kind asked; where it is, from the caller: both, a choice; else the caller opens it. */
u32 xo_menu_media_kind(void) { return menu.media_kind; }
/* V1.29.0: Réglages › Réseau › Internet au démarrage. */
void xo_menu_set_net_boot(u32 on) {
    menu.net_boot = on != 0;
    if (menu.screen == XO_MENU_GROUP) show(XO_MENU_GROUP);
}
u32 xo_menu_net_boot(void) { return menu.net_boot; }
void xo_menu_media_choice(u32 places) {
    menu.media_places = places;
    menu.media_row = 0;
    show(XO_MENU_MEDIA_CHOICE);
}
u32 xo_menu_media_place(void) { return menu.media_row ? XO_MEDIA_KEY : XO_MEDIA_HARD; }
u32 xo_menu_section(void) { return menu.section; }
const char *xo_menu_section_label(u32 section) { return section < XO_MENU_SECTIONS ? sections[section].label : ""; }
u32 xo_menu_entries(u32 section) { return entry_count(section); }

const char *xo_menu_entry_label(u32 section, u32 entry) {
    static struct entry spare;
    const struct entry *e = entry_of(section, entry, &spare);
    return e ? e->label : "";
}

u32 xo_menu_entry_ready(u32 section, u32 entry) {
    struct entry spare;
    const struct entry *e = entry_of(section, entry, &spare);
    if (!e) return 0;
    return !menu.key_absent || (e->what != DO_KEY && e->what != DO_PROGRAM && e->what != DO_GAME);
}

void xo_menu_set_key(u32 present) { menu.key_absent = present ? 0u : 1u; }

const char *xo_menu_entry_detail(u32 section, u32 entry) {
    struct entry spare;
    const struct entry *e = entry_of(section, entry, &spare);
    if (!e) return 0;
    if (value_label(e->what)) return value_label(e->what);
    /* V1.28.0: Multimédia's three cards look in both places. */
    if (e->what == DO_HARD_IMAGES || e->what == DO_HARD_MUSIC || e->what == DO_HARD_VIDEOS) return "Disque dur et cl\xe9";
    if (e->what == DO_GROUP_PADS) return "Clavier, souris";                    /* V1.30.0. */
    if (!xo_menu_entry_ready(section, entry)) return "Pas de cl\xe9";
    if (section == XO_MENU_SECTION_GAMES && entry < menu.tops) {          /* V1.27.0, V1.32.0. */
        const char *detail = menu.top_what[entry] == TOP_CONSOLE ? menu.console_detail[menu.top_index[entry]]
                                                                 : menu.top_detail[entry];
        return detail[0] ? detail : 0;
    }
    if (e->what == DO_HOMEBREW) return menu.homebrew_detail;
    if (e->what == DO_RESUME) return menu.resume_label[entry < menu.resumes ? entry : 0u];      /* V1.54.0. */
    return 0;
}

void xo_menu_set_recent(u32 at, const char *label, const char *console, u32 index) {
    u32 n = 0, k = 0;
    if (at >= XO_MENU_RECENTS) return;
    menu.resume_index[at] = index;
    menu.resume_kind[at] = 1u;                  /* A game, until xo_menu_set_recent_more says. */
    menu.resume_part[at] = 0;
    for (; label && label[n] && n + 1u < sizeof(menu.resume_label[at]); ++n) menu.resume_label[at][n] = label[n];
    menu.resume_label[at][n] = 0;
    for (; console && console[k] && k + 1u < sizeof(menu.resume_console[at]); ++k) menu.resume_console[at][k] = console[k];
    menu.resume_console[at][k] = 0;
    n = text_in(menu.resume_text[at], sizeof(menu.resume_text[at]), 0, "REPRENDRE : ");
    char plain[sizeof(menu.resume_label[at])];
    xo_games_plain(menu.resume_label[at], plain, sizeof(plain));
    text_in(menu.resume_text[at], sizeof(menu.resume_text[at]), n, plain);
    if (!menu.resume_label[at][0]) menu.resumes = at;                   /* "": the list ends there. */
    else if (at >= menu.resumes) menu.resumes = at + 1u;
    if (menu.selection >= entry_count(menu.section)) menu.selection = 0;
}

void xo_menu_set_resume(const char *label, const char *console, u32 index) { xo_menu_set_recent(0, label, console, index); }

const char *xo_menu_recent_label(u32 at) { return at < menu.resumes ? menu.resume_label[at] : ""; }
void xo_menu_set_recent_more(u32 at, u32 kind, u32 part) {
    if (at >= XO_MENU_RECENTS) return;
    menu.resume_kind[at] = kind;
    menu.resume_part[at] = part > 1000u ? 1000u : part;
}
u32 xo_menu_recent_kind(u32 at) { return at < menu.resumes ? menu.resume_kind[at] : 0u; }

/* V1.78.0: the sounds, the top bar, the weather: the caller keeps them (REGLAGES.SAV). */
void xo_menu_set_sounds(u32 sounds, u32 boot_sound, u32 bare_bar) {
    menu.sounds = sounds < 3u ? sounds : 1u;
    menu.boot_sound = boot_sound != 0u;
    menu.bare_bar = bare_bar != 0u;
}
u32 xo_menu_sounds(void) { return menu.sounds; }
u32 xo_menu_boot_sound(void) { return menu.boot_sound; }
u32 xo_menu_bare_bar(void) { return menu.bare_bar; }
/* V1.86.0: the key's system files in the browser: 0 hidden (as at first), 1 shown (REGLAGES.SAV keeps it). */
void xo_menu_set_system_files(u32 shown) { menu.system_files = shown != 0u; }
u32 xo_menu_system_files(void) { return menu.system_files; }
void xo_menu_set_weather(const char *place, u32 fahrenheit) {
    u32 n = 0;
    for (; place && place[n] && n + 1u < sizeof(menu.weather_place); ++n) menu.weather_place[n] = place[n];
    menu.weather_place[n] = 0;
    menu.fahrenheit = fahrenheit != 0u;
    if (menu.screen == XO_MENU_GROUP) show(XO_MENU_GROUP);
}
u32 xo_menu_fahrenheit(void) { return menu.fahrenheit; }
/* The buttons the last input saw pressed (not held): what the menu's sounds answer. */
u32 xo_menu_pressed(void) { return menu.pressed_last; }
u32 xo_menu_recent_part(u32 at) { return at < menu.resumes ? menu.resume_part[at] : 0u; }
const char *xo_menu_recent_console(u32 at) { return at < menu.resumes ? menu.resume_console[at] : ""; }
u32 xo_menu_recent_chosen(void) { return menu.resume_chosen < menu.resumes ? menu.resume_chosen : 0u; }

const char *xo_menu_resume_console(void) { return menu.resume_console[0]; }

const u32 *xo_menu_recent_logo(u32 at, u32 *width, u32 *height) {
    *width = *height = 0;
    u32 c = at < menu.resumes ? menu.resume_index[at] : XO_MENU_CONSOLES_MOST;
    return c < XO_MENU_CONSOLES_MOST ? logo_of(menu.console_logo[c], menu.console_logo_size[c], width, height) : 0;
}

const u32 *xo_menu_resume_logo(u32 *width, u32 *height) { return xo_menu_recent_logo(0, width, height); }

u32 xo_menu_entry_icon(u32 section, u32 entry) {
    struct entry spare;
    const struct entry *e = entry_of(section, entry, &spare);
    return e ? e->icon : XO_ICON_INFO;
}

const u8 *xo_menu_entry_picture(u32 section, u32 entry, u32 size) {
    const u8 *picture = section == XO_MENU_SECTION_PROGRAMS && entry < menu.programs ? menu.program_picture[entry]
                        : section == XO_MENU_SECTION_GAMES && entry >= menu.tops && entry - menu.tops < games_shown()
                          ? menu.game_picture[entry - menu.tops] : 0;
    if (!picture) return 0;
    if (size == 96u) return picture;
    if (size == 40u) return picture + 96u * 96u / 2u;
    return 0;
}

/* V1.26.0: the games of the key's folder Games. A game is shown under the name it gives itself, else
 * under its folder's; on the text screen, "JOUER A " and its folder, in capitals. */
void xo_menu_set_games(const char *names, const char *folders, const char *labels, const u8 *const *pictures, u32 count) {
    if (count > XO_MENU_PROGRAMS_MOST) count = XO_MENU_PROGRAMS_MOST;
    menu.games = 0;
    for (u32 p = 0; names && folders && p < count; ++p) {
        const char *name = names + p * XO_MENU_PROGRAM_NAME, *folder = folders + p * XO_MENU_GAME_FOLDER;
        const char *own = labels ? labels + p * XO_MENU_PROGRAM_LABEL : 0, *verb = "JOUER A ";
        u32 g = menu.games, k = 0, t = 0;
        for (; k + 1u < XO_MENU_PROGRAM_NAME && name[k]; ++k) menu.game_name[g][k] = name[k];
        menu.game_name[g][k] = 0;
        for (k = 0; k + 1u < XO_MENU_GAME_FOLDER && folder[k]; ++k) menu.game_folder[g][k] = folder[k];
        menu.game_folder[g][k] = 0;
        if (!menu.game_name[g][0] || !menu.game_folder[g][0]) continue;
        const char *shown = folder;             /* V1.33.0: "HomeBrew/<its folder>" shows its folder alone. */
        for (k = 0; k + 1u < XO_MENU_GAME_FOLDER && folder[k]; ++k)
            if (folder[k] == '/' && folder[k + 1u]) shown = folder + k + 1u;
        for (k = 0; k + 1u < XO_MENU_GAME_FOLDER && shown[k]; ++k) menu.game_label[g][k] = shown[k];
        menu.game_label[g][k] = 0;
        if (own && own[0]) {
            for (k = 0; k + 1u < XO_MENU_PROGRAM_LABEL && own[k]; ++k) menu.game_label[g][k] = own[k];
            menu.game_label[g][k] = 0;
        }
        menu.game_picture[g] = pictures ? pictures[p] : 0;
        while (verb[t]) {
            menu.game_text[g][t] = verb[t];
            t++;
        }
        for (k = 0; shown[k] && k + 1u < XO_MENU_GAME_FOLDER; ++k) {
            char ch = shown[k];
            menu.game_text[g][t++] = ch >= 'a' && ch <= 'z' ? (char)(ch - 32) : (ch >= 0x20 && ch <= 0x7e) ? ch : '?';
        }
        menu.game_text[g][t] = 0;
        menu.games++;
    }
    tops_make();                                /* V1.33.0: HomeBrew's card counts them. */
    if (menu.section == XO_MENU_SECTION_GAMES && menu.selection >= entry_count(menu.section)) menu.selection = 0;
    if (menu.screen == XO_MENU_MAIN) show(XO_MENU_MAIN);
}

const char *xo_menu_game(void) { return menu.game < menu.games ? menu.game_name[menu.game] : ""; }

/* V1.26.0: the consoles of Games\Emulator, before the games in the section Jeux. */
void xo_menu_set_consoles(const char *labels, const char *texts, u32 count) {
    if (count > XO_MENU_CONSOLES_MOST) count = XO_MENU_CONSOLES_MOST;
    menu.consoles = 0;
    for (u32 c = 0; labels && texts && c < count; ++c) {
        u32 k = 0, d = 0;
        const char *label = labels + c * XO_MENU_CONSOLE_LABEL;
        /* V1.27.0: "Super Nintendo · 554 jeux" did not fit its card: the name, then the detail under it. */
        for (; k + 1u < XO_MENU_CONSOLE_LABEL && label[k] && !(label[k] == ' ' && (u8)label[k + 1u] == 0xb7u); ++k)
            menu.console_label[c][k] = label[k];
        menu.console_label[c][k] = 0;
        if (k + 2u < XO_MENU_CONSOLE_LABEL && label[k] == ' ' && (u8)label[k + 1u] == 0xb7u) {
            for (k += 2u; k < XO_MENU_CONSOLE_LABEL && label[k] == ' '; ++k) {}
            for (; k < XO_MENU_CONSOLE_LABEL && label[k] && d + 1u < XO_MENU_CONSOLE_LABEL; ++k)
                menu.console_detail[c][d++] = label[k];
        }
        menu.console_detail[c][d] = 0;
        k = 0;
        for (k = 0; k + 1u < XO_MENU_CONSOLE_LABEL && texts[c * XO_MENU_CONSOLE_LABEL + k]; ++k)
            menu.console_text[c][k] = texts[c * XO_MENU_CONSOLE_LABEL + k];
        menu.console_text[c][k] = 0;
        menu.console_maker[c][0] = 0;               /* V1.32.0: until xo_menu_set_console_places says. */
        menu.console_homebrew[c] = 0;
        menu.consoles++;
    }
    tops_make();
    if (menu.section == XO_MENU_SECTION_GAMES && menu.selection >= entry_count(menu.section)) menu.selection = 0;
    if (menu.screen == XO_MENU_MAIN) show(XO_MENU_MAIN);
}

u32 xo_menu_console(void) { return menu.console; }

void xo_menu_set_console_places(const char *makers, const u8 *homebrew, u32 count) {
    for (u32 c = 0; c < menu.consoles; ++c) {
        u32 k = 0;
        const char *maker = makers && c < count ? makers + c * XO_MENU_CONSOLE_LABEL : "";
        for (; k + 1u < XO_MENU_CONSOLE_LABEL && maker[k]; ++k) menu.console_maker[c][k] = maker[k];
        menu.console_maker[c][k] = 0;
        menu.console_homebrew[c] = homebrew && c < count && homebrew[c] ? 1u : 0u;
    }
    tops_make();
    if (menu.section == XO_MENU_SECTION_GAMES && menu.selection >= entry_count(menu.section)) menu.selection = 0;
    if (menu.screen == XO_MENU_MAIN) show(XO_MENU_MAIN);
    if (menu.screen == XO_MENU_PLATFORM) show(XO_MENU_PLATFORM);
}

void xo_menu_set_favorites(u32 count) {
    menu.favorites = count;
    tops_make();
    if (menu.section == XO_MENU_SECTION_GAMES && menu.selection >= entry_count(menu.section)) menu.selection = 0;
    if (menu.screen == XO_MENU_MAIN) show(XO_MENU_MAIN);
}

u32 xo_menu_game_fresh(void) { return menu.fresh; }

/* ---- V1.33.0: the logos, the page's tiles ---- */
void xo_menu_set_logos(const u32 *const *console_logos, const u32 *console_sizes, const u32 *const *maker_logos,
                       const u32 *maker_sizes, u32 count) {
    for (u32 c = 0; c < XO_MENU_CONSOLES_MOST; ++c) {
        u32 here = c < count;
        menu.console_logo[c] = here && console_logos && console_sizes ? console_logos[c] : 0;
        menu.console_logo_size[c] = menu.console_logo[c] ? console_sizes[c] : 0u;
        menu.maker_logo[c] = here && maker_logos && maker_sizes ? maker_logos[c] : 0;
        menu.maker_logo_size[c] = menu.maker_logo[c] ? maker_sizes[c] : 0u;
    }
}

void xo_menu_set_homebrew_logo(const u32 *points, u32 size) {
    menu.homebrew_logo = points;
    menu.homebrew_logo_size = points ? size : 0u;
}

static const u32 *logo_of(const u32 *points, u32 size, u32 *width, u32 *height) {
    *width = size & 0xffffu;
    *height = size >> 16;
    return points && *width && *height ? points : 0;
}

const u32 *xo_menu_entry_logo(u32 section, u32 entry, u32 *width, u32 *height) {
    *width = *height = 0;
    if (section != XO_MENU_SECTION_GAMES) return 0;
    if (entry < menu.tops) {
        u32 c = menu.top_index[entry];
        if (menu.top_what[entry] == TOP_PLATFORM) return logo_of(menu.maker_logo[c], menu.maker_logo_size[c], width, height);
        if (menu.top_what[entry] == TOP_CONSOLE) return logo_of(menu.console_logo[c], menu.console_logo_size[c], width, height);
        return 0;
    }
    if (homebrew_card() && entry == menu.tops) return logo_of(menu.homebrew_logo, menu.homebrew_logo_size, width, height);
    return 0;
}

u32 xo_menu_page_count(void) { return menu.screen == XO_MENU_PLATFORM ? menu.page_count : 0u; }
u32 xo_menu_page_row(void) { return menu.page_row; }
const char *xo_menu_page_heading(void) { return menu.page_heading; }

const char *xo_menu_page_label(u32 tile) {
    if (tile >= menu.page_count) return "";
    u32 k = menu.page_index[tile];
    if (menu.page_what[tile] == 2u) return k < menu.games ? menu.game_label[k] : "";
    if (k >= menu.consoles) return "";
    return menu.page_what[tile] ? menu.console_maker[k] : menu.console_label[k];
}

const char *xo_menu_page_detail(u32 tile) { return tile < menu.page_count ? menu.page_detail[tile] : ""; }

const u32 *xo_menu_page_logo(u32 tile, u32 *width, u32 *height) {
    *width = *height = 0;
    if (tile >= menu.page_count || menu.page_what[tile] == 2u) return 0;
    u32 c = menu.page_index[tile];
    if (c >= menu.consoles) return 0;
    return menu.page_what[tile] ? logo_of(menu.maker_logo[c], menu.maker_logo_size[c], width, height)
                                : logo_of(menu.console_logo[c], menu.console_logo_size[c], width, height);
}

const u8 *xo_menu_page_picture(u32 tile, u32 size) {
    if (tile >= menu.page_count || menu.page_what[tile] != 2u || menu.page_index[tile] >= menu.games) return 0;
    const u8 *picture = menu.game_picture[menu.page_index[tile]];
    if (!picture) return 0;
    return size == 96u ? picture : size == 40u ? picture + 96u * 96u / 2u : 0;
}

void xo_menu_game_list(const char *heading, const char *labels, u32 stride, u32 count, u32 first) {
    xo_menu_game_list_marked(heading, labels, stride, count, first, 0);
}

void xo_menu_game_list_marked(const char *heading, const char *labels, u32 stride, u32 count, u32 first, const u8 *marks) {
    xo_menu_game_list_consoles(heading, labels, stride, count, first, marks, 0);
}

void xo_menu_game_list_consoles(const char *heading, const char *labels, u32 stride, u32 count, u32 first,
                                const u8 *marks, const u8 *consoles) {
    menu.marks = marks;                         /* V1.32.0: the favourites, a byte a row (the caller's). */
    menu.row_consoles = consoles;               /* V1.50.0. */
    menu.rows_heading = heading;
    menu.rows = labels;
    menu.rows_stride = stride;
    menu.rows_count = labels && stride ? count : 0u;
    menu.row = first < menu.rows_count ? first : 0u;
    menu.at = menu.row;                         /* V1.34.0: a new list, no search. */
    menu.tab_focus = 0;                         /* V1.77.0: and the cursor on its tiles. */
    menu.searching = menu.found_count = 0;
    menu.search[0] = 0;
    show(XO_MENU_GAME_LIST);
}

/* ---- V1.34.0: a text asked with the keyboard on the screen; the search ---- */
void xo_menu_set_search_room(u32 *room, u32 most) {
    menu.found = room && most ? room : 0;
    menu.found_most = menu.found ? most : 0u;
    menu.searching = menu.found_count = 0;
    menu.at = menu.row;
}

const char *xo_menu_search(void) { return menu.searching ? menu.search : ""; }

static void text_into(char *to, const char *from, u32 size) {
    u32 i = 0;
    for (; from && from[i] && i + 1u < size; ++i) to[i] = from[i];
    for (; i < size; ++i) to[i] = 0;
}

u32 xo_menu_nas_slot(void) { return menu.nas_slot; }
u32 xo_menu_nas_target(void) { return menu.nas_target; }

void xo_menu_set_nas(const char *address, const char *share, const char *user, u32 password, u32 ready, u32 any) {
    text_into(menu.nas_address, address, sizeof(menu.nas_address));
    text_into(menu.nas_share, share, sizeof(menu.nas_share));
    text_into(menu.nas_user, user, sizeof(menu.nas_user));
    menu.nas_password = password != 0;
    menu.nas_ready = ready != 0;
    menu.nas_any = any != 0;
    if (menu.screen == XO_MENU_GROUP && menu.group == NAS_GROUP) show(XO_MENU_GROUP);
}

u32 xo_menu_answer(char *out, u32 capacity) {
    u32 what = menu.answer_for;
    if (out && capacity) text_into(out, what ? menu.answer : "", capacity);
    volatile char *wipe = menu.answer;          /* A password leaves the menu at once. */
    for (u32 i = 0; i < sizeof(menu.answer); ++i) wipe[i] = 0;
    menu.answer_for = XO_TEXT_NONE;
    return what;
}
u32 xo_menu_text_for(void) { return menu.screen == XO_MENU_ASK_TEXT ? menu.text_for : XO_TEXT_NONE; }

u32 xo_menu_typing(void) {
    return menu.screen == XO_MENU_KEYBOARD || menu.screen == XO_MENU_WIFI_PASSWORD || menu.screen == XO_MENU_RENAME
        || menu.screen == XO_MENU_ASK_TEXT;
}

/* The keyboard for `what`, starting from `preset`; done or not, back to the screen `back`. */
static void ask_text(u32 what, const char *heading, const char *preset, u32 back) {
    menu.text_for = what;
    menu.text_back = back;
    xo_keyboard_open(heading, 0);
    xo_keyboard_accents(1);
    if (preset && preset[0]) xo_keyboard_preset(preset);
    menu.screen = XO_MENU_ASK_TEXT;             /* The keyboard drew itself. */
}

/* The rows whose name holds every word of `query`; an empty one: the whole list, the cursor on its game. */
static void search_apply(const char *query) {
    u32 k = 0, keep = menu.row;
    for (; query[k] && k + 1u < XO_MENU_SEARCH_BYTES; ++k) menu.search[k] = query[k];
    menu.search[k] = 0;
    menu.searching = menu.found_count = 0;
    menu.at = keep;
    if (!k || !menu.found) {
        menu.search[0] = 0;
        return;
    }
    for (u32 i = 0; i < menu.rows_count && menu.found_count < menu.found_most; ++i)
        if (xo_games_match(menu.rows + i * menu.rows_stride, menu.search)) menu.found[menu.found_count++] = i;
    menu.searching = 1;
    menu.at = 0;                                /* The first found; nothing found: the game chosen stays. */
    if (menu.found_count) menu.row = menu.found[0];
}

static void search_clear(void) {
    menu.searching = menu.found_count = 0;
    menu.search[0] = 0;
    menu.at = menu.row;                         /* The whole list, the cursor on the game it was on. */
}

u32 xo_menu_game_row(void) { return menu.row; }

/* V1.34.0: the game shown `step` rows from the chosen one (those found while searching), or 0xffffffff. */
u32 xo_menu_game_near(int step) {
    int k = (int)menu.at + step;
    return k < 0 || (u32)k >= shown_rows() ? 0xffffffffu : real_row((u32)k);
}

void xo_menu_game_list_again(void) { show(XO_MENU_GAME_LIST); }
void xo_menu_sections(void) { show(XO_MENU_MAIN); }

void xo_menu_game_card(const char *heading, const char *place, const char *lines, u32 count) {
    xo_menu_game_card_saved(heading, place, lines, count, 0);
}

void xo_menu_game_card_saved(const char *heading, const char *place, const char *lines, u32 count, u32 saved) {
    xo_menu_game_card_facts(heading, place, 0, 0, XO_MENU_CONSOLES_MOST, lines, count, saved);
}

void xo_menu_game_card_facts(const char *heading, const char *place, const char *facts, u32 facts_count, u32 console,
                             const char *lines, u32 count, u32 saved) {
    menu.saved = saved != 0;                    /* V1.32.0. */
    menu.card_heading = heading;
    menu.card_place = place;
    menu.card_lines = lines;
    menu.card_count = count;
    menu.card_note = 0;
    menu.card_facts = facts;                    /* V1.50.0. */
    menu.card_facts_count = facts ? (facts_count < XO_MENU_CARD_FACTS ? facts_count : XO_MENU_CARD_FACTS) : 0u;
    menu.card_console = console;
    show(XO_MENU_GAME_CARD);
}

void xo_menu_game_note(const char *note) {
    menu.card_note = note;
    show(XO_MENU_GAME_CARD);
}

/* The chosen row's picture as the view shows it: waited for while it is another row's. */
static void game_picture_view(void) {
    if (menu.picture_row == menu.row && menu.picture_state)
        xo_view_picture(menu.picture, menu.picture_width, menu.picture_height, menu.picture_state);
    else
        xo_view_picture(0, 0, 0, XO_VIEW_PICTURE_WAITING);
}

/* V1.27.0: its list or its card shown again at once, whichever row it is for: a picture forgotten (its memory
 * given back) must leave the page that showed it. */
static void game_again(u32 row) {
    (void)row;
    if (menu.screen == XO_MENU_GAME_LIST || menu.screen == XO_MENU_GAME_CARD) show(menu.screen);
}

void xo_menu_game_picture(u32 row, const u32 *points, u32 width, u32 height, u32 state) {
    menu.picture_row = row;
    menu.picture = points;
    menu.picture_width = width;
    menu.picture_height = height;
    menu.picture_state = state;
    game_again(row);
}

void xo_menu_game_side(u32 row, const char *lines, u32 count) {
    menu.side_row = row;
    menu.side_count = 0;
    for (u32 i = 0; lines && i < count && i < XO_MENU_SIDE_LINES; ++i) {
        u32 k = 0;
        for (; k + 1u < XO_MENU_CARD_WIDTH && lines[i * XO_MENU_CARD_WIDTH + k]; ++k)
            menu.side[i][k] = lines[i * XO_MENU_CARD_WIDTH + k];
        menu.side[i][k] = 0;
        menu.side_count++;
    }
    game_again(row);
}
const char *xo_menu_game_folder(void) { return menu.game < menu.games ? menu.game_folder[menu.game] : ""; }

/* "COMETE.XOA" -> label "Comete" (or the name it gives itself), text "LANCER COMETE". */
void xo_menu_set_programs(const char *names, const char *labels, const u8 *const *pictures, u32 count) {
    if (count > XO_MENU_PROGRAMS_MOST) count = XO_MENU_PROGRAMS_MOST;
    menu.programs = 0;
    for (u32 p = 0; names && p < count; ++p) {
        const char *name = names + p * XO_MENU_PROGRAM_NAME;
        u32 n = 0, dot = 0;
        for (; n + 1u < XO_MENU_PROGRAM_NAME && name[n]; ++n) {
            menu.program_name[menu.programs][n] = name[n];
            if (name[n] == '.') dot = n;
        }
        menu.program_name[menu.programs][n] = 0;
        if (!dot) dot = n;
        u32 k = 0;
        for (; k < dot; ++k) {
            char ch = name[k];
            menu.program_label[menu.programs][k] = (k && ch >= 'A' && ch <= 'Z') ? (char)(ch + 32) : ch;
        }
        menu.program_label[menu.programs][k] = 0;
        const char *own = labels ? labels + p * XO_MENU_PROGRAM_LABEL : 0;
        if (own && own[0]) {                    /* V1.22.0: "Cin\xe9ma", "Boussole"... */
            for (k = 0; k + 1u < XO_MENU_PROGRAM_LABEL && own[k]; ++k) menu.program_label[menu.programs][k] = own[k];
            menu.program_label[menu.programs][k] = 0;
        }
        menu.program_picture[menu.programs] = pictures ? pictures[p] : 0;
        const char *verb = "LANCER ";
        u32 t = 0;
        while (verb[t]) {
            menu.program_text[menu.programs][t] = verb[t];
            t++;
        }
        for (k = 0; k < dot; ++k) menu.program_text[menu.programs][t++] = name[k];
        menu.program_text[menu.programs][t] = 0;
        menu.programs++;
    }
    if (menu.section == XO_MENU_SECTION_PROGRAMS && menu.selection >= entry_count(menu.section)) menu.selection = 0;
    if (menu.screen == XO_MENU_MAIN) show(XO_MENU_MAIN);
}

const char *xo_menu_program(void) { return menu.program < menu.programs ? menu.program_name[menu.program] : ""; }

void xo_menu_set_settings(u32 backdrop, u32 motion) {
    menu.backdrop = backdrop < XO_BACKDROP_STYLES ? backdrop : XO_BACKDROP_BOTH;
    menu.motion = motion ? 1u : 0u;
    if (menu.screen == XO_MENU_MAIN) show(XO_MENU_MAIN);
}

void xo_menu_set_look(u32 accent, u32 rest) {
    menu.accent = accent < XO_MENU_ACCENTS ? accent : 0u;
    menu.rest = rest < XO_MENU_RESTS ? rest : 0u;
    if (menu.screen == XO_MENU_MAIN) show(XO_MENU_MAIN);
}

u32 xo_menu_accent(void) { return menu.accent; }
u32 xo_menu_rest(void) { return menu.rest; }
u32 xo_menu_rest_minutes(void) { return menu.rest == 0u ? 5u : menu.rest == 1u ? 15u : 0u; }
u32 xo_menu_backdrop(void) { return menu.backdrop; }
u32 xo_menu_motion(void) { return menu.motion; }
u32 xo_menu_private(void) {
    return menu.screen == XO_MENU_KEYBOARD || menu.screen == XO_MENU_WIFI_LIST
        || menu.screen == XO_MENU_WIFI_RESULT || menu.screen == XO_MENU_WIFI_PASSWORD || menu.screen == XO_MENU_RENAME
        || menu.screen == XO_MENU_ASK_BACKUP || menu.screen == XO_MENU_BACKUP      /* M130: never read from the PC. */
        || (menu.screen == XO_MENU_ASK_TEXT && menu.text_for >= XO_TEXT_NAS_ADDRESS   /* V1.36.0: the NAS's. */
            && menu.text_for <= XO_TEXT_NAS_PASSWORD)
        || (menu.screen == XO_MENU_ASK_TEXT && menu.text_for == XO_TEXT_WEATHER)      /* V1.78.0: where the user is. */
        || (menu.screen == XO_MENU_GROUP && menu.group == NAS_GROUP);
}
u32 xo_menu_list_row(void) { return menu.list_row; }
u32 xo_menu_led_choice(void) { return menu.led_row; }

static u32 keyboard_keys(u32 pressed) {
    return ((pressed & (XO_PAD_UP | STICK_UP)) ? XO_KB_UP : 0)
         | ((pressed & (XO_PAD_DOWN | STICK_DOWN)) ? XO_KB_DOWN : 0)
         | ((pressed & XO_PAD_LEFT) ? XO_KB_LEFT : 0)
         | ((pressed & XO_PAD_RIGHT) ? XO_KB_RIGHT : 0)
         | ((pressed & XO_PAD_A) ? XO_KB_ADD : 0)
         | ((pressed & XO_PAD_X) ? XO_KB_ERASE : 0)
         | ((pressed & XO_PAD_Y) ? XO_KB_PAGE : 0)
         | ((pressed & XO_PAD_START) ? XO_KB_DONE : 0)
         | ((pressed & XO_PAD_BACK) ? XO_KB_LAYOUT : 0)
         | ((pressed & XO_PAD_LB) ? XO_KB_CURSOR_LEFT : 0)      /* V1.8.0: the cursor in the text. */
         | ((pressed & XO_PAD_RB) ? XO_KB_CURSOR_RIGHT : 0)
         | ((pressed & XO_PAD_B) ? XO_KB_CANCEL : 0);
}

/* Where a question, or the cores' page, goes back to. */
static u32 back_screen(void) { return home(); }

static u32 open_entry(const struct entry *e) {
    switch (e->what) {
    case DO_DISC:
        menu.screen = XO_MENU_FILES;                    /* Same browser, other source. */
        xo_files_open_disc();
        return XO_ACTION_NONE;
    case DO_HARD:
        menu.screen = XO_MENU_FILES;
        xo_files_open_hard();
        return XO_ACTION_NONE;
    case DO_HARD_IMAGES:
    case DO_HARD_MUSIC:
    case DO_HARD_VIDEOS:
        /* V1.28.0: the caller looks on the hard disk and on the key (xo_menu_media_choice). */
        menu.media_kind = e->what == DO_HARD_IMAGES ? XO_MEDIA_IMAGES : e->what == DO_HARD_MUSIC ? XO_MEDIA_MUSIC : XO_MEDIA_VIDEOS;
        return XO_ACTION_MEDIA_PLACES;
    case DO_GROUP_NAS:                                  /* V1.36.0: from Réseau, back to it. */
        menu.nas_from_network = menu.group == 1u;
        menu.group = NAS_GROUP;
        menu.group_row = 0;
        show(XO_MENU_GROUP);
        return XO_ACTION_NONE;
    case DO_NAS:                                        /* V1.36.0: its files, or what to reach first. */
    case DO_NAS_OPEN:
        /* V1.38.0: from Fichiers and Multimédia every server given, from the page the one it shows. */
        if (e->what == DO_NAS ? !menu.nas_any : !menu.nas_ready) {
            if (e->what == DO_NAS) menu.nas_from_network = 0;
            menu.group = NAS_GROUP;
            menu.group_row = 1u;                        /* Its address. */
            show(XO_MENU_GROUP);
            return XO_ACTION_NONE;
        }
        menu.nas_target = e->what == DO_NAS ? 0xffffffffu : menu.nas_slot;
        menu.screen = XO_MENU_FILES;                    /* The caller opens the browser there. */
        return XO_ACTION_NAS_OPEN;
    case DO_NAS_SLOT:                                   /* V1.38.0: A as right. */
        cycle(DO_NAS_SLOT, 1);
        show(XO_MENU_GROUP);
        return XO_ACTION_NAS_SLOT;
    case DO_SOUNDS:                                     /* V1.78.0: A as right. */
    case DO_BOOT_SOUND:
    case DO_CD_TITLES:                                  /* V1.80.0. */
    case DO_BAR:
    case DO_SYSTEM_FILES:                               /* V1.86.0. */
    case DO_WEATHER_UNIT:
        cycle(e->what, 1);
        show(XO_MENU_GROUP);
        return XO_ACTION_SETTINGS;
    case DO_FORGET_RECENTS:                             /* The caller forgets them, on the key too. */
        return XO_ACTION_FORGET_RECENTS;
    case DO_WEATHER_PLACE:                              /* A town's name, typed; none: no weather. */
        ask_text(XO_TEXT_WEATHER, "LIEU DE LA METEO, UNE VILLE ; VIDE : PAS DE METEO (START : CHERCHER, B : ANNULER)",
                 menu.weather_place, XO_MENU_GROUP);
        return XO_ACTION_NONE;
    case DO_NAS_ADDRESS:
        ask_text(XO_TEXT_NAS_ADDRESS, "ADRESSE DU NAS, EXEMPLE 192.168.1.20 (START : GARDER, B : ANNULER)",
                 menu.nas_address, XO_MENU_GROUP);
        return XO_ACTION_NONE;
    case DO_NAS_SHARE:
        ask_text(XO_TEXT_NAS_SHARE, "DOSSIER PARTAGE, VIDE POUR LES VOIR TOUS (START : GARDER, B : ANNULER)", menu.nas_share,
                 XO_MENU_GROUP);
        return XO_ACTION_NONE;
    case DO_NAS_USER:
        ask_text(XO_TEXT_NAS_USER, "UTILISATEUR DU NAS, VIDE POUR INVITE (START : GARDER, B : ANNULER)",
                 menu.nas_user, XO_MENU_GROUP);
        return XO_ACTION_NONE;
    case DO_NAS_PASSWORD:
        ask_text(XO_TEXT_NAS_PASSWORD, "MOT DE PASSE DU NAS (START : GARDER, B : ANNULER)", "", XO_MENU_GROUP);
        return XO_ACTION_NONE;
    case DO_NAS_FORGET:
        return XO_ACTION_NAS_FORGET;                    /* The caller forgets it, NAS.SAV too. */
    case DO_GROUP_NETWORK:
    case DO_GROUP_DISPLAY:
    case DO_GROUP_LOOK:
    case DO_GROUP_LANGUAGE:
    case DO_GROUP_PADS:
    case DO_GROUP_SOUND:                                /* V1.78.0. */
        menu.group = e->what - DO_GROUP_NETWORK + 1u;   /* V1.28.0. */
        menu.group_row = 0;
        show(XO_MENU_GROUP);
        return XO_ACTION_NONE;
    case DO_RESUME:                                     /* V1.54.0: the caller opens its card. V1.76.0: which. */
        menu.resume_chosen = menu.section == XO_MENU_SECTION_HOME && menu.selection < xo_menu_recents() ? menu.selection : 0u;
        if (menu.resume_kind[menu.resume_chosen] > 1u) menu.screen = XO_MENU_FILES;      /* V1.77.0: a film, a sound: the browser on it. */
        return XO_ACTION_RESUME;
    case DO_EMULATORS:                                  /* V1.72.0. */
        menu.emus_row = 0;
        show(XO_MENU_EMUS);
        return XO_ACTION_NONE;
    case DO_THEME:                                      /* V1.52.0: as a language. */
    case DO_LANGUAGE:                                   /* V1.51.0: the next one, when the key has some. */
        if (!cycle(e->what, 1)) {
            show(home());
            return XO_ACTION_NONE;
        }
        show(home());
        return XO_ACTION_SETTINGS;
    case DO_NET_BOOT:                                   /* V1.29.0: the caller keeps it (REGLAGES.SAV). */
        cycle(DO_NET_BOOT, 1);
        show(home());
        return XO_ACTION_SETTINGS;
    case DO_NETWORK:
        menu.screen = XO_MENU_NETWORK;                  /* The caller draws it (M101). */
        return XO_ACTION_NET_PAGE;
    case DO_SYSTEM:
        menu.screen = XO_MENU_SYSTEM;                   /* The caller draws it (M124). */
        return XO_ACTION_SYSTEM_PAGE;
    case DO_PROGRAMS:
        menu.section = XO_MENU_SECTION_PROGRAMS;
        menu.selection = 0;
        show(XO_MENU_MAIN);
        return XO_ACTION_PROGRAMS;
    case DO_PROGRAM:
        menu.program = menu.selection;
        menu.screen = XO_MENU_FILES;                    /* The caller opens the browser on it. */
        return XO_ACTION_PROGRAM;
    case DO_CONSOLE:                                    /* V1.26.0: the caller reads its games. */
        menu.console = menu.selection < menu.tops ? menu.top_index[menu.selection] : 0u;
        menu.from_page = 0;
        return XO_ACTION_CONSOLE;
    case DO_PLATFORM:                                   /* V1.32.0: its consoles. */
    case DO_HOMEBREW:                                   /* V1.32.0: its platforms. */
        menu.page_homebrew = e->what == DO_HOMEBREW;
        menu.page_maker = e->what == DO_PLATFORM && menu.selection < menu.tops ? menu.top_index[menu.selection] + 1u : 0u;
        menu.page_row = 0;
        show(XO_MENU_PLATFORM);
        return XO_ACTION_NONE;
    case DO_FAVORITES:                                  /* V1.32.0: the caller lists them. */
        menu.from_page = 0;
        return XO_ACTION_FAVORITES;
    case DO_GAME:                                       /* V1.26.0: the same, in the game's folder. */
        menu.game = menu.selection - menu.tops;
        menu.screen = XO_MENU_FILES;
        return XO_ACTION_GAME;
    case DO_BACKDROP:
    case DO_MOTION:
    case DO_ACCENT:
    case DO_REST:
    case DO_TIMEZONE:                                   /* V1.30.0. */
    case DO_KEYMAP:
    case DO_MOUSE_SPEED:
    case DO_MOUSE_HAND:
        cycle(e->what, 1);
        show(home());
        return XO_ACTION_SETTINGS;                      /* The caller keeps it. */
    case DO_RESOLUTION:                                 /* V1.14.0. */
        menu.resolution_row = menu.resolution_now;
        show(XO_MENU_RESOLUTION);
        return XO_ACTION_NONE;
    case DO_ADVANCED:
        menu.advanced_row = 0;
        show(XO_MENU_ADVANCED);                         /* M129. */
        return XO_ACTION_NONE;
    case DO_LEDS:
        menu.led_row = 0;
        show(XO_MENU_LEDS);
        return XO_ACTION_NONE;
    case DO_BACKUP:
        show(XO_MENU_ASK_BACKUP);                       /* M130: the warning first. */
        return XO_ACTION_NONE;
    case DO_CHIP_DRAW:
        menu.chip_wanted = !menu.chip_wanted;           /* V1.8.0: the caller keeps it, and starts or stops. */
        show(XO_MENU_ADVANCED);
        return XO_ACTION_CHIP_DRAW;
    case DO_DEVICE_IRQ:
        menu.devices_wanted = !menu.devices_wanted;     /* V1.9.0: the caller keeps it, and joins or lets go. */
        show(XO_MENU_ADVANCED);
        return XO_ACTION_DEVICE_IRQ;
    case DO_UPDATE:                                     /* V1.87.0: the caller starts MAJ.XOA. */
        return XO_ACTION_UPDATE;
    case DO_RADIO:                                      /* V1.88.0: the caller starts RADIO.XOA. */
        return XO_ACTION_RADIO;
    default:
        show(e->what == DO_PAD ? XO_MENU_PAD
             : e->what == DO_KEY ? XO_MENU_FILES
             : e->what == DO_WIFI_SCAN ? XO_MENU_ASK_SCAN
             : e->what == DO_KEYBOARD ? XO_MENU_KEYBOARD
             : e->what == DO_FORGET ? XO_MENU_ASK_FORGET
             : e->what == DO_ABOUT ? XO_MENU_ABOUT : XO_MENU_ASK_OFF);
        return XO_ACTION_NONE;
    }
}

/* M125: the buttons held now taken as seen, nothing done (a press that
 * only woke the resting screen). */
void xo_menu_hold(const struct xo_pad_state *pad) {
    if (!pad || !pad->connected) {
        menu.previous = 0xffffffffu;
        return;
    }
    u32 now = pad->buttons & 0xffffu;
    if (pad->ly >= 0x4000u && pad->ly < 0x8000u) now |= STICK_UP;
    if (pad->ly >= 0x8000u && pad->ly <= 0xc000u) now |= STICK_DOWN;
    menu.previous = now;
}

static u32 deaf;                                /* V1.23.9: the start-up screen still shows. */

/* V1.79.0: a disc was put in the drive: asked on the main menu only (anywhere else the user is at something). */
u32 xo_menu_disc(u32 audio) {
    if (menu.screen != XO_MENU_MAIN || deaf) return 0;
    menu.disc_audio = audio != 0u;
    menu.disc_album[0] = menu.disc_artist[0] = 0;
    show(XO_MENU_ASK_DISC);
    return 1;
}

/* V1.83.0: the PlayStation disc's question (include/menu.h). */
void xo_menu_ask_resume(void) {
    menu.resume_answered = 0;
    show(XO_MENU_ASK_RESUME);
}

u32 xo_menu_resume_answered(void) {
    u32 was = menu.resume_answered;
    menu.resume_answered = 0;
    return was;
}

/* V1.80.0: the album and its artist in the window (include/menu.h). */
u32 xo_menu_disc_titles(const char *album, const char *artist) {
    u32 n = 0, k = 0;
    for (; album && album[n] && n + 1u < sizeof(menu.disc_album); ++n) menu.disc_album[n] = album[n];
    menu.disc_album[n] = 0;
    for (; artist && artist[k] && k + 1u < sizeof(menu.disc_artist); ++k) menu.disc_artist[k] = artist[k];
    menu.disc_artist[k] = 0;
    if (menu.screen != XO_MENU_ASK_DISC) return 0;
    show(XO_MENU_ASK_DISC);
    return 1;
}

void xo_menu_set_cd_titles(u32 on) { menu.cd_titles = on != 0u; }
u32 xo_menu_cd_titles(void) { return menu.cd_titles; }

/* V1.80.0: the games' own pictures for their tiles, by row of the list shown (include/menu.h). */
#define MENU_TILES 64u
static struct {
    u32 row;                                    /* + 1; 0: empty. */
    const u32 *points;
} tiles[MENU_TILES];
static u32 tiles_next;

static const u32 *tile_of(u32 row) {
    for (u32 k = 0; k < MENU_TILES; ++k)
        if (tiles[k].row == row + 1u) return tiles[k].points;
    return 0;
}

void xo_menu_game_tile(u32 row, const u32 *points) {
    if (row == 0xffffffffu) {
        for (u32 k = 0; k < MENU_TILES; ++k) tiles[k].row = 0;
        tiles_next = 0;
    } else {
        u32 at = MENU_TILES;
        for (u32 k = 0; k < MENU_TILES && at == MENU_TILES; ++k)
            if (tiles[k].row == row + 1u) at = k;
        for (u32 k = 0; k < MENU_TILES && at == MENU_TILES; ++k)
            if (!tiles[k].row) at = k;
        if (at == MENU_TILES) at = tiles_next++ % MENU_TILES;     /* The one given longest ago. */
        tiles[at].row = points ? row + 1u : 0u;
        tiles[at].points = points;
    }
    if (menu.screen == XO_MENU_GAME_LIST && list_grid()) show(XO_MENU_GAME_LIST);
}

u32 xo_menu_game_page(u32 *rows, u32 most) {
    if (menu.screen != XO_MENU_GAME_LIST || !list_grid() || !rows) return 0;
    u32 per = game_rows(), total = shown_rows(), count = 0;
    for (u32 k = menu.at / per * per; k < total && count < per && count < most; ++k) rows[count++] = real_row(k);
    return count;
}

void xo_menu_deaf(u32 on) {
    deaf = on != 0;
    menu.previous = 0xffffffffu;
}

u32 xo_menu_input(const struct xo_pad_state *pad) {
    if (deaf || !pad || !pad->connected) {
        /* Everything counts as already held: after the pad comes back, a
         * button acts only once it has been released and pressed again. */
        menu.previous = 0xffffffffu;
        return XO_ACTION_NONE;
    }
    u32 now = pad->buttons & 0xffffu;
    /* Left stick Y is two's complement: 0x4000..0x7fff up, 0x8000..0xc000 down. */
    if (pad->ly >= 0x4000u && pad->ly < 0x8000u) now |= STICK_UP;
    if (pad->ly >= 0x8000u && pad->ly <= 0xc000u) now |= STICK_DOWN;
    u32 pressed = now & ~menu.previous;
    menu.pressed_last = pressed;                 /* V1.78.0: for the menu's sounds. */
    menu.previous = now;

    switch (menu.screen) {
    case XO_MENU_MAIN: {
        u32 count = entry_count(menu.section);
        if (pressed & (XO_PAD_LB | XO_PAD_RB)) {
            menu.section = (menu.section + ((pressed & XO_PAD_RB) ? 1u : XO_MENU_SECTIONS - 1u)) % XO_MENU_SECTIONS;
            menu.selection = 0;
            show(XO_MENU_MAIN);
            if (menu.section == XO_MENU_SECTION_PROGRAMS) return XO_ACTION_PROGRAMS;   /* The caller looks at the key. */
            if (menu.section == XO_MENU_SECTION_GAMES) return XO_ACTION_GAMES;         /* V1.26.0: the same. */
        } else if (pressed & (XO_PAD_UP | STICK_UP | XO_PAD_DOWN | STICK_DOWN)) {        /* V1.51.1: a row. */
            if (menu.section == XO_MENU_SECTION_HOME && xo_menu_resume_shown()
                && xo_theme_value(XO_THEME_LAYOUT) == 1u)     /* V1.54.0: Vitrine, "Reprendre" above its row. */
                menu.selection = menu.selection ? 0u : 1u;
            else
                menu.selection = grid_step(menu.selection, count, 0, (pressed & (XO_PAD_UP | STICK_UP)) ? -1 : 1);
            show(XO_MENU_MAIN);
        } else if (pressed & XO_PAD_LEFT) {
            menu.selection = count ? (menu.selection + count - 1u) % count : 0;
            show(XO_MENU_MAIN);
        } else if (pressed & XO_PAD_RIGHT) {
            menu.selection = count ? (menu.selection + 1u) % count : 0;
            show(XO_MENU_MAIN);
        } else if (pressed & (XO_PAD_A | XO_PAD_X)) {
            struct entry spare;
            const struct entry *e = entry_of(menu.section, menu.selection, &spare);
            if (!e) break;
            if (pressed & XO_PAD_X) break;
            return open_entry(e);
        }
        break;
    }
    case XO_MENU_GROUP: {                               /* V1.28.0. */
        const struct group *g = &groups[menu.group ? menu.group - 1u : 0u];
        if ((pressed & (XO_PAD_LB | XO_PAD_RB)) && menu.group && menu.group != NAS_GROUP) {
            /* V1.78.0: the sub-menu before, the one after, round; its first row. */
            u32 most = NAS_GROUP - 1u;
            menu.group = (menu.group - 1u + ((pressed & XO_PAD_RB) ? 1u : most - 1u)) % most + 1u;
            menu.group_row = 0;
            show(XO_MENU_GROUP);
        } else if (pressed & (XO_PAD_UP | STICK_UP)) {
            menu.group_row = (menu.group_row + g->count - 1u) % g->count;
            show(XO_MENU_GROUP);
        } else if (pressed & (XO_PAD_DOWN | STICK_DOWN)) {
            menu.group_row = (menu.group_row + 1u) % g->count;
            show(XO_MENU_GROUP);
        } else if ((pressed & (XO_PAD_LEFT | XO_PAD_RIGHT))
                   && cycle(g->entry[menu.group_row < g->count ? menu.group_row : 0u].what, (pressed & XO_PAD_RIGHT) != 0)) {
            show(XO_MENU_GROUP);                        /* V1.30.0: left and right change a setting. */
            /* V1.38.0: the server shown is no setting: the caller shows its values. */
            return g->entry[menu.group_row < g->count ? menu.group_row : 0u].what == DO_NAS_SLOT ? XO_ACTION_NAS_SLOT
                                                                                              : XO_ACTION_SETTINGS;
        } else if (pressed & XO_PAD_A) {
            return open_entry(&g->entry[menu.group_row < g->count ? menu.group_row : 0u]);
        } else if ((pressed & XO_PAD_B) && menu.group == NAS_GROUP && menu.nas_from_network) {
            menu.group = 1;                             /* V1.36.0: back to Réseau, on its row. */
            menu.group_row = groups[0].count - 1u;
            show(XO_MENU_GROUP);
        } else if (pressed & XO_PAD_B) {
            /* Back to Réglages, on the card of the sub-menu left (V1.78.0: LB and RB may have changed it). */
            for (u32 i = 0; i < sections[XO_MENU_SECTION_SETTINGS].count; ++i)
                if (sections[XO_MENU_SECTION_SETTINGS].entry[i].what == DO_GROUP_NETWORK + menu.group - 1u) menu.selection = i;
            show(XO_MENU_MAIN);
        }
        break;
    }
    case XO_MENU_MEDIA_CHOICE:                          /* V1.28.0. */
        if (pressed & (XO_PAD_UP | STICK_UP | XO_PAD_DOWN | STICK_DOWN)) {
            menu.media_row ^= 1u;
            show(XO_MENU_MEDIA_CHOICE);
        } else if (pressed & XO_PAD_A) {
            menu.screen = XO_MENU_FILES;                /* The caller opens the browser there. */
            return XO_ACTION_MEDIA_OPEN;
        } else if (pressed & XO_PAD_B) {
            show(XO_MENU_MAIN);
        }
        break;
    /* ---- V1.72.0: Réglages › Émulateurs ---- */
    case XO_MENU_EMUS: {
        u32 count = xo_emu_count() < XO_EMU_MOST ? xo_emu_count() : XO_EMU_MOST;
        if (pressed & (XO_PAD_UP | STICK_UP)) {
            menu.emus_row = (menu.emus_row + count - 1u) % count;
            show(XO_MENU_EMUS);
        } else if (pressed & (XO_PAD_DOWN | STICK_DOWN)) {
            menu.emus_row = (menu.emus_row + 1u) % count;
            show(XO_MENU_EMUS);
        } else if (pressed & XO_PAD_A) {
            menu.emu = menu.emus_row;
            menu.emu_row = 0;
            show(XO_MENU_EMU);
        } else if (pressed & XO_PAD_B) {
            show(XO_MENU_MAIN);                         /* Back to Réglages, on the same card. */
        }
        break;
    }
    case XO_MENU_EMU: {
        u32 c = emu_open();
        struct xo_emu_settings *s = &menu.emu_settings[c];
        u32 forward = !(pressed & XO_PAD_LEFT);
        if (pressed & (XO_PAD_UP | STICK_UP)) {
            menu.emu_row = (menu.emu_row + EMU_ROWS - 1u) % EMU_ROWS;
            show(XO_MENU_EMU);
        } else if (pressed & (XO_PAD_DOWN | STICK_DOWN)) {
            menu.emu_row = (menu.emu_row + 1u) % EMU_ROWS;
            show(XO_MENU_EMU);
        } else if ((pressed & XO_PAD_A) && menu.emu_row == 0u) {
            menu.emu_key_row = 0;
            show(XO_MENU_EMU_KEYS);
        } else if ((pressed & XO_PAD_A) && menu.emu_row == 3u) {
            xo_emu_usual(c, s);
            show(XO_MENU_EMU);
            return XO_ACTION_SETTINGS;                  /* The caller keeps them. */
        } else if ((pressed & (XO_PAD_A | XO_PAD_LEFT | XO_PAD_RIGHT)) && (menu.emu_row == 1u || menu.emu_row == 2u)) {
            if (menu.emu_row == 1u) s->image = (u8)((s->image + (forward ? 1u : XO_EMU_IMAGES - 1u)) % XO_EMU_IMAGES);
            else s->smooth = (u8)((s->smooth + (forward ? 1u : XO_EMU_SMOOTHS - 1u)) % XO_EMU_SMOOTHS);
            show(XO_MENU_EMU);
            return XO_ACTION_SETTINGS;
        } else if (pressed & XO_PAD_B) {
            show(XO_MENU_EMUS);
        }
        break;
    }
    case XO_MENU_EMU_KEYS: {
        u32 c = emu_open();
        const struct xo_emu_console *console = xo_emu_console(c);
        u32 count = console && console->keys ? console->keys : 1u;
        if (pressed & (XO_PAD_UP | STICK_UP)) {
            menu.emu_key_row = (menu.emu_key_row + count - 1u) % count;
            show(XO_MENU_EMU_KEYS);
        } else if (pressed & (XO_PAD_DOWN | STICK_DOWN)) {
            menu.emu_key_row = (menu.emu_key_row + 1u) % count;
            show(XO_MENU_EMU_KEYS);
        } else if (pressed & (XO_PAD_A | XO_PAD_LEFT | XO_PAD_RIGHT)) {
            u8 *key = &menu.emu_settings[c].key[menu.emu_key_row < XO_EMU_KEYS ? menu.emu_key_row : 0u];
            *key = (u8)((*key + ((pressed & XO_PAD_LEFT) ? XO_PADKEY_SOURCES - 1u : 1u)) % XO_PADKEY_SOURCES);
            show(XO_MENU_EMU_KEYS);
            return XO_ACTION_SETTINGS;
        } else if (pressed & XO_PAD_B) {
            show(XO_MENU_EMU);
        }
        break;
    }
    case XO_MENU_ADVANCED:
        if (pressed & (XO_PAD_UP | STICK_UP)) {
            menu.advanced_row = (menu.advanced_row + ADVANCED_COUNT - 1u) % ADVANCED_COUNT;
            show(XO_MENU_ADVANCED);
        } else if (pressed & (XO_PAD_DOWN | STICK_DOWN)) {
            menu.advanced_row = (menu.advanced_row + 1u) % ADVANCED_COUNT;
            show(XO_MENU_ADVANCED);
        } else if (pressed & XO_PAD_A) {
            return open_entry(&advanced[menu.advanced_row]);
        } else if (pressed & XO_PAD_B) {
            show(XO_MENU_MAIN);
        }
        break;
    case XO_MENU_ASK_BACKUP:
        if (pressed & XO_PAD_B) {
            show(XO_MENU_ADVANCED);
        } else if (pressed & XO_PAD_A) {
            menu.screen = XO_MENU_BACKUP;               /* The caller draws it as it goes. */
            return XO_ACTION_BACKUP;
        }
        break;
    case XO_MENU_BACKUP:
        if (pressed & XO_PAD_B) show(XO_MENU_ADVANCED);
        break;
    case XO_MENU_LEDS:
        if (pressed & (XO_PAD_UP | STICK_UP)) {
            menu.led_row = (menu.led_row + XO_MENU_LED_CHOICES - 1u) % XO_MENU_LED_CHOICES;
            show(XO_MENU_LEDS);
        } else if (pressed & (XO_PAD_DOWN | STICK_DOWN)) {
            menu.led_row = (menu.led_row + 1u) % XO_MENU_LED_CHOICES;
            show(XO_MENU_LEDS);
        } else if (pressed & XO_PAD_A) {
            return XO_ACTION_LEDS;                      /* The caller sends it; the page stays. */
        } else if (pressed & XO_PAD_B) {
            show(XO_MENU_ADVANCED);
        }
        break;
    case XO_MENU_ABOUT:
    case XO_MENU_SYSTEM:
        if (pressed & XO_PAD_B) show(XO_MENU_MAIN);
        if ((pressed & XO_PAD_X) && menu.screen == XO_MENU_SYSTEM) return XO_ACTION_SYSTEM_PAGE;   /* Read again. */
        break;
    case XO_MENU_PAD:
        if ((now & (XO_PAD_BACK | XO_PAD_START)) == (XO_PAD_BACK | XO_PAD_START)) {
            show(home());
        } else if ((now & 0xffffu) != menu.shown_buttons) {
            menu.shown_buttons = now & 0xffffu;
            xo_screen_pad_buttons(menu.shown_buttons);
        }
        break;
    case XO_MENU_NETWORK:
        if (pressed & XO_PAD_X) return XO_ACTION_NET_PAGE;      /* Read again. */
        if (pressed & XO_PAD_Y) return XO_ACTION_NET_RENEW;     /* Addresses asked again (M101). */
        if (pressed & XO_PAD_START) return XO_ACTION_NET_SWITCH;    /* M103: closes, or asks first. */
        if (pressed & XO_PAD_A) return XO_ACTION_NET_LOOKUP;    /* M103: the name looked up, if open. */
        if (pressed & XO_PAD_BACK) return XO_ACTION_NET_REMOTE; /* M108: the PC's commands opened or closed. */
        if (pressed & XO_PAD_B) show(home());           /* M125: opened by its card, back to it (V1.28.0: its sub-menu). */
        break;
    case XO_MENU_PLATFORM:                              /* V1.32.0. */
        if (pressed & XO_PAD_B) {
            if (menu.page_homebrew && menu.page_maker) {    /* HomeBrew's platforms again. */
                menu.page_maker = 0;
                menu.page_row = menu.page_back;
                show(XO_MENU_PLATFORM);
            } else {
                show(XO_MENU_MAIN);
            }
        } else if (menu.page_count && (pressed & (XO_PAD_UP | STICK_UP | XO_PAD_DOWN | STICK_DOWN))) {   /* V1.51.1. */
            menu.page_row = grid_step(menu.page_row, menu.page_count, 1, (pressed & (XO_PAD_UP | STICK_UP)) ? -1 : 1);
            show(XO_MENU_PLATFORM);
        } else if (menu.page_count && (pressed & XO_PAD_LEFT)) {
            menu.page_row = (menu.page_row + menu.page_count - 1u) % menu.page_count;
            show(XO_MENU_PLATFORM);
        } else if (menu.page_count && (pressed & XO_PAD_RIGHT)) {
            menu.page_row = (menu.page_row + 1u) % menu.page_count;
            show(XO_MENU_PLATFORM);
        } else if (menu.page_count && (pressed & XO_PAD_A) && menu.page_row < menu.page_count
                   && menu.page_what[menu.page_row] == 2u) {      /* V1.33.0: a XenonOS game, in its folder. */
            menu.game = menu.page_index[menu.page_row];
            menu.screen = XO_MENU_FILES;
            return XO_ACTION_GAME;
        } else if (menu.page_count && (pressed & XO_PAD_A) && menu.page_row < menu.page_count) {
            u32 c = menu.page_index[menu.page_row];
            if (menu.page_what[menu.page_row]) {        /* A platform of HomeBrew: its consoles. */
                menu.page_back = menu.page_row;
                menu.page_maker = c + 1u;
                menu.page_row = 0;
                show(XO_MENU_PLATFORM);
            } else {
                menu.console = c;
                menu.from_page = 1;
                return XO_ACTION_CONSOLE;
            }
        }
        break;
    case XO_MENU_GAME_LIST: {                           /* V1.26.0. */
        u32 per = game_rows(), grid = list_grid();      /* V1.77.0. */
        u32 total = shown_rows(), pages = (total + per - 1u) / per, page = menu.at / per, moved = 1;
        if (grid && menu.tab_focus) {                   /* The cursor among the tabs: up and down, A opens, B or right back. */
            u32 tabs = tabs_count(), fav = menu.favorites ? 1u : 0u;
            if (!tabs || (pressed & (XO_PAD_B | XO_PAD_RIGHT))) {
                menu.tab_focus = 0;
            } else if (pressed & (XO_PAD_UP | STICK_UP)) {
                menu.tab_at = (menu.tab_at + tabs - 1u) % tabs;
            } else if (pressed & (XO_PAD_DOWN | STICK_DOWN)) {
                menu.tab_at = (menu.tab_at + 1u) % tabs;
            } else if (pressed & XO_PAD_A) {
                menu.tab_focus = 0;
                if (menu.tab_at == tab_now()) {
                    show(XO_MENU_GAME_LIST);            /* The one shown: back to its tiles. */
                    break;
                }
                if (fav && !menu.tab_at) return XO_ACTION_FAVORITES;       /* The caller lists them, */
                menu.console = menu.tab_at - fav;
                return XO_ACTION_CONSOLE;               /* or reads that console's games. */
            } else {
                break;
            }
            show(XO_MENU_GAME_LIST);
            break;
        }
        if (pressed & XO_PAD_B) {
            if (menu.searching) {                       /* V1.34.0: the search goes first. */
                search_clear();
                show(XO_MENU_GAME_LIST);
            } else {
                show(menu.from_page ? XO_MENU_PLATFORM : XO_MENU_MAIN);   /* Back where it was opened (V1.32.0). */
            }
            break;
        }
        if (menu.found && (pressed & XO_PAD_X)) {       /* V1.34.0: X searches, the last search to start from. */
            ask_text(XO_TEXT_SEARCH, "RECHERCHER UN JEU (START : CHERCHER, B : ANNULER)", menu.search, XO_MENU_GAME_LIST);
            break;
        }
        if (grid && (pressed & XO_PAD_LEFT) && menu.at % GRID_ACROSS == 0u && tabs_count()) {
            menu.tab_focus = 1;                         /* V1.77.0: left of the first column: the tabs. */
            menu.tab_at = tab_now() < tabs_count() ? tab_now() : 0u;
        } else if (grid && total && (pressed & (XO_PAD_UP | STICK_UP))) {          /* The tile above, the one below, */
            if (menu.at >= GRID_ACROSS) menu.at -= GRID_ACROSS;
            else moved = 0;
        } else if (grid && total && (pressed & (XO_PAD_DOWN | STICK_DOWN))) {
            if (menu.at + GRID_ACROSS < total) menu.at += GRID_ACROSS;
            else if (menu.at / GRID_ACROSS < (total - 1u) / GRID_ACROSS) menu.at = total - 1u;     /* A last row cut short. */
            else moved = 0;
        } else if (grid && total && (pressed & XO_PAD_LEFT)) {                      /* the one before, the one after. */
            if (menu.at) menu.at -= 1u;
            else moved = 0;
        } else if (grid && total && (pressed & XO_PAD_RIGHT)) {
            if (menu.at + 1u < total) menu.at += 1u;
            else moved = 0;
        }
        else if (total && (pressed & (XO_PAD_UP | STICK_UP))) menu.at = (menu.at + total - 1u) % total;
        else if (total && (pressed & (XO_PAD_DOWN | STICK_DOWN))) menu.at = (menu.at + 1u) % total;
        else if (total && (pressed & XO_PAD_LEFT)) menu.at = menu.at >= per ? menu.at - per : 0;
        else if (total && (pressed & XO_PAD_RIGHT)) menu.at = menu.at + per < total ? menu.at + per : total - 1u;
        else if (total && (pressed & XO_PAD_LB)) menu.at = (page ? page - 1u : pages - 1u) * per;   /* V1.34.0: */
        else if (total && (pressed & XO_PAD_RB)) menu.at = (page + 1u < pages ? page + 1u : 0u) * per; /* a page. */
        else moved = 0;
        if (moved) {
            menu.row = real_row(menu.at);
            show(XO_MENU_GAME_LIST);
        } else if (total && (pressed & XO_PAD_A)) {
            return XO_ACTION_GAME_CARD;                 /* The caller makes the card, then shows it. */
        } else if (total && (pressed & XO_PAD_START)) {
            menu.fresh = 0;                             /* V1.32.0: a saved state is taken up. */
            return XO_ACTION_GAME_PLAY;
        } else if (total && (pressed & XO_PAD_Y)) {
            return XO_ACTION_GAME_FAVORITE;             /* V1.32.0: the caller keeps it. */
        }
        break;
    }
    case XO_MENU_ASK_TEXT: {                            /* V1.34.0: a text asked with the keyboard. */
        u32 outcome = xo_keyboard_input(keyboard_keys(pressed));
        if (outcome == XO_KEYBOARD_TYPING) break;
        u8 typed[XO_KEYBOARD_MAX + 1u];
        u32 n = outcome == XO_KEYBOARD_DONE ? xo_keyboard_text(typed, XO_KEYBOARD_MAX) : 0u;
        typed[n] = 0;
        xo_keyboard_close();
        if (menu.text_for == XO_TEXT_FILES_SEARCH) {    /* V1.39.0: back to the network drive's folder. */
            menu.text_for = XO_TEXT_NONE;
            menu.screen = XO_MENU_FILES;
            xo_files_search(outcome == XO_KEYBOARD_DONE ? (const char *)typed : 0);
            for (u32 i = 0; i <= n; ++i) typed[i] = 0;
            break;
        }
        if (outcome == XO_KEYBOARD_DONE && menu.text_for == XO_TEXT_SEARCH) search_apply((const char *)typed);
        u32 answered = outcome == XO_KEYBOARD_DONE && menu.text_for >= XO_TEXT_NAS_ADDRESS
                       && menu.text_for <= XO_TEXT_NAS_PASSWORD;
        u32 placed = outcome == XO_KEYBOARD_DONE && menu.text_for == XO_TEXT_WEATHER;      /* V1.78.0: the weather's place. */
        if (answered || placed) {                       /* V1.36.0: the caller's, taken by xo_menu_answer. */
            for (u32 i = 0; i <= n; ++i) menu.answer[i] = (char)typed[i];
            menu.answer_for = menu.text_for;
        }
        for (u32 i = 0; i <= n; ++i) typed[i] = 0;
        menu.text_for = XO_TEXT_NONE;
        show(menu.text_back);
        if (answered) return XO_ACTION_NAS_TEXT;
        if (placed) return XO_ACTION_WEATHER_PLACE;
        break;
    }
    case XO_MENU_GAME_CARD:                             /* V1.26.0. */
        if (pressed & XO_PAD_B) {
            show(XO_MENU_GAME_LIST);
        } else if (pressed & (XO_PAD_A | XO_PAD_START)) {
            menu.fresh = 0;
            return XO_ACTION_GAME_PLAY;
        } else if (menu.saved && (pressed & XO_PAD_X)) {
            menu.fresh = 1;                             /* V1.32.0: a new game, the state left as it is. */
            return XO_ACTION_GAME_PLAY;
        } else if (pressed & XO_PAD_Y) {
            return XO_ACTION_GAME_FAVORITE;
        }
        break;
    case XO_MENU_HD_KEEP:                               /* V1.12.0: the caller's page. */
        if (pressed & XO_PAD_A) return XO_ACTION_HD_KEEP;
        if (pressed & XO_PAD_B) return XO_ACTION_HD_BACK;
        break;
    case XO_MENU_RESOLUTION:                            /* V1.14.0. */
        if (pressed & (XO_PAD_UP | STICK_UP | XO_PAD_DOWN | STICK_DOWN)) {
            menu.resolution_row ^= 1u;
            show(XO_MENU_RESOLUTION);
        } else if (pressed & XO_PAD_A) {
            return XO_ACTION_RESOLUTION;                /* The caller changes it (the 1080p asked to be kept). */
        } else if (pressed & XO_PAD_B) {
            show(home());                               /* V1.28.0: Réglages › Affichage. */
        }
        break;
    case XO_MENU_ASK_INTERNET:
        if (pressed & (XO_PAD_A | XO_PAD_B)) {
            menu.screen = XO_MENU_NETWORK;                  /* The caller draws it again. */
            return (pressed & XO_PAD_B) ? XO_ACTION_NET_PAGE : XO_ACTION_NET_OPEN;
        }
        break;
    case XO_MENU_FILES: {
        u32 keys = ((pressed & (XO_PAD_UP | STICK_UP)) ? XO_KEY_UP : 0)
                 | ((pressed & (XO_PAD_DOWN | STICK_DOWN)) ? XO_KEY_DOWN : 0)
                 | ((pressed & XO_PAD_A) ? XO_KEY_OK : 0)
                 | ((pressed & XO_PAD_B) ? XO_KEY_BACK : 0)
                 | ((pressed & (XO_PAD_LEFT | XO_PAD_LB)) ? XO_KEY_PREVIOUS : 0)
                 | ((pressed & (XO_PAD_RIGHT | XO_PAD_RB)) ? XO_KEY_NEXT : 0)
                 | ((pressed & XO_PAD_Y) ? XO_KEY_MAKE : 0)
                 | ((pressed & XO_PAD_X) ? XO_KEY_FOLDERS : 0)
                 | ((pressed & XO_PAD_START) ? XO_KEY_MENU : 0)
                 | ((pressed & XO_PAD_RB) ? XO_KEY_MARK : 0)            /* V1.8.0. */
                 | ((pressed & XO_PAD_LB) ? XO_KEY_MARK_ALL : 0)
                 | ((pressed & XO_PAD_BACK) ? XO_KEY_NEW : 0);
        u32 outcome = keys ? xo_files_input(keys) : 0;
        if (outcome == 1u) show(XO_MENU_MAIN);
        if (outcome == 2u) return XO_ACTION_RUN;     /* The caller loads and runs it. */
        if (outcome == 3u) return XO_ACTION_PICTURE; /* The caller displays it. */
        if (outcome == 4u) return XO_ACTION_TRACK;   /* The caller plays it. */
        if (outcome == 5u) return XO_ACTION_SOUND_FILE;
        if (outcome == 6u) return XO_ACTION_HDD_HOME;    /* The caller writes it (M88). */
        if (outcome == 7u) return XO_ACTION_HDD_NOTE;    /* The caller writes it (M89). */
        if (outcome == 8u) return XO_ACTION_HDD_FOLDERS; /* The caller writes them (M90). */
        if (outcome == 9u) return XO_ACTION_HDD_COPY;    /* The caller copies it (M92). */
        if (outcome == 10u) return XO_ACTION_HDD_DELETE; /* The caller deletes it (M97). */
        if (outcome == 11u) return XO_ACTION_HDD_MOVE;   /* The caller moves it (M97). */
        if (outcome == 12u) return XO_ACTION_DISC_MEASURE; /* The caller measures (M98). */
        if (outcome == 13u) menu.screen = XO_MENU_RENAME;  /* The keyboard is open on the name (M109). */
        if (outcome == 14u) return XO_ACTION_HDD_RENAME;   /* The caller renames it (M109). */
        if (outcome == 15u) return XO_ACTION_HDD_DELETE_ALL;   /* The caller deletes it all (M110). */
        if (outcome == 17u) return XO_ACTION_HDD_NEW_FOLDER;   /* The caller makes it (V1.8.0). */
        if (outcome == 18u) return XO_ACTION_MEDIA;            /* V1.15.0: LECTEUR.XOA plays it. */
        if (outcome == 19u) return XO_ACTION_VIDEO;            /* V1.19.0: VIDEO.XOA plays it. */
        if (outcome == 20u)                                    /* V1.39.0: the network drive's search. */
            ask_text(XO_TEXT_FILES_SEARCH, "RECHERCHER DANS CE DOSSIER (START : CHERCHER, B : ANNULER)",
                     xo_files_search_text(), XO_MENU_FILES);
        break;
    }
    case XO_MENU_RENAME: {
        u32 outcome = xo_keyboard_input(keyboard_keys(pressed));
        if (outcome != XO_KEYBOARD_TYPING) {
            menu.screen = XO_MENU_FILES;
            xo_files_named(outcome == XO_KEYBOARD_DONE);   /* Takes the text, erases the keyboard, draws. */
        }
        break;
    }
    case XO_MENU_WIFI_LIST: {
        u32 rows = xo_wifi_listed();
        if (pressed & XO_PAD_B) {
            xo_wifi_forget();                        /* Names and details leave memory. */
            show(home());                            /* V1.28.0: Réglages › Réseau, when opened there. */
        } else if (rows && (pressed & (XO_PAD_UP | STICK_UP))) {
            menu.list_row = (menu.list_row + rows - 1u) % rows;
            xo_wifi_list_draw(menu.list_row);
        } else if (rows && (pressed & (XO_PAD_DOWN | STICK_DOWN))) {
            menu.list_row = (menu.list_row + 1u) % rows;
            xo_wifi_list_draw(menu.list_row);
        } else if (rows && (pressed & XO_PAD_A)) {
            menu.screen = XO_MENU_WIFI_PASSWORD;
            xo_keyboard_open("MOT DE PASSE DU RESEAU CHOISI", 8);
        } else if (rows && (pressed & XO_PAD_X)) {
            menu.screen = XO_MENU_WIFI_RESULT;       /* The caller draws the result. */
            return XO_ACTION_WIFI_JOIN;
        }
        break;
    }
    case XO_MENU_WIFI_PASSWORD: {
        u32 outcome = xo_keyboard_input(keyboard_keys(pressed));
        if (outcome == XO_KEYBOARD_DONE) {
            /* The caller takes the text, erases the keyboard and draws the result. */
            menu.screen = XO_MENU_WIFI_RESULT;
            return XO_ACTION_WIFI_CONNECT;
        }
        if (outcome == XO_KEYBOARD_CANCELLED) {
            xo_keyboard_close();
            menu.screen = XO_MENU_WIFI_LIST;
            xo_wifi_list_draw(menu.list_row);
        }
        break;
    }
    case XO_MENU_WIFI_RESULT:
        if (pressed & XO_PAD_B) {
            xo_wifi_forget();
            show(home());
        } else if (pressed & XO_PAD_Y) {
            return XO_ACTION_WIFI_REMEMBER;          /* The caller writes it, if there is one to keep. */
        }
        break;
    case XO_MENU_KEYBOARD: {
        u32 outcome = xo_keyboard_input(keyboard_keys(pressed));
        if (outcome != XO_KEYBOARD_TYPING) {
            u32 typed = xo_keyboard_length();
            xo_keyboard_close();                     /* The text is erased, whatever happened. */
            show(home());
            xo_console_color(XO_GREY);
            if (outcome == XO_KEYBOARD_DONE) {
                xo_console_puts("CLAVIER : ");
                xo_console_dec(typed);
                xo_console_puts(" CARACTERES SAISIS, TEXTE EFFACE\n");
            } else {
                xo_console_puts("CLAVIER : SAISIE ANNULEE, TEXTE EFFACE\n");
            }
            xo_console_color(XO_WHITE);
        }
        break;
    }
    default:
        if (pressed & XO_PAD_B) {
            show(back_screen());
        } else if ((pressed & XO_PAD_A) && menu.screen == XO_MENU_ASK_DISC) {
            /* V1.79.0: the disc's page, as Fichiers' own card opens it; an audio disc: its first row chosen as A
             * chooses it there, and the caller plays that track. */
            menu.screen = XO_MENU_FILES;
            xo_files_open_disc();
            if (menu.disc_audio && xo_files_input(XO_KEY_OK) == 4u) return XO_ACTION_TRACK;
            /* V1.82.0 (the user's "il faut aussi pouvoir jouer avec un vrai CD de PlayStation dans le lecteur"):
             * its game played; the caller says it when it cannot be. */
            if (!menu.disc_audio && xo_files_disc_game()) return XO_ACTION_DISC_GAME;
            return XO_ACTION_NONE;
        } else if ((pressed & (XO_PAD_A | XO_PAD_X)) && menu.screen == XO_MENU_ASK_RESUME) {
            /* V1.83.0: the PlayStation disc's game taken up (A) or new (X), as a game's card asks; then its page,
             * where A had left it. */
            menu.fresh = !(pressed & XO_PAD_A);
            menu.resume_answered = 1;
            menu.screen = XO_MENU_FILES;
            return XO_ACTION_DISC_GAME;
        } else if ((pressed & XO_PAD_A) && menu.screen == XO_MENU_ASK_SCAN) {
            /* The caller draws the result page; B then comes back here. */
            menu.screen = XO_MENU_WIFI_LIST;
            menu.list_row = 0;
            return XO_ACTION_WIFI_SCAN;
        } else if (pressed & XO_PAD_A) {
            u32 action = menu.screen == XO_MENU_ASK_FORGET ? XO_ACTION_WIFI_FORGET : XO_ACTION_POWER_OFF;
            /* Back to the menu first: if the action fails, it stays usable. */
            show(back_screen());
            return action;
        }
        break;
    }
    return XO_ACTION_NONE;
}

void xo_menu_set_chip(u32 wanted, u32 on) {
    menu.chip_wanted = wanted != 0;
    menu.chip_on = on != 0;
    if (menu.screen == XO_MENU_ADVANCED) show(XO_MENU_ADVANCED);
}

u32 xo_menu_chip_wanted(void) { return menu.chip_wanted; }

void xo_menu_set_devices(u32 wanted, u32 joined) {
    menu.devices_wanted = wanted != 0;
    menu.devices_joined = joined;
    if (menu.screen == XO_MENU_ADVANCED) show(XO_MENU_ADVANCED);
}

u32 xo_menu_devices_wanted(void) { return menu.devices_wanted; }

void xo_menu_hd_page(void) { menu.screen = XO_MENU_HD; }

/* V1.14.0: the screen's mode now and the one kept for the power-ons. */
void xo_menu_set_resolution(u32 now_1080, u32 kept_1080) {
    menu.resolution_now = now_1080 != 0;
    menu.resolution_kept = kept_1080 != 0;
}
u32 xo_menu_resolution_choice(void) { return menu.resolution_row; }
void xo_menu_resolution_page(void) { show(XO_MENU_RESOLUTION); }
void xo_menu_resolution_keep_page(void) { menu.screen = XO_MENU_HD_KEEP; }
