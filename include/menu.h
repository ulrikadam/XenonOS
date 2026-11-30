#ifndef XENONOS_MENU_H
#define XENONOS_MENU_H
#include "screen.h"

enum { XO_MENU_MAIN, XO_MENU_PAD, XO_MENU_INFO, XO_MENU_ASK_FAULT, XO_MENU_ASK_OFF,
       XO_MENU_FILES, XO_MENU_ASK_WIFI, XO_MENU_ASK_SCAN, XO_MENU_WIFI_LIST,
       XO_MENU_KEYBOARD, XO_MENU_WIFI_RESULT, XO_MENU_WIFI_PASSWORD,
       XO_MENU_ASK_FORGET, XO_MENU_CORES };
enum { XO_ACTION_NONE, XO_ACTION_FAULT, XO_ACTION_POWER_OFF, XO_ACTION_RUN, XO_ACTION_SOUND,
       XO_ACTION_PICTURE, XO_ACTION_WIFI, XO_ACTION_WIFI_SCAN, XO_ACTION_WIFI_JOIN,
       XO_ACTION_WIFI_CONNECT, XO_ACTION_WIFI_REMEMBER, XO_ACTION_WIFI_FORGET, XO_ACTION_CORES,
       XO_ACTION_REST };

#define XO_MENU_ITEMS 12u               /* Entries of the main menu. */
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
/* 1 while the screen shows something that must not be sent to the PC: the
 * text being typed on the keyboard, the names of the networks heard. */
u32 xo_menu_private(void);
u32 xo_menu_list_row(void);              /* Row pointed at in the Wi-Fi network list. */
u32 xo_menu_selection(void);

#endif
