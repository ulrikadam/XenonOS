#include "menu.h"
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
    DO_PAD, DO_WORKSHOP, DO_FAULT, DO_KEY, DO_DISC, DO_HARD, DO_SOUND, DO_WIFI_TEST, DO_WIFI_SCAN, DO_KEYBOARD,
    DO_FORGET, DO_CORES, DO_OFF, DO_PROGRAMS, DO_PROGRAM, DO_NETWORK, DO_BACKDROP, DO_MOTION, DO_SYSTEM, DO_ABOUT,
    DO_INFO, DO_SOUND_ASK, DO_HARD_IMAGES, DO_HARD_MUSIC, DO_HARD_VIDEOS, DO_ACCENT, DO_REST, DO_CHIP_UI,
    DO_DISC_IRQ, DO_ADVANCED, DO_LEDS, DO_BACKUP, DO_CHIP_DRAW, DO_DEVICE_IRQ, DO_HD, DO_RESOLUTION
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
    {"MULTIMEDIA", "Multim\xe9" "dia", 5, {             /* M125: the hard disk's folders first. */
        {"IMAGES DU DISQUE DUR", "Images", XO_ICON_IMAGE, DO_HARD_IMAGES},
        {"MUSIQUE DU DISQUE DUR", "Musique", XO_ICON_MUSIC, DO_HARD_MUSIC},
        {"VIDEOS DU DISQUE DUR", "Vid\xe9os", XO_ICON_VIDEO, DO_HARD_VIDEOS},
        {"CD ET DVD", "CD et DVD", XO_ICON_DISC, DO_DISC},
        {"FICHIERS DE LA CLE USB", "Cl\xe9 USB", XO_ICON_USB, DO_KEY}}},
    {"FICHIERS", "Fichiers", 3, {
        {"FICHIERS DE LA CLE USB", "Cl\xe9 USB", XO_ICON_USB, DO_KEY},
        {"FICHIERS DU DISQUE DUR", "Disque dur", XO_ICON_HARDDISK, DO_HARD},
        {"FICHIERS DU DISQUE", "Disque", XO_ICON_DISC, DO_DISC}}},
    {"RESEAU", "R\xe9seau", 4, {
        {"ETAT DU RESEAU", "R\xe9seau", XO_ICON_NETWORK, DO_NETWORK},
        {"RESEAUX WIFI", "R\xe9seaux Wi-Fi", XO_ICON_WIFI, DO_WIFI_SCAN},
        {"ESSAI DU MODULE WIFI", "Module Wi-Fi", XO_ICON_GLOBE, DO_WIFI_TEST},
        {"OUBLIER LES RESEAUX WIFI", "Oublier", XO_ICON_FORGET, DO_FORGET}}},
    {"REGLAGES", "R\xe9glages", 9, {
        {"FOND ANIME", "Fond anim\xe9", XO_ICON_SPARKLES, DO_BACKDROP},
        {"ANIMATIONS DES PAGES", "Animations", XO_ICON_PLAY, DO_MOTION},
        {"COULEUR DE L'INTERFACE", "Couleur", XO_ICON_PALETTE, DO_ACCENT},
        {"VEILLE", "Veille", XO_ICON_MOON, DO_REST},
        {"RESOLUTION", "R\xe9solution", XO_ICON_IMAGE, DO_RESOLUTION},          /* V1.14.0. */
        {"ESSAI DE LA MANETTE", "Manette", XO_ICON_GAMEPAD, DO_PAD},
        {"ESSAI DU CLAVIER", "Clavier", XO_ICON_KEYBOARD, DO_KEYBOARD},
        {"ATELIER", "Atelier", XO_ICON_TOOL, DO_WORKSHOP},
        {"AVANCE", "Avanc\xe9", XO_ICON_CPU, DO_ADVANCED}}},           /* M129: the console itself. */
    {"SYSTEME", "Syst\xe8me", 3, {
        {"MATERIEL ET TEMPERATURES", "Mat\xe9riel", XO_ICON_CPU, DO_SYSTEM},
        {"A PROPOS", "\xc0 propos", XO_ICON_INFO, DO_ABOUT},
        {"ETEINDRE LA CONSOLE", "\xc9teindre", XO_ICON_POWER, DO_OFF}}},
};
/* The Workshop: the trials (Réglages, Atelier). */
static const struct entry workshop[] = {
    {"INFORMATIONS ET ESSAIS", "Informations et essais", XO_ICON_INFO, DO_INFO},
    {"ESSAI DES COEURS", "Essai des coeurs", XO_ICON_CPU, DO_CORES},
    {"ESSAI DE L'ECRAN D'ERREUR", "Essai de l'\xe9" "cran d'erreur", XO_ICON_ALERT, DO_FAULT},
    {"ESSAI DU SON", "Essai du son", XO_ICON_VOLUME, DO_SOUND},     /* M125: from Multimédia. */
    {"SON SANS XELL (ESSAI)", "Son sans XeLL (essai)", XO_ICON_VOLUME, DO_SOUND_ASK},
    {"ESSAI DU MODULE WIFI", "Essai du module Wi-Fi", XO_ICON_WIFI, DO_WIFI_TEST},
    {"LA PUCE POUR L'INTERFACE (ESSAI)", "La puce pour l'interface (essai)", XO_ICON_DESKTOP, DO_CHIP_UI},  /* M127. */
    {"LE LECTEUR PAR INTERRUPTION (ESSAI)", "Le lecteur par interruption (essai)", XO_ICON_DISC, DO_DISC_IRQ},  /* M128. */
    {"LE 1080 (ESSAIS, L'ECRAN NE CHANGE PAS)", "Le 1080 (essais, l'\xe9" "cran ne change pas)", XO_ICON_DESKTOP, DO_HD},  /* V1.10.0. */
};
#define WORKSHOP_COUNT (sizeof(workshop) / sizeof(workshop[0]))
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
    u32 section, workshop_row, advanced_row, led_row;
    u32 resolution_row, resolution_now, resolution_kept;   /* V1.14.0: 0 720p, 1 1080p. */
    u32 chip_wanted, chip_on;                   /* V1.8.0: the interface drawn by the chip. */
    u32 devices_wanted, devices_joined;         /* V1.9.0: the devices served by interrupt. */
    u32 programs, program;                      /* Found at the key's root; the one chosen. */
    char program_name[XO_MENU_PROGRAMS_MOST][XO_MENU_PROGRAM_NAME];
    char program_label[XO_MENU_PROGRAMS_MOST][XO_MENU_PROGRAM_NAME];
    char program_text[XO_MENU_PROGRAMS_MOST][XO_MENU_PROGRAM_NAME + 8u];
    u32 backdrop, motion, accent, rest;
    u32 from_workshop;                          /* Its questions come back to it. */
    u32 key_absent;                             /* The caller's word: the key's cards greyed. */
} menu = {.motion = 1};

static u32 entry_count(u32 s) {
    if (s >= XO_MENU_SECTIONS) return 0;
    return sections[s].count + (s == XO_MENU_SECTION_PROGRAMS ? menu.programs : 0u);
}

/* The entry, or 0. In the programs' section the programs come first. */
static const struct entry *entry_of(u32 s, u32 i, struct entry *spare) {
    if (i >= entry_count(s)) return 0;
    if (s == XO_MENU_SECTION_PROGRAMS && i < menu.programs) {
        spare->text = menu.program_text[i];
        spare->label = menu.program_label[i];
        spare->icon = XO_ICON_PLAY;
        spare->what = DO_PROGRAM;
        return spare;
    }
    if (s == XO_MENU_SECTION_PROGRAMS) i -= menu.programs;
    return &sections[s].entry[i];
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

static void hex4(u32 value) {
    for (u32 shift = 16; shift;) {
        shift -= 4;
        xo_console_putc("0123456789ABCDEF"[(value >> shift) & 15u]);
    }
}

/* One line per identified USB device, with what the kernel makes of it. */
static void usb_inventory(void) {
    u32 listed = 0;
    xo_console_color(XO_TITLE);
    xo_console_puts("\nAPPAREILS USB\n");
    for (u32 c = 0; c < xo_usb_controllers(); ++c) {
        for (u32 p = 0; p < xo_usb_ports(c); ++p) {
            struct xo_usb_identity d;
            if (!xo_usb_identity(c, p, &d)) continue;
            listed++;
            xo_console_color(XO_WHITE);
            xo_console_puts("USB");
            xo_console_dec(c);
            xo_console_puts(" PORT ");
            xo_console_dec(p + 1u);
            xo_console_puts(" : ");
            hex4(d.vendor);
            xo_console_putc(':');
            hex4(d.product);
            xo_console_color(XO_GREY);
            /* 045E:0765 is the identifier published for the Slim's internal
             * Wi-Fi module; the kernel has no driver for it. */
            xo_console_puts(d.kind == XO_USB_KEY ? "  CLE USB"
                            : d.kind == XO_USB_PAD ? "  MANETTE FILAIRE"
                            : d.kind == XO_USB_PAD_RECEIVER ? "  RECEPTEUR DES MANETTES"
                            : d.kind == XO_USB_KEYBOARD ? "  CLAVIER"
                            : (d.vendor == 0x045eu && d.product == 0x0765u) ? "  MODULE WIFI (NON GERE)"
                            : "  NON GERE");
            xo_console_putc('\n');
        }
    }
    if (!listed) {
        xo_console_color(XO_GREY);
        xo_console_puts("AUCUN APPAREIL IDENTIFIE\n");
    }
    xo_console_color(XO_WHITE);
}

static void show(u32 screen) {
    menu.screen = screen;
    switch (screen) {
    case XO_MENU_MAIN: {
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
        u32 count = entry_count(menu.section), sound = 0;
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
                if (i == menu.selection && e->what == DO_SOUND) sound = 1;
            }
            xo_console_putc('\n');
        }
        (void)count;
        hint(sound ? "LB RB : SECTIONS   A : OUVRIR   X : SON SANS XELL (ESSAI)"
                   : "LB RB : SECTIONS   CROIX : CHOISIR   A : OUVRIR");
        break;
    }
    case XO_MENU_WORKSHOP:
        title("ATELIER");
        xo_console_puts("LES ESSAIS DES JALONS PASSES, POUR LES REFAIRE.\n\n");
        for (u32 i = 0; i < WORKSHOP_COUNT; ++i) {
            xo_console_color(i == menu.workshop_row ? XO_TITLE : XO_WHITE);
            xo_console_puts(i == menu.workshop_row ? "> " : "  ");
            xo_console_puts(workshop[i].text);
            xo_console_putc('\n');
        }
        hint("CROIX : CHOISIR   A : OUVRIR   B : RETOUR");
        xo_view_begin(XO_VIEW_LIST, XO_ICON_TOOL, "Atelier");       /* M125: the page's description. */
        xo_view_place("Les essais des jalons pass\xe9s, pour les refaire.");
        for (u32 i = 0; i < WORKSHOP_COUNT; ++i)
            xo_view_row(workshop[i].icon, workshop[i].label, "", i == menu.workshop_row ? XO_VIEW_CHOSEN : 0u);
        xo_view_key(XO_BUTTON_CROSS, "Choisir");
        xo_view_key(XO_BUTTON_A, "Ouvrir");
        xo_view_key(XO_BUTTON_B, "Retour");
        break;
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
    case XO_MENU_ASK_SOUND:
        title("PREPARER LE SON SANS XELL ?");
        xo_console_puts("XENONOS VA ALLUMER LUI-MEME LE SON DE L'HDMI, COMME LE CODE\n");
        xo_console_puts("DE LIBXENON QUE XELL UTILISE : ONZE REGLAGES DE LA PUCE HDMI\n");
        xo_console_puts("(SI L'ECRAN EST EN HDMI), PUIS LE MESSAGE 8D AU CONTROLEUR.\n\n");
        xo_console_puts("ENSUITE LES QUATRE NOTES D'ESSAI. RIEN N'EST ECRIT DANS LA\n");
        xo_console_puts("CONSOLE. SI LE SON DISPARAIT : ETEINS LA CONSOLE.\n");
        hint("A : PREPARER     B : ANNULER");
        break;
    case XO_MENU_PAD:
        title("ESSAI DE LA MANETTE");
        menu.shown_buttons = 0;
        hint("BACK ET START ENSEMBLE : RETOUR AU MENU");
        break;
    case XO_MENU_INFO:
        xo_console_home();
        xo_screen_boot(menu.info.selftest_error, &menu.info.video, menu.info.msr, menu.info.pir);
        usb_inventory();
        hint("X : MATERIEL   Y : REPOS DES FILS   B : ATELIER");
        break;
    case XO_MENU_ASK_CHIP_UI:                           /* M127 (V1.2.0). */
        title("ESSAYER LA PUCE POUR L'INTERFACE ?");
        xo_console_puts("LA PUCE GRAPHIQUE EST MISE EN ROUTE COMME POUR LA 3D\n");
        xo_console_puts("(ETAPES 1 A 3, SI CE N'EST PAS DEJA FAIT). ELLE DESSINE\n");
        xo_console_puts("LE FOND DE L'INTERFACE DANS L'IMAGE CACHEE, PUIS UN CARRE\n");
        xo_console_puts("TRANSPARENT PAR-DESSUS. LE RESULTAT RESTE TROIS SECONDES\n");
        xo_console_puts("A L'ECRAN ; LE JOURNAL DIT CE QUE LA PUCE A FAIT.\n\n");
        xo_console_puts("RIEN N'EST ECRIT DANS LA CONSOLE. SI L'ECRAN SE FIGE :\n");
        xo_console_puts("ETEINS-LA AVEC SON BOUTON.\n");
        hint("A : ESSAYER     B : ANNULER");
        xo_view_begin(XO_VIEW_DIALOG, XO_ICON_DESKTOP, "Essayer la puce pour l'interface ?");
        xo_view_line("La puce graphique est mise en route comme pour la 3D (\xe9tapes 1 \xe0 3, si ce n'est pas "
                     "d\xe9j\xe0 fait). Elle dessine le fond de l'interface, puis un carr\xe9 transparent "
                     "par-dessus.", XO_TONE_NORMAL);
        xo_view_line("Le r\xe9sultat reste trois secondes \xe0 l'\xe9" "cran ; le journal dit ce que la puce a fait.",
                     XO_TONE_NORMAL);
        xo_view_line("Rien n'est \xe9" "crit dans la console. Si l'\xe9" "cran se fige : \xe9teins-la avec son bouton.",
                     XO_TONE_ALERT);
        xo_view_key(XO_BUTTON_A, "Essayer");
        xo_view_key(XO_BUTTON_B, "Annuler");
        break;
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
    case XO_MENU_ASK_HD:                                /* V1.12.0. */
        title("ESSAYER LE 1080P ?");
        xo_console_puts("L'ECRAN PASSE EN 1920X1080, REGLE COMME LE TABLEAU DE BORD\n");
        xo_console_puts("DE CETTE CONSOLE (LE RELEVE DU DEMARRAGE) ; L'IMAGE RESTE\n");
        xo_console_puts("LA MEME, AGRANDIE PAR LA PUCE. L'ECRAN S'ETEINT UN INSTANT.\n\n");
        xo_console_puts("SANS APPUI SUR A DANS LES 15 SECONDES QUI SUIVENT, LE 720P\n");
        xo_console_puts("REVIENT TOUT SEUL, MEME SI L'ECRAN RESTE NOIR.\n");
        hint("A : ESSAYER     B : ANNULER");
        xo_view_begin(XO_VIEW_DIALOG, XO_ICON_DESKTOP, "Essayer le 1080p ?");
        xo_view_line("L'\xe9" "cran passe en 1920x1080, r\xe9gl\xe9 comme le tableau de bord de cette console "
                     "(le relev\xe9 du d\xe9marrage) ; l'image reste la m\xeame, agrandie par la puce.", XO_TONE_NORMAL);
        xo_view_line("Sans appui sur A dans les 15 secondes qui suivent, le 720p revient tout seul, m\xeame si "
                     "l'\xe9" "cran reste noir.", XO_TONE_ALERT);
        xo_view_key(XO_BUTTON_A, "Essayer");
        xo_view_key(XO_BUTTON_B, "Annuler");
        break;
    case XO_MENU_ASK_DISC_IRQ:                          /* M128 (V1.3.0). */
        title("ESSAYER LE LECTEUR PAR INTERRUPTION ?");
        xo_console_puts("LE LECTEUR DE DISQUE PREVIENT LUI-MEME LE PROCESSEUR LE\n");
        xo_console_puts("TEMPS DE 9 COMMANDES : UNE IDENTIFICATION, PUIS 8 LECTURES\n");
        xo_console_puts("(UN DISQUE DANS LE LECTEUR SI POSSIBLE). L'ECRAN PEUT\n");
        xo_console_puts("S'ARRETER QUELQUES SECONDES, PUIS TOUT EST REMIS COMME\n");
        xo_console_puts("AVANT ; LE JOURNAL DIT CE QUI EST VENU.\n\n");
        xo_console_puts("RIEN N'EST ECRIT SUR LE DISQUE. SI L'ECRAN RESTE FIGE :\n");
        xo_console_puts("ETEINS LA CONSOLE AVEC SON BOUTON.\n");
        hint("A : ESSAYER     B : ANNULER");
        xo_view_begin(XO_VIEW_DIALOG, XO_ICON_DISC, "Essayer le lecteur par interruption ?");
        xo_view_line("Le lecteur de disque pr\xe9vient lui-m\xeame le processeur le temps de 9 commandes : une "
                     "identification, puis 8 lectures (un disque dans le lecteur si possible).", XO_TONE_NORMAL);
        xo_view_line("L'\xe9" "cran peut s'arr\xeater quelques secondes, puis tout est remis comme avant ; le "
                     "journal dit ce qui est venu.", XO_TONE_NORMAL);
        xo_view_line("Rien n'est \xe9" "crit sur le disque. Si l'\xe9" "cran reste fig\xe9 : \xe9teins la console "
                     "avec son bouton.", XO_TONE_ALERT);
        xo_view_key(XO_BUTTON_A, "Essayer");
        xo_view_key(XO_BUTTON_B, "Annuler");
        break;
    case XO_MENU_ASK_FAULT:
        title("ESSAI DE L'ECRAN D'ERREUR");
        xo_console_puts("LE NOYAU VA EXECUTER UNE INSTRUCTION INVALIDE.\n");
        xo_console_puts("UN ECRAN ROUGE DOIT APPARAITRE ; IL FAUDRA ENSUITE\n");
        xo_console_puts("ETEINDRE LA CONSOLE AVEC SON BOUTON.\n");
        hint("A : CONTINUER     B : ANNULER");
        break;
    case XO_MENU_FILES:
        xo_files_open();
        break;
    case XO_MENU_ASK_WIFI:
        title("ESSAI DU MODULE WIFI");
        xo_console_puts("LE NOYAU VA DEMANDER SON ETAT AU MODULE WIFI INTERNE, PUIS\n");
        xo_console_puts("LANCER SON MICROLOGICIEL S'IL NE TOURNE PAS ENCORE.\n");
        xo_console_puts("RIEN N'EST ECRIT DANS LE MODULE : ETEINDRE LA CONSOLE LE\n");
        xo_console_puts("REMET DANS SON ETAT D'ORIGINE.\n");
        xo_console_puts("L'ECRAN PEUT RESTER FIGE UNE VINGTAINE DE SECONDES.\n");
        hint("A : CONTINUER     B : ANNULER");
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
    return !menu.key_absent || (e->what != DO_KEY && e->what != DO_PROGRAM);
}

void xo_menu_set_key(u32 present) { menu.key_absent = present ? 0u : 1u; }

const char *xo_menu_entry_detail(u32 section, u32 entry) {
    struct entry spare;
    const struct entry *e = entry_of(section, entry, &spare);
    if (!e) return 0;
    if (e->what == DO_BACKDROP) return backdrop_label[menu.backdrop];
    if (e->what == DO_MOTION) return menu.motion ? "Oui" : "Non";
    if (e->what == DO_ACCENT) return accent_label[menu.accent];
    if (e->what == DO_REST) return rest_label[menu.rest];
    if (e->what == DO_RESOLUTION) return menu.resolution_now ? "1080p" : "720p";
    if (!xo_menu_entry_ready(section, entry)) return "Pas de cl\xe9";
    return 0;
}

u32 xo_menu_entry_icon(u32 section, u32 entry) {
    struct entry spare;
    const struct entry *e = entry_of(section, entry, &spare);
    return e ? e->icon : XO_ICON_INFO;
}

/* "COMETE.XOA" -> label "Comete", text "LANCER COMETE". */
void xo_menu_set_programs(const char *names, u32 count) {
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
        || menu.screen == XO_MENU_ASK_BACKUP || menu.screen == XO_MENU_BACKUP;     /* M130: never read from the PC. */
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
static u32 back_screen(void) { return menu.from_workshop ? XO_MENU_WORKSHOP : XO_MENU_MAIN; }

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
        menu.screen = XO_MENU_FILES;                    /* M125: B leaves from that folder. */
        xo_files_open_hard_folder(e->what == DO_HARD_IMAGES ? "IMAGES" : e->what == DO_HARD_MUSIC ? "MUSIQUE" : "VIDEOS");
        return XO_ACTION_NONE;
    case DO_SOUND:
        return XO_ACTION_SOUND;                         /* Stays on the menu. */
    case DO_CORES:
        menu.screen = XO_MENU_CORES;                    /* The caller draws the page. */
        return XO_ACTION_CORES;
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
    case DO_BACKDROP:
        menu.backdrop = (menu.backdrop + 1u) % XO_BACKDROP_STYLES;
        show(XO_MENU_MAIN);
        return XO_ACTION_SETTINGS;                      /* The caller keeps it. */
    case DO_MOTION:
        menu.motion = !menu.motion;
        show(XO_MENU_MAIN);
        return XO_ACTION_SETTINGS;
    case DO_ACCENT:
        menu.accent = (menu.accent + 1u) % XO_MENU_ACCENTS;
        show(XO_MENU_MAIN);
        return XO_ACTION_SETTINGS;
    case DO_REST:
        menu.rest = (menu.rest + 1u) % XO_MENU_RESTS;
        show(XO_MENU_MAIN);
        return XO_ACTION_SETTINGS;
    case DO_WORKSHOP:
        menu.workshop_row = 0;
        show(XO_MENU_WORKSHOP);
        return XO_ACTION_NONE;
    case DO_SOUND_ASK:
        show(XO_MENU_ASK_SOUND);
        return XO_ACTION_NONE;
    case DO_CHIP_UI:
        show(XO_MENU_ASK_CHIP_UI);                      /* M127: the question first. */
        return XO_ACTION_NONE;
    case DO_DISC_IRQ:
        show(XO_MENU_ASK_DISC_IRQ);                     /* M128: the question first. */
        return XO_ACTION_NONE;
    case DO_HD:
        menu.screen = XO_MENU_HD;                       /* V1.10.0: the caller's page; nothing to ask, nothing changes. */
        return XO_ACTION_HD_TRIAL;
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
    default:
        show(e->what == DO_PAD ? XO_MENU_PAD : e->what == DO_INFO ? XO_MENU_INFO
             : e->what == DO_FAULT ? XO_MENU_ASK_FAULT
             : e->what == DO_KEY ? XO_MENU_FILES
             : e->what == DO_WIFI_TEST ? XO_MENU_ASK_WIFI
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

u32 xo_menu_input(const struct xo_pad_state *pad) {
    if (!pad || !pad->connected) {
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
    menu.previous = now;

    switch (menu.screen) {
    case XO_MENU_MAIN: {
        u32 count = entry_count(menu.section);
        if (pressed & (XO_PAD_LB | XO_PAD_RB)) {
            menu.section = (menu.section + ((pressed & XO_PAD_RB) ? 1u : XO_MENU_SECTIONS - 1u)) % XO_MENU_SECTIONS;
            menu.selection = 0;
            show(XO_MENU_MAIN);
            if (menu.section == XO_MENU_SECTION_PROGRAMS) return XO_ACTION_PROGRAMS;   /* The caller looks at the key. */
        } else if (pressed & (XO_PAD_UP | STICK_UP | XO_PAD_LEFT)) {
            menu.selection = count ? (menu.selection + count - 1u) % count : 0;
            show(XO_MENU_MAIN);
        } else if (pressed & (XO_PAD_DOWN | STICK_DOWN | XO_PAD_RIGHT)) {
            menu.selection = count ? (menu.selection + 1u) % count : 0;
            show(XO_MENU_MAIN);
        } else if (pressed & (XO_PAD_A | XO_PAD_X)) {
            struct entry spare;
            const struct entry *e = entry_of(menu.section, menu.selection, &spare);
            if (!e) break;
            menu.from_workshop = 0;
            if (pressed & XO_PAD_X) {
                if (e->what == DO_SOUND) show(XO_MENU_ASK_SOUND);          /* M116: the question first. */
                break;
            }
            return open_entry(e);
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
    case XO_MENU_WORKSHOP:
        if (pressed & (XO_PAD_UP | STICK_UP)) {
            menu.workshop_row = (menu.workshop_row + WORKSHOP_COUNT - 1u) % WORKSHOP_COUNT;
            show(XO_MENU_WORKSHOP);
        } else if (pressed & (XO_PAD_DOWN | STICK_DOWN)) {
            menu.workshop_row = (menu.workshop_row + 1u) % WORKSHOP_COUNT;
            show(XO_MENU_WORKSHOP);
        } else if (pressed & XO_PAD_A) {
            menu.from_workshop = 1;
            return open_entry(&workshop[menu.workshop_row]);
        } else if (pressed & XO_PAD_B) {
            show(XO_MENU_MAIN);
        }
        break;
    case XO_MENU_ABOUT:
    case XO_MENU_SYSTEM:
        if (pressed & XO_PAD_B) show(XO_MENU_MAIN);
        if ((pressed & XO_PAD_X) && menu.screen == XO_MENU_SYSTEM) return XO_ACTION_SYSTEM_PAGE;   /* Read again. */
        break;
    case XO_MENU_PAD:
        if ((now & (XO_PAD_BACK | XO_PAD_START)) == (XO_PAD_BACK | XO_PAD_START)) {
            show(XO_MENU_MAIN);
        } else if ((now & 0xffffu) != menu.shown_buttons) {
            menu.shown_buttons = now & 0xffffu;
            xo_screen_pad_buttons(menu.shown_buttons);
        }
        break;
    case XO_MENU_INFO:
        if (pressed & XO_PAD_Y) return XO_ACTION_REST;      /* The caller switches and says so. */
        if (pressed & XO_PAD_X) {
            menu.screen = XO_MENU_HARDWARE;                 /* The caller draws the page. */
            return XO_ACTION_HARDWARE;
        }
        if (pressed & XO_PAD_B) show(XO_MENU_WORKSHOP);     /* M124: the Workshop's page. */
        break;
    case XO_MENU_HARDWARE:
        if (pressed & XO_PAD_X) {
            menu.screen = XO_MENU_MEMORY;                   /* The caller draws that page. */
            return XO_ACTION_MEMORY;
        }
        if (pressed & XO_PAD_START) return XO_ACTION_USB_FAST;  /* The key at high speed: the caller's page. */
        if (pressed & XO_PAD_BACK) {
            menu.screen = XO_MENU_POWER;                    /* The controller's page, drawn by the caller. */
            return XO_ACTION_POWER_PAGE;
        }
        if (pressed & XO_PAD_LB) {
            menu.screen = XO_MENU_GPU;                      /* The graphics chip's page, drawn by the caller. */
            return XO_ACTION_GPU_PAGE;
        }
        if (pressed & XO_PAD_Y) {
            menu.screen = XO_MENU_PROCESSOR;                /* The caller draws that page too. */
            return XO_ACTION_IRQ_TEST;
        }
        if (pressed & XO_PAD_RB) {
            menu.screen = XO_MENU_NETWORK;                  /* The network's page, drawn by the caller (M101). */
            return XO_ACTION_NET_PAGE;
        }
        if (pressed & XO_PAD_A) return XO_ACTION_ATA_ASK;       /* M114: the question first, drawn by the caller. */
        if (pressed & XO_PAD_B) show(XO_MENU_INFO);
        break;
    case XO_MENU_NETWORK:
        if (pressed & XO_PAD_X) return XO_ACTION_NET_PAGE;      /* Read again. */
        if (pressed & XO_PAD_Y) return XO_ACTION_NET_RENEW;     /* Addresses asked again (M101). */
        if (pressed & XO_PAD_START) return XO_ACTION_NET_SWITCH;    /* M103: closes, or asks first. */
        if (pressed & XO_PAD_A) return XO_ACTION_NET_LOOKUP;    /* M103: the name looked up, if open. */
        if (pressed & XO_PAD_BACK) return XO_ACTION_NET_REMOTE; /* M108: the PC's commands opened or closed. */
        if ((pressed & XO_PAD_B) && !menu.from_workshop) {
            show(XO_MENU_MAIN);                         /* M125: opened by its card, back to it. */
        } else if (pressed & XO_PAD_B) {
            menu.screen = XO_MENU_HARDWARE;
            return XO_ACTION_HARDWARE;
        }
        break;
    case XO_MENU_ASK_CHIP_UI:
        if (pressed & XO_PAD_B) show(back_screen());
        if (pressed & XO_PAD_A) {
            show(back_screen());
            return XO_ACTION_CHIP_UI;                   /* The caller does it, then says what came back. */
        }
        break;
    case XO_MENU_HD:                                    /* V1.10.0. */
        if (pressed & XO_PAD_X) return XO_ACTION_HD_TRIAL;     /* Again. */
        if (pressed & XO_PAD_A) show(XO_MENU_ASK_HD);           /* V1.12.0: the 1080p's trial, asked first. */
        if (pressed & XO_PAD_B) show(back_screen());
        break;
    case XO_MENU_ASK_HD:                                /* V1.12.0. */
        if (pressed & XO_PAD_B) {
            menu.screen = XO_MENU_HD;
            return XO_ACTION_HD_TRIAL;                  /* The page again. */
        }
        if (pressed & XO_PAD_A) {
            menu.screen = XO_MENU_HD_KEEP;
            return XO_ACTION_HD_SET;                    /* The caller does it, then asks to keep it. */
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
            show(XO_MENU_MAIN);
        }
        break;
    case XO_MENU_ASK_DISC_IRQ:
        if (pressed & XO_PAD_B) show(back_screen());
        if (pressed & XO_PAD_A) {
            show(back_screen());
            return XO_ACTION_DISC_IRQ;                  /* The caller does it, then says what came. */
        }
        break;
    case XO_MENU_ASK_SOUND:
        if (pressed & XO_PAD_B) show(back_screen());
        if (pressed & XO_PAD_A) {
            show(back_screen());
            return XO_ACTION_SOUND_TRIAL;           /* The caller does it, then plays the notes. */
        }
        break;
    case XO_MENU_ASK_ATA:
        if (pressed & (XO_PAD_A | XO_PAD_B)) {
            menu.screen = XO_MENU_HARDWARE;                 /* The caller draws the page again. */
            return (pressed & XO_PAD_B) ? XO_ACTION_HARDWARE : XO_ACTION_ATA_TRIAL;
        }
        break;
    case XO_MENU_ASK_VIDEO:
        if (pressed & (XO_PAD_A | XO_PAD_B)) {
            menu.screen = XO_MENU_GPU;                      /* The caller draws the page again. */
            return (pressed & XO_PAD_B) ? XO_ACTION_GPU_PAGE : XO_ACTION_VIDEO_TRIAL;
        }
        break;
    case XO_MENU_ASK_INTERNET:
        if (pressed & (XO_PAD_A | XO_PAD_B)) {
            menu.screen = XO_MENU_NETWORK;                  /* The caller draws it again. */
            return (pressed & XO_PAD_B) ? XO_ACTION_NET_PAGE : XO_ACTION_NET_OPEN;
        }
        break;
    case XO_MENU_PROCESSOR:
        if (pressed & XO_PAD_X) return XO_ACTION_IRQ_TEST;  /* Measures again. */
        if (pressed & XO_PAD_LB) return XO_ACTION_SIGNAL;   /* Thread 0 sends itself a signal (row 1, M71). */
        if (pressed & XO_PAD_RB) {
            menu.screen = XO_MENU_BRIDGE;                   /* The bridge's lines, read only (row 1, M74). */
            return XO_ACTION_BRIDGE;
        }
        if (pressed & XO_PAD_Y) return XO_ACTION_SLEEP;     /* Sleep of the idle threads, on or off. */
        if (pressed & XO_PAD_START) {
            menu.screen = XO_MENU_VM;                       /* Memory protection, step by step: the caller's page. */
            return XO_ACTION_VM_PAGE;
        }
        if (pressed & XO_PAD_BACK) {
            menu.screen = XO_MENU_COPIES;                   /* Copies eight bytes at a time: the caller's page. */
            return XO_ACTION_COPIES_PAGE;
        }
        if (pressed & XO_PAD_B) {
            menu.screen = XO_MENU_HARDWARE;
            return XO_ACTION_HARDWARE;
        }
        break;
    case XO_MENU_BRIDGE:
        if (pressed & XO_PAD_X) return XO_ACTION_BRIDGE;        /* Read again. */
        if (pressed & XO_PAD_A) return XO_ACTION_CLOCK;         /* The clock served a second (row 1, M75). */
        if (pressed & XO_PAD_Y) return XO_ACTION_BRIDGE_ORIENT; /* One line to thread 0, then back (M80). */
        if (pressed & XO_PAD_LB) return XO_ACTION_HDD_LOOK;     /* The hard disk looked at, read only (M81). */
        if (pressed & XO_PAD_RB) return XO_ACTION_HDD_IRQ;      /* The hard disk served nine commands (M82). */
        if (pressed & XO_PAD_B) {
            menu.screen = XO_MENU_PROCESSOR;
            return XO_ACTION_IRQ_TEST;
        }
        break;
    case XO_MENU_COPIES:
        if (pressed & XO_PAD_X) return XO_ACTION_COPIES_TRIAL;  /* Checks, then measures. */
        if (pressed & XO_PAD_Y) return XO_ACTION_COPIES_SWITCH; /* The old way, or the new one again. */
        if (pressed & XO_PAD_B) {
            menu.screen = XO_MENU_PROCESSOR;
            return XO_ACTION_IRQ_TEST;
        }
        break;
    case XO_MENU_VM:
        if (pressed & XO_PAD_X) return XO_ACTION_VM_STEP;       /* The trial. */
        if (pressed & XO_PAD_B) {
            menu.screen = XO_MENU_PROCESSOR;
            return XO_ACTION_IRQ_TEST;
        }
        break;
    case XO_MENU_GPU:
        if (pressed & XO_PAD_X) return XO_ACTION_GPU_PAGE;      /* Measures again. */
        if (pressed & XO_PAD_Y) return XO_ACTION_GPU_SYNC;      /* Waiting for the blank, on or off. */
        if (pressed & XO_PAD_START) return XO_ACTION_GPU_FLIP;  /* The trial of another image: the caller's. */
        if (pressed & XO_PAD_A) return XO_ACTION_VIDEO_ASK;     /* M111: the question first, drawn by the caller. */
        if (pressed & XO_PAD_BACK) {
            menu.screen = XO_MENU_GPU3D;                    /* The 3D steps, drawn by the caller. */
            return XO_ACTION_GPU3D_PAGE;
        }
        if (pressed & XO_PAD_B) {
            menu.screen = XO_MENU_HARDWARE;
            return XO_ACTION_HARDWARE;
        }
        break;
    case XO_MENU_GPU3D:
        if (pressed & XO_PAD_X) return XO_ACTION_GPU3D_STEP;    /* The step, or one more round trip. */
        if (pressed & XO_PAD_B) {
            menu.screen = XO_MENU_GPU;
            return XO_ACTION_GPU_PAGE;
        }
        break;
    case XO_MENU_POWER:
        if (pressed & XO_PAD_X) return XO_ACTION_POWER_PAGE;    /* Read again. */
        if (pressed & XO_PAD_A) return XO_ACTION_SMC;           /* Served ten seconds by interrupt (row 1, M76). */
        if (pressed & XO_PAD_Y) return XO_ACTION_SMC_SERVE;     /* Served by interrupt, on or off (row 1, M78). */
        if (pressed & XO_PAD_LB) return XO_ACTION_HDD_SERVE;    /* The hard disk joined to it, on or off (M84). */
        if (pressed & XO_PAD_B) {
            menu.screen = XO_MENU_HARDWARE;
            return XO_ACTION_HARDWARE;
        }
        break;
    case XO_MENU_MEMORY:
        if (pressed & XO_PAD_X) return XO_ACTION_RAM_TEST;      /* Its result takes the page; B leaves it. */
        if (pressed & XO_PAD_Y) return XO_ACTION_HEAP_TRIAL;    /* The page again, with the trial's result. */
        if (pressed & XO_PAD_B) {
            menu.screen = XO_MENU_HARDWARE;
            return XO_ACTION_HARDWARE;
        }
        break;
    case XO_MENU_CORES:
        if (pressed & XO_PAD_B) show(back_screen());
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
            show(XO_MENU_MAIN);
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
            show(XO_MENU_MAIN);
        } else if (pressed & XO_PAD_Y) {
            return XO_ACTION_WIFI_REMEMBER;          /* The caller writes it, if there is one to keep. */
        }
        break;
    case XO_MENU_KEYBOARD: {
        u32 outcome = xo_keyboard_input(keyboard_keys(pressed));
        if (outcome != XO_KEYBOARD_TYPING) {
            u32 typed = xo_keyboard_length();
            xo_keyboard_close();                     /* The text is erased, whatever happened. */
            show(XO_MENU_MAIN);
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
        } else if ((pressed & XO_PAD_A) && menu.screen == XO_MENU_ASK_SCAN) {
            /* The caller draws the result page; B then comes back here. */
            menu.screen = XO_MENU_WIFI_LIST;
            menu.list_row = 0;
            return XO_ACTION_WIFI_SCAN;
        } else if (pressed & XO_PAD_A) {
            u32 action = menu.screen == XO_MENU_ASK_FAULT ? XO_ACTION_FAULT
                       : menu.screen == XO_MENU_ASK_WIFI ? XO_ACTION_WIFI
                       : menu.screen == XO_MENU_ASK_FORGET ? XO_ACTION_WIFI_FORGET : XO_ACTION_POWER_OFF;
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
