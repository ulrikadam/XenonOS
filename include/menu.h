#ifndef XENONOS_MENU_H
#define XENONOS_MENU_H
#include "screen.h"

enum { XO_MENU_MAIN, XO_MENU_PAD, XO_MENU_INFO, XO_MENU_ASK_FAULT, XO_MENU_ASK_OFF,
       XO_MENU_FILES, XO_MENU_ASK_WIFI, XO_MENU_ASK_SCAN, XO_MENU_WIFI_LIST,
       XO_MENU_KEYBOARD, XO_MENU_WIFI_RESULT, XO_MENU_WIFI_PASSWORD,
       XO_MENU_ASK_FORGET, XO_MENU_CORES, XO_MENU_HARDWARE, XO_MENU_PROCESSOR, XO_MENU_MEMORY, XO_MENU_POWER, XO_MENU_GPU, XO_MENU_GPU3D, XO_MENU_VM,
       XO_MENU_COPIES, XO_MENU_BRIDGE };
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
       XO_ACTION_HDD_FOLDERS, XO_ACTION_HDD_COPY, XO_ACTION_HDD_DELETE, XO_ACTION_HDD_MOVE };

#define XO_MENU_ITEMS 13u               /* Entries of the main menu. */
/* First row of the text screen below the main menu, where messages go. */
#define XO_MENU_MESSAGE_ROW (XO_MENU_ITEMS + 4u)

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
u32 xo_menu_screen(void);
/* The file browser is on the screen again: the caller has drawn it (a
 * program brought back from another page ended there). */
void xo_menu_files(void);
/* 1 while the screen shows something that must not be sent to the PC: the
 * text being typed on the keyboard, the names of the networks heard. */
u32 xo_menu_private(void);
u32 xo_menu_list_row(void);              /* Row pointed at in the Wi-Fi network list. */
u32 xo_menu_selection(void);

#endif
