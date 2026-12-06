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
       XO_MENU_HD_KEEP, XO_MENU_RESOLUTION };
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
       XO_ACTION_HD_SET, XO_ACTION_HD_KEEP, XO_ACTION_HD_BACK, XO_ACTION_RESOLUTION, XO_ACTION_MEDIA };

#define XO_MENU_ITEMS 13u               /* The launcher of M34 (kernel/launcher.c): its tiles. */
/* M124: the main menu in sections (docs/INTERFACE.md), LB and RB between them. */
#define XO_MENU_SECTIONS 7u
#define XO_MENU_ENTRIES_MOST 9u         /* In a section: eight programs and "all the files". */
#define XO_MENU_PROGRAMS_MOST 8u
#define XO_MENU_PROGRAM_NAME 16u        /* "COMETE.XOA" and its end, rounded up. */
/* First row of the text screen below the main menu, where messages go. */
#define XO_MENU_MESSAGE_ROW (XO_MENU_ENTRIES_MOST + 6u)
/* The settings the interface keeps (REGLAGES.SAV): the background's style
 * (paint.h, XO_BACKDROP_*) and whether pages move when they change; since
 * M125 the interface's colour (violet, blue, green, orange, pink) and its
 * rest (after 5 minutes, 15 minutes, never). */
#define XO_MENU_ACCENTS 5u
#define XO_MENU_RESTS 3u
enum { XO_MENU_SECTION_HOME, XO_MENU_SECTION_PROGRAMS, XO_MENU_SECTION_MEDIA, XO_MENU_SECTION_FILES,
       XO_MENU_SECTION_NETWORK, XO_MENU_SECTION_SETTINGS, XO_MENU_SECTION_SYSTEM };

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
/* The programs found at the key's root (names as "COMETE.XOA", each in
 * XO_MENU_PROGRAM_NAME bytes), and the one chosen (XO_ACTION_PROGRAM). */
void xo_menu_set_programs(const char *names, u32 count);
const char *xo_menu_program(void);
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
