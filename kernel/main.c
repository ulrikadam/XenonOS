#include "version.h"
#include "update.h"                     /* V1.87.0 */
#include "lang.h"
#include "theme.h"
#include "view.h"
#include "french.h"
#include "xenonos.h"
#include "video.h"
#include "console.h"
#include "screen.h"
#include "ticker.h"
#include "usb.h"
#include "menu.h"
#include "smc.h"
#include "disk.h"
#include "fatx_write.h"                 /* M110: XO_FATXW_STOPPED. */
#include "files.h"
#include "app.h"
#include "gfx.h"
#include "sound.h"
#include "chime.h"
#include "weather.h"
#include "cdinfo.h"                     /* V1.80.0: an audio CD's titles. */
#include "image.h"
#include "save.h"
#include "backup.h"
#include "enet.h"
#include "net.h"
#include "inet.h"
#include "sock.h"
#include "stack.h"
#include "watch.h"
#include "nas.h"                        /* V1.36.0: the network drive. */
#include "wifi.h"
#include "crypto.h"
#include "keyboard.h"
#include "wifistore.h"
#include "smp.h"
#include "spread.h"
#include "wide.h"
#include "dvd.h"
#include "iso.h"
#include "udf.h"
#include "hfs.h"
#include "hdd.h"
#include "fatx.h"
#include "cdaudio.h"
#include "keymap.h"
#include "picture.h"
#include "wav.h"
#include "hardware.h"
#include "irq.h"
#include "cpu.h"
#include "ehci.h"
#include "zones.h"
#include "gpu.h"
#include "xenos_init.h"
#include "leftover.h"
#include "atainit.h"
#include "xe.h"
#include "chip_check.h"                    /* V1.49.0 */
#include "vm.h"
#include "user.h"
#include "team.h"
#include "keyboard.h"
#include "logo.h"
#include "bootanim.h"                   /* V1.55.0: the start-up screen alive. */
#include "ui_assets.h"                  /* V1.85.0: APP\INTERFACE.DAT (kernel/ui_file.c). */
#include "paint.h"
#include "film.h"
#include "games.h"
#include "vob.h"                        /* V1.40.0: a DVD's films. */
#include "shell.h"
#include "edid.h"

volatile struct xo_mailbox xenonos_mailbox
    __attribute__((section(".bss.mailbox"), aligned(128)));

/* Written by arch/powerpc/vectors.S. BSS: nesting starts at zero. */
struct xo_crash_frame xo_crash_frame __attribute__((aligned(16)));
u8 xo_crash_stack[0x2000] __attribute__((aligned(16)));

extern const u32 xo_vector_stub[3];
void xo_flush_code(u32 address, u32 bytes);
void xo_crash_test_trap(void);

static struct xo_video_config video;
static u32 display;

/* Kernel stack pointer while a program runs; zero otherwise (appcall.S). */
u32 xo_app_saved_stack;
u32 xo_app_call(u32 entry, const void *api, u32 stack_top);
void xo_app_abort(u32 code);

/* State of the main loop. It is also run from inside a program, each time
 * the program asks for the pad or sleeps: nothing here is interrupt driven. */
static struct {
    struct xo_ticker ticker;
    u32 usb_running, refresh, shown_link;
    u32 last_poll, last_pad, last_time, time_rest, uptime_ms;
    u32 action;             /* Menu action waiting for the outer loop. */
    u32 app_running;        /* A program is in front: it has the screen and the pad. */
    u32 app_remote, app_stop, app_lost;     /* Program on another thread; stop asked; thread not given back. */
    u32 net_checked, net_link, net_beats;
    u32 net_line_at;        /* When the last log line left. */
    u32 net_up_at, net_up;  /* V1.41.2: when the cable came up: the lines wait two seconds for the way to settle. */
    u32 wifi_auto_done, wifi_auto_tried;    /* Reconnection to a known network, once per power-on. */
    /* M107: after a link lost by itself, tries again, later and later. */
    u32 wifi_losses_seen, wifi_retrying, wifi_retry, wifi_retry_from, wifi_retry_wait;
    u32 wifi_restarted;                     /* V1.6.0: the module started again once since the loss. */
    /* M108: the PC's commands, closed at power-on, opened on the pad only. */
    u32 remote_open, remote_refused_said, remote_refused_at;
    u32 remote_buttons, remote_until, remote_changed;   /* Pad presses sent by the PC. */
    u32 remote_started;                     /* One of them has just begun. */
    /* V1.23.6 (the review of 7 December 2026): a press made at the console without the pad, by the
     * keyboard or the remote control. It went through remote_until: Enter on the keyboard was then
     * refused as "a press sent by the PC" wherever the PC must not act. */
    u32 near_buttons, near_until;
    u32 last_smc, power_drawn, clock_logged;    /* The system management controller, listened to. */
    u32 fast_auto_done, fast_auto_tried;    /* The key at high speed by itself, once per power-on. */
    u32 sound_report;       /* Uptime at which the sound test reports; 0 = none. */
    u32 sound_before;
    u32 working;            /* M100: a long operation runs; the menu takes no button meanwhile. */
} loop;

/* Thread 0's own record of each program that can be open (docs/PROTECTION.md,
 * step 7). One is in front at most: it has the screen, the pad and the
 * sound, and thread 0 answers its requests. One may wait behind: nobody
 * answers it, so it stops at its next request, and what it had on the
 * screen waits in a piece of the distributor's. */
enum { OPEN_NONE, OPEN_FRONT, OPEN_KEPT, OPEN_LOST };
static struct {
    u32 state;
    u32 helper;                                 /* Its own thread; 0 when thread 0 runs it. */
    u32 protected;                              /* Without rights. One with all rights runs alone. */
    u32 lost;                                   /* A thread of it that did not come back. */
    u32 source, generation, directory;          /* Where it was started: its files are there only. */
    char name[XO_FAT_NAME_BYTES];               /* Its file, for the screen. */
    char save[XO_FAT_NAME_BYTES];               /* Its save file; "" = none. */
    u32 *aside;                                 /* Its screen while it waits. */
    u32 drawing;                                /* It had the image for itself (ui.app). */
    u32 orders;                                 /* V1.17.0: the guide button's last order (XO_ORDER_*). */
} opened[XO_PROGRAMS];
/* Thread 0: the program whose request is being carried out. */
static u32 serving;

/* V1.15.0: the document, the file of the browser opened with LECTEUR.XOA
 * (open_media), given to that program only and read through doc_read
 * (version 11), wherever it is; forgotten when the program ends. */
static struct {
    u32 given, program;
    u32 source, generation, mounts;             /* Read only while its volume is the same. */
    u32 cluster, size;
    char name[XO_FAT_NAME_BYTES];
    u32 folder;                                 /* V1.17.0: its folder, for the other sounds (doc_next). */
    u32 place, places;                          /* V1.18.0: where doc_next last said it is, for the panel. */
    u32 video;                                  /* V1.19.0: a film, given to VIDEO.XOA (not a sound). */
    u32 game;                                   /* V1.26.0: a game of the section Jeux, given to its emulator. */
    /* V1.72.0: its console's number + 1 for Réglages › Émulateurs (0: none of them); whether its emulator has
     * shown the game's picture, and when it last did: the keys asked for are given only while the game is on the
     * image, not in the emulator's own questions ("A : OUI   B : NON"), which are text. */
    u32 emu, emu_seen, emu_seen_ms;
    u8 *memory;                                 /* V1.26.0: the game taken out of its .zip (the distributor's). */
    /* V1.32.0: the game's console (its folder, its place from Games) and its file, for its state and battery
     * memory (services of version 16); whether its state is to be taken up. */
    u32 saves, resume;
    char save_place[XO_FAT_NAME_BYTES * 3u], save_file[XO_FAT_NAME_BYTES];
    u32 saves_key;                              /* V1.83.0: the key's generation then (a disc's game too). */
    struct xo_vob vob;                          /* V1.40.0: a DVD's film, its pieces (0: one file). */
} document;

/* V1.26.0: a game's memory given back; the document is nobody's any more. */
/* V1.82.4 (the user's "les 2", 18 December 2026): the PlayStation disc read ahead while its game is played
 * (kernel/disk.c): two windows of 64 whole sectors from the kernel's memory, let go with the document. */
#define AHEAD_SECTORS 64u
#define AHEAD_BYTES (2u * AHEAD_SECTORS * XO_DVD_AUDIO_BYTES)
static u8 *ahead_memory;
static u32 ahead_said_at;

static void ahead_let_go(void) {
    if (!ahead_memory) return;
    xo_disk_ahead_stop();                       /* The drive let finish first. */
    xo_heap_give(ahead_memory);
    ahead_memory = 0;
}

static void document_forget(void) {
    ahead_let_go();
    if (document.memory) xo_heap_give(document.memory);
    document.memory = 0;
    document.game = 0;
    document.emu = document.emu_seen = 0;       /* V1.72.0. */
    document.given = 0;
}

/* A program's files are where it was started, and nowhere else: not on a
 * disc chosen since, nor on a key plugged in again (its folder number
 * would mean something else there). */
static u32 files_here(u32 program) {
    return program < XO_PROGRAMS && opened[program].source == xo_disk_source()
        && (opened[program].source != XO_DISK_KEY || opened[program].generation == xo_usb_storage_generation());
}

/* Its save file, on the key it was started from; 0 when there is none. */
static const char *save_of(u32 program) {
    if (program >= XO_PROGRAMS || !opened[program].save[0] || opened[program].source != XO_DISK_KEY
        || opened[program].generation != xo_usb_storage_generation()) return 0;
    return opened[program].save;
}

/* V1.82.1: the volume holding a program's files. One started from the key reads the key's, the same key, even while
 * the browser shows a disc: an emulator started by a PlayStation disc in the drive, or from Jeux after a CD was
 * opened, found no BIOS beside it (tried on the console, 17 December 2026). Saves already read the key so. */
static struct xo_fat *program_files(u32 program, u32 *problem) {
    if (program >= XO_PROGRAMS) return 0;
    if (opened[program].source == XO_DISK_KEY)
        return opened[program].generation == xo_usb_storage_generation() ? xo_disk_volume(problem) : 0;
    return files_here(program) ? xo_disk_current(problem) : 0;
}

/* V1.86.0 (the user's "Dossier XENONOS"): the folder of the save `name`: XENONOS\Sauvegardes when it is there,
 * else the root, where saves were before. A save is only written where it already is (xo_save_write). */
static u32 saves_folder(struct xo_fat *fs, const char *name) {
    struct xo_fat_entry found;
    u32 folder = 0;
    return xo_place_new(fs, XO_PLACE_SAVES, &folder) && !xo_app_find(fs, folder, name, &found) ? folder : 0u;
}

/* Low 32 bits of the time base; same instruction as libxenon mftb(). */
static u32 timebase_low(void) {
    u32 value;
    __asm__ volatile("mftb %0" : "=r"(value));
    /* One bounded retry: a transient zero is not taken as a time. */
    if (!value) __asm__ volatile("mftb %0" : "=r"(value));
    return value;
}

/* Busy wait on the time base. Bounded: a stopped time base cannot hang it. */
void xo_delay_ms(u32 milliseconds) {
    u32 start = timebase_low();
    u32 ticks = milliseconds * (XO_TIMEBASE_HZ / 1000u);
    for (u32 spins = 0; spins < milliseconds * 400000u + 1000u; ++spins)
        if (timebase_low() - start >= ticks) return;
}

/* V1.62.1: an eighth of a millisecond, between two readings of the system controller's port (kernel/smc.c).
 * Bounded as xo_delay_ms. */
void xo_delay_eighth(void) {
    u32 start = timebase_low();
    for (u32 spins = 0; spins < 51000u; ++spins)
        if (timebase_low() - start >= XO_TIMEBASE_HZ / 8000u) return;
}

/* Real mode: kernel addresses are physical RAM addresses. */
u32 xo_bus_address(const void *memory) {
    return (u32)memory;
}

void xo_dma_flush_lines(u32 address, u32 bytes);

void xo_dma_sync(const void *memory, u32 bytes) {
    u32 start = (u32)memory & ~127u;
    xo_dma_flush_lines(start, (((u32)memory + bytes + 127u) & ~127u) - start);
}

/* V1.42.1 (include/usb.h): the address is read from a variable, so that the compiler takes it for no more than
 * an address. */
static volatile u32 ram_low_at;
void xo_ram_low(u32 out[4]) {
    const volatile u8 *p = (const volatile u8 *)ram_low_at;
    for (u32 i = 0; i < 4u; ++i)
        out[i] = p[4u * i] | ((u32)p[4u * i + 1u] << 8) | ((u32)p[4u * i + 2u] << 16) | ((u32)p[4u * i + 3u] << 24);
}

static void ui_draw(u32 now);
/* V1.78.0 (the user's "la météo (avec une option de localisation dans Réglages)"): the weather at the place set in
 * Réglages › Langue et région (include/weather.h: asked of Open-Meteo, the place and nothing else of the user).
 * A place typed is looked for once; then the weather there, every half hour while the Internet is open and the
 * menu has the screen. One lookup at a time, through one of the programs' connections. */
#define WEATHER_OWNER 9u                        /* Its connections' owner: no program's (theirs are 1 and 2). */
#define WEATHER_EVERY_MS 1800000u
#define WEATHER_AGAIN_MS 120000u                /* After a lookup that failed. */
#define WEATHER_WAIT_MS 15000u
#define WEATHER_OLD_MS 10800000u                /* Three hours without news: not shown any more. */
static struct {
    u32 set;                                    /* A place is known. */
    int latitude, longitude;
    char place[XO_WEATHER_PLACE_BYTES];
    char typed[XO_WEATHER_TYPED_MOST + 1u];     /* A place to look for ("": none). */
    u32 state, what, sock, since, got;          /* The lookup: 0 none, 1 connecting, 2 reading; 1 the weather, 2 a place. */
    u32 tries, tried_at;
    u32 known, known_at;
    struct xo_weather now;
    u8 answer[2048];
} weather;
static void launch_named(const char *name, const char *detail, u32 ending);     /* V1.77.0, below. */
static void launch_show(const char *file);
static void chime_turn(void);                   /* V1.78.0, below. */
static void menu_sound(void);
static void weather_turn(void);
static void disc_watch(void);                   /* V1.79.0, below. */
static void open_track(void);
static void cd_turn(void);                     /* V1.80.0, below: an audio CD's titles. */
static void cd_tray(void);                     /* V1.82.4, below: the tray moved. */
static u32 track_piece(u32 offset, u8 *out, u32 bytes);
static u32 rip_head(u32 track, const u8 **head);   /* V1.82.0, below: a track copied with its titles. */
#ifndef XO_CRASH_TEST                           /* That build has no audio CD's titles. */
static u32 track_head_make(u32 track);
static void cd_ask(const struct xo_dvd_toc *toc);
#endif
static u32 track_next(int step, char *name, u32 capacity, u32 *where);
/* V1.79.0 (the user's "dans le menu quand un CD/DVD est détecté il faudrait une notif ou un pop-up"): the drive is
 * asked what it holds once the tray has been still (and once after the menu came), a packet at a time, never
 * waiting; while the disc spins up, again a little later. */
#define DISC_SEEN_FIRST_MS 3000u
#define DISC_SEEN_AGAIN_MS 1500u
#define DISC_SEEN_TRIES 14u
/* V1.82.2: after the tray moved, the drive is asked again for this long while it says "no disc" or "not ready";
 * DISC_HEARD_NONE: no answer said yet since then. */
#define DISC_WATCH_MS 60000u
#define DISC_HEARD_NONE 0xfffffffeu
static struct {
    u32 due, at, tries;
    u32 boot_done, from_boot;                   /* The disc that was there at power-on: a note, not a question. */
    u32 since, heard;                           /* V1.82.2: when the tray moved; the drive's last answer said. */
} disc_seen;
/* V1.79.0: document.source of a sound track of an audio disc (its number in document.cluster), not a file: read
 * as the WAV its copy would be (xo_disk_track_read). No file's source is this one: every reader of files refuses
 * it, and a document given from a file takes its own source again. */
#define DOCUMENT_TRACK 9u
/* V1.82.0: document.source of the PlayStation disc in the drive (document.cluster: 2352 or 2048 bytes a sector),
 * read as the image of it PS1.XOA reads (xo_disk_image_read), while it is the disc mounted. */
#define DOCUMENT_DISC 10u
static u32 disc_piece(u32 offset, u8 *out, u32 bytes);
static void launch_end(void);
static void launch_text_mark(void);
static u32 recent_parts_due;                    /* V1.77.0, below: where the films kept were left, to read again. */
static void recent_parts(void);
#ifndef XO_CRASH_TEST
static void chip_ui_show(void);                 /* V1.8.0. */
#endif
static void keyboard_keys(void);
static struct {
    u32 on, app, face, refreshed, sensors_read, sensors_at, degrees;
    u32 pressed_at, resting, rest_since;        /* M125: the last button; the rest (Réglages, Veille). */
    u32 rest_ticks;                             /* M125: thread 0's time at rest, for the load. */
} ui;

/* V1.23.9 (the user's "on pourrait pas englober tout ça pendant l'écran de démarrage"): 1 while the
 * start-up screen has the screen; since then until the key, its settings, the 1080p and the Wi-Fi have
 * had their turn (boot_screen_turn). */
static u32 boot_screen_on;
/* V1.55.0: the start-up screen's helper job (boot_motion_go, kernel/bootanim.c). */
static struct {
    struct xo_boot_anim anim;
    volatile u32 stop, whole, frames, drawing;
    u32 helper, start_tb, faults, paused;       /* paused: held on purpose, not started again by itself. */
    u32 ahead;                                  /* V1.81.0: the loader showed its beginning: this much of it, in ticks. */
} boot_motion;
static void boot_motion_go(void);
static void boot_motion_hold(void);
static void boot_screen_say(const char *label);
#ifndef XO_CRASH_TEST
static void boot_screen_again(void);
#endif
#define BOOT_GROUND_RGB 0x101828u               /* XO_BACKGROUND_NORMAL (blue first) as red, green, blue. */

static void publish(void) {
    if (!display) return;
    if (ui.on) {
        ui_draw(1);                             /* The text is drawn in the launcher's look. */
        return;
    }
    if (xo_console_take_dirty()) xo_flush_framebuffer(video.base, video.bytes);
}

/* Every architected vector slot from 0x100 to 0x1780 gets the same stub, so
 * an unexpected exception reports itself instead of running stale loader code.
 */
static void vectors_install(void) {
    for (u32 vector = 0x100; vector < 0x1800; vector += 0x80) {
        volatile u32 *slot = (volatile u32 *)vector;
        slot[0] = xo_vector_stub[0];
        slot[1] = xo_vector_stub[1] | vector;
        slot[2] = xo_vector_stub[2];
    }
    /* "Vector instructions not allowed", the one slot between two others:
     * only a program without rights can get there. */
    volatile u32 *vectors_off = (volatile u32 *)0xf20u;
    vectors_off[0] = xo_vector_stub[0];
    vectors_off[1] = xo_vector_stub[1] | 0xf20u;
    vectors_off[2] = xo_vector_stub[2];
    xo_flush_code(0x100, 0x1700);
}

/* Entered from vectors.S on its own stack, 32-bit real mode, interrupts off. */
__attribute__((noreturn)) void xo_crash_main(void) {
    /* V1.45.0 (lot 2): a helper thread's fault. It drew this report, the main loop drew over it, and nothing
     * was noted. It is kept instead for the main loop to tell (watch_tell); the thread stops here for good,
     * and the frame is free for the next fault. */
    if (xo_crash_frame.pir & 7u) {
        xo_watch_fault(&xo_crash_frame);
        __asm__ volatile("sync" ::: "memory");
        xo_crash_frame.nesting = 0;
        __asm__ volatile("sync" ::: "memory");
        for (;;) {}
    }
    xenonos_mailbox.stage = 0xee;
    boot_motion.stop = 1;                       /* V1.55.0: the start-up screen's job leaves the image alone. */
    __asm__ volatile("sync" ::: "memory");
    for (u32 began = timebase_low(); boot_motion.drawing && timebase_low() - began < XO_TIMEBASE_HZ / 10u;) {}
    if (display && !xo_screen_crash(&xo_crash_frame, &video,
                                    (volatile u32 *)video.base, video.bytes))
        xo_flush_framebuffer(video.base, video.bytes);
    __asm__ volatile("sync" ::: "memory");
    for (;;) {}
}

/* The pad as the menu and programs see it: the real one, plus the buttons a
 * PC is holding down for us over the network (see docs/RESEAU.md). */
static struct xo_pad_state merged;
/* V1.14.0: of two stick positions (raw 16 bits, two's complement), the
 * one further from the middle. */
static u32 further(u32 a, u32 b) {
    int x = (int)(short)(a & 0xffffu), y = (int)(short)(b & 0xffffu);
    return (y < 0 ? -y : y) > (x < 0 ? -x : x) ? b : a;
}
/* Since V1.14.0 (M144) the pads of players 2 to 4 too: their buttons
 * together, each stick where it is pushed furthest. */
static const struct xo_pad_state *effective_pad(void) {
    const struct xo_pad_state *real = xo_usb_pad();
    u32 others = 0;
    for (u32 n = 2; n <= 4u; ++n) others |= xo_usb_player(n) != 0;
    u32 sent = loop.remote_until || loop.near_until;
    if (!sent && !others) return real;
    merged.connected = sent ? 1u : 0u;
    merged.buttons = (loop.remote_until ? loop.remote_buttons : 0u) | (loop.near_until ? loop.near_buttons : 0u);
    merged.lt = merged.rt = merged.lx = merged.ly = merged.rx = merged.ry = 0;
    for (u32 n = 1; n <= 4u; ++n) {
        const struct xo_pad_state *s = n == 1u ? (real && real->connected ? real : 0) : xo_usb_player(n);
        if (!s) continue;
        merged.connected = 1;
        merged.buttons |= s->buttons;
        merged.lt = s->lt > merged.lt ? s->lt : merged.lt;
        merged.rt = s->rt > merged.rt ? s->rt : merged.rt;
        merged.lx = further(merged.lx, s->lx);
        merged.ly = further(merged.ly, s->ly);
        merged.rx = further(merged.rx, s->rx);
        merged.ry = further(merged.ry, s->ry);
    }
    return &merged;
}

/* V1.14.0: the mouse's pointer, on the interface's points (1280x720 in
 * both modes), and the presses its clicks become, one by one. */
static u32 hd_wanted;                           /* V1.14.0: Réglages › Résolution: the 1080p at power-on. */
#ifndef XO_CRASH_TEST
#define POINTER_QUEUE 24u
static struct {
    u32 on, x, y, buttons;
    int wheel, app_wheel;                       /* The menu's notches; a program's (api_mouse). */
    int rest_x, rest_y;                         /* V1.30.0: what a slow or fast mouse leaves for its next move. */
    u32 queue[POINTER_QUEUE], head, count;
} pointer;
static void pointer_turn(void);
static void hd_escape_turn(void);
#endif

static void sound_test(void);
static u32 threads_alive(void);
#define XO_BACK_BASE 0x00800000u
#define XO_BACK_BYTES 0x00900000u
static u32 hidden_image(void);
static void disc_report(void);
static void play_track(void);
static void play_file(void);
static void irq_boot(void);
/* Text built piece by piece in an array, always ended by a zero. What does
 * not fit is left out: each of these knows the size of the array, which the
 * compiler gives. Until M64 some did not, and the line that tells of a
 * program's fault ran two bytes over its end. A pointer instead of an
 * array, whose size is not known here, does not compile. */
#define ROOM(out) ((u32)sizeof(out) + 0u * (u32)sizeof(struct { \
    _Static_assert(!__builtin_types_compatible_p(__typeof__(out), __typeof__(&(out)[0])), "an array, not a pointer"); \
    int unused; }))
/* V1.23.5 (the review of 7 December 2026, the user's "les 2 d'un coup"): ONE_COPY, on the line before a
 * function's definition: never copied into its callers. The compiler unrolled the four text helpers below
 * into each of their 700 calls, and one request's relay into each of the 44 services: 120 KiB of the
 * kernel's window, for text that is in no hurry. */
#define ONE_COPY __attribute__((noinline))
/* V1.51.0: what runs once in a while (a language read), built as small as it can be: the kernel's window is full. */
#define SMALL __attribute__((noinline, minsize))
#define LITTLE __attribute__((minsize))          /* V1.51.0: the same, for one that is never folded in. */
static u32 put_in(char *out, u32 room, u32 n, const char *text);
static u32 put_hex_in(char *out, u32 room, u32 n, u32 value, u32 digits);
static u32 put_dec_in(char *out, u32 room, u32 n, u32 value);
static void log_number_in(char *out, u32 room, const char *label, u32 value, const char *tail);
#define put(out, n, text) put_in((out), ROOM(out), (n), (text))
#define put_hex(out, n, value, digits) put_hex_in((out), ROOM(out), (n), (value), (digits))
#define put_dec(out, n, value) put_dec_in((out), ROOM(out), (n), (value))
#define log_number(out, label, value, tail) log_number_in((out), ROOM(out), (label), (value), (tail))
static u32 fast_boot(void);
static void zones_boot(void);
static void smc_listen(void);
static void smcserve_turn(void);
static void clock_log(void);
static void power_page(u32 fresh);
static void copies_start(void);
static u32 vm_running;                          /* Address translation is on for thread 0 (docs/PROTECTION.md, step 2). */
#define XO_VM_TRIAL_LIMIT 0x00100000u           /* Misses allowed in the trial of step 1, */
#define XO_VM_TURN_LIMIT 0x00400000u            /* and in one turn of the kernel's loop. */
static u32 api_g3d_start(u32 rgb);
static u32 api_g3d_mesh(const float *vertices, u32 vertex_count, const unsigned short *indices, u32 index_count);
static u32 api_g3d_draw(u32 mesh, const float *pose, const float *light);
static u32 api_g3d_show(void);
static void api_g3d_end(void);
/* 3D for a program (docs/3D.md, step 7): on between its g3d_start and its
 * g3d_end. `stale`: the whole hidden image is to be written to memory
 * before the chip reads it again. */
static struct {
    u32 on, color, stale;
    u32 chip;                                   /* V1.49.0: taken by chip_start, not g3d_start. */
} g3d;
static u32 chip_for_program;                    /* V1.49.0: chip_scene starts the program's chip, not the scene. */
static u32 api_chip_start(u32 rgb);
static u32 api_chip_shader(u32 shader, u32 bytes, u32 kind, u32 format, u32 elements, u32 program);
static u32 api_chip_run(u32 list, u32 words, u32 program);
static void api_chip_end(void);
static u32 api_pad_rumble(u32 player, u32 big, u32 small);      /* V1.85.0. */
static u32 api_update_begin(u32 bytes);                         /* V1.87.0. */
static u32 api_update_part(u32 offset, const void *data, u32 bytes);
static u32 api_update_check(char *version, u32 capacity, u32 *total);
static u32 api_update_install(u32 *files);
static u32 api_net_ask_open(void);                 /* V1.87.2. */
static u32 api_program_behind(void);               /* V1.88.0. */
/* V1.25.0: a film's picture shown by the chip for a program (film_show, further down). */
static struct {
    u32 on, broken, images;
    u32 mesh, shown_width, shown_height;
    /* V1.82.8 (the user's "quelques problèmes d'affichage", 18 December 2026, the race at full speed with V1.82.7):
     * a picture shown without the program waiting (XO_FILM_NOW) is kept here and drawn at the screen's next blank
     * by film_pending_show, between the program's requests, while it computes the next; a newer one takes its
     * place (`dropped` counts those). */
    u32 pending, points, width, height, pitch, smooth, dropped;
    /* V1.83.1: when the first picture still kept was kept, the blanks counted then (the screen's interrupt
     * served), and what became of them, said when the chip is let go (film_let_go). */
    u32 kept_at, kept_blanks, kept, late, waited_most;
} film;
static void film_let_go(void);
static void film_pending_show(void);
static void film_pending_drop(void);
static u32 film_pending_due(void);
static u32 api_film_show(u32 points, u32 width, u32 height, u32 pitch, u32 shown_width, u32 shown_height);
static u32 irq_active, irq_tried, lost_shown, power_changed;
static volatile u32 main_rescues;               /* Written by thread 1 only: times it set thread 0 running again. */
static u32 pad_buttons(void);

ONE_COPY
static void log_number_in(char *out, u32 room, const char *label, u32 value, const char *tail) {
    u32 n = put_in(out, room, 0, label);
    n = put_dec_in(out, room, n, value);
    put_in(out, room, n, tail);
}

/* The numbers of the last numbered commands carried out (M83). Until M82
 * only the last one was kept: on the console a copy sent again by the PC,
 * still waiting while the console was busy, came after a newer command
 * and was carried out a second time (two presses too many, seen in the
 * journal). A number among these is never carried out again. */
#define REMOTE_KEPT 16u
static struct { u32 id[REMOTE_KEPT], next; } remote_done;

static u32 remote_seen(u32 id) {
    for (u32 i = 0; i < REMOTE_KEPT; ++i)
        if (remote_done.id[i] == id) return 1;
    remote_done.id[remote_done.next] = id;
    remote_done.next = (remote_done.next + 1u) % REMOTE_KEPT;
    return 0;
}

/* Carries out one command received from the PC. Commands can read the text
 * screen, press pad buttons and play the test sound: nothing that the pad
 * itself could not do, and no access to memory or to the key. */
static void remote_command(const struct xo_net_command *received) {
    struct xo_command command;
    char line[XO_NETLOG_WIDTH];
    u32 kind = xo_command_parse(received->text, received->length, &command);
    /* M108: closed (at power-on, until the pad opens them), only PING: no
     * screen read, no button pressed, no sound, nothing about USB. Said at
     * most once a second. */
    if (kind && !xo_command_allowed(kind, loop.remote_open)) {
        if (!loop.remote_refused_said || loop.uptime_ms - loop.remote_refused_at >= 1000u) {
            loop.remote_refused_said = 1;
            loop.remote_refused_at = loop.uptime_ms;
            xo_netlog_line("COMMANDE DU PC REFUSEE : VERROU FERME (PAGE RESEAU, BACK)");
        }
        return;
    }
    /* Whoever sends a valid command also gets the log addressed to it. */
    if (kind) xo_netlog_listener(received->sender_mac, received->sender_address);
    if (kind && command.id) {
        /* A numbered command is repeated by the sender until it sees this
         * line; it must not be carried out twice. */
        u32 repeated = remote_seen(command.id);
        log_number(line, "RECU ", command.id, repeated ? " DEJA FAIT" : "");
        xo_netlog_line(line);
        if (repeated) return;
    }
    switch (kind) {
    case XO_COMMAND_PING:
        log_number(line, "PONG ", loop.uptime_ms / 1000u, " S");
        xo_netlog_line(line);
        break;
    case XO_COMMAND_TEXT:
        if (xo_menu_private()) {
            /* A password being typed, the neighbours' network names: such a
             * screen stays on the screen. */
            xo_netlog_line("E-- ECRAN PRIVE, NON TRANSMIS");
            xo_netlog_line("E FIN");
            break;
        }
        for (u32 row = 0; row <= xo_console_rows() && xo_console_cols(); ++row) {
            u32 n = 0, last = 0;
            line[n++] = 'E';
            line[n++] = (char)('0' + row / 10u);
            line[n++] = (char)('0' + row % 10u);
            line[n++] = ' ';
            for (u32 col = 0; col < xo_console_cols() && n < XO_NETLOG_WIDTH - 1u; ++col) {
                line[n] = (char)(xo_console_peek(row, col) & 0xffu);
                if (line[n++] != ' ') last = n;
            }
            line[last] = 0;
            if (last) xo_netlog_line(line);         /* Empty rows are skipped. */
        }
        xo_netlog_line("E FIN");
        break;
    case XO_COMMAND_PAD:
        if (!loop.remote_until) loop.remote_started = 1;
        loop.remote_buttons = command.buttons & 0xffffu;
        loop.remote_until = loop.uptime_ms + command.milliseconds;
        loop.remote_changed = 1;
        break;
    case XO_COMMAND_INFO:
        xo_netlog_line("XENONOS " XO_VERSION);
        xo_netlog_line(xo_usb_keyboard() ? "CLAVIER USB : OUI" : "CLAVIER USB : NON");
        xo_netlog_line(xo_smp_rest_on() ? "REPOS DES FILS : OUI" : "REPOS DES FILS : NON");
        log_number(line, "COEURS : ", threads_alive(), " FILS ACTIFS SUR 6");
        xo_netlog_line(line);
        for (u32 t = 1; t < XO_SMP_THREADS; ++t) {
            static char label[] = "COEURS : TACHES FAITES PAR LE FIL 0 : ";
            label[34] = (char)('0' + t);
            log_number(line, label, xo_smp_jobs(t), "");
            xo_netlog_line(line);
        }
        {
            u32 degrees[4];
            if (xo_smc_sensors(degrees)) {
                xo_netlog_line("TEMPERATURES NON LUES");
            } else {
                log_number(line, "TEMPERATURE PROCESSEUR ", degrees[0], " C");
                xo_netlog_line(line);
                log_number(line, "TEMPERATURE PUCE GRAPHIQUE ", degrees[1], " C");
                xo_netlog_line(line);
                log_number(line, "TEMPERATURE MEMOIRE ", degrees[2], " C");
                xo_netlog_line(line);
                log_number(line, "TEMPERATURE CARTE ", degrees[3], " C");
                xo_netlog_line(line);
            }
        }
        xo_netlog_line(xo_wifi_online() ? "WIFI CONNECTE" : "WIFI NON CONNECTE");
        {
            u32 counters[5];
            xo_wifi_counters(counters);
            log_number(line, "WIFI : TRAMES RECUES ", counters[0], "");
            xo_netlog_line(line);
            log_number(line, "WIFI : TRAMES ENVOYEES ", counters[1], "");
            xo_netlog_line(line);
            log_number(line, "WIFI : ENVOIS ECHOUES ", counters[2], "");
            xo_netlog_line(line);
            log_number(line, "WIFI : DERNIER CODE D'ECHEC ", counters[3], "");
            xo_netlog_line(line);
            log_number(line, "WIFI : LIGNES DE JOURNAL PARTIES ", counters[4], "");
            xo_netlog_line(line);
        }
        /* The same code as on the PC, but on this processor: its byte order
         * and compiler are the ones that count. */
        if (xo_wifi_key_thread()) {
            log_number(line, "WIFI : CLE CALCULEE PAR LE FIL ", xo_wifi_key_thread(), "");
            xo_netlog_line(line);
            log_number(line, "WIFI : CALCUL DE LA CLE ", xo_wifi_key_ms(), " MS");
            xo_netlog_line(line);
        }
        log_number(line, "CHIFFREMENT : AUTOTEST ", xo_crypto_selftest(), " (0 = BON)");
        xo_netlog_line(line);
        log_number(line, "ALLUME DEPUIS ", loop.uptime_ms / 1000u, " S");
        xo_netlog_line(line);
        xo_netlog_line(xo_enet_mac_is_real() ? "ADRESSE MATERIELLE DE LA CONSOLE" : "ADRESSE MATERIELLE DE SECOURS");
        xo_netlog_line(loop.usb_running ? "USB EN SERVICE" : "USB ARRETE");
        xo_netlog_line(loop.app_running ? "UN PROGRAMME TOURNE" : "MENU");
        log_number(line, "LIGNES DE JOURNAL PERDUES ", xo_netlog_dropped(), "");
        xo_netlog_line(line);
        break;
    case XO_COMMAND_SOUND:
        sound_test();
        break;
    case XO_COMMAND_USB:
        /* What each device answered when it was plugged in, in hexadecimal:
         * "U c p D" device descriptor, "U c p C offset" configuration. */
        for (u32 c = 0; c < xo_usb_controllers(); ++c)
            for (u32 p = 0; p < xo_usb_ports(c); ++p) {
                const u8 *device, *config;
                u32 bytes = 0;
                if (!xo_usb_descriptors(c, p, &device, &config, &bytes)) continue;
                for (u32 offset = 0; offset < 18u + bytes;) {
                    u32 in_config = offset >= 18u;
                    const u8 *data = in_config ? config + (offset - 18u) : device;
                    u32 count = in_config ? bytes - (offset - 18u) : 18u;
                    if (count > 32u) count = 32u;
                    xo_netlog_usb_line(line, c, p + 1u, in_config, in_config ? offset - 18u : 0, data, count);
                    xo_netlog_line(line);
                    offset += count;
                }
            }
        xo_netlog_line("U FIN");
        break;
    default:
        xo_netlog_line("COMMANDE INCONNUE");
        break;
    }
}

/* The cable's lease (M101): asked of the home router when the cable is
 * plugged in; the fixed address meanwhile, and when no router answers. */
static struct xo_dhcp_client wired_dhcp;
static u32 wired_gave_up_said;

static void wired_lease_said(void) {
    char line[XO_NETLOG_WIDTH];
    if (wired_dhcp.changed) {
        wired_dhcp.changed = 0;
        xo_net_set_wired(wired_dhcp.address, wired_dhcp.mask);
        if (wired_dhcp.address) {
            u32 a = wired_dhcp.address;
            u32 n = put(line, 0, "RESEAU : ADRESSE DONNEE PAR LA BOX ");
            n = put_dec(line, n, a >> 24);
            n = put(line, n, ".");
            n = put_dec(line, n, (a >> 16) & 255u);
            n = put(line, n, ".");
            n = put_dec(line, n, (a >> 8) & 255u);
            n = put(line, n, ".");
            n = put_dec(line, n, a & 255u);
            n = put(line, n, ", BAIL ");
            n = put_dec(line, n, wired_dhcp.seconds);
            put(line, n, " S");
            xo_netlog_line(line);
        } else {
            xo_netlog_line("RESEAU : ADRESSE FIXE 169.254.36.60");
        }
    }
    if (wired_dhcp.state == XO_DHCP_GAVE_UP && !wired_gave_up_said) {
        wired_gave_up_said = 1;
        xo_netlog_line("RESEAU : PAS DE BOX SUR LE CABLE, ADRESSE FIXE 169.254.36.60");
    }
}

static void wired_lease_start(void) {
    u8 stir[16];
    xo_wifi_entropy(stir);
    wired_gave_up_said = 0;
    xo_dhcp_start(&wired_dhcp, ((u32)stir[0] << 24) | ((u32)stir[5] << 16) | ((u32)stir[9] << 8) | stir[14]);
}

/* The way out (M103): closed at power-on, opened only from the user's own
 * pad, closed by START or at power-off. One lookup at a time, of the one
 * name the kernel may ask for, by the cable when it has the home router's
 * address, else by the Wi-Fi. */
#define INET_NAME "gnudb.gnudb.org"
#define INET_PAGE "/~cddb/cddb.cgi"                  /* M104: without any parameter. */
static struct xo_inet inet;
static u8 inet_out[XO_ENET_BUFFER];
static u32 inet_route, inet_said, inet_redraw;      /* inet_route: 1 the cable, 2 the Wi-Fi. */
/* V1.29.0 (the user's "ouvrir de base Internet et synchroniser l'horloge", his choice "Ouvert, réglable"): the
 * way out opened at power-on when Réglages › Réseau › Internet au démarrage says so (yes at first), once a way
 * out has its address; then the time asked to pool.ntp.org (kernel/inet.c), three times at most a minute apart;
 * kept here only, as the seconds since 1970 at uptime 0: the console's clock is never written. */
static struct {
    u32 boot_done, wanted, running, tries, tried_at, known, at_zero, took_ms;
} net_time;
static const char *inet_note;

/* ---- V1.21.0: the Internet for programs (include/sock.h, services of
 * version 14): only while the switch above is on, only to public
 * addresses, by the same way out as the page of M104 (the cable first,
 * else the Wi-Fi). Its memory is borrowed from the distributor at the first
 * connection, given back once none is in use and no program runs. The
 * journal says a connection was opened, never to what. */
static struct xo_socks socks;
static u8 *socks_memory;
static u8 socks_out[XO_ENET_BUFFER];
static u32 socks_route;                             /* 1 the cable, 2 the Wi-Fi. */
/* V1.36.0: the network drive's connection (include/nas.h): a set of its own, of the home network only. */
static struct xo_socks nas_net;
static u8 *nas_net_memory;
static u8 nas_out[XO_ENET_BUFFER];
static u32 nas_route, nas_sock;                     /* 1 the cable, 2 the Wi-Fi; its connection's number. */
#define NAS_OWNER 1u
#define NAS_CONNECT_MS 6000u                        /* The drive's port answers within that, or not at all. */

/* Unpredictable bytes (net_random, and the connections' numbers): the
 * moments things happen, stirred by SHA-1 with everything before; what is
 * handed out is a hash of the pool, never the pool. */
static u8 entropy_pool[20];
static u32 entropy_count;

static void entropy_stir(u32 a, u32 b) {
    struct xo_sha1 h;
    u32 words[6] = {timebase_low(), a, b, ++entropy_count, loop.uptime_ms, loop.last_pad};
    xo_sha1_start(&h);
    xo_sha1_add(&h, entropy_pool, sizeof(entropy_pool));
    xo_sha1_add(&h, (const u8 *)words, sizeof(words));
    xo_sha1_finish(&h, entropy_pool);
}

static void entropy_take(u8 *out, u32 bytes) {
    for (u32 done = 0; done < bytes;) {
        u8 block[20];
        u32 words[2] = {0x6f75742eu, ++entropy_count};             /* "out.": never the pool's own words. */
        struct xo_sha1 h;
        entropy_stir(timebase_low(), done);
        xo_sha1_start(&h);
        xo_sha1_add(&h, entropy_pool, sizeof(entropy_pool));
        xo_sha1_add(&h, (const u8 *)words, sizeof(words));
        xo_sha1_finish(&h, block);
        for (u32 i = 0; i < 20u && done < bytes; ++i) out[done++] = block[i];
        volatile u8 *wipe = block;
        for (u32 i = 0; i < 20u; ++i) wipe[i] = 0;
    }
    entropy_stir(timebase_low(), bytes);                            /* What was handed out is behind us. */
}

static void socks_send(u32 size) {
    if (!size) return;
    if (socks_route == 1u && loop.net_link) xo_enet_send(socks_out, size);
    else if (socks_route == 2u) xo_wifi_send(socks_out, size);
}

/* The way out, chosen when no connection is in use; lost, every connection ends. */
static void socks_way(u32 choose) {
    u32 wired = loop.net_link && wired_dhcp.address, wireless = xo_wifi_online() && xo_wifi_dhcp()->address;
    if (!choose && ((socks_route == 1u && wired) || (socks_route == 2u && wireless))) return;
    if (!choose && !socks_route) return;
    if (wired) {
        socks_route = 1;
        xo_socks_route(&socks, xo_enet_mac(), wired_dhcp.address, wired_dhcp.mask, wired_dhcp.router, wired_dhcp.dns);
    } else if (wireless) {
        const struct xo_dhcp_client *lease = xo_wifi_dhcp();
        socks_route = 2;
        xo_socks_route(&socks, xo_wifi_mac(), lease->address, lease->mask, lease->router, lease->dns);
    } else {
        socks_route = 0;
        xo_socks_route(&socks, 0, 0, 0, 0, 0);
    }
}

/* The network's turn: the clock's step, what waits sent (16 frames at most), the memory given back. */
static void socks_turn(void) {
    if (!socks_memory) return;
    if (!inet.open) xo_socks_switch(&socks, 0);
    if (xo_socks_busy(&socks)) socks_way(0);
    for (u32 i = 0; i < 16u; ++i) {
        u32 size = xo_socks_step(&socks, loop.uptime_ms, 0, 0, socks_out, sizeof(socks_out));
        if (!size) break;
        socks_send(size);
    }
    if (!xo_socks_busy(&socks) && !loop.app_running && xo_heap_give(socks_memory) == 0) {
        socks_memory = 0;
        socks_route = 0;
        xo_socks_init(&socks, 0);
    }
}

/* V1.38.0: counted for the journal's 5 s lines (nas_beat): the Wi-Fi's frames in, the drive's out and the time
 * their sending took. */
static u32 wifi_in_frames, wifi_in_bytes, nas_out_frames, nas_out_ticks;
/* V1.43.0: the longest send and the sends that failed; the frames received that were cut short or whose sums
 * were wrong (xo_net_health), and those not whole already counted (xo_wifi_broken). */
static u32 nas_out_worst, nas_out_failed, wifi_in_short, wifi_in_sums, wifi_broken_seen;
#define WIFI_ROOM_BYTES (128u * 1024u)
static u8 *wifi_room;
static u32 wifi_room_lent;

/* V1.36.0: the network drive's frames out, by the way chosen for it (nas_way). */
static void nas_send(u32 size) {
    if (!size) return;
    u32 began = timebase_low(), failed = 0;
    if (nas_route == 1u && loop.net_link) xo_enet_send(nas_out, size);
    else if (nas_route == 2u) failed = xo_wifi_send(nas_out, size);
    u32 took = timebase_low() - began;
    nas_out_frames += 1u;
    nas_out_ticks += took;
    if (took > nas_out_worst) nas_out_worst = took;     /* V1.43.0. */
    if (failed) nas_out_failed += 1u;
}

static void nas_turn(void) {
    for (u32 i = 0; nas_net_memory && i < 16u; ++i) {
        u32 size = xo_socks_step(&nas_net, loop.uptime_ms, 0, 0, nas_out, sizeof(nas_out));
        if (!size) break;
        nas_send(size);
    }
}

static u32 api_net_open(const char *host, u32 port) {
    u8 random[16];
    if (!socks_memory && xo_heap_is_open()) {
        socks_memory = (u8 *)xo_heap_take(XO_SOCK_MEMORY, XO_OWNER_KERNEL);
        xo_socks_init(&socks, socks_memory);
    }
    xo_socks_switch(&socks, inet.open);
    if (!xo_socks_busy(&socks)) socks_way(1);
    entropy_take(random, sizeof(random));
    u32 which = xo_sock_open(&socks, serving + 1u, host, port, random, loop.uptime_ms);
    volatile u8 *wipe = random;
    for (u32 i = 0; i < sizeof(random); ++i) wipe[i] = 0;
    if (which) xo_netlog_line(inet.open ? "INTERNET : UN PROGRAMME OUVRE UNE CONNEXION" : "INTERNET : FERME, CONNEXION REFUSEE");
    return which;
}

static u32 api_net_state(u32 which) { return xo_sock_state(&socks, serving + 1u, which); }
static u32 api_net_send(u32 which, const void *data, u32 bytes) {
    return xo_sock_send(&socks, serving + 1u, which, (const u8 *)data, bytes);
}
static u32 api_net_receive(u32 which, void *out, u32 capacity) {
    return xo_sock_receive(&socks, serving + 1u, which, (u8 *)out, capacity);
}
static void api_net_close(u32 which) { xo_sock_close(&socks, serving + 1u, which, loop.uptime_ms); }
static u32 api_net_random(void *out, u32 bytes) {
    if (!out || bytes > XO_NET_RANDOM_MOST) return 0;
    entropy_take((u8 *)out, bytes);
    return bytes;
}

/* The system controller's clock, asked once (message 0x04, read only), then counted from the uptime. */
static u32 clock_known, clock_at_zero;
static u32 api_clock_utc(void) {
    u32 seconds = 0, milliseconds = 0;
    if (net_time.known) return net_time.at_zero + loop.uptime_ms / 1000u;    /* V1.29.0: the Internet's. */
    if (!clock_known && !xo_smc_clock(&seconds, &milliseconds) && seconds) {
        clock_known = 1;
        clock_at_zero = XO_SMC_CLOCK_BASE + seconds - loop.uptime_ms / 1000u;
    }
    return clock_known ? clock_at_zero + loop.uptime_ms / 1000u : 0;
}

static void inet_send(u32 size) {
    if (!size) return;
    if (inet_route == 1u && loop.net_link) xo_enet_send(inet_out, size);
    else if (inet_route == 2u) xo_wifi_send(inet_out, size);
}

static void inet_wifi_frame(const u8 *frame, u32 length) {
    wifi_in_frames += 1u;                       /* V1.38.0. */
    wifi_in_bytes += length;
    u32 health = xo_net_health(frame, length, xo_wifi_dhcp()->address);        /* V1.43.0: counted, never changed. */
    if (health == XO_NET_CUT_SHORT) wifi_in_short += 1u;
    else if (health) wifi_in_sums += 1u;
    if (inet_route == 2u) inet_send(xo_inet_step(&inet, loop.uptime_ms, frame, length, inet_out, sizeof(inet_out)));
    if (socks_route == 2u) xo_socks_step(&socks, loop.uptime_ms, frame, length, 0, 0);     /* V1.21.0. */
    if (nas_route == 2u && nas_net_memory) xo_socks_step(&nas_net, loop.uptime_ms, frame, length, 0, 0);   /* V1.36.0. */
    entropy_stir(length, 2u);
}

static const char *inet_reason(u32 result) {
    switch (result) {
    case XO_INET_NO_SUCH_NAME: return "LE SERVEUR DE NOMS NE CONNAIT PAS CE NOM";
    case XO_INET_NO_ADDRESS: return "PAS D'ADRESSE PUBLIQUE DANS LA REPONSE";
    case XO_INET_SERVER_FAILED: return "LE SERVEUR DE NOMS A ECHOUE OU REFUSE";
    case XO_INET_NO_ANSWER: return "PAS DE REPONSE DU SERVEUR DE NOMS";
    case XO_INET_NO_HOP: return "LA BOX NE REPOND PAS";
    case XO_INET_NO_ROUTE: return "PAS DE CHEMIN : NI CABLE NI WIFI AVEC UNE ADRESSE DE LA BOX";
    case XO_INET_NO_SERVER: return "LA BOX N'A PAS DONNE DE SERVEUR DE NOMS";
    case XO_INET_NOT_ALLOWED: return "CE NOM N'EST PAS AUTORISE";
    case XO_INET_CLOSED: return "INTERNET EST FERME : START POUR L'OUVRIR";
    case XO_INET_FOUND: return "NOM TROUVE";
    case XO_INET_PAGE: return "PAGE LUE";
    case XO_INET_REFUSED: return "CONNEXION REFUSEE PAR GNUDB";
    case XO_INET_NO_CONNECTION: return "GNUDB NE REPOND PAS";
    case XO_INET_CUT: return "CONNEXION COUPEE PAR GNUDB";
    case XO_INET_TOO_LONG: return "REPONSE TROP LONGUE, COUPEE";
    case XO_INET_TOO_SLOW: return "REPONSE TROP LENTE, COUPEE";
    case XO_INET_NOT_HTTP: return "LA REPONSE N'EST PAS UNE PAGE WEB";
    case XO_INET_TIME: return "HEURE RECUE";                                   /* V1.29.0. */
    case XO_INET_NO_TIME: return "PAS DE REPONSE DU SERVEUR D'HEURE";
    default: return "RECHERCHE EN COURS...";
    }
}

/* The journal's line for a lookup over. */
static void inet_tell(void) {
    char line[XO_NETLOG_WIDTH];
    u32 n = put(line, 0, "INTERNET : ");
    if (inet.result >= XO_INET_PAGE && inet.found) {  /* M104: the name found, then the page. */
        n = put(line, n, "GNUDB.GNUDB.ORG (");
        n = put_dec(line, n, inet.found >> 24);
        n = put(line, n, ".");
        n = put_dec(line, n, (inet.found >> 16) & 255u);
        n = put(line, n, ".");
        n = put_dec(line, n, (inet.found >> 8) & 255u);
        n = put(line, n, ".");
        n = put_dec(line, n, inet.found & 255u);
        n = put(line, n, ") : ");
        if (inet.page.status) {
            n = put(line, n, "HTTP ");
            n = put_dec(line, n, inet.page.status);
            n = put(line, n, ", ");
            n = put_dec(line, n, inet.page.body_bytes);
            n = put(line, n, " OCTETS EN ");
            n = put_dec(line, n, inet.took_ms);
            put(line, n, " MS");
            xo_netlog_line(line);
            if (inet.result != XO_INET_PAGE) {
                n = put(line, 0, "INTERNET : ");
                put(line, n, inet_reason(inet.result));
                xo_netlog_line(line);
            }
        } else {
            put(line, n, inet_reason(inet.result));
            xo_netlog_line(line);
        }
        if (inet.page.line_bytes) {
            n = put(line, 0, "INTERNET : PREMIERE LIGNE : ");
            put(line, n, inet.page.line);
            xo_netlog_line(line);
        }
        return;
    }
    if (inet.result == XO_INET_FOUND) {
        n = put(line, n, "GNUDB.GNUDB.ORG A L'ADRESSE ");
        n = put_dec(line, n, inet.found >> 24);
        n = put(line, n, ".");
        n = put_dec(line, n, (inet.found >> 16) & 255u);
        n = put(line, n, ".");
        n = put_dec(line, n, (inet.found >> 8) & 255u);
        n = put(line, n, ".");
        n = put_dec(line, n, inet.found & 255u);
        n = put(line, n, ", EN ");
        n = put_dec(line, n, inet.took_ms);
        put(line, n, inet_route == 1u ? " MS PAR LE CABLE" : " MS PAR LE WIFI");
    } else {
        put(line, n, inet_reason(inet.result));
    }
    xo_netlog_line(line);
}

static u32 inet_told_now(u32 code) {
    if (code == XO_INET_PENDING) return 0;
    inet_tell();
    return 1;
}

/* M104: the name, then the page; from fresh random numbers each time. */
static u32 inet_fetch_start(void) {
    const struct xo_dhcp_client *lease = 0;
    const u8 *mac = 0;
    inet_route = 0;
    if (loop.net_link && wired_dhcp.address) {          /* The cable first, with the router's address. */
        lease = &wired_dhcp;
        mac = xo_enet_mac();
        inet_route = 1;
    } else if (xo_wifi_online() && xo_wifi_dhcp()->address) {
        lease = xo_wifi_dhcp();
        mac = xo_wifi_mac();
        inet_route = 2;
    }
    u8 stir[16];
    xo_wifi_entropy(stir);
    u32 id = ((u32)stir[1] << 8) | stir[6];
    u32 port = 49152u + ((((u32)stir[3] << 8) | stir[11]) & 0x1fffu);           /* 49152 to 57343, */
    u32 tcp_port = 57344u + ((((u32)stir[4] << 8) | stir[13]) & 0x1fffu);      /* 57344 to 65535. */
    u32 iss = ((u32)stir[0] << 24) | ((u32)stir[7] << 16) | ((u32)stir[10] << 8) | stir[15];
    if (!lease) return xo_inet_fetch(&inet, 0, 0, 0, 0, 0, INET_NAME, INET_PAGE, id, port, tcp_port, iss, loop.uptime_ms);
    return xo_inet_fetch(&inet, mac, lease->address, lease->mask, lease->router, lease->dns, INET_NAME, INET_PAGE, id,
                         port, tcp_port, iss, loop.uptime_ms);
}

static u32 settings_read(void);                 /* V1.29.0: REGLAGES.SAV read (face, below). */

/* V1.29.0: the time asked by the way out: the same lease, fresh random numbers. */
#define NET_TIME_NAME "pool.ntp.org"
static u32 net_time_start(void) {
    const struct xo_dhcp_client *lease = 0;
    const u8 *mac = 0;
    u8 stir[16];
    u32 nonce[2];
    inet_route = 0;
    if (loop.net_link && wired_dhcp.address) {
        lease = &wired_dhcp;
        mac = xo_enet_mac();
        inet_route = 1;
    } else if (xo_wifi_online() && xo_wifi_dhcp()->address) {
        lease = xo_wifi_dhcp();
        mac = xo_wifi_mac();
        inet_route = 2;
    }
    entropy_take(stir, sizeof(stir));
    u32 id = ((u32)stir[1] << 8) | stir[6];
    u32 port = 49152u + ((((u32)stir[3] << 8) | stir[11]) & 0x1fffu);           /* 49152 to 57343, */
    u32 ntp_port = 57344u + ((((u32)stir[4] << 8) | stir[13]) & 0x1fffu);      /* 57344 to 65535. */
    nonce[0] = ((u32)stir[0] << 24) | ((u32)stir[2] << 16) | ((u32)stir[5] << 8) | stir[7];
    nonce[1] = ((u32)stir[8] << 24) | ((u32)stir[9] << 16) | ((u32)stir[10] << 8) | stir[12];
    volatile u8 *wipe = stir;
    for (u32 i = 0; i < sizeof(stir); ++i) wipe[i] = 0;
    inet_said = 1;                              /* Its end is told here, not as a lookup's. */
    if (!lease) return xo_inet_time(&inet, 0, 0, 0, 0, 0, NET_TIME_NAME, id, port, ntp_port, nonce, loop.uptime_ms);
    return xo_inet_time(&inet, mac, lease->address, lease->mask, lease->router, lease->dns, NET_TIME_NAME, id, port,
                        ntp_port, nonce, loop.uptime_ms);
}

/* Each turn of the loop: Internet opened at power-on when wanted, then the time asked and kept. */
static void net_time_turn(void) {
    char line[XO_NETLOG_WIDTH];
    u32 lease = (loop.net_link && wired_dhcp.address) || (xo_wifi_online() && xo_wifi_dhcp()->address);
    if (!net_time.boot_done && settings_read() && loop.wifi_auto_done) {
        if (!xo_menu_net_boot()) {
            net_time.boot_done = 1;
            xo_netlog_line("INTERNET : FERME AU DEMARRAGE (REGLAGES, RESEAU)");
        } else if (lease) {
            net_time.boot_done = net_time.wanted = 1;
            if (!inet.open) {
                xo_inet_open(&inet);
                inet_route = 0;
                xo_netlog_line("INTERNET : OUVERT AU DEMARRAGE (REGLAGES, RESEAU)");
            }
        } else if (loop.uptime_ms >= 60000u) {
            net_time.boot_done = 1;             /* No way out with an address: nothing to open. */
            xo_netlog_line("INTERNET : PAS OUVERT AU DEMARRAGE, NI CABLE NI WIFI AVEC UNE ADRESSE");
        }
    }
    if (net_time.running) {
        if (!inet.open || !inet.timing) {       /* Closed, or the way out taken for another lookup meanwhile. */
            net_time.running = 0;
        } else if (inet.state == XO_INET_DONE) {
            net_time.running = 0;
            if (inet.result == XO_INET_TIME && inet.seconds > XO_NTP_UNIX + XO_SMC_CLOCK_BASE) {
                struct xo_date d;
                u32 unix = inet.seconds - XO_NTP_UNIX + (inet.took_ms >= 1000u ? 1u : 0u);
                net_time.known = 1;
                net_time.wanted = 0;
                net_time.at_zero = unix - loop.uptime_ms / 1000u;
                net_time.took_ms = inet.took_ms;
                xo_date_from_seconds(unix, &d);
                u32 n = put(line, 0, "HORLOGE : PRISE SUR INTERNET, ");
                n = put_dec(line, n, d.day);
                n = put(line, n, "/");
                n = put_dec(line, n, d.month);
                n = put(line, n, "/");
                n = put_dec(line, n, d.year);
                n = put(line, n, " ");
                n = put(line, n, d.hour < 10u ? "0" : "");
                n = put_dec(line, n, d.hour);
                n = put(line, n, d.minute < 10u ? ":0" : ":");
                n = put_dec(line, n, d.minute);
                n = put(line, n, " TEMPS UNIVERSEL, EN ");
                n = put_dec(line, n, inet.took_ms);
                put(line, n, " MS");
            } else {
                u32 n = put(line, 0, "HORLOGE : PAS D'HEURE PAR INTERNET : ");
                put(line, n, inet_reason(inet.result));
            }
            xo_netlog_line(line);
            publish();
        }
        return;
    }
    if (!net_time.wanted || !inet.open || !lease || net_time.tries >= 3u
        || (inet.state != XO_INET_IDLE && inet.state != XO_INET_DONE)
        || (net_time.tries && loop.uptime_ms - net_time.tried_at < 60000u))
        return;
    net_time.tries++;
    net_time.tried_at = loop.uptime_ms;
    net_time.running = net_time_start() == XO_INET_PENDING;
    if (!net_time.running) {
        u32 n = put(line, 0, "HORLOGE : PAS D'HEURE PAR INTERNET : ");
        put(line, n, inet_reason(inet.result));
        xo_netlog_line(line);
    }
}

/* Network turn: cable state once per second, then a few frames each way. */
static void nas_beat(void);
static void wifi_fast_beat(void);           /* V1.41.1. */

static void network(void) {
    static u8 incoming[XO_ENET_BUFFER], outgoing[XO_ENET_BUFFER];
    struct xo_net_command command;
    u32 wired = xo_enet_started();
    if (loop.uptime_ms - loop.net_checked >= 1000u) {
        loop.net_checked = loop.uptime_ms;
        u32 link = wired ? xo_enet_link() : 0;
        if (link != loop.net_link) {
            loop.net_link = link;
            xo_netlog_line(link ? "RESEAU : CABLE BRANCHE" : "RESEAU : CABLE DEBRANCHE");
            if (link) wired_lease_start();          /* The home router asked for an address (M101). */
            else xo_dhcp_stop(&wired_dhcp);
            loop.net_up = link != 0;                /* V1.41.2. */
            loop.net_up_at = loop.uptime_ms;
        }
        xo_wifi_watch();
        if ((link || xo_wifi_online()) && ++loop.net_beats % 5u == 0u) {     /* Proof of life every 5 s. */
            char line[XO_NETLOG_WIDTH];
            log_number(line, "VIVANT ", loop.uptime_ms / 1000u, xo_wifi_online() ? " S WIFI" : " S");
            xo_netlog_line(line);
            nas_beat();                         /* V1.38.0: while the network drive is read. */
            wifi_fast_beat();                   /* V1.41.1. */
            if (irq_active) {                   /* The timer interrupt, as long as it runs. */
                log_number(line, "MINUTERIE : INTERRUPTIONS ", xo_irq_ticks(0),
                           xo_irq_stopped(0) ? " (ARRETEE)" : "");
                xo_netlog_line(line);
            }
            if (!loop.clock_logged) {           /* Once: what time the console thinks it is. */
                loop.clock_logged = 1;
                clock_log();
            }
            if (loop.net_beats % 30u == 0u) {   /* Every half minute: how warm, and who sleeps. */
                u32 degrees[4], asleep = 0;
                for (u32 t = 1; t < XO_SMP_THREADS; ++t) asleep += xo_smp_asleep(t);
                if (!xo_smc_sensors(degrees)) {
                    u32 n = put(line, 0, "TEMPERATURES : ");
                    for (u32 i = 0; i < 4u; ++i) {
                        char digits[4] = {(char)('0' + degrees[i] / 100u % 10u), (char)('0' + degrees[i] / 10u % 10u),
                                          (char)('0' + degrees[i] % 10u), 0};
                        n = put(line, n, digits + (degrees[i] < 100u ? 1 : 0));
                        n = put(line, n, " ");
                    }
                    n = put(line, n, "FILS ENDORMIS ");
                    n = put_hex(line, n, asleep, 1);
                    n = put(line, n, " FIL 0 REVEILS ");
                    n = put_hex(line, n, xo_irq_wakes(0), 8);
                    n = put(line, n, " SECOURS ");
                    put_hex(line, n, main_rescues, 4);
                    xo_netlog_line(line);
                }
            }
        }
    }
    wired = wired && loop.net_link;
    if (wired) {                                    /* The cable's lease (M101): its clock. */
        u32 size = xo_dhcp_step(&wired_dhcp, xo_enet_mac(), loop.uptime_ms, 0, 0, outgoing, sizeof(outgoing));
        if (size) xo_enet_send(outgoing, size);
    }
    for (u32 i = 0; wired && i < 4u; ++i) {
        u32 length = xo_enet_receive(incoming, sizeof(incoming));
        if (!length) break;
        u32 size = xo_dhcp_step(&wired_dhcp, xo_enet_mac(), loop.uptime_ms, incoming, length, outgoing,
                                sizeof(outgoing));
        if (size) xo_enet_send(outgoing, size);
        u32 reply = xo_net_input(incoming, length, outgoing, sizeof(outgoing), &command);
        if (reply) xo_enet_send(outgoing, reply);
        if (command.length) remote_command(&command);
        if (inet_route == 1u)                       /* The way out's (M103). */
            inet_send(xo_inet_step(&inet, loop.uptime_ms, incoming, length, inet_out, sizeof(inet_out)));
        if (socks_route == 1u) xo_socks_step(&socks, loop.uptime_ms, incoming, length, 0, 0);     /* V1.21.0. */
        if (nas_route == 1u && nas_net_memory) xo_socks_step(&nas_net, loop.uptime_ms, incoming, length, 0, 0);
        entropy_stir(length, 1u);
    }
    socks_turn();
    nas_turn();                                     /* V1.36.0. */
    wired_lease_said();
    /* The way out's clock (M103), and the end of a lookup told once. */
    inet_send(xo_inet_step(&inet, loop.uptime_ms, 0, 0, inet_out, sizeof(inet_out)));
    if (inet.state == XO_INET_DONE && !inet_said) {
        inet_said = 1;
        inet_redraw = 1;
        inet_tell();
    }
    /* The Wi-Fi link, when it is up: its lease (M101), then its frames, without waiting. V1.43.0: every frame
     * that came, eight at most a turn (one until now: while a program kept this thread busy, the module's six
     * reads filled and it lost what followed), then what they call for sent at once (acknowledgements). */
    xo_wifi_lease(loop.uptime_ms);
    u32 taken = 0;
    for (; taken < 8u; ++taken) {
        xo_wifi_service(&command);
        if (command.length) remote_command(&command);
        if (!xo_wifi_took() || !xo_wifi_online()) break;
    }
    if (taken) {
        socks_turn();
        nas_turn();
    }
    /* V1.43.0: room for the frames kept while a transfer waits: a whole window of the network drive (48
     * frames) and more, taken once from the distributor and lent for good; the driver's own twelve until then. */
    if (!wifi_room_lent && xo_wifi_online() && xo_heap_is_open()) {
        if (!wifi_room) wifi_room = (u8 *)xo_heap_take(WIFI_ROOM_BYTES, XO_OWNER_KERNEL);
        if (wifi_room && xo_usb_wifi_room(wifi_room, WIFI_ROOM_BYTES)) wifi_room_lent = 1;
    }
    /* Lines wait for a way out (M101: a Wi-Fi link asking for an address is none). */
    if (!wired && !(xo_wifi_online() && xo_wifi_dhcp()->address)) return;
    /* V1.41.2: the cable just plugged in: the first lines sent at once were lost on the way (seen on the
     * console: five in a row, the unexpected interrupt's number among them). Two seconds for the way to settle. */
    if (loop.net_up && loop.uptime_ms - loop.net_up_at < 2000u) return;
    loop.net_up = 0;
    /* One log line every 25 ms at most. Sent as fast as possible, answers of
     * more than a few lines lost their tail on the way to the PC (seen with
     * M15 through a home router and the PC's Wi-Fi). */
    if (loop.uptime_ms - loop.net_line_at >= 25u) {
        /* Each line twice: straight to the machine that commands, when
         * there is one, and as a broadcast for anyone listening. */
        u32 length = wired ? xo_netlog_direct(outgoing, sizeof(outgoing)) : 0;
        /* V1.41.3: nobody commands: the broadcast twice (about one line in ten was lost on the way to the PC;
         * scripts/netlog.py drops the copy). */
        if (wired && !length) length = xo_netlog_peek(outgoing, sizeof(outgoing));
        if (length) xo_enet_send(outgoing, length);
        xo_wifi_log();                                   /* The same line over the Wi-Fi link. */
        length = xo_netlog_take(outgoing, sizeof(outgoing));
        if (length) {
            if (wired) xo_enet_send(outgoing, length);
            loop.net_line_at = loop.uptime_ms;
        }
    }
}

static void clock(void) {
    u32 now = timebase_low();
    loop.time_rest += now - loop.last_time;
    loop.last_time = now;
    loop.uptime_ms += loop.time_rest / (XO_TIMEBASE_HZ / 1000u);
    loop.time_rest %= XO_TIMEBASE_HZ / 1000u;
}

/* The clock and the wired network only: no pad, no menu, no USB polling. */
void xo_wifi_tick(void) {
    clock();
    network();
}

/* ---- V1.36.0: the network drive (include/nas.h, docs/LECTEUR-RESEAU.md) ----
 * The user's "je souhaite que tu crée un module pour lire les lecteurs réseau, NAS, etc." (9 December 2026),
 * then "SMB" and "garder sur la clé". Read only. Its connection waits by turning the clock and the network,
 * as the Wi-Fi does (xo_wifi_tick): the browser's page, and a program's document (programs' calls come to
 * this thread, kernel/appcall), wait for it. The journal never names the drive, its share, its user nor its
 * files; what NAS.SAV holds is never shown, logged or sent. */
static struct xo_nas nas;
static u8 *nas_memory;
static u32 nas_started, nas_connect_state, nas_told = 0xffffffffu;

static void nas_wipe(void *at, u32 bytes) {
    volatile u8 *p = (volatile u8 *)at;
    for (u32 i = 0; i < bytes; ++i) p[i] = 0;
}

/* "a.b.c.d": 1, with the address. */
static u32 nas_dotted(const char *text, u32 *address) {
    u32 value = 0, parts = 0, digits = 0, part = 0;
    for (u32 i = 0; i < 16u; ++i) {
        char c = text[i];
        if (c >= '0' && c <= '9') {
            part = part * 10u + (u32)(c - '0');
            if (++digits > 3u || part > 255u) return 0;
        } else if (c == '.' || !c) {
            if (!digits || ++parts > 4u) return 0;
            value = (value << 8) | part;
            part = digits = 0;
            if (!c) {
                *address = value;
                return parts == 4u;
            }
        } else {
            return 0;
        }
    }
    return 0;
}

static u32 nas_io_send(void *self, const u8 *data, u32 bytes) {
    (void)self;
    return xo_sock_send(&nas_net, NAS_OWNER, nas_sock, data, bytes);
}
static u32 nas_io_receive(void *self, u8 *out, u32 capacity) {
    (void)self;
    return xo_sock_receive(&nas_net, NAS_OWNER, nas_sock, out, capacity);
}
static u32 nas_io_pump(void *self) {
    (void)self;
    clock();
    network();
    return xo_sock_state(&nas_net, NAS_OWNER, nas_sock) == XO_NET_OPEN;
}
static u32 nas_io_now(void *self) {
    (void)self;
    return loop.uptime_ms;
}

/* The way to the drive: the cable, else the Wi-Fi with a lease; its frames to the drive itself when it is on
 * the same network, else to the router. 0: none. */
static u32 nas_way(u32 address) {
    u32 wired = loop.net_link && wired_dhcp.address, wireless = xo_wifi_online() && xo_wifi_dhcp()->address;
    const struct xo_dhcp_client *lease = wired ? &wired_dhcp : wireless ? xo_wifi_dhcp() : 0;
    nas_route = wired ? 1u : wireless ? 2u : 0u;
    if (!lease) {
        xo_socks_route(&nas_net, 0, 0, 0, 0, 0);
        return 0;
    }
    u32 hop = (address & lease->mask) == (lease->address & lease->mask) ? address : lease->router;
    xo_socks_route(&nas_net, wired ? xo_enet_mac() : xo_wifi_mac(), lease->address, lease->mask, hop, 0);
    return hop != 0;
}

static u32 nas_link_connect(void *self, const char *address) {
    u8 random[16];
    u32 peer = 0;
    (void)self;
    nas_connect_state = XO_NET_NONE;
    if (!nas_dotted(address, &peer)) return 0;
    if (!nas_net_memory) {
        if (!xo_heap_is_open()) return 0;
        nas_net_memory = (u8 *)xo_heap_take(XO_SOCK_MEMORY, XO_OWNER_KERNEL);
        if (!nas_net_memory) return 0;
        xo_socks_init(&nas_net, nas_net_memory);
        xo_socks_home(&nas_net);                /* The home network only, by its address. */
        xo_socks_switch(&nas_net, 1);
    }
    if (nas_sock) xo_sock_close(&nas_net, NAS_OWNER, nas_sock, loop.uptime_ms);
    nas_sock = 0;
    if (!nas_way(peer)) return 0;
    entropy_take(random, sizeof(random));
    nas_sock = xo_sock_open(&nas_net, NAS_OWNER, address, XO_SMB_PORT, random, loop.uptime_ms);
    nas_wipe(random, sizeof(random));
    u32 since = loop.uptime_ms, state = XO_NET_NONE;
    while (nas_sock) {
        state = xo_sock_state(&nas_net, NAS_OWNER, nas_sock);
        if ((state != XO_NET_FINDING && state != XO_NET_CONNECTING) || loop.uptime_ms - since > NAS_CONNECT_MS) break;
        clock();
        network();
    }
    nas_connect_state = state;
    return state == XO_NET_OPEN;
}

/* V1.40.1: what the drive's connection was waiting for when it is let go (numbers only, never a name): taken
 * up again after a read that got no answer, or closed. */
static void nas_tell_connection(void) {
    struct xo_sock_view v;
    char line[XO_NETLOG_WIDTH];
    if (!nas_sock || !xo_sock_view(&nas_net, NAS_OWNER, nas_sock, loop.uptime_ms, &v)) return;
    u32 n = put(line, 0, "LECTEUR RESEAU : CONNEXION LACHEE, ");
    if (v.quiet_ms == 0xffffffffu) {
        n = put(line, n, "RIEN RECU");
    } else {
        n = put(line, n, "RIEN RECU DEPUIS ");
        n = put_dec(line, n, v.quiet_ms);
        n = put(line, n, " MS");
    }
    n = put(line, n, ", AVANCE DEMANDEE ");
    put(line, n, nas.smb.pending ? "OUI" : "NON");
    xo_netlog_line(line);
    /* At most 13 + 6 + 11 + 5 + 4 + 5 + 16 + 6 + 8 + 1 + 9 + 10 = 94 characters. */
    n = put(line, 0, "TCP : A LIRE ");
    n = put_dec(line, n, v.unread);
    n = put(line, n, ", FENETRES ");
    n = put_dec(line, n, v.room_said);
    n = put(line, n, " ET ");
    n = put_dec(line, n, v.peer_window);
    n = put(line, n, ", NON ACQUITTES ");
    n = put_dec(line, n, v.unacked);
    n = put(line, n, ", TROUS ");
    n = put_dec(line, n, v.ahead);
    n = put(line, n, ", ESSAIS ");
    put_dec(line, n, v.tries);
    xo_netlog_line(line);
}

static void nas_link_hang_up(void *self) {
    (void)self;
    nas_tell_connection();                      /* V1.40.1. */
    if (nas_sock) xo_sock_close(&nas_net, NAS_OWNER, nas_sock, loop.uptime_ms);
    nas_sock = 0;
}

static void nas_link_random(void *self, u8 *out, u32 bytes) {
    (void)self;
    entropy_take(out, bytes);
}

/* (high:low) *= k, k under 65536: no 64-bit multiplication asked of the compiler's library. */
static void nas_times(u32 *high, u32 *low, u32 k) {
    u32 a = (*low & 0xffffu) * k, b = (*low >> 16) * k, sum = a + (b << 16);
    *high = *high * k + (b >> 16) + (sum < a);
    *low = sum;
}

/* The time Windows' way: (seconds since 1970 + 11 644 473 600) * 10 000 000, little end first. Used only when
 * the drive does not give its own. */
static void nas_link_filetime(void *self, u8 out[8]) {
    u32 low = api_clock_utc() + 3054539008u, high = 2u;       /* 11 644 473 600 = 2 * 2^32 + 3 054 539 008. */
    (void)self;
    if (low < 3054539008u) high += 1u;
    nas_times(&high, &low, 10000u);
    nas_times(&high, &low, 1000u);
    for (u32 i = 0; i < 4u; ++i) {
        out[i] = (u8)(low >> (8u * i));
        out[4u + i] = (u8)(high >> (8u * i));
    }
}

static void nas_start(void) {
    static const struct xo_smb_io io = {0, nas_io_send, nas_io_receive, nas_io_pump, nas_io_now};
    static const struct xo_nas_link link = {0, nas_link_connect, nas_link_hang_up, nas_link_random,
                                            nas_link_filetime};
    if (nas_started) return;
    xo_nas_init(&nas, 0, &io, &link);           /* Its memory when it is first opened. */
    nas_started = 1;
}

static const char *nas_reason(u32 result) {
    switch (result) {
    case XO_SMB_NO_ANSWER:
        return nas_connect_state == XO_NET_NO_WAY ? "PAS DE CHEMIN VERS LE NAS (NI CABLE NI WIFI)"
               : nas_connect_state == XO_NET_OPEN || nas_connect_state == XO_NET_NONE ? "LE NAS NE REPOND PLUS"
               : "LE NAS NE REPOND PAS SUR LE PORT 445";
    case XO_SMB_CLOSED: return "CONNEXION COUPEE";
    case XO_SMB_DENIED: return "UTILISATEUR OU MOT DE PASSE REFUSE";
    case XO_SMB_NO_SHARE: return "DOSSIER PARTAGE INCONNU";
    case XO_SMB_NO_DIALECT: return "NI SMB 2.0.2 NI SMB 2.1";
    case XO_SMB_NO_ACCESS: return "ACCES REFUSE";
    case XO_SMB_SIGNATURE: return "SIGNATURE INCORRECTE";
    case XO_SMB_BAD_ANSWER: return "REPONSE INATTENDUE";
    default: return "REFUS INATTENDU";
    }
}

/* The journal: each change of the drive's state, once (never its name, its share, its user). V1.38.0: the
 * server's number; nothing while none is reached (the top shows the servers). */
static u32 nas_told_server = 0xffffffffu;
static void nas_tell(u32 result) {
    char line[96];
    if (!result && !nas.connected) return;
    if (result == nas_told && (result || nas.at == nas_told_server)) return;
    nas_told = result;
    nas_told_server = nas.connected ? nas.at : 0xffffffffu;
    if (result) {
        u32 n = put(line, 0, "LECTEUR RESEAU : ECHEC, ");
        n = put(line, n, nas_reason(result));
        n = put(line, n, " (CODE ");
        n = put_hex(line, n, result, 2);
        put(line, n, ")");
    } else {
        u32 n = put(line, 0, "LECTEUR RESEAU ");
        n = put_dec(line, n, nas.at + 1u);
        n = put(line, n, " : CONNECTE EN SMB ");
        n = put(line, n, xo_nas_dialect(&nas) == 0x0210u ? "2.1" : "2.0.2");
        put(line, n, xo_nas_guest(&nas) ? ", EN INVITE" : ", MESSAGES SIGNES");
    }
    xo_netlog_line(line);
}

/* V1.38.0: every 5 s while the drive is read, how much and how (never what): the bytes given to the browser
 * or a program, the blocks asked and waited for, those that had come ahead, the time spent waiting; by the
 * Wi-Fi, its frames in and the drive's out with the time their sending took. */
/* V1.41.1: what the Wi-Fi module did at high speed in 5 s, when there is something to say beyond its frames. */
/* V1.45.0 (lot 2, the review's W2): the fast controller's transfers that met a transmission error (no valid
 * answer: the controller asks again by itself, without end, and nothing ever told). Said when there were any. */
static void usb_fast_beat(void) {
    static u32 seen;
    char line[XO_NETLOG_WIDTH];
    u32 flawed = xo_ehci_flawed(), fresh = flawed - seen;
    seen = flawed;
    if (!fresh) return;
    u32 n = put(line, 0, "USB RAPIDE 5S : ");
    n = put_dec(line, n, fresh);
    put(line, n, fresh == 1u ? " TRANSFERT AVEC ERREUR DE TRANSMISSION" : " TRANSFERTS AVEC ERREUR DE TRANSMISSION");
    xo_netlog_line(line);
}

static void wifi_fast_beat(void) {
    struct xo_usb_wifi_stats s;
    char line[XO_NETLOG_WIDTH];
    usb_fast_beat();
    xo_usb_wifi_take_stats(&s);
    if (!(s.too_big || s.restarts || s.recovered)) return;
    u32 n = put(line, 0, "WIFI RAPIDE 5S : ");
    n = put_dec(line, n, s.too_big);
    n = put(line, n, " TROP GRANDES, FILE RELANCEE ");
    n = put_dec(line, n, s.restarts);
    n = put(line, n, ", VOIES REPRISES ");             /* V1.41.3. */
    put_dec(line, n, s.recovered);
    xo_netlog_line(line);
}

static void nas_beat(void) {
    struct xo_nas_stats st;
    char line[XO_NETLOG_WIDTH];
    struct xo_socks_stats tcp;
    xo_nas_take_stats(&nas, &st);
    xo_socks_take_stats(&nas_net, &tcp);        /* V1.40.0: taken each time, said when there is something. */
    u32 frames = wifi_in_frames, bytes = wifi_in_bytes, sent = nas_out_frames, ticks = nas_out_ticks;
    wifi_in_frames = wifi_in_bytes = nas_out_frames = nas_out_ticks = 0;
    if (tcp.ahead || tcp.again || tcp.resent || tcp.full || tcp.shut) {
        u32 t = put(line, 0, "TCP 5S : ");
        t = put_dec(line, t, tcp.ahead);
        t = put(line, t, " HORS D'ORDRE, ");
        t = put_dec(line, t, tcp.again);
        t = put(line, t, " EN DOUBLE, ");
        t = put_dec(line, t, tcp.resent);
        t = put(line, t, " RENVOYES, ANNEAU PLEIN ");
        t = put_dec(line, t, tcp.full);
        t = put(line, t, ", FENETRE FERMEE ");
        put_dec(line, t, tcp.shut);
        xo_netlog_line(line);
    }
    if (tcp.probes || tcp.said_again) {         /* V1.42.0: the drive asked whether our window had opened. */
        u32 t = put(line, 0, "TCP 5S : ");
        t = put_dec(line, t, tcp.probes);
        t = put(line, t, " SONDES REPONDUES, FENETRE REDITE ");
        put_dec(line, t, tcp.said_again);
        xo_netlog_line(line);
    }
    if (tcp.ahead || tcp.sacked) {              /* V1.44.0: the gaps told to the drive stretch by stretch, or not. */
        u32 t = put(line, 0, "TCP 5S : ");
        t = put_dec(line, t, tcp.sacked);
        put(line, t, tcp.sacked == 1u ? " ACCUSE SELECTIF" : " ACCUSES SELECTIFS");
        xo_netlog_line(line);
    }
    if (st.longest_ms >= 1000u || st.dropped) {
        u32 t = put(line, 0, "LECTEUR RESEAU 5S : PIRE ATTENTE ");
        t = put_dec(line, t, st.longest_ms);
        t = put(line, t, " MS, ");
        t = put_dec(line, t, st.dropped);
        put(line, t, st.dropped == 1u ? " BLOC D'AVANCE LACHE" : " BLOCS D'AVANCE LACHES");
        xo_netlog_line(line);
    }
    if (!st.bytes) return;
    u32 n = put(line, 0, "LECTEUR RESEAU 5S : ");
    n = put_dec(line, n, st.bytes / 1024u);
    n = put(line, n, " KO, ");
    n = put_dec(line, n, st.asked);
    n = put(line, n, " BLOCS DEMANDES, ");
    n = put_dec(line, n, st.ahead);
    n = put(line, n, " VENUS D'AVANCE, ATTENTE ");
    n = put_dec(line, n, st.wait_ms);
    put(line, n, " MS");
    xo_netlog_line(line);
    if (nas_route != 2u) return;
    n = put(line, 0, "WIFI 5S : ");
    n = put_dec(line, n, frames);
    n = put(line, n, " TRAMES RECUES (");
    n = put_dec(line, n, bytes / 1024u);
    n = put(line, n, " KO), ");
    n = put_dec(line, n, sent);
    n = put(line, n, " ENVOYEES EN ");
    n = put_dec(line, n, ticks / (XO_TIMEBASE_HZ / 1000u));
    put(line, n, " MS");
    xo_netlog_line(line);
    /* V1.43.0: what waited and what was refused, always written beside the line above (zeros are news too).
     * The longest send, the sends that failed, the times every armed read was full, the frames taken while a
     * transfer waited: 21 + 5 + 16 + 10 and four numbers, 92 characters at most. Then the frames cut short
     * (not whole for the module's own header, or for their IP header) and the wrong checksums: 25 + 17 and two
     * numbers. */
    struct xo_usb_wifi_stats usb;
    xo_usb_wifi_take_stats(&usb);
    u32 broken = xo_wifi_broken();
    if (broken < wifi_broken_seen) wifi_broken_seen = 0;        /* The link came up again: counted from zero. */
    u32 cut = broken - wifi_broken_seen + wifi_in_short;
    wifi_broken_seen = broken;
    n = put(line, 0, "WIFI 5S : PIRE ENVOI ");
    n = put_dec(line, n, nas_out_worst / (XO_TIMEBASE_HZ / 1000u));
    n = put(line, n, " MS, ");
    n = put_dec(line, n, nas_out_failed);
    n = put(line, n, " RATES, PLEINES ");
    n = put_dec(line, n, usb.full);
    n = put(line, n, ", GARDEES ");
    put_dec(line, n, usb.kept);
    xo_netlog_line(line);
    n = put(line, 0, "WIFI 5S : TRAMES COURTES ");
    n = put_dec(line, n, cut);
    n = put(line, n, ", SOMMES FAUSSES ");
    put_dec(line, n, wifi_in_sums);
    xo_netlog_line(line);
    nas_out_worst = nas_out_failed = wifi_in_short = wifi_in_sums = 0;
    if (usb.too_big || usb.restarts || usb.recovered) {         /* What wifi_fast_beat would have said. */
        n = put(line, 0, "WIFI RAPIDE 5S : ");
        n = put_dec(line, n, usb.too_big);
        n = put(line, n, " TROP GRANDES, FILE RELANCEE ");
        n = put_dec(line, n, usb.restarts);
        n = put(line, n, ", VOIES REPRISES ");
        put_dec(line, n, usb.recovered);
        xo_netlog_line(line);
    }
}

static u32 nas_memory_ready(void) {
    if (nas_memory) return 1;
    if (!xo_heap_is_open()) return 0;
    nas_memory = (u8 *)xo_heap_take(XO_NAS_MEMORY, XO_OWNER_KERNEL);
    if (nas_memory) xo_nas_attach(&nas, nas_memory);
    return nas_memory != 0;
}

/* disk.c's: the drive's volume, signed in when needed. */
static struct xo_fat *nas_volume_get(u32 *problem) {
    nas_start();
    if (!xo_nas_ready(&nas)) {
        if (problem) *problem = XO_DISK_NO_NAS;
        return 0;
    }
    if (!nas_memory_ready()) {
        if (problem) *problem = XO_DISK_NAS_PROBLEM + XO_SMB_TOO_BIG;
        return 0;
    }
    u32 result = xo_nas_connect(&nas);
    nas_tell(result);
    if (problem) *problem = result ? XO_DISK_NAS_PROBLEM + result : 0u;
    return result ? 0 : xo_nas_volume(&nas);
}

static u32 nas_why(void) {
    u32 result = xo_nas_result(&nas);
    nas_tell(result);                           /* V1.38.0: a server opened from the top, or refused. */
    return result;
}

/* V1.38.0: the server the page shows. */
static void nas_menu(void) {
    u32 slot = xo_menu_nas_slot();
    const struct xo_nas_server *s = xo_nas_server(&nas, slot);
    xo_menu_set_nas(s->address, s->share, s->user, xo_nas_secret_kept(&nas, slot), xo_nas_server_ready(&nas, slot),
                    xo_nas_ready(&nas));
}

/* At power-on, with REGLAGES.SAV: what NAS.SAV holds (never shown). */
static void nas_load(void) {
    u8 data[XO_SAVE_MAX];
    u32 problem = 0, length = 0;
    nas_start();
    xo_disk_set_nas(nas_volume_get, nas_why);
    struct xo_fat *fs = xo_disk_volume(&problem);
    u32 code = fs ? xo_save_read(fs, saves_folder(fs, "NAS.SAV"), "NAS.SAV", data, sizeof(data), &length) : XO_SAVE_ABSENT;
    u32 loaded = code == XO_SAVE_OK && xo_nas_load(&nas, data, length), servers = 0;
    nas_wipe(data, sizeof(data));
    for (u32 i = 0; i < XO_NAS_SERVERS; ++i) servers += xo_nas_server_ready(&nas, i);
    if (loaded && servers) {                    /* V1.38.0: how many, never which. */
        char line[XO_NETLOG_WIDTH];
        log_number(line, "LECTEUR RESEAU : ", servers, servers > 1u ? " SERVEURS REGLES SUR LA CLE (NAS.SAV)"
                                                                    : " SERVEUR REGLE SUR LA CLE (NAS.SAV)");
        xo_netlog_line(line);
    } else {
        xo_netlog_line(loaded ? "LECTEUR RESEAU : AUCUN (NAS.SAV)"
                       : code == XO_SAVE_OK || code == XO_SAVE_EMPTY ? "LECTEUR RESEAU : AUCUN (NAS.SAV VIDE)"
                       : "LECTEUR RESEAU : PAS DE NAS.SAV SUR LA CLE");
    }
    nas_menu();
}

/* Into NAS.SAV, where the key has one (written in place, never created: docs/SAUVEGARDE.md). */
static void nas_save(void) {
    u8 data[XO_NAS_SAVE_BYTES];
    u32 problem = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    u32 length = xo_nas_save(&nas, data);
    u32 code = fs ? xo_save_write(fs, saves_folder(fs, "NAS.SAV"), "NAS.SAV", data, length, xo_disk_write) : XO_SAVE_ABSENT;
    nas_wipe(data, sizeof(data));
    xo_netlog_line(code == XO_SAVE_OK ? "LECTEUR RESEAU : GARDE SUR LA CLE (NAS.SAV)"
                   : code == XO_SAVE_ABSENT ? "LECTEUR RESEAU : PAS DE NAS.SAV, GARDE POUR CETTE SESSION"
                                            : "LECTEUR RESEAU : NON GARDE (ERREUR DE LA CLE)");
#ifndef XO_CRASH_TEST
    xo_shell_note(code == XO_SAVE_OK ? "Lecteur r\xe9seau gard\xe9 sur la cl\xe9"
                  : code == XO_SAVE_ABSENT ? "Lecteur r\xe9seau gard\xe9 pour cette session"
                                           : "Lecteur r\xe9seau non gard\xe9 : erreur de la cl\xe9",
                  code == XO_SAVE_OK ? XO_ICON_CHECK : XO_ICON_ALERT, loop.uptime_ms);
#endif
}

static void nas_note(const char *said) {
#ifndef XO_CRASH_TEST
    xo_shell_note(said, XO_ICON_ALERT, loop.uptime_ms);
#else
    (void)said;
#endif
}

/* What was typed in Réglages › Réseau › Lecteur réseau, for the server it shows (V1.38.0). The password is
 * turned into NTOWFv2 at once, then erased; a new user name needs it again (NTOWFv2 holds the name). */
static void nas_answer(void) {
    char text[XO_KEYBOARD_MAX + 1u], address[XO_NAS_ADDRESS], share[XO_NAS_TEXT], user[XO_NAS_TEXT];
    char said[XO_NETLOG_WIDTH];
    u8 secret[16];
    u32 what = xo_menu_answer(text, sizeof(text)), value = 0, slot = xo_menu_nas_slot();
    nas_start();
    const struct xo_nas_server *was = xo_nas_server(&nas, slot);
    if (loop.remote_until) {                    /* The user's, from his pad: a press sent by the PC changes nothing. */
        nas_wipe(text, sizeof(text));
        xo_netlog_line("LECTEUR RESEAU : REFUSE (APPUI VENU DU PC)");
        return;
    }
    u32 start = 0, end = 0;
    while (text[start] == ' ') ++start;         /* Spaces around it left out. */
    for (end = start; text[end]; ++end) {}
    while (end > start && text[end - 1u] == ' ') --end;
    text[end] = 0;
    const char *typed = text + start;
    for (u32 i = 0; i < XO_NAS_ADDRESS; ++i) address[i] = was->address[i];
    for (u32 i = 0; i < XO_NAS_TEXT; ++i) {
        share[i] = was->share[i];
        user[i] = was->user[i];
    }
    for (u32 i = 0; i < 16u; ++i) secret[i] = was->secret[i];
    if (what == XO_TEXT_NAS_ADDRESS) {
        if (typed[0] && !nas_dotted(typed, &value)) {
            nas_note("Adresse non valable : quatre nombres, comme 192.168.1.20");
            nas_wipe(text, sizeof(text));
            return;
        }
        for (u32 i = 0; i < XO_NAS_ADDRESS; ++i) address[i] = i < end - start ? typed[i] : 0;
    } else if (what == XO_TEXT_NAS_SHARE) {
        while (end > start && (text[end - 1u] == '\\' || text[end - 1u] == '/')) text[--end] = 0;
        for (u32 i = start; i < end; ++i)       /* "\\nas\\Musique" or "Musique": its last name. */
            if (text[i] == '\\' || text[i] == '/') typed = text + i + 1u;
        u32 i = 0;
        for (; typed[i] && i + 1u < XO_NAS_TEXT; ++i) share[i] = typed[i];
        for (; i < XO_NAS_TEXT; ++i) share[i] = 0;
    } else if (what == XO_TEXT_NAS_USER) {
        u32 i = 0;
        for (; typed[i] && i + 1u < XO_NAS_TEXT; ++i) user[i] = typed[i];
        for (; i < XO_NAS_TEXT; ++i) user[i] = 0;
        nas_wipe(secret, sizeof(secret));       /* NTOWFv2 holds the name: the password again. */
        if (user[0] && xo_nas_secret_kept(&nas, slot)) nas_note("Utilisateur chang\xe9 : retapez le mot de passe");
    } else if (what == XO_TEXT_NAS_PASSWORD) {
        if (text[0]) xo_smb_secret(text, user, "", secret);     /* The password as typed, spaces too. */
        else nas_wipe(secret, sizeof(secret));
    } else {
        nas_wipe(text, sizeof(text));
        return;
    }
    nas_wipe(text, sizeof(text));
    xo_nas_set(&nas, slot, address, share, user, secret);
    nas_wipe(secret, sizeof(secret));
    nas_told = 0xffffffffu;
    log_number(said, "LECTEUR RESEAU ", slot + 1u,
               what == XO_TEXT_NAS_ADDRESS ? " : ADRESSE CHANGEE" : what == XO_TEXT_NAS_SHARE ? " : DOSSIER PARTAGE CHANGE"
               : what == XO_TEXT_NAS_USER ? " : UTILISATEUR CHANGE" : " : MOT DE PASSE CHANGE");
    xo_netlog_line(said);
    nas_save();
    nas_menu();
}

static void nas_forget(void) {
    nas_start();
    if (loop.remote_until) {
        xo_netlog_line("LECTEUR RESEAU : REFUSE (APPUI VENU DU PC)");
        return;
    }
    char said[XO_NETLOG_WIDTH];
    u32 slot = xo_menu_nas_slot();              /* V1.38.0: the server the page shows, the others kept. */
    xo_nas_set(&nas, slot, "", "", "", 0);
    nas_told = 0xffffffffu;
    log_number(said, "LECTEUR RESEAU ", slot + 1u, " : OUBLIE");
    xo_netlog_line(said);
    nas_save();
    nas_menu();
}

static void nas_open(void) {
    nas_start();
    xo_nas_focus(&nas, xo_menu_nas_target());   /* V1.38.0: every server, or the one the page shows. */
#ifndef XO_CRASH_TEST
    if (!nas.connected) {                       /* Seen before the wait. */
        xo_shell_note("Connexion au lecteur r\xe9seau...", XO_ICON_NETWORK, loop.uptime_ms);
        publish();
    }
#endif
    xo_files_open_nas();
}

/* One turn of the kernel: clock, status row, USB, pad, menu, network. */
/* ---- V1.42.0: the kernel's own stack, watched (include/stack.h) ----
 * Its mark looked at every turn; how deep it ever went, every 5 s, said when it grew by 1 KiB or more. */
extern u32 __stack_bottom[], __stack_top[];
static u32 stack_broken, stack_looked, stack_told;

/* First thing at power-on: what is under the caller's frame (and a kibibyte more, for this function's own and
 * the one it calls) cleared, the mark written at the bottom. */
static __attribute__((noinline)) void stack_boot(void) {
    u32 here = 0;
    u32 *below = (u32 *)(((u32)&here - 1024u) & ~3u);
    if (below > __stack_bottom + XO_STACK_MARK_WORDS && below < __stack_top) xo_stack_prepare(__stack_bottom, below);
}

static void stack_watch(void) {
    char line[XO_NETLOG_WIDTH];
    if (!stack_broken && !xo_stack_marked(__stack_bottom)) {
        stack_broken = 1;                       /* Said once: what lies under the stack is no longer sure. */
        xo_netlog_line("PILE DU NOYAU : MARQUE ECRASEE, ETEINDRE ET RALLUMER LA CONSOLE");
        if (!loop.app_running) {
            xo_console_color(XO_RED);
            xo_console_puts("PILE DU NOYAU : MARQUE ECRASEE, ETEINDRE ET RALLUMER LA CONSOLE\n");
            xo_console_color(XO_WHITE);
        }
    }
    if (loop.uptime_ms - stack_looked < 5000u) return;
    stack_looked = loop.uptime_ms;
    u32 used = xo_stack_used(__stack_bottom, __stack_top);
    if (used < stack_told + 1024u) return;
    stack_told = used;
    u32 n = put(line, 0, "PILE DU NOYAU : ");
    n = put_dec(line, n, used);
    n = put(line, n, " OCTETS AU PLUS SUR ");
    put_dec(line, n, (u32)__stack_top - (u32)__stack_bottom);
    xo_netlog_line(line);
}

/* ---- V1.45.0 (lot 2): the main loop watched, a helper thread's fault told (include/watch.h) ---- */

/* Thread 1 only, after 30 s without a turn of the main loop: four lines at the top of the picture shown, in
 * the report's colours, written cell by cell (nothing of the text console's state is used: the main loop may
 * be in the middle of it). The journal cannot leave while the main loop stands still. It never says to switch
 * the console off: a long write to the key stands the loop still too (the review of 10 December 2026), and
 * the guard cannot tell busy from stuck. */
static void watch_show(void) {
    struct xo_watch_report r;
    char lines[4][41];
    if (!display) return;
    xo_watch_now(&r);
    for (u32 i = 0; i < 4u; ++i) lines[i][0] = 0;
    put(lines[0], 0, "NOYAU OCCUPE OU BLOQUE DEPUIS 30 S.");
    if (!r.sampled) {
        put(lines[1], 0, "ENDROIT INCONNU (MINUTERIE MUETTE).");
    } else {
        u32 n = put(lines[1], 0, r.user ? "DANS UN PROGRAMME :" : "IL ETAIT EN :");
        for (u32 i = 0; i < r.depth && i < 2u; ++i) {
            n = put(lines[1], n, " ");
            n = put_hex(lines[1], n, r.trace[i], 8);
        }
        n = 0;
        for (u32 i = 2; i < r.depth && i < 6u; ++i) {
            n = put(lines[2], n, i > 2u ? " " : "");
            n = put_hex(lines[2], n, r.trace[i], 8);
        }
    }
    put(lines[3], 0, "S'IL ECRIT SUR UN DISQUE : ATTENDRE.");
    u32 scale = video.width >= 1280u ? 3u : video.width >= 640u ? 2u : 1u;
    u32 left = video.width / 20u, top = video.height / 20u;
    for (u32 row = 0; row < 4u; ++row) {
        u32 ended = 0;
        for (u32 col = 0; col < 40u; ++col) {
            if (!lines[row][col]) ended = 1;
            xo_video_cell(&video, (volatile u32 *)video.base, left + col * XO_CELL_WIDTH * scale,
                          top + row * XO_CELL_HEIGHT * scale, scale, ended ? ' ' : lines[row][col], 0xffffff00u,
                          XO_BACKGROUND_CRASH);
        }
    }
    xo_flush_framebuffer(video.base, video.bytes);
}

/* Thread 1, every turn of its loop that finds no work. */
static void watch_guard(void) {
    if (xenonos_mailbox.stage == 0xeeu) return;     /* The kernel's own thread stopped on a fault: its report has the screen. */
    if (xo_watch_guard(xenonos_mailbox.heartbeat, timebase_low()) == XO_WATCH_SHOW) watch_show();
}

/* The main loop, every turn: what its guard and the helper threads left for it to say. */
static void watch_tell(void) {
    struct xo_watch_report r;
    struct xo_crash_frame f;
    char line[XO_NETLOG_WIDTH];
    u32 more = 0, fault = xo_watch_fault_take(&f, &more);
    if (fault) {
        u32 n = put(line, 0, "FAUTE DU NOYAU SUR UN FIL D'AIDE : ");
        if (fault == 1u) {
            n = put(line, n, "FIL ");
            n = put_dec(line, n, f.pir & 7u);
            n = put(line, n, ", EXCEPTION ");
            n = put_hex(line, n, f.vector, 8);
        } else {
            n = put(line, n, "RAPPORT NON GARDE");
        }
        if (more) {
            n = put(line, n, ", ET ");
            n = put_dec(line, n, more);
            put(line, n, " AUTRES");
        }
        xo_netlog_line(line);
        if (fault == 1u) {
            n = put(line, 0, "FAUTE : ADRESSE ");
            n = put_hex(line, n, f.srr0, 8);
            n = put(line, n, " RETOUR ");
            n = put_hex(line, n, f.lr, 8);
            n = put(line, n, " DONNEE ");
            n = put_hex(line, n, f.dar, 8);
            n = put(line, n, " DSISR ");
            n = put_hex(line, n, f.dsisr, 8);
            n = put(line, n, " ETAT ");
            n = put_hex(line, n, f.srr1, 8);
            n = put(line, n, " PILE ");
            put_hex(line, n, f.r1, 8);
            xo_netlog_line(line);
            xo_smp_gone(f.pir & 7u);            /* It takes no job any more; a program on it is found gone. */
        }
    }
    if (!xo_watch_take(&r)) return;
    u32 n = put(line, 0, "FIL PRINCIPAL : ARRETE ");
    n = put_dec(line, n, r.ms);
    n = put(line, n, " MS");
    if (r.shown) n = put(line, n, ", DIT A L'ECRAN");
    if (r.missed) {
        n = put(line, n, ", ");
        n = put_dec(line, n, r.missed);
        put(line, n, " AUTRES ARRETS NON DITS");
    }
    xo_netlog_line(line);
    if (!r.sampled) {
        xo_netlog_line("FIL PRINCIPAL : ENDROIT INCONNU (MINUTERIE ETEINTE OU INTERRUPTIONS MASQUEES)");
    } else {
        n = put(line, 0, r.user ? "FIL PRINCIPAL : DANS UN PROGRAMME, EN" : "FIL PRINCIPAL : ETAIT EN");
        for (u32 i = 0; i < r.depth && i < XO_WATCH_TRACE; ++i) {
            n = put(line, n, " ");
            n = put_hex(line, n, r.trace[i], 8);
        }
        xo_netlog_line(line);
    }
    if (r.shown) publish();                     /* The picture again, over what the guard wrote. */
}

/* ---- V1.47.0 (lot 5): the hard disk left alone before the console is switched off ----
 * The disk is never told to empty its cache (no such command was ever sent to it): every screen that writes
 * to it says "wait 30 seconds before switching off", and nothing checked it. Switching off from the menu now
 * waits for what is left of those 30 seconds since the last write command, and says so. */
#define HARD_SETTLE_MS 30000u
static u32 hard_seen, hard_wrote, hard_wrote_at;

static void hard_watch(void) {
    u32 writes = xo_disk_hard_writes();
    if (writes == hard_seen) return;
    hard_seen = writes;
    hard_wrote = 1;
    hard_wrote_at = loop.uptime_ms;
}

static void step(void);
static void rumble_watch(void);                 /* V1.85.0. */
static void power_off_wait(void) {
    char line[XO_NETLOG_WIDTH];
    u32 said = 0xffffffffu;
    hard_watch();
    if (!hard_wrote || loop.uptime_ms - hard_wrote_at >= HARD_SETTLE_MS) return;
    log_number(line, "EXTINCTION : ATTENTE DE ", (HARD_SETTLE_MS - (loop.uptime_ms - hard_wrote_at) + 999u) / 1000u,
               " S, LE DISQUE DUR VIENT D'ETRE ECRIT");
    xo_netlog_line(line);
    while (loop.uptime_ms - hard_wrote_at < HARD_SETTLE_MS) {
        u32 left = (HARD_SETTLE_MS - (loop.uptime_ms - hard_wrote_at) + 4999u) / 5000u * 5u;
        if (left != said) {                     /* Every five seconds. */
            said = left;
            xo_console_color(XO_AMBER);
            xo_console_puts("LE DISQUE DUR FINIT D'ECRIRE : EXTINCTION DANS ");
            xo_console_dec(left);
            xo_console_puts(" S AU PLUS\n");
            xo_console_color(XO_WHITE);
            publish();
        }
        step();
        xo_delay_ms(1);
    }
}

static void step(void) {
    xenonos_mailbox.heartbeat++;
    xo_vm_save[0][XO_VM_RECENT] = 0;            /* A new turn: the misses counted against the limit start again. */
    clock();
    stack_watch();                              /* V1.42.0. */
    watch_tell();                               /* V1.45.0. */
    hard_watch();                               /* V1.47.0. */
    rumble_watch();                             /* V1.85.0. */
    u32 now = loop.last_time;
    if (xo_smp_sleep_on()) {
        u32 gone = xo_smp_watch();
        if (gone != lost_shown) {
            char text[XO_NETLOG_WIDTH];
            lost_shown = gone;
            log_number(text, "SOMMEIL : FIL PERDU, MASQUE ", gone, "");
            xo_netlog_line(text);
        }
    }
    if (loop.refresh) {
        xenonos_mailbox.ticks = loop.ticker.count;
        xenonos_mailbox.ticks_fallback = loop.ticker.fallback;
        xo_screen_status(loop.ticker.count, loop.ticker.fallback, effective_pad());
#ifdef XO_CRASH_TEST
        /* Five lines per period: the scrolling is visible before the fault. */
        for (u32 i = 0; i < 5 && loop.ticker.count; ++i) {
            xo_console_puts("LIGNE D'ESSAI ");
            xo_console_dec(loop.ticker.count * 5u + i - 4u);
            xo_console_putc('\n');
        }
        if (loop.ticker.count >= 10) {
            publish();
            xo_crash_test_trap();
        }
#endif
        if (!ui.on) publish();                  /* V1.5.4: the interface draws what changed by itself. */
    }
    __asm__ volatile("sync" ::: "memory");
    smcserve_turn();                            /* Served by interrupt while its switch is on (M78). */
    if (now - loop.last_smc >= XO_TIMEBASE_HZ / 20u) {     /* Buttons, remote control, tray: read only. */
        loop.last_smc = now;
        smc_listen();
    }
    if (loop.usb_running && now - loop.last_poll >= XO_TIMEBASE_HZ / 20u) {
        loop.last_poll = now;
        xo_usb_poll();
        /* V1.5.4: until V1.5.3 an image was asked here, 20 times a second:
         * the interface never came down to its background's pace (the
         * journal: "POURQUOI : DEMANDE 170"), 30 images a second and 40 %
         * of the processor at rest. What the USB changes shows by itself. */
        if (!ui.on) publish();
    }
    if (now - loop.last_pad >= XO_TIMEBASE_HZ / 1000u) {
        loop.last_pad = now;
        u32 event = loop.usb_running ? xo_usb_poll_pad() : 0;
        if (loop.usb_running) event |= xo_usb_poll_more();     /* V1.14.0: players 2 to 4, the mouse, the hub. */
        if (loop.usb_running) keyboard_keys();
        if (loop.remote_until && loop.uptime_ms >= loop.remote_until) {
            loop.remote_until = loop.remote_buttons = 0;    /* Remote press released. */
            loop.remote_changed = 1;
        }
        if (loop.near_until && loop.uptime_ms >= loop.near_until) {
            loop.near_until = loop.near_buttons = 0;        /* V1.23.6: the key is let go. */
            loop.remote_changed = 1;
        }
        if (loop.remote_changed) {
            loop.remote_changed = 0;
            event |= XO_PAD_INPUT;
        }
        /* The real pad decides the "connected" messages and the LED. */
        const struct xo_pad_state *real = xo_usb_pad();
        if (event && real && real->connected != loop.shown_link) {
            loop.shown_link = real->connected;
            if (!loop.app_running) {            /* A program owns the screen. */
                xo_console_color(loop.shown_link ? XO_GREEN : XO_AMBER);
                xo_console_puts(loop.shown_link ? "MANETTE CONNECTEE\n" : "MANETTE ETEINTE\n");
                xo_console_color(XO_WHITE);
            }
            if (loop.shown_link) xo_usb_pad_led();
        }
        if (!real) loop.shown_link = 0;
        if (loop.remote_started) {
            /* A press sent by the PC starts from "released". Without this
             * the menu took it for a button already held whenever no real
             * pad was connected, and after every page (seen on the console
             * with M43B: presses acknowledged, nothing moved). The buttons
             * the real pad is holding stay held. */
            static struct xo_pad_state before;
            u32 linked = real && real->connected;
            loop.remote_started = 0;
            before.connected = 1;
            before.buttons = linked ? real->buttons : 0;
            before.lt = before.rt = 0;
            before.lx = linked ? real->lx : 0;
            before.ly = linked ? real->ly : 0;
            before.rx = before.ry = 0;
            if (!loop.app_running && !loop.working) {
                u32 action = xo_menu_input(&before);
                if (action) loop.action = action;
            }
        }
        const struct xo_pad_state *state = effective_pad();
        if (event && state) {
            /* M125: a button while the screen rests only wakes it. */
            u32 touched = state->connected && ((state->buttons & 0xffffu) || state->lt > 64u || state->rt > 64u);
            u32 woken = touched && ui.resting;
            if (touched) ui.pressed_at = loop.uptime_ms;
            if (woken) {
                ui.resting = 0;
                xo_menu_hold(state);
                ui_draw(1);
            } else if (!loop.app_running && !loop.working) {
                u32 action = xo_menu_input(state);
                menu_sound();                   /* V1.78.0. */
                if (action) loop.action = action;
                if (xo_disk_disc_tried()) disc_report();
            }
            /* Sticks and triggers live on the status row. */
            xo_screen_status(loop.ticker.count, loop.ticker.fallback, state);
            /* V1.5.2: the interface draws only what changed (ui_draw: a page
             * started, the menu moved). Until V1.5.1 every report of the pad,
             * a stick's least move included, forced a whole image: 30 a
             * second, the processor at 40 % doing nothing, and the pad read
             * less often. */
            if (!ui.on) publish();
        }
#ifndef XO_CRASH_TEST
        if (loop.usb_running) pointer_turn();     /* V1.14.0: the mouse. */
        hd_escape_turn();                         /* V1.14.0: LB + RB + B held, back to the 720p. */
#endif
        if (!state && !loop.app_running && !loop.working) xo_menu_input(0);
        /* Way out of a program that does not end: four buttons held. */
        const u32 stop = XO_PAD_BACK | XO_PAD_START | XO_PAD_LB | XO_PAD_RB;
        if (loop.app_running && state && state->connected && (state->buttons & stop) == stop) {
            if (loop.app_remote) {
                loop.app_stop = 1;              /* The program's own thread leaves it. */
            } else if (xo_app_saved_stack) {
                loop.refresh = xo_ticker_step(&loop.ticker, now);
                xo_app_abort(0xffffffffu);
            }
        }
    }
    network();
    ui_draw(0);
    chime_turn();                               /* V1.78.0: the interface's own sounds. */
    weather_turn();                             /* And the weather, when one is due. */
    disc_watch();                               /* V1.79.0: a disc put in the drive. */
    cd_turn();                                  /* V1.80.0: its titles, asked of MusicBrainz. */
    xo_sound_pump();
    if (loop.sound_report && loop.uptime_ms >= loop.sound_report && !loop.app_running) {
        /* Tells apart "controller not consuming" from "nothing audible". */
        u32 after = xo_sound_position();
        loop.sound_report = 0;
        xo_console_color(XO_GREY);
        xo_console_puts("SON : POSITION ");
        xo_console_hex(loop.sound_before);
        xo_console_puts(" PUIS ");
        xo_console_hex(after);
        xo_console_puts(after != loop.sound_before ? " (LE CONTROLEUR LIT)\n" : " (INCHANGEE)\n");
        xo_console_color(XO_WHITE);
        publish();
    }
    loop.refresh = xo_ticker_step(&loop.ticker, now);
}

/* For the Wi-Fi handshake: clocks and counters that an outsider cannot
 * know to the tick, stirred with what earlier calls left. */
void xo_wifi_entropy(u8 out[16]) {
    /* V1.23.4 (the review of 7 December 2026): through the one generator (entropy_take: a hash of the
     * pool, never the pool). Until V1.23.3 this handed out its own words as they were, and the DNS
     * question's number, the ports and the first TCP number of the fetch, and DHCP's number, which the
     * home network sees, came straight from them. */
    entropy_stir(loop.last_pad ^ (loop.last_poll << 7), xenonos_mailbox.heartbeat);
    entropy_take(out, 16);
}

/* ---- Known Wi-Fi networks: the save file WIFI.SAV at the root of the key.
 * It is written through the same guarded path as any save (kernel/save.c):
 * the file must already exist, 512 bytes, blank or a XenonOS save. Its
 * contents are secret (include/wifistore.h): only counts are ever shown. */
static u8 wifi_store[XO_WIFISTORE_BYTES];

static void wifi_store_wipe(void) {
    volatile u8 *p = wifi_store;
    for (u32 i = 0; i < sizeof(wifi_store); ++i) p[i] = 0;
}

/* Returns the volume, with the store's payload and length, or 0. */
static struct xo_fat *wifi_store_read(u32 *length, u32 *code) {
    u32 problem = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    *length = 0;
    *code = XO_SAVE_ABSENT;
    if (!fs) return 0;
    *code = xo_save_read(fs, saves_folder(fs, "WIFI.SAV"), "WIFI.SAV", wifi_store, sizeof(wifi_store), length);
    if (*code == XO_SAVE_EMPTY) *code = XO_SAVE_OK;
    if (*code || *length > sizeof(wifi_store)) {
        if (!*code) *code = XO_SAVE_TOO_LONG;
        return 0;
    }
    return fs;
}

static void wifi_store_report(const char *done, u32 code, u32 count) {
    xo_console_color(code ? XO_AMBER : XO_GREEN);
    if (code) {
        xo_console_puts("WIFI : FICHIER WIFI.SAV INUTILISABLE SUR LA CLE, CODE ");
        xo_console_dec(code);
    } else {
        xo_console_puts(done);
        xo_console_dec(count);
    }
    xo_console_putc('\n');
    xo_console_color(XO_WHITE);
}

static void wifi_remember(void) {
    u8 name[32], key[32];
    u32 name_bytes = 0, length = 0, code = 0;
    if (!xo_wifi_kept(name, &name_bytes, key)) return;      /* Nothing to keep: Y does nothing. */
    struct xo_fat *fs = wifi_store_read(&length, &code);
    if (fs) {
        length = xo_wifistore_put(wifi_store, length, name, name_bytes, key);
        code = length ? xo_save_write(fs, saves_folder(fs, "WIFI.SAV"), "WIFI.SAV", wifi_store, length, xo_disk_write) : XO_SAVE_BAD_ARGUMENT;
    }
    wifi_store_report("WIFI : RESEAU RETENU SUR LA CLE. RESEAUX RETENUS : ", code,
                      xo_wifistore_count(wifi_store, length));
    for (u32 i = 0; i < 32u; ++i) name[i] = key[i] = 0;
    wifi_store_wipe();
}

static void wifi_forget_all(void) {
    u32 length = 0, code = 0;
    struct xo_fat *fs = wifi_store_read(&length, &code);
    if (fs) code = xo_save_write(fs, saves_folder(fs, "WIFI.SAV"), "WIFI.SAV", wifi_store, xo_wifistore_clear(wifi_store), xo_disk_write);
    wifi_store_report("WIFI : RESEAUX OUBLIES. RESEAUX RETENUS : ", code, 0);
    wifi_store_wipe();
}

/* Once per power-on, when the key is readable: if networks are remembered,
 * listen and join the strongest one in range. */
static u32 wifi_reconnect(void) {
    static struct xo_wifi_link link;
    u32 length = 0, code = 0;
    if (!wifi_store_read(&length, &code) || !xo_wifistore_count(wifi_store, length)) {
        wifi_store_wipe();
        return 3;                                           /* No file or nothing remembered: silence. */
    }
    xo_console_color(XO_GREY);
    xo_console_puts("WIFI : RECHERCHE D'UN RESEAU RETENU...\n");
    publish();
    boot_screen_say("CONNEXION AU WIFI");       /* V1.23.9: under the logo at power-on. */
    u32 result = xo_wifi_auto(wifi_store, length, &link);
    wifi_store_wipe();
    xo_console_color(result == 1u ? XO_GREEN : XO_AMBER);
    if (result == 1u) {
        xo_console_puts("WIFI : RECONNECTE, ADRESSE ");
        for (u32 shift = 32; shift;) {
            shift -= 8;
            xo_console_dec((link.address >> shift) & 0xffu);
            if (shift) xo_console_putc('.');
        }
        xo_console_putc('\n');
    } else if (result) {
        xo_console_puts("WIFI : RECONNEXION ECHOUEE, ISSUE ");
        xo_console_dec(link.outcome);
        xo_console_puts(link.outcome ? "\n" : " SANS ADRESSE\n");
    } else {
        xo_console_puts("WIFI : AUCUN RESEAU RETENU A PORTEE\n");
    }
    xo_console_color(XO_WHITE);
    for (u32 i = 0; i < sizeof(link); ++i) ((u8 *)&link)[i] = 0;
    return result;                                          /* 0: none in range, 1: joined, 2: failed (M107). */
}

/* V1.56.0 (the user's "Oui, derrière le menu", 12 December 2026; docs/DEMARRAGE-ANIME.md): at power-on the
 * Wi-Fi is joined again once the menu is there, and the menu lives meanwhile. While the module is waited for at
 * high speed (kernel/usb.c, xo_usb_on_wait), about thirty times a second: the clock, the first pad, the menu's
 * moves, the interface drawn. Only the pad of player 1 and the image: never the Wi-Fi, the key, the network or
 * another device. What a press asks of the kernel (a page, a program, a list from the key) waits in loop.action,
 * as any action, until the Wi-Fi is done; one at a time: the pad is not given to the menu while one waits. */
/* V1.56.1 (the user's trial of V1.56.0: "ça a mis 8 ans à se connecter !!!"): the turn drew the whole interface
 * thirty times a second (its moving background, a breathing halo), each image waited for the screen's blank:
 * thread 0 spent most of the wait drawing, and the Wi-Fi's waits went on that much longer. Now it draws only
 * what changed (ui_quiet): a press, then 0.4 s of its movement; the Wi-Fi's mark twice a second. Its time is
 * counted for the journal, with the reconnection's steps (wifi_mark). */
static u32 wifi_joining, wifi_turn_last, wifi_turns, wifi_turn_ticks, wifi_joined_from, ui_quiet;

static void wifi_mark(u32 step, u32 value) {
    char line[XO_NETLOG_WIDTH];
    u32 n = put(line, 0, step == XO_WIFI_MARK_SCAN_ONE ? "WIFI : CANAL DU POINT RETENU ECOUTE A "
                         : step == XO_WIFI_MARK_SCAN ? "WIFI : RESEAUX LISTES A "
                         : step == XO_WIFI_MARK_JOIN_KEPT ? "WIFI : ESSAI DU POINT RETENU FINI A " : "WIFI : ESSAI DE CONNEXION FINI A ");
    n = put_dec(line, n, (timebase_low() - wifi_joined_from) / (XO_TIMEBASE_HZ / 1000u));
    n = put(line, n, step == XO_WIFI_MARK_SCAN || step == XO_WIFI_MARK_SCAN_ONE ? " MS, RESEAUX " : " MS, ISSUE ");
    n = put_dec(line, n, value);
    n = put(line, n, ", MENU ");
    n = put_dec(line, n, wifi_turn_ticks / (XO_TIMEBASE_HZ / 1000u));
    put(line, n, " MS");
    xo_netlog_line(line);
}

static void wifi_menu_turn(void) {
    if (!wifi_joining || !ui.on || ui.app || loop.app_running) return;
    u32 now = timebase_low();
    if (now - wifi_turn_last < XO_TIMEBASE_HZ / 30u) return;
    wifi_turn_last = now;
    wifi_turns++;
    xenonos_mailbox.heartbeat++;
    clock();
    u32 event = loop.usb_running ? xo_usb_poll_pad() : 0u;
    const struct xo_pad_state *state = effective_pad();
    if (event && state) {
        u32 touched = state->connected && ((state->buttons & 0xffffu) || state->lt > 64u || state->rt > 64u);
        if (touched) ui.pressed_at = loop.uptime_ms;
        if (!loop.action) {
            u32 action = xo_menu_input(state);
            menu_sound();                       /* V1.78.0. */
            if (action) loop.action = action;
        }
    }
    ui_quiet = 1;
    ui_draw(0);
    ui_quiet = 0;
    wifi_turn_ticks += timebase_low() - now;
}

/* Do, mi, sol, do: a rising chord, about one second. */
static void sound_test(void) {
    static const u32 notes[4] = {262, 330, 392, 523};
    loop.sound_before = xo_sound_position();
    xo_sound_stop();
    for (u32 i = 0; i < 4u; ++i) xo_sound_note(notes[i], i == 3u ? 400u : 200u, 60);
    loop.sound_report = loop.uptime_ms + 1500u;
    xo_console_color(XO_GREY);
    xo_console_puts("SON : QUATRE NOTES ENVOYEES\n");
    xo_console_color(XO_WHITE);
}

static u32 threads_alive(void) {
    u32 count = 0;
    for (u32 mask = xo_smp_alive(); mask; mask >>= 1) count += mask & 1u;
    return count;
}

/* Temperatures as the controller reports them, on one line. Returns the
 * processor's, or 0 when the controller did not answer. */
static u32 show_temperatures(void) {
    u32 degrees[4];
    if (xo_smc_sensors(degrees)) {
        xo_console_puts("  TEMPERATURES NON LUES");
        return 0;
    }
    for (u32 i = 0; i < 4u; ++i) {
        xo_console_puts(i ? " " : "  ");
        xo_console_dec(degrees[i]);
    }
    xo_console_puts(" C");
    return degrees[0];
}

/* The same calculation once on this thread alone, then, round after round,
 * once on every thread at the same time. If the threads really run side by
 * side, a round is close to the single calculation, not six times longer.
 * The temperatures are read after each round; the test stops by itself if
 * the processor gets hot, or after three rounds if they cannot be read. */
#define CORES_TEST_LIMIT 300000u
#define CORES_TEST_ROUNDS 6u
#define CORES_TEST_TOO_HOT 85u

/* What the hard disk answered, for the log: its model and size, never its
 * serial number, and no file name. */
static void hard_report(void) {
    char line[XO_NETLOG_WIDTH];
    const struct xo_hdd_report *r = xo_hdd_report();
    u32 n = 0;
    const char *label = "DISQUE DUR : ";
    while (*label) line[n++] = *label++;
    for (u32 i = 0; r->present && r->model[i] && n < XO_NETLOG_WIDTH - 1u; ++i) line[n++] = r->model[i];
    if (!r->present) for (label = "PAS DE REPONSE"; *label;) line[n++] = *label++;
    line[n] = 0;
    xo_netlog_line(line);
    log_number(line, "DISQUE DUR : ISSUE ", r->outcome, "");
    xo_netlog_line(line);
    log_number(line, "DISQUE DUR : ETAT ", r->status, "");
    xo_netlog_line(line);
    log_number(line, "DISQUE DUR : ERREUR ", r->error, "");
    xo_netlog_line(line);
    log_number(line, "DISQUE DUR : MILLIERS DE SECTEURS ", r->sectors / 1000u, "");
    xo_netlog_line(line);
    log_number(line, "DISQUE DUR : SECTEURS LUS ", r->reads, "");
    xo_netlog_line(line);
    if (!xo_disk_disc_problem()) {
        log_number(line, "DISQUE DUR : FATX, MILLIERS DE GRAPPES ", xo_fatx_clusters() / 1000u, "");
    } else {
        log_number(line, "DISQUE DUR : NON LU, CODE ", xo_disk_disc_problem(), "");
        xo_netlog_line(line);
        /* What stood where the four letters were expected. */
        log_number(line, "DISQUE DUR : LETTRES TROUVEES ", xo_fatx_found(0) * 1000u + xo_fatx_found(1), "");
        xo_netlog_line(line);
        log_number(line, "DISQUE DUR : LETTRES SUIVANTES ", xo_fatx_found(2) * 1000u + xo_fatx_found(3), "");
    }
    xo_netlog_line(line);
}

/* What the drive and the disc answered, for the log: nothing here names
 * the files of the disc. */
/* V1.7.0: the UDF disc read, or where its reading stopped (kernel/udf.c).
 * `room` is ROOM() of the caller's array `line`. */
static void udf_line(char *line, u32 room) {
    const struct xo_udf_report *r = xo_udf_report();
    u32 n = put_in(line, room, 0, "DISQUE : UDF ");
    if (r->revision) {
        n = put_hex_in(line, room, n, r->revision >> 8, 1);
        n = put_in(line, room, n, ".");
        n = put_hex_in(line, room, n, r->revision & 0xffu, 2);
    } else {
        n = put_in(line, room, n, "?");
    }
    if (r->stage == XO_UDF_MOUNTED) {
        n = put_in(line, room, n, ", SECTEURS ");
        n = put_dec_in(line, room, n, r->sectors);
    } else {
        n = put_in(line, room, n, ", ETAPE ");
        n = put_dec_in(line, room, n, r->stage);
        n = put_in(line, room, n, ", RECONNU ");
        n = put_hex_in(line, room, n, r->recognised, 2);
        n = put_in(line, room, n, ", ANCRE ");
        n = put_dec_in(line, room, n, r->anchor);
    }
    n = put_in(line, room, n, ", CARTES ");
    put_hex_in(line, room, n, r->maps, 4);
}

/* V1.13.0: the Mac's disc read, or where its reading stopped (kernel/hfs.c):
 * one line logged here, the second left in `line` for the caller. `room` is
 * ROOM() of the caller's array `line`. */
static void hfs_line(char *line, u32 room) {
    static const char *const kinds[5] = {"?", "HFS", "HFS+", "HFSX", "HFS+ DANS HFS"};
    const struct xo_hfs_report *r = xo_hfs_report();
    u32 n = put_in(line, room, 0, "DISQUE : MAC, ");
    n = put_in(line, room, n, kinds[r->kind < 5u ? r->kind : 0u]);
    if (r->mapped) n = put_in(line, room, n, ", CARTE APPLE");
    n = put_in(line, room, n, ", DEBUT ");
    put_dec_in(line, room, n, r->start);
    xo_netlog_line(line);
    if (r->stage == XO_HFS_MOUNTED) {
        n = put_in(line, room, 0, "DISQUE : BLOC ");
    } else {
        n = put_in(line, room, 0, "DISQUE : NON LU A L'ETAPE ");
        n = put_dec_in(line, room, n, r->stage);
        n = put_in(line, room, n, ", BLOC ");
    }
    n = put_dec_in(line, room, n, r->block);
    n = put_in(line, room, n, ", NOEUD ");
    n = put_dec_in(line, room, n, r->node);
    if (r->stage != XO_HFS_MOUNTED) return;
    n = put_in(line, room, n, ", FICHIERS ");
    n = put_dec_in(line, room, n, r->files);
    n = put_in(line, room, n, ", DOSSIERS ");
    put_dec_in(line, room, n, r->folders);
}

static void disc_report(void) {
    char line[XO_NETLOG_WIDTH];
    if (xo_disk_source() == XO_DISK_HARD) {
        hard_report();
        return;
    }
    const struct xo_dvd_report *r = xo_dvd_report();
    u32 n = 0;
    const char *label = "LECTEUR : ";
    while (*label) line[n++] = *label++;
    for (u32 i = 0; r->present && r->model[i]; ++i) line[n++] = r->model[i];
    if (!r->present) for (label = "PAS DE REPONSE"; *label;) line[n++] = *label++;
    else if (!r->model[0]) for (label = "PRESENT, SANS NOM"; *label;) line[n++] = *label++;
    line[n] = 0;
    xo_netlog_line(line);
    if (r->asked) {
        log_number(line, "LECTEUR : NOM REFUSE, CLE ", r->asked_sense >> 16, "");
        xo_netlog_line(line);
        log_number(line, "LECTEUR : NOM REFUSE, CODE ", (r->asked_sense >> 8) & 0xffu, "");
        xo_netlog_line(line);
    }
    log_number(line, "LECTEUR : ISSUE ", r->outcome, "");
    xo_netlog_line(line);
    log_number(line, "LECTEUR : ETAT ", r->status, "");
    xo_netlog_line(line);
    log_number(line, "LECTEUR : ERREUR ", r->error, "");
    xo_netlog_line(line);
    log_number(line, "LECTEUR : REFUS, CLE ", r->sense >> 16, "");
    xo_netlog_line(line);
    log_number(line, "LECTEUR : REFUS, CODE ", (r->sense >> 8) & 0xffu, "");
    xo_netlog_line(line);
    log_number(line, "LECTEUR : REFUS, PRECISION ", r->sense & 0xffu, "");     /* V1.82.2: the qualifier too. */
    xo_netlog_line(line);
    log_number(line, "LECTEUR : LECTURES REDEMANDEES ", r->retries, "");
    xo_netlog_line(line);
    log_number(line, "LECTEUR : SECTEURS LUS ", r->reads, "");
    xo_netlog_line(line);
    log_number(line, "LECTEUR : COMMANDES DE LECTURE ", r->commands, "");      /* M98: 16 sectors each at most. */
    xo_netlog_line(line);
    if (!xo_disk_disc_problem() && xo_disk_audio()) {
        log_number(line, "DISQUE : CD AUDIO, PISTES ", xo_disk_toc()->tracks, "");
    } else if (!xo_disk_disc_problem() && xo_disk_udf() == 1u) {
        udf_line(line, ROOM(line));                     /* V1.7.0. */
    } else if (!xo_disk_disc_problem() && xo_disk_hfs() == 1u) {
        hfs_line(line, ROOM(line));                     /* V1.13.0. */
    } else if (!xo_disk_disc_problem()) {
        /* V1.7.0: "NOMS COURTS" said "8.3" until then; it meant without Joliet. */
        log_number(line, "DISQUE : ISO 9660, SECTEURS ", xo_iso_sectors(), xo_iso_wide() ? ", JOLIET" : ", SANS JOLIET");
    } else {
        log_number(line, "DISQUE : NON LU, CODE ", xo_disk_disc_problem(), "");
        if (xo_disk_udf() == 2u) {                      /* V1.7.0: what the UDF reader saw, and where it stopped. */
            xo_netlog_line(line);
            udf_line(line, ROOM(line));
        } else if (xo_disk_hfs() == 2u) {               /* V1.13.0: the same for a Mac's disc. */
            xo_netlog_line(line);
            hfs_line(line, ROOM(line));
        } else if (xo_disk_disc_kind()) {                /* V1.8.0: neither ISO 9660 nor UDF: what it is. */
            xo_netlog_line(line);
            if (xo_disk_disc_kind() == XO_DISK_KIND_XBOX) {
                put(line, 0, "DISQUE : FORMAT XDVDFS (JEU XBOX), NON LU");
            } else if (xo_disk_disc_kind() == XO_DISK_KIND_MAC) {
                put(line, 0, "DISQUE : CARTE APPLE SANS VOLUME HFS, NON LU");
            } else {
                const u8 *sample = xo_disk_disc_sample();
                u32 at = put(line, 0, "DISQUE : FORMAT INCONNU, SECTEUR 16 :");
                for (u32 i = 0; i < 8u; ++i) {
                    at = put(line, at, " ");
                    at = put_hex(line, at, sample[i], 2);
                }
            }
        }
    }
    xo_netlog_line(line);
}

static void api_sound_note(u32 hz, u32 ms, u32 volume) {
    xo_sound_note(hz, ms, volume);
}

/* ---- services given to programs (include/xo_app.h) ---- */

u8 *xo_app_memory(u32 address, u32 bytes) {
    (void)bytes;
    return (u8 *)address;                   /* Real mode: addresses are physical. */
}

static void api_clear(void) {
    xo_console_home();
    xo_console_clear_below();
}

static u32 api_player_pad(u32 player, struct xo_pad_state *out);
static u32 api_mouse(struct xo_app_mouse *out);
/* V1.72.0 (Réglages › Émulateurs): a pad's state as the game's emulator must see it: the keys the user asked
 * for its console (include/games.h), while the game's picture is on the image (shown within the last 400 ms). */
#define EMU_SEEN_MS 400u
static void emu_keys(struct xo_pad_state *out) {
    if (!out || !document.game || !document.emu || !document.emu_seen) return;
    if (loop.uptime_ms - document.emu_seen_ms > EMU_SEEN_MS) return;
    xo_emu_pad(document.emu - 1u, xo_menu_emu(document.emu - 1u), out);
}

static u32 api_pad(struct xo_pad_state *out) {
    step();
    const struct xo_pad_state *state = effective_pad();
    if (out) {
        out->connected = state ? state->connected : 0;
        out->buttons = state ? state->buttons : 0;
        out->lt = state ? state->lt : 0;
        out->rt = state ? state->rt : 0;
        out->lx = state ? state->lx : 0;
        out->ly = state ? state->ly : 0;
        out->rx = state ? state->rx : 0;
        out->ry = state ? state->ry : 0;
        emu_keys(out);
    }
    return state && state->connected;
}

static void api_sleep_ms(u32 milliseconds) {
    if (milliseconds > 60000u) milliseconds = 60000u;       /* Below the 86 s wrap. */
    u32 start = timebase_low(), ticks = milliseconds * (XO_TIMEBASE_HZ / 1000u);
    /* Bounded like xo_delay_ms: a stopped time base cannot hang the program. */
    for (u32 turns = 0; turns < milliseconds * 4000u + 100u; ++turns) {
        step();
        /* V1.83.1: the PlayStation's emulator waits here for its picture's time, its picture kept: shown at
         * the screen's blank meanwhile, not after the wait. */
        if (film.pending && film_pending_due()) film_pending_show();
        if (timebase_low() - start >= ticks || loop.app_stop) return;
    }
}

static u32 api_uptime_ms(void) {
    step();
    return loop.uptime_ms;
}

static u32 api_file_read(const char *name, u32 offset, void *out, u32 bytes) {
    struct xo_fat_entry file;
    u32 problem = 0, done = 0;
    struct xo_fat *fs = program_files(serving, &problem);
    u32 bios = 0;
    if (!fs || !out || xo_user_is_save(name)) return 0;
    /* V1.86.0: beside the program, else (a file of the key) in XENONOS\BIOS: a console's BIOS, kept apart. */
    if (xo_app_find(fs, opened[serving].directory, name, &file)
        && !(opened[serving].source == XO_DISK_KEY && xo_place_new(fs, XO_PLACE_BIOS, &bios) && !xo_app_find(fs, bios, name, &file)))
        return 0;
    if (xo_fat_read(fs, file.cluster, file.size, offset, out, bytes, &done)) return 0;
    return done;
}

/* Pictures are drawn in a hidden image, in ordinary memory after the
 * program area, and copied to the screen when they are complete: the
 * screen never shows a half-drawn picture (docs/VIDEO.md). The hidden
 * image has the same layout as the screen, so the copy is word for word.
 * Images too large for the reserve are drawn straight on the screen, as
 * before M30. */

static u32 hidden_image(void) { return video.bytes <= XO_BACK_BYTES; }

static volatile u32 *drawing_target(void) {
    return (volatile u32 *)(hidden_image() ? XO_BACK_BASE : video.base);
}

/* Showing a drawing between two images of the screen, so that it is never
 * seen half done (docs/PUCE-GRAPHIQUE.md). On from the start since M46B:
 * tried on the console with M46, the picture stays whole and nothing gets
 * slower. It can be switched off on the graphics chip's page; the chip is
 * only read. Three waits in a row that find no blank switch it off: nothing
 * must hang on a signal that does not move. */
static u32 present_sync = 1, present_waits, present_misses, present_failed;
static u32 present_blank;                       /* M125: when the last blank waited for was found. */

static void present_wait(void);
static u32 screen_blank_wait(void);
static u32 screen_served(void);                 /* V1.9.0: the devices' table, with the continuous service. */
static u32 devices_wanted_get(void);
static void devices_wanted_set(u32 on);

static void api_gfx_present(void) {
    u32 offset = 0, bytes = 0;
    film_pending_drop();                        /* V1.83.0: a film's picture kept is not drawn over this one. */
    if (!xo_gfx_dirty(&offset, &bytes)) return;
    if (present_sync && hidden_image()) present_wait();
    if (hidden_image())
        xo_spread_copy((volatile u32 *)(video.base + offset), (const u32 *)(XO_BACK_BASE + offset), bytes / 4u);
    xo_flush_framebuffer(video.base + offset, bytes);
}

/* The screen's next blank (V1.8.0: shared with the chip's images). */
static void present_wait(void) {
    {
        present_waits++;
        u32 waiting = timebase_low();
        u32 found = screen_served() ? screen_blank_wait() : xo_gpu_wait_blank(timebase_low, XO_TIMEBASE_HZ / 25u);
        present_blank = timebase_low();
        ui.rest_ticks += present_blank - waiting;           /* Waiting is no work (M125: the load). */
        if (found) {
            present_misses = 0;
        } else if (++present_misses >= 3u) {
            present_sync = 0;
            present_failed = 1;
            xo_netlog_line("PUCE GRAPHIQUE : RETOUR D'IMAGE INTROUVABLE, ATTENTE ARRETEE");
        }
    }
}

/* A program takes the image for itself, and gives it back. While the
 * kernel draws its own pages in it (ui.on), the image is already open: the
 * program only becomes its owner. */
static void api_gfx_start(u32 rgb) {
    if (!display) return;
    if (ui.on) {
        ui.app = 1;
    } else {
        if (xo_gfx_begin(&video, drawing_target(), video.bytes)) return;
        xo_console_hold(1);
    }
    xo_gfx_clear(rgb);
    if (!g3d.on) api_gfx_present();             /* In 3D the chip draws the screen: this is only its picture. */
}

static void api_gfx_end(void) {
    api_g3d_end();
    film_let_go();                              /* V1.25.0. */
    film.broken = 0;                            /* The next program, or the next image, may ask again. */
    if (ui.on) {
        if (!ui.app) return;
        ui.app = 0;
        ui.face = 0;                            /* The kernel's page is drawn again, whole. */
        publish();
        return;
    }
    if (!xo_gfx_active()) return;
    xo_gfx_stop();
    xo_console_hold(0);
    publish();
}

/* A program may draw only once it has asked for the image: before that,
 * the image holds the kernel's own page. */
static u32 may_draw(void) { return !ui.on || ui.app; }
static void api_gfx_fill(u32 x, u32 y, u32 w, u32 h, u32 rgb) { if (may_draw()) xo_gfx_fill(x, y, w, h, rgb); }
static void api_gfx_blit(u32 x, u32 y, u32 w, u32 h, const u32 *rgb) { if (may_draw()) xo_gfx_blit(x, y, w, h, rgb); }
static void api_gfx_text(u32 x, u32 y, u32 scale, u32 rgb, u32 background, const char *text) {
    if (may_draw()) xo_gfx_text(x, y, scale, rgb, background, text);
}
static void api_gfx_show(void) { if (may_draw() && !g3d.on) api_gfx_present(); }

/* ---- what is on the screen (docs/LANCEUR.md) ----
 * Once the menu exists, the text screen is frozen for good and the kernel
 * draws in the hidden image instead: since M124 the interface
 * (kernel/shell.c; the launcher of M34 and its look for the pages,
 * kernel/launcher.c and kernel/skin.c, went with V1.18.0). The text
 * underneath is still kept up to date: it is what the PC reads. While a
 * program has asked for the image (ui.app), nothing is drawn here. */
enum { FACE_NONE, FACE_LAUNCHER, FACE_PAGE };

ONE_COPY
static u32 put_in(char *out, u32 room, u32 n, const char *text) {
    if (n >= room) n = room - 1u;
    while (*text && n < room - 1u) out[n++] = *text++;
    out[n] = 0;
    return n;
}

ONE_COPY
static u32 put_dec_in(char *out, u32 room, u32 n, u32 value) {
    char digits[11];
    u32 at = 10;
    digits[at] = 0;
    do { digits[--at] = (char)('0' + value % 10u); value /= 10u; } while (value);
    return put_in(out, room, n, digits + at);
}

/* ---- M124, M125: the interface (kernel/shell.c, kernel/paint.c, docs/INTERFACE.md) ----
 * Every image: the animated background prepared, then the lights and the
 * face (the sections' cards, or the page in its window) kept as drawing
 * orders (xo_paint_list); then the image drawn in six bands of rows, one by
 * thread 0 and one by each helper thread: each band draws its rows of the
 * background, then the orders on its rows (M125: until M124 the face was
 * drawn by thread 0 alone, about 23 ms an image on the console). The image
 * is shown at the screen's next blank, and images are started so as to be
 * ready for one: every blank while something moves (a slide, a fade, a
 * note), every fourth blank while only the background moves (V1.5.1: 15
 * images a second, half of the processor's time of V1.0.0), once a
 * second otherwise (the clock); each is drawn for the time it will be on
 * the screen, so that movements stay even (M124 drew one image every 33 ms
 * at most, shown at the next blank after that: two blanks, sometimes
 * three, "un peu saccadé"). After some minutes without a button (Réglages,
 * Veille) the screen dims to a clock and the background stops; any button
 * wakes it, and only wakes it. The journal says every ten seconds how many
 * images were drawn, how long drawing and showing took. */
#define UI_BANDS 6u
/* PNG and JPEG pictures (docs/IMAGES.md): unlike a BMP, such a picture
 * cannot be read a row at a time: the whole file is brought into memory,
 * then decoded into a second area. Since M126 (V1.1.0) the three areas are
 * borrowed from the distributor for the time of one picture, then given
 * back (until then they were fixed zones, 224 MiB that did nothing between
 * two pictures). Their sizes: */
#define XO_FILE_BYTES 0x02000000u           /* The file: 32 MiB. */
#define XO_WORK_BYTES 0x04000000u           /* The decoder's scratch memory: 64 MiB. */
#define XO_PIXELS_BYTES 0x08000000u         /* The picture, four bytes a point: 128 MiB. */
#ifndef XO_CRASH_TEST                           /* That build has no menu. */
static struct xo_canvas ui_canvas;
/* V1.10.0: the orders (64 KiB) borrowed from the distributor when the
 * interface starts, room made in the kernel's window for the 1080's trials.
 * V1.28.0: the background's description too (23 KiB), for the reserve. */
static struct xo_backdrop *ui_backdrop;
static struct xo_paint_list *ui_list;
static struct ui_band {
    struct xo_canvas canvas;                    /* The image, this band's rows only. */
    const struct xo_backdrop *backdrop;
    const struct xo_paint_list *list;
    u32 y0, y1;
    u32 clear, lights;                          /* V1.8.0: emptied first; the background's lights drawn. */
    u32 bare;                                   /* V1.64.0: the lights alone, not the background's rows. */
    /* V1.70.2, for the journal: its time to empty its rows, its whole time, each kind of order's, and whether
     * thread 0 drew it. Written by the band's own job, read once every band is done. */
    u32 clear_tb, whole_tb, mine, spent[XO_PAINT_KINDS];
} ui_bands[UI_BANDS * 2u];
static struct xo_canvas chip_layer_canvas, chip_back_canvas;    /* V1.8.0. */
static struct xo_video_config chip_back_config;
#endif
static struct {
    u32 pending, busy_until, frames, ticks, counted_since, helpers_off, helped;
    u32 late, late_since;                       /* V1.23.7: the helpers that did not come back in time, and when. */
    u32 sum;                                    /* Section and choice last drawn. */
    u32 clock_known, clock_minutes, clock_at;   /* Local minutes of the day, at uptime clock_at. */
    char date[24];
    u32 settings_done, settings_tried, settings_file;
    u32 shown_tb, period, draw_est, show_ticks, lost;               /* M125: when images are shown. */
    u32 key_seen, wifi_seen, frozen_ms;                             /* M125: notes; the rest's still time. */
    u32 load_tb, worked[XO_SMP_THREADS], load;                      /* M125: the processor's load. */
    u32 cause, causes[5];                       /* V1.5.3: why images are drawn (asked, changed, moving, ...). */
} face = {.load = 0xffu};

static u32 settings_read(void) { return face.settings_done; }

/* V1.8.0: the interface drawn by the chip (chip_ui_boot, further down). */
static struct {
    u32 wanted, on, tried, lost, shift, face_ready, failures, status_sum, mesh, target;
    u32 checked;                                /* V1.25.0: its check passed at this power-on: `shift` is right. */
    u32 recheck;                                /* V1.62.0: the screen was set anew while running: checked again. */
    u32 *layer, *back;                          /* The face (the image's size), the background (half). */
    u32 *old;                                   /* V1.63.0: the face before, for the slide (0: no slide). */
    u32 *arrow;                                 /* V1.63.1: the mouse's pointer, a picture of its own (0: none). */
    /* V1.64.0 (step 2 of the menu by the chip, the user's "Oui, étape 2"): a theme's picture as the chip's own
     * ground: the whole image's size (it was stretched from half of it by the processor), laid a little larger
     * than the screen and moved slowly by its pose; the background's lights alone on the half picture, over it.
     * scene_right: the power-on's check passed. */
    u32 *scene, scene_right, scene_on, scene_sets, scene_lights;
    int scene_scale_num, scene_scale_den, scene_x, scene_y;        /* Its pose: the scale; its place over GROUND_DEN. */
    u32 back_width, back_height, back_pitch, back_bytes;
} chip_ui = {.wanted = 1};

#ifndef XO_CRASH_TEST                           /* That build has no menu. */
/* ---- V1.63.0: the slide's reckoning (tests/test_v1630.py compiles from here to its end mark) ----
 * The user's "Thèmes par la puce", then "Oui, étape 1" (15 December 2026). His journals: an image of the menu
 * that moves takes the processor 16 to 21 ms to draw, then 7 to 10 to show: about thirty a second, on a screen
 * that shows sixty. When the section or the page changes, the new face is drawn once, as it will be at rest, on
 * a second layer; the chip then lays the face before and the new one side by side and moves them, an image at
 * each blank of the screen, the processor drawing no face meanwhile: the old content leaves by one side, the new
 * one comes in by the other. The top of the face stays (the bar; between two sections the tabs too): the face
 * is cut along a row nothing is drawn on, and its two bands are two objects for the chip, each carrying its part
 * of the layer. Nothing new goes to the chip: libxenon's code, its two shader programs, objects placed by their
 * pose (the example's own way of moving its cube). The power-on's check draws known points moved and reads
 * them back: the chip slides only if they come back where they should. A face with something drawn across the
 * cut (a question over the whole image), a mouse's pointer, the rest, a theme that says "glissement=non": the
 * face changes as before. */
#define SLIDE_MS 280u
#define SLIDE_CUT_SECTIONS 136u                 /* Of 720: between the tabs and the section's title. */
#define SLIDE_CUT_PAGE 74u                      /* Between the top bar and a page. */
enum { SLIDE_SECTIONS, SLIDE_PAGE, SLIDE_NONE };

/* The row the face is cut along, on a screen `height` rows tall. */
static u32 slide_cut(u32 height, u32 kind) {
    return height * (kind == SLIDE_PAGE ? SLIDE_CUT_PAGE : SLIDE_CUT_SECTIONS) / 720u;
}

/* 0..256 along the slide, `ms` after its start: fast, then slow, as kernel/shell.c's own movements. */
static u32 slide_eased(u32 ms) {
    if (ms >= SLIDE_MS) return 256u;
    u32 back = 256u - ms * 256u / SLIDE_MS;
    return 256u - back * back * back / 65536u;
}

/* Where the two bands are `ms` after the start, in points from their own place: the new one comes from the right
 * and the old one leaves by the left when `forward`, the other way otherwise. Whole points: a point of a layer
 * stays a point of the image. */
static void slide_places(u32 width, u32 forward, u32 ms, int *new_at, int *old_at) {
    int gone = (int)(width * slide_eased(ms) / 256u);
    *new_at = forward ? (int)width - gone : gone - (int)width;
    *old_at = forward ? -gone : gone;
}

/* What a change of the face asks: SLIDE_PAGE (a page opened or left), SLIDE_SECTIONS (another section of the
 * main menu), or SLIDE_NONE; *forward: the new content comes from the right (a page opened, the next section). */
static u32 slide_asked(u32 was_page, u32 was_section, u32 page, u32 section, u32 sections, u32 *forward) {
    if (page != was_page) {
        *forward = page != 0u;
        return SLIDE_PAGE;
    }
    if (!page && section != was_section) {
        *forward = section == (was_section + 1u) % sections;
        return SLIDE_SECTIONS;
    }
    return SLIDE_NONE;
}

/* V1.65.0: how much of themselves the two bands show, of 256, when the chip can make a picture fainter: sliding,
 * the old one leaves down to a quarter and the new one comes from a quarter; `fading` (a theme's
 * "glissement=fondu"), they stay where they are, the old one going out as the new one comes through. */
static void slide_weights(u32 eased, u32 fading, u32 *new_part, u32 *old_part) {
    if (eased > 256u) eased = 256u;
    *new_part = fading ? eased : 64u + eased * 3u / 4u;
    *old_part = fading ? 256u - eased : 256u - eased * 3u / 4u;
}
/* ---- the slide's reckoning ends ---- */

/* ---- V1.64.0: the ground's reckoning (tests/test_v1640.py compiles from here to its end mark) ----
 * A theme's picture is laid GROUND_SCALE times the screen's size, so that three hundredths of it are hidden on
 * each side; it sways there, a wave across in GROUND_SWAY_X_MS and one up and down in GROUND_SWAY_Y_MS, never
 * far enough to show an edge. Places are numbers over GROUND_DEN, the image being two wide and two tall. */
#define GROUND_SCALE_NUM 53
#define GROUND_SCALE_DEN 50
#define GROUND_SWAY_X_MS 47000u
#define GROUND_SWAY_Y_MS 31000u
#define GROUND_DEN 4096000
#define GROUND_REACH 48                         /* Thousandths of the image's half: 0.048 of the 0.06 hidden. */

/* -4096..4096 along a wave `period` ms long: two arcs of parabola (the kernel has no floating point), joined
 * without a corner. */
static int ground_wave(u32 ms, u32 period) {
    int q = (int)((ms % period) * 16384u / period);         /* 0..16383: four quarters. */
    int x = (q % 8192) - 4096;
    int arc = 4096 - x * x / 4096;                          /* 0, 4096 in the middle, 0. */
    return q < 8192 ? arc : -arc;
}

static void ground_place(u32 ms, u32 moving, int *x, int *y) {
    *x = moving ? ground_wave(ms, GROUND_SWAY_X_MS) * GROUND_REACH : 0;
    *y = moving ? ground_wave(ms + GROUND_SWAY_Y_MS / 4u, GROUND_SWAY_Y_MS) * GROUND_REACH : 0;
}
/* ---- the ground's reckoning ends ---- */
static void ground_turn(u32 now_ms, u32 animated);

/* ---- V1.66.0: the chosen card's reckoning (tests/test_v1660.py compiles from here to its end mark) ----
 * Step 4 of the menu by the chip (the user's "Oui, étape 4", 15 December 2026). Each time another card was
 * chosen the processor drew the whole face again, and again for each image of the card's growth: 16 to 21 ms
 * each. Now a section's face at rest is drawn with its chosen card as any other, and the chosen card alone,
 * chosen and grown, on a layer of its own: the chip lays it over the face. Another card chosen: the processor
 * draws that one card on a second layer, and for FOCUS_MS the chip shrinks and fades the one before while it
 * grows and brings out the new one, an image at each blank; the face is not drawn again. Used only when the chip
 * makes a picture fainter and larger (both checked at power-on), with nothing else moving on the face; a theme
 * whose halo breathes keeps the processor's way. */
#define FOCUS_MS 160u

/* 0..256 along the card's change, `ms` after its start: fast, then slow. */
static u32 focus_eased(u32 ms) {
    if (ms >= FOCUS_MS) return 256u;
    u32 back = 256u - ms * 256u / FOCUS_MS;
    return 256u - back * back * back / 65536u;
}

/* The card's layer laid so that the card, drawn `size` points wide plus `grow` on each side at (x, y), shows from
 * its size without the growth (part 0) to as it is drawn (part 256), about its own middle. Three numbers over
 * their dividers: the scale, and where the layer goes across and up (the image is two wide and two tall, its
 * middle at nothing). */
static void focus_numbers(u32 width, u32 height, int x, int y, int size, int tall, int grow, u32 part, int *scale, u32 *scale_den,
                          int *across, u32 *across_den, int *up, u32 *up_den) {
    int den = (size + 2 * grow) * 256, num = size * 256 + 2 * grow * (int)part;
    int middle_x = 2 * x + size, middle_y = 2 * y + tall;        /* Twice the card's middle (V1.68.0: `tall` high). */
    *scale = num;
    *scale_den = (u32)den;
    *across = (den - num) * (middle_x - (int)width);
    *across_den = (u32)den * width;
    *up = (den - num) * ((int)height - middle_y);
    *up_den = (u32)den * height;
}
/* ---- the chosen card's reckoning ends ---- */

static void focus_draw(u32 at_once);
static struct {
    u32 right;                                  /* The chip makes a picture fainter and larger: both checked. */
    u32 mode, asked;                            /* The face shown was drawn with its chosen card apart; was asked so. */
    u32 due, on, fresh, start_tb, selection, blocked, rest;
    u32 page_rest, page_chosen, page_known;     /* V1.67.0: a page's list, summed when the menu's sum changes. */
    u32 *now, *before;                          /* The chosen card's layer; the one of the card chosen before. */
    u32 shown, before_shown;
    int x, y, size, grow, bx, by, bsize, bgrow;
    int tall, btall;                            /* V1.68.0: a tile is not a square. */
    u32 count, frames, last_tb, worst_tb;       /* For the journal. */
} focus;

static struct {
    u32 right;                                  /* The power-on's check passed: the chip may slide. */
    u32 mesh_top[2], mesh_rest[2];              /* The face's two bands, for each cut. */
    u32 on, fresh, kind, forward, start_tb, wipe;
    u32 known, was_page, was_section, was_private, crossed[2];     /* What the last face was. */
    u32 was_pointer, drawn_sum;                 /* V1.63.1: a pointer drawn on it; the menu's sum it was drawn for. */
    /* V1.63.1 (the journal of the trial of V1.63.0: no slide at all, a mouse being plugged in): the pointer is
     * the chip's own object, a picture of one tile laid over the image at its place, when the power-on's check
     * says the chip puts it there; the face is then drawn without it, and slides under it. */
    u32 arrow_right, mesh_arrow, arrow_on, arrow_x, arrow_y;
    u32 tint_right, fading;                     /* V1.65.0: the chip makes a picture fainter (checked); this slide fades. */
    u32 *focus_old;                             /* V1.66.0: the chosen card's layer of the face that leaves (0: none). */
    u32 count, frames, last_tb, worst_tb;       /* For the journal. */
    /* V1.64.0 (the trials of V1.63.0 and V1.63.1: 66 ms between two images of a slide, again and again, and
     * nothing says where they go): for each image, when ui_draw began it, when it was drawn, whether the face
     * was drawn again, when the one before was given to the chip; kept for the worst wait of the ten seconds. */
    u32 mark_start, mark_drawn, mark_face, end_tb, worst_away, worst_draw, worst_wait, worst_face;
    u32 asked, not[4];                          /* V1.63.1: how many were asked; not done: 1 a pointer, 2 the cut, 3 else. */
} slide;

/* ---- V1.75.0: the layout "arc" by the chip (include/shell.h; the user's "tu as encore énormément de travail pour
 * que ça ressemble à ce que tu m'as montré") ----
 * The world's light: xo_shell_arc_light's little white picture, laid over the theme's picture in the chosen
 * section's colour (the four numbers of a picture made fainter: red, green, blue, and how much of what is under
 * goes), going from a section's colour to the next's in ARC_LIGHT_MS; it stays on the pages. The sections' discs:
 * two little pictures each (as any section, as the chosen one), laid where xo_shell_arc_place says, at its size,
 * weighed; a change of section turns them in ARC_TURN_MS, the face not drawn again for it; they go out when a page
 * opens and come back after. Only with the arc's layout, when the chip makes a picture fainter (checked at
 * power-on) and the memory was given; else the face draws its discs itself and the light is the picture's own. */
#define ARC_TURN_MS 320u
#define ARC_LIGHT_MS 450u
#define ARC_LEVEL_MS 220u
#define ARC_SIDE 160u                           /* A disc's picture: its side, whole tiles; its disc's radius: 64. */
#define ARC_LIGHT_W 320u
#define ARC_LIGHT_H 180u
#define ARC_ART_BYTES 0x500000u                 /* V1.76.0: the cards' pictures kept: 48 of 200 by 128 words. */
static struct {
    u32 on, sets, known, section, made;
    u32 *discs, *light;
    int turn;                                   /* 256ths of a place there were to turn when the last change came. */
    u32 turn_tb, turning;
    u32 from[3], to[3], light_tb, lighting;     /* The light's colour: where it comes from, where it goes. */
    u32 level_from, level_to, level_tb, levelling;      /* How much the discs are there, of 256. */
} arc;
static u32 arc_turn(u32 section, u32 page);
/* V1.77.0 (the draft "Arc": "le lancement où la carte prend tout l'écran"): before a program starts, the picture of
 * what is launched grows from its card (or from the middle) over the whole screen, a chip's object over the menu;
 * then the launch's own face is laid over it: the name, xenon's lines. The program's first image takes its place.
 * Only when the chip draws the interface in this layout, with movement on. */
#define LAUNCH_MS 420u                          /* The picture's way to the whole screen. */
#define LAUNCH_HOLD_MS 140u                     /* Then the launch's face, before the program is read. */
#define LAUNCH_W 320u                           /* The picture as the chip takes it: whole tiles, a card's size */
#define LAUNCH_H 192u                           /* at any height of image in its first points. */
static struct {
    u32 on;                                     /* 1: growing over the menu; 2: there, under the launch's face. */
    u32 tb, w, h, shown_w, shown_h;
    u32 text;                                   /* V1.86.0: the text page's count when the program came in front. */
    int x, y;
    u32 *words, *art;
    char name[XO_GAMES_LABEL], detail[40];
} launch;

/* The layer shown becomes the face before; the new face will be drawn on the other. 1 when started. */
static u32 slide_start(u32 kind, u32 forward) {
    u32 *before = chip_ui.layer;
    if (xo_canvas_begin(&chip_layer_canvas, &video, (volatile u32 *)chip_ui.old)) {
        xo_canvas_begin(&chip_layer_canvas, &video, (volatile u32 *)chip_ui.layer);
        xo_canvas_layer(&chip_layer_canvas, 1);
        return 0;
    }
    xo_canvas_layer(&chip_layer_canvas, 1);
    chip_ui.layer = chip_ui.old;
    chip_ui.old = before;
    slide.on = slide.fresh = 1;
    slide.kind = kind;
    slide.forward = forward;
    slide.fading = slide.tint_right && xo_theme_value(XO_THEME_SLIDE) == 2u;       /* V1.65.0. */
    slide.wipe = slide.was_private;             /* What was typed does not stay on the layer before. */
    slide.count++;
    return 1;
}
#endif

#ifndef XO_CRASH_TEST                           /* That build has no menu. */
/* A helper's band: its rows of the background, then the face's orders on
 * them. The list, the letters and the pictograms are only read. */
static u32 ui_band_job(void *argument) {
    struct ui_band *band = argument;
    u32 from = timebase_low();
    if (band->clear) xo_canvas_clear_rows(&band->canvas, band->y0, band->y1);
    band->clear_tb = timebase_low() - from;
    if (band->backdrop && !band->bare) xo_backdrop_rows(&band->canvas, band->backdrop, band->y0, band->y1);
    if (band->lights) xo_backdrop_lights(&band->canvas, band->backdrop);
    if (band->list) xo_paint_replay_timed(&band->canvas, band->list, timebase_low, band->spent);
    band->whole_tb = timebase_low() - from;
    return 0;
}

/* The rows of `whole` (`height` of them) cut in bands of whole tile rows,
 * each told what to draw. Their number. */
static u32 bands_of(struct ui_band *set, const struct xo_canvas *whole, u32 height, const struct xo_backdrop *backdrop,
                    const struct xo_paint_list *list, u32 clear, u32 lights) {
    u32 tile_rows = (height + 31u) / 32u, bands = face.helpers_off ? 1u : UI_BANDS;
    u32 per = (tile_rows + bands - 1u) / bands;
    for (u32 k = 0; k < bands; ++k) {
        u32 y0 = k * per * 32u, y1 = (k + 1u) * per * 32u;
        if (y1 > height) y1 = height;
        if (y0 > y1) y0 = y1;
        set[k].backdrop = backdrop;
        set[k].list = list;
        set[k].clear = clear;
        set[k].lights = lights;
        set[k].bare = 0;
        set[k].clear_tb = set[k].whole_tb = set[k].mine = 0;
        for (u32 i = 0; i < XO_PAINT_KINDS; ++i) set[k].spent[i] = 0;
        set[k].y0 = y0;
        set[k].y1 = y1;
        xo_canvas_band(&set[k].canvas, whole, y0, y1);
    }
    return bands;
}

/* Thread 0 draws the first band, helpers the others when free (else
 * thread 0). 0 if a helper did not finish in time: helpers are then left
 * alone for good, and that image is not shown. */
static u32 bands_run(struct ui_band *set, u32 count) {
    u32 launched[UI_BANDS * 2u], ok = 1;
    for (u32 k = 1; k < count; ++k) {
        launched[k] = xo_smp_run(ui_band_job, &set[k]);
        set[k].mine = !launched[k];
        if (!launched[k]) ui_band_job(&set[k]);
        else face.helped++;
    }
    set[0].mine = 1;
    ui_band_job(&set[0]);
    for (u32 k = 1; k < count; ++k) {
        u32 result = 0;
#ifdef __powerpc__
        /* V1.23.6 (the review of 7 December 2026): a band takes a millisecond or two: its end is watched
         * for first, as kernel/spread.c does, without xo_smp_wait's steps of a millisecond (up to one lost
         * for each image); the wait below stays for the band that does not come. */
        for (u32 spins = 0; launched[k] && spins < 4000000u && !xo_smp_done(launched[k], &result); ++spins) {}
#endif
        if (launched[k] && !xo_smp_wait(launched[k], &result, 200u)) {
            face.helpers_off = 1;
            face.late |= 1u << launched[k];
            face.late_since = loop.uptime_ms;
            ok = 0;
        }
    }
    return ok;
}

/* V1.23.7 (the review of 7 December 2026): a helper left alone after 200 ms may still be drawing its
 * band: it reads the orders, the background and its band's place, which the next image would write
 * again under it. 1 while one is still at work: nothing is drawn. After BANDS_LATE_MS it is taken for
 * lost (a thread that stopped for good reads nothing any more) and the interface goes on alone. */
#define BANDS_LATE_MS 5000u
static u32 bands_late(void) {
    u32 result = 0;
    for (u32 thread = 1; thread < XO_SMP_THREADS; ++thread)
        if (((face.late >> thread) & 1u) && xo_smp_done(thread, &result)) face.late &= ~(1u << thread);
    if (face.late && loop.uptime_ms - face.late_since >= BANDS_LATE_MS) face.late = 0;
    return face.late != 0;
}

/* The image in bands: its rows of the background, then the face's orders. */
static u32 ui_bands_draw(void) {
    return bands_run(ui_bands, bands_of(ui_bands, &ui_canvas, video.height, ui_backdrop, ui_list, 0, 0));
}

/* V1.8.0: the background at half size with its lights, and the face's
 * layer when it is due (emptied, then the orders), in bands; then out of
 * the processor's cache, for the chip to read. */
static void redrawn_bands(const struct ui_band *set, u32 count, u32 wall_ticks, u32 flush_ticks);     /* V1.70.2. */
static u32 chip_ui_bands(u32 layer_due) {
    u32 back = !chip_ui.scene_on || chip_ui.scene_lights;
    xo_canvas_layer(&chip_back_canvas, chip_ui.scene_on);       /* V1.64.0: over the chip's ground, or the ground itself. */
    /* V1.70.2: the face's bands first. bands_run gives the bands after the first to the helpers while there are
     * helpers free, and thread 0 draws the others: the background's bands came first, short as they are, the
     * helpers took them, and thread 0 drew a whole band of the face alone before any helper had one. Now the
     * helpers take the face's bands and thread 0 the background's, then its own band of the face. */
    u32 face_bands = layer_due ? bands_of(ui_bands, &chip_layer_canvas, video.height, 0, ui_list, 1, 0) : 0u;
    u32 count = face_bands;
    if (back) {
        u32 more = bands_of(ui_bands + count, &chip_back_canvas, chip_ui.back_height, ui_backdrop, 0, chip_ui.scene_on, 1);
        for (u32 k = 0; k < more; ++k) ui_bands[count + k].bare = chip_ui.scene_on;
        count += more;
    }
    u32 from = timebase_low();
    u32 ok = count ? bands_run(ui_bands, count) : 1u;
    u32 ran = timebase_low() - from;
    from = timebase_low();
    if (back) xo_flush_framebuffer((u32)chip_ui.back, chip_ui.back_bytes);
    if (layer_due) xo_flush_framebuffer((u32)chip_ui.layer, video.bytes);
    if (face_bands && ok) redrawn_bands(ui_bands, face_bands, ran, timebase_low() - from);
    return ok;
}

/* The controller's clock (universal time) as Paris time: +1 h, +2 h from
 * the last Sunday of March to the last Sunday of October, 1 h UTC.
 * V1.30.0 (the user's "fuseau horaire"): in the zone of Réglages › Langue et région: its offset; Europe's summer
 * as before (the same instant everywhere), America's from the second Sunday of March 2 h to the first Sunday of
 * November 2 h, local time. */
static u32 american_summer(u32 seconds, int minutes) {
    struct xo_date d;
    xo_date_from_seconds((u32)((int)seconds + minutes * 60), &d);       /* Standard time. */
    if (d.month > 3u && d.month < 11u) return 1;
    if (d.month != 3u && d.month != 11u) return 0;
    u32 first_weekday = (d.weekday + 35u - (d.day - 1u) % 7u) % 7u;    /* The 1st of the month. */
    u32 first_sunday = 1u + (7u - first_weekday) % 7u;
    if (d.month == 3u) {
        u32 second = first_sunday + 7u;
        return d.day > second || (d.day == second && d.hour >= 2u);
    }
    return d.day < first_sunday || (d.day == first_sunday && d.hour < 1u);   /* 2 h summer time is 1 h standard. */
}

static u32 local_date(struct xo_date *local) {
    u32 seconds = 0, milliseconds = 0;
    struct xo_date date;
    if (net_time.known) {                       /* V1.29.0: the Internet's time, in memory. */
        seconds = net_time.at_zero + loop.uptime_ms / 1000u - XO_SMC_CLOCK_BASE;
    } else if (xo_smc_clock(&seconds, &milliseconds)) {
        return 1;
    }
    xo_date_from_seconds(seconds + XO_SMC_CLOCK_BASE, &date);
    const struct xo_timezone *zone = xo_menu_timezone_info(xo_menu_timezone());
    u32 summer = 0;
    if (date.month > 3u && date.month < 10u) summer = 1;
    if (date.month == 3u || date.month == 10u) {
        /* The last Sunday: the day of the month of the last Sunday on or after the 25th. */
        u32 last_sunday = date.day + (7u - date.weekday) % 7u;
        while (last_sunday + 7u <= 31u) last_sunday += 7u;
        while (last_sunday > 31u) last_sunday -= 7u;
        u32 after = date.day > last_sunday || (date.day == last_sunday && date.hour >= 1u);
        summer = date.month == 3u ? after : !after;
    }
    if (zone->summer == XO_SUMMER_NONE) summer = 0;
    if (zone->summer == XO_SUMMER_AMERICA) summer = american_summer(seconds + XO_SMC_CLOCK_BASE, zone->minutes);
    xo_date_from_seconds((u32)((int)(seconds + XO_SMC_CLOCK_BASE) + zone->minutes * 60 + (summer ? 3600 : 0)), local);
    return 0;
}

/* "sam. 5 déc.", Latin-1. */
static void date_text(const struct xo_date *d, char *out, u32 room) {
    static const char *const days[7] = {"dim.", "lun.", "mar.", "mer.", "jeu.", "ven.", "sam."};
    static const char *const months[12] = {"janv.", "f\xe9vr.", "mars", "avr.", "mai", "juin", "juil.", "ao\xfbt", "sept.",
                                           "oct.", "nov.", "d\351c."};
    u32 n = put_in(out, room, 0, days[d->weekday % 7u]);
    n = put_in(out, room, n, " ");
    n = put_dec_in(out, room, n, d->day);
    n = put_in(out, room, n, " ");
    put_in(out, room, n, months[(d->month + 11u) % 12u]);
}

/* M125: the processor's load over the last second: thread 0's time out of
 * its rest and its waits for the screen, the helpers' time on their jobs,
 * out of six threads' time. */
static void ui_load(void) {
    u32 now = timebase_low();
    if (!face.load_tb) {
        face.load_tb = now;
        for (u32 t = 1; t < XO_SMP_THREADS; ++t) face.worked[t] = xo_smp_worked(t);
        ui.rest_ticks = 0;
        return;
    }
    u32 window = now - face.load_tb;
    if (window < XO_TIMEBASE_HZ) return;
    u32 busy = window > ui.rest_ticks ? window - ui.rest_ticks : 0;
    for (u32 t = 1; t < XO_SMP_THREADS; ++t) {
        u32 worked = xo_smp_worked(t);
        busy += worked - face.worked[t];
        face.worked[t] = worked;
    }
    u32 whole = window / 100u * XO_SMP_THREADS;
    face.load = whole ? busy / whole : 0xffu;
    if (face.load > 100u && face.load != 0xffu) face.load = 100u;
    face.load_tb = now;
    ui.rest_ticks = 0;
}

/* The memory in use, in MiB: 512 less what the distributor still has
 * (since M126 the pictures' areas too, borrowed only while a picture is
 * read and shown). 0xffffffff: not known. */
static u32 memory_used_mb(void) {
    struct xo_heap_state heap;
    if (!xo_heap_is_open()) return 0xffffffffu;
    xo_heap_state(&heap);
    u32 idle = (heap.total >= heap.taken ? heap.total - heap.taken : 0) >> 20;
    return idle >= 512u ? 0u : 512u - idle;
}

static void ui_status(struct xo_shell_status *s, u32 page) {
    u32 n = put(s->version, 0, XO_VERSION);
    (void)n;
    s->wifi = xo_wifi_online() ? 1u : wifi_joining ? 2u : 0u;     /* V1.56.0: 2, being joined. */
    /* The processor's temperature, asked every five seconds. */
    if (!ui.sensors_read || loop.uptime_ms - ui.sensors_at >= 5000u) {
        u32 degrees[4];
        ui.sensors_read = 1;
        ui.sensors_at = loop.uptime_ms;
        ui.degrees = xo_smc_sensors(degrees) ? 0 : degrees[0];
    }
    s->degrees = ui.degrees;
    s->bare = xo_menu_bare_bar();               /* V1.78.0: Réglages › Personnalisation. */
    if (weather.set && weather.known && loop.uptime_ms - weather.known_at < WEATHER_OLD_MS) {
        s->sky = xo_weather_sky(weather.now.code, weather.now.day) + 1u;
        s->fahrenheit = xo_menu_fahrenheit();
        s->outside = s->fahrenheit ? xo_weather_fahrenheit(weather.now.tenths) : weather.now.tenths;
    }
    /* The clock and the date, asked once a minute, counted in between. */
    if (!face.clock_known || loop.uptime_ms - face.clock_at >= 60000u) {
        struct xo_date local;
        face.clock_at = loop.uptime_ms;
        face.clock_known = !local_date(&local);
        face.clock_minutes = face.clock_known ? local.hour * 60u + local.minute : 0;
        face.date[0] = 0;
        if (face.clock_known) date_text(&local, face.date, sizeof(face.date));
    }
    s->clock[0] = 0;
    if (face.clock_known) {
        u32 m = (face.clock_minutes + (loop.uptime_ms - face.clock_at) / 60000u) % 1440u;
        s->clock[0] = (char)('0' + m / 600u);
        s->clock[1] = (char)('0' + m / 60u % 10u);
        s->clock[2] = ':';
        s->clock[3] = (char)('0' + m % 60u / 10u);
        s->clock[4] = (char)('0' + m % 10u);
        s->clock[5] = 0;
    }
    put(s->date, 0, face.date);
    /* M125: the memory in use, the processor's load. */
    u32 used = memory_used_mb();
    s->memory = used <= 512u ? used * 100u / 512u : 0xffu;
    ui_load();
    s->load = face.load;
    s->pointer = pointer.on && !loop.app_running;      /* V1.14.0. */
    s->pointer_x = pointer.x;
    s->pointer_y = pointer.y;
    s->keyboard = xo_usb_keyboard();                   /* V1.34.0: what is plugged in, for the top bar. */
    s->mouse = xo_usb_mouse_there();
    s->pads = xo_usb_pads();
    s->rest = 0;
    if (ui.resting) {
        u32 since = loop.uptime_ms - ui.rest_since;
        s->rest = since >= 2000u ? 256u : since * 256u / 2000u;
    }
    /* The last message the kernel wrote below the text menu: a note. */
    s->notice[0] = 0;
    for (u32 row = xo_console_rows(); !page && row-- > XO_MENU_MESSAGE_ROW && !s->notice[0];) {
        u32 end = 0;
        for (u32 column = 0; column < xo_console_cols() && column < sizeof(s->notice) - 1u; ++column) {
            s->notice[column] = (char)xo_console_peek(row, column);
            if (s->notice[column] != ' ') end = column + 1u;
        }
        s->notice[end] = 0;
    }
}

/* M125: a little note for what just happened around the console. */
static void ui_notes(u32 key) {
    if (key != face.key_seen) {
        if (face.frames) xo_shell_note(key ? "Cl\xe9 USB branch\xe9" "e" : "Cl\xe9 USB retir\xe9" "e", XO_ICON_USB, loop.uptime_ms);
        face.key_seen = key;
    }
    u32 wifi = xo_wifi_online();
    if (wifi != face.wifi_seen) {
        if (face.frames) xo_shell_note(wifi ? "Wi-Fi connect\xe9" : "Wi-Fi d\xe9" "connect\xe9", XO_ICON_WIFI, loop.uptime_ms);
        face.wifi_seen = wifi;
    }
}

/* M125: the screen going dark before the console switches off. */
/* V1.81.0 (the user's "l'écran d'extinction avec une petite animation"): after the fade, the start-up's animation
 * backwards (kernel/bootanim.c xo_boot_anim_farewell), straight on the image shown, each made apart first in
 * memory lent for it when there is some; a second and a half, then the dark. */
#define FAREWELL_SCRATCH_BYTES 0x200000u        /* As the start-up's: a 1080p's stage too. */
static void ui_farewell(void) {
    struct xo_boot_anim bye;
    for (u32 i = 0; i < sizeof(bye); ++i) ((u8 *)&bye)[i] = 0;
    bye.scratch = xo_heap_take(FAREWELL_SCRATCH_BYTES, XO_OWNER_KERNEL);
    bye.scratch_words = bye.scratch ? FAREWELL_SCRATCH_BYTES / 4u : 0u;
    u32 began = timebase_low(), frames = 0;
    for (;;) {
        u32 ms = (timebase_low() - began) / (XO_TIMEBASE_HZ / 1000u);
        u32 over = xo_boot_anim_farewell(&video, (volatile u32 *)video.base, &bye, ms);
        xo_flush_framebuffer(video.base, video.bytes);
        frames++;
        if (over || ms > 2 * XO_BOOT_FAREWELL_MS) break;
        xo_delay_ms(4);
    }
    if (bye.scratch) xo_heap_give(bye.scratch);
    char line[XO_NETLOG_WIDTH];
    log_number(line, "EXTINCTION : AU REVOIR ANIME, IMAGES ", frames, "");
    xo_netlog_line(line);
}

static void ui_goodbye(void) {
    if (!display || !ui.on || ui.app || !hidden_image()) return;
    if (chip_ui.on && !chip_ui.lost) {          /* V1.8.0: the hidden image did not follow; it does now. */
        xo_dma_sync((const void *)video.base, video.bytes);
        xo_spread_copy((volatile u32 *)XO_BACK_BASE, (const u32 *)video.base, video.bytes / 4u);
        chip_ui.on = 0;
    }
    for (u32 t = 32u; t <= 256u; t += 32u) {
        xo_shell_goodbye(&ui_canvas, t);
        xo_gfx_touch_all();
        api_gfx_present();
    }
    ui_farewell();                              /* V1.81.0. */
}
#endif

#ifndef XO_CRASH_TEST                           /* That build has no menu. */
/* V1.70.1 (the journal of the trial of V1.70.0: "DESSIN n MS" is the mean of every image, most of them the
 * background alone, and says nothing of what a face drawn again costs): the images of the interface by the chip,
 * those whose face was drawn again apart from those of the background alone; for each, the time to write the
 * face's orders (and the chosen card) and the time of the bands, as means and at most, in tenths of a millisecond. */
static struct {
    u32 count[2], write[2], bands[2], write_most[2], bands_most[2];
    /* V1.70.2: where a face's bands go, summed over the faces drawn again: each kind of order (all the bands'),
     * emptying the rows, the bands' times together, the longest band, the time from the first band given to the
     * last one done, the time to push the images out of the cache; how many bands, and of them thread 0's. */
    u32 faces, kind[XO_PAINT_KINDS], clear, together, longest, wall, flush, drawn, mine;
} redrawn;

/* V1.70.2: a face's bands, once all are done. */
static void redrawn_bands(const struct ui_band *set, u32 count, u32 wall_ticks, u32 flush_ticks) {
    u32 longest = 0;
    for (u32 k = 0; k < count; ++k) {
        for (u32 i = 0; i < XO_PAINT_KINDS; ++i) redrawn.kind[i] += set[k].spent[i];
        redrawn.clear += set[k].clear_tb;
        redrawn.together += set[k].whole_tb;
        if (set[k].whole_tb > longest) longest = set[k].whole_tb;
        redrawn.mine += set[k].mine;
    }
    redrawn.longest += longest;
    redrawn.wall += wall_ticks;
    redrawn.flush += flush_ticks;
    redrawn.drawn += count;
    redrawn.faces++;
}

static void redrawn_count(u32 face_too, u32 write_ticks, u32 band_ticks) {
    u32 k = face_too != 0u;
    redrawn.count[k]++;
    redrawn.write[k] += write_ticks;
    redrawn.bands[k] += band_ticks;
    if (write_ticks > redrawn.write_most[k]) redrawn.write_most[k] = write_ticks;
    if (band_ticks > redrawn.bands_most[k]) redrawn.bands_most[k] = band_ticks;
}

static void redrawn_part(char *line, u32 *n, const char *name, u32 ticks) {      /* `line`: XO_NETLOG_WIDTH signs. */
    *n = put_in(line, XO_NETLOG_WIDTH, *n, name);
    *n = put_dec_in(line, XO_NETLOG_WIDTH, *n, ticks / redrawn.faces / (XO_TIMEBASE_HZ / 10000u));
}

static void redrawn_log(void) {
    char line[XO_NETLOG_WIDTH];
    u32 tenth = XO_TIMEBASE_HZ / 10000u;
    if (redrawn.count[1]) {
        u32 n = put(line, 0, "FACE REDESSINEE : ");
        n = put_dec(line, n, redrawn.count[1]);
        n = put(line, n, " FOIS, ECRITE EN ");
        n = put_dec(line, n, redrawn.write[1] / redrawn.count[1] / tenth);
        n = put(line, n, " DIXIEMES DE MS, BANDES ");
        n = put_dec(line, n, redrawn.bands[1] / redrawn.count[1] / tenth);
        n = put(line, n, ", AU PLUS ");
        n = put_dec(line, n, redrawn.write_most[1] / tenth);
        n = put(line, n, " ET ");
        put_dec(line, n, redrawn.bands_most[1] / tenth);
        xo_netlog_line(line);
    }
    if (redrawn.count[0]) {
        u32 n = put(line, 0, "FOND SEUL : ");
        n = put_dec(line, n, redrawn.count[0]);
        n = put(line, n, " FOIS, BANDES ");
        n = put_dec(line, n, redrawn.bands[0] / redrawn.count[0] / tenth);
        n = put(line, n, " DIXIEMES DE MS, AU PLUS ");
        put_dec(line, n, redrawn.bands_most[0] / tenth);
        xo_netlog_line(line);
    }
    static u32 art_said;
    if (xo_shell_art_made() != art_said) {      /* V1.76.0: the arc's cards, their pictures made since power-on. */
        u32 n = put(line, 0, "ARC : IMAGES DES CARTES FAITES ");
        art_said = xo_shell_art_made();
        put_dec(line, n, art_said);
        xo_netlog_line(line);
    }
    if (redrawn.faces) {                        /* V1.70.2: for a face, in tenths of a millisecond. */
        u32 n = put(line, 0, "FACE : EFFACER ");
        n = put_dec(line, n, redrawn.clear / redrawn.faces / tenth);
        redrawn_part(line, &n, ", PLEINS ", redrawn.kind[0]);
        redrawn_part(line, &n, ", RONDS ", redrawn.kind[1]);
        redrawn_part(line, &n, ", VERRE ", redrawn.kind[XO_PAINT_KIND_GLASS]);
        redrawn_part(line, &n, ", CADRES ", redrawn.kind[2]);
        redrawn_part(line, &n, ", TEXTES ", redrawn.kind[4] + redrawn.kind[5]);
        redrawn_part(line, &n, ", PICTOS ", redrawn.kind[6]);
        redrawn_part(line, &n, ", AUTRES ", redrawn.kind[3] + redrawn.kind[9]);
        xo_netlog_line(line);
        n = put(line, 0, "FACE : BANDES ENSEMBLE ");
        n = put_dec(line, n, redrawn.together / redrawn.faces / tenth);
        redrawn_part(line, &n, ", LA PLUS LONGUE ", redrawn.longest);
        redrawn_part(line, &n, ", AU MUR ", redrawn.wall);
        redrawn_part(line, &n, ", VIDAGE ", redrawn.flush);
        n = put(line, n, ", FIL PRINCIPAL ");
        n = put_dec(line, n, redrawn.mine);
        n = put(line, n, " SUR ");
        put_dec(line, n, redrawn.drawn);
        xo_netlog_line(line);
    }
    for (u32 k = 0; k < 2u; ++k) redrawn.count[k] = redrawn.write[k] = redrawn.bands[k] = redrawn.write_most[k] = redrawn.bands_most[k] = 0;
    redrawn.faces = redrawn.clear = redrawn.together = redrawn.longest = redrawn.wall = redrawn.flush = redrawn.drawn = redrawn.mine = 0;
    for (u32 i = 0; i < XO_PAINT_KINDS; ++i) redrawn.kind[i] = 0;
}
#endif

static void ui_draw(u32 now) {
#ifdef XO_CRASH_TEST
    (void)now;                                  /* That build has no menu: its text stays. */
#else
    if (!display || !hidden_image()) return;
    if (boot_screen_on) return;                 /* V1.23.9: the logo has the screen until the start-up is over. */
    if (!ui.on) {
        if (!ui_list) ui_list = (struct xo_paint_list *)xo_heap_take(sizeof(struct xo_paint_list), XO_OWNER_KERNEL);
        if (!ui_backdrop) ui_backdrop = (struct xo_backdrop *)xo_heap_take(sizeof(struct xo_backdrop), XO_OWNER_KERNEL);
        if (!ui_list || !ui_backdrop) return;   /* No distributor: the text stays, as before the interface. */
        if (xo_gfx_begin(&video, drawing_target(), video.bytes)) return;
        if (xo_canvas_begin(&ui_canvas, &video, drawing_target())) {
            xo_gfx_stop();
            return;
        }
        xo_console_hold(1);
        ui.on = 1;
        ui.face = FACE_NONE;
        ui.pressed_at = loop.uptime_ms;
        xo_shell_reset();
        face.counted_since = loop.uptime_ms;
        face.period = XO_TIMEBASE_HZ / 60u;
        face.draw_est = XO_TIMEBASE_HZ / 100u;
        face.shown_tb = timebase_low() - XO_TIMEBASE_HZ;
        now = 1;
    }
    if (ui.app) return;
    /* V1.86.0 (the user's "VIBRE.XOA fonctionne mais je n'ai rien à l'écran qui me montre", 23 December 2026): a
     * program that writes text and draws nothing of its own stayed behind its launch's face, which only a
     * program's first image ended. Its first text ends it too: the page is then the program's. */
    if (launch.on && loop.app_running && xo_console_generation() != launch.text) launch_end();
    u32 page = loop.app_running || xo_menu_screen() != XO_MENU_MAIN;
    u32 key = xo_usb_storage_blocks() != 0u;                /* Without it, the key's cards are greyed. */
    xo_menu_set_key(key);
    u32 sum = page * 0x10000u + xo_menu_section() * 256u + xo_menu_selection() + xo_menu_backdrop() * 0x100000u
            + key * 0x1000000u + xo_menu_accent() * 0x4000000u + xo_theme_sets() * 0x2545f491u   /* V1.52.0. */
            + xo_console_generation() * 0x9e3779b1u;        /* V1.5.2: a page written again (its text). */
    /* V1.56.0: the Wi-Fi's mark blinks while it is joined; V1.56.1: one image each time, nothing more. */
    static u32 blink_seen;
    u32 blink = wifi_joining ? loop.uptime_ms / 500u + 1u : 0u;
    if (blink != blink_seen) {
        blink_seen = blink;
        face.pending = 1;
        face.cause = 1;
    }
    /* V1.66.1 (the journal of the trial of V1.66.0: not one card brought out by the chip, each change of card
     * counted as a change of the menu): choosing another card writes the text screen underneath again, and its
     * count is in the sum. On the main menu that text is not shown: what the face shows there, the chosen card
     * and that count aside, is what must not have changed. */
    u32 rest = sum - xo_menu_selection() - xo_console_generation() * 0x9e3779b1u, chosen_now = xo_menu_selection();
    /* V1.67.0 (the journal of the trial of V1.66.2: the user moves mostly along the lists of the pages, each row
     * chosen drawing the whole face again, 11 ms): a page's list too. What it shows, the chosen row aside, is
     * summed by kernel/shell.c, again only when the menu's own sum changed. */
    if (page) {
        if (sum != face.sum || !focus.page_known) {
            focus.page_rest = xo_shell_page_rest(&focus.page_chosen);
            focus.page_known = 1;
        }
        rest = focus.page_rest ? rest * 31u + focus.page_rest : 0u;
        chosen_now = focus.page_chosen;
    } else {
        focus.page_known = 0;
    }
    if (!now && focus.mode && !slide.on && rest && rest == focus.rest && chosen_now != focus.selection) {
        focus.due = 1;                                      /* V1.66.0: another card chosen, nothing else: the chip's. */
    } else if (now || sum != face.sum) {
        face.cause = now ? 0u : 1u;                         /* V1.5.3: asked (publish), or the menu changed. */
        face.pending = 1;
        face.busy_until = loop.uptime_ms + 400u;            /* What moves after a change. */
    }
    face.sum = sum;
    focus.selection = chosen_now;
    focus.rest = rest;
    /* The rest: minutes without a button (Réglages, Veille). */
    u32 minutes = xo_menu_rest_minutes();
    if (!ui.resting && minutes && loop.uptime_ms - ui.pressed_at >= minutes * 60000u) {
        ui.resting = 1;
        ui.rest_since = loop.uptime_ms;
        face.frozen_ms = loop.uptime_ms;
    }
    u32 rested = ui.resting && loop.uptime_ms - ui.rest_since >= 2000u;
    u32 motion = xo_menu_motion();
    u32 moving = xo_shell_moving(loop.uptime_ms, motion) || (int)(face.busy_until - loop.uptime_ms) > 0
                 || (ui.resting && !rested);
    u32 animated = xo_menu_backdrop() != XO_BACKDROP_STILL && !rested;
    if (ui_quiet) {                                 /* V1.56.1: while the Wi-Fi is joined, what changed only. */
        animated = 0;
        moving = (int)(face.busy_until - loop.uptime_ms) > 0;
    }
    u32 stirring = moving;                          /* V1.66.0: something of the face itself moves. */
    if (slide.on || focus.due || focus.on || arc.turning || arc.lighting || arc.levelling || launch.on == 1u) moving = 1;     /* V1.63.0, V1.66.0, V1.75.0, V1.77.0:
                                                             * an image at each blank while the chip moves. */
    u32 period = face.period ? face.period : XO_TIMEBASE_HZ / 60u;
    u32 wanted = moving || face.pending ? period : animated ? 4u * period : XO_TIMEBASE_HZ;
    u32 lead = face.draw_est + face.draw_est / 4u + XO_TIMEBASE_HZ / 1000u;
    u32 since = timebase_low() - face.shown_tb;
    if (since + lead < wanted) return;                      /* Not yet: thread 0 goes on with its turn. */
    if (bands_late()) return;                               /* V1.23.7: a late helper still reads what this would write. */
    /* V1.76.0: the arc's cards are pictures (kernel/art.c): the memory they are kept in, lent once; and one made
     * ahead at an image where nothing moves (a card of a section the arc may turn to), never while the Wi-Fi is
     * joined. */
    static u32 art_lent;
    if (!art_lent && xo_theme_value(XO_THEME_LAYOUT) == 3u) {
        u32 *room = xo_heap_take(ARC_ART_BYTES, XO_OWNER_KERNEL);
        art_lent = 1;
        xo_shell_art_room(room, room ? ARC_ART_BYTES / 4u : 0u);
        xo_netlog_line(room ? "ARC : MEMOIRE DES IMAGES DES CARTES PRETEE" : "ARC : PAS DE MEMOIRE POUR LES IMAGES DES CARTES");
    }
    if (art_lent && !moving && !face.pending && !ui_quiet && !page) xo_shell_art_ahead();
    /* V1.77.0: a program ran since the list "Reprendre" was read: where the films were left, read again. */
    if (recent_parts_due && !loop.app_running && !loop.working && !ui_quiet) recent_parts();
    u32 why = face.pending ? face.cause : moving ? 2u : animated ? 3u : 4u;
    face.causes[why]++;
    face.pending = 0;
    ui.refreshed = loop.uptime_ms;
    /* The blank this image will be shown at, and the time it is drawn for. */
    u32 due = since + lead, blanks = (due + period - 1u) / period;
    u32 ahead = blanks * period - since;
    u32 drawn_for = loop.uptime_ms + ahead / (XO_TIMEBASE_HZ / 1000u);
    struct xo_shell_status status;
    for (u32 i = 0; i < sizeof(status); ++i) ((u8 *)&status)[i] = 0;       /* V1.8.0: its bytes say a change. */
    ui_status(&status, page);
    ui_notes(key);
    u32 start = timebase_low(), when = ui.resting ? face.frozen_ms : drawn_for, by_chip = chip_ui.on && !chip_ui.lost, ok;
    if (by_chip) {
        /* V1.8.0: the background at half size, the face on its layer only
         * when it changed (the menu, a movement, the top bar's figures). */
        /* V1.63.1: the mouse's pointer is the chip's own object when it may be: the face is drawn without it. */
        struct xo_shell_status drawn = status;
        slide.arrow_on = slide.arrow_right && status.pointer && !status.rest;
        slide.arrow_x = status.pointer_x;
        slide.arrow_y = status.pointer_y;
        if (slide.arrow_on) drawn.pointer = drawn.pointer_x = drawn.pointer_y = 0;
        u32 said = 0x811c9dc5u;
        for (u32 i = 0; i < sizeof(drawn); ++i) said = (said ^ ((const u8 *)&drawn)[i]) * 0x01000193u;
        /* V1.63.0: the section or the page changes: the chip slides the face before out and the new one in. */
        u32 section = xo_menu_section(), forward = 0, begins = 0, shown_as = page ? XO_SHELL_PAGE : XO_SHELL_SECTIONS;
        u32 kind = slide.known ? slide_asked(slide.was_page, slide.was_section, page, section, XO_MENU_SECTIONS, &forward)
                               : SLIDE_NONE;
        /* V1.75.0: the arc's sections begin right under the top bar, as a page does: the same cut. */
        if (kind == SLIDE_SECTIONS && xo_theme_value(XO_THEME_LAYOUT) == 3u) kind = SLIDE_PAGE;
        if (kind != SLIDE_NONE) {
            /* V1.63.1: why not, counted for the journal: a pointer drawn on a face (1), something across the
             * cut on the face before (2), anything else (3). */
            u32 why_not = !slide.right || !chip_ui.face_ready || !motion || ui_quiet || ui.resting || drawn.rest
                          || !xo_theme_value(XO_THEME_SLIDE) ? 3u
                          : drawn.pointer || slide.was_pointer ? 1u : slide.crossed[kind] ? 2u : 0u;
            slide.asked++;
            if (why_not) slide.not[why_not]++;
            else begins = slide_start(kind, forward);
        }
        /* While it slides the face is drawn again only if the menu itself changed, and then at rest; what the top
         * bar says, and an image asked for nothing new, wait for its end (V1.63.1: they stopped it up to 66 ms). */
        /* V1.66.0: the chosen card apart, when the chip can and nothing of the face moves. */
        u32 apart = focus.right && !slide.on && rest && motion && !stirring && !drawn.rest && !ui.resting
                    && focus.blocked != rest + 1u
                    && !(xo_theme_value(XO_THEME_MOTION) >= 2u && xo_theme_value(XO_THEME_HALO));
        if (begins) {
            slide.focus_old = focus.mode && focus.shown ? focus.now : 0;   /* It leaves with the face it was on. */
            focus.mode = focus.on = focus.due = 0;
        }
        u32 layer_due = slide.on ? begins || !chip_ui.face_ready || sum != slide.drawn_sum
                                 : !chip_ui.face_ready || said != chip_ui.status_sum || why < 2u || why == 4u || stirring
                                   || apart != focus.asked;
        /* V1.75.0: the discs become the chip's, or the face's again; they go out under a page and while the screen rests. */
        if (arc_turn(section, page || drawn.rest || ui.resting)) layer_due = 1;
        xo_backdrop_prepare(ui_backdrop, chip_ui.back_width, chip_ui.back_height, when, xo_menu_backdrop());
        ground_turn(when, animated);                /* V1.64.0: a theme's picture is the chip's own ground. */
        slide.mark_start = start;                   /* V1.64.0: where an image's time goes, for the journal. */
        slide.mark_face = layer_due;
        u32 write_tb = timebase_low();              /* V1.70.1: the face written, then drawn in bands, timed apart. */
        if (layer_due) {
            chip_ui.status_sum = said;
            slide.drawn_sum = sum;
            xo_shell_apart(apart);
            focus.asked = apart;
            xo_paint_list_start(&chip_layer_canvas, ui_list);
            xo_shell_face(&chip_layer_canvas, drawn_for, shown_as, &drawn, slide.on ? 0u : motion);
            xo_paint_list_stop(&chip_layer_canvas);
            if (apart) {
                /* V1.66.0: is there a chosen card at rest on it? Else the face again, as before, and not asked
                 * again until the menu changes. */
                int fx, fy, fs, ft, fg;
                focus.mode = xo_shell_apart_card(&fx, &fy, &fs, &ft, &fg);
                if (!focus.mode) {
                    focus.blocked = rest + 1u;
                    focus.asked = 0;
                    xo_shell_apart(0);
                    xo_paint_list_start(&chip_layer_canvas, ui_list);
                    xo_shell_face(&chip_layer_canvas, drawn_for, shown_as, &drawn, motion);
                    xo_paint_list_stop(&chip_layer_canvas);
                } else {
                    focus_draw(1);
                }
            } else {
                focus.mode = 0;
            }
            if (begins && xo_paint_list_crosses(ui_list, (int)slide_cut(video.height, kind))) {
                /* Something of the new face is drawn across the cut: it comes as before, moved by the processor. */
                slide.on = 0;
                slide.count--;
                slide.not[2]++;
                xo_paint_list_start(&chip_layer_canvas, ui_list);
                xo_shell_face(&chip_layer_canvas, drawn_for, shown_as, &drawn, motion);
                xo_paint_list_stop(&chip_layer_canvas);
                slide.focus_old = 0;
            }
            if (slide.on) {
                xo_shell_settle(drawn_for);
                /* V1.66.2 (the trial of V1.66.1: three changes of card in five still drawn by the processor,
                 * those made within 0.4 s of a slide): the face is at rest from here on, the chip moves it; nothing
                 * of it is taken as still moving once the slide is over, and the chosen card is held apart at once. */
                if (begins) face.busy_until = loop.uptime_ms;
            }
            for (u32 k = 0; k < 2u; ++k) slide.crossed[k] = xo_paint_list_crosses(ui_list, (int)slide_cut(video.height, k));
            slide.was_pointer = drawn.pointer;
            face.lost += ui_list->lost;
        }
        if (focus.due && focus.mode && !layer_due) focus_draw(0);      /* V1.66.0: another card chosen. */
        focus.due = 0;
        slide.known = 1;
        slide.was_page = page;
        slide.was_section = section;
        slide.was_private = xo_menu_private() != 0u;
        u32 bands_tb = timebase_low();
        ok = chip_ui_bands(layer_due);
        redrawn_count(layer_due, bands_tb - write_tb, timebase_low() - bands_tb);
        if (layer_due && xo_menu_private()) xo_paint_list_wipe(ui_list);
        chip_ui.face_ready = ok && (layer_due || chip_ui.face_ready);
    } else {
        slide.on = slide.known = slide.arrow_on = chip_ui.scene_on = 0;    /* V1.63.0: the processor draws. */
        focus.mode = focus.on = focus.due = focus.asked = 0;                /* V1.66.0. */
        xo_shell_apart(0);
        xo_backdrop_prepare(ui_backdrop, video.width, video.height, when, xo_menu_backdrop());
        xo_paint_list_start(&ui_canvas, ui_list);
        xo_backdrop_lights(&ui_canvas, ui_backdrop);
        xo_shell_face(&ui_canvas, drawn_for, page ? XO_SHELL_PAGE : XO_SHELL_SECTIONS, &status, motion);
        xo_paint_list_stop(&ui_canvas);
        face.lost += ui_list->lost;
        ok = ui_bands_draw();
        if (xo_menu_private()) xo_paint_list_wipe(ui_list);     /* What is typed leaves the orders at once. */
    }
    u32 drew = timebase_low() - start;
    face.frames++;
    face.ticks += drew;
    face.draw_est = drew > face.draw_est ? drew : face.draw_est - face.draw_est / 16u;
    if (ok) {
        u32 before = timebase_low();
        if (by_chip) {
            slide.mark_drawn = before;
            if (present_sync) present_wait();       /* V1.8.0: the chip writes the image shown, at the blank. */
            chip_ui_show();
        } else {
            xo_gfx_touch_all();
            api_gfx_present();
        }
        face.show_ticks += timebase_low() - before;
        u32 blank = present_sync ? present_blank : timebase_low();
        u32 delta = blank - face.shown_tb;
        if (present_sync && delta > period / 2u && delta < period + period / 2u) face.period = (face.period * 3u + delta) / 4u;
        face.shown_tb = blank;
    }
    if (loop.uptime_ms - face.counted_since >= 10000u && face.frames) {
        char line[XO_NETLOG_WIDTH];
        u32 n = put(line, 0, "INTERFACE : ");
        n = put_dec(line, n, face.frames);
        n = put(line, n, " IMAGES EN 10 S, DESSIN ");
        n = put_dec(line, n, face.ticks / face.frames / (XO_TIMEBASE_HZ / 1000u));
        n = put(line, n, " MS, MONTRE EN ");
        n = put_dec(line, n, face.show_ticks / face.frames / (XO_TIMEBASE_HZ / 1000u));
        n = put(line, n, " MS, FILS AIDANTS ");
        n = put(line, n, face.helpers_off ? "ARRETES" : face.helped ? "OUI" : "NON");
        if (chip_ui.on && !chip_ui.lost) n = put(line, n, ", PAR LA PUCE");        /* V1.8.0. */
        if (face.lost) {
            n = put(line, n, ", ORDRES PERDUS ");
            n = put_dec(line, n, face.lost);
        }
        xo_netlog_line(line);
        n = put(line, 0, "INTERFACE : IMAGE DE L'ECRAN EN ");
        n = put_dec(line, n, face.period / (XO_TIMEBASE_HZ / 100000u));
        n = put(line, n, " CENTIEMES DE MS, CHARGE ");
        n = put_dec(line, n, face.load);
        put(line, n, " %");
        xo_netlog_line(line);
        n = put(line, 0, "INTERFACE : POURQUOI : DEMANDE ");       /* V1.5.3: what keeps it drawing. */
        n = put_dec(line, n, face.causes[0]);
        n = put(line, n, ", CHANGEMENT ");
        n = put_dec(line, n, face.causes[1]);
        n = put(line, n, ", MOUVEMENT ");
        n = put_dec(line, n, face.causes[2]);
        n = put(line, n, ", FOND ");
        n = put_dec(line, n, face.causes[3]);
        n = put(line, n, ", HORLOGE ");
        put_dec(line, n, face.causes[4]);
        xo_netlog_line(line);
        for (u32 i = 0; i < 5u; ++i) face.causes[i] = 0;
        redrawn_log();                                  /* V1.70.1. */
        if (slide.asked) {                              /* V1.63.0: what the chip slid, and how evenly. */
            n = put(line, 0, "GLISSEMENTS : ");
            n = put_dec(line, n, slide.count);
            n = put(line, n, " SUR ");                  /* V1.63.1: of how many asked, and why not the others. */
            n = put_dec(line, n, slide.asked);
            n = put(line, n, ", IMAGES ");
            n = put_dec(line, n, slide.frames);
            n = put(line, n, ", AU PLUS ");
            n = put_dec(line, n, slide.worst_tb / (XO_TIMEBASE_HZ / 1000u));
            n = put(line, n, " MS, SANS : SOURIS ");
            n = put_dec(line, n, slide.not[1]);
            n = put(line, n, ", COUPE ");
            n = put_dec(line, n, slide.not[2]);
            n = put(line, n, ", AUTRE ");
            put_dec(line, n, slide.not[3]);
            xo_netlog_line(line);
            if (slide.worst_tb) {                       /* V1.64.0: where the worst wait went. */
                n = put(line, 0, "GLISSEMENTS : LE PIRE : AILLEURS ");
                n = put_dec(line, n, slide.worst_away / (XO_TIMEBASE_HZ / 1000u));
                n = put(line, n, " MS, DESSIN ");
                n = put_dec(line, n, slide.worst_draw / (XO_TIMEBASE_HZ / 1000u));
                n = put(line, n, " MS, ECRAN ");
                n = put_dec(line, n, slide.worst_wait / (XO_TIMEBASE_HZ / 1000u));
                n = put(line, n, " MS, FACE REDESSINEE ");
                put_dec(line, n, slide.worst_face);
                xo_netlog_line(line);
            }
            slide.count = slide.frames = slide.worst_tb = slide.asked = slide.not[1] = slide.not[2] = slide.not[3] = 0;
        }
        if (focus.count || focus.mode) {                /* V1.66.0: the cards the chip brought out, and how evenly. */
            n = put(line, 0, "CARTE CHOISIE PAR LA PUCE : ");
            n = put_dec(line, n, focus.count);
            n = put(line, n, ", IMAGES ");
            n = put_dec(line, n, focus.frames);
            n = put(line, n, ", AU PLUS ");
            n = put_dec(line, n, focus.worst_tb / (XO_TIMEBASE_HZ / 1000u));
            put(line, n, " MS");
            xo_netlog_line(line);
            focus.count = focus.frames = focus.worst_tb = 0;
        }
        face.frames = face.ticks = face.show_ticks = face.helped = face.lost = 0;
        face.counted_since = loop.uptime_ms;
    }
#endif
}

static u32 cpu_version(void);

/* M124: the system's page: what the console is and how it is, read only. */
static void system_page(void) {
    struct xo_heap_state heap;
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts("MATERIEL ET TEMPERATURES\n\n");
    xo_console_color(XO_WHITE);
    xo_console_puts("PROCESSEUR : ");
    xo_console_puts(xo_hardware_cpu(cpu_version()));
    xo_console_puts(", ");
    xo_console_dec(threads_alive());
    xo_console_puts(" FILS ACTIFS SUR 6\n");
    xo_console_puts("TEMPERATURES : PROCESSEUR, PUCE GRAPHIQUE, MEMOIRE, CARTE\n");
    show_temperatures();
    xo_heap_state(&heap);
    xo_console_puts("\nMEMOIRE : 512 MO, ");
    xo_console_dec(xo_heap_is_open() ? (heap.total - heap.taken) >> 20 : 0);
    xo_console_puts(" MO A DISTRIBUER\n");
    xo_console_puts("IMAGE : ");
    xo_console_dec(video.width);
    xo_console_puts(" X ");
    xo_console_dec(video.height);
    xo_console_puts("\nWIFI : ");
    xo_console_puts(xo_wifi_online() ? "CONNECTE\n" : "NON CONNECTE\n");
    xo_console_puts("EN MARCHE DEPUIS : ");
    xo_console_dec(loop.uptime_ms / 3600000u);
    xo_console_puts(" H ");
    xo_console_dec(loop.uptime_ms / 60000u % 60u);
    xo_console_puts(" MIN\n");
    xo_console_color(XO_GREY);
    xo_console_puts("\nX : RELIRE     B : RETOUR\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
#ifndef XO_CRASH_TEST
    /* M125: the page's description, with its gauges. */
    char text[64], cpu[48];
    u32 degrees[4], known = !xo_smc_sensors(degrees), n;
    xo_view_begin(XO_VIEW_INFO, XO_ICON_CPU, "Mat\xe9riel et temp\xe9ratures");
    xo_view_place("Lu sur la console, rien n'y est r\xe9gl\xe9.");
    xo_french_line(xo_hardware_cpu(cpu_version()), cpu, sizeof(cpu), 1);
    n = put(text, 0, cpu);
    n = put(text, n, "  \xb7  ");
    n = put_dec(text, n, threads_alive());
    put(text, n, " fils sur 6");
    xo_view_row(XO_ICON_CPU, "Processeur", text, 0);
    n = put(text, 0, "512 Mo, ");
    n = put_dec(text, n, xo_heap_is_open() ? (heap.total - heap.taken) >> 20 : 0);
    put(text, n, " Mo libres");
    xo_view_row(XO_ICON_MEMORY, "M\xe9moire", text, 0);
    xo_view_row(XO_ICON_WIFI, "Wi-Fi", xo_wifi_online() ? "Connect\xe9" : "Non connect\xe9", 0);
    n = put_dec(text, 0, loop.uptime_ms / 3600000u);
    n = put(text, n, " h ");
    n = put_dec(text, n, loop.uptime_ms / 60000u % 60u);
    put(text, n, " min");
    xo_view_row(XO_ICON_PLAY, "En marche depuis", text, 0);
    static const char *const parts[4] = {"Processeur", "Puce graphique", "M\351moire", "Carte"};
    for (u32 i = 0; known && i < 4u; ++i) {
        n = put_dec(text, 0, degrees[i]);
        put(text, n, " \260C");
        xo_view_gauge(parts[i], degrees[i], 100u, text, degrees[i] >= 80u);
    }
    if (!known) xo_view_line("Temp\xe9ratures non lues.", XO_TONE_ALERT);
    if (face.load <= 100u) {
        n = put_dec(text, 0, face.load);
        put(text, n, " %");
        xo_view_gauge("Charge du processeur", face.load, 100u, text, face.load >= 90u);
    }
    u32 used = memory_used_mb();
    if (used > 512u) used = 0;
    n = put_dec(text, 0, used);
    put(text, n, " Mo");
    xo_view_gauge("M\351moire utilis\351e", used, 512u, text, used >= 480u);
    xo_view_key(XO_BUTTON_X, "Relire");
    xo_view_key(XO_BUTTON_B, "Retour");
#endif
}

/* V1.22.0 (the user's "si possible un picto des programmes"): each
 * program's pictogram and the name it gives itself (kernel/app.c,
 * xo_app_icon), kept here for the cards. */
#define ICON_BYTES XO_APP_ICON_BYTES
_Static_assert(XO_APP_ICON_LABEL == XO_MENU_PROGRAM_LABEL, "a program's name as the menu keeps it");
static u8 *program_icons;                       /* XO_MENU_PROGRAMS_MOST of them, borrowed once. */

/* M124: the programs at the key's root, for the section Programmes.
 * V1.22.0: those of the folder APP first, then the root's (one of the same
 * name only once), each with its pictogram and its name when it has them. */
static void programs_scan(void) {
    static char names[XO_MENU_PROGRAMS_MOST][XO_MENU_PROGRAM_NAME];
    static char labels[XO_MENU_PROGRAMS_MOST][XO_MENU_PROGRAM_LABEL];
    static const u8 *pictures[XO_MENU_PROGRAMS_MOST];
    struct xo_fat_entry list[16];
    u32 problem = 0, count = 0, folders[2] = {0, 0}, folder_count = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    if (fs && xo_app_folder(fs, &folders[0])) folder_count = 1;
    folders[folder_count++] = 0;
    if (fs && !program_icons) program_icons = (u8 *)xo_heap_take(XO_MENU_PROGRAMS_MOST * ICON_BYTES, XO_OWNER_KERNEL);
    for (u32 f = 0; fs && f < folder_count; ++f) {
        for (u32 skip = 0, more = 1; more && count < XO_MENU_PROGRAMS_MOST && skip < 1024u; skip += 16u) {
            u32 listed = 0;
            if (xo_fat_list(fs, folders[f], skip, list, 16u, &listed, &more)) break;
            for (u32 i = 0; i < listed && count < XO_MENU_PROGRAMS_MOST; ++i) {
                if (list[i].directory || !xo_app_is_program(list[i].name)) continue;
                u32 known = 0;
                for (u32 n = 0; n < count && !known; ++n) {
                    u32 k = 0;
                    while (k + 1u < XO_MENU_PROGRAM_NAME && names[n][k] && names[n][k] == list[i].name[k]) ++k;
                    known = names[n][k] == list[i].name[k];
                }
                if (known) continue;
                u32 k = 0;
                for (; k + 1u < XO_MENU_PROGRAM_NAME && list[i].name[k]; ++k) names[count][k] = list[i].name[k];
                names[count][k] = 0;
                labels[count][0] = 0;
                pictures[count] = 0;
                u8 *icon = program_icons ? program_icons + count * ICON_BYTES : 0;
                if (icon && xo_app_icon(fs, &list[i], icon)) {
                    for (k = 0; k + 1u < XO_MENU_PROGRAM_LABEL; ++k) labels[count][k] = (char)icon[8u + k];
                    labels[count][k] = 0;
                    pictures[count] = icon + 8u + XO_MENU_PROGRAM_LABEL;
                }
                count++;
            }
        }
    }
    xo_menu_set_programs(&names[0][0], &labels[0][0], pictures, count);
}

/* V1.26.0 (the user's "pour le dossier Games il faudra un nouvel onglet Jeux", 8 December 2026): the games
 * of the key. Each folder directly inside the key's folder Games that holds a program is a game: its
 * first program, the folder's name, and the pictogram and the name the program carries. Folders without
 * a program directly inside (Emulator, HomeBrew: what they hold lies deeper) are not games. Ten at most,
 * names longer than the menu keeps are left out; everything comes from the key and is taken as such. */
static u8 *game_icons;                          /* XO_MENU_PROGRAMS_MOST of them, borrowed once. */

/* ---- V1.26.0 (the user's decision of 8 December 2026: "si dans un dossier Games\Emulator il y a des ROM,
 * elles s'affichent dans le nouvel onglet Jeux") ----
 * The consoles of Games\Emulator\<maker>\<console> that hold games, first in the section Jeux; a console's
 * games, named by the cards beside them (gamelist.xml) or by their files; a game's card; a game given to its
 * console's emulator as its document, taken out of its .zip first. kernel/games.c reads; here only memory,
 * the menu and the program. Everything comes from the key and is taken as such; the journal never names a
 * game. */
#define GAMES_XML_MOST (4u << 20)
#define GAMES_ZIP_MOST (8u << 20)
#define GAMES_ROM_MOST (4u << 20)               /* A game out of its .zip: held in the kernel's memory. */
static struct {
    struct xo_console console[XO_MENU_CONSOLES_MOST];
    u32 consoles, open;                         /* Found; the one listed + 1 (0: none). */
    u32 key;                                    /* V1.83.0: the key's generation when they were found. */
    struct xo_game *games;                      /* XO_GAMES_MOST, borrowed once. */
    u32 *found;                                 /* V1.34.0: the search's rows (XO_GAMES_MOST), borrowed once. */
    struct xo_card *cards;
    u32 count, cards_count, xml_bytes;
    u8 *xml;                                    /* The listed console's gamelist.xml, while it is listed. */
    char heading[XO_MENU_CONSOLE_LABEL], title[XO_GAMES_LABEL], place[XO_MENU_CONSOLE_LABEL];
    char lines[XO_MENU_CARD_LINES][XO_MENU_CARD_WIDTH], note[XO_MENU_CARD_WIDTH];
    char text[2048];
    /* V1.32.0: each console's side (HomeBrew's: 1); the favourites' list shown (each row's console). */
    u8 homebrew[XO_MENU_CONSOLES_MOST];
    u32 favorites;
    u8 row_console[XO_FAVORITES_MOST];
    u32 xml_console;                            /* V1.33.0: the console whose cards are read (+ 1; 0 none). */
} shelf;

/* V1.32.0 (the user's "mettre des jeux en favoris"): the favourites, Games\FAVORIS.TXT (kernel/games.c reads and
 * writes its text; kernel/disk.c, xo_disk_key_replace, writes it whole). */
#define FAVORITES_FILE "FAVORIS.TXT"
#define FAVORITES_BYTES (XO_FAVORITES_MOST * (XO_FAVORITE_PLACE + XO_FAT_NAME_BYTES + XO_GAMES_LABEL + 4u))
static struct {
    u32 count;
    struct xo_favorite *list;                   /* XO_FAVORITES_MOST, borrowed once (the kernel's window is full). */
} fav;
static u8 fav_marks[XO_GAMES_MOST];             /* The list shown: 1 for a favourite. */
static void favorites_load(void);
/* V1.34.0: the room of the search in a list (X), borrowed once with the list's, given to the menu. */
static void search_room(void) {
    if (shelf.found) return;
    shelf.found = xo_heap_take(XO_GAMES_MOST * sizeof(u32), XO_OWNER_KERNEL);
    xo_menu_set_search_room(shelf.found, shelf.found ? XO_GAMES_MOST : 0u);
}
/* V1.33.0 (the user's "logo.png doit s'afficher sur la tuile"): the logo.png of a platform's folder, of a
 * console's, of HomeBrew's: decoded once a key (their transparency kept, xo_png_transparency), made the cards'
 * size (xo_games_scale_clear) and kept, each in a piece of its own; only read, never written. A file over 1 MiB
 * or 1 024 x 1 024 points, or that is not a picture, is left out. */
#define LOGO_FILE_MOST (1u << 20)
#define LOGO_POINTS (1024u * 1024u)
#define LOGO_SLOTS (2u * XO_MENU_CONSOLES_MOST + 1u)
static struct {
    u32 generation, cluster[LOGO_SLOTS], size[LOGO_SLOTS], tried[LOGO_SLOTS];
    u32 *points[LOGO_SLOTS];
} logos;
static const u32 *logo_for(struct xo_fat *fs, u32 folder, u32 *size);

static const char *console_name(const struct xo_console *c) { return c->kind ? c->kind->label : c->folder; }

static void consoles_scan(void) {
    static char labels[XO_MENU_CONSOLES_MOST][XO_MENU_CONSOLE_LABEL], texts[XO_MENU_CONSOLES_MOST][XO_MENU_CONSOLE_LABEL];
    static char makers[XO_MENU_CONSOLES_MOST][XO_MENU_CONSOLE_LABEL];
    u32 problem = 0, games = 0, emulator = 0, brew = 0, own = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    shelf.consoles = 0;
    shelf.key = xo_usb_storage_generation();
    if (fs && xo_app_folder_in(fs, 0, XO_GAMES_FOLDER, &games)) {
        if (xo_app_folder_in(fs, games, "EMULATOR", &emulator))
            shelf.consoles = xo_games_consoles(fs, emulator, shelf.console, XO_MENU_CONSOLES_MOST);
        own = shelf.consoles;                   /* V1.32.0: then HomeBrew's, the same way. */
        if (xo_app_folder_in(fs, games, "HOMEBREW", &brew))
            shelf.consoles += xo_games_consoles(fs, brew, shelf.console + own, XO_MENU_CONSOLES_MOST - own);
    }
    for (u32 c = 0; c < shelf.consoles; ++c) {
        shelf.homebrew[c] = c >= own;
        u32 k = 0;
        for (; k + 1u < XO_MENU_CONSOLE_LABEL && shelf.console[c].maker[k]; ++k) makers[c][k] = shelf.console[c].maker[k];
        makers[c][k] = 0;
    }
    for (u32 c = 0; c < shelf.consoles; ++c) {
        const struct xo_console *k = &shelf.console[c];
        char plain[XO_MENU_CONSOLE_LABEL];
        u32 n = put(labels[c], 0, console_name(k));
        n = put(labels[c], n, " \xb7 ");
        n = put_dec(labels[c], n, k->games);
        put(labels[c], n, k->games == 1u ? " jeu" : " jeux");
        xo_games_plain(console_name(k), plain, sizeof(plain));
        n = put(texts[c], 0, plain);
        n = put(texts[c], n, " : ");
        n = put_dec(texts[c], n, k->games);
        put(texts[c], n, k->games == 1u ? " JEU" : " JEUX");
    }
    if (shelf.open > shelf.consoles) shelf.open = 0;
    xo_menu_set_consoles(&labels[0][0], &texts[0][0], shelf.consoles);
    xo_menu_set_console_places(&makers[0][0], shelf.homebrew, shelf.consoles);
    /* V1.33.0: the logos, each console's and its platform's. */
    static const u32 *console_logo[XO_MENU_CONSOLES_MOST], *maker_logo[XO_MENU_CONSOLES_MOST];
    static u32 console_size[XO_MENU_CONSOLES_MOST], maker_size[XO_MENU_CONSOLES_MOST];
    u32 brew_size = 0;
    for (u32 c = 0; c < shelf.consoles; ++c) {
        u32 maker = 0, side = shelf.homebrew[c] ? brew : emulator;
        console_logo[c] = logo_for(fs, shelf.console[c].cluster, &console_size[c]);
        maker_logo[c] = shelf.console[c].maker[0] && xo_app_folder_in(fs, side, shelf.console[c].maker, &maker)
                        ? logo_for(fs, maker, &maker_size[c]) : 0;
        if (!maker_logo[c]) maker_size[c] = 0;
    }
    xo_menu_set_logos(console_logo, console_size, maker_logo, maker_size, shelf.consoles);
    const u32 *brew_logo = brew ? logo_for(fs, brew, &brew_size) : 0;
    xo_menu_set_homebrew_logo(brew_logo, brew_size);
    favorites_load();
    xo_menu_set_favorites(fav.count);
}

static void games_scan(void) {
    static char names[XO_MENU_PROGRAMS_MOST][XO_MENU_PROGRAM_NAME];
    static char folders[XO_MENU_PROGRAMS_MOST][XO_MENU_GAME_FOLDER];
    static char labels[XO_MENU_PROGRAMS_MOST][XO_MENU_PROGRAM_LABEL];
    static const u8 *pictures[XO_MENU_PROGRAMS_MOST];
    struct xo_fat_entry list[16], inside[16];
    u32 problem = 0, count = 0, games = 0, brew = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    if (!fs || !xo_app_folder_in(fs, 0, XO_GAMES_FOLDER, &games)) fs = 0;
    if (fs && !game_icons) game_icons = (u8 *)xo_heap_take(XO_MENU_PROGRAMS_MOST * ICON_BYTES, XO_OWNER_KERNEL);
    /* V1.33.0 (the user's "[son jeu] doit se trouver dedans"): those of Games\HomeBrew too, all in HomeBrew's card. */
    u32 brew_there = fs && xo_app_folder_in(fs, games, "HOMEBREW", &brew);
    for (u32 side = 0; side < 2u; ++side)
    for (u32 skip = 0, more = 1; fs && (!side || brew_there) && more && count < XO_MENU_PROGRAMS_MOST && skip < 256u;
         skip += 16u) {
        u32 listed = 0;
        const char *before = side ? "HomeBrew/" : "";
        u32 shift = side ? 9u : 0u;
        if (xo_fat_list(fs, side ? brew : games, skip, list, 16u, &listed, &more)) break;
        for (u32 i = 0; i < listed && count < XO_MENU_PROGRAMS_MOST; ++i) {
            u32 length = 0, found = 0, more_inside = 1;
            if (!list[i].directory || list[i].name[0] == '.') continue;
            while (length < XO_FAT_NAME_BYTES && list[i].name[length]) ++length;
            if (!length || shift + length + 1u > XO_MENU_GAME_FOLDER) continue;
            for (u32 at = 0; !found && more_inside && at < 64u; at += 16u) {
                u32 held = 0;
                if (xo_fat_list(fs, list[i].cluster, at, inside, 16u, &held, &more_inside)) break;
                for (u32 k = 0; k < held && !found; ++k) {
                    u32 n = 0;
                    if (inside[k].directory || !xo_app_is_program(inside[k].name)) continue;
                    while (n < XO_FAT_NAME_BYTES && inside[k].name[n]) ++n;
                    if (!n || n + 1u > XO_MENU_PROGRAM_NAME) continue;
                    for (u32 c = 0; c <= n; ++c) names[count][c] = c < n ? inside[k].name[c] : 0;
                    for (u32 c = 0; c < shift; ++c) folders[count][c] = before[c];
                    for (u32 c = 0; c <= length; ++c) folders[count][shift + c] = c < length ? list[i].name[c] : 0;
                    labels[count][0] = 0;
                    pictures[count] = 0;
                    u8 *icon = game_icons ? game_icons + count * ICON_BYTES : 0;
                    if (icon && xo_app_icon(fs, &inside[k], icon)) {
                        u32 c = 0;
                        for (; c + 1u < XO_MENU_PROGRAM_LABEL; ++c) labels[count][c] = (char)icon[8u + c];
                        labels[count][c] = 0;
                        pictures[count] = icon + 8u + XO_MENU_PROGRAM_LABEL;
                    }
                    found = 1;
                }
                if (!held) break;
            }
            count += found;
        }
        if (!listed) break;
    }
    xo_menu_set_games(&names[0][0], &folders[0][0], &labels[0][0], pictures, count);
    consoles_scan();                            /* V1.26.0. */
}

static void run_program(struct xo_fat *fs, const struct xo_fat_entry *file, u32 source, u32 directory, u32 media);
static u32 waiting_program(void);
static void game_picture_new_list(void);
static void game_picture_settle(void);
static void game_picture_let_go(void);

/* ---- V1.26.0: a console's games, a game's card, a game played (see consoles_scan) ---- */
static u32 name_is(const char *a, const char *b) {
    u32 k = 0;
    for (; a[k] && b[k]; ++k) {
        u32 x = (u8)a[k], y = (u8)b[k];
        if ((x >= 'a' && x <= 'z' ? x - 32u : x) != (y >= 'a' && y <= 'z' ? y - 32u : y)) return 0;
    }
    return !a[k] && !b[k];
}

/* The file `name` (any case) of the folder `folder`; its place and size. */
static u32 file_in(struct xo_fat *fs, u32 folder, const char *name, u32 *cluster, u32 *size) {
    struct xo_fat_entry page[16];
    for (u32 skip = 0, more = 1; more && skip < 8192u;) {
        u32 got = 0;
        if (xo_fat_list(fs, folder, skip, page, 16u, &got, &more) || !got) break;
        for (u32 i = 0; i < got; ++i)
            if (!page[i].directory && name_is(page[i].name, name)) {
                *cluster = page[i].cluster;
                *size = page[i].size;
                return 1;
            }
        skip += got;
    }
    return 0;
}

/* ---- V1.32.0: a console's place, the favourites, a game's saved state ---- */
static u32 text_in(char *out, u32 n, u32 room, const char *text) {
    for (u32 i = 0; text && text[i]; ++i) {
        if (n + 1u >= room) return room;
        out[n++] = text[i];
    }
    out[n] = 0;
    return n;
}

/* "Emulator/Nintendo/Nes" (from the folder Games); 0 when it does not fit. */
static u32 console_place(u32 c, char *out, u32 room) {
    if (c >= shelf.consoles) return 0;
    const struct xo_console *k = &shelf.console[c];
    u32 n = text_in(out, 0, room, shelf.homebrew[c] ? "HomeBrew" : "Emulator");
    if (k->maker[0]) {
        n = text_in(out, n, room, "/");
        n = text_in(out, n, room, k->maker);
    }
    n = text_in(out, n, room, "/");
    n = text_in(out, n, room, k->folder);
    return n < room ? n : 0u;
}

/* The console of a row of the list shown: its own, or (the favourites) each row's. */
static u32 shelf_console(u32 row) {
    if (shelf.favorites) return row < XO_FAVORITES_MOST ? shelf.row_console[row] : XO_MENU_CONSOLES_MOST;
    return shelf.open ? shelf.open - 1u : XO_MENU_CONSOLES_MOST;
}

static u32 shelf_shown(void) { return shelf.open || shelf.favorites; }

static u32 favorite_at(const char *place, const char *file) {
    for (u32 k = 0; k < fav.count; ++k)
        if (name_is(fav.list[k].place, place) && name_is(fav.list[k].file, file)) return k + 1u;
    return 0;
}

static void last_load(struct xo_fat *fs, u32 games);
static void recents_load(struct xo_fat *fs);
static void recents_named(void);
static void recent_parts(void);

static void favorites_load(void) {
    u32 problem = 0, games = 0, cluster = 0, size = 0, done = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    fav.count = 0;
    if (!fav.list) fav.list = xo_heap_take(XO_FAVORITES_MOST * sizeof(struct xo_favorite), XO_OWNER_KERNEL);
    recents_load(fs);                           /* V1.77.0: what was played last, of every kind. */
    if (!fav.list || !fs || !xo_app_folder_in(fs, 0, XO_GAMES_FOLDER, &games)) {
        recents_named();
        recent_parts();
        return;
    }
    last_load(fs, games);                       /* V1.54.0. */
    if (!file_in(fs, games, FAVORITES_FILE, &cluster, &size) && !file_in(fs, games, FAVORITES_FILE ".new", &cluster, &size))
        return;
    if (!size || size > FAVORITES_BYTES) return;
    u8 *text = xo_heap_take(size, XO_OWNER_KERNEL);
    if (!text) return;
    if (!xo_fat_read(fs, cluster, size, 0, text, size, &done) && done == size)
        fav.count = xo_favorites_read(text, size, fav.list, XO_FAVORITES_MOST);
    xo_heap_give(text);
}

static void game_picture_settle(void);

/* The logo of the folder `folder` (its logo.png), decoded once a key; its size, width | height << 16. */
LITTLE static const u32 *logo_for(struct xo_fat *fs, u32 folder, u32 *size) {
    u32 generation = xo_usb_storage_generation(), cluster = 0, bytes = 0, done = 0, slot = LOGO_SLOTS;
    *size = 0;
    if (!fs || !folder) return 0;
    if (logos.generation != generation) {               /* Another key: the logos go. */
        for (u32 i = 0; i < LOGO_SLOTS; ++i) {
            if (logos.points[i]) xo_heap_give(logos.points[i]);
            logos.points[i] = 0;
            logos.cluster[i] = logos.size[i] = logos.tried[i] = 0;
        }
        logos.generation = generation;
    }
    for (u32 i = 0; i < LOGO_SLOTS && slot == LOGO_SLOTS; ++i)
        if (logos.tried[i] && logos.cluster[i] == folder) slot = i;
    if (slot < LOGO_SLOTS) {
        *size = logos.size[slot];
        return logos.points[slot];
    }
    for (u32 i = 0; i < LOGO_SLOTS && slot == LOGO_SLOTS; ++i)
        if (!logos.tried[i]) slot = i;
    if (slot == LOGO_SLOTS) return 0;
    logos.tried[slot] = 1;
    logos.cluster[slot] = folder;
    if (!file_in(fs, folder, "logo.png", &cluster, &bytes) || !bytes || bytes > LOGO_FILE_MOST) return 0;
    /* The decoders keep their tables in static memory: the game pictures' helper is waited for first. */
    game_picture_settle();
    u32 work_bytes = LOGO_FILE_MOST + 5u * LOGO_POINTS;
    u8 *area = xo_heap_take(LOGO_FILE_MOST + work_bytes + 4u * LOGO_POINTS, XO_OWNER_KERNEL);
    if (!area) return 0;
    u8 *file = area, *work = area + LOGO_FILE_MOST;
    u32 *points = (u32 *)(area + LOGO_FILE_MOST + work_bytes), w = 0, h = 0;
    u32 ok = !xo_fat_read(fs, cluster, bytes, 0, file, bytes, &done) && done == bytes;
    xo_png_transparency = 1;
    ok = ok && !xo_png_decode(file, bytes, points, LOGO_POINTS, work, work_bytes, &w, &h);
    xo_png_transparency = 0;
    if (ok) {
        /* Inside the smallest tile (kernel/shell.c: 120 points of 720, 180 of 1 080), its words under it. */
        u32 box_w = video.height >= 1000u ? 180u : 120u, box_h = video.height >= 1000u ? 110u : 74u, ow = 0, oh = 0;
        xo_games_fit(w, h, box_w, box_h, &ow, &oh);
        if (ow > box_w || oh > box_h || !ow || !oh) ok = 0;
        u32 *kept = ok ? xo_heap_take(ow * oh * 4u, XO_OWNER_KERNEL) : 0;
        if (kept && xo_games_scale_clear(points, w, h, kept, ow, oh)) {
            logos.points[slot] = kept;
            logos.size[slot] = ow | oh << 16;
        } else if (kept) {
            xo_heap_give(kept);
        }
    }
    xo_heap_give(area);
    *size = logos.size[slot];
    return logos.points[slot];
}

static u32 fatx_stamp(void);

static u32 favorites_save(void) {
    char line[XO_NETLOG_WIDTH];
    u32 written = 0, code = 0xffu;
    u8 *text = xo_heap_take(FAVORITES_BYTES, XO_OWNER_KERNEL);
    u32 bytes = text ? xo_favorites_write(fav.list, fav.count, text, FAVORITES_BYTES) : 0u;
    if (text && (bytes || !fav.count)) code = xo_disk_key_replace("Games", FAVORITES_FILE, text, bytes, fatx_stamp(), &written);
    if (text) xo_heap_give(text);
    u32 n = put(line, 0, code ? "JEUX : FAVORIS NON ECRITS, CODE " : "JEUX : FAVORIS ECRITS, ");
    n = put_dec(line, n, code ? code : fav.count);
    put(line, n, code ? "" : " JEUX");
    xo_netlog_line(line);
    return code;
}

/* A game's file in its console's folder Saves (or its ".new"): its place and size. */
static u32 game_kept(struct xo_fat *fs, u32 console_folder, const char *file, u32 kind, u32 *cluster, u32 *size) {
    char name[XO_FAT_NAME_BYTES], fresh[XO_FAT_NAME_BYTES + 8u];
    u32 saves = 0;
    xo_games_save_name(file, kind == XO_GAME_STATE ? ".sta" : ".srm", name, sizeof(name));
    u32 n = text_in(fresh, 0, sizeof(fresh), name);
    text_in(fresh, n, sizeof(fresh), ".new");
    return fs && xo_app_folder_in(fs, console_folder, "SAVES", &saves)
           && (file_in(fs, saves, name, cluster, size) || file_in(fs, saves, fresh, cluster, size));
}

static void games_open(u32 index) {
    char line[XO_NETLOG_WIDTH];
    u32 problem = 0, cluster = 0, size = 0, matched = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    game_picture_new_list();                    /* V1.27.0: its pictures go too. */
    if (shelf.xml) xo_heap_give(shelf.xml);     /* The console listed before: its cards go. */
    shelf.xml = 0;
    shelf.xml_bytes = shelf.cards_count = shelf.count = shelf.open = shelf.favorites = shelf.xml_console = 0;
    if (!fs || index >= shelf.consoles) return;
    if (!shelf.games) shelf.games = xo_heap_take(XO_GAMES_MOST * sizeof(struct xo_game), XO_OWNER_KERNEL);
    search_room();
    if (!shelf.cards) shelf.cards = xo_heap_take(XO_GAMES_MOST * sizeof(struct xo_card), XO_OWNER_KERNEL);
    if (!shelf.games || !shelf.cards) {
        xo_netlog_line("JEUX : PAS DE MEMOIRE POUR LA LISTE");
        return;
    }
    const struct xo_console *c = &shelf.console[index];
    loop.working++;                             /* The pad's buttons wait. */
    shelf.count = xo_games_list(fs, c->cluster, c->kind, shelf.games, XO_GAMES_MOST);
    if (file_in(fs, c->cluster, "gamelist.xml", &cluster, &size) && size && size <= GAMES_XML_MOST) {
        u32 done = 0;
        shelf.xml = xo_heap_take(size, XO_OWNER_KERNEL);
        if (shelf.xml && !xo_fat_read(fs, cluster, size, 0, shelf.xml, size, &done) && done == size) {
            shelf.xml_bytes = size;
            shelf.cards_count = xo_cards_index(shelf.xml, size, shelf.cards, XO_GAMES_MOST);
            matched = xo_cards_match(shelf.xml, size, shelf.cards, shelf.cards_count, shelf.games, shelf.count);
        } else if (shelf.xml) {
            xo_heap_give(shelf.xml);
            shelf.xml = 0;
        }
    }
    xo_games_sort(shelf.games, shelf.count);
    loop.working--;
    shelf.open = index + 1u;
    put(shelf.heading, 0, console_name(c));
    u32 n = put(line, 0, "JEUX : ");
    n = put_dec(line, n, shelf.count);
    n = put(line, n, " JEUX, ");
    n = put_dec(line, n, matched);
    n = put(line, n, " AVEC UNE FICHE SUR ");
    put_dec(line, n, shelf.cards_count);
    xo_netlog_line(line);
    char place[XO_FAVORITE_PLACE];               /* V1.32.0: its favourites marked. */
    u32 known = console_place(index, place, sizeof(place));
    for (u32 i = 0; i < shelf.count; ++i) fav_marks[i] = known && favorite_at(place, shelf.games[i].file);
    xo_menu_game_list_marked(shelf.heading, shelf.games->label, sizeof(struct xo_game), shelf.count, 0, fav_marks);
}

/* V1.32.0: the favourites, of every console, as a list; those no longer on the key are left out. */
/* V1.33.0 (the user's "dans favoris pas d'image ni de description"): the cards of the console of a favourites'
 * row, read when that row is chosen: its gamelist.xml (as games_open reads it), matched to its rows only (they
 * follow each other: the list is in the consoles' order); the other rows get no card meanwhile. */
static void game_picture_new_list(void);
LITTLE static void favorite_cards(u32 row) {
    u32 problem = 0, cluster = 0, size = 0, done = 0;
    if (!shelf.favorites || row >= shelf.count) return;
    u32 c = shelf.row_console[row];
    if (c >= shelf.consoles || shelf.xml_console == c + 1u) return;
    struct xo_fat *fs = xo_disk_volume(&problem);
    game_picture_new_list();                    /* Pictures of another console's folder: none kept. */
    if (shelf.xml) xo_heap_give(shelf.xml);
    shelf.xml = 0;
    shelf.xml_bytes = shelf.cards_count = 0;
    shelf.xml_console = c + 1u;
    for (u32 i = 0; i < shelf.count; ++i) shelf.games[i].card = 0;
    if (!fs || !shelf.cards) return;
    if (!file_in(fs, shelf.console[c].cluster, "gamelist.xml", &cluster, &size) || !size || size > GAMES_XML_MOST) return;
    shelf.xml = xo_heap_take(size, XO_OWNER_KERNEL);
    if (!shelf.xml || xo_fat_read(fs, cluster, size, 0, shelf.xml, size, &done) || done != size) {
        if (shelf.xml) xo_heap_give(shelf.xml);
        shelf.xml = 0;
        return;
    }
    shelf.xml_bytes = size;
    shelf.cards_count = xo_cards_index(shelf.xml, size, shelf.cards, XO_GAMES_MOST);
    u32 first = row, last = row;
    while (first && shelf.row_console[first - 1u] == c) --first;
    while (last + 1u < shelf.count && shelf.row_console[last + 1u] == c) ++last;
    xo_cards_match(shelf.xml, size, shelf.cards, shelf.cards_count, shelf.games + first, last - first + 1u);
}

/* V1.54.0: the last game played (Games\DERNIER.TXT, written as the favourites are), for the card "Reprendre".
 * V1.76.0 (the interface "Arc", its row "Reprendre"): the games played before it too, the latest first.
 * V1.77.0 (the user's "les films et la musique dans « Reprendre », et les barres d'avancement"): what was played
 * last of every kind, games, films and sounds, in the key's APP\DERNIERS.TXT (kernel/games.c, xo_recents_*);
 * without that file, the last game of Games\DERNIER.TXT as before. How far a film was left comes from the film
 * player's own save (xo_film_part): it is the one that knows, and that goes on from there. */
#define LAST_FILE "DERNIER.TXT"
#define RECENTS_FILE "DERNIERS.TXT"
#define RECENTS_FOLDER "APP"                    /* Before V1.86.0; since: XENONOS\\Systeme when it is there. */
#define RECENTS_HOME "XENONOS/SYSTEME"
#define RECENTS_BYTES (XO_MENU_RECENTS * (XO_FAVORITE_PLACE + XO_FAT_NAME_BYTES + XO_GAMES_LABEL + 32u))
static struct xo_recent recents[XO_MENU_RECENTS];
static u32 recent_count, recents_read, recent_part[XO_MENU_RECENTS], recent_parts_due;

/* V1.86.0: where the list is: XENONOS\Systeme when the key has it, else APP (as before). */
static u32 recents_place(struct xo_fat *fs, u32 *folder) {
    return xo_place_new(fs, XO_PLACE_SYSTEM, folder) || xo_app_folder_in(fs, 0, RECENTS_FOLDER, folder);
}

static const char *recents_path(void) {
    u32 problem = 0, folder = 0;
    return xo_place_new(xo_disk_volume(&problem), XO_PLACE_SYSTEM, &folder) ? RECENTS_HOME : RECENTS_FOLDER;
}

/* The list of `list` (`count` games, their places and files): the favourites', or the last game's. */
static void shelf_from(const struct xo_favorite *list, u32 count, const char *heading);

static void favorites_open(void) { shelf_from(fav.list, fav.count, "Favoris"); }

static void shelf_from(const struct xo_favorite *list, u32 count, const char *heading) {
    char line[XO_NETLOG_WIDTH], place[XO_FAVORITE_PLACE];
    u32 problem = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    game_picture_new_list();
    if (shelf.xml) xo_heap_give(shelf.xml);
    shelf.xml = 0;
    shelf.xml_bytes = shelf.cards_count = shelf.count = shelf.open = shelf.favorites = shelf.xml_console = 0;
    if (!fs) return;
    if (!shelf.games) shelf.games = xo_heap_take(XO_GAMES_MOST * sizeof(struct xo_game), XO_OWNER_KERNEL);
    search_room();
    if (!shelf.cards) shelf.cards = xo_heap_take(XO_GAMES_MOST * sizeof(struct xo_card), XO_OWNER_KERNEL);
    if (!shelf.games) return;
    loop.working++;
    /* V1.33.0: console after console (their cards are read one console at a time). */
    for (u32 c = 0; c < shelf.consoles; ++c)
    for (u32 k = 0; list && k < count && shelf.count < XO_FAVORITES_MOST; ++k) {
        u32 cluster = 0, size = 0;
        if (!console_place(c, place, sizeof(place)) || !name_is(place, list[k].place)) continue;
        if (!file_in(fs, shelf.console[c].cluster, list[k].file, &cluster, &size)) continue;
        struct xo_game *g = &shelf.games[shelf.count];
        put(g->file, 0, list[k].file);
        put(g->label, 0, list[k].label[0] ? list[k].label : list[k].file);
        g->cluster = cluster;
        g->size = size;
        g->card = 0;
        shelf.row_console[shelf.count] = (u8)c;
        fav_marks[shelf.count++] = list == fav.list || favorite_at(list[k].place, list[k].file);
    }
    loop.working--;
    shelf.favorites = 1;
    put(shelf.heading, 0, heading);
    u32 n = put(line, 0, list == fav.list ? "JEUX : FAVORIS, " : "JEUX : DERNIER JEU, ");
    n = put_dec(line, n, shelf.count);
    n = put(line, n, " SUR ");
    put_dec(line, n, count);
    xo_netlog_line(line);
    if (shelf.count) favorite_cards(0);
    /* V1.50.0 (the user's "affiche de quelle console elles viennent"): each row's console named. */
    xo_menu_game_list_consoles(shelf.heading, shelf.games->label, sizeof(struct xo_game), shelf.count, 0, fav_marks,
                               shelf.row_console);
}

static void game_card(void);

/* V1.32.0: Y on a game: a favourite, or no longer one; the file written at once. */
static void favorite_toggle(void) {
    char place[XO_FAVORITE_PLACE];
    u32 row = xo_menu_game_row(), on_card = xo_menu_screen() == XO_MENU_GAME_CARD;
    if (!shelf_shown() || row >= shelf.count) return;
    const struct xo_game *g = &shelf.games[row];
    if (!fav.list || !console_place(shelf_console(row), place, sizeof(place))) return;
    u32 at = favorite_at(place, g->file);
    if (at) {
        for (u32 k = at; k < fav.count; ++k) fav.list[k - 1u] = fav.list[k];
        fav.count--;
    } else if (fav.count < XO_FAVORITES_MOST) {
        struct xo_favorite *f = &fav.list[fav.count++];
        put(f->place, 0, place);
        put(f->file, 0, g->file);
        put(f->label, 0, g->label);
    }
    favorites_save();
    xo_menu_set_favorites(fav.count);
    if (shelf.favorites && at) {                 /* Taken out of the favourites' list: the list again. */
        favorites_open();
        return;
    }
    if (row < XO_GAMES_MOST) fav_marks[row] = !at;
    if (on_card) game_card();
    else xo_menu_game_list_again();
}

static void card_line(u32 *count, const char *a, const char *b) {
    if (*count >= XO_MENU_CARD_LINES) return;
    u32 n = put(shelf.lines[*count], 0, a);
    put(shelf.lines[*count], n, b);
    ++*count;
}

static u32 card_field(const struct xo_card *card, u32 field, char *out, u32 room) {
    return card ? xo_cards_text(shelf.xml, shelf.xml_bytes, card, field, out, room) : 0;
}

/* V1.50.0: a fact of the card, its name then its value; none when the value is empty. They are written in
 * shelf.text once the summary it held is cut into the card's lines (the kernel's window is nearly full). */
typedef char card_facts_fit[XO_MENU_CARD_FACTS * 2u * XO_MENU_CARD_WIDTH <= sizeof(shelf.text) ? 1 : -1];
static void card_fact(u32 *count, const char *name, const char *value) {
    char (*facts)[2][XO_MENU_CARD_WIDTH] = (char (*)[2][XO_MENU_CARD_WIDTH])shelf.text;
    if (*count >= XO_MENU_CARD_FACTS || !value[0]) return;
    put_in(facts[*count][0], XO_MENU_CARD_WIDTH, 0, name);
    put_in(facts[*count][1], XO_MENU_CARD_WIDTH, 0, value);
    ++*count;
}

/* V1.50.0 (the user's "améliore l'affichage des fiches ROM, et affiche de quelle console elles viennent"): the
 * card's facts (year, players, genre, studios, file) as a table, the console it comes from given by its number
 * (kernel/menu.c says where it is, its logo and its name), the summary as a paragraph. */
SMALL static void game_card(void) {
    u32 row = xo_menu_game_row(), count = 0, facts = 0, problem = 0, cluster = 0, size = 0;
    if (!shelf_shown() || row >= shelf.count || shelf_console(row) >= shelf.consoles) return;
    const struct xo_game *g = &shelf.games[row];
    const struct xo_console *c = &shelf.console[shelf_console(row)];
    favorite_cards(row);                        /* V1.33.0: a favourite's card too. */
    const struct xo_card *card = shelf.xml && g->card && g->card <= shelf.cards_count ? &shelf.cards[g->card - 1u] : 0;
    /* V1.32.0: a state kept when it was left: A takes it up, X starts anew. */
    u32 saved = game_kept(xo_disk_volume(&problem), c->cluster, g->file, XO_GAME_STATE, &cluster, &size);
    char date[24], players[16], genre[XO_MENU_CARD_WIDTH], maker[XO_MENU_CARD_WIDTH], seller[XO_MENU_CARD_WIDTH];
    put(shelf.title, 0, g->label);
    put(shelf.place, 0, shelf.favorites ? console_name(c) : shelf.heading);
    if (!card) {
        card_line(&count, "Pas de fiche pour ce jeu.", "");
    } else {
        card_field(card, XO_CARD_DATE, date, sizeof(date));
        card_field(card, XO_CARD_PLAYERS, players, sizeof(players));
        card_field(card, XO_CARD_GENRE, genre, sizeof(genre));
        card_field(card, XO_CARD_DEVELOPER, maker, sizeof(maker));
        card_field(card, XO_CARD_PUBLISHER, seller, sizeof(seller));
        u32 year = date[0] >= '0' && date[0] <= '9' && date[1] >= '0' && date[1] <= '9' && date[2] >= '0' && date[2] <= '9'
                   && date[3] >= '0' && date[3] <= '9';
        date[year ? 4 : 0] = 0;
        if (card_field(card, XO_CARD_DESC, shelf.text, sizeof(shelf.text))) {
            u32 start[XO_MENU_CARD_LINES], length[XO_MENU_CARD_LINES], cut = 0;
            u32 lines = xo_games_wrap(shelf.text, XO_MENU_CARD_WIDTH - 5u, start, length, XO_MENU_CARD_LINES - count, &cut);
            for (u32 i = 0; i < lines && count < XO_MENU_CARD_LINES; ++i, ++count) {
                u32 k = 0;
                for (; k < length[i] && k + 4u < XO_MENU_CARD_WIDTH; ++k) shelf.lines[count][k] = shelf.text[start[i] + k];
                if (cut && i + 1u == lines) for (u32 d = 0; d < 3u; ++d) shelf.lines[count][k++] = '.';
                shelf.lines[count][k] = 0;
            }
        }
        char how_many[24];                      /* "1-2" said "1 à 2". */
        u32 n = 0;
        for (u32 k = 0; players[k] && n + 4u < sizeof(how_many); ++k) {
            if (players[k] == '-') n = put(how_many, n, " \xe0 ");
            else how_many[n++] = players[k];
        }
        how_many[n] = 0;
        card_fact(&facts, "Ann\xe9" "e", date);
        card_fact(&facts, "Joueurs", how_many);
        card_fact(&facts, "Genre", genre);
        if (maker[0] && seller[0] && !name_is(maker, seller)) {
            card_fact(&facts, "D\xe9veloppeur", maker);
            card_fact(&facts, "\xc9" "diteur", seller);
        } else {
            card_fact(&facts, "Studio", maker[0] ? maker : seller);
        }
    }
    card_fact(&facts, "Fichier", g->file);
    xo_menu_game_card_facts(shelf.title, shelf.place, shelf.text, facts, shelf_console(row), &shelf.lines[0][0],
                            count, saved);
}

static void game_note(const char *a, const char *b) {
    u32 n = put(shelf.note, 0, a);
    put(shelf.note, n, b);
    xo_menu_game_note(shelf.note);
}

/* The emulator: beside the games, then in APP\Emulator\<console> (V1.32.0, the user's own way: "NES",
 * "SNES"...), then in APP\Emulator, then where the programs are (APP, the root). */
static u32 emulator_find(struct xo_fat *fs, const struct xo_console *c, struct xo_fat_entry *out, u32 *where) {
    u32 folder = 0, own = 0, cluster = 0, size = 0;
    const char *name = c->kind->emulator;
    u32 emulators = xo_place(fs, XO_PLACE_EMULATORS, &folder);     /* V1.86.0: XENONOS\\Emulateurs first. */
    if (file_in(fs, c->cluster, name, &cluster, &size)) folder = c->cluster;
    else if (emulators && (xo_app_folder_in(fs, folder, c->kind->folder, &own) || xo_app_folder_in(fs, folder, c->folder, &own))
             && file_in(fs, own, name, &cluster, &size)) {
        folder = own;
    } else if (emulators && file_in(fs, folder, name, &cluster, &size)) {
    } else {
        return !xo_app_locate(fs, name, out, where);
    }
    put(out->name, 0, name);
    out->directory = 0;
    out->size = size;
    out->cluster = cluster;
    out->attributes = 0;
    *where = folder;
    return 1;
}

/* V1.76.0: the things kept, said to the menu: a game's name and its console, when that console is on the key;
 * V1.77.0: a film's or a sound's name (its file's, without what follows its last dot) and what it is. */
static void recents_named(void) {
    char place[XO_FAVORITE_PLACE], label[XO_FAT_NAME_BYTES];
    for (u32 k = 0; k < recent_count; ++k) {
        const struct xo_recent *r = &recents[k];
        if (r->kind == XO_RECENT_GAME) {
            const char *console = "";
            u32 index = XO_MENU_CONSOLES_MOST;
            for (u32 c = 0; c < shelf.consoles; ++c)
                if (console_place(c, place, sizeof(place)) && name_is(place, r->place)) {
                    console = shelf.console[c].kind ? shelf.console[c].kind->label : shelf.console[c].folder;
                    index = c;
                }
            xo_menu_set_recent(k, r->label[0] ? r->label : r->file, console, index);
        } else {
            u32 n = 0, dot = 0;
            for (; r->file[n] && n + 1u < sizeof(label); ++n) {
                label[n] = r->file[n];
                if (r->file[n] == '.') dot = n;
            }
            label[dot ? dot : n] = 0;
            xo_menu_set_recent(k, label, r->kind == XO_RECENT_FILM ? "Film" : "Musique", XO_MENU_CONSOLES_MOST);
            xo_menu_set_recent_more(k, r->kind, recent_part[k]);
        }
    }
    if (recent_count < XO_MENU_RECENTS) xo_menu_set_recent(recent_count, "", "", XO_MENU_CONSOLES_MOST);
}

/* V1.77.0: how far each film kept was left: the film player's save (CINEMA.SAV, in APP or at the key's top), read
 * at power-on with the list and once the menu has the screen again after a program. Nothing is read when the list
 * holds no film. */
static void recent_parts(void) {
    u32 problem = 0, folder = 0, length = 0, films = 0;
    u8 save[XO_SAVE_MAX];
    struct xo_fat *fs = xo_disk_volume(&problem);
    recent_parts_due = 0;
    for (u32 k = 0; k < recent_count; ++k) films += recents[k].kind == XO_RECENT_FILM;
    if (!films || !fs) return;
    u32 code = XO_SAVE_ABSENT;                          /* V1.86.0: XENONOS\\Sauvegardes first. */
    if (xo_place_new(fs, XO_PLACE_SAVES, &folder)) code = xo_save_read(fs, folder, "CINEMA.SAV", save, sizeof(save), &length);
    if (code == XO_SAVE_ABSENT && xo_app_folder(fs, &folder) && folder)
        code = xo_save_read(fs, folder, "CINEMA.SAV", save, sizeof(save), &length);
    if (code == XO_SAVE_ABSENT) code = xo_save_read(fs, 0, "CINEMA.SAV", save, sizeof(save), &length);
    if (length > sizeof(save)) length = sizeof(save);
    for (u32 k = 0; k < recent_count; ++k) {
        u32 part = !code && recents[k].kind == XO_RECENT_FILM ? xo_film_part(save, length, recents[k].file, recents[k].size) : 0u;
        recent_part[k] = part;
        xo_menu_set_recent_more(k, recents[k].kind, part);
    }
}

/* V1.77.0: something played goes to the head of the list (the fifth before it leaves); the list is written when
 * it changed. */
static void recent_note(const struct xo_recent *fresh) {
    u32 count = xo_recents_note(recents, recent_count, XO_MENU_RECENTS, fresh);
    recent_parts_due = 1;                       /* The program about to run may write where a film is left. */
    if (count == 0xffffffffu) return;           /* The head already. */
    recent_count = count;
    for (u32 k = 0; k < XO_MENU_RECENTS; ++k) recent_part[k] = 0;
    recents_named();
    u8 text[RECENTS_BYTES];
    u32 written = 0, bytes = xo_recents_write(recents, recent_count, text, sizeof(text));
    u32 code = bytes ? xo_disk_key_replace(recents_path(), RECENTS_FILE, text, bytes, fatx_stamp(), &written) : 0xffu;
    xo_netlog_line(code ? "REPRENDRE : LISTE NON ECRITE" : "REPRENDRE : LISTE ECRITE");
}

/* V1.54.0: the game given to its emulator, kept as the last one. V1.76.0, V1.77.0: at the head of what is kept. */
static void last_played(u32 console, const struct xo_game *g) {
    struct xo_recent r;
    for (u32 i = 0; i < sizeof(r); ++i) ((u8 *)&r)[i] = 0;
    if (!console_place(console, r.place, sizeof(r.place))) return;
    r.kind = XO_RECENT_GAME;
    put(r.file, 0, g->file);
    put(r.label, 0, g->label);
    recent_note(&r);
}

/* V1.77.0: a film or a sound given to its player from the key, the hard disk or the network drive: kept too, by
 * the folders it is in. Not from a disc (it may not be in the drive tomorrow), nor deeper than the list can say. */
static void media_played(const struct xo_fat_entry *file, u32 kind) {
    struct xo_recent r;
    u32 source = xo_disk_source();
    if (!file || source == XO_DISK_DISC) return;
    for (u32 i = 0; i < sizeof(r); ++i) ((u8 *)&r)[i] = 0;
    if (!xo_files_path(r.place, sizeof(r.place))) return;
    r.kind = kind;
    r.source = source;
    r.size = file->size;
    put(r.file, 0, file->name);
    recent_note(&r);
}

/* V1.77.0: the list, read at power-on before the favourites (the key's APP\DERNIERS.TXT). */
static void recents_load(struct xo_fat *fs) {
    u32 folder = 0, cluster = 0, size = 0, done = 0;
    u8 text[RECENTS_BYTES];
    recent_count = recents_read = 0;
    if (fs && recents_place(fs, &folder)
        && (file_in(fs, folder, RECENTS_FILE, &cluster, &size) || file_in(fs, folder, RECENTS_FILE ".new", &cluster, &size))
        && size && size <= sizeof(text) && !xo_fat_read(fs, cluster, size, 0, text, size, &done) && done == size) {
        recent_count = xo_recents_read(text, size, recents, XO_MENU_RECENTS);
        recents_read = 1;
    }
}

/* V1.54.0: the last game, read at power-on with the favourites; its console named once the consoles are known.
 * V1.77.0: only when the list of every kind is not on the key yet: it then begins with that game. */
static void last_load(struct xo_fat *fs, u32 games) {
    u32 cluster = 0, size = 0, done = 0;
    u8 text[XO_FAVORITE_PLACE + XO_FAT_NAME_BYTES + XO_GAMES_LABEL + 8u];
    struct xo_favorite last;
    if (!recents_read && fs && file_in(fs, games, LAST_FILE, &cluster, &size) && size && size <= sizeof(text)
        && !xo_fat_read(fs, cluster, size, 0, text, size, &done) && done == size && xo_favorites_read(text, size, &last, 1) == 1u) {
        for (u32 i = 0; i < sizeof(recents[0]); ++i) ((u8 *)&recents[0])[i] = 0;
        recents[0].kind = XO_RECENT_GAME;
        put(recents[0].place, 0, last.place);
        put(recents[0].file, 0, last.file);
        put(recents[0].label, 0, last.label);
        recent_count = 1;
    }
    recents_named();
    recent_parts();
}

/* V1.82.0: a piece of the PlayStation disc's image: whole sectors straight in, a sector cut by an end through `one`. */
static u32 disc_piece(u32 offset, u8 *out, u32 bytes) {
    static u8 one[XO_DVD_AUDIO_BYTES];
    u32 each = document.cluster;
    if (each != XO_DVD_AUDIO_BYTES && each != XO_ISO_SECTOR_BYTES) return 1;
    while (bytes) {
        u32 lba = offset / each, within = offset % each;
        if (!within && bytes >= each) {
            u32 count = bytes / each;
            if (xo_disk_image_read(lba, count, each, out)) return 1;
            offset += count * each;
            out += count * each;
            bytes -= count * each;
            continue;
        }
        if (xo_disk_image_read(lba, 1, each, one)) return 1;
        u32 n = each - within < bytes ? each - within : bytes;
        for (u32 i = 0; i < n; ++i) out[i] = one[within + i];
        offset += n;
        out += n;
        bytes -= n;
    }
    return 0;
}

/* V1.83.0 (the user's "il faut créer le système de carte mémoire et le système de reprise comme pour NES et SNES"):
 * the PlayStation disc's own number, from its SYSTEM.CNF (kernel/games.c), into `out`: its length, 0 when there is
 * none. Never said in the journal. */
static u32 disc_game_number(char *out, u32 room) {
    u32 problem = 0, cluster = 0, size = 0, done = 0;
    u8 text[512];
    struct xo_fat *disc = xo_disk_current(&problem);
    if (out && room) out[0] = 0;
    if (!disc || !file_in(disc, 0, "SYSTEM.CNF", &cluster, &size) || !size) return 0;
    if (xo_fat_read(disc, cluster, size, 0, text, size < sizeof(text) ? size : sizeof(text), &done) || !done) return 0;
    return xo_games_disc_number((const char *)text, done, out, room);
}

/* V1.82.0 (the user's "il faut aussi pouvoir jouer avec un vrai CD de PlayStation dans le lecteur"): the disc in the
 * drive, a PlayStation's, given to its emulator (found as for the games of Jeux) as the image of it it reads: whole
 * sectors when the drive gives them, else its data alone (then no films, no streamed sounds). Nothing kept of it in
 * "Reprendre" (it may not be in the drive tomorrow). The journal never names the game.
 * V1.83.0: its memory card and its state kept as a game's of Jeux, in the Saves folder of the key's first
 * PlayStation folder, named by its number (<number>.srm, .sta): any copy of the game finds them. A state kept: asked
 * first, as a game's card asks ("Reprendre", "Nouvelle partie"). Nothing kept without such a folder or a number. */
static void disc_game_play(void) {
    char line[XO_NETLOG_WIDTH];
    struct xo_fat_entry emulator;
    struct xo_console console;
    u32 problem = 0, where = 0, each = 0, waiting = waiting_program();
    struct xo_fat *key = xo_disk_volume(&problem);
    u32 sectors = xo_disk_image(&each);
    u32 answered = xo_menu_resume_answered();   /* V1.83.0: the question's answer (below), read at once: used once. */
    for (u32 i = 0; i < sizeof(console); ++i) ((u8 *)&console)[i] = 0;
    console.kind = xo_games_kind("PS1");
    if (!sectors || sectors > 0xffffffffu / XO_DVD_AUDIO_BYTES) {
        xo_netlog_line("JEUX : DISQUE PLAYSTATION, SA TABLE NON LUE");
        xo_shell_note("Disque PlayStation illisible.", XO_ICON_ALERT, loop.uptime_ms);
        return;
    }
    if (!key || !console.kind || !emulator_find(key, &console, &emulator, &where)) {
        xo_netlog_line("JEUX : DISQUE PLAYSTATION, PS1.XOA ABSENT DE LA CLE");
        xo_shell_note("Absent de la cl\xe9 : PS1.XOA", XO_ICON_ALERT, loop.uptime_ms);
        return;
    }
    if (document.given && waiting < XO_PROGRAMS && document.program == waiting && !document.game) {
        xo_shell_note("Un lecteur attend : l'arr\xeater d'abord (bouton Guide).", XO_ICON_ALERT, loop.uptime_ms);
        return;
    }
    /* V1.83.0: where its card and its state are kept, and whether a state is. */
    char number[XO_FAT_NAME_BYTES], file[XO_FAT_NAME_BYTES];
    u32 saves = 0, kept = 0, kept_cluster = 0, kept_size = 0;
    if (shelf.key != xo_usb_storage_generation() || !shelf.consoles) consoles_scan();
    while (saves < shelf.consoles && shelf.console[saves].kind != console.kind) ++saves;
    u32 numbered = saves < shelf.consoles && disc_game_number(number, sizeof(number));
    if (numbered) {
        u32 n = text_in(file, 0, sizeof(file), number);
        text_in(file, n, sizeof(file), ".cd");  /* What follows the last dot goes: <number>.sta and .srm. */
        kept = game_kept(key, shelf.console[saves].cluster, file, XO_GAME_STATE, &kept_cluster, &kept_size);
    }
    if (kept && !answered) {
        xo_menu_ask_resume();
        xo_netlog_line("JEUX : DISQUE PLAYSTATION, SA PARTIE EST GARDEE : QUESTION POSEE");
        return;
    }
    document_forget();
    document.memory = 0;
    document.size = sectors * each;
    document.cluster = each;
    document.vob.parts = 0;
    put(document.name, 0, each == XO_DVD_AUDIO_BYTES ? "PlayStation.bin" : "PlayStation.iso");
    document.given = 0;                         /* Given by run_program, to the place it takes. */
    document.source = DOCUMENT_DISC;
    document.generation = 0;
    document.mounts = xo_disk_mounts();
    document.folder = 0;
    document.place = document.places = 0;
    document.video = 0;
    document.game = 1;
    document.emu = xo_emu_of(console.kind);     /* Réglages › Émulateurs, as for its games. */
    document.emu_seen = 0;
    document.saves = document.resume = 0;
    document.save_place[0] = document.save_file[0] = 0;
    if (numbered && console_place(saves, document.save_place, sizeof(document.save_place))) {      /* V1.83.0. */
        document.saves = shelf.console[saves].cluster;
        document.saves_key = xo_usb_storage_generation();
        put(document.save_file, 0, file);
        document.resume = kept && !xo_menu_game_fresh();
    }
    xo_netlog_line(document.resume ? "JEUX : DISQUE PLAYSTATION, SA PARTIE GARDEE EST REPRISE"
                   : document.saves ? "JEUX : DISQUE PLAYSTATION, SA CARTE ET SA PARTIE SONT GARDEES SUR LA CLE"
                   : saves < shelf.consoles ? "JEUX : DISQUE PLAYSTATION, SANS NUMERO : RIEN N'EST GARDE"
                   : "JEUX : DISQUE PLAYSTATION, PAS DE DOSSIER PLAYSTATION SUR LA CLE : RIEN N'EST GARDE");
    game_picture_settle();
    game_picture_let_go();
    launch_named("Disque PlayStation", "PlayStation", 0);
    u32 n = put(line, 0, "JEUX : LE DISQUE PLAYSTATION EST DONNE A PS1.XOA, SECTEURS DE ");
    n = put_dec(line, n, each);
    n = put(line, n, " OCTETS, ");
    n = put_dec(line, n, sectors);
    put(line, n, " SECTEURS");
    xo_netlog_line(line);
    if (each == XO_DVD_AUDIO_BYTES) {           /* V1.82.4: read ahead while it plays. */
        ahead_memory = (u8 *)xo_heap_take(AHEAD_BYTES, XO_OWNER_KERNEL);
        if (ahead_memory && !xo_disk_ahead_start(ahead_memory, AHEAD_BYTES, sectors, loop.uptime_ms)) ahead_let_go();
        ahead_said_at = loop.uptime_ms;
        xo_netlog_line(ahead_memory ? "JEUX : LE DISQUE EST LU D'AVANCE, 2 FENETRES DE 64 SECTEURS"
                                    : "JEUX : LE DISQUE N'EST PAS LU D'AVANCE (MEMOIRE)");
    }
    run_program(key, &emulator, XO_DISK_KEY, where, 1);
    launch_end();
    if (!document.given) document_forget();
}

static void game_play(void) {
    char line[XO_NETLOG_WIDTH];
    struct xo_fat_entry emulator;
    struct xo_zip_member member;
    u32 problem = 0, where = 0, row = xo_menu_game_row(), done = 0, waiting = waiting_program();
    u32 kept = 0, kept_size = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    if (!fs || !shelf_shown() || row >= shelf.count || shelf_console(row) >= shelf.consoles) return;
    u32 console = shelf_console(row);
    const struct xo_console *c = &shelf.console[console];
    const struct xo_game *g = &shelf.games[row];
    if (xo_menu_screen() != XO_MENU_GAME_CARD) game_card();     /* What goes wrong is said on its card. */
    if (!c->kind || !c->kind->emulator) {
        game_note("Pas encore d'\xe9mulateur pour cette console.", "");
        return;
    }
    if (document.given && waiting < XO_PROGRAMS && document.program == waiting && !document.game) {
        game_note("Un lecteur attend : l'arr\xeater d'abord (bouton Guide).", "");
        return;
    }
    if (!emulator_find(fs, c, &emulator, &where)) {
        game_note("Absent de la cl\xe9 : ", c->kind->emulator);
        return;
    }
    document_forget();
    if (xo_games_is_zip(g->file)) {
        if (g->size > GAMES_ZIP_MOST) {
            game_note("Archive trop grande.", "");
            return;
        }
        u8 *zip = xo_heap_take(g->size, XO_OWNER_KERNEL);
        u32 code = !zip ? 0xffu : xo_fat_read(fs, g->cluster, g->size, 0, zip, g->size, &done) || done != g->size
                   ? 0xfeu : xo_zip_find(zip, g->size, c->kind, &member);
        if (!code && (member.size > GAMES_ROM_MOST || !member.size)) code = XO_ZIP_TOO_LARGE;
        if (!code) {
            document.memory = xo_heap_take(member.size, XO_OWNER_KERNEL);
            code = document.memory ? xo_zip_extract(zip, g->size, &member, document.memory, member.size) : 0xffu;
        }
        if (zip) xo_heap_give(zip);
        if (code) {
            document_forget();
            u32 n = put(line, 0, "JEUX : ARCHIVE REFUSEE, CODE ");
            put_hex(line, n, code, 2);
            xo_netlog_line(line);
            game_note(code == XO_ZIP_NONE ? "Aucun jeu de cette console dans l'archive."
                      : code == XO_ZIP_CRC ? "Archive ab\xee" "m\xe9" "e (contr\xf4le faux)."
                      : code == XO_ZIP_UNSUPPORTED ? "Archive d'une sorte non lue (prot\xe9g\xe9" "e ou ZIP64)."
                      : code == 0xffu ? "Pas assez de m\xe9moire." : "Archive illisible.", "");
            return;
        }
        document.size = member.size;
        document.cluster = 0;
        document.vob.parts = 0;                     /* V1.40.0: one file. */
        put(document.name, 0, member.name);
    } else {
        /* V1.48.1 (the user's "Oui, lève-la"): a plain file is never read here: the emulator reads it from the key,
         * as its document. No limit of its own (4 MiB until then: the N64's games, 8 to 64 MiB, were refused). */
        document.memory = 0;
        document.size = g->size;
        document.cluster = g->cluster;
        document.vob.parts = 0;                     /* V1.40.0: one file. */
        put(document.name, 0, g->file);
    }
    document.given = 0;                         /* Given by run_program, to the place it takes. */
    document.source = XO_DISK_KEY;
    document.generation = xo_usb_storage_generation();
    document.mounts = xo_disk_mounts();
    document.folder = c->cluster;
    document.place = document.places = 0;
    document.video = 0;
    document.game = 1;
    document.emu = xo_emu_of(c->kind);          /* V1.72.0: Réglages › Émulateurs, for this console. */
    document.emu_seen = 0;
    if (document.emu && xo_emu_changed(document.emu - 1u, xo_menu_emu(document.emu - 1u))) {
        const struct xo_emu_settings *asked = xo_menu_emu(document.emu - 1u);
        u32 m = put(line, 0, xo_emu_plain(document.emu - 1u, asked) ? "EMULATEUR : SES TOUCHES, IMAGE " : "EMULATEUR : TOUCHES CHOISIES, IMAGE ");
        m = put_dec(line, m, asked->image);
        m = put(line, m, ", LISSAGE ");
        put_dec(line, m, asked->smooth);
        xo_netlog_line(line);
    }
    /* V1.32.0: where its state and battery memory are kept; its state taken up unless X asked for a new game. */
    document.saves = console_place(console, document.save_place, sizeof(document.save_place)) ? c->cluster : 0u;
    document.saves_key = document.generation;   /* V1.83.0. */
    put(document.save_file, 0, g->file);
    document.resume = !xo_menu_game_fresh() && game_kept(fs, c->cluster, g->file, XO_GAME_STATE, &kept, &kept_size);
    if (document.resume) xo_netlog_line("JEUX : LA PARTIE GARDEE EST REPRISE");
    game_picture_settle();                      /* V1.27.0: the picture's memory back for the game. */
    game_picture_let_go();
    last_played(console, g);                    /* V1.54.0: for "Reprendre". */
    launch_named(g->label, c->kind->label, 0);  /* V1.77.0: what the launch says. */
    u32 n = put(line, 0, "JEUX : UN JEU EST DONNE A ");
    put(line, n, c->kind->emulator);
    xo_netlog_line(line);
    run_program(fs, &emulator, XO_DISK_KEY, where, 1);
    launch_end();                               /* V1.77.0. */
    if (!document.given) document_forget();     /* Not started: its memory back. */
}

/* ---- V1.27.0 (the user's "revoir l'affichage des rom ce n'est pas beau et pas de photo du jeux") ----
 * The chosen game's picture, beside its list and on its card: the file its card names (<image>, under the
 * console's folder), read once the cursor has rested GAME_PICTURE_REST_MS, then decoded and made the room's
 * size (xo_shell_picture_room) by a helper thread, which touches only the memory of `gpic` (one piece,
 * borrowed while a list is up) and the decoders' own tables. Nothing is written to the key; the journal
 * never names a game or a file.
 * V1.27.1 (the user's "elle s'affiche mais pas rapide"): the folder of the pictures found once a list, its
 * names listed in one go; the file read by pieces of 1 MiB; the last GAME_PICTURE_SLOTS pictures kept, given
 * at once when their row comes back; and while the cursor rests, the pictures of the rows around it made
 * ready the same way, one at a time. The picture shown is never written over (its slot is never the one a job
 * is given). What another row or another list asked for meanwhile is kept, not shown. */
#define GAME_PICTURE_REST_MS 90u
#define GAME_PICTURE_FILE_MOST (2u << 20)               /* The file. */
#define GAME_PICTURE_POINTS (1u << 20)                  /* Decoded: 1024 x 1024 points at most. */
#define GAME_PICTURE_WORK (GAME_PICTURE_FILE_MOST + 5u * GAME_PICTURE_POINTS)
#define GAME_PICTURE_SHOWN (720u * 540u)                /* The room on any screen (678 x 480 at 1080 lines). */
#define GAME_PICTURE_PIECE (1u << 20)                   /* Read at each turn, for the row chosen; */
#define GAME_PICTURE_AHEAD (256u << 10)                 /* for one around it: the menu stays quick meanwhile. */
#define GAME_PICTURE_SLOTS 6u                           /* Pictures kept. */
#define GAME_PICTURE_BYTES (GAME_PICTURE_FILE_MOST + GAME_PICTURE_WORK + 4u * GAME_PICTURE_POINTS \
                            + 4u * GAME_PICTURE_SLOTS * GAME_PICTURE_SHOWN + 4u * GAME_TILES * GAME_TILE_POINTS)
#define GAME_PICTURE_NAMES 2048u                        /* The pictures' folder, listed once. */
#define GAME_PICTURE_TOLD 8u                            /* Pictures timed in the journal. */
/* V1.80.0 (the user's "dans les rom toutes les petites cards sont des images génériques, on peut remplacer par
 * les images de rom"): every picture decoded is also made a tile's size (cut to its shape, its corners rounded)
 * by the same job, and kept for the tiles of the layout "arc": GAME_TILES of them. The rows of the page of tiles
 * shown are made ready one at a time while the cursor rests, after the rows around the chosen one. */
#define GAME_TILES 48u
#define GAME_TILE_POINTS (XO_VIEW_TILE_W * XO_VIEW_TILE_H)
struct game_slot {
    u32 list, row;                              /* For that row + 1 of that list; row 0: empty. */
    u32 state, width, height, used;             /* XO_VIEW_PICTURE_SHOWN or _MISSING; its size; when last used. */
    u32 *points;
};
struct game_picture {
    u8 *memory, *file, *work;
    u32 *decoded, *out;                         /* The job's: its slot's points. */
    struct game_slot slot[GAME_PICTURE_SLOTS];
    struct xo_fat_entry *names;                 /* The pictures' folder's files (GAME_PICTURE_NAMES). */
    u32 names_count, names_folder, names_list;  /* How many; that folder; for which list. */
    char folder_path[XO_CARD_IMAGE_PARTS * XO_FAT_NAME_BYTES];  /* The folders' names, as last gone through. */
    u32 folder_list, folder_cluster;
    u32 bytes, room_w, room_h, out_w, out_h;    /* The job's. */
    u32 running, helper, row, list, into;       /* The job under way: for that row of that list, into that slot. */
    u32 list_now, wanted, wanted_at, have, shown_slot, uses;    /* The row wanted, given (+1); the slot shown (+1). */
    u32 reading, target, read_at, cluster, size, refused;       /* The file being read: for the row target. */
    u32 began, decoding, told;                  /* Its times, for the journal (timebase). */
    u32 side_row;                               /* The lines under the picture: for that row + 1. */
    u32 *tiles, *tile_out, tile_into, tile_made;    /* V1.80.0: the tiles' points; the job's tile (+1), made. */
    struct {
        u32 list, row, state, used;             /* For that row + 1 of that list; XO_VIEW_PICTURE_SHOWN or _MISSING. */
    } tile[GAME_TILES];
};
static struct game_picture gpic;

static u32 game_picture_job(void *argument) {
    struct game_picture *p = argument;
    u32 width = 0, height = 0;
    u32 code = xo_picture_decode(p->file, p->bytes, p->decoded, GAME_PICTURE_POINTS, p->work, GAME_PICTURE_WORK, &width,
                                 &height);
    if (code) return code;
    /* V1.80.0: its tile, from the whole decoded picture. */
    p->tile_made = p->tile_out && xo_games_cover(p->decoded, width, height, p->tile_out, XO_VIEW_TILE_W, XO_VIEW_TILE_H, 14u);
    xo_games_fit(width, height, p->room_w, p->room_h, &p->out_w, &p->out_h);
    if (!p->out_w || !p->out_h || p->out_w * p->out_h > GAME_PICTURE_SHOWN) return 0xf0u;
    return xo_games_scale(p->decoded, width, height, p->out, p->out_w, p->out_h) ? 0u : 0xf1u;
}

/* Its memory back (never while the job runs); the menu forgets the picture first. */
static void game_picture_let_go(void) {
    if (gpic.running) return;
    xo_menu_game_picture(0xffffffffu, 0, 0, 0, XO_VIEW_PICTURE_NONE);
    if (gpic.memory) xo_heap_give(gpic.memory);
    if (gpic.names) xo_heap_give(gpic.names);
    gpic.memory = gpic.file = gpic.work = 0;
    gpic.decoded = gpic.out = 0;
    gpic.names = 0;
    for (u32 s = 0; s < GAME_PICTURE_SLOTS; ++s) {
        gpic.slot[s].row = 0;
        gpic.slot[s].points = 0;
    }
    gpic.names_count = gpic.names_list = gpic.folder_list = gpic.wanted = gpic.have = gpic.reading = gpic.side_row = 0;
    gpic.shown_slot = 0;
    xo_menu_game_tile(0xffffffffu, 0);          /* V1.80.0: the tiles' memory goes too. */
    gpic.tiles = gpic.tile_out = 0;
    for (u32 t = 0; t < GAME_TILES; ++t) gpic.tile[t].row = 0;
}

/* V1.80.0: what is known of a row's tile in the list shown: its entry + 1 (made or missing); 0: nothing yet. */
static u32 game_tile_known(u32 row) {
    for (u32 t = 0; t < GAME_TILES; ++t)
        if (gpic.tile[t].row == row + 1u && gpic.tile[t].list == gpic.list_now) return t + 1u;
    return 0;
}

/* An entry for a row's tile: its own, else an empty one, else the one used longest ago that is not on the page. */
static u32 game_tile_room(u32 row) {
    u32 page[XO_VIEW_ROWS], count = xo_menu_game_page(page, XO_VIEW_ROWS), best = 0, oldest = 0xffffffffu;
    u32 known = game_tile_known(row);
    if (known) return known;
    for (u32 t = 0; t < GAME_TILES; ++t) {
        if (!gpic.tile[t].row) return t + 1u;
        u32 shown = 0;
        for (u32 k = 0; k < count && !shown; ++k) shown = gpic.tile[t].list == gpic.list_now && gpic.tile[t].row == page[k] + 1u;
        if (!shown && gpic.tile[t].used < oldest) {
            oldest = gpic.tile[t].used;
            best = t + 1u;
        }
    }
    return best;
}

/* What became of a row's tile; a made one given to the menu. */
static void game_tile_note(u32 row, u32 list, u32 entry, u32 made) {
    if (!entry || entry > GAME_TILES) return;
    gpic.tile[entry - 1u].list = list;
    gpic.tile[entry - 1u].row = row + 1u;
    gpic.tile[entry - 1u].state = made ? XO_VIEW_PICTURE_SHOWN : XO_VIEW_PICTURE_MISSING;
    gpic.tile[entry - 1u].used = ++gpic.uses;
    if (made && list == gpic.list_now) xo_menu_game_tile(row, gpic.tiles + (entry - 1u) * GAME_TILE_POINTS);
}

/* The slot of the row of the list shown, + 1; 0: none. */
static u32 game_picture_kept(u32 row) {
    for (u32 s = 0; s < GAME_PICTURE_SLOTS; ++s)
        if (gpic.slot[s].row == row + 1u && gpic.slot[s].list == gpic.list_now) return s + 1u;
    return 0;
}

/* The slot given to the menu for its row. */
static void game_picture_give(u32 row, u32 kept) {
    struct game_slot *g = &gpic.slot[kept - 1u];
    g->used = ++gpic.uses;
    gpic.have = row + 1u;
    gpic.shown_slot = kept;
    xo_menu_game_picture(row, g->state == XO_VIEW_PICTURE_SHOWN ? g->points : 0, g->width, g->height, g->state);
    publish();
}

/* A slot for a new picture: an empty one, else the one used longest ago; never the one shown. */
static u32 game_picture_room_for(void) {
    u32 best = 0, oldest = 0xffffffffu;
    for (u32 s = 0; s < GAME_PICTURE_SLOTS; ++s) {
        if (s + 1u == gpic.shown_slot) continue;
        if (!gpic.slot[s].row) return s + 1u;
        if (gpic.slot[s].used < oldest) {
            oldest = gpic.slot[s].used;
            best = s + 1u;
        }
    }
    return best;
}

/* What became of a row's picture, kept in a slot; given at once when its row is the one wanted. */
static void game_picture_keep(u32 row, u32 list, u32 into, u32 state, u32 width, u32 height) {
    struct game_slot *g = &gpic.slot[into - 1u];
    g->list = list;
    g->row = row + 1u;
    g->state = state;
    g->width = state == XO_VIEW_PICTURE_SHOWN ? width : 0u;
    g->height = state == XO_VIEW_PICTURE_SHOWN ? height : 0u;
    g->used = ++gpic.uses;
    if (list == gpic.list_now && row + 1u == gpic.wanted && gpic.have != gpic.wanted) game_picture_give(row, into);
}

/* The job's end. */
static void game_picture_done(u32 code) {
    char line[XO_NETLOG_WIDTH];
    gpic.running = 0;
    if (gpic.told < GAME_PICTURE_TOLD) {            /* How long the first ones took, for what to make faster. */
        gpic.told++;
        u32 n = put(line, 0, "JEUX : IMAGE LUE EN ");
        n = put_dec(line, n, (gpic.decoding - gpic.began) / (XO_TIMEBASE_HZ / 1000u));
        n = put(line, n, " MS, PREPAREE EN ");
        n = put_dec(line, n, (timebase_low() - gpic.decoding) / (XO_TIMEBASE_HZ / 1000u));
        n = put(line, n, " MS, ");
        n = put_dec(line, n, gpic.bytes >> 10);
        put(line, n, code ? " KO, REFUSEE" : " KO");
        xo_netlog_line(line);
    }
    if (code && gpic.refused++ < 3u) {
        u32 n = put(line, 0, "JEUX : IMAGE REFUSEE, CODE ");
        put_hex(line, n, code, 2);
        xo_netlog_line(line);
    }
    game_tile_note(gpic.row, gpic.list, gpic.tile_into, !code && gpic.tile_made);       /* V1.80.0. */
    gpic.tile_into = 0;
    game_picture_keep(gpic.row, gpic.list, gpic.into, code ? XO_VIEW_PICTURE_MISSING : XO_VIEW_PICTURE_SHOWN, gpic.out_w,
                      gpic.out_h);
}

/* The lines under the picture: the year and the genre, then the players and the studio. */
static void game_side(u32 row) {
    char lines[XO_MENU_SIDE_LINES][XO_MENU_CARD_WIDTH], date[24], players[16], genre[XO_MENU_CARD_WIDTH], maker[XO_MENU_CARD_WIDTH];
    u32 count = 0;
    gpic.side_row = row + 1u;
    if (row >= shelf.count) return;
    const struct xo_game *g = &shelf.games[row];
    const struct xo_card *card = shelf.xml && g->card && g->card <= shelf.cards_count ? &shelf.cards[g->card - 1u] : 0;
    if (!card) {
        put(lines[count++], 0, "Pas de fiche pour ce jeu.");
    } else {
        card_field(card, XO_CARD_DATE, date, sizeof(date));
        card_field(card, XO_CARD_PLAYERS, players, sizeof(players));
        card_field(card, XO_CARD_GENRE, genre, sizeof(genre));
        if (!card_field(card, XO_CARD_DEVELOPER, maker, sizeof(maker))) card_field(card, XO_CARD_PUBLISHER, maker, sizeof(maker));
        u32 year = date[0] >= '0' && date[0] <= '9' && date[1] >= '0' && date[1] <= '9' && date[2] >= '0' && date[2] <= '9'
                   && date[3] >= '0' && date[3] <= '9';
        date[year ? 4 : 0] = 0;
        u32 n = put(lines[count], 0, date);
        if (date[0] && genre[0]) n = put(lines[count], n, " \xb7 ");
        n = put(lines[count], n, genre);
        if (n) count++;
        n = 0;
        if (players[0]) {
            n = put(lines[count], 0, players);
            n = put(lines[count], n, players[0] == '1' && !players[1] ? " joueur" : " joueurs");
        }
        if (n && maker[0]) n = put(lines[count], n, " \xb7 ");
        n = put(lines[count], n, maker);
        if (n) count++;
    }
    xo_menu_game_side(row, &lines[0][0], count);
}

/* The folder `name` (any case) of the folder `folder`. V1.27.1: listed in one go (kernel/fat.c goes on
 * from where it stopped since then too). */
static u32 folder_in(struct xo_fat *fs, u32 folder, const char *name, u32 *cluster) {
    struct xo_fat_entry page[64];
    for (u32 skip = 0, more = 1; more && skip < 8192u;) {
        u32 got = 0;
        if (xo_fat_list(fs, folder, skip, page, 64u, &got, &more) || !got) break;
        for (u32 i = 0; i < got; ++i)
            if (page[i].directory && page[i].cluster && name_is(page[i].name, name)) {
                *cluster = page[i].cluster;
                return 1;
            }
        skip += got;
    }
    return 0;
}

/* The picture's file for the row: its card's <image>, its folders gone through (once a list for the same
 * folders), the folder's files listed once for the list. 1 when found (gpic.cluster, gpic.size). */
static u32 game_picture_file(struct xo_fat *fs, u32 row) {
    char parts[XO_CARD_IMAGE_PARTS][XO_FAT_NAME_BYTES], path[XO_CARD_IMAGE_PARTS * XO_FAT_NAME_BYTES];
    const struct xo_game *g = &shelf.games[row];
    const struct xo_card *card = shelf.xml && g->card && g->card <= shelf.cards_count ? &shelf.cards[g->card - 1u] : 0;
    u32 count = card ? xo_cards_image(shelf.xml, shelf.xml_bytes, card, parts, XO_CARD_IMAGE_PARTS) : 0, folder = 0, k = 0;
    if (!count || !shelf_shown() || shelf_console(row) >= shelf.consoles) return 0;
    if (shelf.favorites && shelf.xml_console != shelf_console(row) + 1u) return 0;
    for (u32 i = 0; i + 1u < count; ++i) {                  /* "images/", as one text. */
        for (u32 c = 0; parts[i][c] && k + 2u < sizeof(path); ++c) path[k++] = parts[i][c];
        if (k + 1u < sizeof(path)) path[k++] = '/';
    }
    path[k] = 0;
    u32 same = gpic.folder_list == gpic.list_now;
    for (u32 c = 0; same && c <= k; ++c) same = gpic.folder_path[c] == path[c];
    if (same) {
        folder = gpic.folder_cluster;
    } else {
        folder = shelf.console[shelf_console(row)].cluster;
        for (u32 i = 0; i + 1u < count; ++i)
            if (!folder_in(fs, folder, parts[i], &folder)) return 0;
        for (u32 c = 0; c <= k; ++c) gpic.folder_path[c] = path[c];
        gpic.folder_cluster = folder;
        gpic.folder_list = gpic.list_now;
    }
    if (!gpic.names || gpic.names_list != gpic.list_now || gpic.names_folder != folder) {
        if (!gpic.names) gpic.names = xo_heap_take(GAME_PICTURE_NAMES * sizeof(struct xo_fat_entry), XO_OWNER_KERNEL);
        if (!gpic.names) return 0;
        gpic.names_count = 0;
        for (u32 more = 1; more && gpic.names_count < GAME_PICTURE_NAMES;) {
            u32 got = 0;
            if (xo_fat_list(fs, folder, gpic.names_count, gpic.names + gpic.names_count, GAME_PICTURE_NAMES - gpic.names_count,
                            &got, &more) || !got) break;
            gpic.names_count += got;
        }
        gpic.names_folder = folder;
        gpic.names_list = gpic.list_now;
    }
    for (u32 i = 0; i < gpic.names_count; ++i)
        if (!gpic.names[i].directory && name_is(gpic.names[i].name, parts[count - 1u])) {
            gpic.cluster = gpic.names[i].cluster;
            gpic.size = gpic.names[i].size;
            return gpic.size && gpic.size <= GAME_PICTURE_FILE_MOST && xo_picture_is(gpic.names[i].name);
        }
    return 0;
}

/* The next row to make ready while the cursor rests: the one below, above, two below; none (shelf.count). */
static u32 game_picture_next(u32 row) {
    const int around[3] = {1, -1, 2};
    (void)row;
    for (u32 i = 0; i < 3u; ++i) {
        u32 r = xo_menu_game_near(around[i]);   /* V1.34.0: the rows shown around it (a search's too). */
        if (r >= shelf.count) continue;
        if (!game_picture_kept(r)) return r;
    }
    /* V1.80.0: then the page of tiles shown, each row whose tile is not known yet. */
    u32 page[XO_VIEW_ROWS], count = xo_menu_game_page(page, XO_VIEW_ROWS);
    for (u32 k = 0; k < count; ++k) {
        if (page[k] < shelf.count && !game_tile_known(page[k])) return page[k];
    }
    return shelf.count;
}

/* Each turn of the loop. */
static void game_picture_turn(void) {
    u32 code = 0, problem = 0, screen = xo_menu_screen();
    if (gpic.running) {
        if (!xo_smp_done(gpic.helper, &code)) return;
        game_picture_done(code);
    }
    u32 on = shelf_shown() && shelf.count && (screen == XO_MENU_GAME_LIST || screen == XO_MENU_GAME_CARD) && !ui.app
             && !loop.working;
    if (!on) {
        if (screen != XO_MENU_GAME_LIST && screen != XO_MENU_GAME_CARD && (gpic.memory || gpic.names)) game_picture_let_go();
        return;
    }
    u32 row = xo_menu_game_row();
    if (row >= shelf.count) return;
    favorite_cards(row);                        /* V1.33.0: the chosen favourite's console's cards. */
    if (gpic.side_row != row + 1u) game_side(row);
    if (gpic.have != row + 1u) {
        u32 kept = game_picture_kept(row);
        if (kept) {                                 /* Kept, or made ready while the cursor rested: at once. */
            gpic.wanted = row + 1u;
            game_picture_give(row, kept);
        } else if (gpic.wanted != row + 1u) {       /* The cursor moved: it must rest first. */
            gpic.wanted = row + 1u;
            gpic.wanted_at = loop.uptime_ms;
            if (gpic.reading && gpic.target != row) gpic.reading = 0;
            return;
        }
    }
    u32 target = row;
    if (gpic.have == row + 1u) {                    /* Its own is there: the ones around it. */
        target = game_picture_next(row);
        if (target >= shelf.count) return;
    } else if (loop.uptime_ms - gpic.wanted_at < GAME_PICTURE_REST_MS) {
        return;
    }
    struct xo_fat *fs = xo_disk_volume(&problem);
    if (!gpic.reading || gpic.target != target) {
        if (!gpic.memory) {
            gpic.memory = xo_heap_take(GAME_PICTURE_BYTES, XO_OWNER_KERNEL);
            if (gpic.memory) {
                gpic.file = gpic.memory;
                gpic.work = gpic.file + GAME_PICTURE_FILE_MOST;
                gpic.decoded = (u32 *)(gpic.work + GAME_PICTURE_WORK);
                for (u32 s = 0; s < GAME_PICTURE_SLOTS; ++s) {
                    gpic.slot[s].points = gpic.decoded + GAME_PICTURE_POINTS + s * GAME_PICTURE_SHOWN;
                    gpic.slot[s].row = 0;
                }
                gpic.shown_slot = 0;
                gpic.tiles = gpic.decoded + GAME_PICTURE_POINTS + GAME_PICTURE_SLOTS * GAME_PICTURE_SHOWN;     /* V1.80.0. */
                for (u32 t = 0; t < GAME_TILES; ++t) gpic.tile[t].row = 0;
            }
        }
        u32 into = gpic.memory ? game_picture_room_for() : 0;
        if (!fs || !into || !game_picture_file(fs, target)) {
            if (into) game_tile_note(target, gpic.list_now, game_tile_room(target), 0);     /* V1.80.0: none to make. */
            if (into) game_picture_keep(target, gpic.list_now, into, XO_VIEW_PICTURE_MISSING, 0, 0);
            else if (target == row) {
                gpic.have = gpic.wanted;
                xo_menu_game_picture(row, 0, 0, 0, XO_VIEW_PICTURE_MISSING);
                publish();
            }
            gpic.reading = 0;
            return;
        }
        gpic.reading = 1;
        gpic.target = target;
        gpic.read_at = 0;
        gpic.began = timebase_low();
        return;
    }
    u32 most = target == row ? GAME_PICTURE_PIECE : GAME_PICTURE_AHEAD, done = 0;
    u32 piece = gpic.size - gpic.read_at < most ? gpic.size - gpic.read_at : most;
    if (!fs || xo_fat_read(fs, gpic.cluster, gpic.size, gpic.read_at, gpic.file + gpic.read_at, piece, &done) || done != piece) {
        u32 into = game_picture_room_for();
        gpic.reading = 0;
        if (into) game_picture_keep(target, gpic.list_now, into, XO_VIEW_PICTURE_MISSING, 0, 0);
        return;
    }
    gpic.read_at += piece;
    if (gpic.read_at < gpic.size) return;
    gpic.reading = 0;
    gpic.into = game_picture_room_for();
    if (!gpic.into) return;
    gpic.out = gpic.slot[gpic.into - 1u].points;
    gpic.slot[gpic.into - 1u].row = 0;          /* Being written: no longer what it held. */
    gpic.tile_into = gpic.tiles ? game_tile_room(target) : 0u;      /* V1.80.0: and its tile. */
    gpic.tile_out = gpic.tile_into ? gpic.tiles + (gpic.tile_into - 1u) * GAME_TILE_POINTS : 0;
    gpic.tile_made = 0;
    if (gpic.tile_into) gpic.tile[gpic.tile_into - 1u].row = 0;
    gpic.bytes = gpic.size;
    gpic.row = target;
    gpic.list = gpic.list_now;
    gpic.decoding = timebase_low();
    xo_shell_picture_room(video.width, video.height, &gpic.room_w, &gpic.room_h);
    gpic.helper = xo_smp_run(game_picture_job, &gpic);
    gpic.running = 1;
    if (!gpic.helper) game_picture_done(game_picture_job(&gpic));   /* No helper free: thread 0 does it. */
}

/* Another console's list: what was asked or shown for the one before is dropped. */
static void game_picture_new_list(void) {
    gpic.list_now++;
    gpic.wanted = gpic.have = gpic.reading = gpic.side_row = 0;
    gpic.shown_slot = 0;
    xo_menu_game_tile(0xffffffffu, 0);          /* V1.80.0: another list's tiles. */
    xo_menu_game_picture(0xffffffffu, 0, 0, 0, XO_VIEW_PICTURE_NONE);
    xo_menu_game_side(0xffffffffu, 0, 0);
}

/* Before anything else decodes a picture (the decoders keep their tables in static memory). */
static void game_picture_settle(void) {
    u32 code = 0;
    if (gpic.running && xo_smp_wait(gpic.helper, &code, 5000u)) game_picture_done(code);
}

/* M124: the settings on the key, REGLAGES.SAV (docs/INTERFACE.md): "XOUI",
 * a version, the background's style, the movements; since M125 (version
 * 2) the interface's colour and its rest. A version 1 file is still read.
 * Rewritten in place like any save (docs/SAUVEGARDE.md); never created. */
static u32 net_boot_kept = 1;                   /* V1.29.0: as REGLAGES.SAV says (yes at first). */
#define SETTINGS_OLD 39u                        /* V1.60.0: version 11, its channel (V1.59.0: 10, the Wi-Fi's access point). */
/* V1.72.0: version 12: Réglages › Émulateurs after them, XO_EMU_SAVED bytes a console, XO_EMU_MOST consoles. */
#define SETTINGS_BYTES (SETTINGS_OLD + XO_EMU_MOST * XO_EMU_SAVED)
/* V1.78.0, version 13: after the consoles' settings, the menu's sounds (none, soft, loud), the start's sound, the
 * top bar without its measures, the weather's degrees (1: Fahrenheit), whether a place is set, its latitude and
 * its longitude (ten-thousandths of a degree, the high byte first), and its name as it was found. */
#define SETTINGS_NEW (SETTINGS_BYTES + 5u + 8u + XO_WEATHER_PLACE_BYTES)
/* V1.80.0, version 14: then whether the titles of the CDs are asked of MusicBrainz (Réglages › Son). */
#define SETTINGS_V14 (SETTINGS_NEW + 1u)
/* V1.86.0, version 15: then whether the browser shows the key's system files (Réglages › Personnalisation). */
#define SETTINGS_LAST (SETTINGS_V14 + 1u)
_Static_assert(SETTINGS_LAST <= XO_SAVE_MAX, "the settings fit in one save");
/* V1.59.0: the access point that gave an address last time (its hardware address), tried first at power-on;
 * kept in REGLAGES.SAV (bytes 31 to 37: 1, then the six bytes), never said in the journal. */
static u8 wifi_point[6];
static u32 wifi_point_known, wifi_point_channel;   /* V1.60.0: its channel, byte 38. */
#define SETTINGS_THEME 12u                      /* Its letters kept: a folder named so at most. */
/* V1.51.0 (the user's "Oui, commence" for the interface in other languages, docs/LANGUES.md): the languages of
 * the key, APP\Langues\*.TXT (24 at most, 256 KiB each at most, a name of 15 letters at most), each named by its
 * "@nom=" line; the one chosen is
 * read whole and given to kernel/lang.c, which says each text drawn in it. REGLAGES.SAV keeps it by the first two
 * letters of its file's name ("EN.TXT": "EN"). */
#define LANGUAGE_FILE_MOST (256u * 1024u)
#define LANGUAGE_SLOTS 8192u                    /* 4 096 texts at most. */
static struct {
    u32 count, loaded;                          /* Found; the one in use (0: French). */
    char file[XO_MENU_LANGUAGES][16];          /* "EN.TXT". */
    char name[XO_MENU_LANGUAGES][XO_MENU_LANGUAGE_NAME];
    u8 *text, *back;                            /* V1.51.2: English's too, behind another language. */
    u32 *slots, *back_slots;
    char wanted[3];                             /* REGLAGES.SAV's, until the languages are found. */
} langs;

static u32 language_folder(struct xo_fat *fs, u32 *folder) {
    return xo_place(fs, XO_PLACE_LANGUAGES, folder);    /* V1.86.0: XENONOS\\Langues, else APP\\Langues. */
}

static void language_code(const char *file, char *code) {
    u32 n = 0;
    for (; n < 2u && file[n] && file[n] != '.'; ++n) code[n] = file[n] >= 'a' && file[n] <= 'z' ? (char)(file[n] - 32) : file[n];
    code[n] = 0;
}

LITTLE static void languages_scan(void) {
    u32 problem = 0, folder = 0, skip = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    langs.count = 0;
    if (!language_folder(fs, &folder)) return;
    for (;;) {
        struct xo_fat_entry list[16];
        u32 listed = 0, more = 0;
        if (xo_fat_list(fs, folder, skip, list, 16u, &listed, &more)) break;
        for (u32 i = 0; i < listed && langs.count < XO_MENU_LANGUAGES; ++i) {
            const struct xo_fat_entry *e = &list[i];
            u32 n = 0, done = 0;
            while (e->name[n]) n++;
            if (e->directory || !e->size || e->size > LANGUAGE_FILE_MOST || n < 5u || n > 15u || !name_is(e->name + n - 4u, ".TXT"))
                continue;
            char *name = langs.name[langs.count];
            u8 head[512];
            put(langs.file[langs.count], 0, e->name);
            language_code(e->name, name);       /* Its code, until its file names it. */
            /* V1.51.1 (the user's "pour l'anglais c'est E, pour l'italien IT : il faudrait noter les langues en
             * toutes lettres"): its "@nom=" line, whole, among its first 512 bytes (256 cut "English" to "E"). */
            if (!xo_fat_read(fs, e->cluster, e->size, 0, head, sizeof(head), &done)) {
                for (u32 k = 0; k + 5u < done; ++k) {
                    if ((k && head[k - 1u] != '\n') || head[k] != '@' || head[k + 1u] != 'n' || head[k + 2u] != 'o'
                        || head[k + 3u] != 'm' || head[k + 4u] != '=') continue;
                    u32 m = 0, at = k + 5u;
                    while (at < done && head[at] != '\r' && head[at] != '\n') at++;
                    if (at == done && done < e->size) break;              /* Its end not read: its code stays. */
                    for (k += 5u; k < at && m + 1u < XO_MENU_LANGUAGE_NAME; ++k) name[m++] = (char)head[k];
                    if (m) name[m] = 0;
                    break;
                }
            }
            langs.count++;
        }
        if (!more) break;
        skip += listed;
    }
}

/* Language `k` (0: French), its page shown again in it; French when its file cannot be read. */
/* V1.51.2: the file of language `k` (1 and up) read whole in memory of its own; 0 when it cannot be. */
SMALL static u8 *language_read(struct xo_fat *fs, u32 k, u32 *size) {
    u32 folder = 0, cluster = 0, done = 0;
    *size = 0;
    if (!k || k > langs.count || !language_folder(fs, &folder) || !file_in(fs, folder, langs.file[k - 1u], &cluster, size)
        || !*size || *size > LANGUAGE_FILE_MOST) return 0;
    u8 *text = xo_heap_take(*size + 1u, XO_OWNER_KERNEL);
    if (text && (xo_fat_read(fs, cluster, *size, 0, text, *size, &done) || done != *size)) {
        xo_heap_give(text);
        text = 0;
    }
    return text;
}

SMALL static void language_load(u32 k) {
    char line[XO_NETLOG_WIDTH], code[3];
    u32 problem = 0, folder = 0, cluster = 0, size = 0, done = 0, count = 0, behind = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    xo_lang_set(0, 0, 0, 0);                    /* French meanwhile; the files before go. */
    if (langs.text) xo_heap_give(langs.text);
    if (langs.back) xo_heap_give(langs.back);
    langs.text = langs.back = 0;
    langs.loaded = 0;
    if (k && k <= langs.count && language_folder(fs, &folder) && file_in(fs, folder, langs.file[k - 1u], &cluster, &size)
        && size && size <= LANGUAGE_FILE_MOST) {
        if (!langs.slots) langs.slots = xo_heap_take(LANGUAGE_SLOTS * 4u, XO_OWNER_KERNEL);
        langs.text = xo_heap_take(size + 1u, XO_OWNER_KERNEL);
        if (langs.text && langs.slots && !xo_fat_read(fs, cluster, size, 0, langs.text, size, &done) && done == size)
            count = xo_lang_set(langs.text, size, langs.slots, LANGUAGE_SLOTS);
        if (count) {
            langs.loaded = k;
        } else if (langs.text) {
            xo_heap_give(langs.text);
            langs.text = 0;
        }
    }
    language_code(langs.loaded ? langs.file[langs.loaded - 1u] : "FR", code);
    /* V1.51.2 (the user's "Oui, ajoute-les"): English behind another language, for what it does not say. */
    for (u32 e = 0; langs.loaded && !name_is(code, "EN") && e < langs.count && !behind; ++e) {
        char other[3];
        language_code(langs.file[e], other);
        if (!name_is(other, "EN")) continue;
        if (!langs.back_slots) langs.back_slots = xo_heap_take(LANGUAGE_SLOTS * 4u, XO_OWNER_KERNEL);
        langs.back = langs.back_slots ? language_read(fs, e + 1u, &size) : 0;
        behind = langs.back ? xo_lang_set_back(langs.back, size, langs.back_slots, LANGUAGE_SLOTS) : 0u;
        if (!behind && langs.back) {
            xo_heap_give(langs.back);
            langs.back = 0;
        }
        if (!behind) break;
    }
    u32 n = put(line, 0, k && !langs.loaded ? "LANGUE : FICHIER NON LU, FR, " : "LANGUE : ");
    n = put(line, n, code);
    n = put(line, n, ", TEXTES : ");
    n = put_dec(line, n, count);
    if (behind) {
        n = put(line, n, ", ANGLAIS DERRIERE : ");
        put_dec(line, n, behind);
    }
    xo_netlog_line(line);
    xo_menu_set_languages(&langs.name[0][0], langs.count, langs.loaded);
}

/* V1.52.0 (the user's "les thèmes, ce serait pas mieux de les dissocier du noyau pour en créer autant que l'on
 * veut ?", then "Oui, commence"; docs/THEMES.md): the themes of the key, a folder each in APP\Themes (16 at most,
 * a name of 12 letters at most) with its THEME.TXT, named by its "nom=" line; FOND.JPG or FOND.PNG beside it, if
 * any, the background's picture (1920 x 1080 points at most). Classique stays built in: the theme when none is
 * chosen, or when the chosen one cannot be read. REGLAGES.SAV keeps the folder's name. The journal says the
 * theme's number, never its name. V1.86.0 (the user's "mettre le thème Arc en principal de base", 23 December
 * 2026): a key whose REGLAGES.SAV says nothing (new, blank, or older than the themes) starts with Arc when its
 * folder is there; one that chose Classique (no folder written) keeps it. */
#define THEME_PICTURE_FILE_MOST (8u * 1024u * 1024u)
#define THEME_PICTURE_POINTS (1920u * 1080u)
static struct {
    u32 count, loaded;                          /* Found; the one in use (0: Classique). */
    char folder[XO_MENU_THEMES][SETTINGS_THEME + 1u];
    char name[XO_MENU_THEMES][XO_MENU_LANGUAGE_NAME];
    u32 *picture;
    char wanted[SETTINGS_THEME + 1u];           /* REGLAGES.SAV's, until the themes are found. */
} looks = {.wanted = "Arc"};

static u32 themes_folder(struct xo_fat *fs, u32 *folder) {
    return xo_place(fs, XO_PLACE_THEMES, folder);       /* V1.86.0: XENONOS\\Themes, else APP\\Themes. */
}

/* Theme `k` (1 and up): its folder's THEME.TXT read whole into `file` (XO_THEME_FILE_MOST + 1 bytes), its size;
 * 0 when there is none. Its folder in *dir. */
SMALL static u32 theme_file(struct xo_fat *fs, u32 k, u8 *file, u32 *dir) {
    u32 themes = 0, cluster = 0, size = 0, done = 0;
    if (!k || k > looks.count || !themes_folder(fs, &themes) || !xo_app_folder_in(fs, themes, looks.folder[k - 1u], dir)
        || !file_in(fs, *dir, "THEME.TXT", &cluster, &size) || !size || size > XO_THEME_FILE_MOST
        || xo_fat_read(fs, cluster, size, 0, file, size, &done) || done != size) return 0;
    return size;
}

LITTLE static void themes_scan(struct xo_fat *fs, u8 *file) {
    u32 folder = 0, skip = 0;
    looks.count = 0;
    if (!themes_folder(fs, &folder)) return;
    for (;;) {
        struct xo_fat_entry list[16];
        u32 listed = 0, more = 0;
        if (xo_fat_list(fs, folder, skip, list, 16u, &listed, &more)) break;
        for (u32 i = 0; i < listed && looks.count < XO_MENU_THEMES; ++i) {
            const struct xo_fat_entry *e = &list[i];
            u32 n = 0, dir = 0;
            while (e->name[n]) n++;
            if (!e->directory || !n || n > SETTINGS_THEME || e->name[0] == '.') continue;
            put(looks.folder[looks.count], 0, e->name);
            looks.count++;
            struct xo_theme read;
            u32 size = theme_file(fs, looks.count, file, &dir);
            if (!size) {
                looks.count--;                  /* No THEME.TXT: not a theme. */
                continue;
            }
            xo_theme_read(file, size, &read);
            put(looks.name[looks.count - 1u], 0, read.name[0] ? read.name : e->name);
        }
        if (!more) break;
        skip += listed;
    }
}

/* Its picture, if any: decoded, kept as the image's words; 0 when there is none or it cannot be. */
SMALL static u32 theme_picture(struct xo_fat *fs, u32 dir, u32 *width, u32 *height) {
    static const char *const names[2] = {"FOND.JPG", "FOND.PNG"};
    u32 cluster = 0, size = 0, done = 0, code = XO_PICTURE_NOT_THIS;
    for (u32 k = 0; k < 2u && !file_in(fs, dir, names[k], &cluster, &size); ++k) {}
    if (!size || size > THEME_PICTURE_FILE_MOST) return 0;
    u32 work_bytes = size + 5u * THEME_PICTURE_POINTS;
    u8 *file = xo_heap_take(size, XO_OWNER_KERNEL), *work = xo_heap_take(work_bytes, XO_OWNER_KERNEL);
    looks.picture = xo_heap_take(THEME_PICTURE_POINTS * 4u, XO_OWNER_KERNEL);
    if (file && work && looks.picture && !xo_fat_read(fs, cluster, size, 0, file, size, &done) && done == size)
        code = xo_picture_decode(file, size, looks.picture, THEME_PICTURE_POINTS, work, work_bytes, width, height);
    if (file) xo_heap_give(file);
    if (work) xo_heap_give(work);
    if (code != XO_PICTURE_OK || !*width || !*height || *width * *height > THEME_PICTURE_POINTS) {
        if (looks.picture) xo_heap_give(looks.picture);
        looks.picture = 0;
        return 0;
    }
    for (u32 i = 0; i < *width * *height; ++i) looks.picture[i] = xo_paint_word(looks.picture[i]);
    return 1;
}

/* Theme `k` (0: Classique), drawn at once; Classique when its file cannot be read. */
SMALL static void theme_load(u32 k) {
    char line[XO_NETLOG_WIDTH];
    u32 problem = 0, dir = 0, colours = 0, width = 0, height = 0, shown = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    struct xo_theme read;
    xo_theme_use(0);                            /* Classique meanwhile; the picture before goes. */
    if (looks.picture) xo_heap_give(looks.picture);
    looks.picture = 0;
    looks.loaded = 0;
    u8 *file = k ? xo_heap_take(XO_THEME_FILE_MOST + 1u, XO_OWNER_KERNEL) : 0;
    u32 size = file && fs ? theme_file(fs, k, file, &dir) : 0u;
    if (size) {
        colours = xo_theme_read(file, size, &read);
        xo_theme_use(&read);
        looks.loaded = k;
        shown = theme_picture(fs, dir, &width, &height);
        if (shown) xo_theme_picture(looks.picture, width, height);
    }
    if (file) xo_heap_give(file);
    u32 n = put(line, 0, k && !looks.loaded ? "THEME : FICHIER NON LU, CLASSIQUE" : looks.loaded ? "THEME : " : "THEME : CLASSIQUE");
    if (looks.loaded) {
        n = put_dec(line, n, looks.loaded);
        n = put(line, n, " SUR ");
        n = put_dec(line, n, looks.count);
        n = put(line, n, ", COULEURS : ");
        n = put_dec(line, n, colours);
        n = put(line, n, shown ? ", IMAGE : " : ", SANS IMAGE");
        if (shown) {
            n = put_dec(line, n, width);
            n = put(line, n, " X ");
            put_dec(line, n, height);
        }
    }
    xo_netlog_line(line);
    xo_menu_set_themes(&looks.name[0][0], looks.count, looks.loaded);
}

/* V1.85.0 (the user's "Libérer de la place"): at power-on, once the key is read, the large letters and
 * three sizes of pictograms from APP\INTERFACE.DAT (kernel/ui_file.c), kept for good; without it, or when it
 * is not this kernel's, the body's letters and the tiny pictograms stay. */
LITTLE static void interface_start(void) {
    u32 problem = 0, app = 0, cluster = 0, size = 0, done = 0, taken = 0, from = timebase_low();
    struct xo_fat *fs = xo_disk_volume(&problem);
    u32 found = fs && ((xo_place_new(fs, XO_PLACE_SYSTEM, &app) && file_in(fs, app, "INTERFACE.DAT", &cluster, &size))
                       || (folder_in(fs, 0, "APP", &app) && file_in(fs, app, "INTERFACE.DAT", &cluster, &size)));   /* V1.86.0. */
    u8 *file = found && size == xo_ui_file_bytes ? xo_heap_take(size, XO_OWNER_KERNEL) : 0;
    if (file && !xo_fat_read(fs, cluster, size, 0, file, size, &done) && done == size)
        taken = xo_ui_assets_take(file, size);
    if (file && !taken) xo_heap_give(file);
    if (!taken) {
        xo_netlog_line(!found ? "INTERFACE : INTERFACE.DAT ABSENT, LETTRES DE SECOURS"
                              : "INTERFACE : INTERFACE.DAT REFUSE (AUTRE VERSION), LETTRES DE SECOURS");
        return;
    }
    /* V1.86.0: the cards' real objects in the theme's colour, in memory of their own (kept for good). */
    u32 *room = xo_heap_take(xo_ui_card_words * 4u, XO_OWNER_KERNEL);
    xo_ui_objects_room(room, room ? xo_ui_card_words : 0u);
    char said[XO_NETLOG_WIDTH];
    u32 n = put(said, 0, "INTERFACE : INTERFACE.DAT LU EN MS ");
    n = put_dec(said, n, (timebase_low() - from) / (XO_TIMEBASE_HZ / 1000u));
    n = put(said, n, ", KO ");
    n = put_dec(said, n, size / 1024u);
    put(said, n, room ? ", OBJETS REELS OUI" : ", OBJETS REELS NON (PAS DE PLACE)");
    xo_netlog_line(said);
}

/* At power-on, once the key is read: the themes found, the one REGLAGES.SAV asks for. */
LITTLE static void themes_start(void) {
    u32 chosen = 0, problem = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    u8 *file = fs ? xo_heap_take(XO_THEME_FILE_MOST + 1u, XO_OWNER_KERNEL) : 0;
    if (file) {
        themes_scan(fs, file);
        xo_heap_give(file);
    }
    for (u32 k = 0; looks.wanted[0] && k < looks.count && !chosen; ++k)
        if (name_is(looks.folder[k], looks.wanted)) chosen = k + 1u;
    if (chosen) theme_load(chosen);
    else xo_menu_set_themes(&looks.name[0][0], looks.count, 0);
}

/* At power-on, once the key is read: the languages found, the one REGLAGES.SAV asks for. */
LITTLE static void languages_start(void) {
    u32 chosen = 0;
    languages_scan();
    for (u32 k = 0; langs.wanted[0] && k < langs.count && !chosen; ++k) {
        char code[3];
        language_code(langs.file[k], code);
        if (name_is(code, langs.wanted)) chosen = k + 1u;
    }
    if (chosen) language_load(chosen);
    else xo_menu_set_languages(&langs.name[0][0], langs.count, 0);
}

static void settings_load(void) {
    u8 data[SETTINGS_LAST + 1u] = {0};
    u32 problem = 0, length = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    u32 code = fs ? xo_save_read(fs, saves_folder(fs, "REGLAGES.SAV"), "REGLAGES.SAV", data, sizeof(data), &length) : XO_SAVE_ABSENT;
    u32 ours = code == XO_SAVE_OK && length >= 7u && data[0] == 'X' && data[1] == 'O' && data[2] == 'U' && data[3] == 'I';
    face.settings_file = code == XO_SAVE_OK || code == XO_SAVE_EMPTY;
    if (ours && (data[4] == 1u || (data[4] == 2u && length >= 9u) || (data[4] == 3u && length >= 10u)
                 || (data[4] == 4u && length >= 11u) || (data[4] == 5u && length >= 12u)
                 || (data[4] == 6u && length >= 13u) || (data[4] == 7u && length >= 17u)
                 || (data[4] == 8u && length >= 19u) || (data[4] == 9u && length >= 31u)
                 || (data[4] == 10u && length >= 38u) || (data[4] == 11u && length >= SETTINGS_OLD)
                 || (data[4] == 12u && length >= SETTINGS_BYTES) || (data[4] == 13u && length >= SETTINGS_NEW)
                 || (data[4] == 14u && length >= SETTINGS_V14) || (data[4] >= 15u && length >= SETTINGS_LAST))) {
        xo_menu_set_settings(data[5], data[6]);
        if (data[4] >= 2u) xo_menu_set_look(data[7], data[8]);
        if (data[4] >= 3u) chip_ui.wanted = data[9] != 0;
        if (data[4] >= 4u) devices_wanted_set(data[10] != 0);
        if (data[4] >= 5u) hd_wanted = data[11] == 1u;
        xo_menu_set_net_boot(data[4] >= 6u ? data[12] != 0 : 1u);     /* V1.29.0: yes, unless said otherwise. */
        net_boot_kept = xo_menu_net_boot();
        /* V1.30.0: Paris, the French keyboard, a normal mouse for the right hand, unless said otherwise. */
        if (data[4] >= 7u) xo_menu_set_region(data[13], data[14], data[15], data[16]);
        for (u32 k = 0; k < 2u; ++k)            /* V1.51.0: the language, two capitals (none: French). */
            langs.wanted[k] = data[4] >= 8u && data[17 + k] >= 'A' && data[17 + k] <= 'Z' ? (char)data[17 + k] : 0;
        langs.wanted[2] = 0;
        u32 t = 0;                              /* V1.52.0: the theme's folder (none: Classique). */
        for (; data[4] >= 9u && t < SETTINGS_THEME && data[19 + t] >= 32u && data[19 + t] < 127u; ++t)
            looks.wanted[t] = (char)data[19 + t];
        looks.wanted[t] = 0;
        wifi_point_known = data[4] >= 10u && data[31] == 1u;    /* V1.59.0. */
        for (u32 k = 0; k < 6u; ++k) wifi_point[k] = wifi_point_known ? data[32 + k] : 0u;
        wifi_point_channel = wifi_point_known && data[4] >= 11u ? data[38] : 0u;
        for (u32 k = 0; data[4] >= 12u && k < xo_emu_count() && k < XO_EMU_MOST; ++k) {     /* V1.72.0. */
            struct xo_emu_settings asked;
            xo_emu_unpack(k, data + SETTINGS_OLD + k * XO_EMU_SAVED, &asked);
            xo_menu_set_emu(k, &asked);
        }
        if (data[4] >= 13u) {                   /* V1.78.0: the sounds, the top bar, the weather. */
            const u8 *more = data + SETTINGS_BYTES;
            xo_menu_set_sounds(more[0], more[1], more[2]);
            weather.set = more[4] == 1u;
            weather.latitude = (int)(((u32)more[5] << 24) | ((u32)more[6] << 16) | ((u32)more[7] << 8) | more[8]);
            weather.longitude = (int)(((u32)more[9] << 24) | ((u32)more[10] << 16) | ((u32)more[11] << 8) | more[12]);
            u32 n = 0;
            for (; weather.set && n + 1u < XO_WEATHER_PLACE_BYTES && more[13u + n] >= 32u; ++n) weather.place[n] = (char)more[13u + n];
            weather.place[n] = 0;
            if (!n) weather.set = 0;
            xo_menu_set_weather(weather.place, more[3]);
        }
        if (data[4] >= 14u) xo_menu_set_cd_titles(data[SETTINGS_NEW]);       /* V1.80.0. */
        if (data[4] >= 15u) xo_menu_set_system_files(data[SETTINGS_V14]);    /* V1.86.0. */
        xo_netlog_line(data[4] >= 2u ? "REGLAGES : LUS SUR LA CLE (REGLAGES.SAV)"
                                     : "REGLAGES : LUS SUR LA CLE (REGLAGES.SAV, VERSION 1)");
    } else {
        xo_netlog_line(face.settings_file ? "REGLAGES : FICHIER VIDE, REGLAGES DE DEPART"
                                          : "REGLAGES : PAS DE REGLAGES.SAV SUR LA CLE, REGLAGES DE DEPART");
    }
}

static void settings_write(u32 quiet);
static void settings_save(void) { settings_write(0); }

/* `quiet`: no note on the screen (V1.59.0: the access point kept at power-on, behind the menu). */
static void settings_write(u32 quiet) {
    (void)quiet;                                /* The crash test's build shows no note. */
    char asked[3] = {0, 0, 0};
    if (langs.loaded) language_code(langs.file[langs.loaded - 1u], asked);
    u8 data[SETTINGS_LAST + 1u] = {'X', 'O', 'U', 'I', 15u, (u8)xo_menu_backdrop(), (u8)xo_menu_motion(),
                                    (u8)xo_menu_accent(), (u8)xo_menu_rest(), (u8)chip_ui.wanted,
                                    (u8)devices_wanted_get(), (u8)hd_wanted, (u8)xo_menu_net_boot(),
                                    (u8)xo_menu_timezone(), (u8)xo_keymap_selected(), (u8)xo_menu_mouse_speed(),
                                    (u8)xo_menu_mouse_left_handed(), (u8)asked[0], (u8)asked[1], 0};
    for (u32 k = 0; looks.loaded && k < SETTINGS_THEME && looks.folder[looks.loaded - 1u][k]; ++k)
        data[19 + k] = (u8)looks.folder[looks.loaded - 1u][k];     /* V1.52.0: the theme's folder. */
    data[31] = (u8)wifi_point_known;                                /* V1.59.0: the access point. */
    for (u32 k = 0; k < 6u; ++k) data[32 + k] = wifi_point[k];
    data[38] = (u8)wifi_point_channel;                              /* V1.60.0. */
    for (u32 k = 0; k < xo_emu_count() && k < XO_EMU_MOST; ++k)      /* V1.72.0: Réglages › Émulateurs. */
        xo_emu_pack(xo_menu_emu(k), data + SETTINGS_OLD + k * XO_EMU_SAVED);
    u8 *more = data + SETTINGS_BYTES;           /* V1.78.0: the sounds, the top bar, the weather. */
    more[0] = (u8)xo_menu_sounds();
    more[1] = (u8)xo_menu_boot_sound();
    more[2] = (u8)xo_menu_bare_bar();
    more[3] = (u8)xo_menu_fahrenheit();
    more[4] = (u8)weather.set;
    for (u32 k = 0; k < 4u; ++k) {
        more[5u + k] = (u8)((u32)weather.latitude >> (24u - 8u * k));
        more[9u + k] = (u8)((u32)weather.longitude >> (24u - 8u * k));
    }
    for (u32 k = 0; weather.set && k + 1u < XO_WEATHER_PLACE_BYTES && weather.place[k]; ++k) more[13u + k] = (u8)weather.place[k];
    data[SETTINGS_NEW] = (u8)xo_menu_cd_titles();       /* V1.80.0. */
    data[SETTINGS_V14] = (u8)xo_menu_system_files();    /* V1.86.0. */
    u32 problem = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    net_boot_kept = xo_menu_net_boot();
    u32 code = fs ? xo_save_write(fs, saves_folder(fs, "REGLAGES.SAV"), "REGLAGES.SAV", data, SETTINGS_LAST, xo_disk_write) : XO_SAVE_ABSENT;
    xo_netlog_line(code == XO_SAVE_OK ? "REGLAGES : GARDES SUR LA CLE"
                   : code == XO_SAVE_ABSENT ? "REGLAGES : PAS DE REGLAGES.SAV, GARDES POUR CETTE SESSION"
                                            : "REGLAGES : NON GARDES (ERREUR DE LA CLE)");
#ifndef XO_CRASH_TEST
    if (!quiet)
    xo_shell_note(code == XO_SAVE_OK ? "R\xe9glages gard\xe9s sur la cl\xe9"
                  : code == XO_SAVE_ABSENT ? "R\xe9glages gard\xe9s pour cette session"
                                           : "R\xe9glages non gard\xe9s : erreur de la cl\xe9",
                  code == XO_SAVE_OK ? XO_ICON_CHECK : XO_ICON_ALERT, loop.uptime_ms);
#endif
}

/* ---- what the console is made of (docs/MATERIEL.md) ----
 * Everything here is read from the console; nothing is set. */
static u32 cpu_version(void) {
    u32 value;
    __asm__ volatile("mfspr %0, 287" : "=r"(value));       /* The processor version register. */
    return value;
}

ONE_COPY
static u32 put_hex_in(char *out, u32 room, u32 n, u32 value, u32 digits) {
    char text[9];
    u32 count = 0;
    if (digits > 8u) digits = 8;
    while (digits--) {
        u32 nibble = (value >> (digits * 4u)) & 15u;
        text[count++] = (char)(nibble < 10u ? '0' + nibble : 'A' + nibble - 10u);
    }
    text[count] = 0;
    return put_in(out, room, n, text);
}

static void console_hex(u32 value, u32 digits) {
    char text[9];
    put_hex(text, 0, value, digits);
    xo_console_puts(text);
}

static struct xo_hardware hardware;

/* ---- the timer interrupt (docs/EXCEPTIONS.md) ----
 * Off at boot: it is switched on from the hardware page, and then stays on
 * until the console is switched off. Thread 0 only. */
u8 xo_irq_frames[XO_IRQ_THREADS * XO_IRQ_FRAME_BYTES] __attribute__((aligned(16)));
u8 xo_irq_stacks[XO_IRQ_THREADS * XO_IRQ_STACK_BYTES] __attribute__((aligned(16)));
#define IRQ_FRAME_SRR1_LOW 75u                  /* Word of the frame: byte 296 is SRR1, its low half follows. */
#define IRQ_CONTROLLER 0x00050000u              /* Interrupt controller: 0x1000 a thread. */
#define IRQ_PRIORITY 0x08u                      /* Interrupts below this priority are held back... */
#define IRQ_NONE 0x7cu                          /* ...and nothing is above this one. */
/* Row 1, step 1 (M71, the user's decision write by write, docs/EXCEPTIONS.md). */
#define IRQ_SEND 0x10u                          /* Sends a signal: the threads in bits 16 and up, its number below. */
#define IRQ_TAKE 0x50u                          /* The number waiting; reading it takes it. XeLL reads it. */
#define IRQ_DONE 0x68u                          /* Ends an interrupt; the thread's level is then the value written. */
#define IRQ_SIGNALS_ONLY 0x74u                  /* Threshold of the trial: the signals above, every device held. */
#define IRQ_SIGNAL_TO_THREAD_0 0x00010078u      /* The signal 0x78, to thread 0 alone. */
/* Row 1, step 3 (M75, the user's decision write by write). */
#define IRQ_CLOCK_IN 0x70u                      /* Level of the clock's trial: the clock and the signals above it. */
#define SMC_CLOCK 0xea00106cu                   /* The clock's register: Linux writes 0 there to acknowledge it, */
#define SMC_CLOCK_XELL 0x01000000u              /* XeLL this at its start ("irqs preinit, SMC related"). */
/* Row 1, step 4 (M76, the user's decision write by write). */
#define IRQ_ALL_IN 0x00u                        /* Linux's level: every number above it comes in. */
#define SMC_TRIAL_SECONDS 10u
#define SMC_TRIAL_CLOCKS 2u                     /* The clock coming more often than this ends the trial. */
/* Row 1, step 4 continued (M77, the user's decision write by write): the
 * system controller's acknowledgement, as Linux 2.6.24's driver does it. */
#define SMC_IRQ_STATE 0xea001050u              /* What it asks for; Linux reads it. */
#define SMC_IRQ_ACK 0xea001058u                /* The bits answered; Linux writes back what it kept. */
#define SMC_IRQ_MESSAGE 0x10000000u            /* The only bit Linux keeps: a message has come. */

/* Entered from arch/powerpc/cpu.S: interrupts masked, own stack, every
 * register of the interrupted code already saved. Counters and processor
 * registers only, but for the trial of the signal: see include/irq.h. */
/* The sleep frames of arch/powerpc/cpu.S, 128 bytes a thread. */
u32 xo_sleep_frames[XO_IRQ_THREADS][32] __attribute__((aligned(128)));
#define IRQ_FRAME_R1_LOW 3u                     /* V1.45.0: the stack pointer, */
#define IRQ_FRAME_LR_LOW 65u                    /* and where the interrupted code would go back to. */
#define IRQ_FRAME_R3_HIGH 6u
#define IRQ_FRAME_R3_LOW 7u
#define IRQ_FRAME_SRR0_HIGH 72u
#define IRQ_FRAME_SRR0_LOW 73u
#define IRQ_FRAME_SRR1_HIGH 74u

/* What is kept of each program that can be open (docs/PROTECTION.md, step
 * 7): nothing here is shared between two of them.
 * `stop`: it must end. Set by thread 0 or by one of its own threads, read
 * by its threads' timers, so that a program that asks for nothing ends too. */
static struct {
    volatile u32 stop;
    u32 running;                                /* Without rights, on threads of its own. */
    u32 entry;                                  /* Its first instruction, as it sees it. */
    u32 stacks;                                 /* Where its tasks' stacks are in memory. */
    u32 vector;                                 /* V1.20.0: the vector unit, on its threads (version 13). */
} programs[XO_PROGRAMS];

/* The program a thread works for; the first one for any other thread. */
static u32 program_of(u32 thread) {
    u32 program = thread < XO_VM_THREADS ? xo_vm_program[thread] : 0;
    return program < XO_PROGRAMS ? program : 0;
}

static u32 programs_open(void) {
    u32 open = 0;
    for (u32 program = 0; program < XO_PROGRAMS; ++program) open += programs[program].running != 0;
    return open;
}

/* The interrupted code is a program without rights: instead of going back
 * to it, the thread goes on with xo_user_exit(code), in the machine state
 * the kernel had when it started the program. Only the frame changes. */
static void user_interrupt(u32 thread, u32 *frame, u32 code) {
    frame[IRQ_FRAME_R3_HIGH] = 0;
    frame[IRQ_FRAME_R3_LOW] = code;
    frame[IRQ_FRAME_SRR0_HIGH] = 0;
    frame[IRQ_FRAME_SRR0_LOW] = (u32)xo_user_exit;
    frame[IRQ_FRAME_SRR1_HIGH] = xo_user_frames[thread][XO_USER_FRAME_STATE];
    frame[IRQ_FRAME_SRR1_LOW] = xo_user_frames[thread][XO_USER_FRAME_STATE + 1u];
}

void xo_interrupt(u32 vector, u32 *frame) {
    u32 thread = ((u32)frame - (u32)xo_irq_frames) / XO_IRQ_FRAME_BYTES;
    if (vector == XO_VECTOR_WAKE && xo_sleep_frames[thread][0] == 1u) {
        /* A thread that went to sleep in xo_cpu_pause: it goes on from the
         * place and in the machine state it noted itself before sleeping,
         * whatever the processor recorded. */
        xo_irq_woken(thread, frame[IRQ_FRAME_SRR0_LOW], frame[IRQ_FRAME_SRR1_LOW]);
        frame[IRQ_FRAME_SRR0_HIGH] = 0;
        frame[IRQ_FRAME_SRR0_LOW] = (u32)xo_cpu_pause_resume;
        frame[IRQ_FRAME_SRR1_HIGH] = xo_sleep_frames[thread][4];
        frame[IRQ_FRAME_SRR1_LOW] = xo_sleep_frames[thread][5];
        /* Thread 0 was woken by the timer it also takes interrupts from:
         * the decrementer is set to pass zero again at once, so that the
         * timer interrupt comes as soon as interrupts are allowed again
         * (what Linux does on the Cell processor). */
        if (thread == 0) xo_cpu_dec_set(1);
        return;
    }
    if (vector == XO_VECTOR_EXTERNAL
        && (xo_irq_signal_armed(thread) || xo_irq_clock_armed(thread) || xo_irq_smc_armed(thread)
            || xo_irq_hdd_armed(thread) || xo_irq_dvd_armed(thread) || xo_irq_devices_served(thread))) {
        /* During the trial of the signal, of the clock or of the system
         * controller only (row 1, steps 1, 3 and 4), and of the next
         * devices (the hard disk, M82; the disc drive, M128). The two
         * registers of the controller an interrupt may touch, of this
         * thread's own block: the number waiting, read (that takes it),
         * and the end of a signal. Anything else: masked, as before. */
        u32 block = IRQ_CONTROLLER + thread * 0x1000u;
        if (xo_irq_external(thread, xo_mmio_read64be_low(block + IRQ_TAKE), timebase_low()) == XO_IRQ_GO_ON)
            /* Ended at the trial's level, as XeLL ends its signals: with 0,
             * the clock that waits came in at once (M72 on the console). */
            xo_mmio_write64be(block + IRQ_DONE, 0, IRQ_SIGNALS_ONLY);
        else
            frame[IRQ_FRAME_SRR1_LOW] &= ~0x8000u;
        return;
    }
    if (vector == XO_VECTOR_TIMER) {
        xo_cpu_dec_set(xo_irq_reload(xo_cpu_dec_get()));
        xo_cpu_hdec_set(0x7fffffffu);           /* Kept far from zero: it must never ask for anything. */
        /* V1.45.0: where the main loop stands, when its guard asks (include/watch.h). Memory read only. */
        if (thread == 0)
            xo_watch_sample(frame[IRQ_FRAME_SRR0_LOW], frame[IRQ_FRAME_LR_LOW], frame[IRQ_FRAME_R1_LOW],
                            frame[IRQ_FRAME_SRR1_LOW] & 0x4000u, (const u8 *)__stack_bottom, (u32)__stack_bottom,
                            (u32)__stack_top);
    }
    u32 mask = xo_irq_taken(thread, vector) == XO_IRQ_MASK;
    if ((frame[IRQ_FRAME_SRR1_LOW] & 0x4000u) && xo_user_frames[thread][0]) {
        u32 stop = programs[program_of(thread)].stop;
        xo_irq_user(thread, frame[IRQ_FRAME_SRR0_LOW], mask || stop);          /* For the measures only. */
        /* Problem state cannot come back masked: after an interrupt that
         * must be, the program ends. */
        if (mask) user_interrupt(thread, frame, XO_USER_INTERRUPTED);
        else if (stop) user_interrupt(thread, frame, 0xffffffffu);
        return;
    }
    if (mask)
        frame[IRQ_FRAME_SRR1_LOW] &= ~0x8000u;  /* Back with interrupts masked: no storm. */
}

static void vector_install(u32 vector, const u32 *stub) {
    volatile u32 *slot = (volatile u32 *)vector;
    slot[0] = stub[0];
    slot[1] = stub[1] | vector;
    slot[2] = stub[2];
    xo_flush_code(vector, 128);
}

/* Switches the timer interrupt on for thread 0. Returns 0 when it is on,
 * 1 when the processor is not set as expected and nothing was tried. */
static u32 irq_start(void) {
    if (irq_active) return 0;
    if (xo_cpu_lpcr(0) & 1u) {
        /* The hypervisor's decrementer could interrupt too, and this
         * kernel has no entry for it: not tried. */
        xo_netlog_line("MINUTERIE : NON ESSAYEE, LPCR");
        return 1;
    }
    /* What is known goes to the PC first: if the console were to freeze
     * below, the journal would still say how far it got. */
    xo_netlog_line("MINUTERIE : ALLUMAGE");
    for (u32 i = 0; i < 300u; ++i) {
        step();
        xo_delay_ms(1);
    }
    xo_cpu_irq_off();
    xo_irq_reset();
    vector_install(XO_VECTOR_EXTERNAL, xo_interrupt_stub);
    vector_install(XO_VECTOR_TIMER, xo_interrupt_stub);
    /* No device interrupt is wanted yet: this thread tells the controller
     * to hold them all back, as libxenon does before it puts a thread to
     * sleep. */
    xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_NONE);
    xo_cpu_hdec_set(0x7fffffffu);
    xo_irq_rate(XO_IRQ_HZ);
    xo_cpu_dec_set(XO_IRQ_PERIOD);
    xo_cpu_irq_on();
    irq_active = 1;
    return 0;
}

/* Called once, a few seconds after the start: the timer is switched on,
 * and switched off again if nothing comes within a tenth of a second. */
static void irq_boot(void) {
    char line[XO_NETLOG_WIDTH];
    if (irq_start()) return;
    xo_delay_ms(100);
    u32 counted = xo_irq_ticks(0);
    if (!counted && !xo_irq_stopped(0)) {
        xo_cpu_irq_off();
        vector_install(XO_VECTOR_EXTERNAL, xo_vector_stub);
        vector_install(XO_VECTOR_TIMER, xo_vector_stub);
        irq_active = 0;
    }
    log_number(line, "MINUTERIE : INTERRUPTIONS EN 100 MS ", counted, counted ? "" : " (ETEINTE)");
    xo_netlog_line(line);
}

/* ---- threads that sleep (docs/COEURS.md) ----
 * Runs on the thread that goes to sleep, with nothing to do: threads 1 to
 * 5 only, whose interrupts are always masked. The first time, the thread
 * tells the interrupt controller to hold every device interrupt back, and
 * allows its timer to wake it; then, each time, it sleeps a millisecond. */

/* Thread 0 sleeps too, between two turns of its loop that found nothing to
 * do: until the next interrupt of its timer, which then runs a thousand
 * times a second so that the pad is still read every millisecond.
 *
 * Interrupts are masked for the time: the thread is woken as the others
 * are, through vector 0x100, and its timer interrupt follows once they are
 * allowed again. It only stops when the decrementer is still well above
 * zero: a decrementer that had already passed zero would wake nobody. */
static u32 sleep_level;                         /* 0 none, 1 threads 1 to 5, 2 thread 0 as well. */
static volatile u32 main_slept_at;              /* Time base when thread 0 last stopped. */

static void main_pause(void) {
    xo_cpu_irq_off();
    if (xo_irq_may_pause(xo_cpu_dec_get())) {
        main_slept_at = timebase_low();
        __asm__ volatile("sync" ::: "memory");
        xo_cpu_pause(0);
    }
    xo_cpu_irq_on();
}

/* The page of the timer and of sleep. `settle`: time left to the threads
 * before they are looked at, in milliseconds. */
/* Row 1 of the processor's table, step 1 (docs/EXCEPTIONS.md; the user's
 * decision, 2026-12-02, write by write): thread 0 sends itself the signal
 * 0x78 a hundred times, one at a time, its threshold at 0x74 for the trial
 * only, so that the signals come in and every device stays held. No
 * device is involved. Started by a button, never at power-on. */

/* The next devices, step 3: the hard disk served by interrupt, for nine
 * commands (M82, the user's decision, 2026-12-03, write by write). M81
 * showed that the disk raises its interrupt as XeLL leaves it: nothing is
 * written to the disk. Its line of the bridge is joined to thread 0 (Linux's
 * value, which also clears its old request), the clock is stopped (M75), and
 * thread 0's level goes to 0x14: the disk (0x20) comes in, the system
 * controller (0x14) stays held. Then one identification and eight reads of
 * the data zone's first sector (the commands the kernel has): each time the
 * disk asks, the interrupt only takes its number and ends it at 0x74, which
 * holds it; the driver reads the disk's state as it always has, which is
 * what acknowledges a disk; the level is let down again before the next
 * command. At the end everything is put back as before. Another number, more
 * than XO_IRQ_HDD_LIMIT requests, or the clock coming back: as before. */

/* Row 1 of the processor's table, step 3 (docs/EXCEPTIONS.md; the user's
 * decision, 2026-12-02, write by write): the clock (0x74), the first device
 * served by interrupt, for one second. Thread 0's level goes to 0x70: the
 * clock comes in, the system controller (0x14) and every other device stay
 * held. The interrupt only takes the clock's number and ends it at 0x74,
 * which holds the clock; this loop then acknowledges it as Linux does (0 at
 * 0xEA00106C) and lets it in again. At the end, everything is put back as
 * XeLL left it. No device is touched inside the interrupt. */

/* Row 1 of the processor's table, step 4 (docs/EXCEPTIONS.md; the user's
 * decision, 2026-12-02, write by write): the system controller (0x14)
 * served by interrupt for ten seconds. The clock is stopped first with
 * Linux's 0, which M75 showed stops it. Thread 0's level then goes to 0,
 * Linux's own: whatever is routed to thread 0 comes in. The interrupt only
 * takes the number and ends it at 0x74, which holds the controller; this
 * loop then acknowledges it as Linux 2.6.24 does (its state read, the bit
 * "a message has come" kept and written back; M77: M76 showed that
 * without it the controller asks all the time), reads its messages as the
 * main loop always has (xo_smc_poll) and lets it in again. The clock may still come once or twice, a request
 * already on its way: counted and let in again, nothing written; more
 * often, the trial ends. Any other number: masked, as before. At the end,
 * everything is put back as XeLL left it. Nothing is sent to the
 * controller, and no device is touched inside the interrupt. */
static struct {
    u32 ran, count, messages, empty, acks, clocks, cut, stopped, odd_seen, odd, odd_after, state_before, state_after;
} smcirq;

static void smcirq_log(void) {
    char line[XO_NETLOG_WIDTH];
    if (smcirq.ran != 1u) return;
    u32 n = put(line, 0, "ALIMENTATION : ");
    n = put_dec(line, n, smcirq.count);
    n = put(line, n, " INTERRUPTIONS EN 10 S, ");
    n = put_dec(line, n, smcirq.messages);
    n = put(line, n, " MESSAGES, ");
    n = put_dec(line, n, smcirq.empty);
    n = put(line, n, " SANS MESSAGE, HORLOGE ");
    put_dec(line, n, smcirq.clocks);
    xo_netlog_line(line);
    n = put(line, 0, "ALIMENTATION : ACQUITTEES ");
    n = put_dec(line, n, smcirq.acks);
    n = put(line, n, ", ETAT (+50) AVANT ");
    n = put_hex(line, n, smcirq.state_before, 8);
    n = put(line, n, ", APRES ");
    put_hex(line, n, smcirq.state_after, 8);
    xo_netlog_line(line);
    if (smcirq.cut) xo_netlog_line("ALIMENTATION : ESSAI ARRETE, L'HORLOGE REVIENT");
    if (smcirq.stopped) xo_netlog_line("ALIMENTATION : INTERRUPTIONS COUPEES, COMME AVANT");
    if (!smcirq.odd_seen) return;
    n = put(line, 0, "ALIMENTATION : NUMERO INATTENDU ");
    n = put_hex(line, n, smcirq.odd, 8);
    n = put(line, n, ", APRES ");
    put_dec(line, n, smcirq.odd_after);
    xo_netlog_line(line);
}

/* The trial's lines of the controller's page: three at most. */
static void smc_lines(void) {
    u32 wrong = smcirq.odd_seen || smcirq.stopped || smcirq.cut;
    xo_console_color(wrong ? XO_AMBER : XO_WHITE);
    xo_console_puts("PAR INTERRUPTION (A) : ");
    if (!smcirq.ran) {
        xo_console_puts("PAS ESSAYE\n");
    } else if (smcirq.ran == 2u) {
        xo_console_puts("RIEN ESSAYE (MINUTERIE ARRETEE OU SOMMEIL)\n");
    } else if (smcirq.ran == 3u) {
        xo_console_puts("EN COURS, 10 SECONDES\n");
        xo_console_puts("  APPUIE SUR EJECTION, JAMAIS SUR L'ALLUMAGE\n");
    } else {
        xo_console_dec(smcirq.count);
        xo_console_puts(" EN 10 SECONDES, ");
        xo_console_dec(smcirq.messages);
        xo_console_puts(" MESSAGES LUS\n");
        xo_console_color(wrong ? XO_AMBER : XO_GREY);
        xo_console_puts("  ACQUITTEES ");
        xo_console_dec(smcirq.acks);
        xo_console_puts(", SANS MESSAGE ");
        xo_console_dec(smcirq.empty);
        xo_console_puts(", HORLOGE ");
        xo_console_dec(smcirq.clocks);
        xo_console_putc('\n');
    }
    if (smcirq.ran == 1u && wrong) {
        xo_console_color(XO_AMBER);
        xo_console_puts(" ");
        if (smcirq.cut) xo_console_puts(" ESSAI ARRETE (HORLOGE)");
        if (smcirq.stopped) xo_console_puts(" INTERRUPTIONS COUPEES");
        if (smcirq.odd_seen) {
            xo_console_puts(" NUMERO ");
            console_hex(smcirq.odd, 8);
        }
        xo_console_putc('\n');
    }
    xo_console_color(XO_WHITE);
}

/* Row 1 of the processor's table, step 5 (docs/EXCEPTIONS.md; the user's
 * decision, 2026-12-02, write by write): the system controller served by
 * interrupt for as long as its switch is on (Y on its page); since M79
 * (the user's decision) also switched on once at power-on, by
 * smcserve_boot. As in the trial of step 4: the clock stopped, thread 0's level
 * at 0, the interrupt takes the number and ends it at 0x74. Then the loop
 * (step(), each turn) acknowledges as Linux does, reads the state once more
 * right after (M77 saw each request twice; whether this read changes that
 * is measured, as "doubles"), reads the messages and lets it in again; the
 * turn's own reading of the messages waits meanwhile (smc_listen). Back to
 * that reading, everything as XeLL left it, when the switch is turned off,
 * when another number came (thread 0 masked, as before), when the clock
 * comes back, at more than SMCSERVE_PER_SECOND requests in a second, and
 * before each trial. Nothing is sent to the controller, and no device is
 * touched inside the interrupt. */
#define SMCSERVE_PER_SECOND 200u
enum { SMCSERVE_ASKED = 1, SMCSERVE_MASKED, SMCSERVE_CLOCK, SMCSERVE_STORM, SMCSERVE_TRIAL };
static struct {
    u32 on, ever, refused, why, since, ended_after, requests, acks, messages, doubles, clocks, odd_seen, odd;
    u32 seen_requests, seen_clocks, seen_none, second, in_second, logged;
    u32 hdd_on, hdd_ever, hdd_refused, hdd_requests, hdd_seen, hdd_line_before, hdd_line_restored, hdd_back;
    u32 hdd_unusual, hdd_at_boot, hdd_absent, hdd_idle, hdd_commands_at;
} smcserve;

static const char *smcserve_why(void) {
    return smcserve.why == SMCSERVE_ASKED ? "A LA DEMANDE" : smcserve.why == SMCSERVE_MASKED ? "UN AUTRE NUMERO"
         : smcserve.why == SMCSERVE_CLOCK ? "L'HORLOGE REVIENT" : smcserve.why == SMCSERVE_STORM ? "TROP DE DEMANDES"
         : smcserve.why == SMCSERVE_TRIAL ? "POUR UN ESSAI" : "";
}

static void smcserve_counts_log(void) {
    char line[XO_NETLOG_WIDTH];
    u32 n = put(line, 0, "ALIMENTATION : CONTINU, DEMANDES ");
    n = put_dec(line, n, smcserve.requests);
    n = put(line, n, ", ACQUITTEES ");
    n = put_dec(line, n, smcserve.acks);
    n = put(line, n, ", MESSAGES ");
    n = put_dec(line, n, smcserve.messages);
    n = put(line, n, ", DOUBLES ");
    put_dec(line, n, smcserve.doubles);
    xo_netlog_line(line);
}

/* The hard disk joined to the service (M84, the user's decision,
 * 2026-12-03): for as long as LB is on, and only while the service runs,
 * its line of the bridge holds Linux's value (joined to thread 0); its own
 * value is given back after. Since M85 (the user's decision, 2026-12-03)
 * also joined once at power-on, right after the service (smcserve_boot).
 * Joined only if its line holds what XeLL leaves there, the bits "a
 * request waits" set aside (SMCSERVE_HDD_USUAL, read from M80 to M84);
 * otherwise left alone. Nothing is written to the disk: the driver reads
 * its state during each command, which is what acknowledges a disk (M82).
 * Its requests come only from the kernel's own commands: they are not
 * counted with the system controller's by the second. M85 showed that the
 * request XeLL leaves stays raised until the disk's state is read: joined
 * before any command, it came back at each turn, some 4700 a second. So
 * since M86 the state is read once just before joining (no disk: nothing
 * done), and the disk is let go at once if its requests outnumber the
 * commands given to it since by more than SMCSERVE_HDD_SLACK. */
#define SMCSERVE_HDD_USUAL 0x00800488u
#define SMCSERVE_HDD_ABSENT 0xffu
#define SMCSERVE_HDD_SLACK 20u
/* The bridge's sixteen lines (M74; their trials left with the Workshop in V1.35.0): one register each; the hard
 * disk's is line 2, number 0x20; Linux's way to a thread 0 is 0x00800180 | number / 4; "a request waits". */
#define BRIDGE_LINES 0xea000010u
#define BRIDGE_HDD_LINE 2u
#define BRIDGE_HDD_NUMBER 0x20u
#define BRIDGE_TO_THREAD_0 0x00800180u
#define BRIDGE_WAITING 0x01400000u
static void smcserve_hdd_log(const char *what) {
    char line[XO_NETLOG_WIDTH];
    u32 n = put(line, 0, "DISQUE DUR : EN CONTINU, ");
    n = put(line, n, what);
    n = put(line, n, ", ");
    n = put_dec(line, n, smcserve.hdd_requests);
    n = put(line, n, " INTERRUPTIONS, ");
    n = put_dec(line, n, xo_hdd_commands() - smcserve.hdd_commands_at);
    put(line, n, " COMMANDES");
    xo_netlog_line(line);
}

static void smcserve_hdd_start(u32 at_boot) {
    u32 at = BRIDGE_LINES + 4u * BRIDGE_HDD_LINE;
    if (smcserve.hdd_on) return;
    smcserve.hdd_refused = smcserve.hdd_unusual = smcserve.hdd_absent = 0;
    if (!smcserve.on) {
        smcserve.hdd_refused = 1;
        xo_netlog_line("DISQUE DUR : EN CONTINU, RIEN FAIT (LE SERVICE Y D'ABORD)");
        return;
    }
    smcserve.hdd_line_before = xo_mmio_read32le(at);
    if ((smcserve.hdd_line_before & ~BRIDGE_WAITING) != SMCSERVE_HDD_USUAL) {   /* Not as XeLL leaves it (M85). */
        char line[XO_NETLOG_WIDTH];
        smcserve.hdd_unusual = 1;
        u32 n = put(line, 0, "DISQUE DUR : EN CONTINU, RIEN FAIT (LIGNE ");
        n = put_hex(line, n, smcserve.hdd_line_before, 8);
        put(line, n, ")");
        xo_netlog_line(line);
        return;
    }
    if (xo_hdd_status() == SMCSERVE_HDD_ABSENT) {     /* Read once: what XeLL left raised is acknowledged (M86). */
        smcserve.hdd_absent = 1;
        xo_netlog_line("DISQUE DUR : EN CONTINU, RIEN FAIT (PAS DE DISQUE)");
        return;
    }
    smcserve.hdd_ever = 1;
    smcserve.hdd_at_boot = at_boot;
    smcserve.hdd_idle = 0;
    smcserve.hdd_requests = smcserve.hdd_seen = smcserve.hdd_back = 0;
    smcserve.hdd_commands_at = xo_hdd_commands();
    xo_irq_hdd_serve(0, 1);                     /* Counted before anything can come. */
    xo_mmio_write32le(at, BRIDGE_TO_THREAD_0 | (BRIDGE_HDD_NUMBER / 4u));     /* Joined to thread 0 while LB is on. */
    smcserve.hdd_on = 1;
    smcserve_hdd_log(at_boot ? "RELIE AU DEMARRAGE" : "RELIE");
}

static void smcserve_hdd_stop(void) {
    u32 at = BRIDGE_LINES + 4u * BRIDGE_HDD_LINE;
    if (!smcserve.hdd_on) return;
    smcserve.hdd_on = 0;
    xo_mmio_write32le(at, smcserve.hdd_line_before);    /* Given back what it held. */
    smcserve.hdd_line_restored = xo_mmio_read32le(at);
    smcserve.hdd_back = smcserve.hdd_line_restored == smcserve.hdd_line_before;
    for (u32 begin = timebase_low(); timebase_low() - begin < XO_TIMEBASE_HZ / 100u;) {}   /* What was on its way. */
    smcserve.hdd_requests = xo_irq_hdds(0);
    xo_irq_hdd_serve(0, 0);
    smcserve_hdd_log(smcserve.hdd_back ? "RENDU COMME AVANT" : "RENDU, PAS COMME AVANT");
}

/* V1.9.0, M138 (the user's decision of 5 December 2026: "on termine le CPU
 * en 1 fois", then "Oui, fais tout"): the devices that can interrupt,
 * served by the continuous service besides the system controller and the
 * hard disk. While the service runs and the switch of Réglages › Avancé is
 * on (INTERRUPTIONS DES APPAREILS, REGLAGES.SAV version 4), each is joined
 * from the main loop (devices_join), never inside a driver's wait:
 *   - the disc drive, line 1, as the hard disk (M84 to M86): joined only if
 *     the line holds XeLL's value, its state read once before (0xff: not
 *     joined), nothing written to it; let go when its requests outnumber
 *     DEVICE_DISC_PER packets plus DEVICE_DISC_SLACK;
 *   - the four USB controllers, lines 4 to 7, and the wired network, line
 *     10: joined with Linux's value only if the line holds XeLL's (M74, the
 *     waiting bits set aside), the device's own requests cleared first and
 *     allowed after (kernel/usb.c, kernel/ehci.c, kernel/enet.c); a
 *     network that does not run is not joined;
 *   - the screen's blank, number 0x58 (no line of the bridge): cleared,
 *     allowed in the chip (kernel/gpu.c), then checked for a tenth of a
 *     second (DEVICE_SCREEN_LEAST to DEVICE_SCREEN_MOST must come), else let
 *     go at once.
 * The interrupt only counts (kernel/irq.c). Each turn (smcserve_turn) the
 * devices that asked are cleared before the level is let down again. More
 * than a device's own number in a second: that one is let go. Let go: its
 * requests forbidden in the device first, then its line given back its very
 * value, then what was on its way. The drivers still look at everything as
 * before: the interrupts end thread 0's rest early (devices_rest) and time
 * the images (present_wait). Nothing is ever sent to a device here. */
#define DEVICES 7u
#define DEVICE_NO_LINE 0xffu
#define DEVICE_ABSENT 0xffu                      /* Nothing on the bus reads as all ones. */
#define DEVICE_DISC_PER 16u
#define DEVICE_DISC_SLACK 20u
#define DEVICE_SCREEN_LEAST 3u
#define DEVICE_SCREEN_MOST 12u
#define DEVICE_CHECKING 2u
/* V1.9.1, read only: the second word (command and state) of the PCI
 * blocks the kernel already reads (kernel/hardware.c): bit 10 "interrupt
 * disabled", bit 19 "interrupt raised". */
#define DEVICE_PCI_OHCI0 0xd0120004u
#define DEVICE_PCI_OHCI1 0xd0128004u
#define DEVICE_PCI_GPU 0xd0010004u
enum { DEVICE_DISC, DEVICE_OHCI0, DEVICE_EHCI0, DEVICE_OHCI1, DEVICE_EHCI1, DEVICE_ENET, DEVICE_SCREEN };
enum { DEVICE_LEFT_ASKED = 1, DEVICE_LEFT_STORM, DEVICE_LEFT_IDLE, DEVICE_LEFT_SERVICE, DEVICE_LEFT_TRIAL,
       DEVICE_LEFT_SILENT };
static const struct device_kind {
    const char *name;
    u32 line, number, usual, per_second;
} device_kinds[DEVICES] = {
    {"LECTEUR", 1u, XO_IRQ_DVD, 0x00800489u, 2000u},
    {"USB 0 LENT", 4u, XO_IRQ_OHCI0, 0x0080048bu, 4000u},
    {"USB 0 RAPIDE", 5u, XO_IRQ_EHCI0, 0x0080048cu, 4000u},
    {"USB 1 LENT", 6u, XO_IRQ_OHCI1, 0x0080048du, 4000u},
    {"USB 1 RAPIDE", 7u, XO_IRQ_EHCI1, 0x0080048eu, 4000u},
    {"RESEAU CABLE", 10u, XO_IRQ_ENET, 0x00800493u, 4000u},
    {"ECRAN", DEVICE_NO_LINE, XO_IRQ_GRAPHICS, 0, 200u},
};
static struct {
    u32 wanted, pending, joined, second, blanks, blank_misses, rests, rest_moved, screen_before;
    struct {
        u32 on, refused, line_before, line_back, seen, in_second, left, total, packets_at, ever;
    } one[DEVICES];
} devices = {.wanted = 1u};     /* Loaded data: on unless REGLAGES.SAV says otherwise. */

/* For the image's wait and the settings, written before the table. */
static u32 screen_served(void) { return devices.one[DEVICE_SCREEN].on == 1u; }
static u32 devices_wanted_get(void) { return devices.wanted; }

static void devices_wanted_set(u32 on) {
    devices.wanted = on != 0;
    xo_menu_set_devices(devices.wanted, devices.joined);
}

static const char *device_why(u32 why) {
    return why == DEVICE_LEFT_ASKED ? "A LA DEMANDE" : why == DEVICE_LEFT_STORM ? "TROP DE DEMANDES"
         : why == DEVICE_LEFT_IDLE ? "DEMANDES SANS COMMANDE" : why == DEVICE_LEFT_SERVICE ? "LE SERVICE S'ARRETE"
         : why == DEVICE_LEFT_TRIAL ? "POUR UN ESSAI" : why == DEVICE_LEFT_SILENT ? "RIEN NE VIENT" : "";
}

static void device_log(u32 which, const char *what) {
    char line[XO_NETLOG_WIDTH];
    u32 n = put(line, 0, "APPAREILS : ");
    n = put(line, n, device_kinds[which].name);
    n = put(line, n, ", ");
    put(line, n, what);
    xo_netlog_line(line);
}

/* The device's own requests: cleared (what it asked for, taken), allowed or forbidden. */
static void device_clear(u32 which) {
    switch (which) {
    case DEVICE_DISC: (void)xo_dvd_status(); break;            /* Read: that is what clears a drive (M86). */
    case DEVICE_OHCI0: (void)xo_usb_irq_ack(0); break;
    case DEVICE_OHCI1: (void)xo_usb_irq_ack(1); break;
    case DEVICE_EHCI0:
    case DEVICE_EHCI1: (void)xo_ehci_irq_ack(); break;
    case DEVICE_ENET: (void)xo_enet_irq_ack(); break;
    default: xo_gpu_blank_ack(); break;
    }
}

static void device_allow(u32 which, u32 on) {
    switch (which) {
    case DEVICE_OHCI0: xo_usb_irq(0, on); break;
    case DEVICE_OHCI1: xo_usb_irq(1, on); break;
    case DEVICE_EHCI0:
    case DEVICE_EHCI1:          /* One switch for both: allowed while either is joined. */
        xo_ehci_irq(devices.one[DEVICE_EHCI0].on || devices.one[DEVICE_EHCI1].on);
        break;
    case DEVICE_ENET: xo_enet_irq(on); break;
    case DEVICE_SCREEN: xo_gpu_blank_irq(on); break;
    default: break;                             /* The drive: nothing is written to it. */
    }
}

static void device_join(u32 which) {
    const struct device_kind *kind = &device_kinds[which];
    char text[XO_NETLOG_WIDTH];
    if (devices.one[which].on || devices.one[which].refused) return;
    devices.one[which].refused = 1;             /* Tried once a run of the service. */
    if (kind->line != DEVICE_NO_LINE) {
        u32 at = BRIDGE_LINES + 4u * kind->line;
        devices.one[which].line_before = xo_mmio_read32le(at);
        if ((devices.one[which].line_before & ~BRIDGE_WAITING) != kind->usual) {   /* Not as XeLL leaves it. */
            u32 n = put(text, 0, "RIEN FAIT (LIGNE ");
            n = put_hex(text, n, devices.one[which].line_before, 8);
            put(text, n, ")");
            device_log(which, text);
            return;
        }
    } else if (!display) {
        device_log(which, "RIEN FAIT (PAS D'ECRAN)");
        return;
    }
    if (which == DEVICE_DISC && xo_dvd_status() == DEVICE_ABSENT) {
        device_log(which, "RIEN FAIT (PAS DE LECTEUR)");
        return;
    }
    if ((which == DEVICE_OHCI0 && !xo_usb_running(0)) || (which == DEVICE_OHCI1 && !xo_usb_running(1))
        || (which == DEVICE_ENET && !xo_enet_started())) {
        device_log(which, "RIEN FAIT (PAS EN MARCHE)");
        return;
    }
    devices.one[which].refused = 0;
    if (which == DEVICE_SCREEN) devices.screen_before = xo_gpu_blank_status();     /* V1.9.1: as left. */
    device_clear(which);                        /* What it left raised, taken first (M86). */
    devices.one[which].seen = devices.one[which].in_second = devices.one[which].total = devices.one[which].left = 0;
    devices.one[which].packets_at = xo_dvd_packets();
    xo_irq_device_serve(0, kind->number, 1);    /* Counted before anything can come. */
    devices.one[which].on = which == DEVICE_SCREEN ? DEVICE_CHECKING : 1u;
    devices.one[which].ever = 1;
    if (kind->line != DEVICE_NO_LINE)
        xo_mmio_write32le(BRIDGE_LINES + 4u * kind->line, BRIDGE_TO_THREAD_0 | (kind->number / 4u));
    device_allow(which, 1);
    devices.joined++;
    if (which == DEVICE_OHCI0 || which == DEVICE_OHCI1) {    /* V1.9.1: its PCI command and state, read only. */
        u32 n = put(text, 0, "RELIE, PCI ");
        put_hex(text, n, xo_mmio_read32le(which == DEVICE_OHCI0 ? DEVICE_PCI_OHCI0 : DEVICE_PCI_OHCI1), 8);
        device_log(which, text);
    } else if (which != DEVICE_SCREEN) {
        device_log(which, "RELIE");
    }
}

static void device_leave(u32 which, u32 why) {
    const struct device_kind *kind = &device_kinds[which];
    char text[XO_NETLOG_WIDTH];
    if (!devices.one[which].on) return;
    devices.one[which].on = 0;
    devices.joined--;
    devices.one[which].left = why;
    if (why != DEVICE_LEFT_TRIAL && why != DEVICE_LEFT_SERVICE) devices.one[which].refused = 1;
    device_allow(which, 0);                     /* Forbidden in the device first, */
    if (kind->line != DEVICE_NO_LINE) {         /* then the line given back what it held, */
        u32 at = BRIDGE_LINES + 4u * kind->line;
        xo_mmio_write32le(at, devices.one[which].line_before);
        devices.one[which].line_back = xo_mmio_read32le(at) == devices.one[which].line_before;
    } else {
        devices.one[which].line_back = 1;
    }
    for (u32 begin = timebase_low(); timebase_low() - begin < XO_TIMEBASE_HZ / 100u;) {}   /* then what was on its way. */
    device_clear(which);
    devices.one[which].total = xo_irq_device_count(0, kind->number);
    xo_irq_device_serve(0, kind->number, 0);
    u32 n = put(text, 0, "RENDU (");
    n = put(text, n, device_why(why));
    n = put(text, n, "), ");
    n = put_dec(text, n, devices.one[which].total);
    put(text, n, devices.one[which].line_back ? " INTERRUPTIONS" : " INTERRUPTIONS, LIGNE PAS COMME AVANT");
    device_log(which, text);
}

static void devices_leave_all(u32 why) {
    for (u32 i = 0; i < DEVICES; ++i) device_leave(i, why);
    devices.pending = 0;
}

static void devices_counts_log(void) {
    char line[XO_NETLOG_WIDTH];
    if (!devices.joined) return;
    u32 n = put(line, 0, "APPAREILS : INTERRUPTIONS");
    for (u32 i = 0; i < DEVICES; ++i) {
        if (!devices.one[i].on) continue;
        n = put(line, n, i == DEVICE_DISC ? " LECT " : i == DEVICE_SCREEN ? " ECRAN " : i == DEVICE_ENET ? " RES "
                       : i == DEVICE_OHCI0 ? " U0 " : i == DEVICE_EHCI0 ? " U0R " : i == DEVICE_OHCI1 ? " U1 " : " U1R ");
        n = put_dec(line, n, xo_irq_device_count(0, device_kinds[i].number));
    }
    xo_netlog_line(line);
    n = put(line, 0, "APPAREILS : REPOS ");
    n = put_dec(line, n, devices.rests);
    n = put(line, n, ", ECOURTES ");
    n = put_dec(line, n, devices.rest_moved);
    n = put(line, n, ", RETOURS D'IMAGE ");
    n = put_dec(line, n, devices.blanks);
    n = put(line, n, ", MANQUES ");
    put_dec(line, n, devices.blank_misses);
    xo_netlog_line(line);
}

/* Once a turn, from smcserve_turn, before the level is let down again:
 * whether any device asked. */
static u32 devices_turn(void) {
    u32 moved = 0;
    if (!devices.joined) return 0;
    if (loop.uptime_ms - devices.second >= 1000u) {
        devices.second = loop.uptime_ms;
        for (u32 i = 0; i < DEVICES; ++i) devices.one[i].in_second = 0;
    }
    for (u32 i = 0; i < DEVICES; ++i) {
        if (!devices.one[i].on) continue;
        u32 count = xo_irq_device_count(0, device_kinds[i].number);
        if (count == devices.one[i].seen) continue;
        moved = 1;
        device_clear(i);                        /* Cleared before it is let in again. */
        devices.one[i].in_second += count - devices.one[i].seen;
        devices.one[i].seen = count;
        if (devices.one[i].in_second > device_kinds[i].per_second) {
            device_leave(i, DEVICE_LEFT_STORM);
        } else if (i == DEVICE_DISC
                   && count > DEVICE_DISC_PER * (xo_dvd_packets() - devices.one[i].packets_at) + DEVICE_DISC_SLACK) {
            device_leave(i, DEVICE_LEFT_IDLE);  /* Requests with no packet: let go at once (as M86's disk). */
        }
    }
    return moved;
}

/* Every interrupt thread 0 counts: what ends its rest. */
static u32 irq_events(void) {
    u32 sum = xo_irq_smcs(0) + xo_irq_hdds(0) + xo_irq_ticks(0);
    for (u32 i = 0; i < DEVICES; ++i)
        if (devices.one[i].on) sum += xo_irq_device_count(0, device_kinds[i].number);
    return sum;
}

static u32 screen_blanks(void) { return xo_irq_device_count(0, XO_IRQ_GRAPHICS); }

/* The main loop's rest when devices are served: until one of them, the
 * system controller, the disk or the timer asks, a millisecond at most (the
 * pad's pace). */
static void devices_rest(void) {
    devices.rests++;
    if (xo_smp_rest_main_until(irq_events, irq_events(), timebase_low, XO_TIMEBASE_HZ / 1000u)) devices.rest_moved++;
}

/* The screen's next blank, when its interrupt is served (V1.9.0): in the
 * blank already, at once, as before; otherwise what came is cleared and let
 * in again, then thread 0 rests until the next one is counted. */
static u32 screen_blank_wait(void) {
    if (xo_gpu_in_blank()) return 1;
    u32 seen = screen_blanks();
    smcserve_turn();
    u32 found = xo_smp_rest_main_until(screen_blanks, seen, timebase_low, XO_TIMEBASE_HZ / 25u);
    if (found) devices.blanks++;
    else devices.blank_misses++;
    return found || xo_gpu_in_blank();
}

static void smcserve_start(void) {
    if (smcserve.on) return;
    smcserve.refused = 0;
    if (!irq_active || xo_irq_stopped(0) || sleep_level == 2u) {
        smcserve.refused = 1;
        xo_netlog_line("ALIMENTATION : EN CONTINU, RIEN FAIT (MINUTERIE ARRETEE OU FIL 0 EN SOMMEIL)");
        return;
    }
    xo_netlog_line("ALIMENTATION : EN CONTINU, MARCHE (NIVEAU 0, HORLOGE ARRETEE)");
    for (u32 i = 0; i < 300u; ++i) {            /* The journal leaves before the controller is touched. */
        step();
        xo_delay_ms(1);
    }
    smcserve.ever = 1;
    smcserve.why = smcserve.ended_after = smcserve.requests = smcserve.acks = smcserve.messages = smcserve.doubles
        = smcserve.clocks = smcserve.odd_seen = smcserve.odd = smcserve.seen_requests = smcserve.seen_clocks
        = smcserve.seen_none = smcserve.in_second = 0;
    xo_mmio_write32be(SMC_CLOCK, 0);            /* The clock stopped first (M75). */
    for (u32 begin = timebase_low(); timebase_low() - begin < XO_TIMEBASE_HZ / 100u;) {}
    xo_irq_clock_arm(0, 1);
    xo_irq_smc_serve(0, 1);
    smcserve.since = smcserve.second = smcserve.logged = loop.uptime_ms;
    smcserve.on = 1;
    xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_ALL_IN);
    for (u32 i = 0; i < DEVICES; ++i) devices.one[i].refused = 0;
    devices.pending = devices.wanted;           /* V1.9.0: joined from the main loop. */
}

static void smcserve_stop(u32 why) {
    char line[XO_NETLOG_WIDTH];
    if (!smcserve.on) return;
    smcserve.on = 0;
    /* Held again first, then what was on its way, and as XeLL left it. */
    xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_NONE);
    for (u32 begin = timebase_low(); timebase_low() - begin < XO_TIMEBASE_HZ / 100u;) {}
    smcserve_hdd_stop();                        /* The disk's line given back too (M84). */
    devices_leave_all(DEVICE_LEFT_SERVICE);     /* And the devices' (V1.9.0). */
    xo_mmio_write32be(SMC_CLOCK, SMC_CLOCK_XELL);
    smcserve.clocks = xo_irq_clocks(0);
    smcserve.odd_seen = xo_irq_signal_odd(0, &smcserve.odd, 0);
    xo_irq_smc_serve(0, 0);
    xo_irq_clock_arm(0, 0);
    smcserve.why = why;
    smcserve.ended_after = (loop.uptime_ms - smcserve.since) / 1000u;
    u32 n = put(line, 0, "ALIMENTATION : EN CONTINU, ARRET (");
    n = put(line, n, smcserve_why());
    if (smcserve.odd_seen) {                    /* V1.41.2: its number here too (its own line was lost once). */
        n = put(line, n, " ");
        n = put_hex(line, n, smcserve.odd, 8);
    }
    n = put(line, n, ") APRES ");
    n = put_dec(line, n, smcserve.ended_after);
    n = put(line, n, " S, HORLOGE ");
    put_dec(line, n, smcserve.clocks);
    xo_netlog_line(line);
    smcserve_counts_log();
    if (smcserve.odd_seen) {
        n = put(line, 0, "ALIMENTATION : CONTINU, NUMERO INATTENDU ");
        put_hex(line, n, smcserve.odd, 8);
        xo_netlog_line(line);
    }
}

/* Once a turn of thread 0, from step(). */
static void smcserve_turn(void) {
    if (!smcserve.on) return;
    if (xo_irq_stopped(0)) {                    /* Another number came: thread 0 is masked, as before. */
        smcserve_stop(SMCSERVE_MASKED);
        return;
    }
    if (loop.uptime_ms - smcserve.logged >= 60000u) {
        smcserve.logged = loop.uptime_ms;
        smcserve_counts_log();
        if (smcserve.hdd_on) smcserve_hdd_log(smcserve.hdd_at_boot ? "RELIE AU DEMARRAGE" : "RELIE");
        devices_counts_log();
    }
    u32 asked = devices_turn();                 /* V1.9.0: the devices cleared first. */
    u32 requests = xo_irq_smcs(0), clocks = xo_irq_clocks(0), none = xo_irq_signal_none(0), hdds = xo_irq_hdds(0);
    if (requests == smcserve.seen_requests && clocks == smcserve.seen_clocks && none == smcserve.seen_none
        && hdds == smcserve.hdd_seen && !asked) return;
    if (smcserve.hdd_on) smcserve.hdd_requests = hdds;
    if (smcserve.hdd_on && hdds > xo_hdd_commands() - smcserve.hdd_commands_at + SMCSERVE_HDD_SLACK) {
        smcserve.hdd_idle = 1;                  /* Requests with no command: let go at once (M86). */
        xo_netlog_line("DISQUE DUR : EN CONTINU, TROP D'INTERRUPTIONS SANS COMMANDE");
        smcserve_hdd_stop();
    }
    smcserve.requests = requests;
    smcserve.clocks = clocks;
    if (clocks > SMC_TRIAL_CLOCKS) {            /* The clock keeps coming: back to the turn's reading. */
        smcserve_stop(SMCSERVE_CLOCK);
        return;
    }
    if (loop.uptime_ms - smcserve.second >= 1000u) {
        smcserve.second = loop.uptime_ms;
        smcserve.in_second = 0;
    }
    smcserve.in_second += (requests - smcserve.seen_requests) + (none - smcserve.seen_none);
    if (smcserve.in_second > SMCSERVE_PER_SECOND) {
        smcserve_stop(SMCSERVE_STORM);
        return;
    }
    if (requests != smcserve.seen_requests) {
        u32 state = xo_mmio_read32le(SMC_IRQ_STATE) & SMC_IRQ_MESSAGE;
        xo_mmio_write32le(SMC_IRQ_ACK, state);       /* Acknowledged, as Linux does, */
        (void)xo_mmio_read32le(SMC_IRQ_STATE);       /* and read once more before it is let in again. */
        if (state) ++smcserve.acks;
        else ++smcserve.doubles;
        smcserve.messages += xo_smc_poll();
    }
    smcserve.seen_requests = requests;
    smcserve.seen_clocks = clocks;
    smcserve.seen_none = none;
    smcserve.hdd_seen = hdds;
    xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_ALL_IN);       /* And let in again. */
}

/* Once per power-on, from the main menu, after the translation's turn
 * (M79): as the switch would, never with a program open. Since M85 the
 * hard disk is joined too, right after, as LB would (refused if the
 * service did not start, left alone if its line is not as XeLL leaves
 * it). Stopped later, by itself or for a trial, they stay off until Y,
 * then LB. */
static u32 smcserve_boot_done;

static void smcserve_boot(void) {
    smcserve_boot_done = 1;
    if (programs_open()) {
        xo_netlog_line("ALIMENTATION : EN CONTINU, PAS AU DEMARRAGE (UN PROGRAMME EST OUVERT)");
        return;
    }
    xo_netlog_line("ALIMENTATION : EN CONTINU, MISE EN MARCHE AU DEMARRAGE");
    smcserve_start();
    smcserve_hdd_start(1);                      /* The hard disk with it (M85). */
}

/* From the main loop: the devices joined, once a run of the service; the
 * screen checked for a tenth of a second. */
static void devices_join(void) {
    char text[XO_NETLOG_WIDTH];
    devices.pending = 0;
    if (!devices.wanted || !smcserve.on) return;
    for (u32 i = 0; i < DEVICES; ++i) device_join(i);
    if (devices.one[DEVICE_SCREEN].on != DEVICE_CHECKING) return;
    /* V1.9.1: what the chip says meanwhile, read each millisecond (0x6534,
     * as libxenon reads it): a blank occurred, its interrupt raised, in the
     * blank; and its PCI block's command and state once. Nothing written. */
    u32 samples = 0, occurred = 0, raised = 0, inside = 0;
    for (u32 begin = timebase_low(); timebase_low() - begin < XO_TIMEBASE_HZ / 10u && smcserve.on;) {
        u32 state = xo_gpu_blank_status();
        ++samples;
        occurred += state & 1u;
        raised += state >> 16 & 1u;
        inside += state >> 12 & 1u;
        smcserve_turn();                        /* Cleared and let in again, as each turn does. */
        xo_delay_ms(1);
    }
    u32 count = xo_irq_device_count(0, XO_IRQ_GRAPHICS);
    u32 n = put(text, 0, "VERIFIE, ");
    n = put_dec(text, n, count);
    put(text, n, " RETOURS D'IMAGE EN 0,1 S");
    device_log(DEVICE_SCREEN, text);
    n = put(text, 0, "AVANT ");
    n = put_hex(text, n, devices.screen_before, 8);
    n = put(text, n, ", BIT0 ");
    n = put_dec(text, n, occurred);
    n = put(text, n, " BIT16 ");
    n = put_dec(text, n, raised);
    n = put(text, n, " RETOUR ");
    n = put_dec(text, n, inside);
    n = put(text, n, " SUR ");
    n = put_dec(text, n, samples);
    n = put(text, n, ", PCI ");
    put_hex(text, n, xo_mmio_read32le(DEVICE_PCI_GPU), 8);
    device_log(DEVICE_SCREEN, text);
    if (!devices.one[DEVICE_SCREEN].on) return;  /* Let go meanwhile (too many, or the service stopped). */
    if (count < DEVICE_SCREEN_LEAST || count > DEVICE_SCREEN_MOST) {
        device_leave(DEVICE_SCREEN, count < DEVICE_SCREEN_LEAST ? DEVICE_LEFT_SILENT : DEVICE_LEFT_STORM);
        return;
    }
    devices.one[DEVICE_SCREEN].on = 1;
    device_log(DEVICE_SCREEN, "RELIE");
}

/* Réglages › Avancé: on or off, kept on the key; never from a press sent by the PC. */
static void devices_setting(void) {
    if (loop.remote_until) {
        xo_netlog_line("APPAREILS : REGLAGE REFUSE (APPUI VENU DU PC)");
        xo_menu_set_devices(devices.wanted, devices.joined);
        return;
    }
    devices.wanted = xo_menu_devices_wanted();
    if (!devices.wanted) devices_leave_all(DEVICE_LEFT_ASKED);
    for (u32 i = 0; i < DEVICES && devices.wanted; ++i) devices.one[i].refused = 0;
    devices.pending = devices.wanted;
    xo_netlog_line(devices.wanted ? "APPAREILS : PAR INTERRUPTION, OUI" : "APPAREILS : PAR INTERRUPTION, NON");
    xo_menu_set_devices(devices.wanted, devices.joined);
    settings_save();
}

/* The switch's two lines of the controller's page. */
static void smcserve_lines(void) {
    u32 wrong = !smcserve.on
             && (smcserve.why == SMCSERVE_MASKED || smcserve.why == SMCSERVE_CLOCK || smcserve.why == SMCSERVE_STORM);
    xo_console_color(wrong ? XO_AMBER : smcserve.on ? XO_GREEN : XO_WHITE);
    xo_console_puts("EN CONTINU (Y) : ");
    if (smcserve.on) {
        xo_console_puts("MARCHE DEPUIS ");
        xo_console_dec((loop.uptime_ms - smcserve.since) / 1000u);
        xo_console_puts(" S");
    } else if (smcserve.refused) {
        xo_console_puts("RIEN FAIT (MINUTERIE ARRETEE OU SOMMEIL)");
    } else if (!smcserve.ever) {
        xo_console_puts("ARRET");
    } else {
        xo_console_puts("ARRET (");
        xo_console_puts(smcserve_why());
        if (smcserve.why == SMCSERVE_MASKED && smcserve.odd_seen) {
            xo_console_putc(' ');
            console_hex(smcserve.odd, 8);
        }
        xo_console_puts(") APRES ");
        xo_console_dec(smcserve.ended_after);
        xo_console_puts(" S");
    }
    xo_console_putc('\n');
    if (smcserve.ever) {
        xo_console_color(wrong ? XO_AMBER : XO_GREY);
        xo_console_puts("  DEMANDES ");
        xo_console_dec(smcserve.requests);
        xo_console_puts("  ACQUITTEES ");
        xo_console_dec(smcserve.acks);
        xo_console_puts("  MESSAGES ");
        xo_console_dec(smcserve.messages);
        xo_console_puts("  DOUBLES ");
        xo_console_dec(smcserve.doubles);
        xo_console_putc('\n');
    }
    xo_console_color(smcserve.hdd_on ? XO_GREEN
                     : smcserve.hdd_unusual || (smcserve.hdd_ever && (!smcserve.hdd_back || smcserve.hdd_idle)) ? XO_AMBER
                     : XO_WHITE);
    xo_console_puts("DISQUE DUR (LB) : ");
    if (smcserve.hdd_on) {
        xo_console_puts(smcserve.hdd_at_boot ? "RELIE AU DEMARRAGE, " : "RELIE, ");
        xo_console_dec(smcserve.hdd_requests);
        xo_console_puts(" INTERRUPTIONS\n");
    } else if (smcserve.hdd_refused) {
        xo_console_puts("RIEN FAIT (LE SERVICE Y D'ABORD)\n");
    } else if (smcserve.hdd_unusual) {
        xo_console_puts("RIEN FAIT (LIGNE ");
        console_hex(smcserve.hdd_line_before, 8);
        xo_console_puts(")\n");
    } else if (smcserve.hdd_absent) {
        xo_console_puts("RIEN FAIT (PAS DE DISQUE)\n");
    } else if (smcserve.hdd_ever && smcserve.hdd_idle && smcserve.hdd_back) {
        xo_console_puts("PAS RELIE (TROP SANS COMMANDE)\n");
    } else if (smcserve.hdd_ever) {
        xo_console_puts("PAS RELIE (");
        xo_console_dec(smcserve.hdd_requests);
        xo_console_puts(smcserve.hdd_back ? " LA DERNIERE FOIS)\n" : " LA DERNIERE FOIS, PAS RENDU)\n");
    } else {
        xo_console_puts("PAS RELIE\n");
    }
    xo_console_color(XO_WHITE);
}

/* ---- the front's lights (M129, V1.4.0) ----
 * The user's request (2026-12-05, "un réglage des led avant", then "la
 * Xbox slim a quatre led plus une centrale"): Réglages › Avancé › Voyants
 * (essai), A on a row. libxenon's two messages (kernel/smc.c): 0x99 for the
 * four lights, 0x8C for the one in the middle. Which bit lights which
 * light, and in which colour, is not written in libxenon: the high four
 * bits green and the low four red is what Linux's logo (0x63) suggests,
 * not checked; the trial says. Never from a press sent by the PC, never at
 * power-on, nothing kept: XeLL gives the console its own lights back at
 * every power-on (99 00 00, 8C 01 00), and "comme la console" sends the
 * same. */
/* V1.5.1, what the console showed (2026-12-05): the four lights of the
 * Slim are green only (red lit nothing, orange showed green); F0 lit
 * nothing, FF all four, 10, 20, 40, 80 one each. */
static const struct { u8 middle, override, value; const char *text, *note; } led_choice[XO_MENU_LED_CHOICES] = {
    {0, 0, 0x00, "QUATRE LUMIERES COMME LA CONSOLE", "Voyants : comme la console"},
    {0, 1, 0xff, "QUATRE LUMIERES ALLUMEES", "Voyants : allum\xe9s"},
    {0, 1, 0x00, "QUATRE LUMIERES ETEINTES", "Voyants : \xe9teints"},
    {0, 1, 0x10, "SEULEMENT LA LUMIERE 1", "Voyants : la lumi\xe8re 1"},
    {0, 1, 0x20, "SEULEMENT LA LUMIERE 2", "Voyants : la lumi\xe8re 2"},
    {0, 1, 0x40, "SEULEMENT LA LUMIERE 3", "Voyants : la lumi\xe8re 3"},
    {0, 1, 0x80, "SEULEMENT LA LUMIERE 4", "Voyants : la lumi\xe8re 4"},
    {0, 1, 0x10, "QUATRE LUMIERES UNE PAR UNE", "Voyants : une par une, puis comme la console"},
    {0, 1, 0x63, "QUATRE LUMIERES, LE MOTIF DE LINUX", "Voyants : le motif de Linux"},
    {1, 1, 1, "LUMIERE CENTRALE ALLUMEE", "Lumi\xe8re centrale : allum\351e"},
    {1, 1, 0, "LUMIERE CENTRALE ETEINTE", "Lumi\xe8re centrale : \xe9teinte"},
};
#define LED_ONE_BY_ONE 7u

static void leds_log(u32 choice, u32 message, u32 value, u32 code) {
    char line[XO_NETLOG_WIDTH];
    u32 n = put(line, 0, "VOYANTS : ");
    n = put(line, n, led_choice[choice].text);
    n = put(line, n, " (");
    n = put_hex(line, n, message, 2);
    n = put(line, n, " ");
    n = put_hex(line, n, value, 4);
    put(line, n, code ? ") : PAS ENVOYE, CONTROLEUR PAS PRET" : ") : ENVOYE");
    xo_netlog_line(line);
}

/* One light held for a second while the kernel lives. */
static void leds_hold(void) {
    for (u32 begin = timebase_low(); timebase_low() - begin < XO_TIMEBASE_HZ;) step();
}

static void leds_set(u32 choice) {
    if (choice >= XO_MENU_LED_CHOICES) return;
    if (loop.remote_until) {                    /* A press sent by the PC never lights anything. */
        xo_netlog_line("VOYANTS : REFUSE (APPUI VENU DU PC)");
        xo_shell_note("Voyants : refus\xe9 (appui venu du PC)", XO_ICON_SPARKLES, loop.uptime_ms);
        return;
    }
    u32 code;
    if (led_choice[choice].middle) {
        code = xo_smc_set_power_led(led_choice[choice].override, led_choice[choice].value);
        leds_log(choice, 0x8c, (led_choice[choice].override ? 1u : 0u) | (led_choice[choice].value ? 0u : 2u), code);
    } else if (choice == LED_ONE_BY_ONE) {
        loop.working++;                         /* The pad's buttons wait. */
        code = 0;
        for (u32 k = 0; k < 4u && !code; ++k) {      /* Each of the four bits of green, a second each. */
            code = xo_smc_set_led(1, (u32)led_choice[choice].value << k);
            leds_log(choice, 0x99, 0x100u | ((u32)led_choice[choice].value << k), code);
            if (!code) leds_hold();
        }
        if (!code) code = xo_smc_set_led(0, 0);  /* Then the console's own, as XeLL leaves them. */
        leds_log(0, 0x99, 0, code);
        loop.working--;
    } else {
        code = xo_smc_set_led(led_choice[choice].override, led_choice[choice].value);
        leds_log(choice, 0x99, ((u32)led_choice[choice].override << 8) | led_choice[choice].value, code);
    }
    xo_shell_note(code ? "Voyants : le contr\xf4leur n'a pas r\xe9pondu" : led_choice[choice].note, XO_ICON_SPARKLES,
                  loop.uptime_ms);
}

/* ---- the keys and the NAND onto the USB key (M130, V1.5.0) ----
 * The user's decision (2026-12-05): "Si il faut sauvegarder les key et nand
 * sur la clé usb je l'autorise et ajoute un écran d'avertissement et mets
 * un garde-fou pour [éviter] la lecture via le réseau", then "Oui".
 * Réglages › Avancé › Sauvegarde, its warning, then A (kernel/backup.c,
 * docs/SAUVEGARDE.md). The network's guard: refused for a press sent by
 * the PC, while the PC's commands or the Internet are open, or with a
 * program open; nothing secret is ever written to the journal or the
 * screen (codes and counts only), the page is never read from the PC
 * (xo_menu_private), and the work area comes from the distributor and is
 * wiped before it goes back. */
static struct xo_backup_report backup;
static const char *backup_refused;
static u32 backup_ran, backup_previous, backup_stepped;
static void wifi_retry_now(void);
static void wifi_retry_in_program(void);       /* V1.46.0. */

static const char *backup_word(u32 code, u32 keys) {
    return code == XO_BACKUP_OK ? (keys ? "ECRITES ET RELUES" : "ECRITE ET RELUE")
         : code == XO_BACKUP_ABSENT ? "FICHIER ABSENT"
         : code == XO_BACKUP_WRONG_SIZE ? "FICHIER DE MAUVAISE TAILLE"
         : code == XO_BACKUP_READ_ONLY ? "FICHIER EN LECTURE SEULE"
         : code == XO_BACKUP_FOREIGN ? "FICHIER QUI N'EST PAS VIDE"
         : code == XO_BACKUP_IO_ERROR ? "ERREUR DE LA CLE USB"
         : code == XO_BACKUP_VERIFY_FAILED ? "RELUE DIFFERENTE"
         : code == XO_BACKUP_NAND_MMC ? "NAND EMMC : PAS PRISE"
         : code == XO_BACKUP_NAND_SIZE ? "NAND D'UNE AUTRE TAILLE : PAS PRISE"
         : code == XO_BACKUP_NAND_INTERRUPTS ? "CONTROLEUR EN INTERRUPTIONS : PAS TOUCHE"
         : code == XO_BACKUP_NAND_TIMEOUT ? "LE CONTROLEUR NE REPOND PAS"
         : code == XO_BACKUP_STOPPED ? "ARRETEE (B)" : "PAS FAITE";
}

static void backup_page(u32 copying) {
    char text[XO_NETLOG_WIDTH], word[XO_NETLOG_WIDTH];
    u32 n;
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts("SAUVEGARDE DES CLES ET DE LA NAND\n\n");
    xo_console_color(XO_WHITE);
    xo_view_begin(XO_VIEW_INFO, XO_ICON_LOCK, "Sauvegarde des cl\xe9s et de la NAND");
    xo_view_place("Ces fichiers sont secrets : garde-les sur le PC, ne les publie jamais.");
    if (backup_refused) {
        xo_console_puts("REFUSEE : ");
        xo_console_puts(backup_refused);
        xo_console_putc('\n');
        xo_french_line(backup_refused, word, sizeof(word), 1);
        xo_view_row(XO_ICON_ALERT, "Refus\xe9" "e", word, 0);
    } else {
        xo_console_puts("CLES (CLES.SAV) : ");
        xo_console_puts(backup_word(backup.keys, 1));
        xo_console_puts(backup.keys == XO_BACKUP_OK && !backup.vault ? ", SANS LA CLE DU LECTEUR\n" : "\n");
        xo_french_line(backup_word(backup.keys, 1), word, sizeof(word), 1);
        n = put(text, 0, word);
        if (backup.keys == XO_BACKUP_OK && !backup.vault) put(text, n, ", sans la cl\xe9 du lecteur");
        xo_view_row(XO_ICON_LOCK, "Cl\xe9s (CLES.SAV)", text, 0);
        xo_console_puts("NAND (NAND.SAV) : ");
        if (copying) {
            n = put_dec(text, 0, backup.pages * 100u / XO_BACKUP_NAND_PAGES);
            put(text, n, " %");
            xo_console_puts(text);
            xo_console_putc('\n');
        } else {
            xo_console_puts(backup_word(backup.nand, 0));
            xo_console_putc('\n');
            xo_french_line(backup_word(backup.nand, 0), text, sizeof(text), 1);
        }
        xo_view_row(XO_ICON_HARDDISK, "NAND (NAND.SAV)", text, 0);
        if (backup.page_errors) {
            n = put_dec(text, 0, backup.page_errors);
            put(text, n, " PAGES MARQUEES PAR LE CONTROLEUR (COPIEES TELLES QUELLES)\n");
            xo_console_puts(text);
        }
    }
    xo_console_color(XO_GREY);
    xo_console_puts(copying ? "B : ARRETER LA COPIE DE LA NAND\n" : "B : RETOUR\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
    xo_view_key(XO_BUTTON_B, copying ? "Arr\xeater" : "Retour");
}

/* After each block of the NAND: the kernel's turn four times a second (the
 * Wi-Fi, the pad, the page; V1.5.3: until V1.5.2 once every 16 blocks, and
 * the Wi-Fi was lost on the console), and B. */
static u32 backup_progress(u32 done, u32 total) {
    if (timebase_low() - backup_stepped >= XO_TIMEBASE_HZ / 4u || done == total) {
        backup_stepped = timebase_low();
        backup_page(1);
        publish();
        step();
    }
    u32 now = pad_buttons(), pressed = now & ~backup_previous;
    backup_previous = now;
    return (pressed & XO_PAD_B) != 0;
}

static void backup_run(void) {
    char line[XO_NETLOG_WIDTH];
    u32 problem = 0;
    backup_ran = 1;
    backup.keys = backup.nand = XO_BACKUP_NOT_DONE;
    backup.vault = backup.config = backup.pages = backup.page_errors = 0;
    backup.original = backup.quiet = backup.quieted = backup.restored = 0;
    backup_refused = loop.remote_until ? "UN APPUI VENU DU PC"
                   : loop.remote_open ? "LES COMMANDES DU PC SONT OUVERTES"
                   : inet.open ? "INTERNET EST OUVERT"
                   : programs_open() ? "UN PROGRAMME EST OUVERT" : 0;
    struct xo_fat *fs = backup_refused ? 0 : xo_disk_volume(&problem);
    if (!backup_refused && !fs) backup_refused = "PAS DE CLE USB";
    u8 *work = backup_refused || !xo_heap_is_open() ? 0 : (u8 *)xo_heap_take(XO_BACKUP_WORK_BYTES, XO_OWNER_KERNEL);
    if (!backup_refused && !work) backup_refused = "PAS DE MEMOIRE";
    if (backup_refused) {
        u32 n = put(line, 0, "SAUVEGARDE : REFUSEE (");
        n = put(line, n, backup_refused);
        put(line, n, ")");
        xo_netlog_line(line);
        backup_page(0);
        return;
    }
    xo_netlog_line("SAUVEGARDE : DEBUT (CODES ET NOMBRES SEULEMENT DANS LE JOURNAL)");
    u32 wifi_before = xo_wifi_online();
    loop.working++;                             /* The pad's buttons go to the copy only (B). */
    backup_previous = pad_buttons();
    backup_stepped = timebase_low();
    backup_page(1);
    publish();
    xo_screen_hide_registers = 1;               /* V1.5.1: a red screen meanwhile shows no register. */
    xo_backup_quiet(&backup);                   /* V1.5.2: its interrupt off as libxenon, given back after. */
    xo_backup_keys(fs, xo_disk_write, work, &backup);
    xo_backup_nand(fs, xo_disk_write_many, work, backup_progress, &backup);
    xo_backup_restore(&backup);
    xo_screen_hide_registers = 0;
    loop.working--;
    for (u32 i = 0; i < XO_BACKUP_WORK_BYTES; ++i) ((volatile u8 *)work)[i] = 0;
    xo_heap_give(work);
    u32 n = put(line, 0, "SAUVEGARDE : CLES ");
    n = put_dec(line, n, backup.keys);
    n = put(line, n, backup.vault ? " (CLE DU LECTEUR : OUI), NAND " : " (CLE DU LECTEUR : NON), NAND ");
    n = put_dec(line, n, backup.nand);
    n = put(line, n, ", ");
    n = put_dec(line, n, backup.pages);
    n = put(line, n, " PAGES, ");
    n = put_dec(line, n, backup.page_errors);
    n = put(line, n, " MARQUEES, CONFIGURATION ");
    put_hex(line, n, backup.config, 8);
    xo_netlog_line(line);
    n = put(line, 0, "SAUVEGARDE : CONTROLEUR TROUVE ");
    n = put_hex(line, n, backup.original, 8);
    n = put(line, n, ", PENDANT ");
    n = put_hex(line, n, backup.quiet, 8);
    put(line, n, backup.restored == 1u ? ", REMIS COMME AVANT" : backup.restored ? ", PAS REMIS COMME AVANT"
                 : ", RIEN ECRIT");
    xo_netlog_line(line);
    if (wifi_before && !xo_wifi_online()) {     /* V1.5.3: lost meanwhile: joined again at once. */
        xo_netlog_line("SAUVEGARDE : WIFI PERDU PENDANT LA COPIE, RECONNEXION");
        wifi_retry_now();
    }
    backup_page(0);
    xo_shell_note(backup.keys == XO_BACKUP_OK && backup.nand == XO_BACKUP_OK ? "Sauvegarde faite et relue"
                  : "Sauvegarde : voir la page", XO_ICON_LOCK, loop.uptime_ms);
}

/* From the Workshop's question (A), its one way in. */
static u32 disc_idle(void);

/* ---- memory protection, step by step (docs/PROTECTION.md) ----
 * Decided by the user on 2026-12-01. Keeping a program of the key out of
 * the kernel's memory needs the processor to translate addresses, which
 * the kernel does not do: it runs with every address being the memory's
 * own. Step 1 is a trial, started here by a button and never at power-on:
 * translation is switched on as libxenon switches it on, for the time of
 * one small routine on thread 0, then off again, and everything changed
 * in the processor is put back. The routine reads and writes memory and
 * returns a sum; run first without translation, it must return the same.
 * A fault during the trial ends on the report screen, as any fault. */
static struct {
    u32 ran;                                    /* 1: tried; 2: refused, nothing written. */
    u32 real, translated;                       /* The routine's sum without and with translation. */
    u32 code, data;                             /* Translations loaded: for instructions, for data. */
    u32 hid6[2], lpcr[2], msr;                  /* The processor before, high word first. */
    u32 hid6_after[2], lpcr_after[2], msr_after;
} vm;

static u32 vm_good(void) {
    return vm.ran == 1u && vm.real == vm.translated && vm.code && vm.data
        && vm.hid6[0] == vm.hid6_after[0] && vm.hid6[1] == vm.hid6_after[1]
        && vm.lpcr[0] == vm.lpcr_after[0] && vm.lpcr[1] == vm.lpcr_after[1] && vm.msr == vm.msr_after;
}

static void vm_trial(void) {
    char line[XO_NETLOG_WIDTH];
    struct xo_vm_walk walk;
    u32 n;
    vm.hid6[1] = xo_cpu_hid6(&vm.hid6[0]);
    vm.lpcr[1] = xo_cpu_lpcr(&vm.lpcr[0]);
    vm.msr = xo_cpu_msr(0);
    n = put(line, 0, "PROTECTION : ETAPE 1, HID6 ");
    n = put_hex(line, n, vm.hid6[0], 8);
    n = put(line, n, " ");
    n = put_hex(line, n, vm.hid6[1], 8);
    n = put(line, n, " LPCR ");
    n = put_hex(line, n, vm.lpcr[1], 8);
    n = put(line, n, " MSR ");
    put_hex(line, n, vm.msr, 8);
    xo_netlog_line(line);
    /* Tried only on a processor set as expected: HID6 as libxenon's own
     * startup writes it, but for the size of the large pages, which the
     * trial sets and puts back; translation and software reload off. */
    if ((vm.hid6[0] & 0xffff0fffu) != 0x00010038u || vm.hid6[1] || (vm.msr & 0x30u) || (vm.lpcr[1] & 0x400u)) {
        vm.ran = 2;
        xo_netlog_line("PROTECTION : ETAPE 1, RIEN ECRIT (PROCESSEUR INATTENDU)");
        return;
    }
    for (u32 i = 0; i < 300u; ++i) {            /* The journal leaves before the processor is touched. */
        step();
        xo_delay_ms(1);
    }
    /* Places all over the memory mapped, none of which changes by itself:
     * the kernel's own instructions, the program area, the hidden image,
     * the image shown when it lies in the 512 MiB, and a piece of the
     * distributor's memory to write in. */
    volatile u32 *scratch = (volatile u32 *)xo_heap_take(0x40000u, XO_OWNER_KERNEL);
    walk.places = 0;
    walk.read[walk.places++] = (const volatile u32 *)0x00100000u;
    walk.read[walk.places++] = (const volatile u32 *)xo_vm_table;
    walk.read[walk.places++] = (const volatile u32 *)XO_APP_BASE;
    walk.read[walk.places++] = (const volatile u32 *)XO_BACK_BASE;
    walk.read[walk.places++] = (const volatile u32 *)(XO_BACK_BASE + 0x00310000u);
    if (display && video.base >= 0x10000000u && video.base < 0x1fff0000u)
        walk.read[walk.places++] = (const volatile u32 *)video.base;
    walk.scratch = scratch;
    walk.scratch_words = scratch ? 0x10000u : 0;
    walk.stride_words = 0x1000u;                /* A word every 16 KiB: four pages of 64 KiB. */
    u32 timer = irq_active;
    if (timer) xo_cpu_irq_off();
    xo_vm_save[0][XO_VM_CODE_MISSES] = xo_vm_save[0][XO_VM_DATA_MISSES] = xo_vm_save[0][XO_VM_RECENT] = 0;
    xo_vm_save[0][XO_VM_LIMIT] = XO_VM_TRIAL_LIMIT;
    xo_vm_kernel_table(0);
    vm.real = xo_vm_walk(&walk);
    vector_install(0x300u, xo_vm_stub);
    vector_install(0x400u, xo_vm_stub);
    vm.translated = xo_vm_trial(xo_vm_walk, &walk);
    vector_install(0x300u, xo_vector_stub);
    vector_install(0x400u, xo_vector_stub);
    if (timer) xo_cpu_irq_on();
    vm.code = xo_vm_save[0][XO_VM_CODE_MISSES];
    vm.data = xo_vm_save[0][XO_VM_DATA_MISSES];
    vm.hid6_after[1] = xo_cpu_hid6(&vm.hid6_after[0]);
    vm.lpcr_after[1] = xo_cpu_lpcr(&vm.lpcr_after[0]);
    vm.msr_after = xo_cpu_msr(0);
    if (scratch) xo_heap_give((void *)scratch);
    vm.ran = 1;
    clock();
    n = put(line, 0, "PROTECTION : SOMMES ");
    n = put_hex(line, n, vm.real, 8);
    n = put(line, n, " ");
    n = put_hex(line, n, vm.translated, 8);
    n = put(line, n, " TRADUCTIONS CODE ");
    n = put_hex(line, n, vm.code, 8);
    n = put(line, n, " DONNEES ");
    put_hex(line, n, vm.data, 8);
    xo_netlog_line(line);
    n = put(line, 0, "PROTECTION : APRES, HID6 ");
    n = put_hex(line, n, vm.hid6_after[0], 8);
    n = put(line, n, " ");
    n = put_hex(line, n, vm.hid6_after[1], 8);
    n = put(line, n, " LPCR ");
    n = put_hex(line, n, vm.lpcr_after[1], 8);
    n = put(line, n, " MSR ");
    n = put_hex(line, n, vm.msr_after, 8);
    put(line, n, vm_good() ? " : REUSSI" : " : PAS CE QUI ETAIT ATTENDU");
    xo_netlog_line(line);
}

/* Step 2: translation on for thread 0, for good, or off again. Started by
 * a button, or once at power-on (vm_boot, since M70), and only once the
 * trial of step 1 went well since this start. From then on every address the kernel uses on
 * thread 0 is translated, and the devices are reached where libxenon's
 * table has them (arch/powerpc/mmio.S). The other threads go on without
 * translation: the table maps memory where it is, so both see the same.
 * The first thing done with translation on is to read the graphics chip
 * again and compare with what it said just before: if a device is not
 * where expected, translation is switched off at once. */
static struct {
    u32 tried, different;                       /* Asked for; the chip read back otherwise. */
    u32 since_ms;                               /* When it was switched on. */
} vm2;

static void vm_switch(void) {
    char line[XO_NETLOG_WIDTH];
    struct xo_gpu_screen before, after;
    u32 timer = irq_active;
    if (vm_running) {
        xo_netlog_line("PROTECTION : ETAPE 2, TRADUCTION ETEINTE");
        for (u32 i = 0; i < 300u; ++i) {
            step();
            xo_delay_ms(1);
        }
        if (timer) xo_cpu_irq_off();
        xo_vm_leave();
        vector_install(0x300u, xo_vector_stub);
        vector_install(0x400u, xo_vector_stub);
        vm_running = 0;
        if (timer) xo_cpu_irq_on();
        return;
    }
    vm2.tried = 1;
    vm2.different = 0;
    if (!vm_good() || sleep_level == 2u) {
        xo_netlog_line("PROTECTION : ETAPE 2, RIEN ECRIT (ESSAI DE L'ETAPE 1 A FAIRE, OU FIL 0 EN SOMMEIL)");
        return;
    }
    xo_netlog_line("PROTECTION : ETAPE 2, TRADUCTION ALLUMEE POUR LE FIL 0");
    for (u32 i = 0; i < 300u; ++i) {            /* The journal leaves before the processor is touched. */
        step();
        xo_delay_ms(1);
    }
    if (timer) xo_cpu_irq_off();
    xo_vm_kernel_table(0);
    xo_gpu_screen(&before);
    vector_install(0x300u, xo_vm_stub);
    vector_install(0x400u, xo_vm_stub);
    xo_vm_save[0][XO_VM_CODE_MISSES] = xo_vm_save[0][XO_VM_DATA_MISSES] = xo_vm_save[0][XO_VM_RECENT] = 0;
    xo_vm_save[0][XO_VM_LIMIT] = XO_VM_TURN_LIMIT;
    xo_vm_enter();
    xo_gpu_screen(&after);                      /* The first device reached with translation on. */
    if (after.surface != before.surface || after.pitch != before.pitch || after.width != before.width
        || after.height != before.height) {
        xo_vm_leave();
        vector_install(0x300u, xo_vector_stub);
        vector_install(0x400u, xo_vector_stub);
        vm2.different = 1;
    } else {
        vm_running = 1;
    }
    if (timer) xo_cpu_irq_on();
    clock();
    vm2.since_ms = loop.uptime_ms;
    u32 n = put(line, 0, "PROTECTION : ETAPE 2, PUCE GRAPHIQUE AVANT ");
    n = put_hex(line, n, before.surface, 8);
    n = put(line, n, " APRES ");
    n = put_hex(line, n, after.surface, 8);
    n = put(line, n, " MSR ");
    n = put_hex(line, n, xo_cpu_msr(0), 8);
    put(line, n, vm_running ? " : ALLUMEE" : " : ETEINTE AUSSITOT");
    xo_netlog_line(line);
}

/* Row 4 of the processor's table, the user's decision (2026-12-01; written
 * with M70): steps 1 and 2 once at power-on, after the start's other
 * automatic steps, as the two buttons of the protection page do them.
 * Nothing else is written: the registers and their values are those of the
 * buttons, libxenon's. Not with a program open, nor with thread 0 set to
 * sleep; the page can still switch it off, and on again. */
static u32 vm_boot_done;

static void vm_boot(void) {
    vm_boot_done = 1;
    if (programs_open() || sleep_level == 2u || vm_running) {
        xo_netlog_line("PROTECTION : RIEN AU DEMARRAGE (PROGRAMME OUVERT, OU FIL 0 EN SOMMEIL)");
        return;
    }
    xo_netlog_line("PROTECTION : AU DEMARRAGE, ESSAI PUIS TRADUCTION POUR LE FIL 0");
    vm_trial();
    if (vm_good()) vm_switch();
    else xo_netlog_line("PROTECTION : ESSAI PAS REUSSI, TRADUCTION LAISSEE ETEINTE");
}

/* ---- copies and fills eight bytes at a time (docs/COEURS.md) ----
 * Decided by the user on 2026-12-01, and found exact and faster on the
 * console the same day: the user then chose to have it on at every start.
 *
 * At power-on (copies_start), only what is quick: each small size and
 * start, in a piece taken from the distributor, with the words around
 * looked at too. One word wrong, or no piece to be had, and the old way
 * stays. The page's trial (copies_trial), started by a button, checks the
 * same, then whole blocks, alone and shared between the threads. Only when
 * every word is right is anything measured, and the new way then stays on,
 * for the copies and for the fills apart, where it is worth it
 * (xo_wide_better). A button goes back to the old way, and to the new one
 * again through copies_start, unless the trial found a wrong word. All of
 * it lasts until the console is switched off. */
#define COPIES_WORDS 0x100000u                  /* 4 MiB: more than the processor's own memory holds. */
#define COPIES_GUARD 0x4000u                    /* Words looked at after the block. */
#define COPIES_WORK 0x4000u                     /* Words before both blocks, for the small sizes. */
#define COPIES_PASSES 6u                        /* The shortest time counts: an interrupt only adds to it. */
#define COPIES_GUARD_VALUE 0x3c3cc3c3u
static struct {
    u32 ran;                                    /* 1: tried; 2: no piece of memory to be had. */
    u32 wrong;                                  /* Words found wrong. */
    u32 good;                                   /* Kept: 1 the copies, 2 the fills. */
    u32 threads;
    u32 ticks[2][2][2];                         /* Copy or fill, old or new way, one thread or shared. */
    u32 checked;                                /* The quick check: 1 done, 2 no piece of memory to be had. */
    u32 checked_wrong, checked_us;              /* Words it found wrong, and its time in microseconds. */
    u32 vector, vector_wrong, vector_checked;   /* V1.9.0: the vector unit's way, kept (1 copies, 2 fills), */
    u32 vector_ticks[4];                        /* its check, and its times (copy, fill; 64 bits, vectors). */
} copies;
static u32 copies_block(volatile u32 *to, const u32 *from, u32 words, u32 wide, u32 shared);
static u32 copies_speed(u32 ticks);
static void copies_vector(void);

/* The quick check, and the new way on when every word is right. */
static void copies_start(void) {
    char line[XO_NETLOG_WIDTH];
    xo_spread_wide(0, 0);
    if (copies.wrong) {
        xo_netlog_line("COPIES : L'ESSAI A TROUVE DES MOTS FAUX, ANCIENNE METHODE");
        return;
    }
    copies.checked = 2;
    copies.checked_wrong = copies.checked_us = 0;
    volatile u32 *piece = (volatile u32 *)xo_heap_take(XO_WIDE_WORK * 4u, XO_OWNER_KERNEL);
    if (!piece) {
        xo_netlog_line("COPIES : PAS DE MEMOIRE POUR VERIFIER, ANCIENNE METHODE");
        return;
    }
    u32 start = timebase_low();
    copies.checked_wrong = xo_wide_check(piece, XO_WIDE_64);
    copies.checked_us = (timebase_low() - start) * 10u / (XO_TIMEBASE_HZ / 100000u);
    copies.checked = 1;
    xo_heap_give((void *)piece);
    u32 exact = !copies.checked_wrong;
    xo_spread_wide(exact, exact);
    log_number(line, "COPIES : VERIFICATION RAPIDE, MOTS FAUX ", copies.checked_wrong,
               exact ? ", NOUVELLE METHODE (64 BITS)" : ", ANCIENNE METHODE");
    xo_netlog_line(line);
    log_number(line, "COPIES : VERIFICATION FAITE EN ", copies.checked_us, " MICROSECONDES");
    xo_netlog_line(line);
    if (exact) copies_vector();                 /* V1.9.0: then the vector unit's way. */
}

/* V1.9.0, M138 (the user's decision of 5 December 2026: "on termine le CPU
 * en 1 fois"): the vector unit's way (arch/powerpc/vmx.S), once the 64-bit
 * way was found exact. Checked the same way, then measured against it on
 * one thread, 4 MiB copied and filled, the best of COPIES_PASSES each; kept
 * for the copies, the fills or both where it wins 5 % and never loses more
 * than 2 % (xo_wide_better), otherwise the 64-bit way stays. */
static void copies_vector(void) {
    char line[XO_NETLOG_WIDTH], text[XO_NETLOG_WIDTH];
    copies.vector = copies.vector_wrong = 0;
    copies.vector_checked = 2;
    volatile u32 *piece = (volatile u32 *)xo_heap_take(2u * COPIES_WORDS * 4u, XO_OWNER_KERNEL);
    if (!piece) {
        xo_netlog_line("COPIES : VECTEURS, PAS DE MEMOIRE POUR VERIFIER, 64 BITS");
        return;
    }
    copies.vector_wrong = xo_wide_check(piece, XO_WIDE_VECTOR);
    copies.vector_checked = 1;
    if (copies.vector_wrong) {
        xo_heap_give((void *)piece);
        log_number(line, "COPIES : VECTEURS, MOTS FAUX ", copies.vector_wrong, ", 64 BITS");
        xo_netlog_line(line);
        return;
    }
    volatile u32 *to = piece + COPIES_WORDS;
    for (u32 i = 0; i < 4u; ++i) copies.vector_ticks[i] = 0;    /* Copy then fill; 64 bits then vectors. */
    for (u32 pass = 0; pass < COPIES_PASSES; ++pass) {
        for (u32 k = 0; k < 4u; ++k) {
            u32 fill = k >> 1, vector = (k + pass) & 1u;            /* Each way first in turn. */
            u32 *best = &copies.vector_ticks[fill * 2u + vector];
            u32 ticks = copies_block(to, fill ? 0 : (const u32 *)piece, COPIES_WORDS,
                                     vector ? XO_WIDE_VECTOR : XO_WIDE_64, 0);
            if (!*best || ticks < *best) *best = ticks;
        }
    }
    xo_heap_give((void *)piece);
    xo_spread_limit(4);
    copies.vector = xo_wide_better(&copies.vector_ticks[0], &copies.vector_ticks[1], 1)
                  | xo_wide_better(&copies.vector_ticks[2], &copies.vector_ticks[3], 1) << 1;
    xo_spread_wide(copies.vector & 1u ? XO_WIDE_VECTOR : XO_WIDE_64, copies.vector & 2u ? XO_WIDE_VECTOR : XO_WIDE_64);
    u32 n = put(line, 0, "COPIES : VECTEURS EXACTS, 64 BITS PUIS VECTEURS, COPIER ");
    for (u32 fill = 0; fill < 2u; ++fill) {
        log_number(text, fill ? ", REMPLIR " : "", copies_speed(copies.vector_ticks[fill * 2u]), " PUIS ");
        n = put(line, n, text);
        log_number(text, "", copies_speed(copies.vector_ticks[fill * 2u + 1u]), fill ? " MO/S" : "");
        n = put(line, n, text);
    }
    xo_netlog_line(line);
    log_number(line, "COPIES : VECTEURS GARDES (1 COPIES, 2 REMPLISSAGES, 3 LES DEUX) ", copies.vector, "");
    xo_netlog_line(line);
}

/* One block, its time in ticks. The way chosen lasts only as long. */
static u32 copies_block(volatile u32 *to, const u32 *from, u32 words, u32 wide, u32 shared) {
    xo_spread_limit(shared ? 4u : 0u);
    xo_spread_wide(wide, wide);
    u32 start = timebase_low();
    if (from) xo_spread_copy(to, from, words);
    else xo_spread_fill(to, words, 0);
    u32 ticks = timebase_low() - start;
    if (shared) copies.threads = xo_spread_last();
    xo_spread_wide(0, 0);
    xo_spread_limit(4);
    return ticks;
}

static u32 copies_speed(u32 ticks) {            /* Millions of bytes a second. */
    return ticks ? COPIES_WORDS * 4u / 1000u * (XO_TIMEBASE_HZ / 1000u) / ticks : 0;
}

/* M116: the sound of the HDMI switched on by XenonOS (kernel/xenos_init.c),
 * from the main menu's sound entry after its question; then the usual four
 * notes. Never with a program open or from a press sent by the PC. Since
 * M119 (the user's decision) also once at power-on, right after the
 * screen, as XeLL does (kernel_main): hdmi_prepare is the one way in. */
static struct xo_hdmi_sound_report hdmi_report;
static u32 hdmi_took_ms, hdmi_waited;           /* V1.62.0: what the last one cost. */

static u32 hdmi_prepare(void) {
    u32 start = timebase_low(), waited = xo_smc_ask_waited();
    u32 code = xo_hdmi_sound_trial(&hdmi_report);
    hdmi_took_ms = (timebase_low() - start) / (XO_TIMEBASE_HZ / 1000u);
    hdmi_waited = xo_smc_ask_waited() - waited;
    return code;
}

static const char *hdmi_said(u32 code) {
    return code == XO_HDMI_SOUND_OK ? "FAIT"
           : code == XO_HDMI_SOUND_NOT_HDMI ? "PAS UN CABLE HDMI : RIEN ECRIT"
           : code == XO_HDMI_SOUND_DVI ? "ECRAN SANS SON HDMI : SEUL LE MESSAGE 8D"
           : code == XO_HDMI_SOUND_NO_ANSWER ? "LE CONTROLEUR N'A PAS REPONDU" : "FAIT, AVEC DES INCIDENTS";
}

static void hdmi_log(u32 code) {
    char line[XO_NETLOG_WIDTH];
    struct xo_hdmi_sound_report *report = &hdmi_report;
    u32 n = put(line, 0, "SON HDMI : ");
    n = put(line, n, hdmi_said(code));
    n = put(line, n, ", CODE ");
    put_dec(line, n, code);
    xo_netlog_line(line);
    n = put(line, 0, "SON HDMI : CABLE ");
    n = put_hex(line, n, report->avpack, 2);
    n = put(line, n, ", ANA ");
    n = put_hex(line, n, report->dve, 2);
    n = put(line, n, ", ECRAN HDMI ");
    n = put_dec(line, n, report->monitor);
    n = put(line, n, ", REGLAGES ");
    n = put_dec(line, n, report->written);
    n = put(line, n, ", RATES ");
    n = put_dec(line, n, report->failed);
    n = put(line, n, ", MESSAGES ");
    put_dec(line, n, report->messages);
    xo_netlog_line(line);
    /* V1.62.0 (lot 6): the screen's EDID in one pass, each byte with its budget; what it cost. */
    u32 passes = 0, cut = 0;
    xo_xenos_edid_cost(&passes, &cut);
    n = put(line, 0, "SON HDMI : EN ");
    n = put_dec(line, n, hdmi_took_ms);
    n = put(line, n, " MS, ATTENTES ");
    n = put_dec(line, n, hdmi_waited);
    n = put(line, n, ", IDENTITE DE L'ECRAN : PASSES ");
    n = put_dec(line, n, passes);
    put(line, n, cut ? ", COUPEE (LIGNE OCCUPEE)" : xo_hdmi_sound_blind() ? ", PAS VENUE" : "");
    xo_netlog_line(line);
}

#ifndef XO_CRASH_TEST                           /* That build has no menu. */
/* V1.62.0 (lot 6): an HDMI cable and no EDID at power-on (a television or an amplifier switched on after the
 * console): the HDMI chip was not set and the session stayed silent. While that lasts, the EDID's first two
 * bytes are asked for now and then (xo_hdmi_screen_probe: 27 of libxenon's messages), from the main loop, never
 * with a program open; once they come, the sound is prepared again, the power-on's way. Every 5 s for two
 * minutes, then every 30 s; three preparations at most. */
#define HDMI_LATE_SOON_MS 5000u
#define HDMI_LATE_LATER_MS 30000u
#define HDMI_LATE_TRIES 3u
static struct {
    u32 next_ms, probes, tries;
} hdmi_late = {.next_ms = HDMI_LATE_SOON_MS};

static void hdmi_late_turn(void) {
    if (!xo_hdmi_sound_blind() || hdmi_late.tries >= HDMI_LATE_TRIES || loop.uptime_ms < hdmi_late.next_ms) return;
    if (loop.working || loop.app_running || programs_open()) return;
    hdmi_late.next_ms = loop.uptime_ms + (loop.uptime_ms < 120000u ? HDMI_LATE_SOON_MS : HDMI_LATE_LATER_MS);
    hdmi_late.probes++;
    if (!xo_hdmi_screen_probe()) return;
    char line[XO_NETLOG_WIDTH];
    log_number(line, "SON HDMI : L'ECRAN REPOND MAINTENANT (DEMANDE ", hdmi_late.probes, "), PREPARE COMME AU DEMARRAGE");
    xo_netlog_line(line);
    hdmi_late.tries++;
    loop.working++;                             /* The pad's buttons wait. */
    u32 code = hdmi_prepare();
    loop.working--;
    hdmi_log(code);
}
#endif

/* M114: the hard disk's and the drive's controllers prepared by XenonOS
 * (kernel/atainit.c), from the hardware page after its question. Never with
 * a program open, never from a press sent by the PC; the disk's continuous
 * service is stopped first, as for every trial. Since M119 (the user's
 * decision) also once at power-on, before the loop, while that service has
 * not started yet (kernel_main): ata_prepare is the one way in. */
static struct xo_ata_report ata_report[2];
static u32 ata_tried;

static const char *ata_said(const struct xo_ata_report *r) {
    return r->code == XO_ATA_ABSENT ? "PERSONNE SUR LE PORT"
           : r->code == XO_ATA_TROUBLE ? "PREPARE, DES ATTENTES COUPEES"
           : r->kind == XO_ATA_DISK ? "PREPARE, IDENTITE DONNEE"
           : r->kind == XO_ATA_PACKET ? "PREPARE, A REPONDU A INQUIRY" : "PREPARE, SANS REPONSE A L'IDENTITE";
}

static void ata_prepare(void) {
    for (u32 i = 0; i < 2u; ++i) xo_ata_prepare(i, &ata_report[i]);
    ata_tried = 1;
}

static void ata_log(void) {
    char line[XO_NETLOG_WIDTH];
    for (u32 i = 0; i < 2u; ++i) {
        u32 n = put(line, 0, i ? "LECTEUR : " : "DISQUE DUR : ");
        n = put(line, n, ata_said(&ata_report[i]));
        n = put(line, n, ", CODE ");
        n = put_dec(line, n, ata_report[i].code);
        n = put(line, n, ", ERREUR D'IDENTITE ");
        n = put_hex(line, n, ata_report[i].identify_error, 2);
        n = put(line, n, ", COUPEES ");
        put_dec(line, n, ata_report[i].cut);
        xo_netlog_line(line);
    }
}

/* The memory above the kernel, its programs and its images, up to where
 * XeLL and the screen's image live: tested 16 MiB at a time, each piece by
 * a free processor thread. What was there (a decoded picture) is lost. */
#define XO_RAM_TEST_BASE XO_HEAP_BASE    /* M126: the whole distributor (2 MiB more). */
#define XO_RAM_TEST_END 0x1e000000u            /* V1.10.0: the 32 MiB lent since, tried too. */
#define XO_RAM_TEST_PIECE 0x01000000u

/* ---- the USB key at high speed (docs/USB.md) ----
 * On request only. How fast the key is read is measured before and after,
 * on its first sectors, whatever they hold. */

/* V1.58.0 (the journal of 12 December 2026: the key's turn under the logo the longest, 4.8 s, of which 2.5 s
 * waited whatever happened): what the ordinary controllers hold before the key changes hands, and whether it is
 * all there again. Each device by its plug and its identity; neither the key nor the Wi-Fi module (045E:0765),
 * which go to the fast controller; the mouse behind the hub, whether one is followed. */
#define FAST_PLUGS 8u
struct fast_census {
    u32 count, mouse;
    u32 controller[2u * FAST_PLUGS], port[2u * FAST_PLUGS], vendor[2u * FAST_PLUGS], product[2u * FAST_PLUGS];
};

static void fast_census_take(struct fast_census *c) {
    c->count = 0;
    c->mouse = xo_usb_mouse_there();
    for (u32 k = 0; k < 2u; ++k) {
        u32 ports = xo_usb_ports(k);
        for (u32 p = 0; p < ports && p < FAST_PLUGS; ++p) {
            struct xo_usb_identity id;
            if (!xo_usb_identity(k, p, &id) || id.kind == XO_USB_NONE || id.kind == XO_USB_KEY
                || (id.vendor == 0x045eu && id.product == 0x0765u)) continue;
            c->controller[c->count] = k;
            c->port[c->count] = p;
            c->vendor[c->count] = id.vendor;
            c->product[c->count] = id.product;
            c->count++;
        }
    }
}

static u32 fast_census_back(const struct fast_census *c) {
    for (u32 i = 0; i < c->count; ++i) {
        struct xo_usb_identity id;
        if (!xo_usb_identity(c->controller[i], c->port[i], &id) || id.kind == XO_USB_NONE || id.vendor != c->vendor[i]
            || id.product != c->product[i]) return 0;
    }
    return !c->mouse || xo_usb_mouse_there();
}

/* At power-on, by itself: only when nothing but a keyboard shares the key's
 * controller (a rear plug on the consoles tried), so that neither the pad
 * nor the Wi-Fi module is interrupted. Returns 0 while there is no key to
 * decide about yet. */
static u32 fast_boot(void) {
    char line[XO_NETLOG_WIDTH];
    struct xo_usb_fast report;
    if (xo_usb_storage_is_fast()) return 1;
    u32 shares = xo_usb_storage_shares();
    /* V1.6.0 (the user's decision, step 2): with its neighbours too (the
     * Wi-Fi module and the pads' receiver at the front), M43B's way: they
     * are let go, the key is taken by the fast controller, they are found
     * again by the ordinary one. The Wi-Fi is not joined yet at that time. */
    u32 with = (shares & ~XO_SHARES_KEYBOARD) != 0u;
    boot_screen_say("CLE USB");                 /* V1.23.9: under the logo. */
    if (with) {
        log_number(line, "CLE RAPIDE AU DEMARRAGE AVEC SES VOISINS ", shares, "");
        xo_netlog_line(line);
        for (u32 i = 0; i < 300u; ++i) {        /* The journal leaves before anything changes. */
            step();
            xo_delay_ms(1);
        }
    }
    struct fast_census before;
    fast_census_take(&before);                  /* V1.58.0. */
    u32 code = xo_usb_storage_fast(&report, with);
    if (code == XO_FAST_NO_KEY) return 0;
    if (with) {
        /* The ordinary controller finds its devices again: V1.58.0, until they are all back (looked at every
         * 50 ms, a tenth of a second at least), 2.5 s at most as before. */
        u32 waited = 0, back = 0;
        for (; waited < 2500u && !back; ++waited) {
            step();
            xo_delay_ms(1);
            if (waited >= 100u && waited % 50u == 0u) back = fast_census_back(&before);
        }
        u32 m = put(line, 0, back ? "CLE RAPIDE AU DEMARRAGE : APPAREILS RETROUVES EN "
                                  : "CLE RAPIDE AU DEMARRAGE : PAS TOUS RETROUVES EN ");
        m = put_dec(line, m, waited);
        m = put(line, m, " MS, ");
        m = put_dec(line, m, before.count);
        put(line, m, before.mouse ? " APPAREILS ET LA SOURIS" : " APPAREILS");
        xo_netlog_line(line);
    }
    u32 n = put(line, 0, "CLE RAPIDE AU DEMARRAGE : ");
    n = put_hex(line, n, code, 2);
    n = put(line, n, " ETAPE ");
    n = put_hex(line, n, report.stage_code, 4);
    n = put(line, n, " CONTROLEUR ");
    n = put_hex(line, n, report.controller, 1);
    n = put(line, n, " RAPIDES ");
    put_hex(line, n, report.fast_plugs, 1);
    xo_netlog_line(line);
    xo_console_color(code == XO_FAST_OK ? XO_GREEN : XO_AMBER);
    xo_console_puts(code == XO_FAST_OK ? "CLE USB : HAUTE VITESSE\n" : "CLE USB : RESTEE A VITESSE NORMALE\n");
    xo_console_color(XO_WHITE);
    return 1;
}

/* ---- a USB keyboard ----
 * Arrows, Enter and Escape do what the cross, A and B do. On the pages
 * where a text is typed, letters go straight into the text, Enter
 * validates, the erase key erases. What is typed is never logged. */
static u32 caps_lock;

static void press_for(u32 buttons) {
    if (!loop.near_until) loop.remote_started = 1;
    loop.near_buttons = buttons;
    loop.near_until = loop.uptime_ms + 60u;
    loop.remote_changed = 1;
}

static u32 dead_accent;                         /* An accent key waiting for its letter. */
static struct xo_key_repeat key_repeat;

static void one_key(u32 usage, u32 modifiers, u32 repeated) {
    char line[XO_NETLOG_WIDTH];
    u32 key = xo_keymap(usage, modifiers, caps_lock);
    u32 typing = !loop.app_running && xo_menu_typing();     /* V1.34.0: a text asked too. */
    if (!typing) dead_accent = 0;
    /* Kept down, a key types again and the arrows move again; the keys
     * that validate or leave act once. */
    if (repeated && (key == XO_KEY_ENTER || key == XO_KEY_ESCAPE || key == XO_KEY_LAYOUT
                     || (key == XO_KEY_BACKSPACE && !typing))) return;
    if (key == XO_KEY_ENTER) press_for(typing ? XO_PAD_START : XO_PAD_A);
    else if (key == XO_KEY_ESCAPE) press_for(XO_PAD_B);
    else if (key == XO_KEY_BACKSPACE) press_for(typing ? XO_PAD_X : XO_PAD_B);
    else if (key == XO_KEY_UP_ARROW) press_for(XO_PAD_UP);
    else if (key == XO_KEY_DOWN_ARROW) press_for(XO_PAD_DOWN);
    else if (key == XO_KEY_LEFT) press_for(XO_PAD_LEFT);
    else if (key == XO_KEY_RIGHT) press_for(XO_PAD_RIGHT);
    else if (key == XO_KEY_LAYOUT) {
        if (typing) {
            xo_keyboard_input(XO_KB_LAYOUT);    /* Shows the new name. */
            publish();
        } else {
            xo_keymap_select((xo_keymap_selected() + 1u) % XO_KEYMAP_LAYOUTS);
        }
        dead_accent = 0;
        log_number(line, "CLAVIER : DISPOSITION ", xo_keymap_selected() + 1u, "");
        xo_netlog_line(line);
    } else if (key && typing) {
        u32 out[2];
        u32 count = xo_keymap_type(&dead_accent, key, out);
        for (u32 i = 0; i < count; ++i) xo_keyboard_type(out[i]);
        if (count) publish();
    }
}

static void keyboard_keys(void) {
    u32 usage = 0, modifiers = 0;
    xo_usb_poll_keyboard();
    while (xo_usb_key_take(&usage, &modifiers)) {
        if (usage == 0x39u) {                   /* Caps Lock. */
            caps_lock = !caps_lock;
            continue;
        }
        one_key(usage, modifiers, 0);
    }
    usage = xo_usb_key_held(&modifiers);
    if (usage == 0x39u) usage = 0;
    if (xo_key_repeat(&key_repeat, usage, loop.uptime_ms)) one_key(usage, modifiers, 1);
}

/* ---- playing an audio CD (docs/DISQUE.md) ----
 * Sectors of sound are read from the disc one by one, turned from 44.1 to
 * 48 kHz, and queued in the sound ring a third of a second ahead. The
 * kernel keeps running between two sectors: pad, network, clock. */
static struct xo_cda cda;
static u8 cd_sector[XO_DVD_AUDIO_BYTES], cd_block[XO_SOUND_GRANULE];
static u32 cd_volume = 8;                       /* Tenths; kept from one track to the next. */

static void two_digits(u32 value) {
    xo_console_putc((char)('0' + value / 10u % 10u));
    xo_console_putc((char)('0' + value % 10u));
}

/* `name`: a sound file; else track `track` of the `tracks` of a CD. */
static void play_page(const char *name, u32 track, u32 tracks, u32 played, u32 total, u32 paused) {
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts(name ? "FICHIER SON\n\n" : "CD AUDIO\n\n");
    xo_console_color(XO_WHITE);
    if (name) {
        xo_console_puts(name);
    } else {
        xo_console_puts("PISTE ");
        xo_console_dec(track);
        xo_console_puts(" SUR ");
        xo_console_dec(tracks);
    }
    xo_console_color(XO_AMBER);
    xo_console_puts(paused ? "     EN PAUSE\n\n" : "\n\n");
    xo_console_color(XO_WHITE);
    xo_console_dec(played / 60u);
    xo_console_putc(':');
    two_digits(played % 60u);
    xo_console_puts(" SUR ");
    xo_console_dec(total / 60u);
    xo_console_putc(':');
    two_digits(total % 60u);
    xo_console_puts("\n");
    /* How far the track is, on forty characters. */
    u32 done = total ? played * 40u / total : 0;
    xo_console_color(XO_GREEN);
    for (u32 i = 0; i < 40u; ++i) {
        if (i == done) xo_console_color(XO_GREY);
        xo_console_putc(i < done ? '=' : '-');
    }
    xo_console_color(XO_WHITE);
    xo_console_puts("\n\nVOLUME ");
    xo_console_dec(cd_volume);
    xo_console_puts(" SUR 10\n");
    xo_console_color(XO_GREY);
    xo_console_puts(name ? "\nA : PAUSE     HAUT, BAS : VOLUME\n"
                         : "\nA : PAUSE     GAUCHE, DROITE : PISTE     HAUT, BAS : VOLUME\n");
    xo_console_puts("LB, RB : 10 SECONDES EN ARRIERE, EN AVANT     B : ARRETER\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
    publish();
}

static void play_track(void) {
    const struct xo_fat_entry *chosen = xo_files_selected();
    const struct xo_dvd_toc *toc = xo_disk_toc();
    if (!chosen || !toc || !chosen->cluster || chosen->cluster > toc->tracks) {
        xo_files_after_picture(0);
        return;
    }
    char line[XO_NETLOG_WIDTH];
    u32 track = chosen->cluster, failed = 0, late = 0, sectors = 0, paused = 0;
    u32 previous = 0xffffu;                     /* The A that chose the track does not count. */
    xo_sound_stop();
    while (track && track <= toc->tracks && !failed) {
        if (toc->data[track - 1u]) {            /* Not sound: the next one. */
            track++;
            continue;
        }
        u32 first = toc->start[track - 1u], end = toc->start[track], at = first, move = 0, redraw = 1;
        u32 shown = 0xffffffffu;
        xo_cda_start(&cda);
        while (!move && !failed) {
            step();
            u32 now = pad_buttons(), pressed = now & ~previous;
            previous = now;
            if (pressed & XO_PAD_B) move = 3;
            else if (pressed & XO_PAD_RIGHT) move = 1;
            else if (pressed & XO_PAD_LEFT) move = 2;
            else if (pressed & XO_PAD_A) { paused = !paused; redraw = 1; }
            else if ((pressed & XO_PAD_UP) && cd_volume < 10u) { cd_volume++; redraw = 1; }
            else if ((pressed & XO_PAD_DOWN) && cd_volume) { cd_volume--; redraw = 1; }
            else if (pressed & (XO_PAD_LB | XO_PAD_RB)) {
                /* Ten seconds are 750 sectors; never out of the track. */
                if (pressed & XO_PAD_RB) at = end - at > 750u ? at + 750u : end;
                else at = at - first > 750u ? at - 750u : first;
                xo_cda_start(&cda);
                redraw = 1;
            }
            /* A few sectors a turn at most, so that the pad stays alive. */
            for (u32 budget = 6; budget && !move && !failed && !paused && xo_sound_room();) {
                if (xo_cda_granule(&cda, cd_block)) {
                    xo_cda_volume(cd_block, cd_volume);
                    xo_sound_pcm(cd_block);
                    continue;
                }
                if (at >= end) {
                    move = 1;                   /* End of the track: the next one. */
                    break;
                }
                if (xo_sound_room() >= 26u && sectors > 75u) late++;    /* The ring ran dry. */
                if (xo_dvd_read_audio(at, cd_sector)) failed = 1;
                else xo_cda_feed(&cda, cd_sector);
                at++;
                sectors++;
                budget--;
            }
            u32 played = (at - first) / 75u;
            if (played != shown || redraw) {
                shown = played;
                redraw = 0;
                play_page(0, track, toc->tracks, played, (end - first) / 75u, paused);
            }
        }
        if (move == 3u) break;
        if (move == 2u) track = track > 1u ? track - 1u : 1u;
        else track++;
    }
    log_number(line, "CD AUDIO : SECTEURS LUS ", sectors, "");
    xo_netlog_line(line);
    log_number(line, "CD AUDIO : RETARDS ", late, "");
    xo_netlog_line(line);
    if (failed) {
        const struct xo_dvd_report *r = xo_dvd_report();
        log_number(line, "CD AUDIO : LECTURE REFUSEE, CLE ", r->sense >> 16, "");
        xo_netlog_line(line);
        log_number(line, "CD AUDIO : LECTURE REFUSEE, CODE ", (r->sense >> 8) & 0xffu, "");
        xo_netlog_line(line);
        log_number(line, "CD AUDIO : ISSUE ", r->outcome, "");
        xo_netlog_line(line);
    }
    xo_menu_input(0);                           /* B must be released before it acts again. */
    xo_files_after_picture(0);
    if (failed) {
        xo_console_color(XO_AMBER);
        xo_console_puts("LE LECTEUR A REFUSE DE LIRE LE SON DE CE DISQUE.\n");
        xo_console_color(XO_WHITE);
    }
}

/* ---- playing a sound file (docs/SON.md) ----
 * The same loop as for a CD, the sound coming from a WAV file of the
 * volume being browsed, a few thousand bytes at a time. */
static struct xo_wav wav;
static u8 wav_in[8192];

static void play_file(void) {
    u32 problem = 0, done = 0, begun = loop.uptime_ms;
    struct xo_fat *fs = xo_disk_current(&problem);
    const struct xo_fat_entry *file = xo_files_selected();
    if (!fs || !file) {
        xo_files_after_picture(XO_IMAGE_READ_ERROR);
        return;
    }
    if (xo_fat_read(fs, file->cluster, file->size, 0, wav_in, sizeof(wav_in), &done)) {
        xo_files_after_picture(XO_IMAGE_READ_ERROR);
        return;
    }
    u32 code = xo_wav_open(wav_in, done, file->size, &wav);
    if (code) {
        xo_files_after_picture(code == XO_WAV_UNSUPPORTED ? XO_FILES_SOUND_UNSUPPORTED : XO_FILES_SOUND_BAD);
        return;
    }
    char line[XO_NETLOG_WIDTH];
    log_number(line, "SON : FICHIER WAV, IMAGES PAR SECONDE ", wav.rate, "");
    xo_netlog_line(line);
    u32 second = wav.rate * wav.frame_bytes;            /* Bytes of the file for one second. */
    u32 most = ((u32)sizeof(wav_in) / wav.frame_bytes) * wav.frame_bytes;
    u32 at = 0, have = 0, taken = 0, filled = 0, failed = 0, stop = 0, paused = 0, late = 0, blocks = 0;
    u32 previous = 0xffffu, shown = 0xffffffffu, redraw = 1;
    xo_sound_stop();
    while (!stop && !failed) {
        step();
        u32 now = pad_buttons(), pressed = now & ~previous;
        previous = now;
        if (pressed & XO_PAD_B) stop = 1;
        else if (pressed & XO_PAD_A) { paused = !paused; redraw = 1; }
        else if ((pressed & XO_PAD_UP) && cd_volume < 10u) { cd_volume++; redraw = 1; }
        else if ((pressed & XO_PAD_DOWN) && cd_volume) { cd_volume--; redraw = 1; }
        else if (pressed & (XO_PAD_LB | XO_PAD_RB)) {
            /* Ten seconds; never out of the sound, always on a whole frame. */
            u32 jump = 10u * second;
            if (pressed & XO_PAD_RB) at = wav.data_bytes - at > jump ? at + jump : wav.data_bytes;
            else at = at > jump + have * wav.frame_bytes ? at - jump - have * wav.frame_bytes : 0;
            have = taken = filled = 0;
            xo_wav_restart(&wav);
            redraw = 1;
        }
        for (u32 budget = 6; budget && !stop && !failed && !paused && xo_sound_room();) {
            u32 used = 0;
            filled += xo_wav_convert(&wav, wav_in + taken * wav.frame_bytes, have - taken, &used,
                                     cd_block + filled * 4u, XO_SOUND_GRANULE / 4u - filled);
            taken += used;
            u32 ended = taken >= have && at >= wav.data_bytes;
            if (ended && filled)                        /* The last block: silence after the sound. */
                for (; filled < XO_SOUND_GRANULE / 4u; ++filled)
                    cd_block[filled * 4u] = cd_block[filled * 4u + 1u] = cd_block[filled * 4u + 2u]
                        = cd_block[filled * 4u + 3u] = 0;
            if (filled == XO_SOUND_GRANULE / 4u) {
                /* Nearly nothing left to play when this block arrives: the
                 * sound stopped for a moment. */
                if (xo_sound_room() >= 27u && blocks > 28u) late++;
                xo_cda_volume(cd_block, cd_volume);
                xo_sound_pcm(cd_block);
                filled = 0;
                if (!blocks++) {                        /* V1.5.1: how long the sound took to start. */
                    log_number(line, "SON : PREMIER BLOC EN MS ", loop.uptime_ms - begun, "");
                    xo_netlog_line(line);
                }
                continue;
            }
            if (ended) {
                stop = 1;
                break;
            }
            u32 chunk = wav.data_bytes - at < most ? wav.data_bytes - at : most;
            if (xo_fat_read(fs, file->cluster, file->size, wav.data_offset + at, wav_in, chunk, &done)
                || done != chunk) failed = 1;
            at += chunk;
            have = chunk / wav.frame_bytes;
            taken = 0;
            budget--;
        }
        u32 played = at / second;
        if (played != shown || redraw) {
            shown = played;
            redraw = 0;
            play_page(file->name, 0, 0, played, wav.data_bytes / second, paused);
        }
    }
    log_number(line, "SON : BLOCS JOUES ", blocks, "");
    xo_netlog_line(line);
    log_number(line, "SON : RETARDS ", late, "");
    xo_netlog_line(line);
    xo_menu_input(0);                           /* B must be released before it acts again. */
    xo_files_after_picture(failed ? XO_IMAGE_READ_ERROR : 0);
}

/* ---- PNG and JPEG pictures (docs/IMAGES.md) ----
 * Their three areas' sizes are declared with the interface's part, above;
 * since M126 the areas themselves are borrowed for each picture. */

struct picture_shot {
    u32 bytes, width, height;
    u8 *file, *work;
    u32 *pixels;
};
static struct picture_shot shot;

/* M126: the three areas, borrowed (`take`) or given back. 1 when they
 * could not all be had (then none is kept). */
static u32 picture_memory(u32 take) {
    if (take) {
        shot.file = xo_heap_take(XO_FILE_BYTES, XO_OWNER_KERNEL);
        shot.work = xo_heap_take(XO_WORK_BYTES, XO_OWNER_KERNEL);
        shot.pixels = xo_heap_take(XO_PIXELS_BYTES, XO_OWNER_KERNEL);
        if (shot.file && shot.work && shot.pixels) return 0;
    }
    if (shot.file) xo_heap_give(shot.file);
    if (shot.work) xo_heap_give(shot.work);
    if (shot.pixels) xo_heap_give(shot.pixels);
    shot.file = shot.work = 0;
    shot.pixels = 0;
    return take;
}

/* Runs on another processor thread when one is free: it touches only the
 * three areas its argument names and the decoder's own tables, which
 * nothing else uses meanwhile. */
static u32 decode_job(void *argument) {
    struct picture_shot *s = argument;
    return xo_picture_decode(s->file, s->bytes, s->pixels, XO_PIXELS_BYTES / 4u, s->work, XO_WORK_BYTES, &s->width,
                             &s->height);
}

static void waiting_page(const char *name, const char *what, u32 percent) {
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts(name);
    xo_console_puts("\n\n");
    xo_console_color(XO_WHITE);
    xo_console_puts(what);
    if (percent <= 100u) {
        xo_console_dec(percent);
        xo_console_puts(" %");
    }
    xo_console_putc('\n');
    xo_console_clear_below();
    publish();
}

static void serve_player(void);

/* Returns an error code for xo_files_after_picture, 0 when the picture is
 * decoded, 0xffffffff when B stopped the reading. */
static u32 load_picture(struct xo_fat *fs, const struct xo_fat_entry *file) {
    char line[XO_NETLOG_WIDTH];
    if (file->size > XO_FILE_BYTES) return XO_FILES_TOO_BIG;
    u32 started = loop.uptime_ms, shown = 0xffffffffu, previous = 0xffffu, drawn = timebase_low();
    for (u32 at = 0; at < file->size;) {
        u32 chunk = file->size - at < 32768u ? file->size - at : 32768u, done = 0;
        if (xo_fat_read(fs, file->cluster, file->size, at, shot.file + at, chunk, &done) || done != chunk)
            return XO_IMAGE_READ_ERROR;
        at += chunk;
        clock();
        serve_player();                         /* V1.17.1: the player behind goes on playing meanwhile. */
        /* V1.5.1: the screen four times a second, not after each piece. Since
         * V1.0.0 each image of the interface waits for the screen's blank:
         * a picture of the hard disk took 9 s to read on the console. */
        if (timebase_low() - drawn < XO_TIMEBASE_HZ / 4u && at < file->size) continue;
        drawn = timebase_low();
        step();
        u32 now = pad_buttons(), pressed = now & ~previous;
        previous = now;
        if (pressed & XO_PAD_B) return 0xffffffffu;
        u32 percent = at / (file->size / 100u + 1u);
        if (percent != shown) {
            shown = percent;
            waiting_page(file->name, "LECTURE DU FICHIER : ", percent);
        }
    }
    log_number(line, "IMAGE : FICHIER LU EN MS ", loop.uptime_ms - started, "");
    xo_netlog_line(line);
    waiting_page(file->name, "PREPARATION DE L'IMAGE...", 0xffffffffu);
    started = loop.uptime_ms;
    shot.bytes = file->size;
    shot.width = shot.height = 0;
    u32 code = 0, helper = xo_smp_run(decode_job, &shot);
    if (!helper) code = decode_job(&shot);
    else for (drawn = timebase_low(); !xo_smp_done(helper, &code);) {
        clock();
        serve_player();                         /* V1.17.1: as above. */
        if (timebase_low() - drawn < XO_TIMEBASE_HZ / 4u) continue;     /* V1.5.1: as above. */
        drawn = timebase_low();
        step();
    }
    clock();
    log_number(line, "IMAGE : PREPAREE EN MS ", loop.uptime_ms - started, "");
    xo_netlog_line(line);
    log_number(line, "IMAGE : RESULTAT ", code, "");
    xo_netlog_line(line);
    switch (code) {
    case XO_PICTURE_OK: return 0;
    case XO_PICTURE_NOT_THIS: return XO_IMAGE_NOT_BMP;
    case XO_PICTURE_UNSUPPORTED: return XO_FILES_PICTURE_UNSUPPORTED;
    case XO_PICTURE_TOO_LARGE: return XO_FILES_PICTURE_MEMORY;
    default: return XO_IMAGE_BAD_FILE;
    }
}

static struct xo_image picture;        /* One picture at a time: 1 KiB of palette. */

static u32 api_image_load(const char *name, u32 *pixels, u32 capacity, u32 *width, u32 *height) {
    struct xo_fat_entry file;
    u32 problem = 0;
    struct xo_fat *fs = program_files(serving, &problem);
    if (!fs || !pixels || !width || !height || xo_app_find(fs, opened[serving].directory, name, &file)) return 0;
    if (xo_image_open(fs, &file, &picture) || xo_image_load(&picture, pixels, capacity)) return 0;
    *width = picture.width;
    *height = picture.height;
    return 1;
}

/* Called by the picture viewer every few rows: shows them, keeps the kernel
 * alive, and tells whether B was pressed since the last call. */
static u32 picture_previous;
static void serve_media(void);           /* V1.17.0, with serve_behind. */

static u32 picture_progress(void) {
    api_gfx_present();
    step();
    serve_media();                              /* V1.17.0: the player behind goes on playing. */
    const struct xo_pad_state *state = effective_pad();
    u32 now = (state && state->connected) ? state->buttons : 0;
    u32 pressed = now & ~picture_previous;
    picture_previous = now;
    return (pressed & XO_PAD_B) != 0;
}

/* Displays the picture chosen in the file browser until B is pressed. */
static void view_picture(void) {
    game_picture_settle();                      /* V1.27.0: one decoding at a time. */
    u32 problem = 0;
    struct xo_fat *fs = xo_disk_current(&problem);
    const struct xo_fat_entry *file = xo_files_selected();
    u32 decoded = fs && file && !xo_image_is_bmp(file->name);       /* PNG or JPEG. */
    u32 error = !(fs && file) ? XO_IMAGE_READ_ERROR
              : !display ? XO_IMAGE_BAD_ARGUMENT
              : decoded && picture_memory(1) ? XO_FILES_NO_MEMORY        /* M126: borrowed for this picture. */
              : decoded ? load_picture(fs, file) : xo_image_open(fs, file, &picture);
    if (error) {
        picture_memory(0);
        xo_menu_input(0);
        xo_files_after_picture(error == 0xffffffffu ? 0 : error);
        return;
    }
    api_gfx_start(0x000000u);
    if (!xo_gfx_active()) {
        picture_memory(0);
        xo_files_after_picture(XO_IMAGE_BAD_ARGUMENT);
        return;
    }
    picture_previous = 0xffffffffu;         /* The A that opened it is still held. */
    loop.app_running = 1;                   /* The menu must not see the pad meanwhile. */
    if (decoded) {
        error = xo_picture_show(shot.pixels, shot.width, shot.height, video.width, video.height) ? XO_IMAGE_BAD_ARGUMENT : 0;
    } else {
        error = xo_image_show(&picture, video.width, video.height, picture_progress);
    }
    /* Fully shown: stays until B. Stopped or failed: back at once. */
    while (!error && !picture_progress()) {}
    loop.app_running = 0;
    picture_memory(0);                      /* M126: back to the distributor. */
    api_gfx_end();
    xo_menu_input(0);                       /* B must be released before it acts again. */
    xo_files_after_picture(error == XO_IMAGE_CANCELLED ? 0 : error);
}

/* V1.22.0: a program's save is beside it; one started from the folder APP
 * whose save is not there finds it at the key's root, where saves were
 * before (the user's records stay where they are: never moved or copied). */
static u32 save_folder(struct xo_fat *fs, const char *save) {
    u8 probe[4];
    u32 length = 0, here = opened[serving].directory, kept = saves_folder(fs, save);
    if (kept) return kept;                      /* V1.86.0: in XENONOS\Sauvegardes when it is there. */
    if (here && xo_save_read(fs, here, save, probe, 0, &length) == XO_SAVE_ABSENT) return 0;
    return here;
}

static u32 api_save_read(void *out, u32 capacity) {
    u32 problem = 0, length = 0;
    const char *save = save_of(serving);
    struct xo_fat *fs = save ? xo_disk_volume(&problem) : 0;
    if (!fs) return 0;
    if (xo_save_read(fs, save_folder(fs, save), save, out, capacity, &length)) return 0;
    return length < capacity ? length : capacity;
}

static u32 api_save_write(const void *data, u32 bytes) {
    u32 problem = 0;
    const char *save = save_of(serving);
    struct xo_fat *fs = save ? xo_disk_volume(&problem) : 0;
    if (!fs) return 0;
    return xo_save_write(fs, save_folder(fs, save), save, data, bytes, xo_disk_write) == XO_SAVE_OK;
}

_Static_assert(XO_COLOR_WHITE == XO_WHITE && XO_COLOR_TITLE == XO_TITLE
               && XO_COLOR_GREEN == XO_GREEN && XO_COLOR_RED == XO_RED
               && XO_COLOR_AMBER == XO_AMBER && XO_COLOR_GREY == XO_GREY, "program colours");

/* Memory on request (docs/MEMOIRE.md): whole blocks, handed over full of
 * zeros so that a program never reads what another one left. */
static void *api_memory_take(u32 bytes) {
    void *base = xo_heap_take_above(bytes, XO_OWNER_OF(serving), XO_LEND_BASE);       /* M126. */
    if (base) xo_spread_fill((volatile u32 *)base, xo_heap_size(base) / 4u, 0);
    return base;
}

static void api_memory_give(void *base) {
    /* Only what that program was given: never a piece held by the kernel,
     * nor by another program. */
    if (xo_heap_owner(base) == XO_OWNER_OF(serving)) xo_heap_give(base);
}

/* Tasks are for programs without rights, on threads of their own: the
 * others are told there is none. */
static u32 no_task_start(u32 (*work)(void *argument), void *argument) {
    (void)work;
    (void)argument;
    return 0;
}
static u32 no_task(u32 task) {
    (void)task;
    return 0;
}

/* V1.85.0 (the user's "Manettes d'abord"): the pads' motors (version 21). Each player's run until
 * rumble_until[player]: a program that stops asking (lost, stuck, ended) leaves no motor running. */
#define RUMBLE_HOLD_MS 1000u
static u32 rumble_until[5], rumble_on;
static void rumble_watch(void) {
    if (!rumble_on) return;
    for (u32 player = 1; player <= 4u; ++player)
        if ((rumble_on & (1u << player)) && (int)(loop.uptime_ms - rumble_until[player]) >= 0) {
            xo_usb_pad_rumble(player, 0, 0);
            rumble_on &= ~(1u << player);
        }
}

static void rumble_stop_all(void) {
    for (u32 player = 1; player <= 4u; ++player)
        if (rumble_on & (1u << player)) xo_usb_pad_rumble(player, 0, 0);
    rumble_on = 0;
}

static u32 api_pad_rumble(u32 player, u32 big, u32 small) {
    step();
    if (player < 1u || player > 4u) return 0;
    u32 taken = xo_usb_pad_rumble(player, big, small);
    if (taken && (big || small)) {
        rumble_until[player] = loop.uptime_ms + RUMBLE_HOLD_MS;
        rumble_on |= 1u << player;
    } else {
        rumble_on &= ~(1u << player);
    }
    return taken;
}

/* V1.87.0 (the user's "mettre à jour XenonOS via internet"; docs/MISE-A-JOUR.md): the update package a program
 * fetched, given here part by part; kernel/update.c checks it (the project's signature, every file) and writes
 * it. The journal says how it went, never more. */
static u32 api_update_begin(u32 bytes) {
    step();
    u32 taken = xo_update_begin(bytes);
    char line[XO_NETLOG_WIDTH];
    log_number(line, taken ? "MISE A JOUR : PAQUET ATTENDU, OCTETS " : "MISE A JOUR : PAS DE MEMOIRE POUR OCTETS ", bytes, "");
    xo_netlog_line(line);
    return taken;
}

static u32 api_update_part(u32 offset, const void *data, u32 bytes) {
    return xo_update_part(offset, (const u8 *)data, bytes);
}

static u32 api_update_check(char *version, u32 capacity, u32 *total) {
    step();
    u32 seen = xo_update_check(version, capacity, total);
    xo_netlog_line(seen == XO_UPDATE_NEWER ? "MISE A JOUR : VERSION PLUS RECENTE PROPOSEE, SIGNATURE BONNE"
                   : seen == XO_UPDATE_SAME ? "MISE A JOUR : DEJA A JOUR (SIGNATURE BONNE)"
                   : seen == XO_UPDATE_OLDER ? "MISE A JOUR : VERSION PLUS ANCIENNE (SIGNATURE BONNE)"
                                             : "MISE A JOUR : LISTE ABSENTE OU NON SIGNEE PAR LE PROJET");
    return seen;
}

/* V1.88.0 (the user's "il faut absolument garder la lecture active avec un appui sur B"): the program asks to go
 * behind the menu; attend_program sends it there at its next turn, as the guide's "Garder ouvert" does. */
static u32 behind_asked;                        /* The program + 1; 0: none. */
static u32 keepable(u32 program);
static u32 api_program_behind(void) {
    if (serving >= XO_PROGRAMS || !keepable(serving) || opened[serving ^ 1u].state == OPEN_KEPT) return 0;
    behind_asked = serving + 1u;
    return 1;
}

/* V1.87.2 (the user's "pourquoi j'ai dû aller dans Réseau, État du réseau puis Start pour ouvrir internet"):
 * a program opens Internet as État du réseau does, only while A is held on a pad of the console. The program
 * asks right after the user's press (MAJ.XOA: "A : OUVRIR INTERNET"); a press sent by the PC, or no press,
 * opens nothing. For this session only: "Internet au démarrage" stays as the user set it. */
static u32 api_net_ask_open(void) {
    if (inet.open) return 1;
    u32 held = 0;
    const struct xo_pad_state *real = xo_usb_pad();
    if (real && real->connected) held |= real->buttons;
    for (u32 n = 2; n <= 4u; ++n) {
        const struct xo_pad_state *s = xo_usb_player(n);
        if (s) held |= s->buttons;
    }
    if (loop.remote_until || loop.near_until || !(held & XO_PAD_A)) {
        xo_netlog_line("INTERNET : OUVERTURE PAR UN PROGRAMME REFUSEE (PAS D'APPUI SUR A A LA MANETTE)");
        return 0;
    }
    xo_inet_open(&inet);
    inet_route = 0;
    inet_note = 0;
    xo_netlog_line("INTERNET : OUVERT PAR UN PROGRAMME, A LA MANETTE");
    return 1;
}

static u32 api_update_install(u32 *files) {
    static const char *const why[] = {"FAITE", "PAQUET MAL FAIT", "SIGNATURE REFUSEE", "PAS PLUS RECENTE",
                                      "PAQUET INCOMPLET", "FICHIER ABIME", "ERREUR D'ECRITURE", "PAS DE MEMOIRE"};
    u32 done = 0, from = timebase_low();
    xo_netlog_line("MISE A JOUR : VERIFICATION PUIS ECRITURE SUR LA CLE");
    xo_watch_hold(1);                           /* Writing some 9 MB: the loop does not turn meanwhile. */
    u32 code = xo_update_install(fatx_stamp(), &done);
    xo_watch_hold(0);
    if (files) *files = done;
    char line[XO_NETLOG_WIDTH];
    u32 n = put(line, 0, "MISE A JOUR : ");
    n = put(line, n, code < 8u ? why[code] : "REFUSEE");
    n = put(line, n, ", FICHIERS ECRITS ");
    n = put_dec(line, n, done);
    n = put(line, n, ", EN MS ");
    put_dec(line, n, (timebase_low() - from) / (XO_TIMEBASE_HZ / 1000u));
    xo_netlog_line(line);
    if (!code) xo_update_forget();
    return code;
}

#ifndef XO_CRASH_TEST                            /* That build has no menu. */
/* V1.87.0 (the user's "pouvoir mettre à jour XenonOS via internet"; docs/MISE-A-JOUR.md): Système › Mise à jour
 * starts MAJ.XOA (XENONOS\Programmes, or APP, or the top), which fetches the package; the kernel checks and
 * installs it (api_update_*). */
static void update_open(void) {
    struct xo_fat_entry program;
    u32 problem = 0, where = 0;
    struct xo_fat *key = xo_disk_volume(&problem);
    if (!key || xo_app_locate(key, "MAJ.XOA", &program, &where)) {
        xo_netlog_line("MISE A JOUR : MAJ.XOA ABSENT DE LA CLE");
        xo_shell_note("Absent de la cl\xe9 : MAJ.XOA", XO_ICON_ALERT, loop.uptime_ms);
        return;
    }
    launch_named("MAJ.XOA", "Mise \xe0 jour", 1);
    run_program(key, &program, XO_DISK_KEY, where, 0);
    launch_end();
}

/* V1.88.0 (the user's "dans l'onglet Multimédia il faut créer un lecteur de radio via le web"): Multimédia › Radio
 * starts RADIO.XOA (XENONOS\Programmes), or brings it back when it plays behind the menu. A song playing behind
 * is stopped first: one sound at a time. */
static u32 radio_program(u32 program);
static u32 media_program(u32 program);
static void bring_back(u32 program);
static void front(u32 program, u32 stop);
static void radio_open(void) {
    struct xo_fat_entry program;
    u32 problem = 0, where = 0, waiting = waiting_program();
    if (waiting < XO_PROGRAMS && radio_program(waiting)) {
        bring_back(waiting);
        front(waiting, 0);
        return;
    }
    struct xo_fat *key = xo_disk_volume(&problem);
    if (!key || xo_app_locate(key, "RADIO.XOA", &program, &where)) {
        xo_netlog_line("RADIO : RADIO.XOA ABSENT DE LA CLE");
        xo_shell_note("Absent de la cl\xe9 : RADIO.XOA", XO_ICON_ALERT, loop.uptime_ms);
        return;
    }
    if (waiting < XO_PROGRAMS && media_program(waiting)) {
        xo_netlog_line("RADIO : LE LECTEUR QUI JOUAIT DERRIERE LE MENU EST ARRETE");
        front(waiting, 1);
    }
    launch_named("RADIO.XOA", "Radio", 1);
    run_program(key, &program, XO_DISK_KEY, where, 0);
    launch_end();
}
#endif

/* V1.14.0: the other players' pads, the mouse (version 10). */
static u32 api_player_pad(u32 player, struct xo_pad_state *out) {
    step();
    const struct xo_pad_state *state = player >= 1u && player <= 4u ? xo_usb_player(player) : 0;
    if (out) {
        out->connected = state ? state->connected : 0;
        out->buttons = state ? state->buttons : 0;
        out->lt = state ? state->lt : 0;
        out->rt = state ? state->rt : 0;
        out->lx = state ? state->lx : 0;
        out->ly = state ? state->ly : 0;
        out->rx = state ? state->rx : 0;
        out->ry = state ? state->ry : 0;
        emu_keys(out);                          /* V1.72.0: every player's pad the same way. */
    }
    return state && state->connected;
}

static u32 api_mouse(struct xo_app_mouse *out) {
    step();
#ifndef XO_CRASH_TEST
    if (out) {
        out->buttons = pointer.on ? pointer.buttons : 0;
        out->x = pointer.x;
        out->y = pointer.y;
        out->wheel = pointer.app_wheel;
    }
    pointer.app_wheel = 0;
    return pointer.on;
#else
    if (out) {
        out->buttons = out->x = out->y = 0;
        out->wheel = 0;
    }
    return 0;
#endif
}

/* V1.15.0: the document (version 11). Its volume must be the one it was
 * opened on: the key not plugged in again, the disc or the hard disk not
 * mounted again since (its clusters would mean something else). */
static struct xo_fat *document_volume(void) {
    u32 problem = 0;
    if (!document.given || document.program != serving) return 0;
    /* V1.17.1 (seen on the console: the music stopped as soon as the
     * browser went to the hard disk): the key read as itself, whatever the
     * browser shows, while it was not plugged in again; the hard disk
     * through a mount of its own (nothing is written to it while a program
     * is open); a disc only while the browser shows the very mount it was
     * opened on (it may be changed). */
    if (document.source == XO_DISK_KEY)
        return document.generation == xo_usb_storage_generation() ? xo_disk_volume(&problem) : 0;
    if (document.source == XO_DISK_HARD) return xo_disk_hard_document(&problem);
    if (document.source == XO_DISK_NAS)          /* V1.36.0: the drive, while the same names hold. */
        return document.generation == xo_nas_generation(&nas) ? nas_volume_get(&problem) : 0;
    if (document.source != xo_disk_source()) return 0;
    struct xo_fat *fs = xo_disk_current(&problem);
    return fs && document.mounts == xo_disk_mounts() ? fs : 0;
}

/* V1.40.0 (the user's "tu vas implémenter la lecture de DVD vidéo"): a film given as VTS_nn_k.VOB (k from 1)
 * is its title set's pieces from k on, one after the other (kernel/vob.c), read as one document; its size is
 * theirs together, 0xffffffff from 4 GiB on (doc_size_far says the rest). Before it is given, its first packs
 * are read: a scrambled one (CSS) or none read refuses it, and the screen says why. Anything else is one file,
 * as before. The journal says how many pieces and megabytes, never a name. */
static struct xo_vob dvd_next;

static void vob_copy(struct xo_vob *to, const struct xo_vob *from) {
    to->parts = from->parts;
    to->low = from->low;
    to->high = from->high;
    for (u32 i = 0; i < XO_VOB_PARTS; ++i) {
        to->cluster[i] = from->cluster[i];
        to->size[i] = from->size[i];
    }
}

/* The document becomes the film dvd_next holds, or one file. */
__attribute__((unused)) static void document_film(const struct xo_fat_entry *file) {
    vob_copy(&document.vob, &dvd_next);
    document.cluster = file->cluster;
    document.size = !document.vob.parts ? file->size : document.vob.high ? 0xffffffffu : document.vob.low;
}

static u32 api_doc_name(char *name, u32 capacity) {
    u32 mine = document.given && document.program == serving, n = 0;
    if (!name || !capacity) return 0;
    for (; mine && document.name[n] && n + 1u < capacity; ++n) name[n] = document.name[n];
    name[n] = 0;
    return mine ? document.size : 0;
}

static u32 api_doc_read(u32 offset, void *out, u32 bytes) {
    u32 done = 0;
    if (document.memory) {                      /* V1.26.0: a game out of its .zip, from memory. */
        if (!out || !document.given || document.program != serving || offset >= document.size) return 0;
        if (bytes > document.size - offset) bytes = document.size - offset;
        for (u32 i = 0; i < bytes; ++i) ((u8 *)out)[i] = document.memory[offset + i];
        return bytes;
    }
    if (document.source == DOCUMENT_DISC) {     /* V1.82.0: a PlayStation disc in the drive, as its image. */
        if (!out || !document.given || document.program != serving || document.mounts != xo_disk_mounts()
            || offset >= document.size)
            return 0;
        if (bytes > document.size - offset) bytes = document.size - offset;
        return disc_piece(offset, (u8 *)out, bytes) ? 0u : bytes;
    }
    if (document.source == DOCUMENT_TRACK) {    /* V1.79.0: a track of an audio disc, as the WAV its copy would be. */
        if (!out || !document.given || document.program != serving || document.mounts != xo_disk_mounts()
            || offset >= document.size)
            return 0;
        if (bytes > document.size - offset) bytes = document.size - offset;
        return track_piece(offset, (u8 *)out, bytes) ? 0u : bytes;    /* V1.80.0: with its titles in its head. */
    }
    struct xo_fat *fs = out ? document_volume() : 0;
    if (!fs || offset >= document.size) return 0;
    if (bytes > document.size - offset) bytes = document.size - offset;
    if (document.vob.parts ? xo_vob_read(fs, &document.vob, offset, 0, out, bytes, &done)
                           : xo_fat_read(fs, document.cluster, document.size, offset, out, bytes, &done))
        return 0;
    return done;
}

/* V1.40.0: version 17, a document of 4 GiB or more (a DVD's film): its size's two words, a piece of it from
 * (low, high). Anything else is answered as doc_name and doc_read would. */
__attribute__((unused)) static u32 api_doc_size_far(u32 *high) {
    u32 mine = document.given && document.program == serving;
    if (high) *high = mine && document.vob.parts ? document.vob.high : 0;
    return !mine ? 0 : document.vob.parts ? document.vob.low : document.size;
}

__attribute__((unused)) static u32 api_doc_read_far(u32 low, u32 high, void *out, u32 bytes) {
    u32 done = 0;
    if (!document.vob.parts) return high ? 0 : api_doc_read(low, out, bytes);
    struct xo_fat *fs = out ? document_volume() : 0;
    if (!fs || xo_vob_read(fs, &document.vob, low, high, out, bytes, &done)) return 0;
    return done;
}

/* V1.15.0: sound made by a program (version 11), turned into the console's
 * by the WAV converter: its 16-bit samples, in the processor's order, are
 * first written low byte first, as a WAV file holds them. */
#define PCM_STAGE 512u
static struct {
    struct xo_wav w;
    u32 filled;                                 /* Frames of `block` made, not queued yet. */
    u8 block[XO_SOUND_GRANULE];
    u8 swapped[PCM_STAGE * 4u];
} pcm;

static void pcm_reset(void) {
    pcm.filled = 0;
    pcm.w.rate = pcm.w.channels = 0;
}

static u32 api_sound_pcm(const short *samples, u32 frames, u32 rate, u32 channels) {
    const u32 most = XO_SOUND_GRANULE / 4u;
    if (frames > XO_PCM_MOST) return 0;
    if (!frames) {                              /* The end: the last piece, completed with silence. */
        if (!pcm.filled) return 1;
        if (!xo_sound_room()) return 0;
        for (u32 i = pcm.filled * 4u; i < XO_SOUND_GRANULE; ++i) pcm.block[i] = 0;
        xo_sound_pcm(pcm.block);
        pcm.filled = 0;
        return 1;
    }
    if (!samples || rate < XO_PCM_RATE_LEAST || rate > XO_PCM_RATE_MOST || (channels != 1u && channels != 2u)) return 0;
    if (pcm.w.rate != rate || pcm.w.channels != channels) {
        pcm.w.rate = rate;
        pcm.w.channels = channels;
        pcm.w.sample_bytes = 2;
        pcm.w.frame_bytes = 2u * channels;
        xo_wav_restart(&pcm.w);
    }
    u32 taken = 0;
    for (u32 turns = 0; turns < 128u; ++turns) {        /* Bounded: 48 blocks and 8 pieces at most. */
        if (pcm.filled == most) {
            if (!xo_sound_room()) break;
            xo_sound_pcm(pcm.block);
            pcm.filled = 0;
        }
        if (taken >= frames) break;
        u32 chunk = frames - taken < PCM_STAGE ? frames - taken : PCM_STAGE, used = 0;
        const short *from = samples + taken * channels;
        for (u32 i = 0; i < chunk * channels; ++i) {
            u32 value = (u32)from[i] & 0xffffu;
            pcm.swapped[i * 2u] = (u8)value;
            pcm.swapped[i * 2u + 1u] = (u8)(value >> 8);
        }
        pcm.filled += xo_wav_convert(&pcm.w, pcm.swapped, chunk, &used, pcm.block + pcm.filled * 4u, most - pcm.filled);
        taken += used;
    }
    return taken;
}

static u32 api_sound_waiting(void) {
    return (xo_sound_unplayed() / 4u + pcm.filled) / 48u;      /* 48 frames a millisecond. */
}

/* V1.17.0: the guide button's last order, given once, and whether it waits behind. */
static u32 api_orders(void) {
    if (serving >= XO_PROGRAMS) return 0;
    u32 order = opened[serving].orders;
    opened[serving].orders = XO_ORDER_NONE;
    return order | (opened[serving].state == OPEN_KEPT ? XO_ORDER_BEHIND : 0u);
}

static u32 same_name(const char *a, const char *b) {
    while (*a && *a == *b) ++a, ++b;
    return *a == *b;
}

/* V1.17.0: the document's folder, read as the browser reads it; the sounds
 * LECTEUR.XOA plays, in that order. The document becomes the one `step`
 * from it (none past the ends). The folder is read twice at most, 16
 * entries at a time, 8192 at most. */
static struct xo_fat_entry doc_list[16];

static u32 api_doc_next(int step, char *name, u32 capacity, u32 *where) {
    if (document.source == DOCUMENT_TRACK) return track_next(step, name, capacity, where);      /* V1.79.0. */
    struct xo_fat *fs = name && where && !document.game ? document_volume() : 0;     /* V1.26.0: a game has none. */
    u32 count = 0, current = 0xffffffffu, target, found = 0, dvd = document.vob.parts != 0;
    u32 first_size = dvd ? document.vob.size[0] : document.size;
    if (!fs) return 0;
    for (u32 pass = 0; pass < 2u && !found; ++pass) {
        u32 index = 0, more = 1;
        for (u32 skip = 0; more && skip < 8192u && !found;) {
            u32 got = 0;
            more = 0;
            if (xo_fat_list(fs, document.folder, skip, doc_list, 16u, &got, &more) || !got) break;
            for (u32 i = 0; i < got && !found; ++i) {
                const struct xo_fat_entry *f = &doc_list[i];
                if (f->directory || !(document.video ? xo_files_watchable(f->name) : xo_files_playable(f->name))) continue;
                u32 vset = 0, vpart = 0;                /* V1.40.0: a DVD's other pieces are in its film. */
                if (dvd && xo_vob_name(f->name, &vset, &vpart) && vpart != 1u) continue;
                if (!pass && f->cluster == document.cluster && f->size == first_size && same_name(f->name, document.name))
                    current = index;
                if (pass && index == target) {
                    u32 gset = 0, gpart = 0;            /* V1.40.0: another DVD film, all its pieces. */
                    dvd_next.parts = 0;
                    if (document.video && xo_vob_name(f->name, &gset, &gpart) && gpart)
                        xo_vob_gather(fs, document.folder, gset, gpart, &dvd_next);
                    document_film(f);
                    put(document.name, 0, f->name);
                    found = 1;
                }
                ++index;
            }
            skip += got;
        }
        if (!pass) {
            count = index;
            if (current == 0xffffffffu) return 0;               /* It is no longer there. */
            if ((step < 0 && !current) || (step > 0 && current + 1u >= count)) return 0;
            target = step < 0 ? current - 1u : step > 0 ? current + 1u : current;
        }
    }
    if (!found) return 0;
    where[0] = target + 1u;
    where[1] = count;
    document.place = target + 1u;               /* V1.18.0: said by the guide's panel. */
    document.places = count;
    return api_doc_name(name, capacity);
}

/* ---- V1.32.0 (the user's "il faut pouvoir enregistrer l'etat du jeu quand on le quitte"): services of version
 * 16, for the emulator given a game of the section Jeux (document.game) and no other program: its state and its
 * battery memory, on the key beside the game's console, Games\<its place>\Saves\<its file's name>.sta and .srm
 * (names the kernel makes, xo_games_save_name: the program never names a file), each written whole in place of
 * the one before (xo_disk_key_replace). A state is given back only when the game was started to take it up
 * (document.resume). The journal never names a game. ---- */
static u32 game_files_here(u32 kind) {
    u32 program = serving;
    return program < XO_PROGRAMS && document.game && document.program == program && document.saves
           && kind <= XO_GAME_BATTERY && document.saves_key == xo_usb_storage_generation();      /* V1.83.0. */
}

static u32 api_game_store(u32 kind, u32 data, u32 bytes) {
    char line[XO_NETLOG_WIDTH], folder[XO_FAVORITE_PLACE + 16u], name[XO_FAT_NAME_BYTES];
    if (!game_files_here(kind) || !data || !bytes || bytes > XO_GAME_STORE_MOST) return 1;
    u8 *copy = xo_heap_take(bytes, XO_OWNER_KERNEL);
    if (!copy) return 2;
    const u8 *from = (const u8 *)data;
    for (u32 i = 0; i < bytes; ++i) copy[i] = from[i];      /* The writer reads it back over itself. */
    u32 n = text_in(folder, 0, sizeof(folder), "Games/");
    n = text_in(folder, n, sizeof(folder), document.save_place);
    text_in(folder, n, sizeof(folder), "/Saves");
    xo_games_save_name(document.save_file, kind == XO_GAME_STATE ? ".sta" : ".srm", name, sizeof(name));
    u32 written = 0, start = timebase_low();
    u32 code = xo_disk_key_replace(folder, name, copy, bytes, fatx_stamp(), &written);
    u32 ms = (timebase_low() - start) / (XO_TIMEBASE_HZ / 1000u);
    xo_heap_give(copy);
    n = put(line, 0, kind == XO_GAME_STATE ? "JEUX : ETAT DU JEU " : "JEUX : MEMOIRE DU JEU ");
    n = put(line, n, code ? "NON GARDE, CODE " : "GARDE, ");
    n = put_dec(line, n, code ? code : bytes);
    if (!code) {
        n = put(line, n, " OCTETS EN ");
        n = put_dec(line, n, ms);
        put(line, n, " MS");
    }
    xo_netlog_line(line);
    return code;
}

static u32 api_game_fetch(u32 kind, u32 out, u32 room) {
    u32 problem = 0, cluster = 0, size = 0, done = 0;
    if (!game_files_here(kind) || !out || !room || (kind == XO_GAME_STATE && !document.resume)) return 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    if (!game_kept(fs, document.saves, document.save_file, kind, &cluster, &size) || !size || size > room) return 0;
    if (xo_fat_read(fs, cluster, size, 0, (u8 *)out, size, &done) || done != size) return 0;
    return size;
}

static u32 api_game_store_own(u32 kind, const void *data, u32 bytes) { return api_game_store(kind, (u32)data, bytes); }
static u32 api_game_fetch_own(u32 kind, void *out, u32 room) { return api_game_fetch(kind, (u32)out, room); }

/* V1.25.0: as the table has it, for a program on the kernel's own thread. */
static u32 api_film_show_own(const u32 *points, u32 width, u32 height, u32 pitch, u32 shown_width, u32 shown_height) {
    return api_film_show((u32)points, width, height, pitch, shown_width, shown_height);
}
/* V1.49.0: a program on thread 0 has all rights: its addresses are the machine's (XO_PROGRAMS says so). */
static u32 api_chip_shader_own(const void *shader, u32 bytes, u32 kind, const u32 *format, u32 elements) {
    return api_chip_shader((u32)shader, bytes, kind, (u32)format, elements, XO_PROGRAMS);
}
static u32 api_chip_run_own(const u32 *list, u32 words) { return api_chip_run((u32)list, words, XO_PROGRAMS); }

static struct xo_api api = {
    XO_API_VERSION, 0, 0, api_clear, xo_console_goto, xo_console_color, xo_console_puts,
    xo_console_dec, xo_console_hex, api_pad, api_sleep_ms, api_uptime_ms, api_file_read,
    0, 0, api_gfx_start, api_gfx_fill, api_gfx_blit, api_gfx_text, api_gfx_show, api_gfx_end,
    api_sound_note, xo_sound_stop, api_image_load, api_save_read, api_save_write,
    api_memory_take, api_memory_give,
    api_g3d_start, api_g3d_mesh, api_g3d_draw, api_g3d_show, api_g3d_end,
    0, no_task_start, no_task, no_task, api_player_pad, api_mouse,
    api_doc_name, api_doc_read, api_sound_pcm, api_sound_waiting, api_orders, api_doc_next,
    api_net_open, api_net_state, api_net_send, api_net_receive, api_net_close, api_net_random, api_clock_utc,
    api_film_show_own, api_game_store_own, api_game_fetch_own, api_doc_size_far, api_doc_read_far,
    api_chip_start, api_chip_shader_own, api_chip_run_own, api_chip_end, api_pad_rumble,
    api_update_begin, api_update_part, api_update_check, api_update_install,     /* V1.87.0. */
    api_net_ask_open, api_program_behind                                        /* V1.87.2, V1.88.0. */
};

/* ---- a program on another processor thread (docs/COEURS.md) ----
 * The program's code runs on a helper thread. It is given `remote_api`:
 * the same services, but each one only sends a request to thread 0 and
 * waits. Thread 0 carries the request out with the real service above, so
 * the screen, USB, sound and the key are still touched by thread 0 alone.
 * Addresses in a request point into the program's memory, which the
 * program does not touch while it waits. */
enum {
    CALL_CLEAR = 1, CALL_LOCATE, CALL_COLOR, CALL_PUTS, CALL_DEC, CALL_HEX, CALL_PAD, CALL_SLEEP,
    CALL_UPTIME, CALL_FILE_READ, CALL_GFX_START, CALL_GFX_FILL, CALL_GFX_BLIT, CALL_GFX_TEXT,
    CALL_GFX_PRESENT, CALL_GFX_END, CALL_NOTE, CALL_SOUND_STOP, CALL_IMAGE_LOAD, CALL_SAVE_READ,
    CALL_SAVE_WRITE, CALL_MEMORY_TAKE, CALL_MEMORY_GIVE, CALL_G3D_START, CALL_G3D_MESH, CALL_G3D_DRAW,
    CALL_G3D_SHOW, CALL_G3D_END,
    CALL_PLAYER_PAD = XO_REQUEST_PLAYER_PAD, CALL_MOUSE,          /* V1.14.0: as the requests are numbered. */
    CALL_DOC_NAME, CALL_DOC_READ, CALL_SOUND_PCM, CALL_SOUND_WAITING,       /* V1.15.0. */
    CALL_ORDERS, CALL_DOC_NEXT,                                             /* V1.17.0. */
    CALL_NET_OPEN, CALL_NET_STATE, CALL_NET_SEND, CALL_NET_RECEIVE, CALL_NET_CLOSE, CALL_NET_RANDOM,
    CALL_CLOCK,                                                             /* V1.21.0. */
    CALL_FILM_SHOW,                                                         /* V1.25.0. */
    CALL_GAME_STORE, CALL_GAME_FETCH,                                       /* V1.32.0. */
    CALL_DOC_SIZE_FAR, CALL_DOC_READ_FAR,                                   /* V1.40.0. */
    CALL_CHIP_START, CALL_CHIP_SHADER, CALL_CHIP_RUN, CALL_CHIP_END,        /* V1.49.0. */
    CALL_PAD_RUMBLE,                                                        /* V1.85.0. */
    CALL_UPDATE_BEGIN, CALL_UPDATE_PART, CALL_UPDATE_CHECK, CALL_UPDATE_INSTALL,    /* V1.87.0. */
    CALL_NET_ASK_OPEN, CALL_PROGRAM_BEHIND                                  /* V1.87.2, V1.88.0. */
};

/* Runs on the program's thread. No answer means "stop": the program is
 * left at once, on its own thread, as if it had returned. */
ONE_COPY
static u32 relay(u32 call, u32 a, u32 b, u32 c, u32 d, u32 e, u32 f) {
    u32 values[XO_SMP_ASK_VALUES] = {a, b, c, d, e, f}, answer = 0, program = program_of(xo_cpu_thread());
    if (!xo_smp_ask(program, call, values, &answer)) {
        if (programs[program].running) xo_user_exit(0xffffffffu);
        xo_app_abort(0xffffffffu);
    }
    return answer;
}

static void remote_clear(void) { relay(CALL_CLEAR, 0, 0, 0, 0, 0, 0); }
static void remote_locate(u32 row, u32 column) { relay(CALL_LOCATE, row, column, 0, 0, 0, 0); }
static void remote_color(u32 index) { relay(CALL_COLOR, index, 0, 0, 0, 0, 0); }
/* V1.23.4: with how much of it may be read: all of it for a program with all rights (its own word). */
static void remote_puts(const char *text) { relay(CALL_PUTS, (u32)text, 0xffffffffu, 0, 0, 0, 0); }
static void remote_dec(u32 value) { relay(CALL_DEC, value, 0, 0, 0, 0, 0); }
static void remote_hex(u32 value) { relay(CALL_HEX, value, 0, 0, 0, 0, 0); }
static u32 remote_pad(struct xo_pad_state *state) { return relay(CALL_PAD, (u32)state, 0, 0, 0, 0, 0); }
static void remote_sleep(u32 ms) { relay(CALL_SLEEP, ms, 0, 0, 0, 0, 0); }
static u32 remote_uptime(void) { return relay(CALL_UPTIME, 0, 0, 0, 0, 0, 0); }
static u32 remote_file_read(const char *name, u32 offset, void *out, u32 bytes) {
    return relay(CALL_FILE_READ, (u32)name, offset, (u32)out, bytes, 0, 0);
}
static void remote_gfx_start(u32 rgb) { relay(CALL_GFX_START, rgb, 0, 0, 0, 0, 0); }
static void remote_gfx_fill(u32 x, u32 y, u32 w, u32 h, u32 rgb) { relay(CALL_GFX_FILL, x, y, w, h, rgb, 0); }
static void remote_gfx_blit(u32 x, u32 y, u32 w, u32 h, const u32 *rgb) {
    relay(CALL_GFX_BLIT, x, y, w, h, (u32)rgb, 0);
}
static void remote_gfx_text(u32 x, u32 y, u32 scale, u32 rgb, u32 background, const char *text) {
    relay(CALL_GFX_TEXT, x, y, scale, rgb, background, (u32)text);
}
static void remote_gfx_present(void) { relay(CALL_GFX_PRESENT, 0, 0, 0, 0, 0, 0); }
static void remote_gfx_end(void) { relay(CALL_GFX_END, 0, 0, 0, 0, 0, 0); }
static void remote_note(u32 hz, u32 ms, u32 volume) { relay(CALL_NOTE, hz, ms, volume, 0, 0, 0); }
static void remote_sound_stop(void) { relay(CALL_SOUND_STOP, 0, 0, 0, 0, 0, 0); }
static u32 remote_image_load(const char *name, u32 *pixels, u32 capacity, u32 *width, u32 *height) {
    return relay(CALL_IMAGE_LOAD, (u32)name, (u32)pixels, capacity, (u32)width, (u32)height, 0);
}
static u32 remote_save_read(void *out, u32 capacity) { return relay(CALL_SAVE_READ, (u32)out, capacity, 0, 0, 0, 0); }
static u32 remote_save_write(const void *data, u32 bytes) {
    return relay(CALL_SAVE_WRITE, (u32)data, bytes, 0, 0, 0, 0);
}

static void *remote_memory_take(u32 bytes) { return (void *)relay(CALL_MEMORY_TAKE, bytes, 0, 0, 0, 0, 0); }
static void remote_memory_give(void *base) { relay(CALL_MEMORY_GIVE, (u32)base, 0, 0, 0, 0, 0); }
static u32 remote_g3d_start(u32 rgb) { return relay(CALL_G3D_START, rgb, 0, 0, 0, 0, 0); }
static u32 remote_g3d_mesh(const float *vertices, u32 vertex_count, const unsigned short *indices, u32 index_count) {
    return relay(CALL_G3D_MESH, (u32)vertices, vertex_count, (u32)indices, index_count, 0, 0);
}
static u32 remote_g3d_draw(u32 mesh, const float *pose, const float *light) {
    return relay(CALL_G3D_DRAW, mesh, (u32)pose, (u32)light, 0, 0, 0);
}
static u32 remote_g3d_show(void) { return relay(CALL_G3D_SHOW, 0, 0, 0, 0, 0, 0); }
static void remote_g3d_end(void) { relay(CALL_G3D_END, 0, 0, 0, 0, 0, 0); }
static u32 remote_player_pad(u32 player, struct xo_pad_state *state) {
    return relay(CALL_PLAYER_PAD, player, (u32)state, 0, 0, 0, 0);
}
static u32 remote_mouse(struct xo_app_mouse *state) { return relay(CALL_MOUSE, (u32)state, 0, 0, 0, 0, 0); }
static u32 remote_doc_name(char *name, u32 capacity) { return relay(CALL_DOC_NAME, (u32)name, capacity, 0, 0, 0, 0); }
static u32 remote_doc_read(u32 offset, void *out, u32 bytes) {
    return relay(CALL_DOC_READ, offset, (u32)out, bytes, 0, 0, 0);
}
static u32 remote_sound_pcm(const short *samples, u32 frames, u32 rate, u32 channels) {
    return relay(CALL_SOUND_PCM, (u32)samples, frames, rate, channels, 0, 0);
}
static u32 remote_sound_waiting(void) { return relay(CALL_SOUND_WAITING, 0, 0, 0, 0, 0, 0); }
static u32 remote_orders(void) { return relay(CALL_ORDERS, 0, 0, 0, 0, 0, 0); }
static u32 remote_doc_next(int step, char *name, u32 capacity, u32 *where) {
    return relay(CALL_DOC_NEXT, (u32)step, (u32)name, capacity, (u32)where, 0, 0);
}

static u32 remote_net_open(const char *host, u32 port) { return relay(CALL_NET_OPEN, (u32)host, port, 0, 0, 0, 0); }
static u32 remote_net_state(u32 c) { return relay(CALL_NET_STATE, c, 0, 0, 0, 0, 0); }
static u32 remote_net_send(u32 c, const void *data, u32 bytes) {
    return relay(CALL_NET_SEND, c, (u32)data, bytes, 0, 0, 0);
}
static u32 remote_net_receive(u32 c, void *out, u32 capacity) {
    return relay(CALL_NET_RECEIVE, c, (u32)out, capacity, 0, 0, 0);
}
static void remote_net_close(u32 c) { relay(CALL_NET_CLOSE, c, 0, 0, 0, 0, 0); }
static u32 remote_net_random(void *out, u32 bytes) { return relay(CALL_NET_RANDOM, (u32)out, bytes, 0, 0, 0, 0); }
static u32 remote_clock(void) { return relay(CALL_CLOCK, 0, 0, 0, 0, 0, 0); }
static u32 remote_film_show(const u32 *points, u32 width, u32 height, u32 pitch, u32 shown_width, u32 shown_height) {
    return relay(CALL_FILM_SHOW, (u32)points, width, height, pitch, shown_width, shown_height);
}
static u32 remote_game_store(u32 kind, const void *data, u32 bytes) {
    return relay(CALL_GAME_STORE, kind, (u32)data, bytes, 0, 0, 0);
}
static u32 remote_game_fetch(u32 kind, void *out, u32 room) { return relay(CALL_GAME_FETCH, kind, (u32)out, room, 0, 0, 0); }
static u32 remote_doc_size_far(u32 *high) { return relay(CALL_DOC_SIZE_FAR, (u32)high, 0, 0, 0, 0, 0); }
static u32 remote_doc_read_far(u32 low, u32 high, void *out, u32 bytes) {
    return relay(CALL_DOC_READ_FAR, low, high, (u32)out, bytes, 0, 0);
}
static u32 remote_chip_start(u32 rgb) { return relay(CALL_CHIP_START, rgb, 0, 0, 0, 0, 0); }
static u32 remote_chip_shader(const void *shader, u32 bytes, u32 kind, const u32 *format, u32 elements) {
    return relay(CALL_CHIP_SHADER, (u32)shader, bytes, kind, (u32)format, elements, 0);
}
static u32 remote_chip_run(const u32 *list, u32 words) { return relay(CALL_CHIP_RUN, (u32)list, words, 0, 0, 0, 0); }
static void remote_chip_end(void) { relay(CALL_CHIP_END, 0, 0, 0, 0, 0, 0); }
static u32 remote_pad_rumble(u32 player, u32 big, u32 small) { return relay(CALL_PAD_RUMBLE, player, big, small, 0, 0, 0); }
static u32 remote_update_begin(u32 bytes) { return relay(CALL_UPDATE_BEGIN, bytes, 0, 0, 0, 0, 0); }
static u32 remote_update_part(u32 offset, const void *data, u32 bytes) {
    return relay(CALL_UPDATE_PART, offset, (u32)data, bytes, 0, 0, 0);
}
static u32 remote_update_check(char *version, u32 capacity, u32 *total) {
    return relay(CALL_UPDATE_CHECK, (u32)version, capacity, (u32)total, 0, 0, 0);
}
static u32 remote_update_install(u32 *files) { return relay(CALL_UPDATE_INSTALL, (u32)files, 0, 0, 0, 0, 0); }
static u32 remote_net_ask_open(void) { return relay(CALL_NET_ASK_OPEN, 0, 0, 0, 0, 0, 0); }
static u32 remote_program_behind(void) { return relay(CALL_PROGRAM_BEHIND, 0, 0, 0, 0, 0, 0); }

static struct xo_api remote_api = {
    XO_API_VERSION, 0, 0, remote_clear, remote_locate, remote_color, remote_puts,
    remote_dec, remote_hex, remote_pad, remote_sleep, remote_uptime, remote_file_read,
    0, 0, remote_gfx_start, remote_gfx_fill, remote_gfx_blit, remote_gfx_text, remote_gfx_present,
    remote_gfx_end, remote_note, remote_sound_stop, remote_image_load, remote_save_read,
    remote_save_write, remote_memory_take, remote_memory_give,
    remote_g3d_start, remote_g3d_mesh, remote_g3d_draw, remote_g3d_show, remote_g3d_end,
    0, no_task_start, no_task, no_task, remote_player_pad, remote_mouse,
    remote_doc_name, remote_doc_read, remote_sound_pcm, remote_sound_waiting, remote_orders, remote_doc_next,
    remote_net_open, remote_net_state, remote_net_send, remote_net_receive, remote_net_close, remote_net_random,
    remote_clock, remote_film_show, remote_game_store, remote_game_fetch, remote_doc_size_far, remote_doc_read_far,
    remote_chip_start, remote_chip_shader, remote_chip_run, remote_chip_end, remote_pad_rumble,
    remote_update_begin, remote_update_part, remote_update_check, remote_update_install, remote_net_ask_open,
    remote_program_behind
};

/* Runs on thread 0: one request of the program, with the real service. */
static u32 serve(u32 call, const u32 *v) {
    switch (call) {
    case CALL_CLEAR: api_clear(); return 0;
    case CALL_LOCATE: xo_console_goto(v[0], v[1]); return 0;
    case CALL_COLOR: xo_console_color(v[0]); return 0;
    case CALL_PUTS: xo_console_puts_most((const char *)v[0], v[1]); return 0;   /* V1.23.4: never past what was checked. */
    case CALL_DEC: xo_console_dec(v[0]); return 0;
    case CALL_HEX: xo_console_hex(v[0]); return 0;
    case CALL_PAD: return api_pad((struct xo_pad_state *)v[0]);
    case CALL_SLEEP: api_sleep_ms(v[0]); return 0;
    case CALL_UPTIME: return api_uptime_ms();
    case CALL_FILE_READ: return api_file_read((const char *)v[0], v[1], (void *)v[2], v[3]);
    case CALL_GFX_START: api_gfx_start(v[0]); return 0;
    case CALL_GFX_FILL: api_gfx_fill(v[0], v[1], v[2], v[3], v[4]); return 0;
    case CALL_GFX_BLIT: api_gfx_blit(v[0], v[1], v[2], v[3], (const u32 *)v[4]); return 0;
    case CALL_GFX_TEXT: api_gfx_text(v[0], v[1], v[2], v[3], v[4], (const char *)v[5]); return 0;
    case CALL_GFX_PRESENT: api_gfx_show(); return 0;
    case CALL_GFX_END: api_gfx_end(); return 0;
    case CALL_NOTE: api_sound_note(v[0], v[1], v[2]); return 0;
    case CALL_SOUND_STOP: xo_sound_stop(); return 0;
    case CALL_IMAGE_LOAD:
        return api_image_load((const char *)v[0], (u32 *)v[1], v[2], (u32 *)v[3], (u32 *)v[4]);
    case CALL_SAVE_READ: return api_save_read((void *)v[0], v[1]);
    case CALL_SAVE_WRITE: return api_save_write((const void *)v[0], v[1]);
    case CALL_MEMORY_TAKE: return (u32)api_memory_take(v[0]);
    case CALL_MEMORY_GIVE: api_memory_give((void *)v[0]); return 0;
    case CALL_G3D_START: return api_g3d_start(v[0]);
    case CALL_G3D_MESH: return api_g3d_mesh((const float *)v[0], v[1], (const unsigned short *)v[2], v[3]);
    case CALL_G3D_DRAW: return api_g3d_draw(v[0], (const float *)v[1], (const float *)v[2]);
    case CALL_G3D_SHOW: return api_g3d_show();
    case CALL_G3D_END: api_g3d_end(); return 0;
    case CALL_PLAYER_PAD: return api_player_pad(v[0], (struct xo_pad_state *)v[1]);
    case CALL_MOUSE: return api_mouse((struct xo_app_mouse *)v[0]);
    case CALL_DOC_NAME: return api_doc_name((char *)v[0], v[1]);
    case CALL_DOC_READ: return api_doc_read(v[0], (void *)v[1], v[2]);
    case CALL_SOUND_PCM: return api_sound_pcm((const short *)v[0], v[1], v[2], v[3]);
    case CALL_SOUND_WAITING: return api_sound_waiting();
    case CALL_ORDERS: return api_orders();
    case CALL_DOC_NEXT: return api_doc_next((int)v[0], (char *)v[1], v[2], (u32 *)v[3]);
    case CALL_NET_OPEN: return api_net_open((const char *)v[0], v[1]);
    case CALL_NET_STATE: return api_net_state(v[0]);
    case CALL_NET_SEND: return api_net_send(v[0], (const void *)v[1], v[2]);
    case CALL_NET_RECEIVE: return api_net_receive(v[0], (void *)v[1], v[2]);
    case CALL_NET_CLOSE: api_net_close(v[0]); return 0;
    case CALL_NET_RANDOM: return api_net_random((void *)v[0], v[1]);
    case CALL_CLOCK: return api_clock_utc();
    case CALL_FILM_SHOW: return api_film_show(v[0], v[1], v[2], v[3], v[4], v[5]);
    case CALL_GAME_STORE: return api_game_store(v[0], v[1], v[2]);
    case CALL_GAME_FETCH: return api_game_fetch(v[0], v[1], v[2]);
    case CALL_DOC_SIZE_FAR: return api_doc_size_far((u32 *)v[0]);
    case CALL_DOC_READ_FAR: return api_doc_read_far(v[0], v[1], (void *)v[2], v[3]);
    case CALL_CHIP_START: return api_chip_start(v[0]);
    case CALL_CHIP_SHADER: return api_chip_shader(v[0], v[1], v[2], v[3], v[4], serving);
    case CALL_CHIP_RUN: return api_chip_run(v[0], v[1], serving);
    case CALL_CHIP_END: api_chip_end(); return 0;
    case CALL_PAD_RUMBLE: return api_pad_rumble(v[0], v[1], v[2]);
    case CALL_UPDATE_BEGIN: return api_update_begin(v[0]);                  /* V1.87.0. */
    case CALL_UPDATE_PART: return api_update_part(v[0], (const void *)v[1], v[2]);
    case CALL_UPDATE_CHECK: return api_update_check((char *)v[0], v[1], (u32 *)v[2]);
    case CALL_UPDATE_INSTALL: return api_update_install((u32 *)v[0]);
    case CALL_NET_ASK_OPEN: return api_net_ask_open();                      /* V1.87.2. */
    case CALL_PROGRAM_BEHIND: return api_program_behind();                  /* V1.88.0. */
    default: return 0;
    }
}

/* ---- a program without rights (docs/PROTECTION.md, step 3) ----
 * Its requests arrive here, on its own thread, with the kernel's rights
 * and without translation (arch/powerpc/vm_entry.S). Each is checked, then
 * sent to thread 0 as the requests of any program are. An address the
 * program hands over must lie in its own area; it is used where the kernel
 * reaches that area (kernel/user.c, which the PC tests run). A request
 * that does not pass does nothing and answers 0. */
_Static_assert(XO_REQUEST_CLEAR == CALL_CLEAR && XO_REQUEST_LOCATE == CALL_LOCATE && XO_REQUEST_COLOR == CALL_COLOR
               && XO_REQUEST_PUTS == CALL_PUTS && XO_REQUEST_DEC == CALL_DEC && XO_REQUEST_HEX == CALL_HEX
               && XO_REQUEST_PAD == CALL_PAD && XO_REQUEST_SLEEP == CALL_SLEEP
               && XO_REQUEST_UPTIME == CALL_UPTIME && XO_REQUEST_FILE_READ == CALL_FILE_READ
               && XO_REQUEST_GFX_START == CALL_GFX_START && XO_REQUEST_GFX_FILL == CALL_GFX_FILL
               && XO_REQUEST_GFX_BLIT == CALL_GFX_BLIT && XO_REQUEST_GFX_TEXT == CALL_GFX_TEXT
               && XO_REQUEST_GFX_PRESENT == CALL_GFX_PRESENT && XO_REQUEST_GFX_END == CALL_GFX_END
               && XO_REQUEST_NOTE == CALL_NOTE && XO_REQUEST_SOUND_STOP == CALL_SOUND_STOP
               && XO_REQUEST_IMAGE_LOAD == CALL_IMAGE_LOAD && XO_REQUEST_SAVE_READ == CALL_SAVE_READ
               && XO_REQUEST_SAVE_WRITE == CALL_SAVE_WRITE && XO_REQUEST_MEMORY_TAKE == CALL_MEMORY_TAKE
               && XO_REQUEST_MEMORY_GIVE == CALL_MEMORY_GIVE && XO_REQUEST_G3D_START == CALL_G3D_START
               && XO_REQUEST_G3D_MESH == CALL_G3D_MESH && XO_REQUEST_G3D_DRAW == CALL_G3D_DRAW
               && XO_REQUEST_G3D_SHOW == CALL_G3D_SHOW && XO_REQUEST_G3D_END == CALL_G3D_END
               && XO_REQUEST_PLAYER_PAD == CALL_PLAYER_PAD && XO_REQUEST_MOUSE == CALL_MOUSE
               && XO_REQUEST_DOC_NAME == CALL_DOC_NAME && XO_REQUEST_DOC_READ == CALL_DOC_READ
               && XO_REQUEST_SOUND_PCM == CALL_SOUND_PCM && XO_REQUEST_SOUND_WAITING == CALL_SOUND_WAITING
               && XO_REQUEST_ORDERS == CALL_ORDERS && XO_REQUEST_DOC_NEXT == CALL_DOC_NEXT
               && XO_REQUEST_NET_OPEN == CALL_NET_OPEN && XO_REQUEST_NET_STATE == CALL_NET_STATE
               && XO_REQUEST_NET_SEND == CALL_NET_SEND && XO_REQUEST_NET_RECEIVE == CALL_NET_RECEIVE
               && XO_REQUEST_NET_CLOSE == CALL_NET_CLOSE && XO_REQUEST_NET_RANDOM == CALL_NET_RANDOM
               && XO_REQUEST_CLOCK == CALL_CLOCK && XO_REQUEST_FILM_SHOW == CALL_FILM_SHOW
               && XO_REQUEST_GAME_STORE == CALL_GAME_STORE && XO_REQUEST_GAME_FETCH == CALL_GAME_FETCH
               && XO_REQUEST_DOC_SIZE_FAR == CALL_DOC_SIZE_FAR && XO_REQUEST_DOC_READ_FAR == CALL_DOC_READ_FAR
               && XO_REQUEST_CHIP_START == CALL_CHIP_START && XO_REQUEST_CHIP_SHADER == CALL_CHIP_SHADER
               && XO_REQUEST_CHIP_RUN == CALL_CHIP_RUN && XO_REQUEST_CHIP_END == CALL_CHIP_END
               && XO_REQUEST_PAD_RUMBLE == CALL_PAD_RUMBLE && XO_REQUEST_UPDATE_BEGIN == CALL_UPDATE_BEGIN
               && XO_REQUEST_UPDATE_PART == CALL_UPDATE_PART && XO_REQUEST_UPDATE_CHECK == CALL_UPDATE_CHECK
               && XO_REQUEST_UPDATE_INSTALL == CALL_UPDATE_INSTALL && XO_REQUEST_NET_ASK_OPEN == CALL_NET_ASK_OPEN
               && XO_REQUEST_PROGRAM_BEHIND == CALL_PROGRAM_BEHIND,
               "requests of a program without rights");

u32 xo_user_service(u32 *request) {
    u32 values[XO_SMP_ASK_VALUES], place, address, thread = xo_cpu_thread(), program = program_of(thread);
    /* First of all: a thread asks for its own program only, a task asks
     * for next to nothing, and while one runs nothing that reads the
     * program's memory is served (kernel/team.c). */
    if (!xo_team_may(program, thread, request[0])) return 0;
    switch (request[0]) {
    case XO_REQUEST_EXIT:
        xo_user_exit(xo_user_result(request[1]));       /* Does not come back here. */
        return 0;
    case XO_REQUEST_INFO:
        place = xo_user_memory(program, request[1], 20, 4);
        if (!place) return 0;
        ((u32 *)place)[0] = remote_api.version;
        ((u32 *)place)[1] = remote_api.columns;
        ((u32 *)place)[2] = remote_api.rows;
        ((u32 *)place)[3] = remote_api.width;
        ((u32 *)place)[4] = remote_api.height;
        return 1;
    case XO_REQUEST_TASKS:
        return xo_team_size(program);
    case XO_REQUEST_TASK_START:
        /* Nothing to check: whatever these are, they are only used without rights. */
        return xo_team_start(program, request[1], request[2], request[3]);
    case XO_REQUEST_TASK_DONE:
        return xo_team_state(program, request[1]) == XO_TASK_ENDED;
    case XO_REQUEST_TASK_WAIT:
        /* Interrupts are masked here: the timer cannot end this wait. */
        while (xo_team_state(program, request[1]) == XO_TASK_RUNNING) {
            if (programs[program].stop) xo_user_exit(0xffffffffu);
            xo_smp_pause();
        }
        if (programs[program].stop) xo_user_exit(0xffffffffu);      /* It may have ended on a fault. */
        return xo_team_collect(program, request[1]);
    case XO_REQUEST_TASK_WORK:
        place = xo_user_memory(program, request[1], 8, 4);
        return place ? xo_team_work(program, thread, (u32 *)place) : 0;
    case XO_REQUEST_MEMORY_TAKE:
        /* Full of zeros when it comes back (api_memory_take). */
        if (!xo_user_can_lend(program, request[1])) return 0;
        place = relay(CALL_MEMORY_TAKE, request[1], 0, 0, 0, 0, 0);
        if (!place) return 0;
        address = xo_user_lend(program, place, request[1]);
        if (!address) relay(CALL_MEMORY_GIVE, place, 0, 0, 0, 0, 0);
        return address;
    case XO_REQUEST_MEMORY_GIVE:
        /* Hidden, then forgotten by the processor, and only then given back. */
        place = xo_user_take_back(program, request[1]);
        if (!place) return 0;
        xo_vm_drop();
        return relay(CALL_MEMORY_GIVE, place, 0, 0, 0, 0, 0);
    default:
        if (!xo_user_check(program, request, values)) return 0;
        return relay(request[0], values[0], values[1], values[2], values[3], values[4], values[5]);
    }
}

/* Where each thread of a program without rights is, written by that thread
 * and read by the measures only (user_measures): nothing depends on it. */
enum { USER_NONE, USER_READY, USER_INSIDE, USER_OUT, USER_LEAVING, USER_GONE };
static volatile u32 user_stage[XO_VM_THREADS];
/* And four of its processor's registers, as they were when it got ready. */
static struct { volatile u32 msr, lpcr, hid6, tscr; } user_registers[XO_VM_THREADS];

/* A thread made ready to run code without rights: it is given the table
 * that shows nothing but the program's pages, and the processor is made
 * ready for translation; user_unready puts everything back. The vectors
 * and the program's instructions were written by thread 0: published again
 * for this core. */
static void user_ready(u32 thread, u32 program) {
    u32 high = 0;
    xo_flush_code(xo_app_base(program), XO_APP_END - XO_APP_STACK_BYTES - XO_APP_BASE);
    xo_flush_code(0x300u, 128);
    xo_flush_code(0x400u, 128);
    xo_flush_code(0xc00u, 128);
    xo_user_frames[thread][XO_USER_FAULT_VECTOR] = 0;
    xo_vm_user_table(thread, program);
    xo_vm_save[thread][XO_VM_CODE_MISSES] = xo_vm_save[thread][XO_VM_DATA_MISSES] = 0;
    xo_vm_save[thread][XO_VM_RECENT] = 0;
    xo_vm_save[thread][XO_VM_LIMIT] = 0xffffffffu;      /* Nobody clears the count on this thread. */
    /* Problem state cannot mask interrupts: the controller holds the
     * devices' back from this thread (the write of a thread that goes to
     * sleep), and the kernel's side runs with the rest masked. */
    xo_mmio_write64be(IRQ_CONTROLLER + thread * 0x1000u + IRQ_PRIORITY, 0, IRQ_NONE);
    xo_cpu_hdec_set(0x7fffffffu);
    xo_cpu_irq_off();
    user_registers[thread].msr = xo_cpu_msr(0);
    user_registers[thread].lpcr = xo_cpu_lpcr(0);
    xo_cpu_hid6(&high);                     /* All that is set in it is in its high half. */
    user_registers[thread].hid6 = high;
    user_registers[thread].tscr = xo_cpu_tscr(0);
    xo_cpu_dec_set(XO_IRQ_PERIOD);          /* Its timer looks at its program's `stop` a hundred times a second. */
    xo_vm_setup();
    user_stage[thread] = USER_READY;
}

static void user_unready(u32 thread) {
    user_stage[thread] = USER_LEAVING;
    xo_vm_restore();
    xo_vm_user_table(thread, XO_PROGRAMS);      /* Of no program: it reaches nothing. */
    user_stage[thread] = USER_GONE;
}

/* The tasks of a program without rights (docs/PROTECTION.md, step 6).
 *
 * The two threads of a core may share some of what user_ready sets in the
 * processor, and one must not put it back while the other translates. So:
 * the members are made ready one at a time and before the program's first
 * instruction, its own thread last; nothing is put back before every task
 * has stopped; and then in the reverse order, so that what was found first
 * is what is put back last. libxenon's own startup (startup_from_xell.S)
 * leaves all six threads, the two of each core included, translating with
 * these same settings. */

/* A member's job, from the start of its program to its end. The argument:
 * its number in the team, and 256 times the program's. */
static u32 user_member(void *argument) {
    u32 index = (u32)argument & 0xffu, program = (u32)argument >> 8, thread = xo_cpu_thread(), next;
    struct xo_task task;
    user_ready(thread, program);
    xo_team_ready(program, index);
    while ((next = xo_team_next(program, index, &task)) != XO_TEAM_LEAVE) {
        if (next == XO_TEAM_WAIT) {
            xo_smp_pause();
            continue;
        }
        volatile u32 *top = (volatile u32 *)(programs[program].stacks + (index + 1u) * XO_TASK_STACK_BYTES - 16u);
        for (u32 i = 0; i < 4u; ++i) top[i] = 0;        /* The end of the stack chain. */
        /* Since its last task, the program may have given memory back: what
         * this core remembers of it is forgotten first. */
        xo_vm_drop();
        xo_cpu_hdec_set(0x7fffffffu);
        xo_cpu_dec_set(XO_IRQ_PERIOD);
        user_stage[thread] = USER_INSIDE;
        u32 vector = programs[program].vector;
        u32 result = programs[program].stop ? 0xffffffffu : xo_user_call(task.entry, task.stack, vector);
        user_stage[thread] = USER_OUT;
        u32 fault = result == XO_USER_FAULT || result == XO_USER_INTERRUPTED ? result : 0;
        if (fault) programs[program].stop = 1;  /* The whole program ends, and its other tasks. */
        xo_team_end(program, index, result, fault);
        user_stage[thread] = USER_READY;
    }
    user_unready(thread);
    return 0;
}

/* The job of a program without rights, on its own thread: it runs in
 * problem state, and everything is put back. */
static u32 user_job(void *argument) {
    u32 program = (u32)argument, thread = xo_cpu_thread();
    user_ready(thread, program);
    user_stage[thread] = USER_INSIDE;
    u32 result = xo_user_call(programs[program].entry, XO_APP_USER_SHIFT + XO_APP_END, programs[program].vector);
    user_stage[thread] = USER_OUT;
    /* Its tasks end with it: their timers look at `stop`. Should one
     * not stop, nothing is put back (it may be on this core), and thread 0
     * will find it still running. */
    programs[program].stop = 1;
    for (u32 start = timebase_low(); xo_team_running(program) && timebase_low() - start < XO_TIMEBASE_HZ;) xo_smp_pause();
    if (!xo_team_running(program)) user_unready(thread);
    return result;
}

static u32 thread_free(u32 thread) {
    return (xo_smp_alive() >> thread & 1u) && !(xo_smp_busy() >> thread & 1u);
}

/* Thread 0, before the program starts on thread `own`: the members of one
 * that asks for `tasks`, on the threads of the cores 1 and 2 that are
 * free, the other core first; never on a core where another program has a
 * thread (xo_team_add refuses it). Fewer, or none, when there are not
 * enough threads or no memory for their stacks. Returns 0 when a thread
 * took the job and did not get ready: nothing may then be started. */
static u32 team_open(u32 program, u32 own, u32 tasks) {
    const u32 order[XO_TASKS_MOST] = {(own & ~1u) ^ 6u, own ^ 1u, (own | 1u) ^ 6u};
    u32 stacks = tasks ? (u32)xo_heap_take_above(tasks * XO_TASK_STACK_BYTES, XO_OWNER_OF(program), XO_LEND_BASE) : 0;
    programs[program].stacks = stacks;
    if (!stacks) return 1;
    xo_spread_fill((volatile u32 *)stacks, tasks * XO_TASK_STACK_BYTES / 4u, 0);
    for (u32 i = 0; i < XO_TASKS_MOST && xo_team_size(program) < tasks; ++i) {
        u32 thread = order[i], index = xo_team_size(program);
        if (!thread_free(thread) || xo_team_claimed(thread)) continue;
        if (xo_vm_user_map(program, XO_TASK_STACK(index), stacks + index * XO_TASK_STACK_BYTES, XO_TASK_STACK_BYTES,
                           XO_VM_CACHED)) return 1;
        if (xo_team_add(program, thread) != index) continue;
        if (!xo_smp_run_on(thread, user_member, (void *)(program << 8 | index))) {
            xo_team_remove(program);
            continue;
        }
        for (u32 ms = 0; ms < 1000u && !xo_team_is_ready(program, index); ++ms) xo_delay_ms(1);
        if (!xo_team_is_ready(program, index)) return 0;
    }
    return 1;
}

/* Thread 0, once the program's own thread is done: the members go, the
 * last one first. Returns 0, or the thread that did not stop or go: the
 * program's memory may then still be in use. */
enum { LOST_PROGRAM, LOST_TASK, LOST_MEMBER };
static u32 lost_why;                            /* For the measures: what did not stop. */

static u32 team_close(u32 program) {
    u32 thread, unused = 0, start = timebase_low();
    programs[program].stop = 1;
    lost_why = LOST_TASK;
    while ((thread = xo_team_running(program)) != 0 && timebase_low() - start < 2u * XO_TIMEBASE_HZ) {}
    if (thread) return thread;
    lost_why = LOST_MEMBER;
    for (u32 index = xo_team_size(program); index--;) {
        thread = xo_team_thread(program, index);
        xo_team_leave(program, index);
        if (!xo_smp_wait(thread, &unused, 2000)) return thread;
    }
    return 0;
}

/* Starts a program without rights on a thread of another core than the
 * kernel's and than any other program's: the two threads of a core share
 * what the processor remembers of translations (and thread 0 may be
 * translating the kernel's memory). Returns the thread, or 0 when none of
 * them can be had. The program must have ended before, with user_end. */
static u32 user_start(u32 program, u32 entry, u32 tasks) {
    u32 base = xo_app_base(program), bytes = XO_APP_END - XO_APP_BASE;
    volatile u32 *top = (volatile u32 *)(base + bytes - 16u);
    if (!base || programs[program].running) return 0;
    xo_team_reset(program);
    for (u32 thread = 0; thread < XO_VM_THREADS; ++thread) {
        if (xo_team_claimed(thread)) continue;  /* Another program's: its measures go on. */
        xo_irq_user_reset(thread);
        user_stage[thread] = USER_NONE;
    }
    /* This thread's timer will interrupt the program: the timer's entry
     * must be at its vector, not the report's. */
    if (!irq_active) return 0;
    programs[program].stop = 0;
    programs[program].entry = entry;
    programs[program].vector = xo_app_needs(program) >= XO_API_VECTOR;   /* V1.20.0. */
    xo_user_reset(program);
    if (xo_vm_user_map(program, XO_APP_USER_SHIFT + XO_APP_BASE, base, bytes, XO_VM_CACHED)) return 0;
    for (u32 i = 0; i < 4u; ++i) top[i] = 0;    /* The end of the program's stack chain. */
    if (!programs_open()) {                     /* Another one already needs them. */
        vector_install(0x300u, xo_vm_stub);
        vector_install(0x400u, xo_vm_stub);
        vector_install(0xc00u, xo_user_stub);
    }
    programs[program].running = 1;
    for (u32 thread = 2; thread < XO_SMP_THREADS; ++thread) {
        if (!thread_free(thread) || !xo_team_claim(program, thread)) continue;
        if (!team_open(program, thread, tasks) || !xo_team_main(program, thread)) return 0;
        return xo_smp_run_on(thread, user_job, (void *)program);
    }
    return 0;                                   /* The caller ends with team_close and user_end. */
}

/* Once every thread of the program has gone. The vectors go back to the
 * report when no other program needs them. */
static void user_end(u32 program) {
    programs[program].running = 0;
    if (!programs_open()) {
        vector_install(0xc00u, xo_vector_stub);
        if (!vm_running) {
            vector_install(0x300u, xo_vector_stub);
            vector_install(0x400u, xo_vector_stub);
        }
    }
    xo_user_reset(program);
    xo_team_reset(program);                     /* Its threads can be given to another one. */
}

/* The job: on its own thread, the program from its first instruction to
 * its last. The program's instructions were written by thread 0: they are
 * published again from here, for this core. */
static u32 program_job(void *entry) {
    xo_vm_user_table(xo_cpu_thread(), XO_PROGRAMS);     /* With all rights: it is always the first one. */
    xo_flush_code(XO_APP_BASE, XO_APP_END - XO_APP_STACK_BYTES - XO_APP_BASE);
    return xo_app_call((u32)entry, &remote_api, XO_APP_END);
}

/* Thread 0 while the program runs elsewhere: it answers the program's
 * requests and keeps the kernel going (pad, USB, network, sound) whether
 * the program asks for anything or not. Returns the program's result,
 * 0xffffffff when it was stopped from the pad, or 0xfffffffe when it was
 * asked to stop and did not: its thread is then lost until power-off. */
/* ---- the system panel (docs/LANCEUR.md) ----
 * Guide button while a program runs on its own thread, or while one waits
 * behind the menu: thread 0 stops answering, so the program simply waits
 * at its next request, and shows a panel over the picture. The picture is
 * copied aside first and put back afterwards, so the program finds it as it
 * left it. */
#define XO_ASIDE_BASE (XO_BACK_BASE + XO_BACK_BYTES)

static u32 pad_buttons(void) {
    const struct xo_pad_state *state = effective_pad();
    return (state && state->connected) ? state->buttons & 0xffffu : 0;
}

/* V1.18.0: the time, the Wi-Fi and the temperature, as the interface's
 * bar says them (nothing in the build that has no menu). */
static void panel_status(struct xo_shell_status *s) {
    u8 *bytes = (u8 *)s;
    for (u32 i = 0; i < sizeof(*s); ++i) bytes[i] = 0;
#ifndef XO_CRASH_TEST
    ui_status(s, 1);
#endif
}

/* The panel itself, `p->count` choices, drawn since V1.18.0 by the
 * interface (xo_shell_panel) over the image as it was, the program's or the
 * menu's, put back before each new drawing. Returns the one taken, from 1;
 * 0 when it was closed (B, guide), or when the program on `helper` ended or
 * must stop meanwhile. */
static u32 panel(struct xo_shell_panel *p, u32 helper) {
    u32 words = video.bytes / 4u, was_drawing = ui.on || xo_gfx_active(), choice = 0, chosen = 0, closed = 0, result = 0;
    struct xo_canvas canvas;
    struct xo_shell_status status;
    if (!display || !hidden_image() || !p || !p->count) return 0;
    u32 count = p->count < XO_SHELL_PANEL_CHOICES ? p->count : XO_SHELL_PANEL_CHOICES;
    if ((chip_ui.on && !chip_ui.lost && !ui.app) || film.on) {
        /* The chip drew the menu into the image shown: the hidden one follows first (as ui_goodbye).
         * V1.25.0: a film's picture too. */
        xo_dma_sync((const void *)video.base, video.bytes);
        xo_spread_copy((volatile u32 *)XO_BACK_BASE, (const u32 *)video.base, words);
    }
    if (was_drawing) {
        xo_spread_copy((volatile u32 *)XO_ASIDE_BASE, (const u32 *)XO_BACK_BASE, words);
    } else {
        /* A program in text: the text screen is frozen and comes back as it was. */
        if (xo_gfx_begin(&video, drawing_target(), video.bytes)) return 0;
        xo_console_hold(1);
    }
    u32 drawable = !xo_canvas_begin(&canvas, &video, drawing_target());
    panel_status(&status);
    u32 previous = 0xffffu;                     /* Buttons held on the way in do not count. */
    u32 owner = ui.app;
    ui.app = 1;                                 /* Nothing else is drawn while the panel is up. */
    for (u32 redraw = 1; !chosen && !closed;) {
        if (redraw) {
            if (was_drawing) xo_spread_copy((volatile u32 *)XO_BACK_BASE, (const u32 *)XO_ASIDE_BASE, words);
            else xo_gfx_clear(0x000b1026u);
            p->chosen = choice;
            if (drawable) xo_shell_panel(&canvas, &status, p);
            xo_gfx_touch_all();
            api_gfx_present();
            redraw = 0;
        }
        step();
        serve_media();                          /* V1.17.0: the music goes on meanwhile. */
        if (loop.app_stop || (helper && xo_smp_done(helper, &result))) break;  /* Four buttons, or it ended. */
        u32 now = pad_buttons(), pressed = now & ~previous;
        previous = now;
        if (pressed & XO_PAD_UP) {
            choice = (choice + count - 1u) % count;
            redraw = 1;
        } else if (pressed & XO_PAD_DOWN) {
            choice = (choice + 1u) % count;
            redraw = 1;
        } else if (pressed & XO_PAD_A) {
            chosen = choice + 1u;
        } else if (pressed & (XO_PAD_B | XO_PAD_GUIDE)) {
            closed = 1;
        }
    }
    ui.app = owner;
    g3d.stale = 1;                              /* The picture a program's triangles carry is put back below. */
    if (was_drawing) {
        xo_spread_copy((volatile u32 *)XO_BACK_BASE, (const u32 *)XO_ASIDE_BASE, words);
        xo_gfx_touch_all();
        api_gfx_present();
    } else {
        xo_gfx_stop();
        xo_console_hold(0);
        publish();
    }
    /* The button that closed the panel must not reach the program. */
    for (u32 start = loop.uptime_ms; pad_buttons() && loop.uptime_ms - start < 2000u;) step();
    return chosen;
}

/* ---- what each thread of a program without rights was doing ----
 * Added after the trial of M63, where a task without end was not stopped
 * and nothing told why (docs/VALIDATION.md). Nothing here decides
 * anything: the numbers go to the journal, and to the screen when a thread
 * is lost. The steps: 1 ready, 2 in the program, 3 out of it, 4 leaving,
 * 5 gone. "Inside": whether the thread's frame still holds the kernel's
 * stack. "Timer": interrupts taken while it ran the program; "stops": how
 * many of them left it; "at": where the last one was taken. */
struct user_sample { u32 stage, inside, ticks, left, at, code, data; };

static void user_take(u32 thread, struct user_sample *s) {
    s->stage = user_stage[thread];
    s->inside = xo_user_frames[thread][0] != 0;
    s->ticks = xo_irq_user_ticks(thread);
    s->left = xo_irq_user_left(thread);
    s->at = xo_irq_user_at(thread);
    s->code = xo_vm_save[thread][XO_VM_CODE_MISSES];
    s->data = xo_vm_save[thread][XO_VM_DATA_MISSES];
}

/* At the end of every such program, in the journal. */
static void user_measures(u32 program) {
    static u32 told;                            /* The registers: once for each thread. */
    struct user_sample s;
    char line[XO_NETLOG_WIDTH];
    for (u32 thread = 2; thread < XO_SMP_THREADS; ++thread) {
        user_take(thread, &s);
        if (s.stage == USER_NONE || xo_team_claimed(thread) != program + 1u) continue;
        u32 n = put(line, 0, "MESURE : FIL ");
        n = put_dec(line, n, thread);
        n = put(line, n, " ETAPE ");
        n = put_dec(line, n, s.stage);
        n = put(line, n, " DEDANS ");
        n = put_dec(line, n, s.inside);
        n = put(line, n, " MINUTERIE ");
        n = put_dec(line, n, s.ticks);
        n = put(line, n, " ARRETS ");
        put_dec(line, n, s.left);
        xo_netlog_line(line);
        n = put(line, 0, "MESURE : FIL ");
        n = put_dec(line, n, thread);
        n = put(line, n, " CODE ");
        n = put_dec(line, n, s.code);
        n = put(line, n, " DONNEES ");
        n = put_dec(line, n, s.data);
        n = put(line, n, " EN ");
        put_hex(line, n, s.at, 8);
        xo_netlog_line(line);
        if (told >> thread & 1u) continue;
        told |= 1u << thread;
        n = put(line, 0, "MESURE : FIL ");
        n = put_dec(line, n, thread);
        n = put(line, n, " MSR ");
        n = put_hex(line, n, user_registers[thread].msr, 8);
        n = put(line, n, " LPCR ");
        n = put_hex(line, n, user_registers[thread].lpcr, 8);
        n = put(line, n, " HID6 ");
        n = put_hex(line, n, user_registers[thread].hid6, 8);
        n = put(line, n, " TSCR ");
        put_hex(line, n, user_registers[thread].tscr, 8);
        xo_netlog_line(line);
    }
}

/* Two numbers on the screen, 100 ms apart. */
static void user_pair(const char *what, u32 before, u32 after) {
    xo_console_puts(what);
    xo_console_dec(before);
    xo_console_putc(' ');
    xo_console_dec(after);
}

/* When one is lost: twice, 100 ms apart, on the screen. Each line printed
 * there goes to the journal too. */
static void user_lost_measures(u32 program) {
    struct user_sample first[XO_SMP_THREADS], second;
    for (u32 thread = 2; thread < XO_SMP_THREADS; ++thread) user_take(thread, &first[thread]);
    xo_delay_ms(100);
    xo_console_puts("MESURES A 100 MS D'ECART (A PRENDRE EN PHOTO) :\n");
    for (u32 thread = 2; thread < XO_SMP_THREADS; ++thread) {
        const struct user_sample *s = &first[thread];
        user_take(thread, &second);
        if (s->stage == USER_NONE || xo_team_claimed(thread) != program + 1u) continue;
        xo_console_puts("FIL ");
        xo_console_dec(thread);
        user_pair(" ETAPE ", s->stage, second.stage);
        user_pair(" DEDANS ", s->inside, second.inside);
        user_pair(" MINUTERIE ", s->ticks, second.ticks);
        user_pair(" ARRETS ", s->left, second.left);
        user_pair("\n  CODE ", s->code, second.code);
        user_pair(" DONNEES ", s->data, second.data);
        xo_console_puts(" EN ");
        console_hex(s->at, 8);
        xo_console_putc(' ');
        console_hex(second.at, 8);
        xo_console_putc('\n');
    }
}

/* What the panel of a program in front offers. */
/* From PANEL_PAUSE on, in the order of the program's orders (XO_ORDER_PAUSE + the distance): V1.88.0's ten
 * seconds further and back after two places that are never chosen (another sound, a game stopped). */
enum { PANEL_RESUME, PANEL_STOP, PANEL_KEEP, PANEL_SWITCH, PANEL_PAUSE, PANEL_NEXT, PANEL_PREVIOUS,
       PANEL_NEW_UNUSED, PANEL_QUIT_UNUSED, PANEL_FORWARD, PANEL_BACKWARD };
_Static_assert(XO_ORDER_PAUSE + (PANEL_FORWARD - PANEL_PAUSE) == XO_ORDER_FORWARD
               && XO_ORDER_PAUSE + (PANEL_BACKWARD - PANEL_PAUSE) == XO_ORDER_BACKWARD, "the panel's orders");

/* V1.17.0: the program holding the document (LECTEUR.XOA). */
/* V1.88.0: RADIO.XOA, the radios of the web: a player too (the guide's orders), without a document. */
static u32 radio_program(u32 program) {
    return program < XO_PROGRAMS && opened[program].state != OPEN_NONE && name_is(opened[program].name, "RADIO.XOA");
}
static u32 media_program(u32 program) { return program < XO_PROGRAMS && ((document.given && document.program == program && !document.game) || radio_program(program)); }
/* V1.88.0 (the user's "avance/retour"): ten seconds further or back, for a song (not a film, not a radio). */
static u32 media_seeks(u32 program) { return media_program(program) && !radio_program(program) && !document.video; }

/* V1.18.0: what the guide's panel says is open: the song and its place in
 * its folder, or the program (in front, or waiting behind the menu). */
LITTLE static void panel_about(struct xo_shell_panel *p, u32 program, u32 behind) {
    u32 n;
    if (media_program(program)) {
        p->icon = XO_ICON_MUSIC;
        n = put(p->label, 0, "En lecture");
        if (document.places) {
            n = put(p->label, n, " \xb7 ");
            n = put_dec(p->label, n, document.place);
            n = put(p->label, n, " / ");
            put_dec(p->label, n, document.places);
        }
        put(p->name, 0, document.name);
        return;
    }
    p->icon = XO_ICON_PROGRAMS;
    if (behind) {
        put(p->label, 0, "En attente derri\xe8re le menu");
    } else {
        n = put(p->label, 0, "Programme ouvert \xb7 fil ");
        n = put_dec(p->label, n, opened[program].helper);
        if (opened[program ^ 1u].state == OPEN_KEPT) put(p->label, n, " \xb7 un autre attend");
    }
    put(p->name, 0, opened[program].name);
}

static void panel_choice(struct xo_shell_panel *p, u32 *means, const char *text, u32 icon, u32 meaning) {
    if (p->count >= XO_SHELL_PANEL_CHOICES) return;
    p->choices[p->count] = text;
    p->icons[p->count] = icon;
    means[p->count++] = meaning;
}

/* A program can wait behind another one if it has no rights, runs on its
 * own thread and does not have the chip drawing its 3D, which nothing could
 * put aside. */
static u32 keepable(u32 program) {
    return program < XO_PROGRAMS && opened[program].protected && opened[program].helper
        && display && ui.on && hidden_image();
}

/* V1.23.0 (the video player's pictures drawn by the chip, the user's "oui pour les deux"): a program sent
 * behind lets go of the chip's 3D first, as its g3d_end would; its g3d_ calls then answer 0 ("3D is over")
 * and it goes on with the gfx_ ones. Its picture is written whole when it comes back. */
static void g3d_let_go(void) {
    if (!g3d.on) return;
    g3d.on = g3d.chip = 0;
    xo_xe_scene_end();
    xo_gfx_touch_all();
}

/* V1.19.0: what the guide's panel calls going to another: a song's, or a film's (VIDEO.XOA). */
static const char *media_next(u32 program) {
    return radio_program(program) ? "Station suivante" : document.video ? "Vid\xe9o suivante" : "Morceau suivant";
}
static const char *media_previous(u32 program) {
    return radio_program(program) ? "Station pr\xe9" "c\xe9" "dente"
         : document.video ? "Vid\xe9o pr\xe9" "c\xe9" "dente" : "Morceau pr\xe9" "c\xe9" "dent";
}

/* V1.27.0 (the user's "la fenetre de fermeture d'une app ne me plait pas ils faudrais plustot une fenetre
 * style popup avec souhaiter vous vraiment quiter cette application, jeux"): "Arrêter" asks first, in the
 * panel's own window: the question, what would be quit, "Non" chosen at first. 1 only for "Oui". */
static u32 quit_confirmed(u32 program, u32 helper) {
    struct xo_shell_panel p;
    u32 means[XO_SHELL_PANEL_CHOICES], game = document.given && document.program == program && document.game;
    u32 media = media_program(program);
    p.count = 0;
    panel_choice(&p, means, game ? "Non, reprendre le jeu" : media ? "Non, garder le lecteur" : "Non, reprendre l'application",
                 XO_ICON_PLAY, 0);
    p.danger = p.count;
    panel_choice(&p, means, game ? "Oui, quitter le jeu" : media ? "Oui, arr\xeater le lecteur" : "Oui, quitter l'application",
                 XO_ICON_POWER, 1);
    p.icon = XO_ICON_QUESTION;                  /* The question on two lines: the small one, then the big one. */
    put(p.label, 0, media ? "Souhaitez-vous vraiment arr\xeater" : "Souhaitez-vous vraiment quitter");
    put(p.name, 0, game ? "ce jeu ?" : media ? "le lecteur ?" : "cette application ?");
    u32 chosen = panel(&p, helper);
    return chosen && means[chosen - 1u];
}

static u32 program_panel(u32 program, u32 helper) {
    struct xo_shell_panel p;
    u32 means[XO_SHELL_PANEL_CHOICES], other = program ^ 1u, media = media_program(program);
    p.count = 0;
    panel_choice(&p, means, media ? "Reprendre le lecteur" : "Reprendre le programme", XO_ICON_PLAY, PANEL_RESUME);
    if (media) {                                /* V1.17.0: the player's own orders. */
        panel_choice(&p, means, "Pause ou reprise", XO_ICON_PAUSE, PANEL_PAUSE);
        panel_choice(&p, means, media_next(program), XO_ICON_NEXT, PANEL_NEXT);
        panel_choice(&p, means, media_previous(program), XO_ICON_PREVIOUS, PANEL_PREVIOUS);
    }
    if (media_seeks(program)) {                 /* V1.88.0. */
        panel_choice(&p, means, "Avancer de 10 s", XO_ICON_NEXT, PANEL_FORWARD);
        panel_choice(&p, means, "Reculer de 10 s", XO_ICON_PREVIOUS, PANEL_BACKWARD);
    }
    if (keepable(program) && opened[other].state == OPEN_KEPT)
        panel_choice(&p, means, "Passer \xe0 l'autre programme", XO_ICON_PROGRAMS, PANEL_SWITCH);
    else if (keepable(program))
        panel_choice(&p, means, "Garder ouvert, revenir au menu", XO_ICON_HOME, PANEL_KEEP);
    p.danger = p.count;
    panel_choice(&p, means, media ? "Arr\xeater le lecteur" : "Arr\xeater le programme", XO_ICON_POWER, PANEL_STOP);
    panel_about(&p, program, 0);
    u32 chosen = panel(&p, helper);
    return chosen ? means[chosen - 1u] : PANEL_RESUME;
}

static void serve_behind(void);

/* `leave`: PANEL_KEEP or PANEL_SWITCH when the user sent it behind, and it
 * did not end; else PANEL_RESUME, and the result is its end. */
/* V1.32.0: an emulator of the section Jeux that knows version 16 keeps its state before it ends. */
static u32 game_keeps(u32 program) {
    return program < XO_PROGRAMS && document.game && document.program == program && xo_app_needs(program) >= 16u;
}

/* V1.82.4: the disc read ahead between the kernel's other work, while its game is in front; what it did said every
 * 10 s when it was asked something (DEMANDES: reads asked; PRETES: copied at once; ATTENDUES: waited for the drive,
 * how long in all and at most; SAUTS: asked where no window was; ENNUIS: runs that failed, read as before). */
static void ahead_turn(void) {
    char line[XO_NETLOG_WIDTH];
    struct xo_disk_ahead c;
    if (!ahead_memory) return;
    xo_disk_ahead_turn(loop.uptime_ms);
    if (loop.uptime_ms - ahead_said_at < 10000u) return;
    ahead_said_at = loop.uptime_ms;
    xo_disk_ahead_counts(&c);
    if (!c.asked) return;
    u32 n = put(line, 0, "DISQUE PS1 : DEMANDES ");
    n = put_dec(line, n, c.asked);
    n = put(line, n, ", PRETES ");
    n = put_dec(line, n, c.ready);
    n = put(line, n, ", ATTENDUES ");
    n = put_dec(line, n, c.waited);
    n = put(line, n, " EN ");
    n = put_dec(line, n, c.waited_ms);
    n = put(line, n, " MS, AU PLUS ");
    n = put_dec(line, n, c.longest_ms);
    n = put(line, n, ", SAUTS ");
    n = put_dec(line, n, c.jumps);
    n = put(line, n, ", ENNUIS ");
    put_dec(line, n, c.troubles);
    xo_netlog_line(line);
}

/* V1.88.0: the program asked to go behind (B in Pulsar and the radio): it goes as "Garder ouvert" sends it. */
static u32 behind_now(u32 program, u32 *leave) {
    if (behind_asked != program + 1u) return 0;
    behind_asked = 0;
    if (loop.app_stop || !keepable(program) || opened[program ^ 1u].state == OPEN_KEPT) return 0;
    g3d_let_go();
    film_let_go();
    xo_netlog_line("PROGRAMME : PASSE DERRIERE LE MENU A SA DEMANDE");
    *leave = PANEL_KEEP;
    return 1;
}

static u32 attend_program(u32 program, u32 helper, u32 *leave) {
    u32 result = 0, served = 0, stopping = 0, stop_since = 0, guide_before = 1, quit_asked = 0, quit_since = 0;
    *leave = PANEL_RESUME;
    for (;;) {
        u32 call = 0, values[XO_SMP_ASK_VALUES];
        if (xo_smp_asked(program, &call, values)) {
            serving = program;
            /* V1.23.2 (the user's "les vidéos doivent être très fluides"; on the console the video player
             * waited 16 ms a picture here, for the screen's blank and the copy): showing the image is
             * answered before it is done. It takes nothing from the program and gives nothing back: only
             * the kernel's two images are read and written. The program goes on meanwhile; whatever it
             * asks next waits, as before, until the image is shown, so the order of its requests and the
             * pace a game takes from the screen stay the same. Answered once: by then the program may
             * already have written its next request, which must not be answered unserved. */
            u32 early = call == CALL_GFX_PRESENT;
            if (early) xo_smp_answer(program, 0);
            /* V1.25.0: a film's picture too, once the chip is the program's: "taken" (1) before it is
             * shown; a refusal after that is told at the next one (film.broken). */
            if (call == CALL_FILM_SHOW && film.on) {
                xo_smp_answer(program, 1);
                early = 1;
            }
            u32 answer = serve(call, values);
            if (!early) xo_smp_answer(program, answer);
            /* A program that never stops asking must not starve the kernel. */
            if (++served % 256u) continue;
        }
        if (xo_smp_done(helper, &result)) return result;
        /* V1.82.8: a picture kept, drawn at the screen's blank. V1.83.1: until the blank comes, thread 0 only
         * answers the program (its sound, its disc) and looks again; drawn then, before the kernel's turn. */
        if (film.pending) {
            if (!film_pending_due()) continue;
            film_pending_show();
        }
        step();
        ahead_turn();                           /* V1.82.4: the disc read ahead, never waiting. */
        serve_behind();                         /* One answer a turn at most for the other one. */
        wifi_retry_in_program();                /* V1.46.0. */
        u32 guide = (pad_buttons() & XO_PAD_GUIDE) != 0;
        if (guide && !guide_before && !loop.app_stop) {
            u32 chosen = program_panel(program, helper);
            if (chosen == PANEL_STOP && quit_confirmed(program, helper)) {                      /* V1.27.0. */
                if (game_keeps(program) && !quit_asked) {   /* V1.32.0: its state kept first, then it ends. */
                    opened[program].orders = XO_ORDER_QUIT;
                    quit_asked = 1;
                    quit_since = loop.uptime_ms;
                    xo_netlog_line("JEUX : LE JEU GARDE SA PARTIE, PUIS FINIT");
                } else {
                    loop.app_stop = 1;
                }
            }
            if (chosen >= PANEL_PAUSE) opened[program].orders = XO_ORDER_PAUSE + (chosen - PANEL_PAUSE);
            if (chosen == PANEL_KEEP || chosen == PANEL_SWITCH) {
                g3d_let_go();                   /* V1.23.0: never behind with the chip. */
                film_let_go();                  /* V1.25.0. */
                *leave = chosen;                /* It goes behind (serve_behind). */
                return 0;
            }
        }
        guide_before = guide;
        if (behind_now(program, leave)) return 0;       /* V1.88.0: it asked to go behind (B). */
        if (quit_asked && !loop.app_stop && loop.uptime_ms - quit_since >= 15000u) {
            xo_netlog_line("JEUX : LE JEU N'A PAS FINI SEUL EN 15 S : ARRETE");
            loop.app_stop = 1;
        }
        if (loop.app_stop) {
            xo_smp_ask_stop(program, 1);
            programs[program].stop = 1;
            /* Three seconds from now. Whether that was noted is kept apart
             * from when: from M29 to M64 the time was noted as "| 1u", so
             * that it was never zero, which on an even millisecond is a
             * moment still to come. The program was then given up at once. */
            if (!stopping) {
                stopping = 1;
                stop_since = loop.uptime_ms;
            } else if (loop.uptime_ms - stop_since >= 3000u) {
                if (xo_smp_done(helper, &result)) return result;        /* It ended during this turn. */
                loop.app_lost = helper;
                lost_why = LOST_PROGRAM;
                return 0xfffffffeu;
            }
        }
    }
}

/* Loads the program chosen in the file browser and runs it to its end. */
/* A program that asks for all rights, or one built before M59: the user is
 * told what that means and must say yes with a fresh press. */
static u32 all_rights_accepted(void) {
    u32 held = 0xffffu, pressed = 0;            /* Buttons held on the way in do not count. */
    /* V1.82.6 (the user's "il ne veut pas démarrer", 18 December 2026: a program with all rights launched from the
     * Arc, its movements on, stayed behind its launch's picture: the question was under it, drawn as the menu's
     * page, and the kernel waited for an answer nobody could see): the launch's face goes first, and the page is
     * the program's (its text) before anything is drawn. */
    launch_end();
    loop.app_running = 1;                       /* The menu must not see the pad meanwhile; the text is the page. */
    api_clear();
    xo_console_color(XO_AMBER);
    xo_console_puts("CE PROGRAMME DEMANDE TOUS LES DROITS\n\n");
    xo_console_color(XO_WHITE);
    xo_console_puts("IL N'EST PAS TENU A L'ECART DU NOYAU : IL PEUT LIRE ET ECRIRE\n");
    xo_console_puts("TOUTE LA MEMOIRE ET PARLER AUX APPAREILS.\n");
    xo_console_puts("NE LE LANCE QUE SI TU SAIS D'OU IL VIENT.\n\n");
    xo_console_color(XO_GREY);
    xo_console_puts("A : LE LANCER QUAND MEME     B : ANNULER\n");
    xo_console_color(XO_WHITE);
    publish();
    while (!(pressed & (XO_PAD_A | XO_PAD_B))) {
        step();
        u32 now = pad_buttons();
        pressed = now & ~held;
        held = now;
    }
    loop.app_running = 0;
    return !(pressed & XO_PAD_B);
}

/* ---- a program in front, and one that waits (docs/PROTECTION.md, step 7) ---- */
_Static_assert(XO_PROGRAMS == 2u, "the other program is program ^ 1");
/* A wait (sleep_ms) asked by the one behind: from when it was first seen.
 * It does not hold thread 0, and is answered once its time has come. Only
 * the one behind has one: it is forgotten whenever a program comes in front. */
static struct { u32 noted, since; } behind_sleep[XO_PROGRAMS];

/* A page of the console, rounded so that the picture after it is aligned as the image is. */
#define ASIDE_TEXT_BYTES ((sizeof(struct xo_console_kept) + 127u) & ~127u)

/* The program in front goes behind: its screen is kept in a piece of the
 * distributor's, its sound stops, and the kernel's pages come back. From
 * then on it is answered only for what touches neither the screen, the pad
 * nor the sound (serve_behind); for the rest it waits to be in front again.
 * V1.17.0: the player (the document's) is also answered for its sound
 * (serve_aside), its pad empty and its drawing let go.
 * Returns 0, and nothing changed, when there is no memory for its screen. */
static u32 put_aside(u32 program) {
    u32 drawing = ui.app != 0;
    u32 *aside = xo_heap_take(ASIDE_TEXT_BYTES + (drawing ? video.bytes : 0u), XO_OWNER_KERNEL);
    char line[XO_NETLOG_WIDTH];
    if (!aside) return 0;
    xo_console_keep((struct xo_console_kept *)aside);
    if (drawing) xo_spread_copy((volatile u32 *)(aside + ASIDE_TEXT_BYTES / 4u), (const u32 *)XO_BACK_BASE, video.bytes / 4u);
    opened[program].aside = aside;
    opened[program].drawing = drawing;
    opened[program].state = OPEN_KEPT;
    xo_sound_stop();                            /* Only the one in front is heard. */
    ui.app = 0;
    ui.face = 0;                                /* The kernel's page is drawn again, whole. */
    log_number(line, "PROGRAMME : EN ATTENTE, FIL ", opened[program].helper, "");
    xo_netlog_line(line);
    return 1;
}

/* And back in front, its screen as it left it. A wait it had begun behind
 * ends there: it is not waited again from the start. */
static void bring_back(u32 program) {
    u32 *aside = opened[program].aside, call = 0, values[XO_SMP_ASK_VALUES];
    char line[XO_NETLOG_WIDTH];
    loop.app_running = 1;                       /* Its page, not the menu's. */
    opened[program].state = OPEN_FRONT;
    if (behind_sleep[program].noted && xo_smp_asked(program, &call, values) && call == CALL_SLEEP) xo_smp_answer(program, 0);
    if (aside) {
        xo_console_bring((const struct xo_console_kept *)aside);
        if (opened[program].drawing) {
            xo_spread_copy((volatile u32 *)XO_BACK_BASE, (const u32 *)(aside + ASIDE_TEXT_BYTES / 4u), video.bytes / 4u);
            ui.app = 1;
            xo_gfx_touch_all();
            api_gfx_present();
        }
        xo_heap_give(aside);
        opened[program].aside = 0;
    }
    ui.face = 0;
    publish();
    log_number(line, "PROGRAMME : DE RETOUR DEVANT, FIL ", opened[program].helper, "");
    xo_netlog_line(line);
}

/* Thread 0, once a program has ended, was stopped or was given up: its
 * threads, its memory and its screen go back, unless a thread of it may
 * still run, and the file browser says how it ended. */
static void program_ended(u32 program, u32 result) {
    u32 helper = opened[program].helper, protected = opened[program].protected, at_fault = helper;
    rumble_stop_all();                          /* V1.85.0: no motor left running. */
    xo_update_forget();                         /* V1.87.0: a package not installed is not kept. */
    xo_smp_hold(helper, 0);                     /* V1.23.8: its end is read: its thread is anybody's again. */
    /* Lost, it may still run: what it uses stays as it is. */
    if (protected && helper && result != 0xfffffffeu) {
        u32 thread = team_close(program), code = 0;
        if (thread) {
            opened[program].lost = thread;
            result = 0xfffffffeu;
        } else {
            user_measures(program);
            thread = xo_team_fault(program, &code);
            if (thread && result != XO_USER_FAULT) {        /* A task's fault ended it. */
                at_fault = thread;
                result = code;
            }
            user_end(program);
        }
    }
    loop.app_running = 0;
    xo_sock_close_all(&socks, program + 1u);    /* V1.21.0: its connections let go. */
    /* A stop asked was for this program, and it is over. Left set, it closed
     * the menu's panel at its first turn (seen on the console with M67). */
    loop.app_stop = 0;
    if (opened[program].lost) {
        opened[program].state = OPEN_LOST;
    } else {
        xo_heap_give_all(XO_OWNER_OF(program));         /* What it still held comes back. */
        opened[program].state = OPEN_NONE;
    }
    if (opened[program].aside) xo_heap_give(opened[program].aside);
    opened[program].aside = 0;
    opened[program].save[0] = 0;            /* No program, no save file. */
    u32 media = document.given && document.program == program;
    u32 game = media && document.game;          /* V1.26.0. */
    if (media) document.given = 0;          /* V1.15.0: nor document. */
    if (game) document_forget();
    api_gfx_end();                          /* Whatever the program left behind. */
    xo_sound_stop();
    pcm_reset();
    xenonos_mailbox.stage = 5;
    xo_console_color(XO_WHITE);
    /* Buttons still held when the program ends must be released first. */
    xo_menu_input(0);
    xo_menu_files();                        /* It may have been brought back from another page. */
    /* V1.15.0: the player left as it should: straight back to the list. V1.27.0 (the user's "la fenetre de
     * fermeture d'une app ne me plait pas"): any program that ended by itself, or that the user stopped (once
     * asked, quit_confirmed), goes straight back where it was started: its section, its list, its folder;
     * the page says what went wrong only (a fault, a program lost). Its result goes to the journal. */
    u32 well = result < XO_FILES_WAITING || result == 0xffffffffu;
    if (well) {
        char said[XO_NETLOG_WIDTH];
        u32 n = put(said, 0, "PROGRAMME FINI, RESULTAT ");
        put_hex(said, n, result, 8);
        xo_netlog_line(said);
        if (!game) {
            xo_files_after_picture(0);
            if (xo_files_direct()) xo_menu_sections();
        }
        if (face.frames) xo_shell_note(game ? "Jeu ferm\xe9" : "Application ferm\xe9" "e", XO_ICON_POWER, loop.uptime_ms);
    } else {
        xo_files_resume(opened[program].name, 0, result == 0xfffffffeu ? 0xffffffffu : result);
    }
    if (game && well) xo_menu_game_list_again();    /* V1.26.0: a game left as it should: its list. */
    if (protected && helper && result == XO_USER_FAULT) {
        /* What the program did, as the processor reported it. */
        char line[XO_NETLOG_WIDTH];
        const u32 *fault = xo_user_frames[at_fault];
        u32 vector = fault[XO_USER_FAULT_VECTOR], n;
        xo_console_color(XO_WHITE);
        if (vector == 0x300u) {
            xo_console_puts(fault[XO_USER_FAULT_DSISR] & 0x02000000u ? "IL A VOULU ECRIRE A L'ADRESSE " : "IL A VOULU LIRE A L'ADRESSE ");
            console_hex(fault[XO_USER_FAULT_ADDRESS], 8);
            xo_console_puts(",\nQUI N'EST PAS DANS SA MEMOIRE.\n");
        } else if (vector == 0x400u) {
            xo_console_puts("IL A VOULU EXECUTER DU CODE A L'ADRESSE ");
            console_hex(fault[XO_USER_FAULT_AT], 8);
            xo_console_puts(",\nQUI N'EST PAS DANS SA MEMOIRE.\n");
        } else if (vector == 0x700u && (fault[XO_USER_FAULT_STATE] & 0x00040000u)) {
            xo_console_puts("IL A VOULU EXECUTER UNE INSTRUCTION RESERVEE AU NOYAU.\n");
        } else if (vector == 0xf20u) {
            xo_console_puts("IL A VOULU FAIRE UN CALCUL VECTORIEL, INTERDIT ICI.\n");
        } else {
            xo_console_puts("FAUTE DU PROCESSEUR NUMERO ");
            console_hex(vector, 4);
            xo_console_puts(".\n");
        }
        xo_console_puts("INSTRUCTION FAUTIVE A L'ADRESSE ");
        console_hex(fault[XO_USER_FAULT_AT], 8);
        xo_console_puts(".\n");
        if (at_fault != helper) {
            xo_console_puts("C'EST UNE DE SES TACHES, SUR LE FIL ");
            xo_console_dec(at_fault);
            xo_console_puts(".\n");
            xo_netlog_line("PROGRAMME : LA FAUTE SUIVANTE EST CELLE D'UNE TACHE");
        }
        xo_console_color(XO_GREEN);
        xo_console_puts("LE NOYAU N'A PAS ETE TOUCHE : LA CONSOLE CONTINUE.\n");
        xo_console_color(XO_WHITE);
        n = put(line, 0, "PROGRAMME : ARRETE POUR UNE FAUTE, VECTEUR ");
        n = put_hex(line, n, vector, 4);
        n = put(line, n, " INSTRUCTION ");
        put_hex(line, n, fault[XO_USER_FAULT_AT], 8);
        xo_netlog_line(line);
        n = put(line, 0, "PROGRAMME : FAUTE, ADRESSE ");
        n = put_hex(line, n, fault[XO_USER_FAULT_ADDRESS], 8);
        n = put(line, n, " DSISR ");
        n = put_hex(line, n, fault[XO_USER_FAULT_DSISR], 8);
        n = put(line, n, " ETAT ");
        put_hex(line, n, fault[XO_USER_FAULT_STATE], 8);
        xo_netlog_line(line);
    }
    if (result == 0xfffffffeu) {
        xo_console_color(XO_AMBER);
        xo_console_puts("LE PROGRAMME NE REPOND PLUS : IL RESTE BLOQUE SUR SON FIL.\n");
        xo_console_puts("SI AUCUN AUTRE NE SE LANCE ENSUITE, ETEINS LA CONSOLE.\n");
        xo_console_color(XO_WHITE);
        char line[XO_NETLOG_WIDTH];
        log_number(line, "PROGRAMME : NE REPOND PLUS, FIL PERDU ", opened[program].lost,
                   lost_why == LOST_PROGRAM ? " (LE PROGRAMME LUI-MEME)"
                   : lost_why == LOST_TASK ? " (UNE TACHE TOURNE ENCORE)" : " (IL NE REND PAS LA MAIN)");
        xo_netlog_line(line);
        if (protected) user_lost_measures(program);
    }
}

/* Thread 0 while a program is in front: until it ends, goes behind, or
 * gives its place to the one that waits. `stop`: it is to be stopped at
 * once, and not answered again (from the panel of the menu). */
static void front(u32 program, u32 stop) {
    for (;;) {
        u32 leave = PANEL_RESUME, other = program ^ 1u;
        opened[program].state = OPEN_FRONT;
        behind_sleep[program].noted = 0;        /* What it waited for behind is over (bring_back). */
        loop.app_running = 1;
        loop.app_stop = stop;
        loop.app_lost = 0;
        serving = program;
        xenonos_mailbox.stage = 6;
        if (stop) {
            xo_smp_ask_stop(program, 1);        /* Before anything it asked is looked at. */
            programs[program].stop = 1;
        }
        loop.app_remote = 1;
        u32 result = attend_program(program, opened[program].helper, &leave);
        loop.app_remote = 0;
        if (result == 0xfffffffeu) opened[program].lost = loop.app_lost;
        if (leave == PANEL_RESUME) {
            program_ended(program, result);
            return;
        }
        if (!put_aside(program)) {
            xo_netlog_line("PROGRAMME : PAS DE MEMOIRE POUR GARDER SON ECRAN, IL RESTE DEVANT");
            continue;
        }
        if (leave == PANEL_SWITCH && opened[other].state == OPEN_KEPT) {
            bring_back(other);
            program = other;
            continue;
        }
        loop.app_running = 0;
        xenonos_mailbox.stage = 5;
        xo_menu_input(0);
        if (radio_program(program)) return;     /* V1.88.0: the radio, opened from Multimédia, back to it. */
        xo_menu_files();
        xo_files_resume(opened[program].name, 0, XO_FILES_WAITING);
        return;
    }
}

/* The program that waits behind the menu, or XO_PROGRAMS. */
static u32 waiting_program(void) {
    u32 program = 0;
    while (program < XO_PROGRAMS && opened[program].state != OPEN_KEPT) ++program;
    return program;
}

/* Part 3 of step 7 (docs/PROTECTION.md): the one that waits is still
 * answered, one request a turn of thread 0 at most, for what touches
 * neither the screen, the pad nor the sound: the time, a wait, its files,
 * its save, its memory. Everything else, a picture to decode included
 * (it holds thread 0 and areas of its own), waits until it is in front. A
 * program stopped from the menu is asked to stop before anything: it is
 * not asked again (xo_smp_asked). */
static u32 behind_may(u32 call) {
    return call == CALL_UPTIME || call == CALL_SLEEP || call == CALL_FILE_READ || call == CALL_SAVE_READ
        || call == CALL_SAVE_WRITE || call == CALL_MEMORY_TAKE || call == CALL_MEMORY_GIVE;
}

/* V1.17.0 (the user's "ok pour tout": the player behind, its music on):
 * the program holding the document is also answered for its sound, its
 * document and its orders, up to eight requests a turn. Its pad says
 * nothing and its drawing is let go, so that it never waits for them; its
 * sound is refused (none taken) while another program is in front. The
 * kernel's own players run outside this loop: it waits meanwhile. */
static u32 media_behind_may(u32 call) {
    return call == CALL_SOUND_PCM || call == CALL_SOUND_WAITING || call == CALL_DOC_NAME || call == CALL_DOC_READ
        || call == CALL_DOC_SIZE_FAR || call == CALL_DOC_READ_FAR                      /* V1.40.0. */
        || call == CALL_DOC_NEXT || call == CALL_ORDERS || call == CALL_PAD || call == CALL_MOUSE
        || (call >= CALL_GFX_START && call <= CALL_GFX_END);
}

/* V1.88.0: the radio behind the menu goes on taking its station: its connections too. */
static u32 radio_behind_may(u32 call) {
    return call == CALL_NET_OPEN || call == CALL_NET_STATE || call == CALL_NET_SEND || call == CALL_NET_RECEIVE
        || call == CALL_NET_CLOSE || call == CALL_NET_RANDOM || call == CALL_CLOCK;
}

/* Another program has the screen (its sound would mix with this one's). */
static u32 other_in_front(u32 program) {
    for (u32 p = 0; p < XO_PROGRAMS; ++p)
        if (p != program && opened[p].state == OPEN_FRONT) return 1;
    return 0;
}

static void serve_aside(u32 program) {
    u32 call = 0, values[XO_SMP_ASK_VALUES];
    if (program >= XO_PROGRAMS) return;
    u32 media = media_program(program);
    for (u32 turn = 0; turn < (media ? 8u : 1u); ++turn) {
        /* V1.25.0: the one behind is never made to wait for a film's picture: "not taken" (the chip was let
         * go when it went behind); it draws with gfx_blit, which is let go too. */
        if (xo_smp_asked(program, &call, values) && call == CALL_FILM_SHOW) {
            xo_smp_answer(program, 0);
            continue;
        }
        if (!xo_smp_asked(program, &call, values)
            || !(behind_may(call) || (media && media_behind_may(call)) || (radio_program(program) && radio_behind_may(call))))
            return;
        if (call == CALL_SLEEP) {
            u32 ms = values[0] > 60000u ? 60000u : values[0];      /* As api_sleep_ms. */
            if (!behind_sleep[program].noted) {
                behind_sleep[program].noted = 1;
                behind_sleep[program].since = loop.uptime_ms;
            }
            if (loop.uptime_ms - behind_sleep[program].since < ms) return;
            behind_sleep[program].noted = 0;
            xo_smp_answer(program, 0);
            continue;
        }
        if (media && (call == CALL_PAD || call == CALL_MOUSE)) {       /* V1.22.0: its mouse too, empty. */
            u8 *state = (u8 *)values[0];
            u32 bytes = call == CALL_PAD ? sizeof(struct xo_pad_state) : sizeof(struct xo_app_mouse);
            for (u32 i = 0; state && i < bytes; ++i) state[i] = 0;
            xo_smp_answer(program, 0);
            continue;
        }
        if ((media && call >= CALL_GFX_START && call <= CALL_GFX_END) || (call == CALL_SOUND_PCM && other_in_front(program))) {
            xo_smp_answer(program, 0);
            continue;
        }
        u32 was = serving;
        serving = program;                      /* Whose memory, files and save. */
        u32 result = serve(call, values);
        serving = was;
        xo_smp_answer(program, result);
    }
}

static void serve_behind(void) { serve_aside(waiting_program()); }

/* V1.17.1: the player behind alone, where the kernel waits outside its
 * turns (a picture read, then prepared by the helper threads): an ordinary
 * program behind keeps its one answer a turn. */
static void serve_player(void) {
    u32 program = waiting_program();
    if (media_program(program)) serve_aside(program);
}

/* V1.17.0: while the guide's panel is up, or a picture is shown: the one
 * behind, and the player in front (its drawing let go, its pad silent). */
static void serve_media(void) {
    serve_behind();
    for (u32 p = 0; p < XO_PROGRAMS; ++p)
        if (opened[p].state == OPEN_FRONT && media_program(p)) serve_aside(p);
}

/* A program given up whose threads came back since: its place is free again. */
static void lost_came_back(void) {
    for (u32 program = 0; program < XO_PROGRAMS; ++program) {
        if (opened[program].state != OPEN_LOST || (xo_smp_busy() >> opened[program].lost & 1u)) continue;
        opened[program].lost = programs[program].running ? team_close(program) : 0;    /* And its tasks? */
        if (opened[program].lost) continue;
        if (programs[program].running) user_end(program);
        xo_heap_give_all(XO_OWNER_OF(program));
        opened[program].state = OPEN_NONE;
        xo_netlog_line("PROGRAMME : UN PROGRAMME BLOQUE A RENDU LA MAIN");
    }
}

/* Loads a program in a free place and runs it, in front: the one chosen in
 * the file browser, or (V1.15.0, `media`) LECTEUR.XOA from the key's root
 * (`source`, `directory`: where it was found) with the document. */
static void run_program(struct xo_fat *fs, const struct xo_fat_entry *file, u32 source, u32 directory, u32 media) {
    u32 entry = 0, program = XO_PROGRAMS, others = 0, alone = 0, waiting = 0;
    const char *name = file ? file->name : "PROGRAMME";
    launch_show(name);                          /* V1.77.0: what is launched takes the screen first; launch_end after. */
    lost_came_back();
    for (u32 p = XO_PROGRAMS; p--;) {
        if (opened[p].state == OPEN_NONE) {
            program = p;                        /* The first free place. */
            continue;
        }
        ++others;
        if (!opened[p].protected) alone = 1;    /* One with all rights is still there. */
        if (opened[p].state == OPEN_KEPT) waiting = 1;
    }
    if (program >= XO_PROGRAMS || alone) {
        /* Its code is still running there: nothing may be loaded. */
        xo_files_resume(name, 1, XO_APP_READ_ERROR);
        xo_console_color(XO_AMBER);
        xo_console_puts(waiting && !alone ? "DEUX PROGRAMMES SONT DEJA OUVERTS.\nBOUTON GUIDE : ARRETER CELUI QUI ATTEND.\n"
                                          : "UN PROGRAMME BLOQUE OCCUPE ENCORE LA MEMOIRE : ETEINS LA CONSOLE.\n");
        xo_console_color(XO_WHITE);
        return;
    }
    /* Nothing of the program before is left for this one to read. */
    xo_spread_fill((volatile u32 *)xo_app_base(program), (XO_APP_END - XO_APP_BASE) / 4u, 0);
    u32 error = (fs && file) ? xo_app_load(fs, file, program, &entry) : XO_APP_READ_ERROR;
    /* One with all rights could reach any memory: it only runs alone. */
    if (!error && entry < XO_APP_USER_SHIFT && others) error = XO_APP_NOT_ALONE;
    if (error) {
        xo_files_resume(name, 1, error);
        return;
    }
    if (entry < XO_APP_USER_SHIFT && !all_rights_accepted()) {
        xo_menu_input(0);
        xo_files_resume(name, 0, 0xfffffffbu);
        return;
    }
    opened[program].helper = opened[program].lost = opened[program].drawing = 0;
    opened[program].aside = 0;
    opened[program].orders = XO_ORDER_NONE;
    opened[program].protected = entry >= XO_APP_USER_SHIFT;
    opened[program].source = source;
    opened[program].generation = xo_usb_storage_generation();
    opened[program].directory = directory;
    put(opened[program].name, 0, name);
    /* A program started from a disc has no save file: nothing can be
     * written there, and its folder number means nothing on the key. */
    if (source != XO_DISK_KEY || xo_save_name(file->name, opened[program].save)) opened[program].save[0] = 0;
    /* The document is that program's, and no other's (V1.15.0). */
    if (document.program == program) document.given = 0;
    if (media) {
        document.program = program;
        document.given = 1;
    }
    pcm_reset();
    /* Nor has one that would be the kernel's: the Wi-Fi networks. */
    if (xo_user_is_kernel_save(opened[program].save)) opened[program].save[0] = 0;
    opened[program].state = OPEN_FRONT;
    api.columns = xo_console_cols();
    api.rows = xo_console_rows();
    api.width = video.width;
    api.height = video.height;
    api_clear();
    publish();
    launch_text_mark();                         /* V1.86.0: its first text ends the launch's face. */
    xenonos_mailbox.stage = 6;
    loop.app_running = 1;
    loop.app_stop = 0;
    serving = program;
    xo_smp_ask_stop(program, 0);
    remote_api.columns = api.columns;
    remote_api.rows = api.rows;
    remote_api.width = api.width;
    remote_api.height = api.height;
    u32 protected = opened[program].protected;
    u32 helper = protected ? user_start(program, entry, xo_app_tasks(program))
                           : xo_smp_run(program_job, (void *)entry), result;
    opened[program].helper = helper;
    if (helper) {
        char line[XO_NETLOG_WIDTH];
        /* V1.23.8 (the review of 7 December 2026): its thread is its own until its end is read
         * (program_ended). One that ended behind the menu left a free thread, given to the next band of
         * the interface, whose result took the place of the program's: a fault went for a plain end. */
        xo_smp_hold(helper, 1);
        log_number(line, protected ? "PROGRAMME : SANS DROITS, LANCE SUR LE FIL " : "PROGRAMME : LANCE SUR LE FIL ", helper, "");
        xo_netlog_line(line);
        if (protected && xo_app_tasks(program)) {
            log_number(line, "PROGRAMME : TACHES POSSIBLES ", xo_team_size(program), "");
            xo_netlog_line(line);
        }
        front(program, 0);
        return;
    }
    if (protected) {
        /* Never with the kernel's rights, nor on the kernel's own core. */
        opened[program].lost = team_close(program);
        if (!opened[program].lost) user_end(program);
        xo_netlog_line("PROGRAMME : SANS DROITS, PAS LANCE (AUCUN FIL LIBRE, OU MINUTERIE ETEINTE)");
        result = 0xfffffffdu;
    } else {
        xo_netlog_line("PROGRAMME : LANCE SUR LE FIL DU NOYAU");
        xo_watch_hold(1);                       /* V1.45.0: the loop does not turn while it runs here: not a stall. */
        result = xo_app_call(entry, &api, XO_APP_END);
        xo_watch_hold(0);
    }
    program_ended(program, result);
}

/* V1.15.0: a sound of the browser (MP3, FLAC, OGG, AIFF) opened with
 * LECTEUR.XOA, the program at the root of the key (docs/LECTEUR.md), which
 * is given it as its document: that file only, read only, wherever it is.
 * The journal does not name it. */
static void open_media(void) {
    u32 problem = 0;
    if (document.game) document_forget();     /* V1.26.0: a game waiting behind has read its own. */
    const struct xo_fat_entry *file = xo_files_selected();
    struct xo_fat *key = xo_disk_volume(&problem);
    struct xo_fat_entry player;
    u32 waiting = waiting_program();
    if (file && !file->directory && waiting < XO_PROGRAMS && radio_program(waiting)) {
        xo_netlog_line("LECTEUR : LA RADIO QUI JOUAIT DERRIERE LE MENU EST ARRETEE");   /* V1.88.0: one sound. */
        front(waiting, 1);
        waiting = waiting_program();
    }
    if (file && !file->directory && document.given && waiting < XO_PROGRAMS && document.program == waiting) {
        if (document.video) {                   /* V1.19.0: VIDEO.XOA waits behind with its film. */
            xo_files_after_picture(XO_FILES_PLAYER_BUSY);
            return;
        }
        /* V1.17.0: the player waiting behind plays this one instead. */
        document.source = xo_disk_source();
        document.generation = document.source == XO_DISK_NAS ? xo_nas_generation(&nas) : xo_usb_storage_generation();
        document.mounts = xo_disk_mounts();
        document.cluster = file->cluster;
        document.vob.parts = 0;                     /* V1.40.0: one file. */
        document.size = file->size;
        document.folder = xo_files_directory();
        document.place = document.places = 0;
        put(document.name, 0, file->name);
        if (document.source == XO_DISK_HARD) xo_disk_hard_forget();   /* V1.17.1: mounted afresh. */
        opened[waiting].orders = XO_ORDER_NEW;
        xo_netlog_line("LECTEUR : UN AUTRE SON EST DONNE AU LECTEUR QUI ATTENDAIT");
        media_played(file, XO_RECENT_MUSIC);    /* V1.77.0: kept for "Reprendre". */
        bring_back(waiting);
        front(waiting, 0);
        return;
    }
    u32 where = 0;                              /* V1.22.0: PULSAR.XOA, in APP or at the root. */
    if (!file || file->directory || !key || xo_app_locate(key, "PULSAR.XOA", &player, &where)) {
        if (file && !file->directory && xo_wav_is(file->name)) {
            play_file();                        /* V1.17.0: a WAV, by the kernel's own player. */
            return;
        }
        xo_netlog_line("LECTEUR : PULSAR.XOA ABSENT DE LA CLE");
        xo_files_after_picture(XO_FILES_NO_PLAYER);
        return;
    }
    document.given = 0;                         /* Given by run_program, to the place it takes. */
    document.source = xo_disk_source();
    document.generation = document.source == XO_DISK_NAS ? xo_nas_generation(&nas) : xo_usb_storage_generation();
    document.mounts = xo_disk_mounts();
    document.cluster = file->cluster;
    document.vob.parts = 0;                     /* V1.40.0: one file. */
    document.size = file->size;
    document.folder = xo_files_directory();
    document.place = document.places = 0;
    put(document.name, 0, file->name);
    if (document.source == XO_DISK_HARD) xo_disk_hard_forget();       /* V1.17.1: mounted afresh. */
    document.video = 0;
    xo_netlog_line("LECTEUR : UN SON EST DONNE A PULSAR.XOA");
    media_played(file, XO_RECENT_MUSIC);        /* V1.77.0: kept for "Reprendre". */
    launch_named(file->name, "Musique", 1);
    run_program(key, &player, XO_DISK_KEY, where, 1);
    launch_end();                               /* V1.77.0. */
}

/* V1.40.0: a DVD's film, read before it is given (its first packs), from the browser's folder. */
static u8 dvd_pack[2048];

/* 0: clear, or not a DVD's; 1: scrambled; 2: its start not read. */
static u32 dvd_check(struct xo_fat *fs, const struct xo_vob *v) {
    for (u32 i = 0; i < 64u; ++i) {
        u32 done = 0;
        if (xo_vob_read(fs, v, i * 2048u, 0, dvd_pack, 2048u, &done) || (!done && !i)) return 2;
        if (done != 2048u) return 0;
        u32 kind = xo_vob_pack(dvd_pack);
        if (kind == XO_VOB_SCRAMBLED) return 1;
        if (kind != XO_VOB_NO_PACKET) return 0;
    }
    return 0;
}

/* The film of `file` in the browser's folder, in dvd_next (no pieces: not a DVD's); 0 when it is refused. */
static u32 dvd_ready(const struct xo_fat_entry *file) {
    u32 problem = 0, set = 0, part = 0;
    struct xo_fat *fs = xo_disk_current(&problem);
    dvd_next.parts = 0;
    if (!fs || !xo_vob_name(file->name, &set, &part) || !part
        || !xo_vob_gather(fs, xo_files_directory(), set, part, &dvd_next))
        return 1;
    u32 check = dvd_check(fs, &dvd_next);
    if (check) {
        xo_netlog_line(check == 1 ? "VIDEO : DVD PROTEGE CONTRE LA COPIE (CSS), NON LU"
                                  : "VIDEO : LE DEBUT DU FILM DU DVD NE SE LIT PAS");
        dvd_next.parts = 0;
        xo_files_after_picture(check == 1 ? XO_FILES_DVD_PROTECTED : XO_FILES_DVD_UNREADABLE);
        return 0;
    }
    char line[XO_NETLOG_WIDTH];
    u32 n = put(line, 0, "VIDEO : UN FILM DE DVD EN ");
    n = put_dec(line, n, dvd_next.parts);
    n = put(line, n, dvd_next.parts == 1u ? " MORCEAU, " : " MORCEAUX, ");
    n = put_dec(line, n, (dvd_next.high << 12) | (dvd_next.low >> 20));
    put(line, n, " MO");
    xo_netlog_line(line);
    return 1;
}

/* V1.19.0: a film of the browser (MP4, MKV, WEBM, AVI, MOV, MPG, TS) opened
 * with VIDEO.XOA, the program at the root of the key (docs/LECTEUR-VIDEO.md),
 * which is given it as its document, as LECTEUR.XOA is given a sound
 * (open_media): that file only, read only, wherever it is. The journal does
 * not name it. While the sound player waits behind with its sound, a film
 * is refused (one document at a time), and the other way round. */
static void open_video(void) {
    u32 problem = 0;
    if (document.game) document_forget();     /* V1.26.0. */
    const struct xo_fat_entry *file = xo_files_selected();
    struct xo_fat *key = xo_disk_volume(&problem);
    struct xo_fat_entry player;
    u32 waiting = waiting_program();
    if (file && !file->directory && waiting < XO_PROGRAMS && radio_program(waiting)) {
        xo_netlog_line("LECTEUR : LA RADIO QUI JOUAIT DERRIERE LE MENU EST ARRETEE");   /* V1.88.0: one sound. */
        front(waiting, 1);
        waiting = waiting_program();
    }
    if (file && !file->directory && document.given && waiting < XO_PROGRAMS && document.program == waiting) {
        if (!document.video) {                  /* LECTEUR.XOA waits behind with its sound. */
            xo_files_after_picture(XO_FILES_PLAYER_BUSY);
            return;
        }
        if (!dvd_ready(file)) return;           /* V1.40.0: a DVD's film, all its pieces, or refused. */
        document.source = xo_disk_source();     /* The video player waiting behind plays this one instead. */
        document.generation = document.source == XO_DISK_NAS ? xo_nas_generation(&nas) : xo_usb_storage_generation();
        document.mounts = xo_disk_mounts();
        document_film(file);
        document.folder = xo_files_directory();
        document.place = document.places = 0;
        put(document.name, 0, file->name);
        if (document.source == XO_DISK_HARD) xo_disk_hard_forget();
        opened[waiting].orders = XO_ORDER_NEW;
        xo_netlog_line("VIDEO : UN AUTRE FILM EST DONNE AU LECTEUR QUI ATTENDAIT");
        media_played(file, XO_RECENT_FILM);     /* V1.77.0: kept for "Reprendre". */
        bring_back(waiting);
        front(waiting, 0);
        return;
    }
    u32 where = 0;                              /* V1.22.0: CINEMA.XOA, in APP or at the root. */
    if (!file || file->directory || !key || xo_app_locate(key, "CINEMA.XOA", &player, &where)) {
        xo_netlog_line("VIDEO : CINEMA.XOA ABSENT DE LA CLE");
        xo_files_after_picture(XO_FILES_NO_VIDEO_PLAYER);
        return;
    }
    if (!dvd_ready(file)) return;               /* V1.40.0: a DVD's film, all its pieces, or refused. */
    document.given = 0;                         /* Given by run_program, to the place it takes. */
    document.source = xo_disk_source();
    document.generation = document.source == XO_DISK_NAS ? xo_nas_generation(&nas) : xo_usb_storage_generation();
    document.mounts = xo_disk_mounts();
    document_film(file);
    document.folder = xo_files_directory();
    document.place = document.places = 0;
    put(document.name, 0, file->name);
    if (document.source == XO_DISK_HARD) xo_disk_hard_forget();
    document.video = 1;
    xo_netlog_line("VIDEO : UN FILM EST DONNE A CINEMA.XOA");
    media_played(file, XO_RECENT_FILM);         /* V1.77.0: kept for "Reprendre". */
    launch_named(file->name, "Film", 1);
    run_program(key, &player, XO_DISK_KEY, where, 1);
    launch_end();                               /* V1.77.0. */
}

/* Guide button in the menu while a program waits: back to it, or stop it. */
static void kept_panel(void) {
    struct xo_shell_panel p;
    u32 means[XO_SHELL_PANEL_CHOICES], program = waiting_program(), result = 0, media;
    if (program >= XO_PROGRAMS) return;
    media = media_program(program);
    p.count = 0;
    panel_choice(&p, means, media ? "Revenir au lecteur" : "Revenir au programme", XO_ICON_PLAY, 1u);
    if (media) {                                /* V1.17.0: the player's, while it plays behind. */
        panel_choice(&p, means, "Pause ou reprise", XO_ICON_PAUSE, 2u);
        panel_choice(&p, means, media_next(program), XO_ICON_NEXT, 3u);
        panel_choice(&p, means, media_previous(program), XO_ICON_PREVIOUS, 4u);
    }
    if (media_seeks(program)) {                 /* V1.88.0 (the user's "avance/retour"). */
        panel_choice(&p, means, "Avancer de 10 s", XO_ICON_NEXT, 7u);           /* XO_ORDER_FORWARD's place. */
        panel_choice(&p, means, "Reculer de 10 s", XO_ICON_PREVIOUS, 8u);
    }
    p.danger = p.count;
    panel_choice(&p, means, media ? "Arr\xeater le lecteur" : "Arr\xeater le programme", XO_ICON_POWER, media ? 5u : 2u);
    panel_about(&p, program, 1);
    /* One that ended meanwhile: straight to how it ended. */
    u32 chosen = xo_smp_done(opened[program].helper, &result) ? 1u : panel(&p, 0);
    if (media && ((chosen >= 2u && chosen <= 4u) || chosen == 7u || chosen == 8u)) {
        opened[program].orders = XO_ORDER_PAUSE + (chosen - 2u);   /* It stays behind. */
        return;
    }
    if (media && chosen == 5u) chosen = 2u;
    if (chosen == 1u) {
        bring_back(program);
        front(program, 0);
    } else if (chosen == 2u && quit_confirmed(program, 0)) {      /* V1.27.0: asked first. */
        front(program, 1);
    }
}

/* ---- the graphics chip, read only (docs/PUCE-GRAPHIQUE.md) ----
 * Where the image shown is, and how often the screen starts a new one:
 * the blank between two images is watched for one second. Nothing is
 * written to the chip. */
/* M111: the screen set up by XenonOS itself, with libxenon's xenos_init
 * (kernel/xenos_init.c), from the chip's page after its question. Never
 * with a program open, never from a press sent by the PC. Since M119 (the
 * user's decision) also once at power-on, before anything is drawn, as
 * XeLL does (kernel_main): video_prepare is the one way in. The journal
 * says what happened, before and after. */
static struct xo_xenos_report video_report;
static struct xo_gpu_screen video_before, video_after;
static u32 video_tried;

static const char *video_said(u32 code) {
    return code == XO_XENOS_OK ? "FAIT"
           : code == XO_XENOS_NO_ANSWER ? "LE CONTROLEUR N'A PAS REPONDU : RIEN ECRIT"
           : code == XO_XENOS_SD ? "CABLE STANDARD : SON MODE EST DANS LA NAND, JAMAIS LUE : RIEN ECRIT"
           : code == XO_XENOS_FLASH ? "CETTE CARTE DEMANDERAIT DE LIRE LA NAND : RIEN ECRIT"
           : code == XO_XENOS_FAILED ? "LIBXENON N'A PAS FINI"
           : code == XO_XENOS_TROUBLE ? "FAIT, AVEC DES INCIDENTS" : "REFUSE";
}

static void video_log_screen(const char *what, const struct xo_gpu_screen *s) {
    char line[XO_NETLOG_WIDTH];
    u32 n = put(line, 0, what);
    n = put_hex(line, n, s->surface, 8);
    n = put(line, n, " ");
    n = put_hex(line, n, s->width, 4);
    n = put(line, n, " ");
    n = put_hex(line, n, s->height, 4);
    n = put(line, n, " ");
    put_hex(line, n, s->pitch, 4);
    xo_netlog_line(line);
}

static u32 video_prepare(void) {
    xo_gpu_screen(&video_before);
    u32 code = xo_xenos_trial(cpu_version(), &video_report);
    xo_gpu_screen(&video_after);
    video_tried = 1;
    return code;
}

static void video_log(u32 code) {
    char line[XO_NETLOG_WIDTH];
    video_log_screen("ECRAN : AVANT, IMAGE ", &video_before);
    u32 n = put(line, 0, "ECRAN : ");
    n = put(line, n, video_said(code));
    if (video_report.mode) {
        n = put(line, n, ", MODE ");
        n = put(line, n, video_report.mode);
    }
    xo_netlog_line(line);
    n = put(line, 0, "ECRAN : CODE ");
    n = put_dec(line, n, code);
    n = put(line, n, ", CABLE ");
    n = put_hex(line, n, video_report.avpack, 2);
    n = put(line, n, ", ANA ");
    n = put_hex(line, n, video_report.dve, 2);
    n = put(line, n, ", PONT ");
    put_hex(line, n, video_report.bridge, 2);
    xo_netlog_line(line);
    n = put(line, 0, "ECRAN : ");
    n = put_dec(line, n, video_report.writes);
    n = put(line, n, " ECRITURES, ");
    n = put_dec(line, n, video_report.messages);
    n = put(line, n, " MESSAGES, ");
    n = put_dec(line, n, video_report.refused);
    n = put(line, n, " REFUSES, ");
    n = put_dec(line, n, video_report.stuck);
    n = put(line, n, " COUPEES, ");
    n = put_dec(line, n, video_report.failed);
    n = put(line, n, " FAUSSES, NAND ");
    put_dec(line, n, video_report.flash);
    xo_netlog_line(line);
    video_log_screen("ECRAN : APRES, IMAGE ", &video_after);
}

/* M119: once xenos_init has set the screen at power-on, the ten registers
 * the entry read (arch/powerpc/video_capture.S) are read again, the same
 * places, in the same order; nothing is written. */
#define SCREEN_REGISTERS 0xec806100u

static void video_read_again(struct xo_video_snapshot *s) {
    s->enable = xo_mmio_read32be(SCREEN_REGISTERS + 0x00u);
    s->control = xo_mmio_read32be(SCREEN_REGISTERS + 0x04u);
    s->base = xo_mmio_read32be(SCREEN_REGISTERS + 0x10u);
    s->pitch = xo_mmio_read32be(SCREEN_REGISTERS + 0x20u);
    s->offset_x = xo_mmio_read32be(SCREEN_REGISTERS + 0x24u);
    s->offset_y = xo_mmio_read32be(SCREEN_REGISTERS + 0x28u);
    s->start_x = xo_mmio_read32be(SCREEN_REGISTERS + 0x2cu);
    s->start_y = xo_mmio_read32be(SCREEN_REGISTERS + 0x30u);
    s->width = xo_mmio_read32be(SCREEN_REGISTERS + 0x34u);
    s->height = xo_mmio_read32be(SCREEN_REGISTERS + 0x38u);
}

/* ---- 3D, step by step (docs/3D.md) ----
 * Decided by the user on 2026-12-01. Each step is started here by a
 * button, never at power-on, and says what came back. X runs the first
 * step not done yet; once all are done, the cube again.
 *   1. The chip's command processor is started as libxenon starts it.
 *   2. It is sent the settings libxenon sends before any drawing.
 *   3. Its own image memory is trained and checked by libxenon's code.
 *   4. It clears the screen: two images of libxenon's cube example with
 *      nothing drawn in them.
 *   5. It draws one triangle of that example's cube.
 *   6. It draws the whole cube, turning: the example's loop, one image for
 *      each image of the screen, for one whole turn of the cube. The cube
 *      carries the kernel's page, read in the hidden image.
 *   7. The same for a program of the key, with its own triangles: see
 *      api_g3d_start and what follows it.
 * Steps 4 to 6 change what is on the screen: the chip writes into the
 * image shown. What it drew stays a few seconds, then the kernel draws its
 * page again. While the cube turns nothing else is served (no pad, no
 * network): it lasts about ten seconds and cannot be cut short.
 * The chip's memory comes from the distributor and is kept until power-off. */
/* The colour the chip clears to: a blue on the screen (red 1E, green 5A,
 * blue A8). The chip stores a colour's bytes red first and the image is
 * read blue first, so the two trade places here (seen on the console with
 * M51, where FF1E5AA8 gave an orange). */
#define XO_DRAW_COLOR 0xffa85a1eu
#define XO_DRAW_SHOWN_MS 4000u
static u8 *xe_block, *edram_block, *draw_block;
static struct xo_xe_report xe_report;
static struct xo_edram_report edram_report;
static struct xo_draw_report draw_report;
static u32 xe_ran, xe_last;                     /* Something was run; what the last run returned. */
static u32 edram_ran;
static u32 draw_ran;                            /* 4, 5 or 6: the step the drawing report is about. */

/* A block of the distributor that starts on a multiple of `align`. */
static u8 *xe_take(u32 bytes, u32 align) {
    u32 piece = (u32)xo_heap_take(bytes + align, XO_OWNER_KERNEL);
    return piece ? (u8 *)((piece + align - 1u) & ~(align - 1u)) : 0;
}

/* The next time the screen ends an image: 0 when the signal does not move. */
static u32 blank_begins(void) {
    u32 start = timebase_low();
    while (xo_gpu_in_blank())
        if (timebase_low() - start > XO_TIMEBASE_HZ / 25u) return 0;
    return xo_gpu_wait_blank(timebase_low, XO_TIMEBASE_HZ / 25u);
}

/* ---- step 7: 3D for a program of the key ----
 * The program asked for it: that is a decision of the user's, who started
 * the program, never of the power-on. The chip is started here if it was
 * not (steps 1 to 3, as the page does them), after a line in the journal.
 * The program's numbers go to kernel/xe_draw.c as they came, as bit
 * patterns: nothing here computes with them. */
static u32 chip_color(u32 rgb) {
    /* The chip stores red first, the image is read blue first. */
    return 0xff000000u | (rgb & 0xffu) << 16 | (rgb & 0xff00u) | (rgb >> 16 & 0xffu);
}

/* The chip shows the kernel's own image: nothing is sent otherwise. */
static u32 chip_shows_ours(struct xo_gpu_screen *shown) {
    xo_gpu_screen(shown);
    return shown->surface == video.base && shown->width == video.width && shown->height == video.height
        && shown->pitch == video.pitch;
}

/* Steps 1 to 3 if they are not done, then step 4 anew with the two shader
 * programs (xo_xe_scene_start): for a program (step 7), and since M127 for
 * the interface's trial. The journal has said why before. */
static u32 chip_scene(const struct xo_gpu_screen *shown, u32 color) {
    u32 code = XO_DRAW_NOT_READY;
    chip_ui.lost = 1;                           /* V1.8.0: the interface's scene is gone with it. */
    for (u32 i = 0; i < 300u; ++i) {            /* The journal leaves before the chip is touched. */
        step();
        xo_delay_ms(1);
    }
    if (!xo_xe_on()) {
        if (!xe_block) xe_block = xe_take(XO_XE_MEMORY_BYTES, XO_XE_MEMORY_ALIGN);
        xe_last = xo_xe_start(xe_block, (u32)xe_block, &xe_report);
        xe_ran = 1;
        edram_ran = 0;
    }
    if (xo_xe_on() && !xo_xe_settled()) {
        xe_last = xo_xe_settings(&xe_report);
        xe_ran = 1;
    }
    if (xo_xe_settled() && !xo_xe_edram_ready()) {
        if (!hardware.gpu) xo_hardware_read(&hardware, cpu_version());
        if (!edram_block) edram_block = xe_take(XO_EDRAM_MEMORY_BYTES, XO_EDRAM_MEMORY_ALIGN);
        xo_xe_edram(hardware.gpu ? edram_block : 0, (u32)edram_block, hardware.gpu, &edram_report);
        edram_ran = 1;
    }
    draw_ran = 0;                               /* What the page reported about steps 4 to 6 is no longer true. */
    if (xo_xe_edram_ready()) {
        if (!draw_block) draw_block = xe_take(XO_DRAW_MEMORY_BYTES, XO_DRAW_MEMORY_ALIGN);
        code = chip_for_program
                   ? xo_xe_chip_start(draw_block, (u32)draw_block, shown, (volatile u32 *)video.base, color, &draw_report)
                   : xo_xe_scene_start(draw_block, (u32)draw_block, shown, (volatile u32 *)video.base, color, &draw_report);
    }
    clock();
    return code;
}

static u32 api_g3d_start(u32 rgb) {
    char line[XO_NETLOG_WIDTH];
    struct xo_gpu_screen shown;
    u32 code, n;
    if (g3d.on || !display || !hidden_image()) return 0;
    film_let_go();                              /* V1.25.0: one user of the chip at a time. */
    if (!chip_shows_ours(&shown)) {
        xo_netlog_line("3D : PROGRAMME, RIEN ENVOYE (IMAGE INATTENDUE)");
        return 0;
    }
    api_gfx_start(rgb);                         /* The image is the program's from here on. */
    if (!xo_gfx_active()) return 0;
    xo_netlog_line(xo_xe_edram_ready() ? "3D : PROGRAMME, LA PUCE EST DEJA EN ROUTE"
                                        : "3D : PROGRAMME, MISE EN ROUTE DE LA PUCE (ETAPES 1 A 3)");
    code = chip_scene(&shown, chip_color(rgb));
    n = put(line, 0, "3D : PROGRAMME, ETAPES ");
    n = put_hex(line, n, xo_xe_on(), 1);
    n = put_hex(line, n, xo_xe_settled(), 1);
    n = put_hex(line, n, xo_xe_edram_ready(), 1);
    n = put(line, n, " RESULTAT ");
    n = put_hex(line, n, code, 2);
    n = put(line, n, " LIGNE ");
    put_hex(line, n, draw_report.line, 8);
    xo_netlog_line(line);
    if (code) return 0;
    g3d.on = 1;
    g3d.color = chip_color(rgb);
    g3d.stale = 1;
    return 1;
}

/* ---- M127 (V1.2.0): the chip for the interface, a trial (docs/3D.md) ----
 * The user's choice ("choisis ce qui est le mieux", after M127 was
 * announced): what the chip can do for the interface, measured before the
 * interface asks it anything. From the Workshop, after its question, never
 * at power-on nor from a press sent by the PC. The chip draws, into the
 * hidden image and with libxenon's code only, the interface's background
 * carried by a square over the whole image (the processor prepares that
 * picture), then a square of a half-transparent red over the middle;
 * points are read back and compared, thirty images are timed, the last
 * one stays three seconds on the screen. Numbers are bit patterns: the
 * kernel computes nothing in floating point here. */
#define CHIP_ONE 0x3f800000u                    /* 1.0 */
#define CHIP_MINUS_ONE 0xbf800000u              /* -1.0 */
#define CHIP_QUARTER 0x3e800000u                /* 0.25 */
#define CHIP_MINUS_QUARTER 0xbe800000u          /* -0.25 */
#define CHIP_EIGHTH 0x3e000000u                 /* 0.125 */
#define CHIP_RED 0x0000ff80u                    /* Red, half transparent (the image's word: blue, green, red, alpha). */
/* libxenon's example's corners: place, normal, tangent, one unused, where in the picture. */
/* A square over the middle (a quarter of the image each way), carrying the
 * picture's top left eighth, where the half-transparent red is. */
static const unsigned short chip_square[6] = {0, 1, 2, 0, 2, 3};
/* Both of the example's matrices left as they are (identity), and its light. */
static const u32 chip_pose[32] = {
    CHIP_ONE, 0, 0, 0, 0, CHIP_ONE, 0, 0, 0, 0, CHIP_ONE, 0, 0, 0, 0, CHIP_ONE,
    CHIP_ONE, 0, 0, 0, 0, CHIP_ONE, 0, 0, 0, 0, CHIP_ONE, 0, 0, 0, 0, CHIP_ONE,
};
static const u32 chip_light[4] = {0, 0, CHIP_MINUS_ONE, 0};

#ifndef XO_CRASH_TEST
/* A point of an image the chip wrote, as memory holds it. */
static u32 chip_point(u32 base, u32 x, u32 y) {
    volatile u32 *at = (volatile u32 *)base + xo_video_offset(x, y, video.pitch);
    xo_dma_sync((const void *)at, 4);
    return *at;
}

/* The largest difference of the three colours of two words. */
static u32 chip_gap(u32 a, u32 b) {
    u32 most = 0;
    for (u32 shift = 8u; shift < 32u; shift += 8u) {
        u32 x = (a >> shift) & 0xffu, y = (b >> shift) & 0xffu, d = x > y ? x - y : y - x;
        if (d > most) most = d;
    }
    return most;
}
#endif

/* ---- V1.24.0 (the user's "Oui commence", 8 December 2026: the video by the chip, step 1) ----
 * A trial of the Workshop, before the video player asks the chip for anything: a film's picture of its
 * own size, enlarged and smoothed by the chip into the image shown, as the interface's background has
 * been at every image since V1.8.0. Only what the interface already sends goes to the chip
 * (xo_xe_scene_picture, xo_xe_scene_draw, xo_xe_scene_show_into: libxenon's code, kernel/xe_draw.c); what
 * is new is the picture: of the screen's size (a 720p film, nothing to enlarge), then 720 x 576 (a row
 * of 736 points for 720 shown, bars beside it). Each is first drawn into the hidden image and read
 * back (its three plain squares, the bars, its three points alone), then shown FILM_TRIAL_IMAGES times
 * with a bar that moves, each image at the screen's blank; the journal says how long the processor
 * took to draw, to empty its cache, and the chip to show. Never at power-on, never from a press sent by
 * the PC, never with a program open. */
#define FILM_TRIAL_IMAGES 250u
static u32 film_quad[48];

/* ---- V1.25.0 (the user's "fais ça en même temps", 8 December 2026: the video by the chip, step 2) ----
 * film_show for programs (services of version 15, include/xo_app.h): a picture of the program's own, in
 * the screen's layout, put on the screen by the chip as the trial above did (1.06 ms an image on the
 * console, against 9 to 10 ms of copying by the processor). Only what the interface already sends goes to
 * the chip. The chip is taken at the first picture (chip_scene: the journal first), only on a console
 * where the interface's own check passed at this power-on (chip_ui.checked: its half point is known);
 * a refusal of the chip ends it for this program (film.broken): it draws with gfx_blit again. Let go
 * when the program goes behind the menu, starts 3D, gives the image back or ends. A picture shown at
 * its own size is not smoothed (seen on the console with V1.24.0: smoothed, it is not sharp to the
 * point); the processor's cache is emptied before the chip reads. */
static void film_let_go(void) {
    film.pending = 0;                           /* V1.82.8: never drawn from a program's memory after it. */
    if (!film.on) return;
    film.on = 0;
    if (film.kept) {                            /* V1.83.1: the pictures kept, and what became of them. */
        char line[XO_NETLOG_WIDTH];
        u32 n = put(line, 0, "VIDEO PAR LA PUCE : ");
        n = put_dec(line, n, film.kept);
        n = put(line, n, " GARDEES, ");
        n = put_dec(line, n, film.images);
        n = put(line, n, " MONTREES, ");
        n = put_dec(line, n, film.dropped);
        n = put(line, n, " SAUTEES, ");
        n = put_dec(line, n, film.late);
        n = put(line, n, " EN RETARD, AU PLUS ");
        n = put_dec(line, n, film.waited_most / (XO_TIMEBASE_HZ / 1000u));
        put(line, n, " MS");
        xo_netlog_line(line);
    }
    xo_xe_scene_picture(0, 0, 0, 0, 0);
    xo_xe_scene_end();
    xo_gfx_touch_all();                         /* The hidden image is no longer what the screen shows. */
}

static u32 film_stop(const char *why, u32 code) {
    char line[XO_NETLOG_WIDTH];
    u32 n = put(line, 0, "VIDEO PAR LA PUCE : ");
    n = put(line, n, why);
    n = put(line, n, ", CODE ");
    n = put_hex(line, n, code, 2);
    n = put(line, n, " LIGNE ");
    n = put_hex(line, n, draw_report.line, 8);
    n = put(line, n, " IMAGES ");
    put_dec(line, n, film.images);
    xo_netlog_line(line);
    film_let_go();
    film.broken = 1;
    return 0;
}

static u32 film_start(void) {
    char line[XO_NETLOG_WIDTH];
    struct xo_gpu_screen shown;
    if (!chip_ui.checked) {
        xo_netlog_line("VIDEO PAR LA PUCE : NON (LA PUCE N'A PAS ETE VERIFIEE POUR L'INTERFACE)");
        film.broken = 1;
        return 0;
    }
    if (!chip_shows_ours(&shown)) {
        xo_netlog_line("VIDEO PAR LA PUCE : RIEN ENVOYE (IMAGE INATTENDUE)");
        film.broken = 1;
        return 0;
    }
    xo_netlog_line(xo_xe_edram_ready() ? "VIDEO PAR LA PUCE : LA PUCE EST DEJA EN ROUTE"
                                        : "VIDEO PAR LA PUCE : MISE EN ROUTE DE LA PUCE (ETAPES 1 A 3)");
    u32 code = chip_scene(&shown, 0xff000000u);
    u32 n = put(line, 0, "VIDEO PAR LA PUCE : DEPART ");
    n = put_hex(line, n, code, 2);
    n = put(line, n, " LIGNE ");
    put_hex(line, n, draw_report.line, 8);
    xo_netlog_line(line);
    film.images = film.mesh = film.shown_width = film.shown_height = 0;
    film.kept = film.dropped = film.late = film.waited_most = 0;          /* V1.83.1. */
    if (code) {
        film.broken = 1;
        return 0;
    }
    film.on = 1;
    return 1;
}

static u32 api_film_show(u32 points, u32 width, u32 height, u32 pitch, u32 shown_width, u32 shown_height) {
    /* V1.26.1 (XNES on the console: 8.6 ms an image to enlarge and copy it): enlarged, not smoothed. */
    u32 sharp = shown_width & XO_FILM_SHARP;
    /* V1.82.7 (the user's "La vitesse d'abord", 18 December 2026: the PlayStation's emulator computes an image in
     * 17 to 22 ms, the screen shows one every 16.7 ms, and each waited for the screen's next blank: two blanks an
     * image, 60 % of the speed): asked for, shown at once; the program's next request no longer waits for it. */
    u32 at_once = shown_width & XO_FILM_NOW;
    shown_width &= ~(XO_FILM_SHARP | XO_FILM_NOW);
    /* V1.72.0 (Réglages › Émulateurs): a game's picture as large and as smooth as the user asked for its console. */
    if (document.game && document.emu && shown_width && shown_height && video.width && video.height) {
        u32 kept_sharp = sharp != 0u;
        xo_emu_picture(xo_menu_emu(document.emu - 1u), width, height, video.width, video.height, &shown_width, &shown_height,
                       &kept_sharp);
        sharp = kept_sharp ? XO_FILM_SHARP : 0u;
    }
    /* Checked again here, whoever asks (a program with all rights too). */
    if (!may_draw() || g3d.on || film.broken || !display || !hidden_image()) return 0;
    if (!points || (points & 0xfffu) || width < 16u || width > 1920u || height < 16u || height > 1088u
        || pitch < width || pitch > 2048u || (pitch & 31u) || !shown_width || !shown_height
        || shown_width > video.width || shown_height > video.height)
        return 0;
    if (!film.on && !film_start()) return 0;
    if (!film.mesh || shown_width != film.shown_width || shown_height != film.shown_height) {
        xo_film_corners(film_quad, shown_width, shown_height, video.width, video.height, chip_ui.shift);
        film.mesh = xo_xe_scene_mesh(film_quad, 4, chip_square, 6);
        film.shown_width = shown_width;
        film.shown_height = shown_height;
        if (!film.mesh) return film_stop("ARRET (PLUS DE PLACE POUR UNE AUTRE TAILLE)", 0xf2u);
        char line[XO_NETLOG_WIDTH];
        u32 n = put(line, 0, "VIDEO PAR LA PUCE : IMAGE ");
        n = put_dec(line, n, width);
        n = put(line, n, "X");
        n = put_dec(line, n, height);
        n = put(line, n, " PAS ");
        n = put_dec(line, n, pitch);
        n = put(line, n, ", MISE A ");
        n = put_dec(line, n, shown_width);
        n = put(line, n, "X");
        n = put_dec(line, n, shown_height);
        put(line, n, shown_width == width && shown_height == height ? ", SANS LISSAGE" : sharp ? ", NETTE" : ", LISSEE");
        xo_netlog_line(line);
    }
    xo_flush_framebuffer(points, pitch * 4u * ((height + 31u) & ~31u));
    u32 smooth = !sharp && (shown_width != width || shown_height != height), code;
    /* V1.82.8: kept, drawn at the screen's next blank. V1.83.1: only for a program on its own thread, which thread
     * 0 attends (attend_program, api_sleep_ms draw it); one on thread 0 has it drawn at the blank here. */
    if (at_once && loop.app_remote) {
        if (film.pending) {
            film.dropped++;
        } else {                                /* V1.83.1: the wait starts with the first one kept. */
            film.kept_at = timebase_low();
            film.kept_blanks = screen_blanks();
        }
        film.kept++;
        film.pending = 1;
        film.points = points;
        film.width = width;
        film.height = height;
        film.pitch = pitch;
        film.smooth = smooth;
        if (document.game) {
            document.emu_seen = 1;
            document.emu_seen_ms = loop.uptime_ms;
        }
        return 1;
    }
    if (present_sync) present_wait();
    if (!xo_xe_scene_picture(points, width, height, pitch, smooth)
        || !xo_xe_scene_draw(film.mesh, chip_pose, chip_light, points))
        code = 0xf1u;
    else
        code = xo_xe_scene_show_into(0xff000000u, (u32)video.base, &draw_report);
    if (code) return film_stop("ARRET", code);
    film.images++;
    if (document.game) {                        /* V1.72.0: the game is on the image: its keys are the user's. */
        document.emu_seen = 1;
        document.emu_seen_ms = loop.uptime_ms;
    }
    return 1;
}

/* V1.82.8: the picture kept (XO_FILM_NOW) drawn at the screen's next blank, as every other picture is, so that it
 * is never seen half written, while the program computes its next picture. */
/* V1.83.1 (the console, 18 December 2026: with V1.82.8 the race went back to 60 %: thread 0 waited here for the
 * blank in one go, and the program's next request, its sound, waited for thread 0: two blanks a picture again):
 * the blank is looked for between the program's requests (film_pending_due, attend_program), and the picture is
 * drawn here when it has come. */
/* V1.83.0: the program draws something else (gfx_present): a picture kept is not drawn over it. */
static void film_pending_drop(void) {
    if (film.pending) film.dropped++;
    film.pending = 0;
}

/* V1.83.1: the screen's blank for the picture kept, looked for without waiting. 1: it is here (in the blank now,
 * or one counted by the screen's interrupt since the first picture was kept), or there is no waiting (switched
 * off, or 40 ms without a blank: a miss, counted as present_wait counts them); 0: still to come. */
static u32 film_pending_due(void) {
    if (!present_sync) return 1;
    u32 now = timebase_low(), waited = now - film.kept_at;
    if (xo_gpu_in_blank() || (screen_served() && screen_blanks() != film.kept_blanks)) {
        present_waits++;
        present_misses = 0;
        present_blank = now;
        if (waited > film.waited_most) film.waited_most = waited;
        return 1;
    }
    if (waited < XO_TIMEBASE_HZ / 25u) return 0;
    film.late++;
    if (++present_misses >= 3u) {
        present_sync = 0;
        present_failed = 1;
        xo_netlog_line("PUCE GRAPHIQUE : RETOUR D'IMAGE INTROUVABLE, ATTENTE ARRETEE");
    }
    return 1;
}

static void film_pending_show(void) {
    u32 code;
    if (!film.pending) return;
    film.pending = 0;
    if (!film.on || !may_draw() || g3d.on || film.broken || !display || !hidden_image() || !film.mesh) return;
    if (!xo_xe_scene_picture(film.points, film.width, film.height, film.pitch, film.smooth)
        || !xo_xe_scene_draw(film.mesh, chip_pose, chip_light, film.points))
        code = 0xf1u;
    else
        code = xo_xe_scene_show_into(0xff000000u, (u32)video.base, &draw_report);
    if (code) {
        film_stop("ARRET", code);
        return;
    }
    film.images++;
}

#ifndef XO_CRASH_TEST
/* ---- V1.8.0: the interface drawn by the chip (the user's decision of 5
 * December 2026: "ok pour tout": the chip started at every power-on, and
 * used for the interface wherever it can be) ----
 * The processor draws the background at half size (a quarter of the
 * points) and the chip enlarges and smooths it; the face (cards, texts,
 * panels, the top bar) is drawn by the processor on a transparent layer,
 * its colours weighed by their transparency, only when it changes; the
 * chip lays it over the background and writes the finished image into the
 * image shown, at the screen's blank: the processor no longer copies it.
 * Only libxenon's code goes to the chip (kernel/xe_draw.c), its two shader
 * programs, the trial's square of M127. At power-on, once the chip is
 * started, known points are drawn and read back, with and without half a
 * point's shift: the interface is the chip's only if they come back right.
 * Any refusal of the chip: the processor draws again, as before; another
 * user of the chip (a program in 3D, the trials) takes it, and it is taken
 * back after, from the main menu. Réglages › Avancé switches it off. */
static u32 chip_ui_quad[48];
static const unsigned short chip_ui_square[6] = {0, 1, 2, 0, 2, 3};

/* The whole image as the example's corners, moved by half a point left and
 * up (shift 1) or not: which of the two lays a picture point on a point of
 * the image is what the check finds. */
static void chip_ui_corners(u32 shift) {
    static const int xs[4] = {-1, -1, 1, 1}, ys[4] = {-1, 1, 1, -1};
    static const u32 us[4] = {0, 0, 1, 1}, vs[4] = {1, 0, 0, 1};
    for (u32 i = 0; i < 4u; ++i) {
        u32 *v = chip_ui_quad + i * 12u;
        v[0] = xo_paint_float(xs[i] * (int)video.width - (shift ? 1 : 0), video.width);
        v[1] = xo_paint_float(ys[i] * (int)video.height + (shift ? 1 : 0), video.height);
        v[2] = v[3] = v[4] = 0;
        v[5] = CHIP_MINUS_ONE;
        v[6] = CHIP_ONE;
        v[7] = v[8] = v[9] = 0;
        v[10] = us[i] ? CHIP_ONE : 0;
        v[11] = vs[i] ? CHIP_ONE : 0;
    }
}

/* ---- V1.63.1: the mouse's pointer, the chip's own object ----
 * A square of ARROW_SIDE points at the image's top left corner, carrying a picture of its own (one tile: the
 * pointer drawn once by kernel/shell.c, the rest of it transparent), and laid by its pose where the pointer is.
 * The corners as chip_ui_corners lays the whole image's. */
#define ARROW_SIDE 32u
static void chip_arrow_corners(u32 *quad, u32 shift) {
    static const u32 right[4] = {0, 0, 1, 1}, low[4] = {1, 0, 0, 1};
    for (u32 i = 0; i < 4u; ++i) {
        u32 *v = quad + i * 12u;
        v[0] = xo_paint_float((right[i] ? 2 * (int)ARROW_SIDE : 0) - (int)video.width - (shift ? 1 : 0), video.width);
        v[1] = xo_paint_float((int)video.height - (low[i] ? 2 * (int)ARROW_SIDE : 0) + (shift ? 1 : 0), video.height);
        v[2] = v[3] = v[4] = 0;
        v[5] = CHIP_MINUS_ONE;
        v[6] = CHIP_ONE;
        v[7] = v[8] = v[9] = 0;
        v[10] = right[i] ? CHIP_ONE : 0;
        v[11] = low[i] ? CHIP_ONE : 0;
    }
}

/* An object `x` points to the right and `y` points down from its place: the example's pose, its place in the
 * last number of the first two rows (the image is two wide and two tall, its top at 1). */
static void arrow_pose(u32 *pose, u32 x, u32 y) {
    for (u32 i = 0; i < 32u; ++i) pose[i] = chip_pose[i];
    pose[3] = xo_paint_float(2 * (int)x, video.width);
    pose[7] = xo_paint_float(-2 * (int)y, video.height);
}

/* The pointer over what the image holds, when it is the chip's (slide.arrow_on). 1 when taken, or not asked. */
static u32 chip_arrow_draw(void) {
    static u32 pose[32];
    if (!slide.arrow_on) return 1;
    arrow_pose(pose, slide.arrow_x, slide.arrow_y);
    return xo_xe_scene_picture((u32)chip_ui.arrow, ARROW_SIDE, ARROW_SIDE, ARROW_SIDE, 0)
           && xo_xe_scene_draw(slide.mesh_arrow, pose, chip_light, (u32)chip_ui.arrow);
}

/* ---- V1.64.0: the image's ground ----
 * The half picture the processor draws, stretched by the chip, as since V1.8.0; or, when a theme gives a picture
 * and the power-on's check passed (chip_ui.scene_on), that picture at the image's own size, laid by its pose
 * (scale and place), and over it the half picture carrying the lights alone. 1 when the chip took it. */
static u32 chip_ground_draw(void) {
    static u32 pose[32];
    if (!chip_ui.scene_on)
        return xo_xe_scene_picture((u32)chip_ui.back, chip_ui.back_width, chip_ui.back_height, chip_ui.back_pitch, 1)
               && xo_xe_scene_draw(chip_ui.mesh, chip_pose, chip_light, (u32)chip_ui.back);
    for (u32 i = 0; i < 32u; ++i) pose[i] = chip_pose[i];
    pose[0] = pose[5] = xo_paint_float(chip_ui.scene_scale_num, (u32)chip_ui.scene_scale_den);
    pose[3] = xo_paint_float(chip_ui.scene_x, GROUND_DEN);
    pose[7] = xo_paint_float(chip_ui.scene_y, GROUND_DEN);
    if (!xo_xe_scene_picture((u32)chip_ui.scene, video.width, video.height, video.pitch, 1)
        || !xo_xe_scene_draw(chip_ui.mesh, pose, chip_light, (u32)chip_ui.scene))
        return 0;
    if (!chip_ui.scene_lights) return 1;
    return xo_xe_scene_blend_over()
           && xo_xe_scene_picture((u32)chip_ui.back, chip_ui.back_width, chip_ui.back_height, chip_ui.back_pitch, 1)
           && xo_xe_scene_draw(chip_ui.mesh, chip_pose, chip_light, (u32)chip_ui.back);
}

/* A theme's picture, `pw` x `ph` words of the image's kind, made the image's size where the chip reads it: each
 * point the mean of four of the picture's around its place. */
static void scene_fill(const u32 *given, u32 pw, u32 ph) {
    for (u32 y = 0; y < video.height; ++y) {
        u32 y0 = (2u * y) * ph / (2u * video.height), y1 = (2u * y + 1u) * ph / (2u * video.height);
        for (u32 x = 0; x < video.width; ++x) {
            u32 x0 = (2u * x) * pw / (2u * video.width), x1 = (2u * x + 1u) * pw / (2u * video.width);
            u32 a = given[y0 * pw + x0], b = given[y0 * pw + x1], c = given[y1 * pw + x0], d = given[y1 * pw + x1];
            u32 word = 0;
            for (u32 shift = 8u; shift < 32u; shift += 8u)
                word |= ((((a >> shift) & 0xffu) + ((b >> shift) & 0xffu) + ((c >> shift) & 0xffu) + ((d >> shift) & 0xffu) + 2u) / 4u) << shift;
            chip_ui.scene[xo_video_offset(x, y, video.pitch)] = word;
        }
    }
    xo_flush_framebuffer((u32)chip_ui.scene, video.bytes);
}

/* Each image of the interface by the chip: is the ground the theme's picture, and where is it now? */
static void ground_turn(u32 now_ms, u32 animated) {
    u32 pw = 0, ph = 0;
    const u32 *given = xo_theme_picture_of(&pw, &ph);
    chip_ui.scene_on = chip_ui.scene_right && chip_ui.scene && given && pw && ph;
    if (!chip_ui.scene_on) return;
    if (chip_ui.scene_sets != xo_theme_sets() + 1u) {       /* Another picture: made the image's size, once. */
        scene_fill(given, pw, ph);
        chip_ui.scene_sets = xo_theme_sets() + 1u;
    }
    u32 moving = animated && xo_theme_value(XO_THEME_DRIFT);
    chip_ui.scene_scale_num = moving ? GROUND_SCALE_NUM : 1;
    chip_ui.scene_scale_den = moving ? GROUND_SCALE_DEN : 1;
    ground_place(now_ms, moving, &chip_ui.scene_x, &chip_ui.scene_y);
    chip_ui.scene_lights = ui_backdrop->style == XO_BACKDROP_BOTH || ui_backdrop->style == XO_BACKDROP_LIGHTS;
}

/* ---- V1.66.0: the chosen card, a layer of its own ----
 * The card chosen now drawn alone on focus.now by the processor (the one before kept on focus.before unless
 * `at_once`: then it is simply there, as after the face was drawn again). */
static void focus_draw(u32 at_once) {
    static struct xo_canvas canvas;
    if (!at_once && focus.shown) {
        u32 *swap = focus.now;
        focus.now = focus.before;
        focus.before = swap;
        focus.bx = focus.x;
        focus.by = focus.y;
        focus.bsize = focus.size;
        focus.btall = focus.tall;
        focus.bgrow = focus.grow;
        focus.before_shown = 1;
    } else {
        focus.before_shown = 0;
    }
    focus.shown = focus.on = 0;
    if (!xo_canvas_begin(&canvas, &video, (volatile u32 *)focus.now)) {
        xo_canvas_layer(&canvas, 1);
        xo_canvas_clear_rows(&canvas, 0, video.height);
        xo_shell_chosen(&canvas);
        focus.shown = xo_shell_apart_card(&focus.x, &focus.y, &focus.size, &focus.tall, &focus.grow);
        xo_flush_framebuffer((u32)focus.now, video.bytes);
    }
    if (!focus.shown) {                         /* No such card after all: the face again, the processor's way. */
        focus.mode = 0;
        focus.blocked = focus.rest + 1u;
        face.pending = 1;
        return;
    }
    if (focus.before_shown) {
        focus.on = focus.fresh = 1;
        focus.count++;
    }
}

static void focus_pose(u32 *pose, int x, int y, int size, int tall, int grow, u32 part) {
    int scale, across, up;
    u32 scale_den, across_den, up_den;
    focus_numbers(video.width, video.height, x, y, size, tall, grow, part, &scale, &scale_den, &across, &across_den, &up, &up_den);
    for (u32 i = 0; i < 32u; ++i) pose[i] = chip_pose[i];
    pose[0] = pose[5] = xo_paint_float(scale, scale_den);
    pose[3] = xo_paint_float(across, across_den);
    pose[7] = xo_paint_float(up, up_den);
}

/* Over the face: the chosen card as it is; or, for FOCUS_MS after another was chosen, the one before shrinking
 * and going out, this one growing and coming through. 1 when the chip took it, or nothing to lay. */
static u32 chip_focus_draw(void) {
    static u32 pose_now[32], pose_before[32], weigh_now[4], weigh_before[4];
    if (!focus.mode || !focus.shown) return 1;
    u32 part = 256u;
    if (focus.on) {
        u32 now = timebase_low();
        if (focus.fresh) {
            focus.fresh = 0;
            focus.start_tb = now - XO_TIMEBASE_HZ / 60u;
            focus.last_tb = 0;
        }
        u32 ms = (now - focus.start_tb) / (XO_TIMEBASE_HZ / 1000u);
        if (ms >= FOCUS_MS) {
            focus.on = 0;
        } else {
            part = focus_eased(ms);
            focus.frames++;
            if (focus.last_tb && now - focus.last_tb > focus.worst_tb) focus.worst_tb = now - focus.last_tb;
            focus.last_tb = now ? now : 1u;
        }
    }
    if (!focus.on) return xo_xe_scene_draw(chip_ui.mesh, chip_pose, chip_light, (u32)focus.now);
    focus_pose(pose_now, focus.x, focus.y, focus.size, focus.tall, focus.grow, part);
    focus_pose(pose_before, focus.bx, focus.by, focus.bsize, focus.btall, focus.bgrow, 256u - part);
    for (u32 i = 0; i < 4u; ++i) {
        weigh_now[i] = xo_paint_float((int)part, 256u);
        weigh_before[i] = xo_paint_float((int)(256u - part), 256u);
    }
    if (!xo_xe_scene_picture((u32)focus.before, video.width, video.height, video.pitch, 1) || !xo_xe_scene_tint(1)) return 0;
    u32 drawn = xo_xe_scene_draw(chip_ui.mesh, pose_before, weigh_before, (u32)focus.before)
                && xo_xe_scene_picture((u32)focus.now, video.width, video.height, video.pitch, 1)
                && xo_xe_scene_draw(chip_ui.mesh, pose_now, weigh_now, (u32)focus.now);
    xo_xe_scene_tint(0);
    xo_xe_scene_picture(0, 0, 0, 0, 0);
    return drawn;
}

/* ---- V1.75.0: the arc (its state is above ui_draw) ---- */
static u32 arc_eased(u32 ms, u32 length) {      /* 0 to 256 along a change: fast, then slow. */
    if (ms >= length) return 256u;
    u32 back = 256u - ms * 256u / length;
    return 256u - back * back * back / 65536u;
}

static int arc_turn_left(void) {                /* What is still to turn, in 256ths of a place. */
    if (!arc.turning) return 0;
    u32 ms = (timebase_low() - arc.turn_tb) / (XO_TIMEBASE_HZ / 1000u);
    if (ms >= ARC_TURN_MS) {
        arc.turning = 0;
        return 0;
    }
    return arc.turn * (int)(256u - arc_eased(ms, ARC_TURN_MS)) / 256;
}

static void arc_colour(u32 *rgb) {              /* The light's colour now: red, green, blue, of 255. */
    u32 part = 256u;
    if (arc.lighting) {
        u32 ms = (timebase_low() - arc.light_tb) / (XO_TIMEBASE_HZ / 1000u);
        if (ms >= ARC_LIGHT_MS) arc.lighting = 0;
        else part = ms * 256u / ARC_LIGHT_MS;
    }
    for (u32 i = 0; i < 3u; ++i) rgb[i] = (arc.from[i] * (256u - part) + arc.to[i] * part) >> 8;
}

static u32 arc_level(void) {                    /* How much the discs are there now, of 256. */
    u32 part = 256u;
    if (arc.levelling) {
        u32 ms = (timebase_low() - arc.level_tb) / (XO_TIMEBASE_HZ / 1000u);
        if (ms >= ARC_LEVEL_MS) arc.levelling = 0;
        else part = ms * 256u / ARC_LEVEL_MS;
    }
    return (arc.level_from * (256u - part) + arc.level_to * part) >> 8;
}

/* The discs' pictures and the light's, for the theme as it is now. */
static void arc_pictures(void) {
    static struct xo_canvas canvas;
    struct xo_video_config small = video;
    u32 words = ARC_SIDE * ARC_SIDE;
    small.width = small.height = small.pitch = ARC_SIDE;
    small.bytes = words * 4u;
    for (u32 n = 0; n < 2u * XO_MENU_SECTIONS; ++n) {
        u32 *disc = arc.discs + n * words;
        for (u32 i = 0; i < words; ++i) disc[i] = 0;
        if (xo_canvas_begin(&canvas, &small, (volatile u32 *)disc)) continue;
        xo_canvas_layer(&canvas, 1);
        xo_shell_arc_disc(&canvas, n / 2u, n & 1u);
    }
    xo_flush_framebuffer((u32)arc.discs, 2u * XO_MENU_SECTIONS * words * 4u);
    for (u32 i = 0; i < ARC_LIGHT_W * 192u; ++i) arc.light[i] = 0;
    xo_shell_arc_light(arc.light, ARC_LIGHT_W, ARC_LIGHT_H, ARC_LIGHT_W);
    xo_flush_framebuffer((u32)arc.light, ARC_LIGHT_W * 192u * 4u);
    if (!arc.made) xo_netlog_line("ARC PAR LA PUCE : DISQUES ET LUMIERE FAITS");
    arc.made = 1;
}

/* Each image of the interface by the chip: is the arc the chip's, which section is at its top, where does its
 * light go? 1 when the discs changed hands: the face is drawn again, with or without them. */
static u32 arc_turn(u32 section, u32 page) {
    u32 was = arc.on;
    u32 wanted = xo_theme_value(XO_THEME_LAYOUT) == 3u && slide.tint_right && chip_ui.on && !chip_ui.lost && section < XO_MENU_SECTIONS;
    if (wanted && !arc.discs) {
        arc.discs = xo_heap_take((2u * XO_MENU_SECTIONS * ARC_SIDE * ARC_SIDE * 4u + 0xffffu) & ~0xffffu, XO_OWNER_KERNEL);
        arc.light = arc.discs ? xo_heap_take(0x40000u, XO_OWNER_KERNEL) : 0;        /* 320 x 192 words. */
    }
    if (!wanted || !arc.discs || !arc.light) {
        arc.on = arc.turning = arc.lighting = arc.levelling = arc.known = 0;
        xo_shell_arc(0);
        return was;
    }
    u32 colour = xo_theme_given(XO_THEME_SECTION + section) ? xo_theme_colour(XO_THEME_SECTION + section) : xo_theme_colour(XO_THEME_ACCENT);
    u32 to[3] = {(colour >> 16) & 0xffu, (colour >> 8) & 0xffu, colour & 0xffu}, now[3];
    if (arc.sets != xo_theme_sets() + 1u) {     /* Another theme, or its colours: its pictures, once. */
        arc_pictures();
        arc.sets = xo_theme_sets() + 1u;
        arc.known = 0;
    }
    if (!arc.known) {
        arc.known = 1;
        arc.section = section;
        arc.turn = 0;
        arc.turning = arc.lighting = arc.levelling = 0;
        arc.level_from = arc.level_to = page ? 0u : 256u;
        for (u32 i = 0; i < 3u; ++i) arc.from[i] = arc.to[i] = to[i];
    } else if (section != arc.section) {
        arc.turn = arc_turn_left() + ((int)((section + XO_MENU_SECTIONS + 3u - arc.section) % XO_MENU_SECTIONS) - 3) * 256;
        arc.turn_tb = arc.light_tb = timebase_low();
        arc_colour(now);
        for (u32 i = 0; i < 3u; ++i) {
            arc.from[i] = now[i];
            arc.to[i] = to[i];
        }
        arc.turning = arc.lighting = 1;
        arc.section = section;
    }
    u32 level = page ? 0u : 256u;               /* A page opens: the discs go out; it closes: they come back. */
    if (level != arc.level_to) {
        arc.level_from = arc_level();
        arc.level_to = level;
        arc.level_tb = timebase_low();
        arc.levelling = 1;
    }
    arc.on = 1;
    xo_shell_arc(1);
    return !was;
}

/* The world's light, over the ground, in the chosen section's colour. 1 when the chip took it, or none to lay. */
static u32 chip_arc_light_draw(void) {
    static u32 weigh[4];
    u32 rgb[3];
    if (!arc.on) return 1;
    arc_colour(rgb);
    for (u32 i = 0; i < 3u; ++i) weigh[i] = xo_paint_float((int)rgb[i], 255u);
    weigh[3] = xo_paint_float(1, 6u);            /* A sixth of what is under it goes; the rest of it is added. */
    if (!xo_xe_scene_blend_over() || !xo_xe_scene_picture((u32)arc.light, ARC_LIGHT_W, ARC_LIGHT_H, ARC_LIGHT_W, 1) || !xo_xe_scene_tint(1))
        return 0;
    u32 drawn = xo_xe_scene_draw(chip_ui.mesh, chip_pose, weigh, (u32)arc.light);
    xo_xe_scene_tint(0);
    xo_xe_scene_picture(0, 0, 0, 0, 0);
    return drawn;
}

/* The sections' discs, over the face: each where the arc puts it now, at its size, as any section and as the
 * chosen one by how near the top it is. 1 when the chip took them, or none to lay. */
static u32 chip_arc_discs_draw(void) {
    static u32 pose[32], weigh[4];
    if (!arc.on || launch.on == 2u) return 1;   /* V1.77.0: nothing of the arc over a launch's picture. */
    u32 level = arc_level(), drawn = 1;
    int turn = arc_turn_left();
    if (!level) return 1;
    if (!xo_xe_scene_tint(1)) return 0;
    for (u32 i = 0; i < 32u; ++i) pose[i] = chip_pose[i];
    for (u32 pass = 0; pass < 2u; ++pass) {     /* The one at the top last, over its neighbours. */
        for (u32 s = 0; s < XO_MENU_SECTIONS && drawn; ++s) {
            int d = (int)((s + XO_MENU_SECTIONS + 3u - arc.section) % XO_MENU_SECTIONS) - 3, x16, y16, r16;
            u32 seen, lit;
            if ((d == 0) != pass || !xo_shell_arc_place(video.width, video.height, d * 256 + turn, &x16, &y16, &r16, &seen, &lit)) continue;
            int side16 = r16 * (int)ARC_SIDE / 64;        /* The picture's side on the image, in sixteenths. */
            pose[0] = xo_paint_float(side16, video.width * 16u);
            pose[5] = xo_paint_float(side16, video.height * 16u);
            pose[3] = xo_paint_float(2 * x16 - (int)video.width * 16, video.width * 16u);
            pose[7] = xo_paint_float((int)video.height * 16 - 2 * y16, video.height * 16u);
            for (u32 look = 0; look < 2u && drawn; ++look) {
                u32 part = seen * (look ? lit : 256u - lit) / 256u * level / 256u;      /* Of 255. */
                u32 disc = (u32)(arc.discs + (s * 2u + look) * (ARC_SIDE * ARC_SIDE));
                if (!part) continue;
                for (u32 i = 0; i < 4u; ++i) weigh[i] = xo_paint_float((int)part, 255u);
                drawn = xo_xe_scene_picture(disc, ARC_SIDE, ARC_SIDE, ARC_SIDE, 1) && xo_xe_scene_draw(chip_ui.mesh, pose, weigh, disc);
            }
        }
    }
    xo_xe_scene_tint(0);
    xo_xe_scene_picture(0, 0, 0, 0, 0);
    return drawn;
}

/* V1.77.0: the launch's picture, where it is now on its way from its card to the whole screen. The picture is
 * LAUNCH_W by LAUNCH_H, the card in its first launch.w by launch.h points: laid so that this part covers the place. */
static u32 chip_launch_draw(void) {
    static u32 pose[32], weigh[4];
    if (!launch.on || !launch.words || !launch.w || !launch.h) return 1;
    u32 ms = (timebase_low() - launch.tb) / (XO_TIMEBASE_HZ / 1000u), part = launch.on == 2u ? 256u : arc_eased(ms, LAUNCH_MS);
    int x = launch.x - launch.x * (int)part / 256, y = launch.y - launch.y * (int)part / 256;
    int w = (int)launch.shown_w + ((int)video.width - (int)launch.shown_w) * (int)part / 256;
    int h = (int)launch.shown_h + ((int)video.height - (int)launch.shown_h) * (int)part / 256;
    int wide16 = w * 16 * (int)LAUNCH_W / (int)launch.w, high16 = h * 16 * (int)LAUNCH_H / (int)launch.h;
    int cx16 = x * 16 + wide16 / 2, cy16 = y * 16 + high16 / 2;
    if (!xo_xe_scene_tint(1)) return 0;
    for (u32 i = 0; i < 32u; ++i) pose[i] = chip_pose[i];
    pose[0] = xo_paint_float(wide16, video.width * 16u);
    pose[5] = xo_paint_float(high16, video.height * 16u);
    pose[3] = xo_paint_float(2 * cx16 - (int)video.width * 16, video.width * 16u);
    pose[7] = xo_paint_float((int)video.height * 16 - 2 * cy16, video.height * 16u);
    for (u32 i = 0; i < 4u; ++i) weigh[i] = xo_paint_float(255, 255u);
    u32 drawn = xo_xe_scene_picture((u32)launch.words, LAUNCH_W, LAUNCH_H, LAUNCH_W, 1)
                && xo_xe_scene_draw(chip_ui.mesh, pose, weigh, (u32)launch.words);
    xo_xe_scene_tint(0);
    xo_xe_scene_picture(0, 0, 0, 0, 0);
    return drawn;
}

/* The background, then the face's layer over it, into `target`. */
static u32 chip_ui_compose(u32 target) {
    if (!chip_ground_draw()) return 0xf0u;
    xo_xe_scene_picture(0, 0, 0, 0, 0);
    if (!chip_arc_light_draw()) return 0xf6u;   /* V1.75.0. */
    if (launch.on == 2u && !chip_launch_draw()) return 0xf8u;   /* V1.77.0: there: under the launch's face. */
    if (!xo_xe_scene_blend_over() || !xo_xe_scene_draw(chip_ui.mesh, chip_pose, chip_light, (u32)chip_ui.layer))
        return 0xf1u;
    if (!chip_focus_draw()) return 0xf5u;       /* V1.66.0. */
    if (!chip_arc_discs_draw()) return 0xf7u;   /* V1.75.0. */
    if (!chip_arrow_draw()) return 0xf3u;       /* V1.63.1. */
    if (launch.on == 1u && !chip_launch_draw()) return 0xf8u;   /* V1.77.0: on its way: over the menu. */
    return xo_xe_scene_show_into(0xff000000u, target, &draw_report);
}

/* ---- V1.63.0: the slide (its reckoning and its state are above ui_draw) ----
 * Rows `from` to `to` of the image as an object: its corners as chip_ui_corners lays them, and the part of the
 * picture it carries. */
static void chip_band_corners(u32 *quad, u32 shift, u32 from, u32 to) {
    static const int xs[4] = {-1, -1, 1, 1};
    static const u32 us[4] = {0, 0, 1, 1}, low[4] = {1, 0, 0, 1};
    for (u32 i = 0; i < 4u; ++i) {
        u32 *v = quad + i * 12u, row = low[i] ? to : from;
        v[0] = xo_paint_float(xs[i] * (int)video.width - (shift ? 1 : 0), video.width);
        v[1] = xo_paint_float((int)video.height - 2 * (int)row + (shift ? 1 : 0), video.height);
        v[2] = v[3] = v[4] = 0;
        v[5] = CHIP_MINUS_ONE;
        v[6] = CHIP_ONE;
        v[7] = v[8] = v[9] = 0;
        v[10] = us[i] ? CHIP_ONE : 0;
        v[11] = xo_paint_float((int)row, video.height);
    }
}

/* The four bands, in the scene as it is now. 1 when the chip took them all. */
static u32 chip_slide_meshes(void) {
    static u32 quad[48];
    for (u32 kind = 0; kind < 2u; ++kind) {
        chip_band_corners(quad, chip_ui.shift, 0, slide_cut(video.height, kind));
        slide.mesh_top[kind] = xo_xe_scene_mesh(quad, 4, chip_ui_square, 6);
        chip_band_corners(quad, chip_ui.shift, slide_cut(video.height, kind), video.height);
        slide.mesh_rest[kind] = xo_xe_scene_mesh(quad, 4, chip_ui_square, 6);
        if (!slide.mesh_top[kind] || !slide.mesh_rest[kind]) return 0;
    }
    /* V1.63.1: the pointer's square; without it the pointer stays drawn on the face, as before. */
    slide.mesh_arrow = 0;
    if (chip_ui.arrow) {
        chip_arrow_corners(quad, chip_ui.shift);
        slide.mesh_arrow = xo_xe_scene_mesh(quad, 4, chip_ui_square, 6);
    }
    if (!slide.mesh_arrow) slide.arrow_right = 0;
    return 1;
}

/* An object `points` to the right of its place (to the left when negative): the example's pose, its place in
 * the first row's last number (what its M_LoadMV loads for a cube moved aside), the image being two wide. */
static void slide_pose(u32 *pose, int points) {
    for (u32 i = 0; i < 32u; ++i) pose[i] = chip_pose[i];
    pose[3] = xo_paint_float(2 * points, video.width);
}

/* The background; the new face's top band, still; below it the band of the face before, `old_at` points aside,
 * and the new face's, `new_at` points aside. */
static u32 chip_ui_compose_slide(u32 target, u32 kind, int new_at, int old_at, u32 new_part, u32 old_part) {
    static u32 pose_new[32], pose_old[32], weigh_new[4], weigh_old[4];
    /* V1.65.0: each band a part of itself (of 256), by the second pixel program; 256 and 256: as before. */
    u32 faint = slide.tint_right && (new_part < 256u || old_part < 256u);
    slide_pose(pose_new, new_at);
    slide_pose(pose_old, old_at);
    for (u32 i = 0; i < 4u; ++i) {
        weigh_new[i] = xo_paint_float((int)new_part, 256u);
        weigh_old[i] = xo_paint_float((int)old_part, 256u);
    }
    if (!chip_ground_draw()) return 0xf0u;         /* V1.64.0. */
    xo_xe_scene_picture(0, 0, 0, 0, 0);
    if (!chip_arc_light_draw()) return 0xf6u;      /* V1.75.0. */
    if (!xo_xe_scene_blend_over() || !xo_xe_scene_draw(slide.mesh_top[kind], chip_pose, chip_light, (u32)chip_ui.layer))
        return 0xf2u;
    if (faint && !xo_xe_scene_tint(1)) return 0xf4u;
    u32 drawn = xo_xe_scene_draw(slide.mesh_rest[kind], pose_old, faint ? weigh_old : chip_light, (u32)chip_ui.old)
                /* V1.66.0: the chosen card of the face that leaves goes with it. */
                && (!slide.focus_old
                    || xo_xe_scene_draw(slide.mesh_rest[kind], pose_old, faint ? weigh_old : chip_light, (u32)slide.focus_old))
                && xo_xe_scene_draw(slide.mesh_rest[kind], pose_new, faint ? weigh_new : chip_light, (u32)chip_ui.layer);
    if (faint) xo_xe_scene_tint(0);
    if (!drawn) return 0xf2u;
    if (!chip_arc_discs_draw()) return 0xf7u;   /* V1.75.0: the arc turns while the faces change. */
    if (!chip_arrow_draw()) return 0xf3u;       /* V1.63.1: the pointer stays where it is, over the bands. */
    if (launch.on && !chip_launch_draw()) return 0xf8u;         /* V1.77.0: a launch begun while a face was coming. */
    return xo_xe_scene_show_into(0xff000000u, target, &draw_report);
}

static void slide_end(void) {
    slide.on = 0;
    if (slide.wipe && chip_ui.old) {            /* A page that showed what was typed. */
        for (u32 i = 0; i < video.bytes / 4u; ++i) chip_ui.old[i] = 0;
        xo_flush_framebuffer((u32)chip_ui.old, video.bytes);
    }
    slide.wipe = 0;
}

static void chip_ui_off(u32 code) {
    char line[XO_NETLOG_WIDTH];
    slide.on = slide.arrow_on = chip_ui.scene_on = 0;       /* V1.63.0, V1.63.1, V1.64.0. */
    focus.mode = focus.on = focus.due = 0;                  /* V1.66.0. */
    arc.on = arc.turning = arc.lighting = arc.levelling = arc.known = 0;    /* V1.75.0: the face draws its discs again. */
    xo_shell_arc(0);
    u32 n = put(line, 0, code ? "INTERFACE PAR LA PUCE : ARRETEE, CODE " : "INTERFACE PAR LA PUCE : ARRETEE (REGLAGE)");
    if (code) {
        n = put_hex(line, n, code, 2);
        n = put(line, n, " LIGNE ");
        put_hex(line, n, draw_report.line, 8);
        chip_ui.failures++;
    }
    xo_netlog_line(line);
    chip_ui.on = chip_ui.face_ready = 0;
    if (!chip_ui.lost) xo_xe_scene_end();
    face.pending = 1;                           /* The processor draws the whole image again. */
    xo_menu_set_chip(chip_ui.wanted, 0);
}

static void chip_ui_show(void) {
    u32 code = 0, slid = 0;
    if (slide.on) {                             /* V1.63.0: where the bands are now, by the clock. */
        u32 now = timebase_low();
        if (slide.fresh) {
            slide.fresh = 0;
            slide.start_tb = now - XO_TIMEBASE_HZ / 60u;       /* Its first image already one blank along. */
            slide.last_tb = 0;
        }
        u32 ms = (now - slide.start_tb) / (XO_TIMEBASE_HZ / 1000u);
        if (ms >= SLIDE_MS) {
            slide_end();                        /* Over: the new face, whole, as always. */
        } else {
            int new_at, old_at;
            u32 new_part = 256u, old_part = 256u;
            slide_places(video.width, slide.forward, ms, &new_at, &old_at);
            if (slide.tint_right) slide_weights(slide_eased(ms), slide.fading, &new_part, &old_part);     /* V1.65.0. */
            if (slide.fading) new_at = old_at = 0;
            code = chip_ui_compose_slide(chip_ui.target, slide.kind, new_at, old_at, new_part, old_part);
            slid = 1;
            slide.frames++;
            if (slide.last_tb && now - slide.last_tb > slide.worst_tb) {
                slide.worst_tb = now - slide.last_tb;
                slide.worst_away = slide.mark_start - slide.end_tb;         /* V1.64.0: elsewhere than in ui_draw, */
                slide.worst_draw = slide.mark_drawn - slide.mark_start;     /* drawing, */
                slide.worst_wait = now - slide.mark_drawn;                  /* waiting for the screen's blank. */
                slide.worst_face = slide.mark_face;
            }
            slide.last_tb = now ? now : 1u;
            slide.end_tb = timebase_low();
        }
    }
    if (!slid) code = chip_ui_compose(chip_ui.target);
    if (code) chip_ui_off(code);
}

/* The memory the two pictures take, from the distributor, once. */
static u32 chip_ui_memory(void) {
    chip_ui.back_width = video.width / 2u;
    chip_ui.back_height = video.height / 2u;
    chip_ui.back_pitch = (chip_ui.back_width + 31u) & ~31u;
    chip_ui.back_bytes = chip_ui.back_pitch * 4u * ((chip_ui.back_height + 31u) & ~31u);
    if (!chip_ui.layer) chip_ui.layer = xo_heap_take((video.bytes + 0xffffu) & ~0xffffu, XO_OWNER_KERNEL);
    if (!chip_ui.back) chip_ui.back = xo_heap_take((chip_ui.back_bytes + 0xffffu) & ~0xffffu, XO_OWNER_KERNEL);
    if (!chip_ui.layer || !chip_ui.back) return 0;
    /* V1.63.0: the face before, for the slide; without it the face changes as before. */
    if (!chip_ui.old) chip_ui.old = xo_heap_take((video.bytes + 0xffffu) & ~0xffffu, XO_OWNER_KERNEL);
    if (!chip_ui.arrow) chip_ui.arrow = xo_heap_take(0x10000u, XO_OWNER_KERNEL);       /* V1.63.1: one tile of it. */
    if (!chip_ui.scene) chip_ui.scene = xo_heap_take((video.bytes + 0xffffu) & ~0xffffu, XO_OWNER_KERNEL);     /* V1.64.0. */
    if (!focus.now) focus.now = xo_heap_take((video.bytes + 0xffffu) & ~0xffffu, XO_OWNER_KERNEL);             /* V1.66.0. */
    if (!focus.before) focus.before = xo_heap_take((video.bytes + 0xffffu) & ~0xffffu, XO_OWNER_KERNEL);
    chip_back_config.width = chip_ui.back_width;
    chip_back_config.height = chip_ui.back_height;
    chip_back_config.pitch = chip_ui.back_pitch;
    if (xo_canvas_begin(&chip_back_canvas, &chip_back_config, (volatile u32 *)chip_ui.back)
        || xo_canvas_begin(&chip_layer_canvas, &video, (volatile u32 *)chip_ui.layer))
        return 0;
    xo_canvas_layer(&chip_layer_canvas, 1);
    return 1;
}

/* The check: a background of one colour, three points of the face whole, a
 * square of red at half; what the chip wrote into the hidden image read
 * back. 1 when right, with the shift that made it right. */
#define CHIP_UI_GROUND 0x20406000u              /* Blue 20, green 40, red 60. */
#define CHIP_UI_POINT 0xf0c030ffu               /* Blue f0, green c0, red 30, whole. */
#define CHIP_UI_HALF 0x00007f80u                /* Red at half, weighed: red 7f, transparency 80. */
static u32 chip_ui_check(u32 *worst) {
    const u32 px[3] = {101u, video.width / 2u + 7u, video.width - 37u}, py[3] = {57u, video.height / 2u + 3u, video.height - 23u};
    for (u32 i = 0; i < chip_ui.back_bytes / 4u; ++i) chip_ui.back[i] = CHIP_UI_GROUND;
    for (u32 i = 0; i < video.bytes / 4u; ++i) chip_ui.layer[i] = 0;
    for (u32 k = 0; k < 3u; ++k) chip_ui.layer[xo_video_offset(px[k], py[k], video.pitch)] = CHIP_UI_POINT;
    for (u32 y = 300u; y < 332u; ++y)
        for (u32 x = 200u; x < 232u; ++x) chip_ui.layer[xo_video_offset(x, y, video.pitch)] = CHIP_UI_HALF;
    xo_flush_framebuffer((u32)chip_ui.back, chip_ui.back_bytes);
    xo_flush_framebuffer((u32)chip_ui.layer, video.bytes);
    /* Laid over the ground: red 7f plus the ground at 7f of 255. */
    u32 half = 0;
    for (u32 shift = 8u; shift < 32u; shift += 8u) {
        u32 over = (CHIP_UI_HALF >> shift) & 0xffu, under = (CHIP_UI_GROUND >> shift) & 0xffu;
        half |= (over + under * (255u - 0x80u) / 255u) << shift;
    }
    *worst = 0xffu;
    for (u32 shift = 0; shift < 2u; ++shift) {
        chip_ui_corners(shift);
        chip_ui.mesh = xo_xe_scene_mesh(chip_ui_quad, 4, chip_ui_square, 6);
        if (!chip_ui.mesh || chip_ui_compose(XO_BACK_BASE)) return 0;
        u32 gap = 0;
        for (u32 k = 0; k < 3u; ++k) {
            u32 d = chip_gap(chip_point(XO_BACK_BASE, px[k], py[k]), CHIP_UI_POINT);
            u32 e = chip_gap(chip_point(XO_BACK_BASE, px[k] + 1u, py[k]), CHIP_UI_GROUND);
            u32 f = chip_gap(chip_point(XO_BACK_BASE, px[k], py[k] + 1u), CHIP_UI_GROUND);
            if (d > gap) gap = d;
            if (e > gap) gap = e;
            if (f > gap) gap = f;
        }
        u32 h = chip_gap(chip_point(XO_BACK_BASE, 216u, 316u), half);
        if (h > gap) gap = h;
        if (gap < *worst) *worst = gap;
        if (gap <= 3u) {
            chip_ui.shift = shift;
            return 1;
        }
    }
    return 0;
}

/* V1.63.0: the slide's check. A point on the new face's top band, one on its band below, one on the band of the
 * face before; one image as a slide would make it (the new band 64 points to the right, the old one 320 to the
 * left), into the hidden image; each point read back where it should be, and the ground where it was. For
 * both cuts. 1 when right. */
static u32 chip_slide_check(u32 *worst) {
    const u32 top_x = 101u, top_y = slide_cut(video.height, SLIDE_PAGE) / 2u + 3u;
    const u32 new_x = 301u, new_y = video.height / 2u + 43u, old_x = 901u, old_y = video.height - 219u;
    *worst = 0;
    for (u32 kind = 0; kind < 2u; ++kind) {
        for (u32 i = 0; i < chip_ui.back_bytes / 4u; ++i) chip_ui.back[i] = CHIP_UI_GROUND;
        for (u32 i = 0; i < video.bytes / 4u; ++i) chip_ui.layer[i] = chip_ui.old[i] = 0;
        chip_ui.layer[xo_video_offset(top_x, top_y, video.pitch)] = CHIP_UI_POINT;
        chip_ui.layer[xo_video_offset(new_x, new_y, video.pitch)] = CHIP_UI_POINT;
        chip_ui.old[xo_video_offset(old_x, old_y, video.pitch)] = CHIP_UI_POINT;
        xo_flush_framebuffer((u32)chip_ui.back, chip_ui.back_bytes);
        xo_flush_framebuffer((u32)chip_ui.layer, video.bytes);
        xo_flush_framebuffer((u32)chip_ui.old, video.bytes);
        if (chip_ui_compose_slide(XO_BACK_BASE, kind, 64, -320, 256u, 256u)) {
            *worst = 0xffu;
            return 0;
        }
        const u32 there[3][2] = {{top_x, top_y}, {new_x + 64u, new_y}, {old_x - 320u, old_y}};
        const u32 left[2][2] = {{new_x, new_y}, {old_x, old_y}};
        u32 gap = 0;
        for (u32 k = 0; k < 3u; ++k) {
            u32 d = chip_gap(chip_point(XO_BACK_BASE, there[k][0], there[k][1]), CHIP_UI_POINT);
            u32 e = chip_gap(chip_point(XO_BACK_BASE, there[k][0] + 1u, there[k][1]), CHIP_UI_GROUND);
            u32 f = chip_gap(chip_point(XO_BACK_BASE, there[k][0], there[k][1] + 1u), CHIP_UI_GROUND);
            if (d > gap) gap = d;
            if (e > gap) gap = e;
            if (f > gap) gap = f;
        }
        for (u32 k = 0; k < 2u; ++k) {
            u32 d = chip_gap(chip_point(XO_BACK_BASE, left[k][0], left[k][1]), CHIP_UI_GROUND);
            if (d > gap) gap = d;
        }
        if (gap > *worst) *worst = gap;
    }
    chip_ui.old[xo_video_offset(old_x, old_y, video.pitch)] = 0;
    xo_flush_framebuffer((u32)chip_ui.old, video.bytes);
    return *worst <= 3u;
}

/* V1.63.1: the pointer's check. Its picture holds one known point; one image with it laid 400 points to the right
 * and 300 down, into the hidden image; the point read back there, and the ground around it and where an object
 * that had not moved would have put it. Then its picture for good: the pointer as kernel/shell.c draws it. */
static u32 chip_arrow_check(u32 *worst) {
    static struct xo_canvas canvas;
    static struct xo_video_config config;
    const u32 in_x = 5u, in_y = 7u, at_x = 400u, at_y = 300u;
    *worst = 0xffu;
    if (!chip_ui.arrow || !slide.mesh_arrow) return 0;
    for (u32 i = 0; i < chip_ui.back_bytes / 4u; ++i) chip_ui.back[i] = CHIP_UI_GROUND;
    for (u32 i = 0; i < video.bytes / 4u; ++i) chip_ui.layer[i] = 0;
    for (u32 i = 0; i < ARROW_SIDE * ARROW_SIDE; ++i) chip_ui.arrow[i] = 0;
    chip_ui.arrow[xo_video_offset(in_x, in_y, ARROW_SIDE)] = CHIP_UI_POINT;
    xo_flush_framebuffer((u32)chip_ui.back, chip_ui.back_bytes);
    xo_flush_framebuffer((u32)chip_ui.layer, video.bytes);
    xo_flush_framebuffer((u32)chip_ui.arrow, ARROW_SIDE * ARROW_SIDE * 4u);
    slide.arrow_on = 1;
    slide.arrow_x = at_x;
    slide.arrow_y = at_y;
    u32 code = chip_ui_compose(XO_BACK_BASE);
    slide.arrow_on = 0;
    if (code) return 0;
    const u32 ground[5][2] = {{at_x + in_x + 1u, at_y + in_y}, {at_x + in_x, at_y + in_y + 1u}, {at_x, at_y}, {in_x, in_y},
                              {at_x + in_x, video.height - 1u - at_y - in_y}};
    u32 gap = chip_gap(chip_point(XO_BACK_BASE, at_x + in_x, at_y + in_y), CHIP_UI_POINT);
    for (u32 k = 0; k < 5u; ++k) {
        u32 d = chip_gap(chip_point(XO_BACK_BASE, ground[k][0], ground[k][1]), CHIP_UI_GROUND);
        if (d > gap) gap = d;
    }
    *worst = gap;
    for (u32 i = 0; i < ARROW_SIDE * ARROW_SIDE; ++i) chip_ui.arrow[i] = 0;
    config.width = config.height = config.pitch = ARROW_SIDE;
    config.bytes = ARROW_SIDE * ARROW_SIDE * 4u;
    if (gap <= 3u && !xo_canvas_begin(&canvas, &config, (volatile u32 *)chip_ui.arrow)) {
        xo_canvas_layer(&canvas, 1);
        xo_shell_pointer(&canvas, 0, 0);
        xo_flush_framebuffer((u32)chip_ui.arrow, ARROW_SIDE * ARROW_SIDE * 4u);
        return 1;
    }
    return 0;
}

/* V1.64.0: the ground's check. A picture of the image's size, the ground's colour but for a square of eight
 * points; one image with it laid twice its size, a quarter of the image to the right and as much up, into the
 * hidden image; the square read back where that puts it, sixteen points wide, and the ground around it. */
static u32 chip_scene_check(u32 *worst) {
    const u32 in_x = 496u, in_y = 296u;
    *worst = 0xffu;
    if (!chip_ui.scene) return 0;
    for (u32 i = 0; i < video.bytes / 4u; ++i) {
        chip_ui.scene[i] = CHIP_UI_GROUND;
        chip_ui.layer[i] = 0;
    }
    for (u32 y = in_y; y < in_y + 8u; ++y)
        for (u32 x = in_x; x < in_x + 8u; ++x) chip_ui.scene[xo_video_offset(x, y, video.pitch)] = CHIP_UI_POINT;
    xo_flush_framebuffer((u32)chip_ui.scene, video.bytes);
    xo_flush_framebuffer((u32)chip_ui.layer, video.bytes);
    chip_ui.scene_on = 1;
    chip_ui.scene_lights = 0;
    chip_ui.scene_scale_num = 2;
    chip_ui.scene_scale_den = 1;
    chip_ui.scene_x = GROUND_DEN / 4;
    chip_ui.scene_y = GROUND_DEN / 4;
    u32 code = chip_ui_compose(XO_BACK_BASE);
    chip_ui.scene_on = 0;
    chip_ui.scene_sets = 0;                     /* The theme's picture is to be made again. */
    if (code) return 0;
    /* A point of the picture at (x, y) goes to ((x - half) * 2 + half + a quarter of the width, the same up). */
    u32 at_x = (in_x + 4u) * 2u - video.width / 2u + video.width / 8u, at_y = (in_y + 4u) * 2u - video.height / 2u - video.height / 8u;
    const int around[4][2] = {{-24, 0}, {24, 0}, {0, -24}, {0, 24}};
    u32 gap = chip_gap(chip_point(XO_BACK_BASE, at_x, at_y), CHIP_UI_POINT);
    for (u32 k = 0; k < 4u; ++k) {
        u32 d = chip_gap(chip_point(XO_BACK_BASE, (u32)((int)at_x + around[k][0]), (u32)((int)at_y + around[k][1])), CHIP_UI_GROUND);
        if (d > gap) gap = d;
    }
    u32 still = chip_gap(chip_point(XO_BACK_BASE, in_x + 4u, in_y + 4u), CHIP_UI_GROUND);  /* Not where it was. */
    if (still > gap) gap = still;
    *worst = gap;
    return gap <= 3u;
}

/* V1.65.0: the second pixel program's check. Two known points on the layer over the ground's colour; one image
 * with the layer shown whole (weights of one), one with it shown by half: the points read back as they are, then
 * as half of themselves over half of the ground; the ground itself unchanged both times. 1 when right. */
static u32 chip_tint_check(u32 *worst) {
    static u32 weights[4];
    const u32 px[2] = {211u, video.width - 137u}, py[2] = {357u, video.height - 91u};
    *worst = 0xffu;
    u32 worst_now = 0;
    for (u32 part = 256u; part >= 128u; part -= 128u) {
        for (u32 i = 0; i < chip_ui.back_bytes / 4u; ++i) chip_ui.back[i] = CHIP_UI_GROUND;
        for (u32 i = 0; i < video.bytes / 4u; ++i) chip_ui.layer[i] = 0;
        for (u32 k = 0; k < 2u; ++k) chip_ui.layer[xo_video_offset(px[k], py[k], video.pitch)] = CHIP_UI_POINT;
        xo_flush_framebuffer((u32)chip_ui.back, chip_ui.back_bytes);
        xo_flush_framebuffer((u32)chip_ui.layer, video.bytes);
        for (u32 i = 0; i < 4u; ++i) weights[i] = xo_paint_float((int)part, 256u);
        if (!chip_ground_draw()) return 0;
        xo_xe_scene_picture(0, 0, 0, 0, 0);
        if (!xo_xe_scene_blend_over() || !xo_xe_scene_tint(1)) return 0;
        u32 drawn = xo_xe_scene_draw(chip_ui.mesh, chip_pose, weights, (u32)chip_ui.layer);
        xo_xe_scene_tint(0);
        if (!drawn || xo_xe_scene_show_into(0xff000000u, XO_BACK_BASE, &draw_report)) return 0;
        /* The point's colours by `part`, over the ground left by what the point's transparency (whole) took. */
        u32 expected = 0;
        for (u32 shift = 8u; shift < 32u; shift += 8u) {
            u32 over = (CHIP_UI_POINT >> shift) & 0xffu, under = (CHIP_UI_GROUND >> shift) & 0xffu;
            expected |= ((over * part + under * (256u - part)) / 256u) << shift;
        }
        for (u32 k = 0; k < 2u; ++k) {
            u32 d = chip_gap(chip_point(XO_BACK_BASE, px[k], py[k]), expected);
            u32 e = chip_gap(chip_point(XO_BACK_BASE, px[k] + 9u, py[k]), CHIP_UI_GROUND);
            if (d > worst_now) worst_now = d;
            if (e > worst_now) worst_now = e;
        }
    }
    *worst = worst_now;
    return worst_now <= 3u;
}

/* Once the chip's interface is on: may it slide? */
static void chip_slide_boot(void) {
    char line[XO_NETLOG_WIDTH];
    u32 worst = 0xffu;
    slide.right = slide.on = slide.known = slide.arrow_right = slide.arrow_on = slide.tint_right = 0;
    if (!chip_ui.old) {
        xo_netlog_line("INTERFACE PAR LA PUCE : GLISSEMENTS NON (PAS DE MEMOIRE POUR LA FACE D'AVANT)");
        return;
    }
    if (!chip_slide_meshes()) {
        xo_netlog_line("INTERFACE PAR LA PUCE : GLISSEMENTS NON (LA PUCE REFUSE LEURS BANDES)");
        return;
    }
    slide.right = chip_slide_check(&worst);
    u32 n = put(line, 0, slide.right ? "INTERFACE PAR LA PUCE : GLISSEMENTS VERIFIES, ECART AU PLUS "
                                     : "INTERFACE PAR LA PUCE : GLISSEMENTS NON (VERIFICATION MAUVAISE), ECART AU PLUS ");
    put_dec(line, n, worst);
    xo_netlog_line(line);
    if (!slide.right) return;
    /* V1.63.1: and the mouse's pointer, as the chip's own object. */
    slide.arrow_right = chip_arrow_check(&worst);
    n = put(line, 0, slide.arrow_right ? "INTERFACE PAR LA PUCE : POINTEUR DE LA SOURIS VERIFIE, ECART AU PLUS "
                                       : "INTERFACE PAR LA PUCE : POINTEUR DE LA SOURIS PAR LE PROCESSEUR, ECART AU PLUS ");
    put_dec(line, n, worst);
    xo_netlog_line(line);
    /* V1.65.0: and the second pixel program: a picture made fainter. */
    slide.tint_right = chip_tint_check(&worst);
    n = put(line, 0, slide.tint_right ? "INTERFACE PAR LA PUCE : FONDU VERIFIE, ECART AU PLUS "
                                      : "INTERFACE PAR LA PUCE : PAS DE FONDU (VERIFICATION MAUVAISE), ECART AU PLUS ");
    put_dec(line, n, worst);
    xo_netlog_line(line);
    /* V1.64.0: and a theme's picture as the chip's own ground. */
    chip_ui.scene_right = chip_scene_check(&worst);
    n = put(line, 0, chip_ui.scene_right ? "INTERFACE PAR LA PUCE : IMAGE DE FOND VERIFIEE, ECART AU PLUS "
                                         : "INTERFACE PAR LA PUCE : IMAGE DE FOND PAR LE PROCESSEUR, ECART AU PLUS ");
    put_dec(line, n, worst);
    xo_netlog_line(line);
    /* V1.66.0: the chosen card apart needs both: a picture made fainter, and laid larger. */
    focus.right = slide.tint_right && chip_ui.scene_right && focus.now && focus.before;
    focus.mode = focus.on = focus.due = focus.asked = focus.shown = 0;
    xo_netlog_line(focus.right ? "INTERFACE PAR LA PUCE : CARTE CHOISIE PAR LA PUCE"
                               : "INTERFACE PAR LA PUCE : CARTE CHOISIE PAR LE PROCESSEUR");
}

static void chip_ui_boot(void) {
    char line[XO_NETLOG_WIDTH];
    struct xo_gpu_screen shown;
    u32 worst = 0xffu;
    chip_ui.tried = 1;
    if (!chip_ui.wanted) {
        xo_netlog_line("INTERFACE PAR LA PUCE : NON (REGLAGE)");
        xo_menu_set_chip(0, 0);
        return;
    }
    /* V1.24.1: under the logo too, where the interface has not started yet: the chip's start empties the
     * image shown (the screen went black for a moment once the menu was there). */
    if (programs_open() || g3d.on || !display || !hidden_image() || (!ui.on && !boot_screen_on)) {
        xo_netlog_line("INTERFACE PAR LA PUCE : PAS MAINTENANT (UN PROGRAMME OU PAS D'IMAGE CACHEE)");
        xo_menu_set_chip(1, 0);
        return;
    }
    if (!chip_shows_ours(&shown)) {
        xo_netlog_line("INTERFACE PAR LA PUCE : RIEN ENVOYE (IMAGE INATTENDUE)");
        xo_menu_set_chip(1, 0);
        return;
    }
    if (!chip_ui_memory()) {
        xo_netlog_line("INTERFACE PAR LA PUCE : PAS DE MEMOIRE POUR SES DEUX IMAGES");
        xo_menu_set_chip(1, 0);
        return;
    }
    chip_ui.target = (u32)video.base;
    xo_netlog_line(xo_xe_edram_ready() ? "INTERFACE PAR LA PUCE : LA PUCE EST DEJA EN ROUTE"
                                       : "INTERFACE PAR LA PUCE : MISE EN ROUTE DE LA PUCE (ETAPES 1 A 3)");
    boot_screen_say("PUCE GRAPHIQUE");          /* V1.24.1: under the logo, in its own colour, not black. */
    u32 code = chip_scene(&shown, boot_screen_on ? chip_color(BOOT_GROUND_RGB) : 0xff000000u);
    u32 n = put(line, 0, "INTERFACE PAR LA PUCE : DEPART ");
    n = put_hex(line, n, code, 2);
    n = put(line, n, " LIGNE ");
    put_hex(line, n, draw_report.line, 8);
    xo_netlog_line(line);
    u32 right = !code && chip_ui_check(&worst);
    n = put(line, 0, "INTERFACE PAR LA PUCE : VERIFICATION ");
    n = put(line, n, right ? "BONNE, DEMI-POINT " : "MAUVAISE, ECART AU PLUS ");
    put_dec(line, n, right ? chip_ui.shift : worst);
    xo_netlog_line(line);
    if (!right) {
        xo_xe_scene_end();
        xo_netlog_line("INTERFACE PAR LA PUCE : NON, LE PROCESSEUR DESSINE");
        xo_menu_set_chip(1, 0);
        face.pending = 1;
        return;
    }
    chip_ui.on = 1;
    chip_ui.checked = 1;
    chip_ui.lost = chip_ui.face_ready = 0;
    face.pending = 1;
    chip_slide_boot();                          /* V1.63.0. */
    xo_netlog_line("INTERFACE PAR LA PUCE : OUI");
    xo_menu_set_chip(1, 1);
}

/* Another user of the chip was there: its scene and its square again. */
static void chip_ui_again(void) {
    struct xo_gpu_screen shown;
    slide.on = slide.arrow_on = chip_ui.scene_on = 0;       /* V1.63.1: the scene is new; nothing of the slide's until its bands. */
    focus.mode = focus.on = focus.due = focus.asked = 0;    /* V1.66.0: the face is drawn again, and its chosen card. */
    if (!chip_shows_ours(&shown) || chip_scene(&shown, 0xff000000u)) {
        chip_ui.lost = 1;
        chip_ui_off(0xfeu);
        return;
    }
    if (chip_ui.recheck) {
        /* V1.62.0 (lot 6): the screen was set anew while running (the 1080p's trial, its way back): the chip was
         * taken for good as before. The power-on's check again (chip_ui_check: into the hidden image, read
         * back); wrong, and the processor draws. */
        char line[XO_NETLOG_WIDTH];
        u32 worst = 0xffu, right = chip_ui_check(&worst);
        chip_ui.recheck = 0;
        u32 n = put(line, 0, "INTERFACE PAR LA PUCE : APRES LE NOUVEL ECRAN, VERIFICATION ");
        n = put(line, n, right ? "BONNE, DEMI-POINT " : "MAUVAISE, ECART AU PLUS ");
        put_dec(line, n, right ? chip_ui.shift : worst);
        xo_netlog_line(line);
        if (!right) {
            chip_ui.lost = chip_ui.checked = 0;
            chip_ui_off(0xfcu);
            return;
        }
    } else {
        chip_ui_corners(chip_ui.shift);
        chip_ui.mesh = xo_xe_scene_mesh(chip_ui_quad, 4, chip_ui_square, 6);
    }
    if (!chip_ui.mesh) {
        chip_ui.lost = 0;
        chip_ui_off(0xfdu);
        return;
    }
    chip_ui.lost = chip_ui.face_ready = 0;
    face.pending = 1;
    /* V1.63.0: the scene is new: the slide's bands again (checked at power-on). */
    slide.on = slide.known = 0;
    if (slide.right && !chip_slide_meshes()) {
        slide.right = 0;
        xo_netlog_line("INTERFACE PAR LA PUCE : GLISSEMENTS NON (LA PUCE REFUSE LEURS BANDES)");
    }
    xo_netlog_line("INTERFACE PAR LA PUCE : REPRISE APRES UN AUTRE USAGE DE LA PUCE");
}

/* Réglages › Avancé: on or off, kept on the key; never from a press sent by the PC. */
static void chip_ui_setting(void) {
    if (loop.remote_until) {
        xo_netlog_line("INTERFACE PAR LA PUCE : REGLAGE REFUSE (APPUI VENU DU PC)");
        xo_menu_set_chip(chip_ui.wanted, chip_ui.on);
        return;
    }
    chip_ui.wanted = xo_menu_chip_wanted();
    if (!chip_ui.wanted && chip_ui.on) chip_ui_off(0);
    if (chip_ui.wanted && !chip_ui.on) chip_ui.tried = 0;  /* Tried again from the main menu. */
    xo_menu_set_chip(chip_ui.wanted, chip_ui.on);
    settings_save();
}
#endif

static u32 api_g3d_mesh(const float *vertices, u32 vertex_count, const unsigned short *indices, u32 index_count) {
    return g3d.on ? xo_xe_scene_mesh(vertices, vertex_count, indices, index_count) : 0;
}

static u32 api_g3d_draw(u32 mesh, const float *pose, const float *light) {
    u32 offset = 0, bytes = 0;
    if (!g3d.on) return 0;
    /* What the program drew since the last time goes to memory: the chip reads it there. */
    if (g3d.stale) {
        xo_gfx_dirty(&offset, &bytes);
        xo_flush_framebuffer(XO_BACK_BASE, video.bytes);
        g3d.stale = 0;
    } else if (xo_gfx_dirty(&offset, &bytes)) {
        xo_flush_framebuffer(XO_BACK_BASE + offset, bytes);
    }
    return xo_xe_scene_draw(mesh, (const u32 *)pose, (const u32 *)light, XO_BACK_BASE);
}

/* What the chip drew is gone from the screen: the program's own picture
 * is shown again, as it would be without 3D. */
static void g3d_leave(void) {
    g3d.on = g3d.chip = 0;
    xo_xe_scene_end();
    xo_gfx_touch_all();
    api_gfx_present();
}

static u32 api_g3d_show(void) {
    char line[XO_NETLOG_WIDTH];
    if (!g3d.on) return 0;
    blank_begins();                             /* Begun as the screen ends an image, as the cube of step 6. */
    u32 code = xo_xe_scene_show(g3d.color, &draw_report);
    if (!code) return 1;
    u32 n = put(line, 0, "3D : PROGRAMME, ARRET ");
    n = put_hex(line, n, code, 2);
    n = put(line, n, " LIGNE ");
    n = put_hex(line, n, draw_report.line, 8);
    n = put(line, n, " IMAGES ");
    put_hex(line, n, draw_report.frames, 8);
    xo_netlog_line(line);
    g3d_leave();
    return 0;
}

static void api_g3d_end(void) {
    if (g3d.on) g3d_leave();
}

/* ---- V1.49.0 (the user's "A, par la puce" then "Oui, commence", 10 December 2026): the graphics chip for the
 * program (docs/PUCE-PROGRAMMES.md, services of version 18). It is 3D's way in every other respect: one user
 * of the chip at a time, started as g3d_start starts it (a line in the journal first), let go behind the menu,
 * at gfx_end and at the program's end (g3d_let_go, g3d_leave). What the program gives is read once into the
 * kernel's own memory, then checked (kernel/chip_check.c) before libxenon's code (kernel/xe_draw.c) sees it. */
#define CHIP_SAID_MOST 8u                       /* Refusals told to the journal, for each program's chip. */
static u32 *chip_copy, chip_said;

static u32 api_chip_start(u32 rgb) {
    if (g3d.on) return 0;
    chip_for_program = 1;
    u32 taken = api_g3d_start(rgb);
    chip_for_program = 0;
    if (!taken) return 0;
    g3d.chip = 1;
    chip_said = 0;
    return 1;
}

static void chip_refused(const char *what, u32 code, u32 at) {
    char line[XO_NETLOG_WIDTH];
    if (chip_said >= CHIP_SAID_MOST) return;
    chip_said++;
    u32 n = put(line, 0, what);
    n = put_hex(line, n, code, 2);
    n = put(line, n, " A ");
    put_hex(line, n, at, 8);
    xo_netlog_line(line);
}

/* `program`: the one served (its addresses its own), or XO_PROGRAMS for one with all rights on thread 0. */
static u32 chip_memory(void *context, u32 address, u32 bytes, u32 align) {
    u32 program = *(const u32 *)context;
    if (!address || !bytes || (address & (align - 1u)) || bytes > 0u - address) return 0;
    if (program < XO_PROGRAMS && opened[program].protected) return xo_user_memory(program, address, bytes, align);
    return address;                             /* All rights: the machine's own addresses. */
}

static u32 chip_shader_of(void *context, u32 number, u32 kind, u32 *stride) {
    (void)context;
    return xo_xe_chip_kind(number, kind, stride);
}

static u32 api_chip_shader(u32 shader, u32 bytes, u32 kind, u32 format, u32 elements, u32 program) {
    u32 local[3u * XO_CHIP_ELEMENTS_MOST], why = 0;
    (void)program;                              /* Both addresses were made the machine's before (kernel/user.c). */
    if (!g3d.on || !g3d.chip || !shader || elements > XO_CHIP_ELEMENTS_MOST || (elements && !format)) return 0;
    for (u32 i = 0; i < 3u * elements; ++i) local[i] = ((const volatile u32 *)format)[i];
    u32 number = xo_xe_chip_shader((const u8 *)shader, bytes, kind, local, elements, &why);
    if (!number) chip_refused("PUCE : PROGRAMME DE DESSIN REFUSE, RAISON ", why & 0xffu, why >> 8);
    return number;
}

static u32 api_chip_run(u32 list, u32 words, u32 program) {
    char line[XO_NETLOG_WIDTH];
    u32 at = 0, last = 0;
    if (!g3d.on || !g3d.chip || !xo_xe_chip_on()) return XO_CHIP_STATE;
    if (!list || !words || words > XO_CHIP_LIST_MOST) return XO_CHIP_LIST;
    if (document.game) {                        /* V1.72.0: a game drawn by the chip is on the image too. */
        document.emu_seen = 1;
        document.emu_seen_ms = loop.uptime_ms;
    }
    if (!chip_copy) chip_copy = (u32 *)xo_heap_take(XO_CHIP_LIST_MOST * 4u, XO_OWNER_KERNEL);
    if (!chip_copy) return XO_CHIP_LIST;
    for (u32 i = 0; i < words; ++i) chip_copy[i] = ((const volatile u32 *)list)[i];  /* Read once. */
    struct xo_chip_rules rules = {&program, chip_memory, chip_shader_of};
    u32 code = xo_chip_list(chip_copy, words, &rules, &at);
    if (code) {
        chip_refused("PUCE : LISTE REFUSEE, RAISON ", code, at);
        return code | ((at > 0xffffu ? 0xffffu : at) << 16);
    }
    for (u32 i = 0; i < words; i += 1u + (chip_copy[i] & 0xffffffu)) last = chip_copy[i] >> 24;
    if (last == XO_CHIP_SHOW) blank_begins();   /* Begun as the screen ends an image, as g3d_show does. */
    code = xo_xe_chip_run(chip_copy, words, &draw_report);
    if (!code) return XO_CHIP_OK;
    u32 n = put(line, 0, "PUCE : PROGRAMME, ARRET ");
    n = put_hex(line, n, code, 2);
    n = put(line, n, " LIGNE ");
    n = put_hex(line, n, draw_report.line, 8);
    n = put(line, n, " IMAGES ");
    put_hex(line, n, draw_report.frames, 8);
    xo_netlog_line(line);
    g3d_leave();
    return XO_CHIP_STATE;
}

static void api_chip_end(void) {
    if (g3d.on && g3d.chip) g3d_leave();
}

/* ---- the system management controller, listened to (docs/ALIMENTATION.md) ----
 * Its clock is asked for; what it says by itself (a button of the console,
 * a key of the remote control, the tray) is kept, shown and logged. Nothing
 * is ordered: no light, no tray, no fan, and the clock is never set. */
#define POWER_KEPT 5u                           /* Five shown: the page keeps room for the disk's line (M84). */
static struct {
    u32 kind, code, first, second, at;
} power_seen[POWER_KEPT];
static u32 power_count, power_total;

/* The keys of the remote control that do what the pad does; the codes are
 * those of libxenon's xenon_smc.h. */
static const char *remote_key(u32 key, u32 *buttons) {
    *buttons = 0;
    switch (key) {
    case 0x1eu: *buttons = XO_PAD_UP; return "HAUT";
    case 0x1fu: *buttons = XO_PAD_DOWN; return "BAS";
    case 0x20u: *buttons = XO_PAD_LEFT; return "GAUCHE";
    case 0x21u: *buttons = XO_PAD_RIGHT; return "DROITE";
    case 0x22u: *buttons = XO_PAD_A; return "OK";
    case 0x23u: *buttons = XO_PAD_B; return "RETOUR";
    case 0x66u: *buttons = XO_PAD_A; return "A";
    case 0x25u: *buttons = XO_PAD_B; return "B";
    case 0x68u: *buttons = XO_PAD_X; return "X";
    case 0x26u: *buttons = XO_PAD_Y; return "Y";
    default: return "";
    }
}

static const char *power_kind(u32 kind) {
    return kind == XO_SMC_POWER ? "ALIMENTATION " : kind == XO_SMC_REMOTE ? "TELECOMMANDE "
         : kind == XO_SMC_TRAY ? "TIROIR " : "MESSAGE ";
}

static void smc_listen(void) {
    char line[XO_NETLOG_WIDTH];
    struct xo_smc_event event;
    if (!smcserve.on) xo_smc_poll();            /* Else the interrupt's loop reads them (M78). */
    while (xo_smc_event(&event)) {
        if (power_count == POWER_KEPT) {            /* The oldest goes. */
            for (u32 i = 1; i < POWER_KEPT; ++i) {
                power_seen[i - 1u].kind = power_seen[i].kind;
                power_seen[i - 1u].code = power_seen[i].code;
                power_seen[i - 1u].first = power_seen[i].first;
                power_seen[i - 1u].second = power_seen[i].second;
                power_seen[i - 1u].at = power_seen[i].at;
            }
            power_count--;
        }
        power_seen[power_count].kind = event.kind;
        power_seen[power_count].code = event.code;
        power_seen[power_count].first = event.first;
        power_seen[power_count].second = event.second;
        power_seen[power_count].at = loop.uptime_ms / 1000u;
        power_count++;
        power_total++;
        power_changed = 1;
        if (event.kind == XO_SMC_TRAY) {
            xo_disk_tray(loop.uptime_ms);       /* The disc's page reads it again (M100). */
            cd_tray();                          /* V1.82.4: MusicBrainz no longer asked about a disc taken out. */
            disc_seen.due = 1;                  /* V1.79.0: and the menu says what was put in. */
            disc_seen.at = loop.uptime_ms + DISC_SEEN_FIRST_MS;
            disc_seen.tries = disc_seen.from_boot = 0;
            disc_seen.since = loop.uptime_ms;   /* V1.82.2: each answer of the drive from now on is said. */
            disc_seen.heard = DISC_HEARD_NONE;
        }
        u32 buttons = 0;
        const char *name = event.kind == XO_SMC_REMOTE ? remote_key(event.second, &buttons) : "";
        u32 n = put(line, 0, "CONTROLEUR : ");
        n = put(line, n, power_kind(event.kind));
        n = put_hex(line, n, event.code, 2);
        n = put(line, n, " ");
        n = put_hex(line, n, event.first, 2);
        n = put(line, n, " ");
        n = put_hex(line, n, event.second, 2);
        n = put(line, n, " ");
        put(line, n, name);
        xo_netlog_line(line);
        if (buttons) press_for(buttons);            /* The remote control does what the pad does. */
    }
}

static u32 put_two(char *out, u32 n, u32 value) {
    out[n++] = (char)('0' + value / 10u % 10u);
    out[n++] = (char)('0' + value % 10u);
    out[n] = 0;
    return n;
}

/* "30/11/2026 21:41:07" from the controller's clock; 0 when it answered. */
#define CLOCK_TEXT 24u
static u32 clock_text(char out[CLOCK_TEXT], u32 *year) {
    u32 seconds = 0, milliseconds = 0, code = xo_smc_clock(&seconds, &milliseconds);
    struct xo_date date;
    out[0] = 0;
    if (code) return code;
    xo_date_from_seconds(seconds + XO_SMC_CLOCK_BASE, &date);
    u32 n = put_two(out, 0, date.day);
    n = put_in(out, CLOCK_TEXT, n, "/");
    n = put_two(out, n, date.month);
    n = put_in(out, CLOCK_TEXT, n, "/");
    n = put_two(out, n, date.year / 100u);
    n = put_two(out, n, date.year);
    n = put_in(out, CLOCK_TEXT, n, " ");
    n = put_two(out, n, date.hour);
    n = put_in(out, CLOCK_TEXT, n, ":");
    n = put_two(out, n, date.minute);
    n = put_in(out, CLOCK_TEXT, n, ":");
    put_two(out, n, date.second);
    if (year) *year = date.year;
    return 0;
}

/* The date of a FATX entry from the controller's clock (M88), as the
 * Free60 wiki describes it: the year from 1980, month, day, hour, minute
 * and seconds by two, high bits first. 0 when the clock did not answer. */
static u32 fatx_stamp(void) {
    u32 seconds = 0, milliseconds = 0;
    struct xo_date date;
    if (xo_smc_clock(&seconds, &milliseconds)) return 0;
    xo_date_from_seconds(seconds + XO_SMC_CLOCK_BASE, &date);
    if (date.year < 1980u || date.year > 2107u) return 0;
    return (date.year - 1980u) << 25 | date.month << 21 | date.day << 16 | date.hour << 11 | date.minute << 5
           | date.second / 2u;
}

/* The one write to the hard disk (M88, the user's decision, step 2 of the
 * writing series): the folder XENONOS, after the confirmation on the
 * screen of the hard disk's files. The journal says what was written,
 * never any other name. */
static void hdd_home(void) {
    char line[XO_NETLOG_WIDTH];
    u32 stamp = fatx_stamp(), written = 0;
    xo_netlog_line("DISQUE DUR : ECRITURE CONFIRMEE, CREATION DU DOSSIER XENONOS");
    u32 code = xo_disk_make_home(stamp, &written);
    u32 n = put(line, 0, code ? "DISQUE DUR : ECRITURE ARRETEE, CODE " : "DISQUE DUR : DOSSIER XENONOS CREE");
    if (code) n = put_dec(line, n, code);
    n = put(line, n, ", ");
    n = put_dec(line, n, written);
    put(line, n, " SECTEURS ECRITS");
    xo_netlog_line(line);
    xo_files_after_home(code, written);
}

/* The second write (M89, step 3): BONJOUR.TXT inside XENONOS, after the
 * confirmation on the screen of that folder; read back after. Its text says
 * who wrote it and when, by the console's clock. */
static void hdd_note(void) {
    char line[XO_NETLOG_WIDTH], when[CLOCK_TEXT], note[256];
    u32 stamp = fatx_stamp(), written = 0, same = 0;
    u32 n = put(note, 0, "Bonjour !\r\nCe fichier a ete ecrit par XenonOS " XO_VERSION " sur le disque dur\r\n");
    n = put(note, n, "de la Xbox 360, le ");
    n = put(note, n, clock_text(when, 0) ? "(date inconnue)" : when);
    n = put(note, n, " (horloge de la console).\r\n");
    xo_netlog_line("DISQUE DUR : ECRITURE CONFIRMEE, FICHIER XENONOS/BONJOUR.TXT");
    u32 code = xo_disk_make_note(stamp, (const u8 *)note, n, &written, &same);
    u32 k = put(line, 0, code ? "DISQUE DUR : ECRITURE ARRETEE, CODE "
                       : same ? "DISQUE DUR : BONJOUR.TXT ECRIT, RELU IDENTIQUE"
                              : "DISQUE DUR : BONJOUR.TXT ECRIT, PAS RELU IDENTIQUE");
    if (code) k = put_dec(line, k, code);
    k = put(line, k, ", ");
    k = put_dec(line, k, written);
    put(line, k, " SECTEURS ECRITS");
    xo_netlog_line(line);
    xo_files_after_note(code, written, same);
}

/* The third write (M90, step 4a): the four standard folders inside XENONOS,
 * after the confirmation on the screen of that folder. */
static void hdd_folders(void) {
    char line[XO_NETLOG_WIDTH];
    u32 written = 0, made = 0, already = 0;
    xo_netlog_line("DISQUE DUR : ECRITURE CONFIRMEE, DOSSIERS IMAGES MUSIQUE VIDEOS TEXTES");
    u32 code = xo_disk_make_folders(fatx_stamp(), &written, &made, &already);
    u32 n = put(line, 0, code ? "DISQUE DUR : ECRITURE ARRETEE, CODE " : "DISQUE DUR : DOSSIERS CREES ");
    n = put_dec(line, n, code ? code : made);
    if (code) {
        n = put(line, n, ", CREES ");
        n = put_dec(line, n, made);
    }
    n = put(line, n, ", DEJA LA ");
    n = put_dec(line, n, already);
    n = put(line, n, ", ");
    n = put_dec(line, n, written);
    put(line, n, " SECTEURS ECRITS");
    xo_netlog_line(line);
    xo_files_after_folders(code, written, made, already);
}

/* The copy (M92, step 4b): a file of the USB key into XENONOS, after the
 * confirmation on the key's page; B stops it, and everything taken is
 * given back. Never with a program open. The journal says where to and
 * how much, never the file's name. */
static u32 copy_shown, copy_previous;
static const char *copy_folder;
static const struct xo_disk_many *copy_many_now;    /* V1.8.0: which file of how many. */

static void copy_screen(u32 done, u32 size) {
    u32 big = size >= 10u * 1048576u, key = xo_disk_source() == XO_DISK_HARD;   /* V1.31.0: onto the key. */
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts(key ? "COPIE SUR LA CLE USB\n\n" : "COPIE SUR LE DISQUE DUR\n\n");
    xo_console_color(XO_WHITE);
    xo_console_puts(key ? "VERS CLE USB" : "VERS XENONOS");
    if (copy_folder[0]) {
        xo_console_putc('/');
        xo_console_puts(copy_folder);
    }
    if (copy_many_now && copy_many_now->total > 1u) {
        xo_console_puts("\nFICHIER ");
        xo_console_dec(copy_many_now->index + 1u);
        xo_console_puts(" SUR ");
        xo_console_dec(copy_many_now->total);
    }
    xo_console_puts("\n\n");
    xo_console_dec(big ? done >> 20 : done >> 10);
    xo_console_puts(big ? " MO SUR " : " KO SUR ");
    xo_console_dec(big ? size >> 20 : size >> 10);
    xo_console_puts(big ? " MO\n" : " KO\n");
    xo_console_color(XO_GREY);
    xo_console_puts("\nB : ARRETER (TOUT CE QUI EST PRIS EST RENDU)\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
    publish();
}

static u32 copy_tick(u32 done, u32 size) {
    step();
    u32 now = pad_buttons(), pressed = now & ~copy_previous;
    copy_previous = now;
    if (done - copy_shown >= 1048576u || done == size) {
        copy_shown = done;
        copy_screen(done, size);
    }
    return (pressed & XO_PAD_B) != 0;
}

static void hdd_copy(void) {
    char line[XO_NETLOG_WIDTH];
    static struct xo_disk_many many;
    const struct xo_fat_entry *list = 0;
    u32 rip = 0, count = xo_files_copy_list(&list, &rip), start = loop.uptime_ms, waits_before[3], waits_after[3];
    if (programs_open() || !count) {
        xo_netlog_line("DISQUE DUR : COPIE, RIEN FAIT (UN PROGRAMME EST OUVERT)");
        xo_files_after_copy(XO_DISK_COPY_REFUSED, 0, 0);
        return;
    }
    loop.working++;                             /* M100: the pad's buttons go to the copy only (an A went to the menu). */
    copy_folder = xo_files_copy_folder();      /* Chosen with X, or by its kind (M97). */
    u32 track = xo_disk_source() == XO_DISK_DISC && xo_disk_audio();
    u32 size = 0;
    xo_disk_copy_heads(track ? rip_head : 0);   /* V1.82.0: each track with its titles in its head. */
    for (u32 i = 0; i < count; ++i) size += xo_disk_copy_size(&list[i]);
    u32 to_key = xo_disk_source() == XO_DISK_HARD;  /* V1.31.0: from the hard disk onto the key. */
    u32 key_before[3], key_after[3];
    xo_disk_key_counts(key_before);
    xo_netlog_line(to_key ? "CLE USB : COPIE DEPUIS LE DISQUE DUR"
                   : xo_disk_source() == XO_DISK_KEY ? "DISQUE DUR : COPIE DEPUIS LA CLE USB"
                   : rip && xo_disk_album_folder()[0] ? "DISQUE DUR : COPIE DE TOUT LE CD, EN WAV, AU NOM DE L'ALBUM ET DES TITRES"
                   : rip ? "DISQUE DUR : COPIE DE TOUT LE CD, EN WAV"
                   : track ? "DISQUE DUR : COPIE D'UNE PISTE DU CD, EN WAV" : "DISQUE DUR : COPIE DEPUIS LE DISQUE");
    u32 n = put(line, 0, to_key ? "CLE USB : COPIE CONFIRMEE" : "DISQUE DUR : COPIE CONFIRMEE VERS XENONOS");
    if (copy_folder[0] && !to_key) {
        n = put(line, n, "/");
        n = put(line, n, copy_folder);
    }
    n = put(line, n, ", ");
    n = put_dec(line, n, count);
    n = put(line, n, count > 1u ? " FICHIERS, " : " FICHIER, ");
    n = put_dec(line, n, size);
    put(line, n, " OCTETS");
    xo_netlog_line(line);
    copy_shown = 0;
    copy_previous = 0xffffu;                    /* A still held from the confirmation stops nothing. */
    many.total = count;
    many.index = 0;
    copy_many_now = &many;
    copy_screen(0, xo_disk_copy_size(&list[0]));
    xo_hdd_waits(waits_before);
    /* V1.8.0: one or several, a name taken becoming "name (2)" (kernel/disk.c). */
    u32 code = xo_disk_copy_many(list, count, xo_files_copy_destination(), rip, fatx_stamp(), copy_tick, &many);
    u32 written = many.written, stopped = many.stopped;
    xo_hdd_waits(waits_after);
    copy_many_now = 0;
    n = put(line, 0, to_key ? "CLE USB : " : "DISQUE DUR : ");
    n = put(line, n, code ? "COPIE ARRETEE, CODE " : stopped ? "COPIE ARRETEE PAR B, EN COURS RENDU" : "COPIE FAITE");
    if (code) n = put_dec(line, n, code);
    n = put(line, n, ", ");
    n = put_dec(line, n, many.done);
    n = put(line, n, " SUR ");
    n = put_dec(line, n, count);
    n = put(line, n, ", RENOMMES ");
    n = put_dec(line, n, many.renamed);
    n = put(line, n, ", ");
    n = put_dec(line, n, written);
    n = put(line, n, " SECTEURS ECRITS EN ");
    n = put_dec(line, n, (loop.uptime_ms - start) / 1000u);
    put(line, n, " S");
    xo_netlog_line(line);
    /* How fast, and how the driver waited (M93). */
    u32 seconds = (loop.uptime_ms - start) / 1000u;
    if (to_key) {                               /* V1.31.1: what the key was sent. */
        xo_disk_key_counts(key_after);
        n = put(line, 0, "CLE USB : ECRITURES ");
        n = put_dec(line, n, key_after[0] - key_before[0]);
        n = put(line, n, ", DONT EN SERIE ");
        n = put_dec(line, n, key_after[1] - key_before[1]);
        n = put(line, n, ", VIDAGES ");
        put_dec(line, n, key_after[2] - key_before[2]);
        xo_netlog_line(line);
    }
    n = put(line, 0, to_key ? "CLE USB : " : "DISQUE DUR : ");
    n = put_dec(line, n, written / 2u / (seconds ? seconds : 1u));
    n = put(line, n, " KO/S ECRITS, ATTENTES ");
    n = put_dec(line, n, waits_after[0] - waits_before[0]);
    n = put(line, n, ", ETATS LUS ");
    n = put_dec(line, n, waits_after[1] - waits_before[1]);
    n = put(line, n, ", PAUSES ");
    put_dec(line, n, waits_after[2] - waits_before[2]);
    xo_netlog_line(line);
    if (track && written) {                     /* M105: how the drive gave the sound (M106: when it did). */
        n = put(line, 0, "DISQUE : SON LU PAR ");
        n = put_dec(line, n, xo_disk_copy_run());
        put(line, n, xo_disk_copy_run() > 1u ? " SECTEURS A LA FOIS" : " SECTEUR A LA FOIS (LE LECTEUR REFUSE PLUS)");
        xo_netlog_line(line);
    }
    xo_disk_copy_heads(0);
    loop.working--;
    if (count == 1u && !many.renamed && !many.made[0]) xo_files_after_copy(code, written, stopped);
    else xo_files_after_copy_many(&many);
}

static void change_log(const char *what, u32 code, u32 written);

/* V1.31.0: where the browser's commands write: the key while it is shown, else the hard disk. */
static void place_line(const char *what) {
    char line[XO_NETLOG_WIDTH];
    u32 n = put(line, 0, xo_disk_source() == XO_DISK_KEY ? "CLE USB : " : "DISQUE DUR : ");
    put(line, n, what);
    xo_netlog_line(line);
}

/* V1.8.0 (the user's request): a new folder inside XENONOS, confirmed on screen. */
static void hdd_new_folder(void) {
    const char *path = xo_files_new_folder();
    u32 written = 0, code = XO_DISK_PROGRAM_OPEN;
    if (programs_open() || !path) {
        place_line("NOUVEAU DOSSIER, RIEN FAIT (UN PROGRAMME EST OUVERT)");
    } else {
        place_line("NOUVEAU DOSSIER CONFIRME");
        code = xo_disk_new_folder(path, fatx_stamp(), &written);
        change_log("NOUVEAU DOSSIER", code, written);
    }
    xo_files_after_new_folder(code, written);
}

/* The network's page (M101): the cable's and the Wi-Fi's addresses, their
 * leases; Y asks them again. Nothing leaves the home network. */
static void console_address(u32 a) {
    xo_console_dec(a >> 24);
    xo_console_putc('.');
    xo_console_dec((a >> 16) & 255u);
    xo_console_putc('.');
    xo_console_dec((a >> 8) & 255u);
    xo_console_putc('.');
    xo_console_dec(a & 255u);
}

static void lease_lines(const struct xo_dhcp_client *c, u32 shown) {
    xo_console_puts("  ADRESSE : ");
    console_address(shown);
    xo_console_puts(c->address ? " (DONNEE PAR LA BOX)\n" : shown == XO_NET_ADDRESS ? " (FIXE)\n" : "\n");
    if (c->address) {
        xo_console_puts("  BAIL : ");
        xo_console_dec(c->seconds);
        xo_console_puts(" S");
        if (c->state == XO_DHCP_RENEWING) {
            xo_console_puts(", REDEMANDE EN COURS\n");
        } else {
            xo_console_puts(", REDEMANDE DANS ");
            xo_console_dec(xo_dhcp_renews_in(c, loop.uptime_ms) / 1000u);
            xo_console_puts(" S\n");
        }
        xo_console_puts("  BOX : ");
        console_address(c->router);
        xo_console_putc('\n');
    } else if (c->state == XO_DHCP_SELECTING || c->state == XO_DHCP_REQUESTING) {
        xo_console_puts("  DEMANDE A LA BOX EN COURS\n");
    } else if (c->state == XO_DHCP_GAVE_UP) {
        xo_console_puts("  AUCUNE BOX N'A REPONDU\n");
    }
}

LITTLE static void net_page(void) {
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts("RESEAU\n\n");
    xo_console_color(XO_WHITE);
    xo_console_puts(loop.net_link ? "CABLE : BRANCHE\n" : "CABLE : NON BRANCHE\n");
    if (loop.net_link) lease_lines(&wired_dhcp, xo_net_wired());
    xo_console_puts(xo_wifi_online() ? "\nWIFI : CONNECTE\n" : "\nWIFI : NON CONNECTE\n");
    if (xo_wifi_online()) {
        lease_lines(xo_wifi_dhcp(), xo_wifi_dhcp()->address);
        xo_console_puts("  CLE DE GROUPE RENOUVELEE : ");        /* M102: a count, never the key. */
        xo_console_dec(xo_wifi_group_renewals());
        xo_console_puts(" FOIS\n");
    }
    xo_console_color(XO_GREY);
    if (!inet.open) {
        xo_console_puts("\nINTERNET : FERME. RIEN NE SORT DE LA MAISON.\n");
    } else {
        xo_console_color(XO_WHITE);
        xo_console_puts("\nINTERNET : OUVERT. LE NOYAU N'Y DEMANDE QUE DEUX NOMS :\n");
        xo_console_puts("  GNUDB.GNUDB.ORG (LES TITRES DES CD), POOL.NTP.ORG (L'HEURE)\n");
        xo_console_puts(net_time.known ? "  HEURE : PRISE SUR INTERNET\n" : "  HEURE : CELLE DE LA CONSOLE\n");
        if (inet.state == XO_INET_DONE && inet.found && !inet.timing) {    /* M104: the name, then the page. */
            xo_console_puts("  ADRESSE : ");
            console_address(inet.found);
            xo_console_puts(inet_route == 1u ? " (PAR LE CABLE)\n" : " (PAR LE WIFI)\n");
        }
        if (inet.state == XO_INET_DONE && inet.page.status && !inet.timing) {
            xo_console_puts("  PAGE : HTTP ");
            xo_console_dec(inet.page.status);
            xo_console_puts(", ");
            xo_console_dec(inet.page.body_bytes);
            xo_console_puts(" OCTETS EN ");
            xo_console_dec(inet.took_ms);
            xo_console_puts(" MS\n");
            if (inet.page.line_bytes) {
                xo_console_puts("  \"");
                xo_console_puts(inet.page.line);
                xo_console_puts("\"\n");
            }
        }
        if (inet.result != XO_INET_PAGE && (inet.result || inet.state != XO_INET_IDLE)) {
            xo_console_puts("  ");
            xo_console_puts(inet_reason(inet.result));
            xo_console_putc('\n');
        }
        xo_console_color(XO_GREY);
    }
    if (inet_note) xo_console_puts(inet_note);
    xo_console_puts(loop.remote_open ? "\nCOMMANDES DU PC : OUVERTES\n  (TOUT APPAREIL DE LA MAISON PEUT LIRE ET APPUYER)\n"
                                     : "\nCOMMANDES DU PC : FERMEES (LE JOURNAL SORT TOUJOURS)\n");
    xo_console_puts("\nX : RELIRE   Y : REDEMANDER LES ADRESSES   B : RETOUR\n");
    xo_console_puts(inet.open ? "A : NOM ET PAGE DE GNUDB   START : FERMER INTERNET\n" : "START : OUVRIR INTERNET\n");
    xo_console_puts(loop.remote_open ? "BACK : FERMER LES COMMANDES DU PC\n" : "BACK : OUVRIR LES COMMANDES DU PC\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
}

/* M107: a Wi-Fi link lost by itself is joined again, later and later
 * (xo_wifi_retry_wait), from the main menu or the network's page only. */
static void wifi_retry_plan(u32 attempt) {
    char line[XO_NETLOG_WIDTH];
    u32 wait = xo_wifi_retry_wait(attempt);
    loop.wifi_retry = attempt;
    loop.wifi_retry_from = loop.uptime_ms;
    loop.wifi_retry_wait = wait;
    loop.wifi_retrying = wait != 0;
    if (!wait) {
        xo_netlog_line("WIFI : RECONNEXION ABANDONNEE (Y SUR LA PAGE RESEAU POUR REESSAYER)");
        return;
    }
    log_number(line, "WIFI : NOUVEL ESSAI DE RECONNEXION DANS ", wait / 1000u, " S");
    xo_netlog_line(line);
}

/* V1.6.0 (step 1): between two commands of the key (the backup, a copy,
 * a picture read), the Wi-Fi's frames taken now and then, so that the
 * module never fills up while the kernel is busy elsewhere. At most every
 * 10 ms; nothing else of the loop's turn (no screen, no command). */
static u32 usb_turn_at, usb_turn_inside;
static void usb_storage_turn(void) {
    if (usb_turn_inside || !xo_wifi_online() || timebase_low() - usb_turn_at < XO_TIMEBASE_HZ / 100u) return;
    usb_turn_inside = 1;
    usb_turn_at = timebase_low();
    xo_wifi_service(0);
    usb_turn_inside = 0;
}

/* V1.5.4: the module's trial and the scan leave the link on purpose
 * (xo_wifi_disconnect: "WIFI : DECONNECTE"), and nothing joined it again:
 * on the console the Wi-Fi stayed off after the trial. Now the remembered
 * network is joined again the M107 way, at once, as soon as the menu or the
 * network's page is back (unless another network is joined meanwhile). */
static void wifi_rejoin_later(u32 was_online) {
    if (!was_online || xo_wifi_online()) return;
    xo_netlog_line("WIFI : QUITTE POUR L'ESSAI OU LA RECHERCHE, REJOINT AU RETOUR AU MENU");
    loop.wifi_retrying = 1;
    loop.wifi_retry = 0;
    loop.wifi_retry_from = loop.uptime_ms;
    loop.wifi_retry_wait = 0;
}

static void wifi_retry_now(void) {
    char line[XO_NETLOG_WIDTH];
    log_number(line, "WIFI : ESSAI DE RECONNEXION ", loop.wifi_retry + 1u, "");
    xo_netlog_line(line);
    u32 result = wifi_reconnect();
    if (!xo_wifi_online() && result == 0u && !loop.wifi_restarted) {
        /* V1.6.0 (step 3): no remembered network heard: the module may be
         * deaf (seen after a lost link). Started again once, as the
         * module's trial does (its own way in: xo_wifi_probe), then tried. */
        loop.wifi_restarted = 1;
        log_number(line, "WIFI : AUCUN RESEAU ENTENDU, MODULE REMIS EN ROUTE, RESULTAT ", xo_wifi_restart(), "");
        xo_netlog_line(line);
        result = wifi_reconnect();
    }
    if (xo_menu_screen() == XO_MENU_NETWORK) net_page();
    publish();
    if (xo_wifi_online()) {
        loop.wifi_retrying = 0;
        loop.wifi_restarted = 0;
        xo_netlog_line("WIFI : RECONNECTE APRES LA COUPURE");
    } else if (result == 3u) {
        loop.wifi_retrying = 0;
        xo_netlog_line("WIFI : AUCUN RESEAU RETENU, PAS DE RECONNEXION");
    } else {
        wifi_retry_plan(loop.wifi_retry + 1u);
    }
}

/* V1.46.0 (lot 4): a Wi-Fi link lost by itself was joined again from the menu or the network's page only: a
 * program that uses the network (the sockets, the network drive) waited for ever. While such a program is in
 * front, the remembered network is joined again at the times of the same plan; a program that does not use
 * the network is not held up for it. */
static void wifi_retry_in_program(void) {
    if (xo_wifi_losses() != loop.wifi_losses_seen) {
        loop.wifi_losses_seen = xo_wifi_losses();
        wifi_retry_plan(0);
    }
    if (!loop.wifi_retrying) return;
    if (xo_wifi_online()) {
        loop.wifi_retrying = 0;
        return;
    }
    if (!(socks_memory || nas_net_memory) || loop.working) return;
    if (loop.uptime_ms - loop.wifi_retry_from < loop.wifi_retry_wait) return;
    wifi_retry_now();
}

/* While the disc drive makes thread 0 wait (M100): the kernel lives (clock,
 * network, pad, screen), the menu takes no button, and B newly pressed
 * stops the wait. Never while a program is open, never inside itself. */
static u32 idle_previous, idle_inside;

static u32 disc_idle(void) {
    if (idle_inside || loop.app_running || programs_open()) return 0;
    idle_inside = 1;
    loop.working++;
    step();
    loop.working--;
    idle_inside = 0;
    u32 now = pad_buttons(), pressed = now & ~idle_previous;
    idle_previous = now;
    return (pressed & XO_PAD_B) != 0;
}

/* The reading speed of the disc (M98): the file under the cursor read twice,
 * XO_DVD_RUN sectors a READ, MEASURE_MOST at most, nothing kept, nothing
 * written. Since M99 (the user's decision) the first pass at the drive's own
 * speed, then the highest asked for (SET CD SPEED), then the second pass;
 * the waits of each pass are counted. B stops it. The journal never names
 * the file. */
#define MEASURE_MOST (8u << 20)
static u32 measure_shown, measure_previous, measure_pass;

static void measure_screen(u32 done, u32 size) {
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts("MESURE DE LA LECTURE DU DISQUE\n\n");
    xo_console_color(XO_WHITE);
    xo_console_puts(measure_pass == 1u ? "PASSE 1 SUR 2 : VITESSE DU LECTEUR\n\n"
                                       : "PASSE 2 SUR 2 : VITESSE MAXIMALE DEMANDEE\n\n");
    xo_console_dec(done >> 10);
    xo_console_puts(" KO SUR ");
    xo_console_dec(size >> 10);
    xo_console_puts(" KO\n");
    xo_console_color(XO_GREY);
    xo_console_puts("\nB : ARRETER (RIEN N'EST ECRIT)\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
    publish();
}

static u32 measure_tick(u32 done, u32 size) {
    step();
    u32 now = pad_buttons(), pressed = now & ~measure_previous;
    measure_previous = now;
    if (done - measure_shown >= 1048576u || done == size) {
        measure_shown = done;
        measure_screen(done, size);
    }
    return (pressed & XO_PAD_B) != 0;
}

static void disc_measure(void) {
    char line[XO_NETLOG_WIDTH];
    const struct xo_fat_entry *file = xo_files_selected();
    struct xo_files_measure m;              /* No structure copy: set field by field. */
    u32 before[3], after[3];
    m.code = m.stopped = 0;
    m.speed = 0xffffffffu;
    for (u32 i = 0; i < 2u; ++i) m.bytes[i] = m.ms[i] = m.pauses[i] = 0;
    if (!file) {
        m.code = XO_DVD_REFUSED;
        xo_files_after_measure(&m);
        return;
    }
    u32 size = file->size < MEASURE_MOST ? file->size : MEASURE_MOST;
    loop.working++;                             /* M100: the pad's buttons go to the measure only. */
    for (u32 pass = 0; pass < 2u && !m.code && !m.stopped; ++pass) {
        if (pass) {                             /* M99: the highest read speed, between the passes. */
            m.speed = xo_disk_disc_speed();
            u32 k = put(line, 0, "LECTEUR : VITESSE MAXIMALE DEMANDEE, ");
            if (!m.speed) {
                put(line, k, "ACCEPTEE");
            } else {
                k = put(line, k, "REFUSEE, CODE ");
                k = put_dec(line, k, m.speed);
                k = put(line, k, ", RAISON ");
                put_hex(line, k, xo_dvd_report()->speed_sense, 6);
            }
            xo_netlog_line(line);
        }
        u32 commands = xo_dvd_report()->commands, start = loop.uptime_ms;
        xo_dvd_waits(before);
        measure_pass = pass + 1u;
        measure_shown = 0;
        measure_previous = 0xffffu;             /* A button still held stops nothing. */
        measure_screen(0, size);
        m.code = xo_disk_measure(file, XO_DVD_RUN, MEASURE_MOST, measure_tick, &m.bytes[pass], &m.stopped);
        m.ms[pass] = loop.uptime_ms - start;
        xo_dvd_waits(after);
        m.pauses[pass] = after[2] - before[2];
        u32 n = put(line, 0, pass ? "LECTEUR : PASSE 2, " : "LECTEUR : PASSE 1, ");
        n = put_dec(line, n, m.bytes[pass] >> 10);
        n = put(line, n, " KO EN ");
        n = put_dec(line, n, m.ms[pass]);
        n = put(line, n, " MS, ");
        n = put_dec(line, n, xo_dvd_report()->commands - commands);
        n = put(line, n, " COMMANDES");
        if (m.code) {
            n = put(line, n, ", CODE ");
            put_dec(line, n, m.code);
        }
        xo_netlog_line(line);
        n = put(line, 0, pass ? "LECTEUR : PASSE 2, ATTENTES " : "LECTEUR : PASSE 1, ATTENTES ");
        n = put_dec(line, n, after[0] - before[0]);
        n = put(line, n, ", ETATS LUS ");
        n = put_dec(line, n, after[1] - before[1]);
        n = put(line, n, ", PAUSES ");
        put_dec(line, n, m.pauses[pass]);
        xo_netlog_line(line);
    }
    loop.working--;
    if (m.code == XO_DVD_STOPPED) {             /* B, while the drive made it wait (M100). */
        m.code = 0;
        m.stopped = 1;
    }
    xo_files_after_measure(&m);
}

/* Deleting and moving inside XENONOS (M97, step 5's second part), after
 * the confirmation on the screen of the hard disk's files; never with a
 * program open. The journal never names the file nor the folders. */
static void change_log(const char *what, u32 code, u32 written) {
    char line[XO_NETLOG_WIDTH];
    u32 n = put(line, 0, xo_disk_source() == XO_DISK_KEY ? "CLE USB : " : "DISQUE DUR : ");     /* V1.31.0. */
    n = put(line, n, what);
    n = put(line, n, code ? " ARRETE, CODE " : " FAIT");
    if (code) n = put_dec(line, n, code);
    n = put(line, n, ", ");
    n = put_dec(line, n, written);
    put(line, n, " SECTEURS ECRITS");
    xo_netlog_line(line);
}

static void hdd_delete(void) {
    const char *path = xo_files_target();
    u32 written = 0, code = XO_DISK_PROGRAM_OPEN;
    if (programs_open() || !path) {
        place_line("EFFACEMENT, RIEN FAIT (UN PROGRAMME EST OUVERT)");
    } else {
        place_line("EFFACEMENT CONFIRME");
        code = xo_disk_delete(path, &written);
        change_log("EFFACEMENT", code, written);
    }
    xo_files_after_delete(code, written);
}

static void hdd_move(void) {
    const char *path = xo_files_target(), *folder = xo_files_destination();
    u32 written = 0, code = XO_DISK_PROGRAM_OPEN;
    if (programs_open() || !path || !folder) {
        place_line("DEPLACEMENT, RIEN FAIT (UN PROGRAMME EST OUVERT)");
    } else {
        place_line("DEPLACEMENT CONFIRME");
        code = xo_disk_move(path, folder, &written);
        change_log("DEPLACEMENT", code, written);
    }
    xo_files_after_move(code, written);
}

/* M110: a folder and everything in it, inside XENONOS, after the
 * confirmation; B stops it between two entries. Never with a program open;
 * the journal says how many, never a name. */
static u32 tree_previous;

static void tree_screen(u32 done, u32 total) {
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts(xo_disk_source() == XO_DISK_KEY ? "EFFACEMENT SUR LA CLE USB\n\n" : "EFFACEMENT SUR LE DISQUE DUR\n\n");
    xo_console_color(XO_WHITE);
    xo_console_dec(done);
    xo_console_puts(" SUR ");
    xo_console_dec(total);
    xo_console_puts(" EFFACES\n");
    xo_console_color(XO_GREY);
    xo_console_puts("\nB : ARRETER (CE QUI EST EFFACE LE RESTE)\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
    publish();
}

static u32 tree_tick(u32 done, u32 total) {
    step();
    u32 now = pad_buttons(), pressed = now & ~tree_previous;
    tree_previous = now;
    tree_screen(done, total);
    return (pressed & XO_PAD_B) != 0;
}

static void hdd_delete_all(void) {
    char line[XO_NETLOG_WIDTH];
    const char *path = xo_files_target();
    u32 written = 0, deleted = 0, total = xo_files_erase_total(), code = XO_DISK_PROGRAM_OPEN, start = loop.uptime_ms;
    if (programs_open() || !path || !total) {
        place_line("EFFACEMENT D'UN DOSSIER PLEIN, RIEN FAIT (PROGRAMME OUVERT)");
    } else {
        loop.working++;                         /* The pad's buttons go to it only (B). */
        log_number(line, "EFFACEMENT D'UN DOSSIER PLEIN CONFIRME, ", total, " ENTREES");
        place_line(line);
        tree_previous = 0xffffu;                /* An A still held from the confirmation stops nothing. */
        tree_screen(0, total);
        code = xo_disk_delete_tree(path, tree_tick, &deleted, &written);
        loop.working--;
        u32 n = put(line, 0, code == XO_FATXW_STOPPED ? "EFFACEMENT ARRETE PAR B"
                         : code ? "EFFACEMENT ARRETE, CODE " : "EFFACEMENT FAIT");
        if (code && code != XO_FATXW_STOPPED) n = put_dec(line, n, code);
        n = put(line, n, ", ");
        n = put_dec(line, n, deleted);
        n = put(line, n, " ENTREES, ");
        n = put_dec(line, n, written);
        n = put(line, n, " SECTEURS EN ");
        n = put_dec(line, n, (loop.uptime_ms - start) / 1000u);
        put(line, n, " S");
        place_line(line);
    }
    xo_files_after_delete_all(code, written, deleted);
}

/* M109: renaming inside XENONOS, the same way; neither name is logged. */
static void hdd_rename(void) {
    const char *path = xo_files_target(), *name = xo_files_new_name();
    u32 written = 0, code = XO_DISK_PROGRAM_OPEN;
    if (programs_open() || !path || !name) {
        place_line("RENOMMAGE, RIEN FAIT (UN PROGRAMME EST OUVERT)");
    } else {
        place_line("RENOMMAGE CONFIRME");
        code = xo_disk_rename(path, name, &written);
        change_log("RENOMMAGE", code, written);
    }
    xo_files_after_rename(code, written);
}

static void clock_log(void) {
    char line[XO_NETLOG_WIDTH], text[CLOCK_TEXT];
    u32 code = clock_text(text, 0);
    u32 n = put(line, 0, "HORLOGE DE LA CONSOLE : ");     /* V1.30.0: its own, never written (not the Internet's). */
    if (code) {
        n = put(line, n, "PAS DE REPONSE ");
        put_hex(line, n, code, 2);
    } else {
        n = put(line, n, text);
        put(line, n, " TEMPS UNIVERSEL");
    }
    xo_netlog_line(line);
}

static void power_page(u32 fresh) {
    char text[CLOCK_TEXT];
    u32 year = 0, code = clock_text(text, &year);
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts("CONTROLEUR D'ALIMENTATION\n\n");
    xo_console_color(XO_WHITE);
    if (code) {
        xo_console_color(XO_AMBER);
        xo_console_puts("HORLOGE : PAS DE REPONSE (");
        console_hex(code, 2);
        xo_console_puts(")\n");
    } else {
        xo_console_puts("HORLOGE : ");
        xo_console_puts(text);
        xo_console_puts(" (TEMPS UNIVERSEL)\n");
        xo_console_color(year < 2020u ? XO_AMBER : XO_GREY);
        if (year < 2020u) xo_console_puts("  DATE ANCIENNE : L'HORLOGE N'EST SANS DOUTE PAS REGLEE.\n");
    }
    xo_console_color(XO_WHITE);
    xo_console_puts("\nDERNIERS MESSAGES DU CONTROLEUR (");
    xo_console_dec(power_total);
    xo_console_puts(" EN TOUT) :\n");
    for (u32 i = 0; i < power_count; ++i) {
        u32 buttons = 0;
        xo_console_puts("  A ");
        xo_console_dec(power_seen[i].at);
        xo_console_puts(" S : ");
        xo_console_puts(power_kind(power_seen[i].kind));
        console_hex(power_seen[i].code, 2);
        xo_console_putc(' ');
        console_hex(power_seen[i].first, 2);
        xo_console_putc(' ');
        console_hex(power_seen[i].second, 2);
        xo_console_putc(' ');
        if (power_seen[i].kind == XO_SMC_REMOTE) xo_console_puts(remote_key(power_seen[i].second, &buttons));
        xo_console_putc('\n');
    }
    xo_console_color(XO_GREY);
    if (!power_count) xo_console_puts("  AUCUN POUR L'INSTANT.\n");
    if (xo_smc_events_lost()) {
        xo_console_puts("  MESSAGES PERDUS : ");
        xo_console_dec(xo_smc_events_lost());
        xo_console_putc('\n');
    }
    xo_console_putc('\n');
    smc_lines();
    smcserve_lines();
    xo_console_color(XO_GREY);
    xo_console_puts("LA PAGE SUIT BOUTONS, TELECOMMANDE, TIROIR. AUCUN ORDRE DONNE.\n");
    xo_console_puts("\nX : RELIRE A : ESSAI Y : CONTINU LB : DISQUE B : RETOUR\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
    power_changed = 0;
    loop.power_drawn = loop.uptime_ms;
    if (fresh) {
        clock_log();
        smcirq_log();
        xo_menu_input(0);                       /* Not on the page's own refresh: a press would be lost. */
    }
}

/* ---- the memory: who owns what, and what is handed out (docs/MEMOIRE.md) ----
 * Every part of the memory the kernel uses is declared once, here. The
 * distributor opens only when the map holds together and the image on the
 * screen is clear of everything else. */
static u32 zones_problem;

/* ---- the rest of the kernel's window (docs/MEMOIRE.md) ----
 * Memory the kernel may grow into, cleared by XeLL with the rest of the
 * image. XeLL ran there before, and a device it would have left running
 * could still write there: the reserve must be empty at the start, is then
 * filled with a pattern, and the memory page looks whether the pattern is
 * still whole. Each time what the processor's cache holds is written out
 * and forgotten, so that it is the memory itself that is read. */
extern u32 __reserve_start[], __reserve_end[];
static u32 reserve_dirty;                       /* Words not empty at the start. */

static u32 reserve_bytes(void) { return (u32)__reserve_end - (u32)__reserve_start; }

static void reserve_boot(void) {
    char line[XO_NETLOG_WIDTH];
    u32 bytes = reserve_bytes();
    xo_dma_sync(__reserve_start, bytes);
    reserve_dirty = xo_watch_dirty(__reserve_start, bytes / 4u);
    xo_watch_mark(__reserve_start, bytes / 4u);
    xo_dma_sync(__reserve_start, bytes);
    u32 n = put(line, 0, "NOYAU : RESERVE ");
    n = put_hex(line, n, (u32)__reserve_start, 8);
    n = put(line, n, " A ");
    n = put_hex(line, n, (u32)__reserve_end, 8);
    n = put(line, n, " MOTS NON VIDES AU DEPART ");
    put_hex(line, n, reserve_dirty, 8);
    xo_netlog_line(line);
}

_Static_assert(XO_KERNEL_END == XO_APP_BASE, "the programs' area follows the kernel's window");

static void zones_boot(void) {
    char line[XO_NETLOG_WIDTH];
    static const struct xo_zone fixed[] = {
        {0x00000000u, XO_KERNEL_BASE, XO_ZONE_LOW, "VECTEURS, BAS DE LA MEMOIRE"},
        {XO_KERNEL_BASE, XO_KERNEL_END - XO_KERNEL_BASE, XO_ZONE_KERNEL, "NOYAU"},
        {XO_APP_BASE, XO_APP_END - XO_APP_BASE, XO_ZONE_PROGRAMS, "PROGRAMME DE LA CLE"},
        {XO_BACK_BASE, XO_BACK_BYTES, XO_ZONE_IMAGES, "IMAGE CACHEE"},
        {XO_ASIDE_BASE, XO_BACK_BYTES, XO_ZONE_IMAGES, "IMAGE MISE DE COTE"},
        {XO_APP_SECOND, XO_APP_END - XO_APP_BASE, XO_ZONE_PROGRAMS, "DEUXIEME PROGRAMME"},
        {XO_HEAP_BASE, XO_HEAP_END - XO_HEAP_BASE, XO_ZONE_HEAP, "A DISTRIBUER"},
        {XO_RAM_TEST_END, XO_MEMORY_BYTES - XO_RAM_TEST_END, XO_ZONE_KEPT, "LAISSEE A XELL ET A L'ECRAN"},
    };
    u32 problem = 0;
    xo_zones_reset();
    xo_heap_reset();
    for (u32 i = 0; i < sizeof(fixed) / sizeof(fixed[0]); ++i) {
        u32 code = xo_zones_declare(fixed[i].base, fixed[i].bytes, fixed[i].kind, fixed[i].name);
        if (code && !problem) problem = 0x100u * (i + 1u) + code;
    }
    /* The image on the screen: inside what is left alone, or else a zone
     * of its own, which must not touch any other. */
    if (!xo_zones_inside(video.base, video.bytes, XO_ZONE_KEPT)) {
        u32 code = xo_zones_declare(video.base, video.bytes, XO_ZONE_KEPT, "IMAGE A L'ECRAN");
        if (code && !problem) problem = 0xf00u + code;
    }
    zones_problem = problem;
    xo_heap_open(!problem);
    u32 n = put(line, 0, "MEMOIRE : ZONES ");
    n = put_hex(line, n, xo_zones_count(), 2);
    n = put(line, n, " LIBRE ");
    n = put_hex(line, n, xo_zones_unclaimed(), 8);
    n = put(line, n, " ECRAN ");
    n = put_hex(line, n, video.base, 8);
    n = put(line, n, " ");
    n = put_hex(line, n, video.bytes, 8);
    n = put(line, n, " CODE ");
    put_hex(line, n, problem, 4);
    xo_netlog_line(line);
}

/* ---- M126 (V1.1.0): the top of the memory, looked at only ----
 * The 64 MiB above the distributor are left to what started the console
 * (XeLL's first part, our loader, the screen). Before any of it could be
 * handed out, M126 only looks: a sum of each MiB (the screen's left out),
 * taken twenty seconds after power-on, then again every minute, one MiB a
 * turn of the loop; the journal and the memory page say how many MiB ever
 * changed. The lines of the cache are refreshed first (xo_dma_sync); nothing
 * is written there by the kernel. */
#define TOP_CHUNKS ((XO_MEMORY_BYTES - XO_HEAP_END) >> 20)
static struct {
    u32 sum[TOP_CHUNKS];
    u8 changed_at[TOP_CHUNKS];
    u32 chunk, passes, looked, changed, next_at, logged_changed;
} top;

static u32 top_on_screen(u32 base) {
    return display && base < video.base + video.bytes && base + 0x100000u > video.base;
}

static void top_watch(void) {
    if (loop.uptime_ms < 20000u || (int)(loop.uptime_ms - top.next_at) < 0) return;
    u32 base = XO_HEAP_END + (top.chunk << 20);
    if (!top_on_screen(base)) {
        const volatile u32 *words = (const volatile u32 *)base;
        u32 sum = 2166136261u;
        xo_dma_sync((const void *)base, 0x100000u);
        for (u32 i = 0; i < 0x40000u; ++i) sum = (sum ^ words[i]) * 16777619u;
        if (top.passes && sum != top.sum[top.chunk] && !top.changed_at[top.chunk]) {
            top.changed_at[top.chunk] = 1;
            top.changed++;
        }
        top.sum[top.chunk] = sum;
        if (!top.passes) top.looked++;
    }
    if (++top.chunk < TOP_CHUNKS) return;
    top.chunk = 0;
    top.passes++;
    top.next_at = loop.uptime_ms + 60000u;
    if (top.passes <= 5u || top.changed != top.logged_changed) {
        char line[XO_NETLOG_WIDTH];
        u32 n = put(line, 0, "MEMOIRE DU HAUT : PASSAGE ");
        n = put_dec(line, n, top.passes);
        n = put(line, n, ", MO REGARDES ");
        n = put_dec(line, n, top.looked);
        n = put(line, n, ", MO CHANGES ");
        put_dec(line, n, top.changed);
        xo_netlog_line(line);
        top.logged_changed = top.changed;
    }
}

#ifndef XO_CRASH_TEST                           /* That build has no menu. */
/* V1.10.0 (the user's request of 6 December 2026: "écris déjà dans l'os
 * une batterie de test pour la 1080"): what a screen of 1080 lines would
 * need, looked at without ever changing the screen. No source gives the
 * settings of such a mode (libxenon's modes stop at 720 lines, XeLL's are
 * libxenon's, Linux keeps the mode it finds): this battery never sets one.
 * It reads what is already known and measures in memory only:
 *   1. the television: the EDID libxenon read at power-on (kernel/edid.c);
 *   2. the memory: a 1920x1080 image at the screen's place, and whether the
 *      megabytes it would take above today's image never changed
 *      (top_watch);
 *   3. the processor: the animated background drawn by thread 0 alone at
 *      1280x720, 1920x1080 and 960x540 (what the chip would enlarge), into
 *      a piece of the distributor, timed;
 *   4. the chip: whether a 1920x1080 image fits its 10 MiB of embedded
 *      memory in one go (a sum).
 * From the Workshop (Réglages › Atelier), never at power-on, never with a
 * program open. Nothing is written to any device. */
static u32 survey_ok;                           /* V1.11.0: with what came at power-on, below. */
/* V1.12.0: the 1080p's trial (below, after the battery). */
#define HD_KEEP_MS 15000u
static struct {
    u32 on, since, shown_s, kept, code;
    struct xo_xenos_report report;
    u32 from_settings, boot_done;               /* V1.14.0: asked from Réglages › Résolution; the power-on's. */
    u32 escape_noted, escape_since, escape_done, escape_due;
} hd_try;
static u32 survey_gpu(u32 place);
static void survey_log(u32 whole);
#define HD_WIDTH 1920u
#define HD_HEIGHT 1080u
#define HD_ROWS ((HD_HEIGHT + 31u) & ~31u)       /* The image is in tiles of 32 lines. */
#define HD_BYTES (HD_WIDTH * 4u * HD_ROWS)
#define HD_EDRAM_BYTES (10u << 20)

/* V1.12.0 (the user's decision of 6 December 2026, "Oui, écris l'essai"):
 * the 1080p's trial (xo_xenos_hd, kernel/xenos_init.c: libxenon's own way
 * with the numbers of this console's dashboard). From the 1080's page, A
 * then A on its question; never at power-on, never from a press sent by the
 * PC, never with a program open. The picture stays the kernel's 1280x720,
 * enlarged by the chip's scaler: nothing else changes. Kept only if the real
 * pad's A comes within HD_KEEP_MS; B, or nothing, and libxenon's 720p comes
 * back (video_prepare, the screen's trial way). Never kept across a
 * power-off: the next start is in 720p. */

static void hd_keep_page(void) {
    u32 left = hd_try.on && loop.uptime_ms - hd_try.since < HD_KEEP_MS
             ? (HD_KEEP_MS - (loop.uptime_ms - hd_try.since) + 999u) / 1000u : 0u;
    hd_try.shown_s = left;
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts("LE 1080P : GARDER CE MODE ?\n\n");
    xo_console_color(XO_WHITE);
    xo_console_puts("L'ECRAN EST EN 1920X1080 : L'IMAGE 1280X720 AGRANDIE PAR LA PUCE.\n\n");
    xo_console_color(XO_AMBER);
    xo_console_puts("SANS REPONSE, LE 720P REVIENT DANS ");
    xo_console_dec(left);
    xo_console_puts(" S.\n");
    xo_console_color(XO_GREY);
    xo_console_puts("\nA : GARDER     B : REVENIR AU 720P\n");
    xo_console_clear_below();
    xo_console_color(XO_WHITE);
    publish();
}

static void hd_try_log(const char *what, u32 code) {
    char line[XO_NETLOG_WIDTH];
    u32 n = put(line, 0, "1080P : ");
    n = put(line, n, what);
    n = put(line, n, ", CODE ");
    n = put_dec(line, n, code);
    n = put(line, n, ", ");
    n = put_dec(line, n, hd_try.report.writes);
    n = put(line, n, " ECRITURES, ");
    n = put_dec(line, n, hd_try.report.messages);
    n = put(line, n, " MESSAGES, RATES ");
    put_dec(line, n, hd_try.report.refused + hd_try.report.stuck + hd_try.report.failed);
    xo_netlog_line(line);
}

static void hd_screen_again(u32 served) {
    if (served && smcserve.on) devices.pending = 1;     /* The blank's interrupt joined again, from the main loop. */
}

/* V1.14.0: back where the 1080p was asked from: the Workshop's page (its
 * trials again), or Réglages › Résolution. */
static void hd_page_after(void) {
    xo_menu_set_resolution(hd_try.kept, hd_wanted);
    xo_menu_resolution_page();                  /* V1.35.0: Réglages › Résolution only (the Workshop is gone). */
    publish();
}

/* V1.13.0 (M143, the user's "ok pour le correctif", 6 December 2026): the
 * HDMI sound prepared again after each new preparation of the screen, as
 * libxenon always runs xenon_sound_init after xenos_init. Seen on the
 * console with V1.12.0: the 1080p came up silent, and "Son sans XeLL"
 * brought the sound back. The power-on's way (hdmi_prepare: the HDMI chip's
 * eleven settings, then 8D 01 01), without the notes; the journal says it. */
static void hd_sound_again(void) {
    xo_netlog_line("SON HDMI : PREPARE DE NOUVEAU APRES L'ECRAN (COMME LIBXENON)");
    loop.working++;                             /* The pad's buttons wait. */
    u32 code = hdmi_prepare();
    loop.working--;
    hdmi_log(code);
}

static void hd_set(void) {
    if (loop.remote_until || programs_open()) {
        xo_netlog_line(loop.remote_until ? "1080P : ESSAI REFUSE (APPUI VENU DU PC)"
                                         : "1080P : ESSAI REFUSE (UN PROGRAMME EST OUVERT)");
        hd_page_after();
        return;
    }
    xo_netlog_line("1080P : ESSAI, L'ECRAN PASSE EN 1080P (RETOUR SEUL AU 720P DANS 15 S)");
    for (u32 i = 0; i < 300u; ++i) {            /* The journal leaves before the chip is touched. */
        step();
        xo_delay_ms(1);
    }
    u32 served = devices.one[DEVICE_SCREEN].on != 0;
    device_leave(DEVICE_SCREEN, DEVICE_LEFT_TRIAL);
    chip_ui.lost = 1;                           /* The chip's interface: taken back from the main menu. */
    chip_ui.recheck = 1;                        /* V1.62.0: and checked again there. */
    loop.working++;                             /* The pad's buttons wait. */
    hd_try.code = xo_xenos_hd(cpu_version(), &hd_try.report);
    loop.working--;
    hd_screen_again(served);
    hd_try_log(hd_try.code == XO_XENOS_OK ? "PASSE" : hd_try.code == XO_XENOS_TROUBLE ? "PASSE, AVEC DES INCIDENTS"
               : hd_try.code == XO_XENOS_NOT_THIS ? "REFUSE, PAS LA CARTE OU LE CABLE DU RELEVE"
               : "REFUSE", hd_try.code);
    if (hd_try.code == XO_XENOS_OK || hd_try.code == XO_XENOS_TROUBLE) {
        hd_sound_again();                       /* V1.13.0: before the 15 s are counted. */
        hd_try.on = 1;
        hd_try.since = loop.uptime_ms;
        hd_keep_page();
    } else {
        hd_page_after();
    }
}

static void hd_back(const char *why) {
    char line[XO_NETLOG_WIDTH];
    hd_try.on = 0;
    hd_try.kept = 0;
    u32 n = put(line, 0, "1080P : RETOUR AU 720P (");
    n = put(line, n, why);
    put(line, n, ")");
    xo_netlog_line(line);
    u32 served = devices.one[DEVICE_SCREEN].on != 0;
    device_leave(DEVICE_SCREEN, DEVICE_LEFT_TRIAL);
    chip_ui.lost = 1;
    chip_ui.recheck = 1;                        /* V1.62.0. */
    loop.working++;
    u32 code = video_prepare();                 /* libxenon's 720p, the screen's trial way. */
    loop.working--;
    video_log(code);
    if (code == XO_XENOS_OK || code == XO_XENOS_TROUBLE) hd_sound_again();     /* V1.13.0. */
    hd_screen_again(served);
    hd_page_after();
}

static void hd_keep(void) {
    if (loop.remote_until) {                    /* Only the real pad keeps it. */
        xo_netlog_line("1080P : GARDER REFUSE (APPUI VENU DU PC)");
        return;
    }
    hd_try.on = 0;
    hd_try.kept = 1;
    if (hd_try.from_settings) {                 /* V1.14.0: Réglages › Résolution: kept for the power-ons too. */
        xo_netlog_line("1080P : GARDE, AUSSI AUX DEMARRAGES SUIVANTS (REGLAGES)");
        hd_wanted = 1;
        settings_save();
    } else {
        xo_netlog_line("1080P : GARDE JUSQU'A L'EXTINCTION");
    }
    hd_page_after();
}

static void hd_escape_now(void);
/* Each turn of the main loop: the time to answer. */
static void hd_turn(void) {
    if (hd_try.escape_due) hd_escape_now();     /* V1.14.0: here, never inside a pad's turn. */
    if (!hd_try.on) return;
    if (loop.uptime_ms - hd_try.since >= HD_KEEP_MS) {
        hd_back("SANS REPONSE");
        return;
    }
    u32 left = (HD_KEEP_MS - (loop.uptime_ms - hd_try.since) + 999u) / 1000u;
    if (left != hd_try.shown_s && xo_menu_screen() == XO_MENU_HD_KEEP) hd_keep_page();
}

/* ---- V1.14.0 (M144, the user's decision of 6 December 2026: "ok pour le
 * 1080 mais dans reglage ils faut ajouter un menu RESOLUTION") ----
 * Réglages › Résolution: 720p or 1080p. The 1080p is the same trial (A
 * within 15 s keeps it), and kept, it is written in REGLAGES.SAV (version
 * 5) and set again at each power-on (hd_boot), only if the television says
 * it takes 1080p at 60 Hz, on the board and the cable of the survey
 * (xo_xenos_hd refuses the others). Never from a press sent by the PC.
 * The way back, the user's choice: LB + RB + B held 3 s on any pad, at any
 * time without a program: the 720p, kept for the power-ons. */
#define HD_ESCAPE (XO_PAD_LB | XO_PAD_RB | XO_PAD_B)
#define HD_ESCAPE_MS 3000u

static void resolution_choose(void) {
    if (loop.remote_until) {
        xo_netlog_line("RESOLUTION : REFUSE (APPUI VENU DU PC)");
        return;
    }
    hd_try.from_settings = 1;
    if (xo_menu_resolution_choice() == 1u) {
        if (!hd_try.kept) {
            xo_menu_resolution_keep_page();     /* Its "keep it?" page, as from the Workshop. */
            hd_set();
            return;
        }
        if (!hd_wanted) {
            hd_wanted = 1;
            xo_netlog_line("RESOLUTION : 1080P, AUSSI AUX DEMARRAGES SUIVANTS");
            settings_save();
        }
        hd_page_after();
        return;
    }
    if (hd_try.on || hd_try.kept) hd_back("REGLAGES");
    if (hd_wanted) {
        hd_wanted = 0;
        xo_netlog_line("RESOLUTION : 720P, AUSSI AUX DEMARRAGES SUIVANTS");
        settings_save();
    }
    hd_page_after();
}

/* Once, after REGLAGES.SAV was read, before the chip's interface starts. */
static void hd_boot(void) {
    char line[XO_NETLOG_WIDTH];
    hd_try.boot_done = 1;
    xo_menu_set_resolution(hd_try.kept, hd_wanted);
    if (!hd_wanted) return;
    u32 bytes = 0;
    struct xo_edid_modes tv;
    const u8 *edid = xo_xenos_edid(&bytes);
    u32 code = edid ? xo_edid_read(edid, bytes, &tv) : XO_EDID_SHORT;
    if (code || !tv.p1080_60) {
        xo_netlog_line(code ? "1080P : AU DEMARRAGE, NON (LE TELEVISEUR NE DIT RIEN)"
                            : "1080P : AU DEMARRAGE, NON (LE TELEVISEUR NE PREND PAS LE 1080P A 60 HZ)");
        return;
    }
    xo_netlog_line("1080P : AU DEMARRAGE (REGLAGES, SECOURS : LB + RB + B TENUS 3 S)");
    boot_screen_say("ECRAN EN 1080P");          /* V1.23.9: under the logo. */
    boot_motion_hold();                         /* V1.55.0: nothing drawn while the screen is set. */
    u32 served = devices.one[DEVICE_SCREEN].on != 0;
    device_leave(DEVICE_SCREEN, DEVICE_LEFT_TRIAL);
    chip_ui.lost = 1;
    loop.working++;
    /* V1.57.0: the screen's EDID, read at power-on for the HDMI sound, given again to the sound prepared after
     * the 1080p (it read it anew: 3.7 s of the 6.3 s this took on the journal of 12 December 2026). */
    u32 again_before = xo_xenos_edid_given_again();
    xo_xenos_edid_again(1);
    hd_try.code = xo_xenos_hd(cpu_version(), &hd_try.report);
    /* V1.62.0 (lot 6): the menu's trial asks within 15 s whether the picture is there; here nobody is asked. A
     * 1080p that passed with incidents is not kept: libxenon's 720p again (the trial's way back, hd_back), at
     * once. The setting stays: the next power-on tries again. */
    u32 back = hd_try.code == XO_XENOS_TROUBLE, back_code = 0;
    if (back) back_code = video_prepare();
    loop.working--;
    hd_screen_again(served);
    hd_try_log(hd_try.code == XO_XENOS_OK ? "AU DEMARRAGE, PASSE" : hd_try.code == XO_XENOS_TROUBLE
               ? "AU DEMARRAGE, PASSE AVEC DES INCIDENTS" : "AU DEMARRAGE, REFUSE", hd_try.code);
    if (back) {
        xo_netlog_line("1080P : AU DEMARRAGE, DES INCIDENTS ET PERSONNE POUR DIRE SI L'IMAGE EST LA : RETOUR AU 720P");
        video_log(back_code);
        if (back_code == XO_XENOS_OK || back_code == XO_XENOS_TROUBLE) hd_sound_again();
    } else if (hd_try.code == XO_XENOS_OK) {
        hd_sound_again();
        hd_try.kept = 1;
    }
    xo_xenos_edid_again(0);
    log_number(line, "1080P : AU DEMARRAGE, IDENTITE DE L'ECRAN REPRISE ", xo_xenos_edid_given_again() - again_before, " FOIS");
    xo_netlog_line(line);
    u32 n = put(line, 0, "1080P : AU DEMARRAGE, ");
    put(line, n, hd_try.kept ? "L'ECRAN EST EN 1080P" : "L'ECRAN RESTE EN 720P");
    xo_netlog_line(line);
    xo_menu_set_resolution(hd_try.kept, hd_wanted);
    boot_motion_go();                           /* V1.55.0: alive again. */
}

/* In a pad's turn: only noticed; done by the main loop (hd_turn). */
static void hd_escape_turn(void) {
    u32 held = 0;
    for (u32 n = 1; n <= 4u; ++n) {
        const struct xo_pad_state *s = xo_usb_player(n);
        if (s && (s->buttons & HD_ESCAPE) == HD_ESCAPE) held = 1;
    }
    if (!held) {
        hd_try.escape_noted = hd_try.escape_done = 0;
        return;
    }
    if (!hd_try.escape_noted) {
        hd_try.escape_noted = 1;
        hd_try.escape_since = loop.uptime_ms;
        return;
    }
    if (hd_try.escape_done || loop.uptime_ms - hd_try.escape_since < HD_ESCAPE_MS) return;
    hd_try.escape_done = 1;
    hd_try.escape_due = 1;
}

static void hd_escape_now(void) {
    hd_try.escape_due = 0;
    if (programs_open() || loop.working) {
        xo_netlog_line("1080P : SECOURS REFUSE (UN PROGRAMME EST OUVERT)");
        return;
    }
    xo_netlog_line("1080P : SECOURS (LB + RB + B TENUS 3 S), RETOUR AU 720P");
    hd_try.from_settings = 1;
    if (hd_try.on || hd_try.kept) hd_back("SECOURS");
    if (hd_wanted) {
        hd_wanted = 0;
        settings_save();
    }
    hd_page_after();
}

/* ---- V1.14.0: the mouse (the user's choice: "Pointeur et clic") ----
 * The pointer moves over the interface; a left click on a section's name,
 * a card, a row of a list or a button of the bottom bar is turned into the
 * presses that choose it, then A (or that button); the right click is B,
 * the middle one A, the wheel up and down. Presses go to the menu one at a
 * time, as a pad's, each once the one before was answered; never while a
 * program runs or a long operation goes on. */
static void pointer_queue(u32 button, u32 times) {
    for (u32 i = 0; i < times && pointer.count < POINTER_QUEUE; ++i)
        pointer.queue[(pointer.head + pointer.count++) % POINTER_QUEUE] = button;
}

static u32 pad_bit(u32 button) {
    static const u32 bits[8] = {XO_PAD_A, XO_PAD_B, XO_PAD_X, XO_PAD_Y, XO_PAD_LB, XO_PAD_RB, XO_PAD_START, XO_PAD_BACK};
    return button < 8u ? bits[button] : 0u;
}

static void pointer_click(void) {
    u32 kind = 0, index = 0, chosen = 0;
    if (!xo_shell_hit((int)pointer.x, (int)pointer.y, &kind, &index, &chosen)) return;
    if (kind == XO_SHELL_HIT_KEY) {
        pointer_queue(pad_bit(index), pad_bit(index) ? 1u : 0u);
    } else if (kind == XO_SHELL_HIT_TAB && index < XO_MENU_SECTIONS) {
        u32 ahead = (index + XO_MENU_SECTIONS - xo_menu_section()) % XO_MENU_SECTIONS;
        if (ahead <= XO_MENU_SECTIONS / 2u) pointer_queue(XO_PAD_RB, ahead);
        else pointer_queue(XO_PAD_LB, XO_MENU_SECTIONS - ahead);
    } else if (kind == XO_SHELL_HIT_CARD) {
        u32 now = xo_menu_screen() == XO_MENU_PLATFORM ? xo_menu_page_row() : xo_menu_selection();     /* V1.33.0. */
        if (index > now) pointer_queue(XO_PAD_RIGHT, index - now);
        else pointer_queue(XO_PAD_LEFT, now - index);
        pointer_queue(XO_PAD_A, 1);
    } else if (kind == XO_SHELL_HIT_ROW && chosen != 0xffffffffu) {
        if (index > chosen) pointer_queue(XO_PAD_DOWN, index - chosen);
        else pointer_queue(XO_PAD_UP, chosen - index);
        pointer_queue(XO_PAD_A, 1);
    } else if (kind == XO_SHELL_HIT_TILE && chosen != 0xffffffffu) {
        /* V1.77.0: a tile of a list four across: up first when it is higher (a row above is whole), then along its
         * row, then down; never left from the first column (the tabs are there). */
        u32 row = index / 4u, col = index % 4u, row_now = chosen / 4u, col_now = chosen % 4u;
        if (row < row_now) pointer_queue(XO_PAD_UP, row_now - row);
        if (col > col_now) pointer_queue(XO_PAD_RIGHT, col - col_now);
        else if (col < col_now) pointer_queue(XO_PAD_LEFT, col_now - col);
        if (row > row_now) pointer_queue(XO_PAD_DOWN, row - row_now);
        pointer_queue(XO_PAD_A, 1);
    }
}

/* One press of the queue to the menu, released at once. V1.14.1 (the
 * user: "ca fait 3 appuis en bas puis A, c'est long ?"): no wait between
 * two any more, only the answer of the one before (loop.action): a click's
 * presses are all given before the next image, the row opens at once. */
static void pointer_feed(void) {
    /* V1.23.4 (the review of 7 December 2026): a long operation takes no press, and none is kept for
     * after it: clicks made during a copy were played once it ended, A included, on another page. */
    if (loop.working) pointer.count = 0;
    if (!pointer.count || loop.action || loop.app_running || loop.working || ui.app) return;
    u32 button = pointer.queue[pointer.head];
    pointer.head = (pointer.head + 1u) % POINTER_QUEUE;
    pointer.count--;
    const struct xo_pad_state *now = effective_pad();
    struct xo_pad_state s;
    s.connected = 1;
    s.buttons = (now && now->connected ? now->buttons : 0u) | button;
    s.lt = s.rt = s.lx = s.ly = s.rx = s.ry = 0;
    u32 action = xo_menu_input(&s);
    s.buttons &= ~button;
    u32 after = xo_menu_input(&s);
    if (action || after) loop.action = action ? action : after;
    ui.pressed_at = loop.uptime_ms;
}

static void pointer_turn(void) {
    struct xo_usb_mouse m;
    if (!xo_usb_mouse_take(&m)) {
        if (pointer.on) {
            pointer.on = 0;
            pointer.count = 0;
            publish();
        }
        return;
    }
    if (!pointer.on) {
        pointer.on = 1;
        pointer.x = video.width / 2u;
        pointer.y = video.height / 2u;
        pointer.buttons = 0;
        pointer.wheel = 0;
        xo_netlog_line("SOURIS : LE POINTEUR EST A L'ECRAN");
        publish();
    }
    if (m.changed) {
        /* V1.30.0 (the user's "pour la souris pouvoir changer la vitesse de déplacement et si clic droit ou
         * gauche"): its moves made half, as they are, 1.5 or twice as long (in quarters, what is left kept for
         * the next one); the main button the right one for the left hand: the two swapped, for the menu and
         * for the programs alike. */
        static const int quarters[XO_MOUSE_SPEEDS] = {2, 4, 6, 8};
        int q = quarters[xo_menu_mouse_speed() < XO_MOUSE_SPEEDS ? xo_menu_mouse_speed() : 1u];
        pointer.rest_x += m.dx * q;
        pointer.rest_y += m.dy * q;
        int dx = pointer.rest_x / 4, dy = pointer.rest_y / 4;
        pointer.rest_x -= dx * 4;
        pointer.rest_y -= dy * 4;
        if (xo_menu_mouse_left_handed()) m.buttons = (m.buttons & ~3u) | ((m.buttons & 1u) << 1) | ((m.buttons & 2u) >> 1);
        int x = (int)pointer.x + dx, y = (int)pointer.y + dy;
        int most_x = video.width ? (int)video.width - 1 : 1279, most_y = video.height ? (int)video.height - 1 : 719;
        x = x < 0 ? 0 : x > most_x ? most_x : x;
        y = y < 0 ? 0 : y > most_y ? most_y : y;
        u32 moved = (u32)x != pointer.x || (u32)y != pointer.y;
        pointer.x = (u32)x;
        pointer.y = (u32)y;
        u32 pressed = m.buttons & ~pointer.buttons;
        pointer.buttons = m.buttons;
        ui.pressed_at = loop.uptime_ms;         /* The mouse keeps the screen awake. */
        if (ui.resting) {
            ui.resting = 0;
            publish();
        } else if (loop.app_running) {
            pointer.app_wheel += m.wheel;      /* For the program (api_mouse). */
        } else if (loop.working) {
            pointer.wheel = 0;                  /* V1.23.4: nothing queued while a long operation runs. */
        } else {
            if (pressed & 1u) pointer_click();
            if (pressed & 2u) pointer_queue(XO_PAD_B, 1);
            if (pressed & 4u) pointer_queue(XO_PAD_A, 1);
            pointer.wheel += m.wheel;
            for (; pointer.wheel > 0; --pointer.wheel) pointer_queue(XO_PAD_UP, 1);
            for (; pointer.wheel < 0; ++pointer.wheel) pointer_queue(XO_PAD_DOWN, 1);
        }
        if (moved && !loop.app_running) face.busy_until = loop.uptime_ms + 100u;     /* Drawn at the screen's pace. */
    }
    pointer_feed();
}
#endif

/* M113: what the loader left (today XeLL), read once at power-on and written
 * to the journal; nothing is written anywhere (kernel/leftover.c,
 * docs/DEMARRAGE-SANS-XELL.md). The time bases: each thread reads its own,
 * between two readings of thread 0's; inside that window, they agree. */
static u32 leftover_tb[6];

static u32 leftover_tb_job(void *argument) {
    *(volatile u32 *)argument = timebase_low();     /* Its own memory only. */
    return 1;
}

/* M119: read first thing at power-on (kernel_main), before XenonOS
 * prepares anything; logged here, once the journal has its first lines. */
static struct xo_leftover leftover_seen;

/* V1.11.0: the 1080's survey the small loader left (include/xenos_init.h),
 * taken first thing at power-on (kernel_main) and logged with what came. */
static struct xo_survey survey_seen;
static u32 survey_ok;

static u32 survey_gpu(u32 place) {
    for (u32 i = 0; i < XO_SURVEY_GPU; ++i)
        if (xo_survey_gpu_places[i] == place) return survey_seen.gpu[i];
    return 0;
}

/* V1.81.0: the loader's mark that its screen shows xenon's whole filament (include/logo.h): the start-up's animation
 * then goes on from that image (XO_BOOT_MARK_MS into it), on an image of the same size. Taken once, wiped. */
static u32 boot_mark_width, boot_mark_height;

static void boot_mark_take(void) {
    volatile u32 *mark = (volatile u32 *)XO_BOOT_MARK_BASE;
    if (mark[0] == XO_BOOT_MARK_MAGIC) {
        boot_mark_width = mark[1];
        boot_mark_height = mark[2];
    }
    mark[0] = 0;
}

static void survey_log(u32 whole) {
    char line[XO_NETLOG_WIDTH];
    if (!survey_ok) {
        xo_netlog_line("RELEVE DU DEPART : AUCUN (ECRAN DEJA PRET, OU PAS LE PETIT CHARGEUR)");
        return;
    }
    u32 n = put(line, 0, "RELEVE DU DEPART : IMAGE ");
    n = put_dec(line, n, survey_gpu(0x6134u));
    n = put(line, n, "X");
    n = put_dec(line, n, survey_gpu(0x6138u));
    n = put(line, n, ", VUE ");
    n = put_dec(line, n, survey_gpu(0x6584u) >> 16);
    n = put(line, n, "X");
    n = put_dec(line, n, survey_gpu(0x6584u) & 0xffffu);
    n = put(line, n, ", TOTAL ");
    n = put_dec(line, n, (survey_gpu(0x6000u) & 0x1fffu) + 1u);
    n = put(line, n, "X");
    n = put_dec(line, n, (survey_gpu(0x6010u) & 0x1fffu) + 1u);       /* V1.12.0: 0x6010, as libxenon writes it. */
    n = put(line, n, ", ANA RATES ");
    put_dec(line, n, survey_seen.ana_failed);
    xo_netlog_line(line);
    if (!whole) return;
    for (u32 i = 0; i < XO_SURVEY_ANA; i += 6u) {
        n = put(line, 0, "RELEVE ANA");
        for (u32 k = i; k < i + 6u && k < XO_SURVEY_ANA; ++k) {
            n = put(line, n, " ");
            n = put_hex(line, n, xo_survey_ana_places[k], 2);
            n = put(line, n, "=");
            n = put_hex(line, n, survey_seen.ana[k], 8);
        }
        xo_netlog_line(line);
    }
    for (u32 i = 0; i < XO_SURVEY_GPU; i += 5u) {
        n = put(line, 0, "RELEVE ECRAN");
        for (u32 k = i; k < i + 5u && k < XO_SURVEY_GPU; ++k) {
            n = put(line, n, " ");
            n = put_hex(line, n, xo_survey_gpu_places[k], 4);
            n = put(line, n, "=");
            n = put_hex(line, n, survey_seen.gpu[k], 8);
        }
        xo_netlog_line(line);
    }
}

static void leftover_log(void) {
    char line[XO_NETLOG_WIDTH];
    u32 as_xell = xo_leftover_as_xell(&leftover_seen);
    u32 n = put(line, 0, "LAISSE AU DEPART : VITESSE DU PROCESSEUR ");
    n = put_dec(line, n, leftover_seen.speed);
    put(line, n, leftover_seen.speed == XO_LEFTOVER_SPEED_FULL ? " (PLEINE)" : " (PAS PLEINE)");
    xo_netlog_line(line);
    n = put(line, 0, "LAISSE AU DEPART : DISQUE DUR ");
    n = put_hex(line, n, leftover_seen.hdd_config, 8);
    n = put(line, n, " ");
    n = put_hex(line, n, leftover_seen.hdd_timing, 8);
    n = put(line, n, " ");
    n = put_hex(line, n, leftover_seen.hdd_control, 8);
    put(line, n, (as_xell & 2u) ? " (COMME LIBXENON)" : " (AUTREMENT)");
    xo_netlog_line(line);
    n = put(line, 0, "LAISSE AU DEPART : LECTEUR ");
    n = put_hex(line, n, leftover_seen.dvd_config, 8);
    n = put(line, n, " ");
    n = put_hex(line, n, leftover_seen.dvd_timing, 8);
    n = put(line, n, " ");
    n = put_hex(line, n, leftover_seen.dvd_control, 8);
    put(line, n, (as_xell & 4u) ? " (COMME LIBXENON)" : " (AUTREMENT)");
    xo_netlog_line(line);
    n = put(line, 0, "LAISSE AU DEPART : SORTIES DU SON ");
    n = put_hex(line, n, leftover_seen.gpio_enable, 8);
    n = put(line, n, " ");
    n = put_hex(line, n, leftover_seen.gpio_out, 8);
    n = put(line, n, " ");
    n = put_hex(line, n, leftover_seen.gpio_other, 8);
    put(line, n, (as_xell & 8u) ? " (BIT 1000 LEVE PARTOUT)" : " (BIT 1000 PAS PARTOUT)");
    xo_netlog_line(line);
    /* V1.11.0: the sound's lead, as the console came (read only). */
    n = put(line, 0, "SON AU DEPART :");
    for (u32 i = 0; i < 5u; ++i) {
        n = put(line, n, " ");
        n = put_hex(line, n, xo_leftover_sound_places[i], 2);
        n = put(line, n, "=");
        n = put_hex(line, n, leftover_seen.sound[i], 8);
    }
    n = put(line, n, " L12=");
    put_hex(line, n, leftover_seen.sound_line, 8);
    xo_netlog_line(line);
    survey_log(1);                              /* V1.11.0: the 1080's survey, whole. */
    /* M115: the cable network, as xo_enet_start found it (never the address). */
    u32 found = xo_enet_found();
    n = put(line, 0, "LAISSE AU DEPART : RESEAU, ADRESSE ");
    n = put(line, n, (found & XO_ENET_ADDRESS) ? "TROUVEE" : "ABSENTE (LOCALE)");
    n = put(line, n, !(found & XO_ENET_TRANSCEIVER) ? ", PAS DE TRANSCEIVER"
                     : (found & XO_ENET_AT_ONE) ? ", TRANSCEIVER EN 1" : ", TRANSCEIVER EN 0");
    n = put(line, n, (found & XO_ENET_LINKED) ? ", CABLE" : ", PAS DE CABLE");
    put(line, n, (found & XO_ENET_RESTARTED) ? ", RELANCE" : "");
    xo_netlog_line(line);
    u32 tried = 1u, inside = 1u, widest = 0;        /* Thread 0 agrees with itself. */
    for (u32 k = 1; k < 6u; ++k) {
        u32 result = 0, before = timebase_low();
        if (!xo_smp_run_on(k, leftover_tb_job, &leftover_tb[k])) continue;
        if (!xo_smp_wait(k, &result, 100u)) continue;
        u32 after = timebase_low();
        tried |= 1u << k;
        if (after - before > widest) widest = after - before;
        if (leftover_tb[k] - before <= after - before) inside |= 1u << k;
    }
    n = put(line, 0, "LAISSE AU DEPART : HORLOGES DES FILS ALIGNEES ");
    n = put_hex(line, n, inside, 2);
    n = put(line, n, " SUR ");
    n = put_hex(line, n, tried, 2);
    n = put(line, n, ", FENETRE AU PLUS ");
    n = put_dec(line, n, widest / (XO_TIMEBASE_HZ / 1000000u));
    put(line, n, " US");
    xo_netlog_line(line);
}

/* M117 (the user's decision, 4 December 2026): the system controller's
 * interrupts prepared as XeLL prepares them at its start ("irqs preinit
 * (SMC related)", source/lv2/main.c lines 99 to 101): the same three
 * writes, the same values, the same order, once at power-on, before the
 * controller's service starts. Today XeLL has just written them: nothing
 * changes. Never read first: reading some of these takes what they hold. */
#define SMC_PRE_MASK 0xea001064u
#define SMC_PRE_ROUTE 0xea00105cu

static void smc_preinit(void) {
    xo_mmio_write32be(SMC_CLOCK, SMC_CLOCK_XELL);
    xo_mmio_write32be(SMC_PRE_MASK, 0x00000010u);
    xo_mmio_write32be(SMC_PRE_ROUTE, 0x0c000000u);
}

/* M119 (the user's decision, 4 December 2026, "Oui, écris M119"): at
 * power-on XenonOS prepares by itself what XeLL's second stage prepares,
 * in XeLL's order (source/lv2/main.c): the system controller's three
 * settings (lines 99 to 101, M117), the screen (line 112, M111), the HDMI
 * sound (line 131, M116), then the disk and the drive (lines 166 and 170,
 * M114). Today XeLL has just done the same: nothing should change but the
 * screen going dark for a moment. Without XeLL's second stage (M121),
 * nobody else would. What the loader left is read before any of it. */
static u32 boot_video_code, boot_video_source, boot_hdmi_code, boot_video_ready;

static void boot_log(void) {
    /* M123: XeLL's second stage hands on its device tree's address (r3);
     * its first stage, alone before the loader, hands on 0. */
    xo_netlog_line(xenonos_mailbox.dtb_physical ? "DEPART : APRES L'ECRAN BLEU DE XELL" : "DEPART : SANS L'ECRAN BLEU DE XELL");
    xo_netlog_line("CONTROLEUR : INTERRUPTIONS PREPAREES COMME XELL (3 REGLAGES)");
    if (boot_video_ready) {
        xo_netlog_line("ECRAN : DEJA PRET AU DEPART, PAS PREPARE UNE SECONDE FOIS");
    } else {
        xo_netlog_line("ECRAN : PREPARE AU DEMARRAGE PAR XENONOS (LIBXENON)");
        video_log(boot_video_code);
    }
    xo_netlog_line(boot_video_source == 2u ? "ECRAN : PRIS TEL QUE PREPARE"
                   : boot_video_source == 1u ? "ECRAN : PRIS TEL QUE LAISSE AU DEPART" : "ECRAN : AUCUNE IMAGE UTILISABLE");
    xo_netlog_line("SON HDMI : PREPARE AU DEMARRAGE PAR XENONOS (COMME LIBXENON)");
    hdmi_log(boot_hdmi_code);
    /* V1.62.1: after how many eighths of a millisecond the controller's answers came so far (the EDID's
     * messages, nearly all of them). */
    char line[XO_NETLOG_WIDTH];
    u32 spread[10], n = put(line, 0, "CONTROLEUR : REPONSES APRES 0 A 8 HUITIEMES DE MS :");
    xo_smc_ask_spread(spread);
    for (u32 i = 0; i < 9u; ++i) {
        n = put(line, n, " ");
        n = put_dec(line, n, spread[i]);
    }
    n = put(line, n, ", PLUS TARD ");
    put_dec(line, n, spread[9]);
    xo_netlog_line(line);
    log_number(line, "CONTROLEUR : ATTENDU AVANT D'ENVOYER ", xo_smc_send_waited(), " HUITIEMES DE MS");      /* V1.63.1. */
    xo_netlog_line(line);
    xo_netlog_line("DISQUE ET LECTEUR : PREPARATION AU DEMARRAGE PAR XENONOS (COMME LIBXENON)");
    ata_log();
}

/* ---- V1.78.0: the interface's sounds, the weather, "Reprendre" forgotten ---- */
#ifdef XO_CRASH_TEST                            /* That build has no menu: none of it. */
static void chime_turn(void) {}
static void menu_sound(void) {}
static void weather_turn(void) {}
static void disc_watch(void) {}
static void cd_turn(void) {}
static void cd_tray(void) {}
static u32 track_piece(u32 offset, u8 *out, u32 bytes) {
    (void)offset;
    (void)out;
    (void)bytes;
    return 1;
}
static void open_track(void) { play_track(); }  /* That build has no programs' player: the kernel's own. */
static u32 rip_head(u32 track, const u8 **head) {
    (void)track;
    (void)head;
    return 0;
}
static u32 track_next(int step, char *name, u32 capacity, u32 *where) {
    (void)step;
    (void)name;
    (void)capacity;
    (void)where;
    return 0;
}
#else
/* The sound being played is given to the sound driver block by block, as it has room: `most` blocks at most, never
 * a wait. */
static void chime_feed(u32 most) {
    static u8 block[XO_CHIME_BLOCK];
    for (; most && xo_chime_busy() && xo_sound_room(); --most) {
        if (!xo_chime_block(block)) break;
        xo_sound_pcm(block);
    }
}

/* The start's own sound, once, when the menu has taken the screen (the settings are read by then: Réglages › Son
 * may have said no), then fed turn after turn. Never while a program is open: the sound is its own, and what was
 * left of the start's is let go. */
static void chime_turn(void) {
    static u32 started;
    if (!started && ui.on && !boot_screen_on) {
        started = 1;
        if (xo_menu_boot_sound() && !programs_open()) xo_chime_play(XO_CHIME_START, 210u);
    }
    if (programs_open()) {
        if (xo_chime_busy()) xo_chime_play(0, 0);
        return;
    }
    chime_feed(8u);
}

/* What the menu just heard: B, A (and START, X, Y), LB or RB, anything else (the cross, a stick). A menu's sound
 * is short (a fifth of a second at most): given whole to the driver at once, so that it is heard even when what was
 * pressed keeps the kernel busy (a page read on the key, a program launched). */
static void menu_sound(void) {
    u32 pressed = xo_menu_pressed(), level = xo_menu_sounds() == 2u ? 230u : xo_menu_sounds() ? 110u : 0u;
    if (!level || !pressed || programs_open() || loop.working) return;
    xo_chime_play(pressed & XO_PAD_B ? XO_CHIME_BACK
                  : pressed & (XO_PAD_A | XO_PAD_START | XO_PAD_X | XO_PAD_Y) ? XO_CHIME_OPEN
                  : pressed & (XO_PAD_LB | XO_PAD_RB) ? XO_CHIME_TURN : XO_CHIME_MOVE, level);
    chime_feed(24u);
}

/* The lookup let go: its connection closed, tried again later (a place: three times, then given up). */
static void weather_fail(const char *why) {
    if (weather.sock) xo_sock_close(&socks, WEATHER_OWNER, weather.sock, loop.uptime_ms);
    weather.sock = weather.state = 0;
    weather.tries++;
    weather.tried_at = loop.uptime_ms;
    xo_netlog_line(why);
    if (weather.what == 2u && weather.tries >= 3u) {
        weather.typed[0] = 0;
        weather.tries = 0;
        xo_shell_note("M\xe9t\xe9o : pas de r\xe9ponse", XO_ICON_ALERT, loop.uptime_ms);
    }
}

/* The answer is whole: the weather, or where the place typed is (kept, with the settings). The journal says
 * that it was read, never what or where. */
static void weather_done(void) {
    u32 what = weather.what;
    xo_sock_close(&socks, WEATHER_OWNER, weather.sock, loop.uptime_ms);
    weather.sock = weather.state = 0;
    if (what == 1u) {
        struct xo_weather read;
        if (!xo_weather_read(weather.answer, weather.got, &read)) {
            weather.tries++;
            weather.tried_at = loop.uptime_ms;
            xo_netlog_line("METEO : REPONSE NON COMPRISE");
            return;
        }
        weather.now = read;
        weather.known = 1;
        weather.known_at = loop.uptime_ms;
        weather.tries = 0;
        xo_netlog_line("METEO : LUE");
        return;
    }
    struct xo_weather_place place;
    weather.typed[0] = 0;
    weather.tries = 0;
    if (xo_weather_place_read(weather.answer, weather.got, &place)) {
        u32 n = 0;
        for (; place.name[n] && n + 1u < sizeof(weather.place); ++n) weather.place[n] = place.name[n];
        weather.place[n] = 0;
        weather.latitude = place.latitude;
        weather.longitude = place.longitude;
        weather.set = 1;
        weather.known = 0;                      /* Its weather: at the next turn. */
        xo_menu_set_weather(weather.place, xo_menu_fahrenheit());
        settings_save();
        xo_netlog_line("METEO : LIEU TROUVE");
    } else {
        xo_netlog_line("METEO : LIEU INTROUVABLE");
        xo_shell_note("M\xe9t\xe9o : lieu introuvable", XO_ICON_ALERT, loop.uptime_ms);
    }
    publish();
}

/* One turn: a lookup begun when one is due (a place typed; the weather when it is half an hour old), then led
 * to its end without ever waiting: the name found, the connection made, the request sent, the answer read. */
static void weather_turn(void) {
    u8 request[320], random[16];
    if (!weather.state) {
        u32 what = weather.typed[0] ? 2u
                   : weather.set && (!weather.known || loop.uptime_ms - weather.known_at >= WEATHER_EVERY_MS) ? 1u : 0u;
        if (!what || !inet.open || loop.app_running || loop.working || !xo_heap_is_open()) return;
        if (weather.tries && loop.uptime_ms - weather.tried_at < (what == 2u ? 3000u : WEATHER_AGAIN_MS)) return;
        if (!socks_memory) {
            socks_memory = (u8 *)xo_heap_take(XO_SOCK_MEMORY, XO_OWNER_KERNEL);
            if (!socks_memory) return;
            xo_socks_init(&socks, socks_memory);
        }
        xo_socks_switch(&socks, inet.open);
        if (!xo_socks_busy(&socks)) socks_way(1);
        entropy_take(random, sizeof(random));
        weather.sock = xo_sock_open(&socks, WEATHER_OWNER, what == 2u ? XO_WEATHER_PLACES_HOST : XO_WEATHER_HOST, 80u, random,
                                    loop.uptime_ms);
        for (u32 i = 0; i < sizeof(random); ++i) ((volatile u8 *)random)[i] = 0;
        weather.what = what;
        if (!weather.sock) {
            weather.tries++;
            weather.tried_at = loop.uptime_ms;
            return;
        }
        weather.state = 1;
        weather.since = loop.uptime_ms;
        weather.got = 0;
        return;
    }
    u32 state = xo_sock_state(&socks, WEATHER_OWNER, weather.sock);
    if (weather.state == 1u) {
        if (state == XO_NET_OPEN) {
            u32 bytes = weather.what == 2u ? xo_weather_place_request(request, sizeof(request), weather.typed)
                                           : xo_weather_request(request, sizeof(request), weather.latitude, weather.longitude);
            if (!bytes || xo_sock_send(&socks, WEATHER_OWNER, weather.sock, request, bytes) != bytes) {
                weather_fail("METEO : DEMANDE NON ENVOYEE");
                return;
            }
            weather.state = 2;
            weather.since = loop.uptime_ms;
        } else if ((state != XO_NET_FINDING && state != XO_NET_CONNECTING) || loop.uptime_ms - weather.since > WEATHER_WAIT_MS) {
            weather_fail("METEO : PAS DE CONNEXION AU SERVICE");
        }
        return;
    }
    u32 room = (u32)sizeof(weather.answer) - weather.got;
    u32 came = room ? xo_sock_receive(&socks, WEATHER_OWNER, weather.sock, weather.answer + weather.got, room) : 0u;
    weather.got += came;
    if (!room || (state != XO_NET_OPEN && !came)) weather_done();       /* All of it: the other side has closed. */
    else if (loop.uptime_ms - weather.since > WEATHER_WAIT_MS) weather_fail("METEO : REPONSE TROP LENTE");
}

/* Réglages › Langue et région › Lieu de la météo: what was typed. Nothing: no weather any more, nothing asked of
 * anyone. A name: looked for at the next turn, when the Internet is open. */
static void weather_asked(void) {
    char text[XO_KEYBOARD_MAX + 1u];
    u32 from = 0, n = 0;
    if (xo_menu_answer(text, sizeof(text)) != XO_TEXT_WEATHER) return;
    if (loop.remote_until) {                    /* The user's, from his pad: a press sent by the PC changes nothing. */
        xo_netlog_line("METEO : REFUSE (APPUI VENU DU PC)");
        return;
    }
    while (text[from] == ' ') ++from;
    if (!text[from]) {
        weather.set = weather.known = weather.state = 0;
        if (weather.sock) xo_sock_close(&socks, WEATHER_OWNER, weather.sock, loop.uptime_ms);
        weather.sock = 0;
        weather.place[0] = weather.typed[0] = 0;
        xo_menu_set_weather("", xo_menu_fahrenheit());
        settings_save();
        xo_netlog_line("METEO : PLUS DE LIEU");
        return;
    }
    if (!inet.open) {
        xo_shell_note("M\xe9t\xe9o : Internet est ferm\xe9", XO_ICON_ALERT, loop.uptime_ms);
        return;
    }
    for (; text[from + n] && n < XO_WEATHER_TYPED_MOST; ++n) weather.typed[n] = text[from + n];
    weather.typed[n] = 0;
    weather.tries = 0;
    xo_shell_note("Recherche du lieu...", XO_ICON_GLOBE, loop.uptime_ms);
}

/* Réglages › Personnalisation › Oublier « Reprendre »: the list empty, on the key too (a blank line: the file
 * stays, so that the last game of before V1.77.0 is not taken for the list again). */
static void recents_forget(void) {
    u8 blank[2] = {'\r', '\n'};
    u32 written = 0;
    recent_count = 0;
    for (u32 k = 0; k < XO_MENU_RECENTS; ++k) recent_part[k] = 0;
    recents_named();
    u32 code = xo_disk_key_replace(recents_path(), RECENTS_FILE, blank, sizeof(blank), fatx_stamp(), &written);
    xo_netlog_line(code ? "REPRENDRE : LISTE NON EFFACEE" : "REPRENDRE : LISTE EFFACEE");
    xo_shell_note(code ? "Liste non effac\xe9" "e : erreur de la cl\xe9" : "\xab Reprendre \xbb est vide",
                  code ? XO_ICON_ALERT : XO_ICON_CHECK, loop.uptime_ms);
}

/* V1.79.0: the document becomes the sound track `track` of the audio disc the browser shows: "Piste 03.wav", its
 * size as a WAV. */
static void document_track(u32 track) {
    u32 n = put(document.name, 0, "Piste 00.wav");
    if (n >= 8u) {
        document.name[6] = (char)('0' + track / 10u % 10u);
        document.name[7] = (char)('0' + track % 10u);
    }
    document.source = DOCUMENT_TRACK;
    document.generation = 0;
    document.mounts = xo_disk_mounts();
    document.cluster = track;
    document.vob.parts = 0;
    document.size = track_head_make(track);     /* V1.80.0: its titles in its head, when MusicBrainz said them. */
    document.folder = 0;
    document.place = document.places = 0;
}

/* The disc's sound track before (`step` < 0), after (> 0) or the same (0), as doc_next gives a folder's sounds:
 * data tracks are passed over. */
static u32 track_next(int step, char *name, u32 capacity, u32 *where) {
    const struct xo_dvd_toc *toc = xo_disk_toc();
    u32 count = 0, place = 0, target = 0;
    if (!name || !where || !toc || !document.given || document.program != serving || document.mounts != xo_disk_mounts())
        return 0;
    for (u32 t = 1; t <= toc->tracks; ++t) {
        if (!xo_disk_track_size(t)) continue;
        ++count;
        if (t == document.cluster) place = count;
    }
    u32 want = !place ? 0u : step < 0 ? place - 1u : step > 0 ? place + 1u : place;
    if (!want || want > count) return 0;                /* No longer there; or the first, the last. */
    for (u32 t = 1, seen = 0; t <= toc->tracks && !target; ++t)
        if (xo_disk_track_size(t) && ++seen == want) target = t;
    document_track(target);
    where[0] = want;
    where[1] = count;
    document.place = want;                      /* Said by the guide's panel. */
    document.places = count;
    return api_doc_name(name, capacity);
}

/* V1.79.0 (the user's "quand un CD audio est dans le lecteur ce n'est pas Pulsar qui lit la musique"): a track
 * of an audio disc chosen in the browser is given to PULSAR.XOA as its document, as a sound file is (the track
 * read as a WAV, the next and the one before by doc_next). Without PULSAR.XOA on the key: the kernel's own player,
 * as before. Nothing of a disc is kept for "Reprendre". The journal says the track's number, never a title. */
static void open_track(void) {
    char line[XO_NETLOG_WIDTH];
    const struct xo_fat_entry *chosen = xo_files_selected();
    u32 problem = 0, where = 0, track = chosen ? chosen->cluster : 0u, waiting = waiting_program();
    struct xo_fat *key = xo_disk_volume(&problem);
    struct xo_fat_entry player;
    if (document.game) document_forget();
    if (!xo_disk_track_size(track)) {            /* Not a sound track (or the disc changed): the list again. */
        xo_files_after_picture(0);
        return;
    }
    if (document.given && waiting < XO_PROGRAMS && document.program == waiting) {
        if (document.video) {                   /* The video player waits behind with its film. */
            xo_files_after_picture(XO_FILES_PLAYER_BUSY);
            return;
        }
        document_track(track);                  /* The player waiting behind plays this one instead. */
        opened[waiting].orders = XO_ORDER_NEW;
        log_number(line, "CD AUDIO : UNE AUTRE PISTE AU LECTEUR QUI ATTENDAIT, PISTE ", track, "");
        xo_netlog_line(line);
        bring_back(waiting);
        front(waiting, 0);
        return;
    }
    if (!key || xo_app_locate(key, "PULSAR.XOA", &player, &where)) {
        xo_netlog_line("CD AUDIO : PULSAR.XOA ABSENT DE LA CLE, LE LECTEUR DU NOYAU");
        play_track();
        return;
    }
    document.given = 0;                         /* Given by run_program, to the place it takes. */
    document_track(track);
    document.video = 0;
    log_number(line, "CD AUDIO : UNE PISTE EST DONNEE A PULSAR.XOA, PISTE ", track, "");
    xo_netlog_line(line);
    launch_named(document.name, "CD audio", 1);
    run_program(key, &player, XO_DISK_KEY, where, 1);
    launch_end();
}

/* V1.82.2 (the user's "Essai du lecteur", 17 December 2026): an original PlayStation disc, put in twice, was not
 * seen; asked 9 and 24 s after the tray closed, the drive said "not ready, no disc" (key 2, code 0x3A) where an
 * audio CD is seen in 6 s. After the tray moved, the drive is now asked again for DISC_WATCH_MS while it says "no
 * disc" or "not ready", and each new answer goes to the journal with the seconds since: the drive's own codes (the
 * key, code and qualifier of the REQUEST SENSE that already follows a peek, no packet of its own), the tracks of a
 * list, or why the questions ended. Never what the disc is. The drive is not told to spin the disc: it refused START
 * STOP UNIT in V1.8.0, and that packet stays out (AGENTS.md). Returns 1 to ask again. */
static u32 disc_heard(u32 code, u32 said, const struct xo_dvd_toc *toc, u32 since_ms, u32 asked) {
    char text[100];
    u32 answer = code == XO_DVD_OK || code == XO_DVD_STOPPED ? 0 : said, n;
    u32 again = (code == XO_DVD_NOT_READY || code == XO_DVD_NO_DISC) && since_ms < DISC_WATCH_MS;
    if (again && answer == disc_seen.heard) return 1;       /* Nothing new: said once is enough. */
    n = put(text, 0, "LECTEUR, TIROIR + ");
    n = put_dec(text, n, since_ms / 1000u);
    n = put(text, n, " S : ");
    if (code == XO_DVD_STOPPED) {               /* The user went to something: the drive left alone. */
        n = put(text, n, "QUESTIONS ARRETEES (MENU OCCUPE), ");
        n = put_dec(text, n, asked);
    } else if (code == XO_DVD_OK) {
        u32 data = 0;
        for (u32 t = 0; t < toc->tracks; ++t) data += toc->data[t] != 0;
        n = put(text, n, "LISTE DE ");
        n = put_dec(text, n, toc->tracks);
        n = put(text, n, " PISTES, DONNEES ");
        n = put_dec(text, n, data);
    } else if (answer == disc_seen.heard) {     /* The same answer to the end. */
        n = put(text, n, "TOUJOURS PAREIL, QUESTIONS ");
        n = put_dec(text, n, asked);
    } else if (answer == 0xffffffffu) {
        n = put(text, n, "SANS REPONSE, ISSUE ");
        n = put_dec(text, n, code);
    } else {
        n = put(text, n, "CLE ");
        n = put_dec(text, n, answer >> 16);
        n = put(text, n, ", CODE ");
        n = put_dec(text, n, (answer >> 8) & 0xffu);
        n = put(text, n, ", PRECISION ");
        n = put_dec(text, n, answer & 0xffu);
    }
    if (!again && code != XO_DVD_OK && code != XO_DVD_STOPPED) put(text, n, ", FIN");
    disc_seen.heard = answer;
    xo_netlog_line(text);
    return again;
}

/* V1.82.3: why a question went unanswered, after `n` in `text` (100 signs). */
static u32 quiz_why(char *text, u32 n, u32 code, u32 said) {
    if (said == 0xffffffffu) {
        n = put_in(text, 100, n, "SANS REPONSE, ISSUE ");
        return put_dec_in(text, 100, n, code);
    }
    n = put_in(text, 100, n, "REFUS CLE ");
    n = put_dec_in(text, 100, n, said >> 16);
    n = put_in(text, 100, n, " CODE ");
    n = put_dec_in(text, 100, n, (said >> 8) & 0xffu);
    n = put_in(text, 100, n, " PRECISION ");
    return put_dec_in(text, 100, n, said & 0xffu);
}

/* V1.82.3 (the user's "on ne peut pas créer un petit programme pour forcer des lectures ou des demandes au lecteur
 * pour l'interroger", 18 December 2026): once the drive's answers after the tray moved are known (a list, or the
 * same refusal to the end), the questions that change nothing (kernel/dvd.c, xo_dvd_quiz), their answers to the
 * journal: codes and counts, never what the disc holds. The kinds: 0x20 a CD-ROM XA (a PlayStation's), 0x00 an
 * audio CD or a CD-ROM; the profiles: 0008 a CD-ROM, 0010 a DVD-ROM, 0000 none. */
static void disc_quiz(void) {
    static struct xo_dvd_quiz q;
    char text[100];
    u32 n;
    if (xo_dvd_quiz(&q) != XO_DVD_OK) {
        xo_netlog_line("LECTEUR, QUESTIONS : LE LECTEUR NE REPOND PAS");
        return;
    }
    n = put(text, 0, "LECTEUR, MICROLOGICIEL ");
    n = put(text, n, q.revision[0] ? q.revision : "?");
    n = put(text, n, ", PRET : ");
    if (q.ready == XO_DVD_OK) put(text, n, "OUI");
    else quiz_why(text, n, q.ready, q.ready_sense);
    xo_netlog_line(text);
    n = put(text, 0, "LECTEUR, EVENEMENTS : ");
    if (q.events == XO_DVD_OK) {
        n = put(text, n, "DISQUE ");
        n = put_dec(text, n, (q.media_status >> 1) & 1u);
        n = put(text, n, ", TIROIR OUVERT ");
        n = put_dec(text, n, q.media_status & 1u);
        n = put(text, n, ", EVENEMENT ");
        put_dec(text, n, q.media_event);
    } else {
        quiz_why(text, n, q.events, q.events_sense);
    }
    xo_netlog_line(text);
    n = put(text, 0, "LECTEUR, PROFIL : ");
    if (q.config == XO_DVD_OK) {
        n = put(text, n, "ACTUEL ");
        n = put_hex(text, n, q.profile, 4);
        n = put(text, n, ", CONNUS");
        for (u32 i = 0; i < q.profiles_n; ++i) {
            n = put(text, n, " ");
            n = put_hex(text, n, q.profiles[i], 4);
        }
    } else {
        quiz_why(text, n, q.config, q.config_sense);
    }
    xo_netlog_line(text);
    n = put(text, 0, "LECTEUR, CAPACITES : ");
    if (q.caps == XO_DVD_OK) {
        n = put_hex(text, n, q.caps_bytes, 8);
        n = put(text, n, ", VITESSE MAX ");
        n = put_dec(text, n, q.max_kbs);
        n = put(text, n, " KO/S, ACTUELLE ");
        n = put_dec(text, n, q.now_kbs);
        put(text, n, " KO/S");
    } else {
        quiz_why(text, n, q.caps, q.caps_sense);
    }
    xo_netlog_line(text);
    n = put(text, 0, "LECTEUR, DISQUE : ");
    if (q.info == XO_DVD_OK) {
        n = put(text, n, "ETAT ");
        n = put_hex(text, n, q.disc_status, 2);
        n = put(text, n, ", SESSIONS ");
        n = put_dec(text, n, q.sessions);
        n = put(text, n, ", GENRE ");
        put_hex(text, n, q.disc_kind, 2);
    } else {
        quiz_why(text, n, q.info, q.info_sense);
    }
    xo_netlog_line(text);
    n = put(text, 0, "LECTEUR, TABLE COMPLETE : ");
    if (q.full == XO_DVD_OK) {
        n = put(text, n, "ENTREES ");
        n = put_dec(text, n, q.points);
        n = put(text, n, ", GENRE ");
        if (q.full_kind == 0xffffffffu) put(text, n, "?");
        else put_hex(text, n, q.full_kind, 2);
    } else {
        quiz_why(text, n, q.full, q.full_sense);
    }
    xo_netlog_line(text);
    n = put(text, 0, "LECTEUR, MECANISME : ");
    if (q.mech == XO_DVD_OK) {
        n = put_hex(text, n, q.mech_state, 2);
        n = put(text, n, ", TIROIR OUVERT ");
        put_dec(text, n, (q.mech_state >> 4) & 1u);
    } else {
        quiz_why(text, n, q.mech, q.mech_sense);
    }
    xo_netlog_line(text);
    n = put(text, 0, "LECTEUR, SECTEUR 16, SES DONNEES : ");
    if (q.data16 == XO_DVD_OK) put(text, n, "LUES");
    else quiz_why(text, n, q.data16, q.data16_sense);
    xo_netlog_line(text);
    n = put(text, 0, "LECTEUR, SECTEUR 16, ENTIER : ");
    if (q.raw16 == XO_DVD_OK) put(text, n, "LU");
    else quiz_why(text, n, q.raw16, q.raw16_sense);
    xo_netlog_line(text);
}

/* V1.79.0: a disc put in the drive (or there when the menu came) is said: on the main menu, the question
 * "A : JOUER (OUVRIR), B : FERMER"; elsewhere, and for the one that was there at power-on, a note. Asked of the
 * drive only when nothing else may be using it: no program open, nothing at work, the browser not on the screen.
 * The journal says the kind, never what the disc is. */
static void disc_watch(void) {
    static struct xo_dvd_toc toc;
    u32 audio = 0;
    if (!disc_seen.boot_done && ui.on && !boot_screen_on) {
        disc_seen.boot_done = 1;
        if (!disc_seen.due) {
            disc_seen.due = disc_seen.from_boot = 1;
            disc_seen.at = loop.uptime_ms + DISC_SEEN_FIRST_MS + 2000u;
            disc_seen.tries = 0;
        }
    }
    if (!disc_seen.due || !disc_seen.boot_done || (int)(loop.uptime_ms - disc_seen.at) < 0) return;
    if (programs_open() || loop.app_running || loop.working || ui.resting || xo_menu_screen() == XO_MENU_FILES) {
        disc_seen.due = 0;                      /* The user is at something: not asked, not said. */
        if (!disc_seen.from_boot && disc_seen.tries)    /* V1.82.2: the journal says the questions ended there. */
            disc_heard(XO_DVD_STOPPED, 0, &toc, loop.uptime_ms - disc_seen.since, disc_seen.tries);
        return;
    }
    u32 code = xo_dvd_peek(&toc);
    ++disc_seen.tries;
    if (disc_seen.from_boot ? code == XO_DVD_NOT_READY && disc_seen.tries < DISC_SEEN_TRIES
                            : disc_heard(code, xo_dvd_peek_sense(), &toc, loop.uptime_ms - disc_seen.since, disc_seen.tries)) {
        disc_seen.at = loop.uptime_ms + DISC_SEEN_AGAIN_MS;     /* V1.82.2: after the tray moved, for 60 s. */
        return;
    }
    disc_seen.due = 0;
    if (!disc_seen.from_boot) disc_quiz();      /* V1.82.3: the drive questioned, its answers to the journal. */
    if (code != XO_DVD_OK) return;              /* No disc, a tray open, a drive that says nothing: nothing said. */
    for (u32 t = 0; t < toc.tracks; ++t) audio |= !toc.data[t];
    if (audio) cd_ask(&toc);                    /* V1.80.0: its titles, asked of MusicBrainz. */
    xo_netlog_line(audio ? "DISQUE : UN CD AUDIO EST DANS LE LECTEUR" : "DISQUE : UN DISQUE EST DANS LE LECTEUR");
    if (disc_seen.from_boot || !xo_menu_disc(audio))
        xo_shell_note(audio ? "CD audio" : "Un disque est dans le lecteur.", XO_ICON_DISC, loop.uptime_ms);
    publish();
}

/* ---- V1.80.0 (the user's "comme on a le https on peut ajouter la détection du CD audio ?"): an audio CD's album,
 * artist and titles, asked of MusicBrainz (include/cdinfo.h: what is sent, and nothing else). A disc is asked about
 * once (its identifier kept: the same disc put in again is not asked again), when the Internet is open and
 * Réglages › Son says yes, through one of the programs' connections, never waiting; a program may be open (Pulsar
 * playing the disc). What was found names the disc page's rows, fills the disc's window and goes into the head of
 * the WAV a track is read as (Pulsar shows it). The journal says that titles were found, never which. ---- */
#define CDINFO_OWNER 10u                        /* Its connections' owner: no program's, not the weather's. */
#define CDINFO_ANSWER_MOST (256u << 10)
#define CDINFO_WAIT_MS 20000u
#define CDINFO_AGAIN_MS 30000u
#define CDINFO_TRIES 3u
/* V1.80.1 (the console, 16 December 2026: "MUSICBRAINZ OCCUPE" three times in a minute, no titles; from the PC it
 * answers "busy" about one time in two): its "busy" asked again soon, 3 s later (it asks for one request a second
 * at most), for a minute; then given up for this disc. */
#define CDINFO_BUSY_AGAIN_MS 3000u
#define CDINFO_BUSY_TRIES 20u
static struct {
    char id[XO_CDINFO_ID_BYTES], toc[XO_CDINFO_TOC_BYTES];
    u32 tracks, table;                          /* Its sound tracks; the table's tracks. */
    u32 state, sock, since, got, tries, tried_at;   /* The lookup: 0 none, 1 connecting, 2 reading. */
    u32 busy, again;                            /* V1.80.1: its "busy" answers; how long before asking again. */
    u32 done;                                   /* 0 not yet, 1 found, 2 unknown to it, 3 given up. */
    u32 mounts_seen, mounts_named;              /* The disc page's mount looked at; the one its rows were named in. */
    u8 *answer;
    struct xo_cdinfo found;
} cd;
static u8 track_head[XO_CDINFO_HEAD_MOST];
static u32 track_head_bytes;

/* The answer's memory and the connection let go. */
static void cd_let_go(void) {
    if (cd.sock) xo_sock_close(&socks, CDINFO_OWNER, cd.sock, loop.uptime_ms);
    if (cd.answer) xo_heap_give(cd.answer);
    cd.sock = cd.state = 0;
    cd.answer = 0;
}

/* The disc whose table this is: asked about, unless it is the one asked about already. */
static void cd_ask(const struct xo_dvd_toc *toc) {
    char id[XO_CDINFO_ID_BYTES];
    static char table[XO_CDINFO_TOC_BYTES];
    u32 sound = xo_cdinfo_disc(toc, id, table), same = 1;
    if (!sound) return;
    for (u32 k = 0; same && k < XO_CDINFO_ID_BYTES; ++k) {
        same = id[k] == cd.id[k];
        if (!id[k]) break;
    }
    if (same) return;
    cd_let_go();
    for (u32 k = 0; k < XO_CDINFO_ID_BYTES; ++k) cd.id[k] = id[k];
    for (u32 k = 0; k < XO_CDINFO_TOC_BYTES; ++k) cd.toc[k] = table[k];
    cd.tracks = sound;
    cd.table = toc->tracks;
    cd.done = cd.tries = cd.busy = cd.again = cd.mounts_named = 0;
}

/* The title of the table's track `track`: by its place among the sound tracks, or by its number when MusicBrainz
 * lists every track of the table. */
static const char *cd_title(const struct xo_dvd_toc *toc, u32 track) {
    u32 place = 0;
    if (cd.done != 1u || !toc || !track || track > toc->tracks || toc->data[track - 1u]) return 0;
    if (cd.found.tracks == toc->tracks) return cd.found.title[track - 1u];
    for (u32 t = 0; t < track; ++t) place += !toc->data[t];
    return place && place <= cd.found.tracks ? cd.found.title[place - 1u] : 0;
}

/* The disc page's rows named, when what was found is for the disc mounted. */
static void cd_name_rows(void) {
    static char names[XO_DVD_TRACKS][XO_CDINFO_TEXT];
    const struct xo_dvd_toc *toc = xo_disk_toc();
    if (!toc || cd.mounts_seen != xo_disk_mounts()) return;
    for (u32 t = 0; t < XO_DVD_TRACKS; ++t) {
        const char *title = t < toc->tracks ? cd_title(toc, t + 1u) : 0;
        u32 n = 0;
        for (; title && title[n] && n + 1u < XO_CDINFO_TEXT; ++n) names[t][n] = title[n];
        names[t][n] = 0;
    }
    xo_disk_track_names(&names[0][0], XO_CDINFO_TEXT, toc->tracks);
    xo_disk_album(cd.done == 1u ? cd.found.album : 0);     /* V1.82.0: a whole CD copied goes into its folder. */
    cd.mounts_named = xo_disk_mounts();
    if (xo_menu_screen() == XO_MENU_FILES && xo_files_names_changed()) publish();
}

static void cd_fail(const char *why) {
    cd_let_go();
    cd.tries++;
    cd.tried_at = loop.uptime_ms;
    cd.again = CDINFO_AGAIN_MS;
    xo_netlog_line(why);
    if (cd.tries >= CDINFO_TRIES) cd.done = 3;
}

/* V1.80.1: its "busy" asked again soon, 3 s later; said once (`why`), and when given up. */
static void cd_busy(const char *why) {
    cd_let_go();
    cd.busy++;
    cd.tried_at = loop.uptime_ms;
    cd.again = CDINFO_BUSY_AGAIN_MS;
    if (cd.busy == 1u) xo_netlog_line(why);
    if (cd.busy >= CDINFO_BUSY_TRIES) {
        cd.done = 3;
        xo_netlog_line("CD AUDIO : MUSICBRAINZ TOUJOURS OCCUPE, ABANDON");
    }
}

/* The answer is whole: what it says. */
static void cd_done(void) {
    char line[XO_NETLOG_WIDTH];
    u32 code = xo_cdinfo_read(cd.answer, cd.got, cd.id, cd.tracks, &cd.found);
    if (code == XO_CDINFO_BUSY) {
        cd_busy("CD AUDIO : MUSICBRAINZ OCCUPE, REDEMANDE DANS 3 S");
        return;
    }
    if (code == XO_CDINFO_WRONG) {
        /* V1.82.4 (18 December 2026: "NON COMPRISE" three times, while MusicBrainz answered "busy" to every
         * client): no answer, one cut off, or its gateway's trouble (500, 502, 504) is asked again as "busy" is;
         * anything else is said with its status and its size. */
        u32 status = xo_cdinfo_status(cd.answer, cd.got);
        if (!status || status == 500u || status == 502u || status == 504u) {
            u32 n = put(line, 0, status ? "CD AUDIO : MUSICBRAINZ EN DIFFICULTE, ETAT " : "CD AUDIO : MUSICBRAINZ SANS REPONSE, OCTETS ");
            n = put_dec(line, n, status ? status : cd.got);
            put(line, n, ", REDEMANDE DANS 3 S");
            cd_busy(line);
            return;
        }
        u32 n = put(line, 0, "CD AUDIO : REPONSE DE MUSICBRAINZ NON COMPRISE, ETAT ");
        n = put_dec(line, n, status);
        n = put(line, n, ", OCTETS ");
        put_dec(line, n, cd.got);
        cd_fail(line);
        return;
    }
    cd_let_go();
    if (code == XO_CDINFO_UNKNOWN) {
        cd.done = 2;
        log_number(line, "CD AUDIO : DISQUE INCONNU DE MUSICBRAINZ, PISTES ", cd.tracks, "");    /* V1.80.1: how many. */
        xo_netlog_line(line);
        return;
    }
    cd.done = 1;
    log_number(line, "CD AUDIO : TITRES TROUVES (MUSICBRAINZ), PISTES ", cd.found.tracks, "");
    xo_netlog_line(line);
    if (!xo_menu_disc_titles(cd.found.album, cd.found.artist) && cd.found.album[0])
        xo_shell_note(cd.found.album, XO_ICON_DISC, loop.uptime_ms);
    if (xo_disk_source() == XO_DISK_DISC && xo_disk_audio()) cd_name_rows();
    publish();
}

/* V1.82.4 (18 December 2026: MusicBrainz asked twice more after the CD was taken out): the tray moved, a question
 * about a disc not answered yet is stopped, and a disc given up on is forgotten: the same disc put back is asked
 * about again. Titles found, or a disc unknown to it, are kept: the same disc put back is not asked again. */
static void cd_tray(void) {
    if (!cd.id[0] || cd.done == 1u || cd.done == 2u) return;
    if (!cd.done) xo_netlog_line("CD AUDIO : LE TIROIR A BOUGE, QUESTION A MUSICBRAINZ ARRETEE");
    cd_let_go();
    cd.id[0] = 0;
    cd.done = cd.tries = cd.busy = cd.again = 0;
}

static void cd_turn(void) {
    static u8 request[1600];
    u8 random[16];
    /* The disc page's audio CD: its table looked at once a mount; its rows named once titles are known. */
    if (xo_disk_source() == XO_DISK_DISC && xo_disk_audio() && cd.mounts_seen != xo_disk_mounts()) {
        cd.mounts_seen = xo_disk_mounts();
        cd_ask(xo_disk_toc());
    }
    if (cd.done == 1u && xo_disk_source() == XO_DISK_DISC && xo_disk_audio() && cd.mounts_named != xo_disk_mounts())
        cd_name_rows();
    if (!cd.id[0] || cd.done) return;
    if (!cd.state) {
        if (!inet.open || !xo_menu_cd_titles() || loop.working || !xo_heap_is_open()) return;
        if ((cd.tries || cd.busy) && loop.uptime_ms - cd.tried_at < cd.again) return;
        if (!socks_memory) {
            socks_memory = (u8 *)xo_heap_take(XO_SOCK_MEMORY, XO_OWNER_KERNEL);
            if (!socks_memory) return;
            xo_socks_init(&socks, socks_memory);
        }
        if (!cd.answer) cd.answer = (u8 *)xo_heap_take(CDINFO_ANSWER_MOST, XO_OWNER_KERNEL);
        if (!cd.answer) return;
        xo_socks_switch(&socks, inet.open);
        if (!xo_socks_busy(&socks)) socks_way(1);
        entropy_take(random, sizeof(random));
        cd.sock = xo_sock_open(&socks, CDINFO_OWNER, XO_CDINFO_HOST, 80u, random, loop.uptime_ms);
        for (u32 i = 0; i < sizeof(random); ++i) ((volatile u8 *)random)[i] = 0;
        if (!cd.sock) {
            cd_fail("CD AUDIO : PAS DE CONNEXION POUR MUSICBRAINZ");
            return;
        }
        cd.state = 1;
        cd.since = loop.uptime_ms;
        cd.got = 0;
        return;
    }
    u32 state = xo_sock_state(&socks, CDINFO_OWNER, cd.sock);
    if (cd.state == 1u) {
        if (state == XO_NET_OPEN) {
            char agent[32];
            u32 n = put(agent, 0, "XenonOS/");
            static const char version[] = XO_VERSION;
            put(agent, n, version[0] == 'V' ? &version[1] : version);     /* "XenonOS/1.80.0": nothing of the user. */
            u32 bytes = xo_cdinfo_request(request, sizeof(request), cd.id, cd.toc, agent);
            if (!bytes || xo_sock_send(&socks, CDINFO_OWNER, cd.sock, request, bytes) != bytes) {
                cd_fail("CD AUDIO : DEMANDE A MUSICBRAINZ NON ENVOYEE");
                return;
            }
            cd.state = 2;
            cd.since = loop.uptime_ms;
        } else if ((state != XO_NET_FINDING && state != XO_NET_CONNECTING) || loop.uptime_ms - cd.since > CDINFO_WAIT_MS) {
            cd_fail("CD AUDIO : PAS DE CONNEXION A MUSICBRAINZ");
        }
        return;
    }
    for (u32 turns = 0; turns < 8u; ++turns) {
        u32 room = CDINFO_ANSWER_MOST - cd.got;
        u32 came = room ? xo_sock_receive(&socks, CDINFO_OWNER, cd.sock, cd.answer + cd.got, room) : 0u;
        cd.got += came;
        if (!room || (state != XO_NET_OPEN && !came)) {     /* All of it (the other side has closed), or room for no more. */
            cd_done();
            return;
        }
        if (!came) break;
    }
    if (loop.uptime_ms - cd.since > CDINFO_WAIT_MS) cd_fail("CD AUDIO : REPONSE DE MUSICBRAINZ TROP LENTE");
}

/* The head of the WAV the track `track` is read as: its titles in it when they are known (Pulsar reads them).
 * The document's size. */
static u32 track_head_make(u32 track) {
    u32 plain = xo_disk_track_size(track);
    const char *title = cd_title(xo_disk_toc(), track);
    if (!plain) return 0;
    if (cd.mounts_seen != xo_disk_mounts()) title = 0;        /* What was found is another disc's. */
    track_head_bytes = xo_cdinfo_wav_head(track_head, sizeof(track_head), plain - XO_DISK_WAV_HEADER, title,
                                          title ? cd.found.artist : 0, title ? cd.found.album : 0);
    if (!track_head_bytes) track_head_bytes = xo_cdinfo_wav_head(track_head, sizeof(track_head), plain - XO_DISK_WAV_HEADER, 0, 0, 0);
    return plain - XO_DISK_WAV_HEADER + track_head_bytes;
}

static u32 track_piece(u32 offset, u8 *out, u32 bytes) {
    return xo_disk_track_read_with(document.cluster, track_head, track_head_bytes, offset, out, bytes);
}

/* V1.82.0 (the user's "si on rip un CD audio il faut créer un dossier avec le nom de l'album et le titre des
 * tracks"): a track copied as WAV gets the head Pulsar reads, its titles in it when they are known. */
static u32 rip_head(u32 track, const u8 **head) {
    if (!head || !track_head_make(track)) return 0;
    *head = track_head;
    return track_head_bytes;
}
#endif

/* V1.77.0: what is launched, said by who launches it (a game and its console, a film, a sound); without it, the
 * program's own file. `ending`: the name is a file's, what follows its last dot is left out. */
#ifdef XO_CRASH_TEST                            /* That build has no menu: nothing to show. */
static void launch_named(const char *name, const char *detail, u32 ending) {
    (void)name;
    (void)detail;
    (void)ending;
}
static void launch_show(const char *file) { (void)file; }
static void launch_end(void) {}
static void launch_text_mark(void) {}
#else
static void launch_named(const char *name, const char *detail, u32 ending) {
    u32 n = 0, dot = 0, d = 0;
    for (; name && name[n] && n + 1u < sizeof(launch.name); ++n) {
        launch.name[n] = name[n];
        if (name[n] == '.') dot = n;
    }
    launch.name[ending && dot ? dot : n] = 0;
    for (; detail && detail[d] && d + 1u < sizeof(launch.detail); ++d) launch.detail[d] = detail[d];
    launch.detail[d] = 0;
}

/* The launch shown (see `launch`, above): the picture made, grown over the menu image after image, then the
 * launch's face. Nothing when the chip does not draw the interface, in another layout, or without movement. */
static void launch_show(const char *file) {
    static struct xo_canvas canvas;
    struct xo_video_config small = video;
    if (!launch.name[0]) launch_named(file, "", 1);
    if (!ui.on || ui.resting || !chip_ui.on || chip_ui.lost || !slide.tint_right || !xo_menu_motion()
        || xo_theme_value(XO_THEME_LAYOUT) != 3u || loop.app_running)
        return;
    if (!launch.words) launch.words = xo_heap_take(LAUNCH_W * LAUNCH_H * 4u, XO_OWNER_KERNEL);
    if (!launch.art) launch.art = xo_heap_take(LAUNCH_W * LAUNCH_H * 4u, XO_OWNER_KERNEL);
    if (!launch.words || !launch.art) return;
    launch.w = 200u * video.height / 720u;
    launch.h = 128u * video.height / 720u;
    if (!launch.w || !launch.h || launch.w > LAUNCH_W || launch.h > LAUNCH_H) return;
    xo_shell_launch_from(launch.name, launch.art, launch.w, launch.h, &launch.x, &launch.y, &launch.shown_w, &launch.shown_h);
    small.width = small.pitch = LAUNCH_W;
    small.height = LAUNCH_H;
    small.bytes = LAUNCH_W * LAUNCH_H * 4u;
    for (u32 i = 0; i < LAUNCH_W * LAUNCH_H; ++i) launch.words[i] = 0;
    if (xo_canvas_begin(&canvas, &small, (volatile u32 *)launch.words)) return;
    xo_canvas_layer(&canvas, 1);
    xo_paint_picture(&canvas, 0, 0, launch.w, launch.h, launch.art, 255u);
    xo_flush_framebuffer((u32)launch.words, LAUNCH_W * LAUNCH_H * 4u);
    launch.tb = timebase_low();
    launch.on = 1;
    while (timebase_low() - launch.tb < LAUNCH_MS * (XO_TIMEBASE_HZ / 1000u) && chip_ui.on && !chip_ui.lost) ui_draw(0);
    launch.on = 2;
    xo_shell_launching(launch.name, launch.detail);
    u32 held = timebase_low();
    ui_draw(1);                                 /* The launch's face, at once. */
    while (timebase_low() - held < LAUNCH_HOLD_MS * (XO_TIMEBASE_HZ / 1000u) && chip_ui.on && !chip_ui.lost) ui_draw(0);
    xo_netlog_line("LANCEMENT : L'IMAGE A PRIS L'ECRAN");
}

/* V1.86.0: the text page's count as the program comes in front: once it moves, the launch's face goes. */
static void launch_text_mark(void) { launch.text = xo_console_generation(); }

/* The menu again, when the program is in front or was not started. */
static void launch_end(void) {
    launch.name[0] = launch.detail[0] = 0;
    if (!launch.on) return;
    launch.on = 0;
    xo_shell_launching("", "");
    face.pending = 1;
    face.cause = 0;
}
#endif

/* M122 (the user's decision, 5 December 2026, "Oui, écris M122"): the
 * start-up screen, from the moment the screen is ready until the launcher
 * takes it: the logo and a bar that moves at each step (kernel/logo.c).
 * Meanwhile the console's text is held: kept, still sent to the journal,
 * not drawn. A crash screen starts the console again and shows; a failed
 * memory self-test shows its text at once, without the logo. */
#define BOOT_STEPS 11u                          /* V1.23.9, V1.24.1: five before the loop, five in it, the last. */
static const char *boot_label = "DEMARRAGE";
static u32 boot_whole, boot_steps_done;

/* V1.55.0 (the user's "au démarrage on n'exploite pas le plein potentiel de la Xbox 360", then "Oui, étape 1";
 * docs/DEMARRAGE-ANIME.md): the start-up screen drawn about thirty times a second by a helper thread (kernel/bootanim.c),
 * so that it never stops while thread 0 waits for the key, the Wi-Fi or the screen. Thread 0 only gives it the
 * steps and the words; the job writes the image's memory and nothing else (no register, no device), and empties
 * its cache lines as thread 0 does. Held (the job asked to stop, then waited for) before anything else writes the
 * image or the screen's settings: the 1080p, the chip's start, the menu, a fault of thread 0. Thread 1 is never
 * asked: it watches thread 0 (xo_smp_guard). Without a free thread the screen stays as before, still. */
#define BOOT_MOTION_FRAME_MS 33u
#define BOOT_SCRATCH_BYTES 0x200000u
#define BOOT_SETTLED_MS 3200u                 /* V1.77.0: from there the animation only shimmers and fills its line. */

static u32 boot_motion_job(void *argument) {
    (void)argument;
    boot_motion.drawing = 1;
    __asm__ volatile("sync" ::: "memory");
    while (!boot_motion.stop) {
        u32 began = timebase_low(), whole = boot_motion.whole;
        boot_motion.whole = 0;
        u32 now = (began - boot_motion.start_tb) / (XO_TIMEBASE_HZ / 1000u);
        if (xo_boot_anim_frame(&video, (volatile u32 *)video.base, &boot_motion.anim, now, whole)) break;
        xo_flush_framebuffer(video.base, video.bytes);
        boot_motion.frames++;
        while (!boot_motion.stop && timebase_low() - began < BOOT_MOTION_FRAME_MS * (XO_TIMEBASE_HZ / 1000u))
            xo_smp_pause();
    }
    __asm__ volatile("sync" ::: "memory");
    boot_motion.drawing = 0;
    return boot_motion.frames;
}

/* Thread 0: the job on a free thread of another core first (5, 4, 3, 2), with the steps as they are. */
static void boot_motion_go(void) {
    boot_motion.paused = 0;
    if (!boot_screen_on || boot_motion.helper || boot_motion.faults) return;
    boot_motion.anim.done = boot_steps_done;
    boot_motion.anim.steps = BOOT_STEPS;
    boot_motion.anim.label = boot_label;
    boot_motion.stop = 0;
    boot_motion.whole = 1;
    if (!boot_motion.start_tb) boot_motion.start_tb = timebase_low() - boot_motion.ahead;     /* V1.81.0: on from the loader's. */
    /* V1.77.0: where the job makes each image before it shows it (two megabytes: a 1080p's stage too), taken once and
     * given back when the menu takes the screen; and the canvases' table of places made here, by thread 0, before
     * the job draws through one. */
    if (!boot_motion.anim.scratch) {
        struct xo_canvas first;
        boot_motion.anim.scratch = xo_heap_take(BOOT_SCRATCH_BYTES, XO_OWNER_KERNEL);
        boot_motion.anim.scratch_words = boot_motion.anim.scratch ? BOOT_SCRATCH_BYTES / 4u : 0u;
        (void)xo_canvas_begin(&first, &video, (volatile u32 *)video.base);
    }
    __asm__ volatile("sync" ::: "memory");
    static const u32 order[4] = {5u, 4u, 3u, 2u};
    for (u32 k = 0; k < 4u && !boot_motion.helper; ++k) boot_motion.helper = xo_smp_run_on(order[k], boot_motion_job, 0);
}

/* Thread 0: the job stopped and waited for (a tenth of a second at most: it draws an image in a few
 * milliseconds); after, the image is thread 0's alone. */
static void boot_motion_hold(void) {
    boot_motion.paused = 1;                     /* Until boot_motion_go: what is shown meanwhile is drawn still. */
    if (!boot_motion.helper) return;
    boot_motion.stop = 1;
    __asm__ volatile("sync" ::: "memory");
    u32 frames = 0;
    if (!xo_smp_wait(boot_motion.helper, &frames, 100u)) boot_motion.faults++;     /* Never again this start. */
    boot_motion.helper = 0;
}

static void boot_screen_show(u32 done) {
    if (!boot_screen_on) return;
    boot_steps_done = done;
    if (!boot_motion.helper && !boot_motion.paused) boot_motion_go();   /* V1.55.0: once the helpers are there. */
    if (boot_motion.helper) {                           /* The job draws: it is only told. */
        boot_motion.anim.done = done;
        boot_motion.anim.steps = BOOT_STEPS;
        boot_motion.anim.label = boot_label;
        if (boot_whole) boot_motion.whole = 1;
        boot_whole = 0;
        return;
    }
    /* V1.77.0: no job (not yet, held, or no free thread): the same screen, one image of it by thread 0, where the
     * animation is now; settled when the job never drew (its name, its words and its line are then all there). */
    if (!boot_motion.start_tb) boot_motion.start_tb = timebase_low() - boot_motion.ahead;
    u32 since = (timebase_low() - boot_motion.start_tb) / (XO_TIMEBASE_HZ / 1000u);
    if (!boot_motion.frames && since < BOOT_SETTLED_MS) since = BOOT_SETTLED_MS;
    boot_motion.anim.done = done;
    boot_motion.anim.steps = BOOT_STEPS;
    boot_motion.anim.label = boot_label;
    if (xo_boot_anim_frame(&video, (volatile u32 *)video.base, &boot_motion.anim, since, done == 0u || boot_whole)) {
        boot_screen_on = 0;                     /* Too small an image: the text, as before M122. */
        xo_console_hold(0);
    }
    boot_whole = 0;
    xo_flush_framebuffer(video.base, video.bytes);
}

/* V1.23.9: what the start-up is doing, under the bar (32 characters at most), while the logo shows. */
static void boot_screen_say(const char *label) {
    if (!boot_screen_on || label == boot_label) return;
    boot_label = label;
    boot_whole = 1;
    boot_screen_show(boot_steps_done);
}

/* V1.24.1: the whole logo again, after something else wrote the image shown (the chip's start). */
#ifndef XO_CRASH_TEST                           /* That build never starts the chip. */
static void boot_screen_again(void) {
    if (!boot_screen_on) return;
    boot_whole = 1;
    boot_screen_show(boot_steps_done);
}
#endif

/* V1.81.0: the loader's screen was the animation's beginning, whole, on an image of this size: on from there. */
static void boot_ahead(void) {
    if (boot_mark_width && boot_mark_width == video.width && boot_mark_height == video.height)
        boot_motion.ahead = XO_BOOT_MARK_MS * (XO_TIMEBASE_HZ / 1000u);
}

static void boot_screen_start(void) {
    if (!display || xenonos_mailbox.selftest_error) return;
    xo_console_hold(1);
    boot_screen_on = 1;
    boot_ahead();                               /* V1.81.0: on from the loader's filament. */
    boot_screen_show(0);
}

static void boot_screen_end(void) {
    if (!boot_screen_on) return;
    u32 helper = boot_motion.helper;
    boot_motion_hold();                         /* V1.55.0: the menu's from now on. */
    if (helper || boot_motion.faults) {
        char line[XO_NETLOG_WIDTH];
        u32 n = put(line, 0, "DEMARRAGE : ECRAN ANIME, ");
        n = put_dec(line, n, boot_motion.frames);
        n = put(line, n, " IMAGES");
        if (boot_motion.faults) put(line, n, ", ARRETE (FIL D'AIDE SANS REPONSE)");
        xo_netlog_line(line);
    }
    boot_screen_show(BOOT_STEPS);
    if (boot_motion.anim.scratch) xo_heap_give(boot_motion.anim.scratch);       /* V1.77.0: the animation's own memory. */
    boot_motion.anim.scratch = 0;
    boot_motion.anim.scratch_words = 0;
    boot_screen_on = 0;
#ifndef XO_CRASH_TEST
    xo_menu_deaf(0);                            /* V1.23.9: the menu hears again. */
#endif
    ui_draw(1);                                 /* The launcher takes the screen at once, */
    if (!ui.on) xo_console_hold(0);             /* else the text, as before M122. */
    publish();
}

/* V1.23.9 (the user's request of 8 December 2026). Until then the logo left as soon as the kernel's own
 * start was over, two seconds after power-on, and the rest was done under the menu: the key taken by the
 * fast controller (three seconds without a pad), the Wi-Fi joined again (the console answered nothing
 * for some seconds), then the 1080p (the screen went black for a moment). All of it now happens under
 * the logo, which says what is being done; the menu comes once, ready. The same steps, by the same
 * functions, in the same order: only what the screen shows meanwhile changes, and the menu is deaf.
 * LB + RB + B held 3 s still brings the 720p back (hd_escape_turn).
 * boot_screen_wait: before the loop; the logo stays when there is something to wait for.
 * boot_screen_turn: each turn of the loop; the bar moves with each step done, and the logo leaves when
 * all are, when no key was seen after BOOT_KEY_WAIT_MS (nothing to read, nothing to join), or at
 * BOOT_SCREEN_MOST_MS at the latest (each step gives up by itself at 20 s).
 * V1.24.1 (seen on the console with V1.24.0: the menu at 14 s, then the screen black for a moment): that
 * was never the 1080p but the chip started for the interface (its start empties the image shown). It is
 * the fifth step now, under the logo: the menu's first image is the chip's. Switched off in Réglages,
 * it is not waited for. */
#define BOOT_KEY_WAIT_MS 6000u
#define BOOT_SCREEN_MOST_MS 20000u
static void boot_screen_wait(void) {
#ifndef XO_CRASH_TEST
    if (boot_screen_on && loop.usb_running) {
        xo_menu_deaf(1);
        return;
    }
#endif
    boot_screen_end();
}

#ifndef XO_CRASH_TEST
static void boot_screen_turn(void) {
    if (!boot_screen_on) return;
    if (!boot_motion.helper && !boot_motion.paused) boot_motion_go();   /* V1.55.0: the helpers came late. */
    /* V1.56.0 (the user's "Oui, derrière le menu"): the Wi-Fi is joined once the menu is there: not waited for. */
    u32 done = loop.fast_auto_done + face.settings_done + hd_try.boot_done + 1u
               + (chip_ui.tried || (face.settings_done && !chip_ui.wanted) ? 1u : 0u);
    /* V1.25.1 (the menu came at 16 s on the console): when each step was first seen done, for the journal:
     * what is worth shortening is decided on these numbers, not guessed. */
    static u32 seen_at[7];
    const u32 now_done[7] = {loop.fast_auto_done, face.settings_done, loop.wifi_auto_done, hd_try.boot_done, chip_ui.tried,
                             vm_boot_done, smcserve_boot_done};
    for (u32 i = 0; i < 7u; ++i)
        if (now_done[i] && !seen_at[i]) seen_at[i] = loop.uptime_ms ? loop.uptime_ms : 1u;
    /* V1.26.1: the longest turn of the loop under the logo and when it ended: a step that holds the console
     * shows there, whatever it is. */
    static u32 turn_before, turn_noted, turn_longest, turn_longest_end;
    if (turn_noted && loop.uptime_ms - turn_before > turn_longest) {
        turn_longest = loop.uptime_ms - turn_before;
        turn_longest_end = loop.uptime_ms;
    }
    turn_before = loop.uptime_ms;
    turn_noted = 1;
    if (done < 5u && loop.uptime_ms < BOOT_SCREEN_MOST_MS
        && (xo_usb_storage_blocks() || loop.uptime_ms < BOOT_KEY_WAIT_MS)) {
        if (5u + done != boot_steps_done) boot_screen_show(5u + done);
        return;
    }
    char line[XO_NETLOG_WIDTH];
    u32 n = put(line, 0, "DEMARRAGE : CLE ");
    n = put_dec(line, n, seen_at[0]);
    n = put(line, n, " REGLAGES ");
    n = put_dec(line, n, seen_at[1]);
    n = put(line, n, " WIFI ");
    n = put_dec(line, n, seen_at[2]);
    n = put(line, n, " 1080P ");
    n = put_dec(line, n, seen_at[3]);
    n = put(line, n, " PUCE ");
    n = put_dec(line, n, seen_at[4]);
    put(line, n, " MS");
    xo_netlog_line(line);
    n = put(line, 0, "DEMARRAGE : TRADUCTION ");
    n = put_dec(line, n, seen_at[5]);
    n = put(line, n, " ALIMENTATION ");
    n = put_dec(line, n, seen_at[6]);
    n = put(line, n, ", TOUR LE PLUS LONG ");
    n = put_dec(line, n, turn_longest);
    n = put(line, n, " MS FINI A ");
    put_dec(line, n, turn_longest_end);
    xo_netlog_line(line);
    n = put(line, 0, "DEMARRAGE : LE MENU PREND L'ECRAN A ");
    n = put_dec(line, n, loop.uptime_ms);
    n = put(line, n, " MS, ETAPES FAITES ");
    n = put_dec(line, n, done);
    put(line, n, " SUR 5");
    xo_netlog_line(line);
    boot_screen_end();
}
#endif

__attribute__((noreturn)) void kernel_main(u32 dtb, u32 entry, u32 pir) {
    u32 msr;
    __asm__ volatile("mfmsr %0" : "=r"(msr));
    stack_boot();                           /* V1.42.0: before anything goes deeper. */
    xo_netlog_reset();
    xo_console_tap(xo_netlog_char);         /* From the first line on: sent once a cable is up. */
    xenonos_mailbox.magic = 0x58454e4fu;
    xenonos_mailbox.version = 3;
    xenonos_mailbox.stage = 1;
    xenonos_mailbox.dtb_physical = dtb;
    xenonos_mailbox.elf_entry = entry;
    xenonos_mailbox.pir = pir;
    xenonos_mailbox.msr_low = msr;
    xenonos_mailbox.selftest_error = xo_selftest();
    xenonos_mailbox.stage = xenonos_mailbox.selftest_error ? 0xff : 2;
    /* M119: what the loader left, read before anything is prepared (M113);
     * then XeLL's order: the controller (M117), the screen (M111); since
     * M122 the HDMI sound (M116) once the logo shows. Logged by boot_log,
     * once the journal has begun. */
    boot_mark_take();                           /* V1.81.0: the loader's filament, whole on the screen. */
    xo_leftover_read(&leftover_seen);
    survey_ok = xo_survey_take((const volatile struct xo_survey *)XO_SURVEY_BASE, &survey_seen);   /* V1.11.0 */
    ((volatile struct xo_survey *)XO_SURVEY_BASE)->magic = 0;  /* Taken: a later start does not find it again. */
    smc_preinit();                          /* M117: as XeLL, before the controller's service. */
    xenonos_mailbox.video_error = 0xffu;
    /* M123: a screen already as libxenon leaves it (XeLL's, or since M123
     * the loader's) is kept, not prepared a second time. */
    boot_video_ready = !xo_video_validate(&xenonos_video_snapshot, &video);
    if (!boot_video_ready) {
        boot_video_code = video_prepare();
        if (boot_video_code == XO_XENOS_OK || boot_video_code == XO_XENOS_TROUBLE || boot_video_code == XO_XENOS_FAILED) {
            struct xo_video_snapshot again;
            video_read_again(&again);
            if (!xo_video_validate(&again, &video)) {
                boot_video_source = 2;
                xenonos_mailbox.video_error = 0;
            }
        }
    }
    if (boot_video_source != 2u) {          /* Else the screen as the entry found it, as before M119. */
        xenonos_mailbox.video_error = xo_video_validate(&xenonos_video_snapshot, &video);
        if (!xenonos_mailbox.video_error) boot_video_source = 1;
    }
    if (!xenonos_mailbox.video_error) {
        xenonos_mailbox.video_base = video.base;
        xenonos_mailbox.video_width = video.width;
        xenonos_mailbox.video_height = video.height;
        xenonos_mailbox.video_error = xo_console_init(&video, (volatile u32 *)video.base,
                                                     video.bytes, XO_BACKGROUND_NORMAL);
    }
    display = !xenonos_mailbox.video_error;
    boot_screen_start();                    /* M122: the logo, until the launcher. */
    if (display) {
        xo_screen_boot(xenonos_mailbox.selftest_error, &video, msr, pir);
        publish();
        xenonos_mailbox.stage = 3;
    } else {
        xenonos_mailbox.stage = 0xfe;
    }

    vectors_install();
    xenonos_mailbox.stage = display ? 4 : 0xfe;
    xo_console_puts("VECTEURS D'EXCEPTION INSTALLES\n");
    xo_smp_start();                         /* Threads 1 to 5 may now enter C. */
    boot_screen_show(1);
#ifdef XO_CRASH_TEST
    xo_console_color(XO_AMBER);
    xo_console_puts("VERSION D'ESSAI : FAUTE VOLONTAIRE A 10 SECONDES\n");
    xo_console_color(XO_WHITE);
#endif
    publish();
    boot_hdmi_code = hdmi_prepare();        /* M116, M119: after the screen, as XeLL. */
    boot_screen_show(2);

    /* Each step is published before the next one starts: if the kernel
     * stops, the last visible line tells where. */
#ifndef XO_CRASH_TEST
    /* The register dump of M4 (xo_usb_probe) was confirmed on hardware and
     * is no longer printed: the screen is kept for devices and the pad. */
    xo_console_puts("USB : DEMARRAGE DES CONTROLEURS\n");
    publish();
    loop.usb_running = xo_usb_start();
    xo_sound_start();
    xo_enet_start();
    xo_net_configure(xo_enet_mac());
    xo_console_puts("RESEAU : ADRESSE 169.254.36.60, JOURNAL SUR LE PORT 3600\n");
    xenonos_mailbox.stage = 5;
    publish();
#endif
    boot_screen_show(3);
    ata_prepare();                          /* M119: the disk's service has not started yet. */
    boot_screen_show(4);
#ifndef XO_CRASH_TEST
    /* The menu replaces the start-up log; later USB messages appear below it. */
    struct xo_menu_info info = {xenonos_mailbox.selftest_error, msr, pir, video};
    xo_menu_start(&info);
    xo_console_color(XO_GREY);
    xo_console_puts(loop.usb_running ? "ALLUME LA MANETTE (BOUTON GUIDE)\n" : "USB INDISPONIBLE : PAS DE MANETTE\n");
    xo_console_color(XO_WHITE);
    publish();
#endif

    reserve_boot();
    zones_boot();
    copies_start();                         /* Faults already end on the report screen. */
    boot_screen_show(5);
    leftover_log();                         /* M113: what the loader left, read only. */
    boot_log();                             /* M119: what was prepared at power-on. */
    xo_ticker_init(&loop.ticker, timebase_low());
    loop.last_poll = loop.last_pad = loop.last_time = timebase_low();
    loop.refresh = 1;
    xo_dvd_on_idle(disc_idle);                  /* M100: the kernel lives while the drive makes it wait. */
    xo_usb_storage_on_turn(usb_storage_turn);   /* V1.6.0: the Wi-Fi drained between two commands of the key. */
    xo_wifi_on_frame(inet_wifi_frame);          /* M103: the way out's answers by the Wi-Fi. */
    boot_screen_wait();                         /* M122: the launcher, or the text; V1.23.9: once all is ready. */
    __asm__ volatile("sync" ::: "memory");
    xo_watch_reset(XO_TIMEBASE_HZ / 1000u);     /* V1.45.0: from here on thread 1 watches this loop. */
    xo_smp_guard_set(watch_guard);
    u32 guide_before = 1;
    for (;;) {
        step();
        serve_behind();                         /* The one that waits, for what touches no screen, pad or sound. */
        idle_previous = pad_buttons();          /* M100: a B already held stops no read. */
        if (!loop.app_running && xo_menu_screen() == XO_MENU_FILES && xo_files_watch(loop.uptime_ms)) publish();
        if (inet_redraw) {                      /* M103: a lookup over, shown where it was asked. */
            inet_redraw = 0;
            if (!loop.app_running && xo_menu_screen() == XO_MENU_NETWORK) {
                net_page();
                publish();
            }
        }
        u32 action = loop.action;
        loop.action = XO_ACTION_NONE;
        /* Guide button in the menu while a program waits: back to it, or
         * stop it (docs/LANCEUR.md). Never over what is being typed. */
        u32 guide = (pad_buttons() & XO_PAD_GUIDE) != 0;
        if (guide && !guide_before && !action && !xo_menu_private() && waiting_program() < XO_PROGRAMS) {
            kept_panel();
            publish();
        }
        guide_before = guide;
        if (!irq_tried && loop.uptime_ms >= 3000u) {
            irq_tried = 1;                      /* The timer interrupt, once the menu is up and the journal sent. */
            irq_boot();
        }
        if (!action) top_watch();               /* M126: one MiB of the top, looked at. */
        if (!action) {                          /* Nothing asked this turn. */
            u32 resting_from = timebase_low();  /* M125: thread 0's rest, for the load. */
            if (sleep_level == 2u && irq_active && !xo_irq_stopped(0)) main_pause();
            else if (devices.joined && xo_smp_rest_on()) devices_rest();       /* V1.9.0: until something comes. */
            else xo_smp_rest_main();
            ui.rest_ticks += timebase_low() - resting_from;
        }
        /* The key at high speed first: the Wi-Fi reconnection reads the key. */
        if (!loop.fast_auto_done && !action && xo_menu_screen() == XO_MENU_MAIN && loop.uptime_ms >= 1000u   /* V1.58.0: 2 s before. */
            && loop.uptime_ms - loop.fast_auto_tried >= 250u) {
            loop.fast_auto_tried = loop.uptime_ms;
            if (!loop.usb_running || fast_boot() || loop.uptime_ms >= 20000u) loop.fast_auto_done = 1;
            publish();
        }
        /* Translation on for thread 0 (row 4, M70): once, when the timer, the
         * fast key and the Wi-Fi have had their turn, from the main menu.
         * V1.26.1: the floors of 8, 10 and 12 s were for a menu already shown; under
         * the logo (boot_screen_on) the translation, the controller's service and the
         * chip follow at once, in the same order (the menu came at 16.6 s with V1.26.0). */
        if (!vm_boot_done && irq_tried && loop.fast_auto_done && (loop.wifi_auto_done || boot_screen_on) && !action
            && xo_menu_screen() == XO_MENU_MAIN && (loop.uptime_ms >= 8000u || boot_screen_on)) {
            vm_boot();
            publish();
        }
        /* The system controller served by interrupt (row 1, M79): once, after
         * the translation's turn, from the main menu. */
        if (!smcserve_boot_done && vm_boot_done && !action && xo_menu_screen() == XO_MENU_MAIN
            && (loop.uptime_ms >= 10000u || boot_screen_on)) {
            smcserve_boot();
            publish();
        }
#ifndef XO_CRASH_TEST
        hd_turn();                              /* V1.12.0: the 1080p's time to answer. */
        if (!action) hdmi_late_turn();          /* V1.62.0: a screen switched on after the console. */
#endif
        /* V1.9.0: the devices joined to the service, from the main loop. */
        if (devices.pending && !action && !loop.working && !programs_open()) {
            devices_join();
            xo_menu_set_devices(devices.wanted, devices.joined);
        }
#ifndef XO_CRASH_TEST
        /* V1.14.0: the 1080p kept in Réglages › Résolution, once, after the
         * settings were read and before the chip's interface starts. */
        if (!hd_try.boot_done && face.settings_done && !action && xo_menu_screen() == XO_MENU_MAIN && !programs_open()
            && !g3d.on && !loop.working && loop.uptime_ms >= 4000u) {
            hd_boot();
            publish();
        }
        /* V1.8.0: the chip for the interface, once the rest has had its turn
         * and the settings were read; again after another user of the chip. */
        if (!chip_ui.tried && smcserve_boot_done && face.settings_done && !action && xo_menu_screen() == XO_MENU_MAIN
            && !programs_open() && !g3d.on && (loop.uptime_ms >= 12000u || boot_screen_on)) {
            boot_motion_hold();                 /* V1.55.0: the image is the chip's for a moment. */
            chip_ui_boot();
            boot_screen_again();                /* V1.24.1: the chip's start emptied the image: the logo again. */
            boot_motion_go();
            publish();
        }
        if (chip_ui.on && chip_ui.lost && !action && !g3d.on && !ui.app && xo_menu_screen() == XO_MENU_MAIN
            && !programs_open()) {
            chip_ui_again();
            publish();
        }
#endif
        if (!face.settings_done && loop.uptime_ms >= 3000u && loop.uptime_ms - face.settings_tried >= 1000u) {
            u32 problem = 0;                            /* M124: REGLAGES.SAV, once. */
            face.settings_tried = loop.uptime_ms;
            if (xo_disk_volume(&problem)) {
                face.settings_done = 1;
                settings_load();
                interface_start();                  /* V1.85.0. */
                languages_start();                  /* V1.51.0. */
                themes_start();                     /* V1.52.0. */
                nas_load();                         /* V1.36.0: NAS.SAV. */
            } else if (loop.uptime_ms >= 20000u) {
                face.settings_done = 1;
            }
        }
        /* V1.56.0 (the user's "Oui, derrière le menu"): no longer under the logo but once the menu is there
         * (boot_screen_on over), the menu living meanwhile (wifi_menu_turn). */
        if (!loop.wifi_auto_done && loop.fast_auto_done && !action && xo_menu_screen() == XO_MENU_MAIN && !boot_screen_on
            && loop.uptime_ms >= 4000u && loop.uptime_ms - loop.wifi_auto_tried >= 1000u) {
            u32 problem = 0;
            loop.wifi_auto_tried = loop.uptime_ms;
            if (xo_disk_volume(&problem)) {
                loop.wifi_auto_done = 1;
                u32 joining_from = timebase_low();      /* V1.27.0: the longest turn under the logo (7.5 s). */
                wifi_joining = 1;
                wifi_turns = wifi_turn_ticks = 0;
                wifi_joined_from = joining_from;
                xo_usb_on_wait(wifi_menu_turn);
                xo_wifi_on_mark(wifi_mark);             /* V1.56.1: where the time goes. */
                xo_wifi_prefer(wifi_point_known ? wifi_point : 0, wifi_point_channel);  /* V1.59.0, V1.60.0. */
                ui_draw(1);                             /* The Wi-Fi's mark, waiting, at once. */
                wifi_reconnect();
                xo_wifi_on_mark(0);
                xo_wifi_prefer(0, 0);
                u8 point[6];
                u32 channel = 0;
                if (xo_wifi_auto_point(point, &channel)) {   /* V1.59.0: kept when it is another one. */
                    u32 same = wifi_point_known && channel == wifi_point_channel;
                    for (u32 k = 0; k < 6u; ++k) same = same && point[k] == wifi_point[k];
                    if (!same) {
                        for (u32 k = 0; k < 6u; ++k) wifi_point[k] = point[k];
                        wifi_point_known = 1;
                        wifi_point_channel = channel;
                        xo_netlog_line("WIFI : POINT D'ACCES RETENU POUR LE PROCHAIN DEMARRAGE");
                        settings_write(1);
                    }
                }
                xo_usb_on_wait(0);
                wifi_joining = 0;
                char said[XO_NETLOG_WIDTH];
                u32 n = put(said, 0, "DEMARRAGE : WIFI DERRIERE LE MENU, RETROUVE EN MS ");
                n = put_dec(said, n, (timebase_low() - joining_from) / (XO_TIMEBASE_HZ / 1000u));
                n = put(said, n, ", MENU VIVANT ");
                n = put_dec(said, n, wifi_turns);
                n = put(said, n, " FOIS, ");
                n = put_dec(said, n, wifi_turn_ticks / (XO_TIMEBASE_HZ / 1000u));
                put(said, n, " MS");
                xo_netlog_line(said);
                publish();
            } else if (loop.uptime_ms >= 20000u) {
                loop.wifi_auto_done = 1;                 /* No key: nothing to reconnect with. */
            }
        }
#ifndef XO_CRASH_TEST
        boot_screen_turn();                     /* V1.23.9: the logo until the key, the 1080p and the Wi-Fi are done. */
#endif
        game_picture_turn();                    /* V1.27.0: the chosen game's picture. */
        net_time_turn();                        /* V1.29.0: Internet at power-on, and the time. */
        /* M107: the Wi-Fi lost by itself is joined again: never in a program,
         * a long operation or the Wi-Fi's own pages; on the menu or the
         * network's page, when its time has come. */
        if (xo_wifi_losses() != loop.wifi_losses_seen) {
            loop.wifi_losses_seen = xo_wifi_losses();
            wifi_retry_plan(0);
        }
        if (loop.wifi_retrying && xo_wifi_online()) loop.wifi_retrying = 0;     /* Joined meanwhile, by hand. */
        if (loop.wifi_retrying && !action && !loop.app_running && !programs_open() && !loop.working
            && (xo_menu_screen() == XO_MENU_MAIN || xo_menu_screen() == XO_MENU_NETWORK)
            && loop.uptime_ms - loop.wifi_retry_from >= loop.wifi_retry_wait) {
            wifi_retry_now();
        }
        /* The controller's page follows what happens: a message, or the clock. */
        if (!action && xo_menu_screen() == XO_MENU_POWER
            && (power_changed || loop.uptime_ms - loop.power_drawn >= 1000u)) {
            power_page(0);
            publish();
        }
        if (action == XO_ACTION_POWER_OFF) {
            power_off_wait();                   /* V1.47.0: the hard disk's 30 seconds first. */
#ifndef XO_CRASH_TEST
            ui_goodbye();                       /* M125: the screen goes dark first. */
#endif
            xo_console_color(XO_AMBER);
            xo_console_puts(xo_smc_power_off() ? "ECHEC : LE CONTROLEUR D'ALIMENTATION NE REPOND PAS\n"
                                               : "EXTINCTION DEMANDEE\n");
            xo_console_color(XO_WHITE);
            publish();
        } else if (action == XO_ACTION_RUN) {
            u32 problem = 0;
            run_program(xo_disk_current(&problem), xo_files_selected(), xo_disk_source(), xo_files_directory(), 0);
            launch_end();                               /* V1.77.0. */
            publish();
        } else if (action == XO_ACTION_MEDIA) {
            open_media();
            publish();
        } else if (action == XO_ACTION_VIDEO) {
            open_video();
            publish();
        } else if (action == XO_ACTION_PICTURE) {
            view_picture();
            publish();
        } else if (action == XO_ACTION_TRACK) {
            open_track();                       /* V1.79.0: by PULSAR.XOA (without it: play_track, as before). */
            publish();
        } else if (action == XO_ACTION_DISC_GAME) {
            disc_game_play();                   /* V1.82.0. */
            publish();
        } else if (action == XO_ACTION_SOUND_FILE) {
            play_file();
            publish();
        } else if (action == XO_ACTION_LEDS) {
            leds_set(xo_menu_led_choice());     /* M129: the row A was pressed on. */
            publish();
        } else if (action == XO_ACTION_BACKUP) {
            backup_run();                       /* M130: after its warning, A. */
            publish();
        } else if (action == XO_ACTION_NET_PAGE) {
            net_page();                         /* M101. */
            publish();
        } else if (action == XO_ACTION_PROGRAMS) {
            programs_scan();                    /* M124. */
            publish();
        } else if (action == XO_ACTION_PROGRAM) {
            xo_files_open_program(xo_menu_program());
            publish();
        } else if (action == XO_ACTION_GAMES) {
            /* V1.51.1 (the user's "quand on survole les onglets ils sont tous fluides sans l'onglet Jeux"): the
             * key's games read again only when it is another key or was written since (each pass read all its
             * folders, 881 sectors for 2 800 games on the PC, on the thread that draws). */
            static u32 games_key, games_writes;
            u32 key = xo_usb_storage_generation(), writes = xo_disk_key_writes();
            if (!key || key != games_key || writes != games_writes) {
                games_scan();                   /* V1.26.0. */
                games_key = key;
                games_writes = writes;
            }
            publish();
        } else if (action == XO_ACTION_GAME) {
            xo_files_open_game(xo_menu_game_folder(), xo_menu_game());
            publish();
        } else if (action == XO_ACTION_CONSOLE) {
            games_open(xo_menu_console());      /* V1.26.0. */
            publish();
        } else if (action == XO_ACTION_MEDIA_PLACES) {
            /* V1.28.0: on the hard disk, on the key, or both (a choice). */
            u32 kind = xo_menu_media_kind(), places = xo_files_media_places(kind);
            if (places == (XO_MEDIA_HARD | XO_MEDIA_KEY)) {
                xo_menu_media_choice(places);
            } else {
                xo_menu_files();
                xo_files_open_media(kind, places == XO_MEDIA_KEY ? XO_MEDIA_KEY : XO_MEDIA_HARD);
            }
            publish();
        } else if (action == XO_ACTION_MEDIA_OPEN) {
            xo_files_open_media(xo_menu_media_kind(), xo_menu_media_place());
            publish();
        } else if (action == XO_ACTION_GAME_CARD) {
            game_card();
            publish();
        } else if (action == XO_ACTION_GAME_PLAY) {
            game_play();
            publish();
        } else if (action == XO_ACTION_FAVORITES) {
            favorites_open();                   /* V1.32.0. */
            publish();
        } else if (action == XO_ACTION_RESUME) {
            /* V1.54.0: "Reprendre": the last game's card, its saved state offered there as from any list. */
            /* V1.76.0: the arc's row has a card for each thing kept: the one chosen. */
            u32 chosen = xo_menu_recent_chosen();
            if (chosen < recent_count && recents[chosen].kind == XO_RECENT_GAME) {
                struct xo_favorite game;
                put(game.place, 0, recents[chosen].place);
                put(game.file, 0, recents[chosen].file);
                put(game.label, 0, recents[chosen].label);
                shelf_from(&game, 1, "Reprendre");
                if (shelf.count) game_card();
            } else if (chosen < recent_count) {
                /* V1.77.0: a film, a sound: the browser in its folder, on it, then its player as from there (the
                 * film player offers to go on where the film was left). Not there any more: its folder is shown. */
                const struct xo_recent *r = &recents[chosen];
                if (r->source == XO_DISK_NAS) {
                    nas_start();
                    xo_nas_focus(&nas, XO_NAS_ALL);
                }
                if (xo_files_open_file(r->source, r->place, r->file)) {
                    if (r->kind == XO_RECENT_FILM) open_video();
                    else open_media();
                }
            }
            publish();
        } else if (action == XO_ACTION_GAME_FAVORITE) {
            favorite_toggle();
            publish();
        } else if (action == XO_ACTION_NAS_TEXT) {
            nas_answer();                       /* V1.36.0: the network drive. */
            publish();
#ifndef XO_CRASH_TEST
        } else if (action == XO_ACTION_WEATHER_PLACE) {
            weather_asked();                    /* V1.78.0: the weather's place, typed. */
            publish();
        } else if (action == XO_ACTION_FORGET_RECENTS) {
            recents_forget();                   /* V1.78.0. */
            publish();
        } else if (action == XO_ACTION_UPDATE) {
            update_open();                      /* V1.87.0. */
            publish();
        } else if (action == XO_ACTION_RADIO) {
            radio_open();                       /* V1.88.0. */
            publish();
#endif
        } else if (action == XO_ACTION_NAS_FORGET) {
            nas_forget();
            publish();
        } else if (action == XO_ACTION_NAS_OPEN) {
            nas_open();
            publish();
        } else if (action == XO_ACTION_NAS_SLOT) {
            nas_menu();                         /* V1.38.0: the server shown, its values. */
            publish();
        } else if (action == XO_ACTION_SETTINGS) {
            /* V1.29.0: Internet at power-on is the user's, from his pad: a press sent by the PC changes nothing. */
            if (loop.remote_until && xo_menu_net_boot() != net_boot_kept) {
                xo_menu_set_net_boot(net_boot_kept);
                xo_netlog_line("INTERNET AU DEMARRAGE : REFUSE (APPUI VENU DU PC)");
            } else {
                if (xo_menu_language() != langs.loaded) language_load(xo_menu_language());     /* V1.51.0. */
                if (xo_menu_theme() != looks.loaded) theme_load(xo_menu_theme());               /* V1.52.0. */
                settings_save();
            }
            publish();
        } else if (action == XO_ACTION_SYSTEM_PAGE) {
            system_page();
            publish();
        } else if (action == XO_ACTION_NET_SWITCH) {
            inet_note = 0;
            if (inet.open) {                    /* M103: closed at once. */
                xo_inet_close(&inet);
                xo_socks_switch(&socks, 0);     /* V1.21.0: the programs' connections too. */
                inet_route = 0;
                xo_netlog_line("INTERNET : FERME");
                net_page();
            } else {
                xo_menu_ask_internet();         /* Opened only after A, on the pad. */
            }
            publish();
        } else if (action == XO_ACTION_NET_OPEN) {
            if (loop.remote_until) {            /* A press sent by the PC never opens it. */
                inet_note = "\nOUVERTURE REFUSEE : L'APPUI VENAIT DU PC, PAS DE LA MANETTE.\n";
                xo_netlog_line("INTERNET : OUVERTURE REFUSEE (APPUI VENU DU PC)");
            } else {
                xo_inet_open(&inet);
                inet_route = 0;
                inet_note = 0;
                xo_netlog_line("INTERNET : OUVERT A LA MANETTE");
            }
            net_page();
            publish();
        } else if (action == XO_ACTION_NET_LOOKUP) {
            inet_note = 0;
            inet_said = inet_told_now(inet_fetch_start());
            net_page();
            publish();
        } else if (action == XO_ACTION_NET_REMOTE) {
            inet_note = 0;
            if (loop.remote_open) {             /* M108: closed at once, a press under way let go. */
                loop.remote_open = 0;
                loop.remote_until = loop.remote_buttons = 0;
                loop.remote_changed = 1;
                xo_netlog_line("COMMANDES DU PC : FERMEES");
            } else if (loop.remote_until) {     /* A press sent by the PC never opens them. */
                inet_note = "\nCOMMANDES DU PC : OUVERTURE REFUSEE (APPUI VENU DU PC).\n";
                xo_netlog_line("COMMANDES DU PC : OUVERTURE REFUSEE (APPUI VENU DU PC)");
            } else {
                loop.remote_open = 1;
                xo_netlog_line("COMMANDES DU PC : OUVERTES A LA MANETTE");
            }
            net_page();
            publish();
        } else if (action == XO_ACTION_NET_RENEW) {
            xo_netlog_line("RESEAU : ADRESSES REDEMANDEES");
            wired_gave_up_said = 0;
            if (!xo_wifi_online()) {            /* M107: the Wi-Fi joined again, now. */
                loop.wifi_retrying = 1;
                loop.wifi_retry = 0;
                loop.wifi_retry_from = loop.uptime_ms;
                loop.wifi_retry_wait = 0;
            }
            if (loop.net_link) xo_dhcp_renew(&wired_dhcp);
            xo_wifi_renew();
            net_page();
            publish();
        } else if (action == XO_ACTION_DISC_MEASURE) {
            disc_measure();                     /* Read only (M98). */
            publish();
        } else if (action == XO_ACTION_HDD_DELETE) {
            hdd_delete();                       /* Confirmed on screen (M97). */
            publish();
        } else if (action == XO_ACTION_HDD_MOVE) {
            hdd_move();                         /* Confirmed on screen (M97). */
            publish();
        } else if (action == XO_ACTION_HDD_RENAME) {
            hdd_rename();                       /* Confirmed on screen (M109). */
            publish();
        } else if (action == XO_ACTION_HDD_DELETE_ALL) {
            hdd_delete_all();                   /* Counted and confirmed on screen (M110). */
            publish();
        } else if (action == XO_ACTION_HDD_COPY) {
            hdd_copy();                         /* Confirmed on screen (M92). */
            publish();
        } else if (action == XO_ACTION_HD_KEEP || action == XO_ACTION_HD_BACK) {
#ifndef XO_CRASH_TEST
            if (!hd_try.on) hd_page_after();                    /* Nothing under way: the page again. */
            else if (action == XO_ACTION_HD_KEEP) hd_keep();
            else hd_back("B");
#endif
        } else if (action == XO_ACTION_RESOLUTION) {
#ifndef XO_CRASH_TEST
            resolution_choose();                /* V1.14.0: Réglages › Résolution. */
#endif
        } else if (action == XO_ACTION_DEVICE_IRQ) {
            devices_setting();                  /* V1.9.0: Réglages › Avancé. */
        } else if (action == XO_ACTION_CHIP_DRAW) {
#ifndef XO_CRASH_TEST
            chip_ui_setting();                  /* V1.8.0: Réglages › Avancé. */
#endif
            publish();
            publish();
        } else if (action == XO_ACTION_HDD_NEW_FOLDER) {
            hdd_new_folder();                   /* Confirmed on screen (V1.8.0). */
            publish();
        } else if (action == XO_ACTION_HDD_FOLDERS) {
            hdd_folders();                      /* Confirmed on screen (M90). */
            publish();
        } else if (action == XO_ACTION_HDD_NOTE) {
            hdd_note();                         /* Confirmed on screen (M89). */
            publish();
        } else if (action == XO_ACTION_HDD_HOME) {
            hdd_home();                         /* Confirmed on screen (M88). */
            publish();
        } else if (action == XO_ACTION_WIFI_SCAN) {
            u32 was = xo_wifi_online();
            xo_wifi_scan_page();
            wifi_rejoin_later(was);             /* V1.5.4: listening leaves the link too. */
            publish();
        } else if (action == XO_ACTION_WIFI_JOIN) {
            xo_wifi_join_page(xo_menu_list_row());
            publish();
        } else if (action == XO_ACTION_WIFI_REMEMBER) {
            wifi_remember();
            publish();
        } else if (action == XO_ACTION_WIFI_FORGET) {
            wifi_forget_all();
            publish();
        } else if (action == XO_ACTION_WIFI_CONNECT) {
            /* The passphrase goes from the keyboard to the handshake and is
             * erased from both, whatever the result. */
            volatile u8 passphrase[XO_KEYBOARD_MAX];
            u32 length = xo_keyboard_text((u8 *)passphrase, sizeof(passphrase));
            xo_keyboard_close();
            xo_wifi_connect_page(xo_menu_list_row(), (const u8 *)passphrase, length);
            for (u32 i = 0; i < sizeof(passphrase); ++i) passphrase[i] = 0;
            publish();
        }
    }
}
