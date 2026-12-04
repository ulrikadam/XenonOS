#include "menu.h"
#include "files.h"
#include "usb.h"
#include "keyboard.h"
#include "wifi.h"
#include "launcher.h"

/* Stick pushed past half its travel counts as the cross, in these extra bits. */
#define STICK_UP 0x10000u
#define STICK_DOWN 0x20000u

static const char *const items[] = {
    "ESSAI DE LA MANETTE", "INFORMATIONS", "ESSAI DE L'ECRAN D'ERREUR",
    "FICHIERS DE LA CLE USB", "FICHIERS DU DISQUE", "FICHIERS DU DISQUE DUR", "ESSAI DU SON", "ESSAI DU MODULE WIFI", "RESEAUX WIFI",
    "ESSAI DU CLAVIER", "OUBLIER LES RESEAUX WIFI", "ESSAI DES COEURS",
    "ETEINDRE LA CONSOLE"
};
#define ITEM_COUNT (sizeof(items) / sizeof(items[0]))
_Static_assert(ITEM_COUNT == XO_MENU_ITEMS, "menu.h and the launcher count the entries");

static struct {
    struct xo_menu_info info;
    u32 screen, selection, previous, shown_buttons, list_row;
} menu;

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
    case XO_MENU_MAIN:
        title("XENONOS M97");
        for (u32 i = 0; i < ITEM_COUNT; ++i) {
            xo_console_color(i == menu.selection ? XO_TITLE : XO_WHITE);
            xo_console_puts(i == menu.selection ? "> " : "  ");
            xo_console_puts(items[i]);
            xo_console_putc('\n');
        }
        hint("CROIX OU STICK GAUCHE : CHOISIR     A : VALIDER");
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
        hint("X : MATERIEL   Y : REPOS DES FILS   B : RETOUR AU MENU");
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
    show(XO_MENU_MAIN);
}

u32 xo_menu_screen(void) { return menu.screen; }
void xo_menu_files(void) { menu.screen = XO_MENU_FILES; }
u32 xo_menu_selection(void) { return menu.selection; }
u32 xo_menu_private(void) {
    return menu.screen == XO_MENU_KEYBOARD || menu.screen == XO_MENU_WIFI_LIST
        || menu.screen == XO_MENU_WIFI_RESULT || menu.screen == XO_MENU_WIFI_PASSWORD;
}
u32 xo_menu_list_row(void) { return menu.list_row; }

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
         | ((pressed & XO_PAD_B) ? XO_KB_CANCEL : 0);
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
    case XO_MENU_MAIN:
        if (pressed & (XO_PAD_UP | STICK_UP)) {
            menu.selection = (menu.selection + ITEM_COUNT - 1u) % ITEM_COUNT;
            show(XO_MENU_MAIN);
        } else if (pressed & (XO_PAD_DOWN | STICK_DOWN)) {
            menu.selection = (menu.selection + 1u) % ITEM_COUNT;
            show(XO_MENU_MAIN);
        } else if (pressed & (XO_PAD_LEFT | XO_PAD_RIGHT)) {
            /* A column of the graphical menu: three entries at once. */
            u32 jump = (pressed & XO_PAD_RIGHT) ? XO_LAUNCHER_ROWS : ITEM_COUNT - XO_LAUNCHER_ROWS;
            menu.selection = (menu.selection + jump) % ITEM_COUNT;
            show(XO_MENU_MAIN);
        } else if ((pressed & XO_PAD_A) && menu.selection == 4u) {
            menu.screen = XO_MENU_FILES;             /* Same browser, other source. */
            xo_files_open_disc();
        } else if ((pressed & XO_PAD_A) && menu.selection == 5u) {
            menu.screen = XO_MENU_FILES;
            xo_files_open_hard();
        } else if ((pressed & XO_PAD_A) && menu.selection == 6u) {
            return XO_ACTION_SOUND;                  /* Stays on the menu. */
        } else if ((pressed & XO_PAD_A) && menu.selection == 11u) {
            menu.screen = XO_MENU_CORES;             /* The caller draws the page. */
            return XO_ACTION_CORES;
        } else if (pressed & XO_PAD_A) {
            show(menu.selection == 0 ? XO_MENU_PAD : menu.selection == 1 ? XO_MENU_INFO
                 : menu.selection == 2 ? XO_MENU_ASK_FAULT
                 : menu.selection == 3 ? XO_MENU_FILES
                 : menu.selection == 7 ? XO_MENU_ASK_WIFI
                 : menu.selection == 8 ? XO_MENU_ASK_SCAN
                 : menu.selection == 9 ? XO_MENU_KEYBOARD
                 : menu.selection == 10 ? XO_MENU_ASK_FORGET : XO_MENU_ASK_OFF);
        }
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
        if (pressed & XO_PAD_B) show(XO_MENU_MAIN);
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
        if (pressed & XO_PAD_B) show(XO_MENU_INFO);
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
        if (pressed & XO_PAD_B) show(XO_MENU_MAIN);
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
                 | ((pressed & XO_PAD_START) ? XO_KEY_MENU : 0);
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
            show(XO_MENU_MAIN);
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
            show(XO_MENU_MAIN);
            return action;
        }
        break;
    }
    return XO_ACTION_NONE;
}
