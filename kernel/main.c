#include "xenonos.h"
#include "video.h"
#include "console.h"
#include "screen.h"
#include "ticker.h"
#include "usb.h"
#include "menu.h"
#include "smc.h"
#include "disk.h"
#include "files.h"
#include "app.h"
#include "gfx.h"
#include "sound.h"
#include "image.h"
#include "save.h"
#include "enet.h"
#include "net.h"
#include "wifi.h"
#include "crypto.h"
#include "keyboard.h"
#include "wifistore.h"
#include "smp.h"
#include "spread.h"
#include "wide.h"
#include "dvd.h"
#include "iso.h"
#include "launcher.h"
#include "hdd.h"
#include "fatx.h"
#include "cdaudio.h"
#include "skin.h"
#include "keymap.h"
#include "picture.h"
#include "wav.h"
#include "hardware.h"
#include "irq.h"
#include "cpu.h"
#include "ehci.h"
#include "zones.h"
#include "gpu.h"
#include "xe.h"
#include "vm.h"
#include "user.h"
#include "team.h"
#include "keyboard.h"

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
    u32 wifi_auto_done, wifi_auto_tried;    /* Reconnection to a known network, once per power-on. */
    u32 remote_buttons, remote_until, remote_changed;   /* Pad presses sent by the PC. */
    u32 remote_started;                     /* One of them has just begun. */
    u32 last_smc, power_drawn, clock_logged;    /* The system management controller, listened to. */
    u32 fast_auto_done, fast_auto_tried;    /* The key at high speed by itself, once per power-on. */
    u32 sound_report;       /* Uptime at which the sound test reports; 0 = none. */
    u32 sound_before;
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
} opened[XO_PROGRAMS];
/* Thread 0: the program whose request is being carried out. */
static u32 serving;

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

/* Real mode: kernel addresses are physical RAM addresses. */
u32 xo_bus_address(const void *memory) {
    return (u32)memory;
}

void xo_dma_flush_lines(u32 address, u32 bytes);

void xo_dma_sync(const void *memory, u32 bytes) {
    u32 start = (u32)memory & ~127u;
    xo_dma_flush_lines(start, (((u32)memory + bytes + 127u) & ~127u) - start);
}

static void ui_draw(u32 now);
static void keyboard_keys(void);
static struct { u32 on, app, face, refreshed, sensors_read, sensors_at, degrees; } ui;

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
    xenonos_mailbox.stage = 0xee;
    if (display && !xo_screen_crash(&xo_crash_frame, &video,
                                    (volatile u32 *)video.base, video.bytes))
        xo_flush_framebuffer(video.base, video.bytes);
    __asm__ volatile("sync" ::: "memory");
    for (;;) {}
}

/* The pad as the menu and programs see it: the real one, plus the buttons a
 * PC is holding down for us over the network (see docs/RESEAU.md). */
static struct xo_pad_state merged;
static const struct xo_pad_state *effective_pad(void) {
    const struct xo_pad_state *real = xo_usb_pad();
    if (!loop.remote_until) return real;
    merged.connected = 1;
    merged.buttons = (real ? real->buttons : 0) | loop.remote_buttons;
    merged.lt = real ? real->lt : 0;
    merged.rt = real ? real->rt : 0;
    merged.lx = real ? real->lx : 0;
    merged.ly = real ? real->ly : 0;
    merged.rx = real ? real->rx : 0;
    merged.ry = real ? real->ry : 0;
    return &merged;
}

static void sound_test(void);
static u32 threads_alive(void);
#define XO_BACK_BASE 0x00800000u
#define XO_BACK_BYTES 0x00900000u
static u32 hidden_image(void);
static void drawing_test(void);
static void disc_report(void);
static void play_track(void);
static void play_file(void);
static void hardware_page(void);
static void ram_test(void);
static void irq_test(void);
static void irq_boot(void);
/* Text built piece by piece in an array, always ended by a zero. What does
 * not fit is left out: each of these knows the size of the array, which the
 * compiler gives. Until M64 some did not, and the line that tells of a
 * program's fault ran two bytes over its end. A pointer instead of an
 * array, whose size is not known here, does not compile. */
#define ROOM(out) ((u32)sizeof(out) + 0u * (u32)sizeof(struct { \
    _Static_assert(!__builtin_types_compatible_p(__typeof__(out), __typeof__(&(out)[0])), "an array, not a pointer"); \
    int unused; }))
static u32 put_in(char *out, u32 room, u32 n, const char *text);
static u32 put_hex_in(char *out, u32 room, u32 n, u32 value, u32 digits);
static u32 put_dec_in(char *out, u32 room, u32 n, u32 value);
static void log_number_in(char *out, u32 room, const char *label, u32 value, const char *tail);
#define put(out, n, text) put_in((out), ROOM(out), (n), (text))
#define put_hex(out, n, value, digits) put_hex_in((out), ROOM(out), (n), (value), (digits))
#define put_dec(out, n, value) put_dec_in((out), ROOM(out), (n), (value))
#define log_number(out, label, value, tail) log_number_in((out), ROOM(out), (label), (value), (tail))
static void sleep_test(void);
static void fast_key(void);
static u32 fast_boot(void);
static void zones_boot(void);
static void memory_page(u32 trial);
static void smc_listen(void);
static void smcserve_turn(void);
static void clock_log(void);
static void power_page(u32 fresh);
static void gpu_page(void);
static void gpu_sync(void);
static void gpu_flip(void);
static void gpu3d_page(u32 run);
static void vm_page(u32 run);
static void copies_page(u32 run);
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
} g3d;
static u32 irq_active, irq_tried, lost_shown, power_changed;
static volatile u32 main_rescues;               /* Written by thread 1 only: times it set thread 0 running again. */
static u32 pad_buttons(void);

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
        xo_netlog_line("XENONOS M97");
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

/* Network turn: cable state once per second, then a few frames each way. */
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
        }
        xo_wifi_watch();
        if ((link || xo_wifi_online()) && ++loop.net_beats % 5u == 0u) {     /* Proof of life every 5 s. */
            char line[XO_NETLOG_WIDTH];
            log_number(line, "VIVANT ", loop.uptime_ms / 1000u, xo_wifi_online() ? " S WIFI" : " S");
            xo_netlog_line(line);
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
    for (u32 i = 0; wired && i < 4u; ++i) {
        u32 length = xo_enet_receive(incoming, sizeof(incoming));
        if (!length) break;
        u32 reply = xo_net_input(incoming, length, outgoing, sizeof(outgoing), &command);
        if (reply) xo_enet_send(outgoing, reply);
        if (command.length) remote_command(&command);
    }
    /* The Wi-Fi link, when it is up: one frame at most, without waiting. */
    xo_wifi_service(&command);
    if (command.length) remote_command(&command);
    if (!wired && !xo_wifi_online()) return;             /* Lines wait for a way out. */
    /* One log line every 25 ms at most. Sent as fast as possible, answers of
     * more than a few lines lost their tail on the way to the PC (seen with
     * M15 through a home router and the PC's Wi-Fi). */
    if (loop.uptime_ms - loop.net_line_at >= 25u) {
        /* Each line twice: straight to the machine that commands, when
         * there is one, and as a broadcast for anyone listening. */
        u32 length = wired ? xo_netlog_direct(outgoing, sizeof(outgoing)) : 0;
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

/* One turn of the kernel: clock, status row, USB, pad, menu, network. */
static void step(void) {
    xenonos_mailbox.heartbeat++;
    xo_vm_save[0][XO_VM_RECENT] = 0;            /* A new turn: the misses counted against the limit start again. */
    clock();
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
        publish();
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
        publish();
    }
    if (now - loop.last_pad >= XO_TIMEBASE_HZ / 1000u) {
        loop.last_pad = now;
        u32 event = loop.usb_running ? xo_usb_poll_pad() : 0;
        if (loop.usb_running) keyboard_keys();
        if (loop.remote_until && loop.uptime_ms >= loop.remote_until) {
            loop.remote_until = loop.remote_buttons = 0;    /* Remote press released. */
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
            if (!loop.app_running) {
                u32 action = xo_menu_input(&before);
                if (action) loop.action = action;
            }
        }
        const struct xo_pad_state *state = effective_pad();
        if (event && state) {
            if (!loop.app_running) {
                u32 action = xo_menu_input(state);
                if (action) loop.action = action;
                if (xo_disk_disc_tried()) disc_report();
            }
            /* Sticks and triggers live on the status row. */
            xo_screen_status(loop.ticker.count, loop.ticker.fallback, state);
            publish();
        }
        if (!state && !loop.app_running) xo_menu_input(0);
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
    static u32 stirred[4];
    stirred[0] ^= timebase_low();
    stirred[1] += loop.uptime_ms * 2654435761u + xenonos_mailbox.heartbeat;
    stirred[2] ^= loop.last_pad ^ (loop.last_poll << 7);
    stirred[3] = stirred[3] * 1664525u + 1013904223u + timebase_low();
    for (u32 i = 0; i < 16u; ++i) out[i] = (u8)(stirred[i / 4u] >> (8u * (i % 4u)));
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
    *code = xo_save_read(fs, 0, "WIFI.SAV", wifi_store, sizeof(wifi_store), length);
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
        code = length ? xo_save_write(fs, 0, "WIFI.SAV", wifi_store, length, xo_disk_write) : XO_SAVE_BAD_ARGUMENT;
    }
    wifi_store_report("WIFI : RESEAU RETENU SUR LA CLE. RESEAUX RETENUS : ", code,
                      xo_wifistore_count(wifi_store, length));
    for (u32 i = 0; i < 32u; ++i) name[i] = key[i] = 0;
    wifi_store_wipe();
}

static void wifi_forget_all(void) {
    u32 length = 0, code = 0;
    struct xo_fat *fs = wifi_store_read(&length, &code);
    if (fs) code = xo_save_write(fs, 0, "WIFI.SAV", wifi_store, xo_wifistore_clear(wifi_store), xo_disk_write);
    wifi_store_report("WIFI : RESEAUX OUBLIES. RESEAUX RETENUS : ", code, 0);
    wifi_store_wipe();
}

/* Once per power-on, when the key is readable: if networks are remembered,
 * listen and join the strongest one in range. */
static void wifi_reconnect(void) {
    static struct xo_wifi_link link;
    u32 length = 0, code = 0;
    if (!wifi_store_read(&length, &code) || !xo_wifistore_count(wifi_store, length)) {
        wifi_store_wipe();
        return;                                             /* No file or nothing remembered: silence. */
    }
    xo_console_color(XO_GREY);
    xo_console_puts("WIFI : RECHERCHE D'UN RESEAU RETENU...\n");
    publish();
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

/* How long twenty full images take, first by this thread alone, then
 * shared between the free threads: filling the hidden image, then copying
 * it to the screen. The copy shows nothing new: the hidden image is first
 * loaded with what the screen already shows. */
static void drawing_line(const char *what, u32 fill) {
    volatile u32 *back = (volatile u32 *)XO_BACK_BASE, *front = (volatile u32 *)video.base;
    u32 words = video.bytes / 4u, ms[2], threads = 1;
    for (u32 pass = 0; pass < 2u; ++pass) {
        xo_spread_limit(pass ? 4u : 0u);
        u32 start = timebase_low();
        for (u32 i = 0; i < 20u; ++i) {
            if (fill) xo_spread_fill(back, words, 0);
            else xo_spread_copy(front, (const u32 *)back, words);
        }
        ms[pass] = (timebase_low() - start) / (XO_TIMEBASE_HZ / 1000u);
        if (pass) threads = xo_spread_last();
    }
    xo_console_puts(what);
    xo_console_dec(ms[0]);
    xo_console_puts(" MS, ");
    xo_console_dec(threads);
    xo_console_puts(" FILS ");
    xo_console_dec(ms[1]);
    xo_console_puts((xo_spread_wide_now() >> fill & 1u) ? " MS (64 BITS)\n" : " MS\n");
}

static void drawing_test(void) {
    u32 words = video.bytes / 4u;
    xo_console_puts("20 IMAGES ENTIERES :\n");
    publish();
    xo_spread_copy((volatile u32 *)XO_BACK_BASE, (const u32 *)video.base, words);
    drawing_line("COPIER A L'ECRAN, 1 FIL ", 0);
    drawing_line("REMPLIR, 1 FIL ", 1);
    xo_spread_limit(4);
    xo_flush_framebuffer(video.base, video.bytes);
}

/* The same calculation once on this thread alone, then, round after round,
 * once on every thread at the same time. If the threads really run side by
 * side, a round is close to the single calculation, not six times longer.
 * The temperatures are read after each round; the test stops by itself if
 * the processor gets hot, or after three rounds if they cannot be read. */
#define CORES_TEST_LIMIT 300000u
#define CORES_TEST_ROUNDS 6u
#define CORES_TEST_TOO_HOT 85u
static void cores_test(void) {
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts("ESSAI DES COEURS\n\n");
    xo_console_color(XO_WHITE);
    xo_console_puts("FILS ACTIFS : ");
    xo_console_dec(threads_alive());
    xo_console_puts(" SUR 6\n");
    xo_console_puts("TEMPERATURES (C) : PROCESSEUR, PUCE GRAPHIQUE, MEMOIRE, CARTE\n");
    xo_console_puts("AU REPOS :");
    u32 hottest = show_temperatures(), readable = hottest != 0;
    xo_console_putc('\n');
    xo_console_clear_below();
    publish();

    u32 start = timebase_low();
    u32 expected = xo_smp_work(CORES_TEST_LIMIT);
    xo_console_puts("UN CALCUL SUR UN FIL : ");
    xo_console_dec((timebase_low() - start) / (XO_TIMEBASE_HZ / 1000u));
    xo_console_puts(" MS\n");
    xo_console_dec(threads_alive());
    xo_console_puts(" CALCULS ENSEMBLE, SIX FOIS :\n");
    publish();

    u32 stopped = 0;
    for (u32 round = 1; round <= CORES_TEST_ROUNDS && !stopped; ++round) {
        u32 posted = 0, right = 0, turns = 0;
        start = timebase_low();
        for (u32 t = 1; t < XO_SMP_THREADS; ++t)
            if (xo_smp_post(t, CORES_TEST_LIMIT)) posted |= 1u << t;
        if (xo_smp_work(CORES_TEST_LIMIT) == expected) right++;
        /* Bounded twice: ten seconds, and a turn count if the clock is stopped. */
        u32 waiting = posted;
        for (; waiting && turns < 200000000u; ++turns) {
            for (u32 t = 1; t < XO_SMP_THREADS; ++t) {
                u32 result = 0;
                if ((waiting & (1u << t)) && xo_smp_done(t, &result)) {
                    waiting &= ~(1u << t);
                    if (result == expected) right++;
                }
            }
            if (timebase_low() - start >= 10u * XO_TIMEBASE_HZ) break;
        }
        u32 together = (timebase_low() - start) / (XO_TIMEBASE_HZ / 1000u);
        xo_console_puts("TOUR ");
        xo_console_dec(round);
        xo_console_puts(" : ");
        xo_console_dec(together);
        xo_console_puts(" MS, ");
        xo_console_dec(right);
        xo_console_puts(" JUSTES");
        u32 processor = show_temperatures();
        xo_console_putc('\n');
        if (processor > hottest) hottest = processor;
        if (waiting) {
            xo_console_color(XO_AMBER);
            xo_console_puts("ARRET : UN FIL N'A PAS REPONDU EN DIX SECONDES\n");
            stopped = 1;
        } else if (processor >= CORES_TEST_TOO_HOT) {
            xo_console_color(XO_AMBER);
            xo_console_puts("ARRET : PROCESSEUR A 85 C OU PLUS\n");
            stopped = 1;
        } else if (!readable && round >= 3u) {
            xo_console_color(XO_AMBER);
            xo_console_puts("ARRET APRES TROIS TOURS : TEMPERATURES NON LUES\n");
            stopped = 1;
        }
        publish();
    }
    xo_console_color(XO_WHITE);
    if (!stopped && display && hidden_image()) {
        drawing_test();
        ui.face = 0;                            /* The image was used: the page is drawn again. */
    }
    if (!stopped) xo_console_puts("ESSAI TERMINE\n");
    xo_console_color(XO_GREY);
    xo_console_puts("\nB : RETOUR AU MENU\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
}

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
    log_number(line, "LECTEUR : LECTURES REDEMANDEES ", r->retries, "");
    xo_netlog_line(line);
    log_number(line, "LECTEUR : SECTEURS LUS ", r->reads, "");
    xo_netlog_line(line);
    if (!xo_disk_disc_problem() && xo_disk_audio()) {
        log_number(line, "DISQUE : CD AUDIO, PISTES ", xo_disk_toc()->tracks, "");
    } else if (!xo_disk_disc_problem()) {
        log_number(line, "DISQUE : ISO 9660, SECTEURS ", xo_iso_sectors(), xo_iso_wide() ? ", NOMS LONGS" : ", NOMS COURTS");
    } else {
        log_number(line, "DISQUE : NON LU, CODE ", xo_disk_disc_problem(), "");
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
    }
    return state && state->connected;
}

static void api_sleep_ms(u32 milliseconds) {
    if (milliseconds > 60000u) milliseconds = 60000u;       /* Below the 86 s wrap. */
    u32 start = timebase_low(), ticks = milliseconds * (XO_TIMEBASE_HZ / 1000u);
    /* Bounded like xo_delay_ms: a stopped time base cannot hang the program. */
    for (u32 turns = 0; turns < milliseconds * 4000u + 100u; ++turns) {
        step();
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
    struct xo_fat *fs = files_here(serving) ? xo_disk_current(&problem) : 0;
    if (!fs || !out || xo_user_is_save(name) || xo_app_find(fs, opened[serving].directory, name, &file)) return 0;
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

static void api_gfx_present(void) {
    u32 offset = 0, bytes = 0;
    if (!xo_gfx_dirty(&offset, &bytes)) return;
    if (present_sync && hidden_image()) {
        present_waits++;
        if (xo_gpu_wait_blank(timebase_low, XO_TIMEBASE_HZ / 25u)) {
            present_misses = 0;
        } else if (++present_misses >= 3u) {
            present_sync = 0;
            present_failed = 1;
            xo_netlog_line("PUCE GRAPHIQUE : RETOUR D'IMAGE INTROUVABLE, ATTENTE ARRETEE");
        }
    }
    if (hidden_image())
        xo_spread_copy((volatile u32 *)(video.base + offset), (const u32 *)(XO_BACK_BASE + offset), bytes / 4u);
    xo_flush_framebuffer(video.base + offset, bytes);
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
 * draws in the hidden image instead: the launcher while the main menu is
 * up, and for every other page the same text in the launcher's look
 * (kernel/skin.c). The text underneath is still kept up to date: it is
 * what the PC reads. While a program has asked for the image (ui.app),
 * nothing is drawn here. */
enum { FACE_NONE, FACE_LAUNCHER, FACE_PAGE };

static u32 put_in(char *out, u32 room, u32 n, const char *text) {
    if (n >= room) n = room - 1u;
    while (*text && n < room - 1u) out[n++] = *text++;
    out[n] = 0;
    return n;
}

static u32 put_dec_in(char *out, u32 room, u32 n, u32 value) {
    char digits[11];
    u32 at = 10;
    digits[at] = 0;
    do { digits[--at] = (char)('0' + value % 10u); value /= 10u; } while (value);
    return put_in(out, room, n, digits + at);
}

static void ui_draw(u32 now) {
#ifdef XO_CRASH_TEST
    (void)now;                                  /* That build has no menu: its text stays. */
#else
    if (!display || !hidden_image()) return;
    if (!ui.on) {
        if (xo_gfx_begin(&video, drawing_target(), video.bytes)) return;
        xo_console_hold(1);
        ui.on = 1;
        ui.face = FACE_NONE;
        now = 1;
    }
    if (ui.app) return;
    if (!now && loop.uptime_ms - ui.refreshed < 100u) return;   /* Ten looks a second are plenty. */
    ui.refreshed = loop.uptime_ms;
    if (loop.app_running || xo_menu_screen() != XO_MENU_MAIN) {
        if (ui.face != FACE_PAGE) {
            xo_skin_forget();
            ui.face = FACE_PAGE;
        }
        if (xo_skin_show(video.width, video.height)) api_gfx_present();
        return;
    }
    if (ui.face != FACE_LAUNCHER) {
        xo_launcher_forget();
        ui.face = FACE_LAUNCHER;
    }
    /* The processor's temperature, asked every five seconds. */
    if (!ui.sensors_read || loop.uptime_ms - ui.sensors_at >= 5000u) {
        u32 degrees[4];
        ui.sensors_read = 1;
        ui.sensors_at = loop.uptime_ms;
        ui.degrees = xo_smc_sensors(degrees) ? 0 : degrees[0];
    }
    char status[XO_LAUNCHER_TEXT], notice[XO_LAUNCHER_TEXT];
    u32 n = put(status, 0, "M97   ");
    n = put(status, n, xo_wifi_online() ? "Wifi connect\xe9" : "Wifi non connect\xe9");
    if (ui.degrees) {
        char digits[4];
        u32 value = ui.degrees, count = 0;
        do { digits[count++] = (char)('0' + value % 10u); value /= 10u; } while (value && count < 3u);
        n = put(status, n, "   ");
        while (count && n < XO_LAUNCHER_TEXT - 1u) status[n++] = digits[--count];
        status[n] = 0;
        put(status, n, " \xb0" "C");
    }
    /* The last message the kernel wrote below the text menu. */
    notice[0] = 0;
    for (u32 row = xo_console_rows(); row-- > XO_MENU_MESSAGE_ROW && !notice[0];) {
        u32 end = 0;
        for (u32 column = 0; column < xo_console_cols() && column < XO_LAUNCHER_TEXT - 1u; ++column) {
            notice[column] = (char)xo_console_peek(row, column);
            if (notice[column] != ' ') end = column + 1u;
        }
        notice[end] = 0;
    }
    if (xo_launcher_show(video.width, video.height, xo_menu_selection(), status, notice)) api_gfx_present();
#endif
}

/* ---- what the console is made of (docs/MATERIEL.md) ----
 * Everything here is read from the console; nothing is set. */
static u32 cpu_version(void) {
    u32 value;
    __asm__ volatile("mfspr %0, 287" : "=r"(value));       /* The processor version register. */
    return value;
}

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

/* Each thread is asked to calculate with decimal numbers and with vectors.
 * A thread only tries when its machine state allows it: trying without
 * would raise an exception. A thread busy with a program is not asked. */
static u32 calculation_job(void *argument) {
    (void)argument;
    u32 state = xo_cpu_msr(0), result = 0;
    if ((state & 0x2000u) && xo_cpu_fp_test()) result |= 1u;
    if ((state & 0x02000000u) && xo_cpu_vmx_test()) result |= 2u;
    return result;
}

static void calculation_test(u32 *decimals, u32 *vectors) {
    u32 result = calculation_job(0);
    *decimals = result & 1u;
    *vectors = (result >> 1) & 1u;
    for (u32 thread = 1; thread < 6u; ++thread) {
        result = 0;
        if (!xo_smp_run_on(thread, calculation_job, 0) || !xo_smp_wait(thread, &result, 200)) continue;
        *decimals += result & 1u;
        *vectors += (result >> 1) & 1u;
    }
}

/* The registers that say how the processor is set, for the journal: the
 * next steps (sleeping threads, other interrupts) are decided from them. */
static void registers_log(void) {
    static const struct { const char *name; u32 (*read)(u32 *); } list[] = {
        {"MSR", xo_cpu_msr}, {"LPCR", xo_cpu_lpcr}, {"TSCR", xo_cpu_tscr}, {"CTRL", xo_cpu_ctrl},
        {"HID1", xo_cpu_hid1}, {"HID6", xo_cpu_hid6}, {"HRMOR", xo_cpu_hrmor}
    };
    char line[XO_NETLOG_WIDTH];
    for (u32 i = 0; i < sizeof(list) / sizeof(list[0]); ++i) {
        u32 high = 0, low = list[i].read(&high);
        u32 n = put(line, 0, "PROCESSEUR : ");
        n = put(line, n, list[i].name);
        n = put(line, n, " ");
        n = put_hex(line, n, high, 8);
        n = put(line, n, " ");
        put_hex(line, n, low, 8);
        xo_netlog_line(line);
    }
}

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
            || xo_irq_hdd_armed(thread))) {
        /* During the trial of the signal, of the clock or of the system
         * controller only (row 1, steps 1, 3 and 4). The two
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
static u8 sleep_ready[XO_IRQ_THREADS];

static void thread_sleeper(u32 thread) {
    if (thread == 0 || thread >= XO_SMP_THREADS) return;
    if (!sleep_ready[thread]) {
        xo_mmio_write64be(IRQ_CONTROLLER + thread * 0x1000u + IRQ_PRIORITY, 0, IRQ_NONE);
        xo_cpu_wake_on_timer();
        sleep_ready[thread] = 1;
    }
    xo_cpu_hdec_set(0x7fffffffu);
    xo_cpu_pause(XO_TIMEBASE_HZ / 1000u);
}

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

/* Runs on thread 1, the other thread of thread 0's core, each time it
 * finds no work: if thread 0 has been stopped for a twentieth of a second
 * (it should be a thousandth), thread 1 sets it running again. */
static void main_guard(void) {
    if (xo_sleep_frames[0][0] != 1u) return;
    u32 since = main_slept_at;
    if ((int)(timebase_low() - since) < (int)(XO_TIMEBASE_HZ / 20u)) return;
    if (xo_sleep_frames[0][0] != 1u || main_slept_at != since) return;
    main_rescues = main_rescues + 1u;
    xo_cpu_wake_sibling();
}

static void sleep_toggle(void) {
    char line[XO_NETLOG_WIDTH];
    u32 next = (sleep_level + 1u) % 3u;
    /* Thread 0 can only sleep while its timer runs, and not while it
     * translates addresses: what a thread finds when it wakes has not been
     * tried with translation. */
    if (next == 2u && (!irq_active || xo_irq_stopped(0) || vm_running)) next = 0;
    log_number(line, "SOMMEIL : NIVEAU ", next, "");
    xo_netlog_line(line);
    for (u32 i = 0; i < 300u; ++i) {            /* The journal leaves before anything changes. */
        step();
        xo_delay_ms(1);
    }
    if (next == 0) {
        sleep_level = 0;
        xo_smp_guard_set(0);
        xo_irq_rate(XO_IRQ_HZ);
        xo_smp_sleep_set(0, thread_sleeper);
    } else if (next == 1u) {
        /* A woken thread enters at this vector: it must lead to the entry
         * that knows about sleep before any thread stops. */
        vector_install(XO_VECTOR_WAKE, xo_interrupt_stub);
        xo_smp_sleep_set(1, thread_sleeper);
        sleep_level = 1;
    } else {
        xo_cpu_wake_on_timer();
        xo_smp_guard_set(main_guard);
        xo_irq_rate(XO_IRQ_HZ_MAIN_SLEEP);
        sleep_level = 2;
    }
}

/* The page of the timer and of sleep. `settle`: time left to the threads
 * before they are looked at, in milliseconds. */
/* Row 1 of the processor's table, step 1 (docs/EXCEPTIONS.md; the user's
 * decision, 2026-12-02, write by write): thread 0 sends itself the signal
 * 0x78 a hundred times, one at a time, its threshold at 0x74 for the trial
 * only, so that the signals come in and every device stays held. No
 * device is involved. Started by a button, never at power-on. */
static struct { u32 ran, received, none, lost, fastest, slowest, stopped, odd_seen, odd, odd_after; } signal;

static u32 signal_us(u32 ticks) { return ticks * 1000u / (XO_TIMEBASE_HZ / 1000u); }

/* The trial's two lines of the journal; sent again with the processor's
 * page, a line can be lost on the way (M72). */
static void signal_log(void) {
    char line[XO_NETLOG_WIDTH];
    if (signal.ran != 1u) return;
    u32 n = put(line, 0, "SIGNAL : RECUS ");
    n = put_dec(line, n, signal.received);
    n = put(line, n, " SUR 100, PERDUS ");
    n = put_dec(line, n, signal.lost);
    n = put(line, n, ", AUCUN ");
    n = put_dec(line, n, signal.none);
    n = put(line, n, ", DE ");
    n = put_dec(line, n, signal_us(signal.fastest));
    n = put(line, n, " A ");
    n = put_dec(line, n, signal_us(signal.slowest));
    put(line, n, " MICROSECONDES");
    xo_netlog_line(line);
    if (!signal.odd_seen) return;
    n = put(line, 0, "SIGNAL : NUMERO INATTENDU ");
    n = put_hex(line, n, signal.odd, 8);
    n = put(line, n, ", APRES ");
    n = put_dec(line, n, signal.odd_after);
    put(line, n, " SIGNAUX");
    xo_netlog_line(line);
}

static void signal_trial(void) {
    char line[XO_NETLOG_WIDTH];
    signal.ran = 1;
    signal.received = signal.none = signal.lost = signal.slowest = signal.stopped = signal.odd_seen = signal.odd
        = signal.odd_after = 0;
    signal.fastest = 0xffffffffu;
    if (!irq_active || xo_irq_stopped(0) || sleep_level == 2u) {
        signal.ran = 2;
        xo_netlog_line("SIGNAL : RIEN ENVOYE (MINUTERIE ETEINTE OU ARRETEE, OU FIL 0 EN SOMMEIL)");
        return;
    }
    xo_netlog_line("SIGNAL : LE FIL 0 S'ENVOIE 100 SIGNAUX, SEUIL 74 LE TEMPS DE L'ESSAI");
    for (u32 i = 0; i < 300u; ++i) {            /* The journal leaves before the controller is touched. */
        step();
        xo_delay_ms(1);
    }
    xo_irq_signal_arm(0, 1);
    xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_SIGNALS_ONLY);
    for (u32 i = 0; i < 100u && !xo_irq_stopped(0); ++i) {
        u32 before = xo_irq_signals(0), start = timebase_low(), now = start;
        xo_mmio_write64be(IRQ_CONTROLLER + IRQ_SEND, 0, IRQ_SIGNAL_TO_THREAD_0);
        while (xo_irq_signals(0) == before && now - start < XO_TIMEBASE_HZ / 100u) now = timebase_low();
        if (xo_irq_signals(0) == before) {
            ++signal.lost;                      /* Nothing in a hundredth of a second. */
            continue;
        }
        u32 took = xo_irq_signal_at(0) - start;
        if (took < signal.fastest) signal.fastest = took;
        if (took > signal.slowest) signal.slowest = took;
    }
    /* The threshold first: nothing more comes in, then a hundredth of a
     * second for what was already on its way, and only then disarmed. */
    xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_NONE);
    for (u32 start = timebase_low(); timebase_low() - start < XO_TIMEBASE_HZ / 100u;) {}
    xo_irq_signal_arm(0, 0);
    signal.received = xo_irq_signals(0);
    signal.none = xo_irq_signal_none(0);
    signal.stopped = xo_irq_stopped(0);
    signal.odd_seen = xo_irq_signal_odd(0, &signal.odd, &signal.odd_after);
    if (!signal.received) signal.fastest = 0;
    signal_log();
    log_number(line, "SIGNAL : VECTEUR INATTENDU ", signal.stopped, "");
    if (signal.stopped) xo_netlog_line(line);
}

/* Row 1 of the processor's table, step 2 (docs/EXCEPTIONS.md; the user's
 * decision, 2026-12-02: reads only). The sixteen lines of the bridge that
 * carry the devices' interrupts to the processor, one register of 32 bits
 * each: read and shown, nothing written. What each line carries, and how
 * Linux sets one to reach thread 0, come from Linux's file (2007, not
 * checked for this model: that is what the page is for). */
#define BRIDGE_LINES 0xea000010u                /* Sixteen registers, one a line. */
static void clock_lines(void);
static void bridge_orient_lines(void);
static void hdd_lines(void);
static const char *const bridge_names[16] = {
    "HORLOGE", "LECTEUR DE DISQUE", "DISQUE DUR", "ALIMENTATION", "USB 0 LENT", "USB 0 RAPIDE", "USB 1 LENT",
    "USB 1 RAPIDE", "-", "-", "RESEAU", "DECODEUR AUDIO", "SON", "MEMOIRE FLASH", "-", "-"};

static void bridge_page(void) {
    char line[XO_NETLOG_WIDTH];
    u32 value[16], joined = 0;
    xo_netlog_line("PONT : LECTURE DES 16 LIGNES (RIEN N'EST ECRIT)");
    for (u32 i = 0; i < 16u; ++i) value[i] = xo_mmio_read32le(BRIDGE_LINES + 4u * i);
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts("PONT : LES LIGNES DES APPAREILS ET LEURS ESSAIS\n");
    for (u32 i = 0; i < 16u; ++i) {
        xo_console_color(value[i] ? XO_GREEN : XO_WHITE);
        xo_console_puts("LIGNE ");
        if (i < 10u) xo_console_putc(' ');
        xo_console_dec(i);
        xo_console_puts("  ");
        xo_console_puts(bridge_names[i]);
        u32 width = 0;
        while (bridge_names[i][width]) ++width;
        for (; width < 18u; ++width) xo_console_putc(' ');
        console_hex(value[i], 8);
        if (value[i]) {
            ++joined;
            xo_console_puts("  NUMERO ");
            console_hex((value[i] & 0x3fu) * 4u, 2);
        }
        xo_console_putc('\n');
        u32 n = put(line, 0, "PONT : LIGNE ");
        n = put_dec(line, n, i);
        n = put(line, n, " VALEUR ");
        n = put_hex(line, n, value[i], 8);
        n = put(line, n, " (");
        n = put(line, n, bridge_names[i]);
        put(line, n, ")");
        xo_netlog_line(line);
    }
    clock_lines();
    bridge_orient_lines();
    hdd_lines();
    xo_console_color(XO_GREY);
    xo_console_puts("X : RELIRE A : HORLOGE Y : LIGNE 2 LB/RB : DISQUE B : RETOUR\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
    log_number(line, "PONT : LIGNES NON NULLES ", joined, "");
    xo_netlog_line(line);
}

/* The next devices, step 1: the bridge (M80, the user's decision,
 * 2026-12-02, write by write). One line of the bridge, the hard disk's (2),
 * is oriented to thread 0 Linux's way ("connects a PCI IRQ to CPU #0":
 * 0x00800180 | its number / 4), read back at once and a tenth of a second
 * later, then given back exactly the value it held. No command goes to the
 * disk meanwhile and thread 0 holds every device back (its level at 0x7C:
 * the main loop stops the continuous service first), so nothing can come
 * in. Linux's 0 (a line disconnected) is not used: the line gets back its
 * own value. */
#define BRIDGE_HDD_LINE 2u
#define BRIDGE_HDD_NUMBER 0x20u
#define BRIDGE_TO_THREAD_0 0x00800180u
static struct { u32 ran, before, written, read, later, restored, back; } orient;

static void bridge_orient_log(void) {
    char line[XO_NETLOG_WIDTH];
    if (!orient.ran) return;
    u32 n = put(line, 0, "PONT : LIGNE 2 AVANT ");
    n = put_hex(line, n, orient.before, 8);
    n = put(line, n, ", ECRITE ");
    n = put_hex(line, n, orient.written, 8);
    n = put(line, n, ", RELUE ");
    n = put_hex(line, n, orient.read, 8);
    n = put(line, n, ", 100 MS APRES ");
    put_hex(line, n, orient.later, 8);
    xo_netlog_line(line);
    n = put(line, 0, "PONT : LIGNE 2 REMISE ");
    n = put_hex(line, n, orient.restored, 8);
    put(line, n, orient.back ? " : COMME AVANT" : " : PAS COMME AVANT");
    xo_netlog_line(line);
}

static void bridge_orient(void) {
    u32 at = BRIDGE_LINES + 4u * BRIDGE_HDD_LINE;
    orient.ran = 1;
    xo_netlog_line("PONT : LA LIGNE DU DISQUE DUR VERS LE FIL 0, PUIS REMISE (RIEN N'ENTRE)");
    for (u32 i = 0; i < 300u; ++i) {            /* The journal leaves before the bridge is touched. */
        step();
        xo_delay_ms(1);
    }
    orient.before = xo_mmio_read32le(at);
    orient.written = BRIDGE_TO_THREAD_0 | (BRIDGE_HDD_NUMBER / 4u);
    xo_mmio_write32le(at, orient.written);
    orient.read = xo_mmio_read32le(at);
    for (u32 begin = timebase_low(); timebase_low() - begin < XO_TIMEBASE_HZ / 10u;) {}
    orient.later = xo_mmio_read32le(at);
    xo_mmio_write32le(at, orient.before);      /* Given back what it held. */
    orient.restored = xo_mmio_read32le(at);
    orient.back = orient.restored == orient.before;
    bridge_orient_log();
}

/* Its line of the bridge's page. */
static void bridge_orient_lines(void) {
    xo_console_color(orient.ran && !orient.back ? XO_AMBER : XO_WHITE);
    xo_console_puts("ORIENTATION (Y) : ");
    if (!orient.ran) {
        xo_console_puts("PAS ESSAYEE\n");
    } else {
        xo_console_puts("AVANT ");
        console_hex(orient.before, 8);
        xo_console_puts(" RELUE ");
        console_hex(orient.read, 8);
        xo_console_puts(" REMISE ");
        console_hex(orient.restored, 8);
        xo_console_putc('\n');
    }
    xo_console_color(XO_WHITE);
    bridge_orient_log();
}

/* The next devices, step 2: the hard disk, looked at (M81, the user's
 * decision, 2026-12-03, write by write). Read only for the disk: its
 * control register is read where Linux puts it (+0x0A, which reads as the
 * alternate status) and where libxenon does (0xEA001320, which libxenon
 * reads too), then one identification is asked (xo_hdd_probe, the command
 * the kernel already has). Meanwhile the disk's line of the bridge is
 * oriented to thread 0 Linux's way, which clears the request that waited
 * since power-on (M80): if the bits "a request waits" are set again after
 * the identification, the disk raised its interrupt as XeLL left it;
 * libxenon leaves its control register at 2, which should stop it. Thread
 * 0 holds everything back (level 0x7C, the continuous service stopped
 * first): nothing comes in. At the end the line gets back its own value. */
#define HDD_CONTROL_LINUX 0xea00130au
#define HDD_CONTROL_LIBXENON 0xea001320u
#define BRIDGE_WAITING 0x01400000u              /* "A request waits" (M75, M80; not checked). */
static struct {
    u32 ran, outcome, linux_before, libxenon_before, linux_after, libxenon_after;
    u32 line_before, line_cleared, line_after, line_restored, back, asked;
} hddlook;

static void hdd_look_log(void) {
    char line[XO_NETLOG_WIDTH];
    if (!hddlook.ran) return;
    u32 n = put(line, 0, "DISQUE DUR : CONTROLE 130A ");
    n = put_hex(line, n, hddlook.linux_before, 2);
    n = put(line, n, " PUIS ");
    n = put_hex(line, n, hddlook.linux_after, 2);
    n = put(line, n, ", 1320 ");
    n = put_hex(line, n, hddlook.libxenon_before, 2);
    n = put(line, n, " PUIS ");
    n = put_hex(line, n, hddlook.libxenon_after, 2);
    n = put(line, n, ", IDENTIFICATION ");
    put_dec(line, n, hddlook.outcome);
    xo_netlog_line(line);
    n = put(line, 0, "DISQUE DUR : LIGNE 2 AVANT ");
    n = put_hex(line, n, hddlook.line_before, 8);
    n = put(line, n, ", VIDEE ");
    n = put_hex(line, n, hddlook.line_cleared, 8);
    n = put(line, n, ", APRES ");
    n = put_hex(line, n, hddlook.line_after, 8);
    put(line, n, hddlook.asked ? " : LE DISQUE A DEMANDE" : " : LE DISQUE N'A RIEN DEMANDE");
    xo_netlog_line(line);
    n = put(line, 0, "DISQUE DUR : LIGNE 2 REMISE ");
    n = put_hex(line, n, hddlook.line_restored, 8);
    put(line, n, hddlook.back ? " : COMME AVANT" : " : PAS COMME AVANT");
    xo_netlog_line(line);
}

static void hdd_look(void) {
    u32 at = BRIDGE_LINES + 4u * BRIDGE_HDD_LINE;
    hddlook.ran = 1;
    xo_netlog_line("DISQUE DUR : REGARDE (LIGNE 2 VERS LE FIL 0, UNE IDENTIFICATION, RIEN N'ENTRE)");
    for (u32 i = 0; i < 300u; ++i) {            /* The journal leaves before anything is touched. */
        step();
        xo_delay_ms(1);
    }
    hddlook.linux_before = xo_mmio_read8(HDD_CONTROL_LINUX);
    hddlook.libxenon_before = xo_mmio_read8(HDD_CONTROL_LIBXENON);
    hddlook.line_before = xo_mmio_read32le(at);
    xo_mmio_write32le(at, BRIDGE_TO_THREAD_0 | (BRIDGE_HDD_NUMBER / 4u));     /* Its old request cleared (M80). */
    hddlook.line_cleared = xo_mmio_read32le(at);
    hddlook.outcome = xo_hdd_probe();           /* Who are you: the command the kernel already has. */
    hddlook.line_after = xo_mmio_read32le(at);
    hddlook.linux_after = xo_mmio_read8(HDD_CONTROL_LINUX);
    hddlook.libxenon_after = xo_mmio_read8(HDD_CONTROL_LIBXENON);
    xo_mmio_write32le(at, hddlook.line_before);     /* Given back what it held. */
    hddlook.line_restored = xo_mmio_read32le(at);
    hddlook.back = hddlook.line_restored == hddlook.line_before;
    hddlook.asked = (hddlook.line_after & BRIDGE_WAITING) != 0;
    hdd_look_log();
}

/* Its line of the bridge's page. */
static void hdd_look_lines(void) {
    xo_console_color(hddlook.ran && !hddlook.back ? XO_AMBER : XO_WHITE);
    xo_console_puts("DISQUE DUR (LB) : ");
    if (!hddlook.ran) {
        xo_console_puts("PAS REGARDE\n");
    } else {
        xo_console_puts("130A ");
        console_hex(hddlook.linux_after, 2);
        xo_console_puts("  1320 ");
        console_hex(hddlook.libxenon_after, 2);
        xo_console_puts(hddlook.asked ? "  A DEMANDE : OUI" : "  A DEMANDE : NON");
        xo_console_puts(hddlook.back ? "\n" : "  PAS REMISE\n");
    }
    xo_console_color(XO_WHITE);
    hdd_look_log();
}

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
#define IRQ_HDD_IN 0x14u                        /* The disk and above come in; the system controller does not. */
#define HDD_TRIAL_COMMANDS 9u                   /* One identification, eight reads. */
#define HDD_TRIAL_DRAINS 4u                     /* Let in again at most this many times after each. */
static u8 hdd_trial_sector[XO_HDD_SECTOR_BYTES];
static struct {
    u32 ran, commands, good, count, clocks, cut, stopped, odd_seen, odd, after;
    u32 per[HDD_TRIAL_COMMANDS], line_before, line_end, line_restored, back;
} hddirq;

static void hdd_trial_log(void) {
    char line[XO_NETLOG_WIDTH];
    if (hddirq.ran != 1u) return;
    u32 n = put(line, 0, "DISQUE DUR : ");
    n = put_dec(line, n, hddirq.commands);
    n = put(line, n, " COMMANDES (");
    n = put_dec(line, n, hddirq.good);
    n = put(line, n, " REUSSIES), ");
    n = put_dec(line, n, hddirq.count);
    n = put(line, n, " INTERRUPTIONS, HORLOGE ");
    put_dec(line, n, hddirq.clocks);
    xo_netlog_line(line);
    n = put(line, 0, "DISQUE DUR : PAR COMMANDE");
    for (u32 i = 0; i < hddirq.commands && i < HDD_TRIAL_COMMANDS; ++i) {
        n = put(line, n, " ");
        n = put_dec(line, n, hddirq.per[i]);
    }
    n = put(line, n, ", APRES LA DERNIERE ");
    put_dec(line, n, hddirq.after);
    xo_netlog_line(line);
    n = put(line, 0, "DISQUE DUR : LIGNE 2 AVANT ");
    n = put_hex(line, n, hddirq.line_before, 8);
    n = put(line, n, ", A LA FIN ");
    n = put_hex(line, n, hddirq.line_end, 8);
    n = put(line, n, ", REMISE ");
    n = put_hex(line, n, hddirq.line_restored, 8);
    put(line, n, hddirq.back ? " : COMME AVANT" : " : PAS COMME AVANT");
    xo_netlog_line(line);
    if (hddirq.cut) xo_netlog_line("DISQUE DUR : ESSAI ARRETE, L'HORLOGE REVIENT");
    if (hddirq.stopped) xo_netlog_line("DISQUE DUR : INTERRUPTIONS COUPEES, COMME AVANT");
    if (!hddirq.odd_seen) return;
    n = put(line, 0, "DISQUE DUR : NUMERO INATTENDU ");
    put_hex(line, n, hddirq.odd, 8);
    xo_netlog_line(line);
}

static void hdd_trial(void) {
    u32 at = BRIDGE_LINES + 4u * BRIDGE_HDD_LINE;
    hddirq.ran = 1;
    hddirq.commands = hddirq.good = hddirq.count = hddirq.clocks = hddirq.cut = hddirq.stopped = hddirq.odd_seen
        = hddirq.odd = hddirq.after = hddirq.line_before = hddirq.line_end = hddirq.line_restored = hddirq.back = 0;
    for (u32 i = 0; i < HDD_TRIAL_COMMANDS; ++i) hddirq.per[i] = 0;
    if (!irq_active || xo_irq_stopped(0) || sleep_level == 2u) {
        hddirq.ran = 2;
        xo_netlog_line("DISQUE DUR : RIEN ESSAYE (MINUTERIE ETEINTE OU ARRETEE, OU FIL 0 EN SOMMEIL)");
        return;
    }
    xo_netlog_line("DISQUE DUR : SERVI PAR INTERRUPTION LE TEMPS DE 9 COMMANDES (NIVEAU 14, HORLOGE ARRETEE)");
    for (u32 i = 0; i < 300u; ++i) {            /* The journal leaves before anything is touched. */
        step();
        xo_delay_ms(1);
    }
    xo_mmio_write32be(SMC_CLOCK, 0);            /* The clock stopped first, as in M76. */
    for (u32 begin = timebase_low(); timebase_low() - begin < XO_TIMEBASE_HZ / 100u;) {}
    hddirq.line_before = xo_mmio_read32le(at);
    xo_mmio_write32le(at, BRIDGE_TO_THREAD_0 | (BRIDGE_HDD_NUMBER / 4u));     /* Joined to thread 0 (M80). */
    xo_irq_clock_arm(0, 1);
    xo_irq_hdd_arm(0, 1);
    u32 seen = 0;
    for (u32 i = 0; i < HDD_TRIAL_COMMANDS && !xo_irq_stopped(0); ++i) {
        xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_HDD_IN);      /* Let in for this command. */
        u32 outcome = i == 0 ? xo_hdd_probe() : xo_hdd_read(XO_FATX_DATA_SECTOR, hdd_trial_sector);
        ++hddirq.commands;
        if (outcome == XO_HDD_OK) ++hddirq.good;
        /* What came is held (ended at 0x74): let in again, a millisecond each
         * time, as long as something more comes (M77 saw each request twice). */
        for (u32 k = 0; k < HDD_TRIAL_DRAINS && !xo_irq_stopped(0); ++k) {
            u32 before = xo_irq_hdds(0);
            xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_HDD_IN);
            for (u32 begin = timebase_low(); timebase_low() - begin < XO_TIMEBASE_HZ / 1000u;) {}
            if (xo_irq_hdds(0) == before) break;
        }
        hddirq.per[i] = xo_irq_hdds(0) - seen;
        seen = xo_irq_hdds(0);
        if (xo_irq_clocks(0) > SMC_TRIAL_CLOCKS) {
            hddirq.cut = 1;
            break;
        }
    }
    /* Once more after the last, for what may come late; then held again,
     * what was on its way, and everything as before. */
    if (!hddirq.cut && !xo_irq_stopped(0)) {
        xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_HDD_IN);
        for (u32 begin = timebase_low(); timebase_low() - begin < XO_TIMEBASE_HZ / 1000u;) {}
        hddirq.after = xo_irq_hdds(0) - seen;
    }
    xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_NONE);
    for (u32 begin = timebase_low(); timebase_low() - begin < XO_TIMEBASE_HZ / 100u;) {}
    hddirq.line_end = xo_mmio_read32le(at);
    xo_mmio_write32le(at, hddirq.line_before);      /* Given back what it held. */
    hddirq.line_restored = xo_mmio_read32le(at);
    hddirq.back = hddirq.line_restored == hddirq.line_before;
    xo_mmio_write32be(SMC_CLOCK, SMC_CLOCK_XELL);
    xo_irq_hdd_arm(0, 0);
    xo_irq_clock_arm(0, 0);
    hddirq.count = xo_irq_hdds(0);
    hddirq.clocks = xo_irq_clocks(0);
    hddirq.stopped = xo_irq_stopped(0);
    hddirq.odd_seen = xo_irq_signal_odd(0, &hddirq.odd, 0);
    hdd_trial_log();
}

/* The disk's line of the bridge's page: the last of its two trials. */
static void hdd_lines(void) {
    if (!hddirq.ran) {
        hdd_look_lines();
        return;
    }
    u32 wrong = hddirq.cut || hddirq.stopped || hddirq.odd_seen || !hddirq.back;
    xo_console_color(wrong ? XO_AMBER : XO_WHITE);
    xo_console_puts("DISQUE DUR (RB) : ");
    if (hddirq.ran == 2u) {
        xo_console_puts("RIEN ESSAYE (MINUTERIE ARRETEE OU SOMMEIL)\n");
    } else {
        xo_console_dec(hddirq.count);
        xo_console_puts(" INTERRUPTIONS POUR ");
        xo_console_dec(hddirq.commands);
        xo_console_puts(" COMMANDES");
        if (hddirq.stopped) xo_console_puts(", COUPEES");
        else if (hddirq.cut) xo_console_puts(", HORLOGE");
        else if (!hddirq.back) xo_console_puts(", PAS REMISE");
        xo_console_putc('\n');
    }
    xo_console_color(XO_WHITE);
    hdd_trial_log();
}

/* Row 1 of the processor's table, step 3 (docs/EXCEPTIONS.md; the user's
 * decision, 2026-12-02, write by write): the clock (0x74), the first device
 * served by interrupt, for one second. Thread 0's level goes to 0x70: the
 * clock comes in, the system controller (0x14) and every other device stay
 * held. The interrupt only takes the clock's number and ends it at 0x74,
 * which holds the clock; this loop then acknowledges it as Linux does (0 at
 * 0xEA00106C) and lets it in again. At the end, everything is put back as
 * XeLL left it. No device is touched inside the interrupt. */
static struct { u32 ran, count, acks, span, stopped, odd_seen, odd, odd_after; } clockirq;

static void clockirq_log(void) {
    char line[XO_NETLOG_WIDTH];
    if (clockirq.ran != 1u) return;
    u32 n = put(line, 0, "HORLOGE : ");
    n = put_dec(line, n, clockirq.count);
    n = put(line, n, " INTERRUPTIONS EN UNE SECONDE, ");
    n = put_dec(line, n, clockirq.acks);
    n = put(line, n, " ACQUITTEES, ECART ");
    n = put_dec(line, n, signal_us(clockirq.span) / 1000u);
    put(line, n, " MS");
    xo_netlog_line(line);
    if (!clockirq.odd_seen) return;
    n = put(line, 0, "HORLOGE : NUMERO INATTENDU ");
    n = put_hex(line, n, clockirq.odd, 8);
    n = put(line, n, ", APRES ");
    put_dec(line, n, clockirq.odd_after);
    xo_netlog_line(line);
}

static void clock_trial(void) {
    clockirq.ran = 1;
    clockirq.count = clockirq.acks = clockirq.span = clockirq.stopped = clockirq.odd_seen = clockirq.odd = clockirq.odd_after = 0;
    if (!irq_active || xo_irq_stopped(0) || sleep_level == 2u) {
        clockirq.ran = 2;
        xo_netlog_line("HORLOGE : RIEN ESSAYE (MINUTERIE ETEINTE OU ARRETEE, OU FIL 0 EN SOMMEIL)");
        return;
    }
    xo_netlog_line("HORLOGE : LE FIL 0 LA LAISSE ENTRER UNE SECONDE (NIVEAU 70)");
    for (u32 i = 0; i < 300u; ++i) {            /* The journal leaves before the controller is touched. */
        step();
        xo_delay_ms(1);
    }
    u32 seen = 0, start = timebase_low();
    xo_irq_clock_arm(0, 1);
    xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_CLOCK_IN);
    while (timebase_low() - start < XO_TIMEBASE_HZ && !xo_irq_stopped(0)) {
        if (xo_irq_clocks(0) == seen) continue;
        seen = xo_irq_clocks(0);
        xo_mmio_write32be(SMC_CLOCK, 0);       /* Acknowledged, as Linux does. */
        ++clockirq.acks;
        xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_CLOCK_IN);     /* And let in again. */
    }
    /* Held again first, then what was on its way, and as XeLL left it. */
    xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_NONE);
    for (u32 begin = timebase_low(); timebase_low() - begin < XO_TIMEBASE_HZ / 100u;) {}
    xo_mmio_write32be(SMC_CLOCK, SMC_CLOCK_XELL);
    xo_irq_clock_arm(0, 0);
    clockirq.count = xo_irq_clocks(0);
    clockirq.span = clockirq.count > 1u ? xo_irq_clock_at(0) - xo_irq_clock_first(0) : 0;
    clockirq.stopped = xo_irq_stopped(0);
    clockirq.odd_seen = xo_irq_signal_odd(0, &clockirq.odd, &clockirq.odd_after);
    clockirq_log();
}

/* The clock's line of the bridge's page. */
static void clock_lines(void) {
    xo_console_color(clockirq.odd_seen || clockirq.stopped ? XO_AMBER : XO_WHITE);
    xo_console_puts("HORLOGE (A) : ");
    if (!clockirq.ran) {
        xo_console_puts("PAS ESSAYEE\n");
    } else if (clockirq.ran == 2u) {
        xo_console_puts("RIEN ESSAYE (MINUTERIE ARRETEE OU SOMMEIL)\n");
    } else {
        xo_console_dec(clockirq.count);
        xo_console_puts(" EN UNE SECONDE, ");
        xo_console_dec(clockirq.acks);
        xo_console_puts(" ACQUITTEES\n");
    }
    if (clockirq.odd_seen) {
        xo_console_puts("NUMERO INATTENDU : ");
        console_hex(clockirq.odd, 8);
        xo_console_puts(", APRES ");
        xo_console_dec(clockirq.odd_after);
        xo_console_putc('\n');
    }
    xo_console_color(XO_WHITE);
    clockirq_log();
}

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

static void smc_trial(void) {
    smcirq.ran = 1;
    smcirq.count = smcirq.messages = smcirq.empty = smcirq.acks = smcirq.clocks = smcirq.cut = smcirq.stopped
        = smcirq.odd_seen = smcirq.odd = smcirq.odd_after = smcirq.state_before = smcirq.state_after = 0;
    if (!irq_active || xo_irq_stopped(0) || sleep_level == 2u) {
        smcirq.ran = 2;
        xo_netlog_line("ALIMENTATION : RIEN ESSAYE (MINUTERIE ETEINTE OU ARRETEE, OU FIL 0 EN SOMMEIL)");
        return;
    }
    xo_netlog_line("ALIMENTATION : LE FIL 0 LA LAISSE ENTRER 10 S, ACQUITTEE COMME LINUX (NIVEAU 0)");
    for (u32 i = 0; i < 300u; ++i) {            /* The journal leaves before the controller is touched. */
        step();
        xo_delay_ms(1);
    }
    xo_mmio_write32be(SMC_CLOCK, 0);            /* The clock stopped first (M75). */
    for (u32 begin = timebase_low(); timebase_low() - begin < XO_TIMEBASE_HZ / 100u;) {}
    smcirq.state_before = xo_mmio_read32le(SMC_IRQ_STATE);     /* Before anything comes in. */
    u32 seen_smc = 0, seen_clock = 0, start = timebase_low();
    xo_irq_clock_arm(0, 1);
    xo_irq_smc_arm(0, 1);
    xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_ALL_IN);
    while (timebase_low() - start < SMC_TRIAL_SECONDS * XO_TIMEBASE_HZ && !xo_irq_stopped(0)) {
        u32 smcs = xo_irq_smcs(0), clocks = xo_irq_clocks(0);
        if (smcs == seen_smc && clocks == seen_clock) continue;
        if (clocks > SMC_TRIAL_CLOCKS) {        /* The clock keeps coming: the trial ends, nothing written. */
            smcirq.cut = 1;
            break;
        }
        if (smcs != seen_smc) {
            u32 state = xo_mmio_read32le(SMC_IRQ_STATE) & SMC_IRQ_MESSAGE;
            xo_mmio_write32le(SMC_IRQ_ACK, state);       /* Acknowledged, as Linux does. */
            if (state) ++smcirq.acks;
            u32 taken = xo_smc_poll();          /* Read as the main loop always has. */
            smcirq.messages += taken;
            if (!taken) ++smcirq.empty;
        }
        seen_smc = smcs;
        seen_clock = clocks;
        xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_ALL_IN);       /* And let in again. */
    }
    /* Held again first, then what was on its way, and as XeLL left it. */
    xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_NONE);
    for (u32 begin = timebase_low(); timebase_low() - begin < XO_TIMEBASE_HZ / 100u;) {}
    xo_mmio_write32be(SMC_CLOCK, SMC_CLOCK_XELL);
    xo_irq_smc_arm(0, 0);
    xo_irq_clock_arm(0, 0);
    smcirq.state_after = xo_mmio_read32le(SMC_IRQ_STATE);
    smcirq.count = xo_irq_smcs(0);
    smcirq.clocks = xo_irq_clocks(0);
    smcirq.stopped = xo_irq_stopped(0);
    smcirq.odd_seen = xo_irq_signal_odd(0, &smcirq.odd, &smcirq.odd_after);
    smcirq_log();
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
}

static void smcserve_stop(u32 why) {
    char line[XO_NETLOG_WIDTH];
    if (!smcserve.on) return;
    smcserve.on = 0;
    /* Held again first, then what was on its way, and as XeLL left it. */
    xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_NONE);
    for (u32 begin = timebase_low(); timebase_low() - begin < XO_TIMEBASE_HZ / 100u;) {}
    smcserve_hdd_stop();                        /* The disk's line given back too (M84). */
    xo_mmio_write32be(SMC_CLOCK, SMC_CLOCK_XELL);
    smcserve.clocks = xo_irq_clocks(0);
    smcserve.odd_seen = xo_irq_signal_odd(0, &smcserve.odd, 0);
    xo_irq_smc_serve(0, 0);
    xo_irq_clock_arm(0, 0);
    smcserve.why = why;
    smcserve.ended_after = (loop.uptime_ms - smcserve.since) / 1000u;
    u32 n = put(line, 0, "ALIMENTATION : EN CONTINU, ARRET (");
    n = put(line, n, smcserve_why());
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
    }
    u32 requests = xo_irq_smcs(0), clocks = xo_irq_clocks(0), none = xo_irq_signal_none(0), hdds = xo_irq_hdds(0);
    if (requests == smcserve.seen_requests && clocks == smcserve.seen_clocks && none == smcserve.seen_none
        && hdds == smcserve.hdd_seen) return;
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

static void processor_page(u32 settle) {
    char line[XO_NETLOG_WIDTH];
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts("PROCESSEUR : MINUTERIE ET SOMMEIL\n\n");
    xo_console_color(XO_WHITE);
    xo_console_puts("MESURE...\n");
    xo_console_clear_below();
    publish();
    for (u32 i = 0; i < settle; ++i) {
        step();
        xo_delay_ms(1);
    }
    u32 wakes_before[XO_SMP_THREADS];
    for (u32 t = 1; t < XO_SMP_THREADS; ++t) wakes_before[t] = xo_smp_wakes(t);
    u32 before = xo_irq_ticks(0);
    xo_delay_ms(1000);
    u32 counted = xo_irq_ticks(0) - before, stopped = xo_irq_stopped(0), gone = xo_smp_watch();

    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts("PROCESSEUR : MINUTERIE ET SOMMEIL\n\n");
    xo_console_color(XO_WHITE);
    xo_console_puts("MINUTERIE : ");
    if (!irq_active) {
        xo_console_puts("ETEINTE\n");
    } else if (stopped) {
        xo_console_puts("ARRETEE, INTERRUPTION INATTENDUE (VECTEUR ");
        console_hex(stopped, 4);
        xo_console_puts(")\n");
    } else {
        xo_console_dec(counted);
        xo_console_puts(" INTERRUPTIONS EN UNE SECONDE (ATTENDU : ");
        xo_console_dec(xo_irq_hz());
        xo_console_puts(")\n");
    }
    xo_console_puts("SOMMEIL : ");
    xo_console_puts(sleep_level == 2u ? "TOUS LES FILS, LE FIL PRINCIPAL AUSSI\n"
                    : sleep_level == 1u ? "LES FILS 1 A 5\n" : "NON\n");
    xo_console_puts("SIGNAL (LB) : ");
    if (!signal.ran) {
        xo_console_puts("PAS ESSAYE\n");
    } else if (signal.ran == 2u) {
        xo_console_puts("RIEN ENVOYE (MINUTERIE ETEINTE, OU FIL 0 EN SOMMEIL)\n");
    } else {
        xo_console_dec(signal.received);
        xo_console_puts(" RECUS SUR 100");
        if (signal.received) {
            xo_console_puts(", EN ");
            xo_console_dec(signal_us(signal.fastest));
            xo_console_puts(" A ");
            xo_console_dec(signal_us(signal.slowest));
            xo_console_puts(" MICROSECONDES");
        }
        xo_console_putc('\n');
        if (signal.odd_seen) {
            xo_console_color(XO_AMBER);
            xo_console_puts("NUMERO INATTENDU : ");
            console_hex(signal.odd, 8);
            xo_console_puts(", APRES ");
            xo_console_dec(signal.odd_after);
            xo_console_puts(" SIGNAUX\n");
            xo_console_color(XO_WHITE);
        }
    }
    /* Thread 0 does not sleep while this page measures: its count is the
     * one of the time since the page was last drawn. */
    static u32 main_wakes_shown, main_shown_at;
    u32 main_wakes = xo_irq_wakes(0), elapsed = loop.uptime_ms - main_shown_at;
    xo_console_puts("FIL 0 : ");
    xo_console_dec(elapsed ? (main_wakes - main_wakes_shown) * 1000u / elapsed : 0);
    xo_console_puts(" REVEILS PAR SECONDE DEPUIS LA DERNIERE MESURE");
    if (main_rescues) {
        xo_console_puts(", SECOURS ");
        xo_console_dec(main_rescues);
    }
    xo_console_putc('\n');
    log_number(line, "SOMMEIL : FIL 0 REVEILS PAR SECONDE ", elapsed ? (main_wakes - main_wakes_shown) * 1000u / elapsed : 0, "");
    xo_netlog_line(line);
    log_number(line, "SOMMEIL : FIL 0 SECOURS ", main_rescues, "");
    xo_netlog_line(line);
    main_wakes_shown = main_wakes;
    main_shown_at = loop.uptime_ms;
    for (u32 t = 1; t < XO_SMP_THREADS; ++t) {
        u32 in_second = xo_smp_wakes(t) - wakes_before[t], first_srr0 = 0, first_srr1 = xo_irq_wake_first(t, &first_srr0);
        xo_console_puts("FIL ");
        xo_console_dec(t);
        xo_console_puts(((gone >> t) & 1u) ? " : PERDU   " : !((xo_smp_alive() >> t) & 1u) ? " : ABSENT  "
                        : ((xo_smp_busy() >> t) & 1u) ? " : TRAVAILLE" : xo_smp_asleep(t) ? " : DORT    " : " : VEILLE  ");
        xo_console_puts("  REVEILS PAR SECONDE ");
        xo_console_dec(in_second);
        xo_console_puts("  CAUSE ");
        console_hex((xo_irq_wake_last(t) & XO_WAKE_REASON) >> 16, 2);
        xo_console_putc('\n');
        u32 n = put(line, 0, "SOMMEIL : FIL ");
        n = put_hex(line, n, t, 1);
        n = put(line, n, xo_smp_asleep(t) ? " DORT" : " VEILLE");
        n = put(line, n, " REVEILS ");
        n = put_hex(line, n, xo_smp_wakes(t), 8);
        n = put(line, n, " EXCEPTIONS ");
        n = put_hex(line, n, xo_irq_wakes(t), 8);
        n = put(line, n, " SRR0 ");
        n = put_hex(line, n, first_srr0, 8);
        n = put(line, n, " SRR1 ");
        put_hex(line, n, first_srr1, 8);
        xo_netlog_line(line);
        log_number(line, "SOMMEIL : REVEILS EN UNE SECONDE ", in_second, "");
        xo_netlog_line(line);
    }
    xo_console_puts("CAUSE 18 : MINUTERIE DU FIL. TEMPERATURES :");
    show_temperatures();
    xo_console_putc('\n');
    if (gone) {
        xo_console_color(XO_AMBER);
        xo_console_puts("UN FIL ENDORMI NE REVIENT PAS : IL NE RECOIT PLUS DE TRAVAIL.\n");
    }
    xo_console_color(XO_GREY);
    xo_console_puts("\nX : MESURER ENCORE   Y : NIVEAU DE SOMMEIL SUIVANT   B : RETOUR\n");
    xo_console_puts("START : PROTECTION DE LA MEMOIRE   BACK : COPIES EN 64 BITS\n");
    xo_console_puts("LB : ESSAI D'UN SIGNAL DU FIL 0 A LUI-MEME   RB : LIGNES DU PONT\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
    log_number(line, "MINUTERIE : INTERRUPTIONS EN UNE SECONDE ", counted, "");
    xo_netlog_line(line);
    log_number(line, "MINUTERIE : VECTEUR INATTENDU ", stopped, "");
    if (stopped) xo_netlog_line(line);
    log_number(line, "SOMMEIL : FILS PERDUS, MASQUE ", gone, sleep_level == 2u ? " (NIVEAU 2)" : sleep_level == 1u ? " (NIVEAU 1)" : " (NIVEAU 0)");
    xo_netlog_line(line);
    registers_log();
    signal_log();
    xo_menu_input(0);
}

static void irq_test(void) { processor_page(0); }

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

static void vm_page(u32 run) {
    /* Both change the vectors every program without rights relies on, one
     * that was given up and may still run included. */
    u32 refused = run && programs_open();
    if (refused) xo_netlog_line("PROTECTION : RIEN CHANGE, UN PROGRAMME EST ENCORE OUVERT");
    else if (run && (vm_good() || vm_running)) vm_switch();
    else if (run) vm_trial();
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts("PROTECTION DE LA MEMOIRE, ETAPE PAR ETAPE\n\n");
    if (refused) {
        xo_console_color(XO_AMBER);
        xo_console_puts("UN PROGRAMME EST ENCORE OUVERT : RIEN N'A ETE CHANGE.\n");
    }
    xo_console_color(vm_good() ? XO_GREEN : vm.ran ? XO_AMBER : XO_WHITE);
    xo_console_puts("1. ESSAI DE LA TRADUCTION D'ADRESSES : ");
    xo_console_puts(vm_good() ? "REUSSI\n" : vm.ran == 2u ? "PAS TENTE\n" : vm.ran ? "ECHEC\n" : "PAS FAIT\n");
    xo_console_color(XO_WHITE);
    if (vm.ran == 2u) {
        xo_console_puts("LE PROCESSEUR N'EST PAS REGLE COMME ATTENDU : RIEN N'A ETE ECRIT.\n");
        xo_console_puts("HID6 ");
        console_hex(vm.hid6[0], 8);
        xo_console_putc(' ');
        console_hex(vm.hid6[1], 8);
        xo_console_puts("  LPCR ");
        console_hex(vm.lpcr[1], 8);
        xo_console_puts("  MSR ");
        console_hex(vm.msr, 8);
        xo_console_putc('\n');
    } else if (vm.ran) {
        xo_console_puts("SOMME SANS TRADUCTION ");
        console_hex(vm.real, 8);
        xo_console_puts(", AVEC ");
        console_hex(vm.translated, 8);
        xo_console_puts(vm.real == vm.translated ? " : LA MEME\n" : " : DIFFERENTE\n");
        xo_console_puts("TRADUCTIONS CHARGEES : ");
        xo_console_dec(vm.code);
        xo_console_puts(" POUR LE CODE, ");
        xo_console_dec(vm.data);
        xo_console_puts(" POUR LES DONNEES\n");
        u32 back = vm.hid6[0] == vm.hid6_after[0] && vm.hid6[1] == vm.hid6_after[1]
                && vm.lpcr[0] == vm.lpcr_after[0] && vm.lpcr[1] == vm.lpcr_after[1] && vm.msr == vm.msr_after;
        xo_console_puts(back ? "PROCESSEUR REMIS COMME AVANT : OUI\n" : "PROCESSEUR REMIS COMME AVANT : NON\n");
    }
    xo_console_color(vm_running ? XO_GREEN : vm2.different ? XO_AMBER : XO_WHITE);
    xo_console_puts("\n2. TRADUCTION ALLUMEE POUR DE BON (FIL 0) : ");
    xo_console_puts(vm_running ? "OUI\n" : "NON\n");
    xo_console_color(XO_WHITE);
    if (vm_running) {
        u32 seconds = (loop.uptime_ms - vm2.since_ms) / 1000u;
        u32 loaded = xo_vm_save[0][XO_VM_CODE_MISSES] + xo_vm_save[0][XO_VM_DATA_MISSES];
        xo_console_puts("DEPUIS ");
        xo_console_dec(seconds);
        xo_console_puts(" S, TRADUCTIONS CHARGEES : ");
        xo_console_dec(xo_vm_save[0][XO_VM_CODE_MISSES]);
        xo_console_puts(" CODE, ");
        xo_console_dec(xo_vm_save[0][XO_VM_DATA_MISSES]);
        xo_console_puts(" DONNEES\n");
        xo_console_puts("SOIT ");
        xo_console_dec(seconds ? loaded / seconds : loaded);
        xo_console_puts(" PAR SECONDE. ETAT DE LA MACHINE (MSR) : ");
        console_hex(xo_cpu_msr(0), 8);
        xo_console_putc('\n');
    } else if (vm2.different) {
        xo_console_color(XO_AMBER);
        xo_console_puts("LA PUCE GRAPHIQUE NE REPONDAIT PLUS PAREIL : ETEINTE AUSSITOT.\n");
        xo_console_color(XO_WHITE);
    } else if (vm2.tried && !vm_good()) {
        xo_console_puts("L'ESSAI DE L'ETAPE 1 DOIT REUSSIR D'ABORD.\n");
    }
    xo_console_color(XO_GREY);
    xo_console_puts("\n3. PROGRAMMES SANS DROITS : LANCER GARDE.XOA DEPUIS LA CLE\n");
    xo_console_puts("4. PROGRAMME FAUTIF OU BLOQUE ARRETE : VOIR GARDE\n");
    xo_console_puts("\nECRAN FIGE OU ROUGE : ETEINS LA CONSOLE AU BOUTON.\n");
    xo_console_puts(vm_running ? "\nX : ETEINDRE LA TRADUCTION     B : RETOUR\n"
                    : vm_good() ? "\nX : ALLUMER LA TRADUCTION      B : RETOUR\n"
                                : "\nX : LANCER L'ESSAI             B : RETOUR\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
    xo_menu_input(0);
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
} copies;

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
    copies.checked_wrong = xo_wide_check(piece);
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

static void copies_log(const char *what, const u32 *old_ticks, const u32 *new_ticks) {
    char line[XO_NETLOG_WIDTH], text[XO_NETLOG_WIDTH];
    u32 n = put(line, 0, "COPIES : ");
    n = put(line, n, what);
    for (u32 shared = 0; shared < 2u; ++shared) {
        log_number(text, shared ? " ; PARTAGE " : " 1 FIL ", copies_speed(old_ticks[shared]), " PUIS ");
        n = put(line, n, text);
        log_number(text, "", copies_speed(new_ticks[shared]), shared ? " MO/S" : "");
        n = put(line, n, text);
    }
    xo_netlog_line(line);
}

static void copies_trial(void) {
    char line[XO_NETLOG_WIDTH];
    u32 words = COPIES_WORK + 2u * COPIES_WORDS + COPIES_GUARD;
    copies.ran = 2;
    copies.good = copies.threads = 0;           /* Words found wrong before are only forgotten by a new check. */
    xo_spread_wide(0, 0);
    volatile u32 *piece = (volatile u32 *)xo_heap_take(words * 4u, XO_OWNER_KERNEL);
    if (!piece) {
        xo_netlog_line("COPIES : PAS DE MEMOIRE LIBRE, RIEN ESSAYE");
        return;
    }
    volatile u32 *from = piece + COPIES_WORK, *to = from + COPIES_WORDS;
    copies.ran = 1;
    copies.wrong = 0;
    xo_netlog_line("COPIES : ESSAI EN 64 BITS");
    for (u32 i = 0; i < 300u; ++i) {            /* The journal leaves first. */
        step();
        xo_delay_ms(1);
    }
    copies.wrong = xo_wide_check(piece);
    xo_watch_mark(from, COPIES_WORDS);
    for (u32 shared = 0; shared < 2u; ++shared) {
        /* A whole block, then one that starts and ends inside it: three of
         * its words, the first and the last two, must keep the guard's
         * value, which is none of the block's there. */
        for (u32 inside = 0; inside < 2u; ++inside) {
            u32 kept = inside ? 3u : 0;
            step();
            xo_words_fill(to, COPIES_WORDS + COPIES_GUARD, COPIES_GUARD_VALUE, 0);
            copies_block(to + inside, (const u32 *)from + inside, COPIES_WORDS - kept, 1, shared);
            u32 changed = xo_watch_changed(to, COPIES_WORDS);
            copies.wrong += changed > kept ? changed - kept : kept - changed;
            if (inside) copies.wrong += (to[0] != COPIES_GUARD_VALUE) + xo_words_not(to + COPIES_WORDS - 2u, 2, COPIES_GUARD_VALUE);
            copies.wrong += xo_words_not(to + COPIES_WORDS, COPIES_GUARD, COPIES_GUARD_VALUE);
            step();
            xo_words_fill(to, COPIES_WORDS + COPIES_GUARD, COPIES_GUARD_VALUE, 0);
            copies_block(to + inside, 0, COPIES_WORDS - kept, 1, shared);
            copies.wrong += xo_words_not(to + inside, COPIES_WORDS - kept, 0);
            if (inside) copies.wrong += (to[0] != COPIES_GUARD_VALUE) + xo_words_not(to + COPIES_WORDS - 2u, 2, COPIES_GUARD_VALUE);
            copies.wrong += xo_words_not(to + COPIES_WORDS, COPIES_GUARD, COPIES_GUARD_VALUE);
        }
    }
    step();
    copies.wrong += xo_watch_changed(from, COPIES_WORDS);       /* What was read did not change. */
    for (u32 fill = 0; fill < 2u; ++fill)
        for (u32 wide = 0; wide < 2u; ++wide)
            for (u32 shared = 0; shared < 2u; ++shared) copies.ticks[fill][wide][shared] = 0;
    if (!copies.wrong) {
        for (u32 pass = 0; pass < COPIES_PASSES; ++pass) {
            for (u32 k = 0; k < 8u; ++k) {
                u32 fill = k >> 2, shared = k >> 1 & 1u, wide = (k + pass) & 1u;    /* Each way first in turn. */
                u32 *best = &copies.ticks[fill][wide][shared];
                u32 ticks = copies_block(to, fill ? 0 : (const u32 *)from, COPIES_WORDS, wide, shared);
                if (!*best || ticks < *best) *best = ticks;
                step();
            }
        }
    }
    xo_heap_give((void *)piece);
    copies.good = copies.wrong ? 0 : xo_wide_better(copies.ticks[0][0], copies.ticks[0][1], 2)
                                   | xo_wide_better(copies.ticks[1][0], copies.ticks[1][1], 2) << 1;
    xo_spread_wide(copies.good & 1u, copies.good >> 1);
    log_number(line, "COPIES : MOTS FAUX ", copies.wrong, copies.wrong ? " : RIEN MESURE, ANCIENNE METHODE" : "");
    xo_netlog_line(line);
    if (!copies.wrong) {
        copies_log("COPIER", copies.ticks[0][0], copies.ticks[0][1]);
        copies_log("REMPLIR", copies.ticks[1][0], copies.ticks[1][1]);
        log_number(line, "COPIES : NOUVELLE METHODE GARDEE (1 COPIES, 2 REMPLISSAGES, 3 LES DEUX) ", copies.good, "");
        xo_netlog_line(line);
    }
    xo_spread_limit(4);
}

static void copies_line(const char *what, u32 fill, u32 shared) {
    xo_console_puts(what);
    if (!shared) xo_console_puts("1 FIL  : ");
    if (shared) {
        xo_console_dec(copies.threads);
        xo_console_puts(" FILS : ");
    }
    xo_console_dec(copies_speed(copies.ticks[fill][0][shared]));
    xo_console_puts(" PUIS ");
    xo_console_dec(copies_speed(copies.ticks[fill][1][shared]));
    xo_console_puts(" MO/S\n");
}

/* `run`: 1 the trial, 2 from one way to the other, 0 nothing but the page. */
static void copies_page(u32 run) {
    if (run == 2u) {
        if (xo_spread_wide_now()) {
            xo_spread_wide(0, 0);
            xo_netlog_line("COPIES : ANCIENNE METHODE, PAR LE BOUTON");
        } else {
            copies_start();
        }
    } else if (run) {
        xo_console_home();
        xo_console_color(XO_TITLE);
        xo_console_puts("COPIES DE MEMOIRE EN 64 BITS\n\n");
        xo_console_color(XO_WHITE);
        xo_console_puts("ESSAI EN COURS...\n");
        xo_console_clear_below();
        publish();
        copies_trial();
    }
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts("COPIES DE MEMOIRE EN 64 BITS\n\n");
    xo_console_color(XO_WHITE);
    xo_console_puts("ANCIENNE METHODE : 4 OCTETS A LA FOIS. NOUVELLE : 8.\n");
    xo_console_puts("L'ESSAI VERIFIE CHAQUE MOT, PUIS MESURE LES DEUX METHODES.\n");
    xo_console_color(copies.checked == 1u && !copies.checked_wrong ? XO_GREEN : XO_AMBER);
    xo_console_puts("VERIFICATION RAPIDE : ");
    if (copies.checked != 1u) {
        xo_console_puts("PAS FAITE, PAS DE MEMOIRE\n\n");
    } else {
        xo_console_puts(copies.checked_wrong ? "FAUSSE, MOTS FAUX " : "EXACTE, EN MICROSECONDES ");
        xo_console_dec(copies.checked_wrong ? copies.checked_wrong : copies.checked_us);
        xo_console_puts("\n\n");
    }
    xo_console_color(XO_WHITE);
    if (copies.ran == 2u) {
        xo_console_color(XO_AMBER);
        xo_console_puts("PAS ASSEZ DE MEMOIRE LIBRE : RIEN N'A ETE ESSAYE.\n");
    } else if (copies.ran && copies.wrong) {
        xo_console_color(XO_AMBER);
        xo_console_puts("COPIES FAUSSES. MOTS FAUX : ");
        xo_console_dec(copies.wrong);
        xo_console_puts("\nRIEN N'A ETE MESURE, L'ANCIENNE METHODE RESTE.\n");
    } else if (copies.ran) {
        xo_console_color(XO_GREEN);
        xo_console_puts("COPIES EXACTES : OUI\n");
        xo_console_color(XO_WHITE);
        xo_console_puts("VITESSES, ANCIENNE PUIS NOUVELLE METHODE :\n");
        for (u32 k = 0; k < 4u; ++k) copies_line(k >> 1 ? "REMPLIR, " : "COPIER,  ", k >> 1, k & 1u);
    } else {
        xo_console_puts("ESSAI PAS ENCORE FAIT.\n");
    }
    u32 now = xo_spread_wide_now();
    xo_console_color(now ? XO_GREEN : XO_WHITE);
    xo_console_puts("\nMETHODE UTILISEE MAINTENANT :\nCOPIES ");
    xo_console_puts(now & 1u ? "NOUVELLE (64 BITS)" : "ANCIENNE");
    xo_console_puts(", REMPLISSAGES ");
    xo_console_puts(now & 2u ? "NOUVELLE (64 BITS)\n" : "ANCIENNE\n");
    xo_console_color(XO_GREY);
    xo_console_puts("\nAU DEMARRAGE, LA NOUVELLE S'ALLUME SI LA VERIFICATION RAPIDE\n");
    xo_console_puts("EST EXACTE. L'ESSAI (X) EN VERIFIE PLUS, ET LA GARDE SI ELLE\n");
    xo_console_puts("GAGNE 5 % QUELQUE PART ET NE PERD JAMAIS PLUS DE 2 %.\n");
    xo_console_puts("ECRAN FIGE OU ROUGE : ETEINS LA CONSOLE AU BOUTON.\n");
    xo_console_puts(now ? "\nX : ESSAI   Y : REVENIR A L'ANCIENNE METHODE   B : RETOUR\n"
                    : copies.wrong ? "\nX : ESSAI   B : RETOUR\n"
                                   : "\nX : ESSAI   Y : VERIFIER ET ALLUMER LA NOUVELLE   B : RETOUR\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
    xo_menu_input(0);
}

static void sleep_test(void) {
    sleep_toggle();
    processor_page(1200);                       /* Half a second idle, then some sleep to count. */
}

static void hardware_page(void) {
    char line[XO_NETLOG_WIDTH];
    struct xo_hardware *h = &hardware;
    xo_hardware_read(h, cpu_version());
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts("MATERIEL DE LA CONSOLE\n\n");
    xo_console_color(XO_WHITE);
    xo_console_puts("PROCESSEUR : ");
    xo_console_puts(xo_hardware_cpu(h->pvr));
    xo_console_puts("\n  VERSION ");
    console_hex(h->pvr, 8);
    xo_console_puts(", ");
    xo_console_dec(threads_alive());
    xo_console_puts(" FILS ACTIFS SUR 6\n");
    xo_console_puts("CARTE : ");
    xo_console_puts(xo_hardware_board(h->pvr, h->bridge));
    xo_console_puts(", PONT PCI REVISION ");
    console_hex(h->bridge, 2);
    xo_console_puts("\nPUCE GRAPHIQUE : NUMERO ");
    console_hex(h->gpu, 4);
    struct xo_heap_state heap;
    xo_heap_state(&heap);
    xo_console_puts("\nMEMOIRE : 512 MO D'APRES LE MODELE, ");
    xo_console_dec(xo_heap_is_open() ? (heap.total - heap.taken) >> 20 : 0);
    xo_console_puts(" MO A DISTRIBUER\n");
    xo_console_puts("IMAGE : ");
    xo_console_dec(video.width);
    xo_console_putc('X');
    xo_console_dec(video.height);
    xo_console_puts("\nCABLE : ");
    if (!h->cable_read) {
        xo_console_puts("NON LU");
    } else {
        if (xo_hardware_hdmi(h->cable)) xo_console_puts("HDMI, ");
        xo_console_puts(xo_hardware_cable(h->cable));
        xo_console_puts(" (CODE ");
        console_hex(h->cable, 2);
        xo_console_putc(')');
    }
    xo_console_puts("\nTEMPERATURES : PROCESSEUR, PUCE GRAPHIQUE, MEMOIRE, CARTE\n");
    show_temperatures();
    /* The two disks are asked who they are: the same questions as when
     * their pages are opened. A sleeping hard disk takes a few seconds. */
    xo_console_puts("\nLECTEUR DE DISQUE : ");
    publish();
    xo_dvd_probe();
    xo_console_puts(xo_dvd_report()->present ? (xo_dvd_report()->model[0] ? xo_dvd_report()->model : "PRESENT")
                                             : "NE REPOND PAS");
    xo_console_puts("\nDISQUE DUR : ");
    publish();
    xo_hdd_probe();
    const struct xo_hdd_report *disk = xo_hdd_report();
    if (disk->present) {
        xo_console_dec(disk->sectors / 2097152u);           /* Sectors of 512 bytes in a gibibyte. */
        xo_console_puts(" GO, ");
        xo_console_puts(disk->model);
    } else {
        xo_console_puts("ABSENT OU NE REPOND PAS");
    }
    xo_console_puts("\nRESEAU : CABLE ");
    xo_console_puts(xo_enet_link() ? "BRANCHE" : "NON BRANCHE");
    xo_console_puts(", WIFI ");
    xo_console_puts(xo_wifi_online() ? "CONNECTE" : "NON CONNECTE");
    xo_console_puts("\nAPPAREILS INTERNES RECONNUS : ");
    xo_console_dec(h->count);
    xo_console_puts(" (DETAIL DANS LE JOURNAL)\n");
    publish();
    u32 decimals = 0, vectors = 0;
    calculation_test(&decimals, &vectors);
    xo_console_puts("CALCUL A VIRGULE : ");
    xo_console_dec(decimals);
    xo_console_puts(" FILS SUR 6   VECTORIEL : ");
    xo_console_dec(vectors);
    xo_console_puts(" SUR 6\n");
    xo_console_puts("MINUTERIE : ");
    xo_console_puts(!irq_active ? "ETEINTE" : xo_irq_stopped(0) ? "ARRETEE" : "ACTIVE");
    xo_console_puts(sleep_level == 2u ? "   SOMMEIL : TOUS LES FILS" : sleep_level == 1u ? "   SOMMEIL : FILS 1 A 5" : "   SOMMEIL : NON");
    xo_console_color(XO_GREY);
    xo_console_puts("\n\nX : MEMOIRE  Y : PROCESSEUR  START : CLE RAPIDE\n");
    xo_console_puts("BACK : ALIMENTATION  LB : PUCE GRAPHIQUE  B : RETOUR\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
    log_number(line, "PROCESSEUR : CALCUL A VIRGULE, FILS ", decimals, "");
    xo_netlog_line(line);
    log_number(line, "PROCESSEUR : CALCUL VECTORIEL, FILS ", vectors, "");
    xo_netlog_line(line);
    registers_log();

    u32 n = put(line, 0, "MATERIEL : PROCESSEUR ");
    n = put_hex(line, n, h->pvr, 8);
    n = put(line, n, " PONT ");
    n = put_hex(line, n, h->bridge, 2);
    n = put(line, n, " PUCE GRAPHIQUE ");
    n = put_hex(line, n, h->gpu, 4);
    n = put(line, n, h->cable_read ? " CABLE " : " CABLE NON LU ");
    put_hex(line, n, h->cable, 2);
    xo_netlog_line(line);
    for (u32 i = 0; i < h->count; ++i) {
        n = put(line, 0, "MATERIEL : ");
        n = put_hex(line, n, h->pci[i].place, 8);
        n = put(line, n, " IDENTITE ");
        n = put_hex(line, n, h->pci[i].id & 0xffffu, 4);
        n = put(line, n, ":");
        n = put_hex(line, n, h->pci[i].id >> 16, 4);
        n = put(line, n, " GENRE ");
        n = put_hex(line, n, h->pci[i].kind, 8);
        n = put(line, n, " ");
        put(line, n, xo_hardware_device(h->pci[i].place));
        xo_netlog_line(line);
    }
}

/* The memory above the kernel, its programs and its images, up to where
 * XeLL and the screen's image live: tested 16 MiB at a time, each piece by
 * a free processor thread. What was there (a decoded picture) is lost. */
#define XO_RAM_TEST_BASE 0x02000000u
#define XO_RAM_TEST_END 0x1c000000u
#define XO_RAM_TEST_PIECE 0x01000000u

static struct { u32 base, first, thread; } ram_piece[6];     /* [0]: this thread; thread 0 means free. */

static u32 ram_job(void *argument) {
    u32 slot = (u32)(unsigned long)argument;
    return xo_ramtest((volatile u32 *)ram_piece[slot].base, XO_RAM_TEST_PIECE / 4u, &ram_piece[slot].first);
}

/* The test destroys what it tests: a slice that holds anything handed out
 * by the distributor is left alone. */
static u32 ram_skip(u32 next, u32 *left) {
    while (next < XO_RAM_TEST_END && xo_heap_span_taken(next, XO_RAM_TEST_PIECE)) {
        next += XO_RAM_TEST_PIECE;
        *left += XO_RAM_TEST_PIECE;
    }
    return next;
}

static void ram_test(void) {
    char line[XO_NETLOG_WIDTH];
    u32 next = XO_RAM_TEST_BASE, done = 0, bad = 0, where = 0, shown = 0xffffffffu, stopped = 0;
    u32 previous = 0xffffu, started = loop.uptime_ms, busy = 0, left = 0;
    for (u32 i = 0; i < 6u; ++i) ram_piece[i].thread = 0;
    while (((next = ram_skip(next, &left)) < XO_RAM_TEST_END && !stopped) || busy) {
        /* A piece for each free thread; when there is no helper at all,
         * one piece here. */
        for (u32 slot = 1; slot < 6u && next < XO_RAM_TEST_END && !stopped; ++slot) {
            if (ram_piece[slot].thread) continue;
            ram_piece[slot].base = next;
            u32 thread = xo_smp_run(ram_job, (void *)(unsigned long)slot);
            if (!thread) break;
            ram_piece[slot].thread = thread;
            next = ram_skip(next + XO_RAM_TEST_PIECE, &left);
            busy++;
        }
        if (!busy && next < XO_RAM_TEST_END && !stopped) {
            ram_piece[0].base = next;
            u32 result = ram_job((void *)0);
            if (result && !bad) where = next + ram_piece[0].first * 4u;
            bad += result;
            done += XO_RAM_TEST_PIECE;
            next += XO_RAM_TEST_PIECE;
        }
        for (u32 slot = 1; slot < 6u; ++slot) {
            u32 result = 0;
            if (!ram_piece[slot].thread || !xo_smp_done(ram_piece[slot].thread, &result)) continue;
            if (result && !bad) where = ram_piece[slot].base + ram_piece[slot].first * 4u;
            bad += result;
            done += XO_RAM_TEST_PIECE;
            ram_piece[slot].thread = 0;
            busy--;
        }
        step();
        u32 now = pad_buttons(), pressed = now & ~previous;
        previous = now;
        if (pressed & XO_PAD_B) stopped = 1;
        if (done != shown) {
            shown = done;
            xo_console_home();
            xo_console_color(XO_TITLE);
            xo_console_puts("ESSAI DE LA MEMOIRE\n\n");
            xo_console_color(XO_WHITE);
            xo_console_puts("CHAQUE MOT EST ECRIT PUIS RELU, DEUX FOIS.\n\n");
            xo_console_dec(done >> 20);
            xo_console_puts(" MO SUR ");
            xo_console_dec((XO_RAM_TEST_END - XO_RAM_TEST_BASE) >> 20);
            xo_console_puts("\nERREURS : ");
            xo_console_dec(bad);
            xo_console_color(XO_GREY);
            xo_console_puts("\n\nB : ARRETER\n");
            xo_console_color(XO_WHITE);
            xo_console_clear_below();
            publish();
        }
    }
    clock();
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts("ESSAI DE LA MEMOIRE\n\n");
    xo_console_color(bad ? XO_RED : XO_GREEN);
    xo_console_dec(done >> 20);
    xo_console_puts(stopped ? " MO TESTES (ARRETE), " : " MO TESTES, ");
    xo_console_dec(bad);
    xo_console_puts(bad == 1u ? " ERREUR\n" : " ERREURS\n");
    xo_console_color(XO_WHITE);
    if (bad) {
        xo_console_puts("PREMIERE ERREUR A L'ADRESSE ");
        xo_console_hex(where);
        xo_console_putc('\n');
    }
    xo_console_puts("DUREE : ");
    xo_console_dec((loop.uptime_ms - started) / 1000u);
    xo_console_puts(" S\n");
    if (left) {
        xo_console_dec(left >> 20);
        xo_console_puts(" MO LAISSES : ILS SONT DISTRIBUES.\n");
    }
    xo_console_puts("LE RESTE (NOYAU, IMAGES, ZONE DE XELL) N'EST PAS TESTE.\n");
    xo_console_color(XO_GREY);
    xo_console_puts("\nB : RETOUR\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
    log_number(line, "MEMOIRE : MO TESTES ", done >> 20, "");
    xo_netlog_line(line);
    log_number(line, "MEMOIRE : ERREURS ", bad, "");
    xo_netlog_line(line);
    log_number(line, "MEMOIRE : DUREE EN MS ", loop.uptime_ms - started, "");
    xo_netlog_line(line);
    xo_menu_input(0);
}

/* ---- the USB key at high speed (docs/USB.md) ----
 * On request only. How fast the key is read is measured before and after,
 * on its first sectors, whatever they hold. */
static u8 speed_block[XO_USB_RUN_SECTORS * 512u];

/* Reads `kib` KiB from the start of the key; returns KiB a second, 0 when
 * a read failed. */
static u32 key_speed(u32 kib) {
    u32 start = timebase_low();
    for (u32 sector = 0; sector < kib * 2u; sector += XO_USB_RUN_SECTORS)
        if (xo_usb_storage_read_many(sector, XO_USB_RUN_SECTORS, speed_block)) return 0;
    u32 ms = (timebase_low() - start) / (XO_TIMEBASE_HZ / 1000u);
    return kib * 1000u / (ms ? ms : 1u);
}

static void speed_line(const char *label, u32 kib) {
    char line[XO_NETLOG_WIDTH];
    u32 speed = key_speed(kib);
    xo_console_puts(label);
    if (speed) {
        xo_console_dec(speed);
        xo_console_puts(" KO PAR SECONDE (");
        xo_console_dec(kib);
        xo_console_puts(" KO LUS)\n");
    } else {
        xo_console_puts("LECTURE IMPOSSIBLE\n");
    }
    log_number(line, label, speed, " KO PAR SECONDE");
    xo_netlog_line(line);
    publish();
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
    if (shares & ~XO_SHARES_KEYBOARD) {
        log_number(line, "CLE RAPIDE : PAS AU DEMARRAGE, VOISINS ", shares, "");
        xo_netlog_line(line);
        return 1;
    }
    u32 code = xo_usb_storage_fast(&report, 0);
    if (code == XO_FAST_NO_KEY) return 0;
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

static void fast_key(void) {
    char line[XO_NETLOG_WIDTH];
    struct xo_usb_fast report;
    struct xo_ehci_report last;
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts("CLE USB EN HAUTE VITESSE\n\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
    u32 was_fast = xo_usb_storage_is_fast();
    if (!was_fast) speed_line("VITESSE NORMALE : ", 256);
    /* The pad and the Wi-Fi module, when they are on the key's controller,
     * are let go of and found again: a few seconds without them. The
     * Wi-Fi connection is closed cleanly first and made again afterwards. */
    u32 shares = xo_usb_storage_shares();
    u32 wifi_was = (shares & XO_SHARES_WIFI) && xo_wifi_online();
    if (shares & (XO_SHARES_PAD | XO_SHARES_WIFI | XO_SHARES_OTHER)) {
        xo_console_color(XO_GREY);
        xo_console_puts("LA MANETTE ET LE WIFI S'INTERROMPENT QUELQUES SECONDES.\n");
        xo_console_color(XO_WHITE);
    }
    xo_console_puts("PASSAGE EN HAUTE VITESSE...\n");
    log_number(line, "CLE RAPIDE : ESSAI, VOISINS ", shares, wifi_was ? " (WIFI CONNECTE)" : "");
    xo_netlog_line(line);
    publish();
    for (u32 i = 0; i < 300u; ++i) {            /* The journal leaves before anything changes. */
        step();
        xo_delay_ms(1);
    }
    if (wifi_was) xo_wifi_disconnect();
    u32 code = xo_usb_storage_fast(&report, 1);
    xo_ehci_last(&last);
    if (shares && !was_fast) {
        /* The ordinary controller finds its devices again. */
        for (u32 i = 0; i < 2500u; ++i) {
            step();
            xo_delay_ms(1);
        }
    }
    u32 n = put(line, 0, "CLE RAPIDE : RESULTAT ");
    n = put_hex(line, n, code, 2);
    n = put(line, n, " ETAPE ");
    n = put_hex(line, n, report.stage_code, 4);
    n = put(line, n, " CONTROLEUR ");
    n = put_hex(line, n, report.controller, 1);
    n = put(line, n, " PRISES ");
    n = put_hex(line, n, report.plugs, 1);
    n = put(line, n, " RAPIDES ");
    n = put_hex(line, n, report.fast_plugs, 1);
    n = put(line, n, " PAQUET ");
    n = put_hex(line, n, report.packet, 4);
    n = put(line, n, " VOISINS ");
    put_hex(line, n, report.shares, 1);
    xo_netlog_line(line);
    n = put(line, 0, "CLE RAPIDE : COMMANDE ");
    n = put_hex(line, n, last.command, 8);
    n = put(line, n, " ETAT ");
    n = put_hex(line, n, last.status, 8);
    n = put(line, n, " PRISE ");
    n = put_hex(line, n, last.port, 8);
    n = put(line, n, " TRANSFERT ");
    put_hex(line, n, last.token, 8);
    xo_netlog_line(line);
    /* The description registers of the two high-speed functions, read
     * only: bit 4 of the second word says whether the controller may use
     * memory at all. */
    for (u32 i = 0; i < 2u; ++i) {
        u32 place = i ? 0xd0129000u : 0xd0121000u;
        n = put(line, 0, "CLE RAPIDE : CONTROLEUR ");
        n = put_hex(line, n, i, 1);
        n = put(line, n, " IDENTITE ");
        n = put_hex(line, n, xo_mmio_read32le(place), 8);
        n = put(line, n, " REGLAGE ");
        put_hex(line, n, xo_mmio_read32le(place + 4u), 8);
        xo_netlog_line(line);
    }
    if (code == XO_FAST_OK || code == XO_FAST_ALREADY) {
        xo_console_color(XO_GREEN);
        xo_console_puts(code == XO_FAST_OK ? "LA CLE EST PASSEE EN HAUTE VITESSE, JUSQU'A L'EXTINCTION.\n"
                                           : "LA CLE EST DEJA EN HAUTE VITESSE.\n");
        xo_console_color(XO_WHITE);
        speed_line("HAUTE VITESSE : ", 256);
        speed_line("HAUTE VITESSE : ", 4096);
    } else {
        xo_console_color(XO_AMBER);
        if (code == XO_FAST_NO_KEY) {
            xo_console_puts("PAS DE CLE USB LISIBLE.\n");
        } else if (code == XO_FAST_SHARED) {
            xo_console_puts("LA CLE PARTAGE SON CONTROLEUR : RIEN N'A CHANGE.\n");
        } else if (code == XO_FAST_START) {
            xo_console_puts("LE CONTROLEUR RAPIDE N'EST PAS DANS L'ETAT ATTENDU (");
            console_hex(report.stage_code, 4);
            xo_console_puts(").\nLA CLE RESTE A VITESSE NORMALE.\n");
        } else if (code == XO_FAST_NO_DEVICE) {
            xo_console_puts("AUCUN APPAREIL A HAUTE VITESSE N'A ETE VU SUR CE CONTROLEUR.\n");
            xo_console_puts("LA CLE REVIENT A VITESSE NORMALE.\n");
        } else {
            xo_console_puts("LA CLE N'A PAS REPONDU COMME ATTENDU (");
            console_hex(report.stage_code, 4);
            xo_console_puts(").\nELLE REVIENT A VITESSE NORMALE.\n");
        }
        xo_console_color(XO_WHITE);
        /* The ordinary controller finds the key again at its next look. */
        for (u32 i = 0; i < 1500u && !was_fast; ++i) {
            step();
            xo_delay_ms(1);
        }
    }
    if (wifi_was) {                             /* As at start: the remembered network, from the key. */
        wifi_reconnect();
        log_number(line, "CLE RAPIDE : WIFI REVENU ", xo_wifi_online(), "");
        xo_netlog_line(line);
    }
    xo_console_color(XO_GREY);
    xo_console_puts("\nB : RETOUR\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
    xo_menu_input(0);
}

/* ---- a USB keyboard ----
 * Arrows, Enter and Escape do what the cross, A and B do. On the pages
 * where a text is typed, letters go straight into the text, Enter
 * validates, the erase key erases. What is typed is never logged. */
static u32 caps_lock;

static void press_for(u32 buttons) {
    if (!loop.remote_until) loop.remote_started = 1;
    loop.remote_buttons = buttons;
    loop.remote_until = loop.uptime_ms + 60u;
    loop.remote_changed = 1;
}

static u32 dead_accent;                         /* An accent key waiting for its letter. */
static struct xo_key_repeat key_repeat;

static void one_key(u32 usage, u32 modifiers, u32 repeated) {
    char line[XO_NETLOG_WIDTH];
    u32 key = xo_keymap(usage, modifiers, caps_lock);
    u32 typing = !loop.app_running
              && (xo_menu_screen() == XO_MENU_KEYBOARD || xo_menu_screen() == XO_MENU_WIFI_PASSWORD);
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
    u32 problem = 0, done = 0;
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
                blocks++;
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
 * Unlike a BMP, such a picture cannot be read a row at a time: the whole
 * file is brought into memory, then decoded into a second area. Both lie
 * far above the kernel, its programs and its images. */
#define XO_FILE_BASE 0x02000000u            /* The file: 32 MiB. */
#define XO_FILE_BYTES 0x02000000u
#define XO_WORK_BASE 0x04000000u            /* The decoder's scratch memory: 64 MiB. */
#define XO_WORK_BYTES 0x04000000u
#define XO_PIXELS_BASE 0x08000000u          /* The picture, four bytes a point: 128 MiB. */
#define XO_PIXELS_BYTES 0x08000000u

static struct { u32 bytes, width, height; } shot;

/* Runs on another processor thread when one is free: it touches only the
 * three areas above and the decoder's own tables, which nothing else uses
 * meanwhile. */
static u32 decode_job(void *argument) {
    (void)argument;
    return xo_picture_decode((const u8 *)XO_FILE_BASE, shot.bytes, (u32 *)XO_PIXELS_BASE, XO_PIXELS_BYTES / 4u,
                             (u8 *)XO_WORK_BASE, XO_WORK_BYTES, &shot.width, &shot.height);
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

/* Returns an error code for xo_files_after_picture, 0 when the picture is
 * decoded, 0xffffffff when B stopped the reading. */
static u32 load_picture(struct xo_fat *fs, const struct xo_fat_entry *file) {
    char line[XO_NETLOG_WIDTH];
    if (file->size > XO_FILE_BYTES) return XO_FILES_TOO_BIG;
    u32 started = loop.uptime_ms, shown = 0xffffffffu, previous = 0xffffu;
    for (u32 at = 0; at < file->size;) {
        u32 chunk = file->size - at < 32768u ? file->size - at : 32768u, done = 0;
        if (xo_fat_read(fs, file->cluster, file->size, at, (u8 *)(XO_FILE_BASE + at), chunk, &done) || done != chunk)
            return XO_IMAGE_READ_ERROR;
        at += chunk;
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
    u32 code = 0, helper = xo_smp_run(decode_job, 0);
    if (!helper) code = decode_job(0);
    else while (!xo_smp_done(helper, &code)) step();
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
    struct xo_fat *fs = files_here(serving) ? xo_disk_current(&problem) : 0;
    if (!fs || !pixels || !width || !height || xo_app_find(fs, opened[serving].directory, name, &file)) return 0;
    if (xo_image_open(fs, &file, &picture) || xo_image_load(&picture, pixels, capacity)) return 0;
    *width = picture.width;
    *height = picture.height;
    return 1;
}

/* Called by the picture viewer every few rows: shows them, keeps the kernel
 * alive, and tells whether B was pressed since the last call. */
static u32 picture_previous;
static u32 picture_progress(void) {
    api_gfx_present();
    step();
    const struct xo_pad_state *state = effective_pad();
    u32 now = (state && state->connected) ? state->buttons : 0;
    u32 pressed = now & ~picture_previous;
    picture_previous = now;
    return (pressed & XO_PAD_B) != 0;
}

/* Displays the picture chosen in the file browser until B is pressed. */
static void view_picture(void) {
    u32 problem = 0;
    struct xo_fat *fs = xo_disk_current(&problem);
    const struct xo_fat_entry *file = xo_files_selected();
    u32 decoded = fs && file && !xo_image_is_bmp(file->name);       /* PNG or JPEG. */
    u32 error = !(fs && file) ? XO_IMAGE_READ_ERROR
              : !display ? XO_IMAGE_BAD_ARGUMENT
              : decoded ? load_picture(fs, file) : xo_image_open(fs, file, &picture);
    if (error) {
        xo_menu_input(0);
        xo_files_after_picture(error == 0xffffffffu ? 0 : error);
        return;
    }
    api_gfx_start(0x000000u);
    if (!xo_gfx_active()) {
        xo_files_after_picture(XO_IMAGE_BAD_ARGUMENT);
        return;
    }
    picture_previous = 0xffffffffu;         /* The A that opened it is still held. */
    loop.app_running = 1;                   /* The menu must not see the pad meanwhile. */
    if (decoded) {
        error = xo_picture_show((const u32 *)XO_PIXELS_BASE, shot.width, shot.height, video.width, video.height)
              ? XO_IMAGE_BAD_ARGUMENT : 0;
    } else {
        error = xo_image_show(&picture, video.width, video.height, picture_progress);
    }
    /* Fully shown: stays until B. Stopped or failed: back at once. */
    while (!error && !picture_progress()) {}
    loop.app_running = 0;
    api_gfx_end();
    xo_menu_input(0);                       /* B must be released before it acts again. */
    xo_files_after_picture(error == XO_IMAGE_CANCELLED ? 0 : error);
}

static u32 api_save_read(void *out, u32 capacity) {
    u32 problem = 0, length = 0;
    const char *save = save_of(serving);
    struct xo_fat *fs = save ? xo_disk_volume(&problem) : 0;
    if (!fs) return 0;
    if (xo_save_read(fs, opened[serving].directory, save, out, capacity, &length)) return 0;
    return length < capacity ? length : capacity;
}

static u32 api_save_write(const void *data, u32 bytes) {
    u32 problem = 0;
    const char *save = save_of(serving);
    struct xo_fat *fs = save ? xo_disk_volume(&problem) : 0;
    if (!fs) return 0;
    return xo_save_write(fs, opened[serving].directory, save, data, bytes, xo_disk_write) == XO_SAVE_OK;
}

_Static_assert(XO_COLOR_WHITE == XO_WHITE && XO_COLOR_TITLE == XO_TITLE
               && XO_COLOR_GREEN == XO_GREEN && XO_COLOR_RED == XO_RED
               && XO_COLOR_AMBER == XO_AMBER && XO_COLOR_GREY == XO_GREY, "program colours");

/* Memory on request (docs/MEMOIRE.md): whole blocks, handed over full of
 * zeros so that a program never reads what another one left. */
static void *api_memory_take(u32 bytes) {
    void *base = xo_heap_take(bytes, XO_OWNER_OF(serving));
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

static struct xo_api api = {
    XO_API_VERSION, 0, 0, api_clear, xo_console_goto, xo_console_color, xo_console_puts,
    xo_console_dec, xo_console_hex, api_pad, api_sleep_ms, api_uptime_ms, api_file_read,
    0, 0, api_gfx_start, api_gfx_fill, api_gfx_blit, api_gfx_text, api_gfx_show, api_gfx_end,
    api_sound_note, xo_sound_stop, api_image_load, api_save_read, api_save_write,
    api_memory_take, api_memory_give,
    api_g3d_start, api_g3d_mesh, api_g3d_draw, api_g3d_show, api_g3d_end,
    0, no_task_start, no_task, no_task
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
    CALL_G3D_SHOW, CALL_G3D_END
};

/* Runs on the program's thread. No answer means "stop": the program is
 * left at once, on its own thread, as if it had returned. */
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
static void remote_puts(const char *text) { relay(CALL_PUTS, (u32)text, 0, 0, 0, 0, 0); }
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

static struct xo_api remote_api = {
    XO_API_VERSION, 0, 0, remote_clear, remote_locate, remote_color, remote_puts,
    remote_dec, remote_hex, remote_pad, remote_sleep, remote_uptime, remote_file_read,
    0, 0, remote_gfx_start, remote_gfx_fill, remote_gfx_blit, remote_gfx_text, remote_gfx_present,
    remote_gfx_end, remote_note, remote_sound_stop, remote_image_load, remote_save_read,
    remote_save_write, remote_memory_take, remote_memory_give,
    remote_g3d_start, remote_g3d_mesh, remote_g3d_draw, remote_g3d_show, remote_g3d_end,
    0, no_task_start, no_task, no_task
};

/* Runs on thread 0: one request of the program, with the real service. */
static u32 serve(u32 call, const u32 *v) {
    switch (call) {
    case CALL_CLEAR: api_clear(); return 0;
    case CALL_LOCATE: xo_console_goto(v[0], v[1]); return 0;
    case CALL_COLOR: xo_console_color(v[0]); return 0;
    case CALL_PUTS: xo_console_puts((const char *)v[0]); return 0;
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
               && XO_REQUEST_G3D_SHOW == CALL_G3D_SHOW && XO_REQUEST_G3D_END == CALL_G3D_END,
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
        u32 result = programs[program].stop ? 0xffffffffu : xo_user_call(task.entry, task.stack);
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
    u32 result = xo_user_call(programs[program].entry, XO_APP_USER_SHIFT + XO_APP_END);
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
    u32 stacks = tasks ? (u32)xo_heap_take(tasks * XO_TASK_STACK_BYTES, XO_OWNER_OF(program)) : 0;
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

/* The panel itself, `count` choices. Returns the one taken, from 1; 0 when
 * it was closed (B, guide), or when the program on `helper` ended or must
 * stop meanwhile. */
static u32 panel(const char *line1, const char *const *choices, u32 count, u32 helper) {
    u32 words = video.bytes / 4u, was_drawing = ui.on || xo_gfx_active(), choice = 0, chosen = 0, closed = 0, result = 0;
    if (!display || !hidden_image() || !count) return 0;
    if (was_drawing) {
        xo_spread_copy((volatile u32 *)XO_ASIDE_BASE, (const u32 *)XO_BACK_BASE, words);
    } else {
        /* A program in text: the text screen is frozen and comes back as it was. */
        if (xo_gfx_begin(&video, drawing_target(), video.bytes)) return 0;
        xo_console_hold(1);
        xo_gfx_clear(0x000b1026u);
    }
    char line2[XO_LAUNCHER_TEXT];
    u32 n = put(line2, 0, xo_wifi_online() ? "Wifi connect\xe9" : "Wifi non connect\xe9");
    {
        u32 degrees[4];
        if (!xo_smc_sensors(degrees) && degrees[0] < 200u) {
            n = put(line2, n, "   ");
            if (degrees[0] >= 100u) line2[n++] = (char)('0' + degrees[0] / 100u);
            if (degrees[0] >= 10u) line2[n++] = (char)('0' + degrees[0] / 10u % 10u);
            line2[n++] = (char)('0' + degrees[0] % 10u);
            line2[n] = 0;
            put(line2, n, " \xb0" "C");
        }
    }
    u32 previous = 0xffffu;                     /* Buttons held on the way in do not count. */
    u32 owner = ui.app;
    ui.app = 1;                                 /* Nothing else is drawn while the panel is up. */
    for (u32 redraw = 1; !chosen && !closed;) {
        if (redraw) {
            xo_launcher_panel(video.width, video.height, line1, line2, choices, count, choice);
            api_gfx_present();
            redraw = 0;
        }
        step();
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
enum { PANEL_RESUME, PANEL_STOP, PANEL_KEEP, PANEL_SWITCH };

/* A program can wait behind another one if it has no rights, runs on its
 * own thread and does not have the chip drawing its 3D, which nothing could
 * put aside. */
static u32 keepable(u32 program) {
    return program < XO_PROGRAMS && opened[program].protected && opened[program].helper
        && display && ui.on && hidden_image() && !g3d.on;
}

static u32 program_panel(u32 program, u32 helper) {
    const char *choices[3];
    u32 means[3], count = 0, other = program ^ 1u;
    choices[count] = "Reprendre le programme";
    means[count++] = PANEL_RESUME;
    if (keepable(program) && opened[other].state == OPEN_KEPT) {
        choices[count] = "Passer \xe0 l'autre programme";
        means[count++] = PANEL_SWITCH;
    } else if (keepable(program)) {
        choices[count] = "Garder ouvert, revenir au menu";
        means[count++] = PANEL_KEEP;
    }
    choices[count] = "Arr\xeater le programme";
    means[count++] = PANEL_STOP;
    char line1[XO_LAUNCHER_TEXT];
    u32 n = put(line1, 0, "Programme sur le fil ");
    line1[n++] = (char)('0' + helper);
    line1[n] = 0;
    if (opened[other].state == OPEN_KEPT) put(line1, n, ", un autre attend");
    u32 chosen = panel(line1, choices, count, helper);
    return chosen ? means[chosen - 1u] : PANEL_RESUME;
}

static void serve_behind(void);

/* `leave`: PANEL_KEEP or PANEL_SWITCH when the user sent it behind, and it
 * did not end; else PANEL_RESUME, and the result is its end. */
static u32 attend_program(u32 program, u32 helper, u32 *leave) {
    u32 result = 0, served = 0, stopping = 0, stop_since = 0, guide_before = 1;
    *leave = PANEL_RESUME;
    for (;;) {
        u32 call = 0, values[XO_SMP_ASK_VALUES];
        if (xo_smp_asked(program, &call, values)) {
            serving = program;
            xo_smp_answer(program, serve(call, values));
            /* A program that never stops asking must not starve the kernel. */
            if (++served % 256u) continue;
        }
        if (xo_smp_done(helper, &result)) return result;
        step();
        serve_behind();                         /* One answer a turn at most for the other one. */
        u32 guide = (pad_buttons() & XO_PAD_GUIDE) != 0;
        if (guide && !guide_before && !loop.app_stop) {
            u32 chosen = program_panel(program, helper);
            if (chosen == PANEL_STOP) loop.app_stop = 1;
            if (chosen == PANEL_KEEP || chosen == PANEL_SWITCH) {
                *leave = chosen;                /* It goes behind (serve_behind). */
                return 0;
            }
        }
        guide_before = guide;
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
    loop.app_running = 1;                       /* The menu must not see the pad meanwhile. */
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
    api_gfx_end();                          /* Whatever the program left behind. */
    xo_sound_stop();
    xenonos_mailbox.stage = 5;
    xo_console_color(XO_WHITE);
    /* Buttons still held when the program ends must be released first. */
    xo_menu_input(0);
    xo_menu_files();                        /* It may have been brought back from another page. */
    xo_files_resume(opened[program].name, 0, result == 0xfffffffeu ? 0xffffffffu : result);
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

static void serve_behind(void) {
    u32 program = waiting_program(), call = 0, values[XO_SMP_ASK_VALUES];
    if (program >= XO_PROGRAMS || !xo_smp_asked(program, &call, values) || !behind_may(call)) return;
    if (call == CALL_SLEEP) {
        u32 ms = values[0] > 60000u ? 60000u : values[0];      /* As api_sleep_ms. */
        if (!behind_sleep[program].noted) {
            behind_sleep[program].noted = 1;
            behind_sleep[program].since = loop.uptime_ms;
        }
        if (loop.uptime_ms - behind_sleep[program].since < ms) return;
        behind_sleep[program].noted = 0;
        xo_smp_answer(program, 0);
        return;
    }
    u32 was = serving;
    serving = program;                          /* Whose memory, files and save. */
    u32 result = serve(call, values);
    serving = was;
    xo_smp_answer(program, result);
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

/* Loads the program chosen in the file browser in a free place and runs it,
 * in front. */
static void run_program(void) {
    u32 problem = 0, entry = 0, program = XO_PROGRAMS, others = 0, alone = 0, waiting = 0;
    struct xo_fat *fs = xo_disk_current(&problem);
    const struct xo_fat_entry *file = xo_files_selected();
    const char *name = file ? file->name : "PROGRAMME";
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
    opened[program].protected = entry >= XO_APP_USER_SHIFT;
    opened[program].source = xo_disk_source();
    opened[program].generation = xo_usb_storage_generation();
    opened[program].directory = xo_files_directory();
    put(opened[program].name, 0, name);
    /* A program started from a disc has no save file: nothing can be
     * written there, and its folder number means nothing on the key. */
    if (xo_disk_on_disc() || xo_save_name(file->name, opened[program].save)) opened[program].save[0] = 0;
    /* Nor has one that would be the kernel's: the Wi-Fi networks. */
    if (xo_user_is_kernel_save(opened[program].save)) opened[program].save[0] = 0;
    opened[program].state = OPEN_FRONT;
    api.columns = xo_console_cols();
    api.rows = xo_console_rows();
    api.width = video.width;
    api.height = video.height;
    api_clear();
    publish();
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
        result = xo_app_call(entry, &api, XO_APP_END);
    }
    program_ended(program, result);
}

/* Guide button in the menu while a program waits: back to it, or stop it. */
static void kept_panel(void) {
    static const char *const choices[2] = {"Revenir au programme", "Arr\xeater le programme"};
    u32 program = waiting_program(), result = 0;
    if (program >= XO_PROGRAMS) return;
    char line1[XO_LAUNCHER_TEXT];
    u32 n = put(line1, 0, "En attente : ");
    put(line1, n, opened[program].name);
    /* One that ended meanwhile: straight to how it ended. */
    u32 chosen = xo_smp_done(opened[program].helper, &result) ? 1u : panel(line1, choices, 2, 0);
    if (chosen == 1u) {
        bring_back(program);
        front(program, 0);
    } else if (chosen == 2u) {
        front(program, 1);
    }
}

static struct {
    u32 tried;                                  /* 1: done; 2: refused, nothing written. */
    u32 before, during, after;                  /* The address the chip gave at each moment. */
} flip;

/* ---- the graphics chip, read only (docs/PUCE-GRAPHIQUE.md) ----
 * Where the image shown is, and how often the screen starts a new one:
 * the blank between two images is watched for one second. Nothing is
 * written to the chip. */
static void gpu_page(void) {
    char line[XO_NETLOG_WIDTH];
    struct xo_gpu_screen shown;
    struct xo_gpu_count count;
    xo_gpu_screen(&shown);
    u32 start = timebase_low(), now = start;
    xo_gpu_count_start(&count, xo_gpu_in_blank(), start);
    while (now - start < XO_TIMEBASE_HZ) {          /* One second, as tight as it goes. */
        u32 blank = xo_gpu_in_blank();
        now = timebase_low();
        xo_gpu_count_sample(&count, blank, now);
    }
    clock();
    u32 rate = xo_gpu_count_rate(&count, XO_TIMEBASE_HZ), share = xo_gpu_count_blank_share(&count);
    if (!rate) present_sync = 0;                    /* Nothing to wait for. */
    u32 same = shown.surface == video.base && shown.width == video.width && shown.height == video.height;
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts("PUCE GRAPHIQUE\n\n");
    xo_console_color(XO_WHITE);
    xo_console_puts("IMAGE AFFICHEE, D'APRES LA PUCE :\n  ADRESSE ");
    console_hex(shown.surface, 8);
    xo_console_puts(", ");
    xo_console_dec(shown.width);
    xo_console_puts(" X ");
    xo_console_dec(shown.height);
    xo_console_puts(", LIGNES DE ");
    xo_console_dec(shown.pitch);
    xo_console_puts(" POINTS\n");
    xo_console_color(same ? XO_GREEN : XO_AMBER);
    xo_console_puts(same ? "  C'EST BIEN L'IMAGE DANS LAQUELLE LE NOYAU DESSINE.\n"
                         : "  CE N'EST PAS CE QUE LE NOYAU A RELEVE AU DEMARRAGE.\n");
    xo_console_color(XO_WHITE);
    xo_console_puts("\nRETOUR D'IMAGE, OBSERVE PENDANT UNE SECONDE :\n");
    if (rate) {
        xo_console_puts("  ");
        xo_console_dec(rate / 10u);
        xo_console_putc(',');
        xo_console_dec(rate % 10u);
        xo_console_puts(" IMAGES PAR SECONDE\n  ENTRE DEUX IMAGES : ");
        xo_console_dec(share);
        xo_console_puts(" MILLIEMES DU TEMPS\n");
    } else {
        xo_console_color(XO_AMBER);
        xo_console_puts(count.blanks ? "  UN SEUL RETOUR VU : PAS DE MESURE.\n"
                                     : "  LE SIGNAL N'A PAS BOUGE : PAS DE MESURE.\n");
        xo_console_color(XO_WHITE);
    }
    xo_console_puts("  LECTURES : ");
    xo_console_dec(count.samples);
    xo_console_puts(", RETOURS VUS : ");
    xo_console_dec(count.blanks);
    xo_console_color(present_sync ? XO_GREEN : XO_WHITE);
    xo_console_puts("\n\nATTENDRE LE RETOUR POUR MONTRER UN DESSIN : ");
    xo_console_puts(present_sync ? "OUI\n" : present_failed ? "NON (SIGNAL PERDU)\n" : "NON\n");
    xo_console_color(XO_WHITE);
    xo_console_puts("  ATTENTES : ");
    xo_console_dec(present_waits);
    xo_console_color(XO_GREY);
    xo_console_puts("\n\nCETTE PAGE LIT LA PUCE ; START ET BACK Y ECRIVENT.\n");
    if (flip.tried) {
        u32 good = flip.during == XO_BACK_BASE && flip.after == flip.before;
        xo_console_color(XO_WHITE);
        xo_console_puts("\nESSAI D'UNE AUTRE IMAGE : PENDANT ");
        console_hex(flip.during, 8);
        xo_console_puts(", APRES ");
        console_hex(flip.after, 8);
        xo_console_color(good ? XO_GREEN : XO_AMBER);
        xo_console_puts(flip.tried == 2u ? "\n  RIEN N'A ETE ECRIT : LA PUCE N'AFFICHAIT PAS L'IMAGE ATTENDUE.\n"
                        : good ? "\n  LA PUCE A PRIS L'AUTRE IMAGE, PUIS EST REVENUE.\n"
                               : "\n  LA PUCE N'A PAS FAIT CE QUI ETAIT DEMANDE.\n");
        xo_console_color(XO_GREY);
    }
    xo_console_puts("\nX : MESURER  Y : ATTENTE  START : AUTRE IMAGE (3 S)\n");
    xo_console_puts("BACK : LA 3D, ETAPE PAR ETAPE     B : RETOUR\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
    u32 n = put(line, 0, "PUCE GRAPHIQUE : IMAGE ");
    n = put_hex(line, n, shown.surface, 8);
    n = put(line, n, " ");
    n = put_hex(line, n, shown.width, 4);
    n = put(line, n, " ");
    n = put_hex(line, n, shown.height, 4);
    n = put(line, n, " ");
    n = put_hex(line, n, shown.pitch, 4);
    n = put(line, n, same ? " IDENTIQUE" : " DIFFERENTE");
    xo_netlog_line(line);
    log_number(line, "PUCE GRAPHIQUE : DIXIEMES D'IMAGE PAR SECONDE ", rate, "");
    xo_netlog_line(line);
    log_number(line, "PUCE GRAPHIQUE : RETOURS VUS ", count.blanks, "");
    xo_netlog_line(line);
    log_number(line, "PUCE GRAPHIQUE : LECTURES ", count.samples, "");
    xo_netlog_line(line);
    log_number(line, "PUCE GRAPHIQUE : MILLIEMES ENTRE DEUX IMAGES ", share, "");
    xo_netlog_line(line);
    log_number(line, "PUCE GRAPHIQUE : ATTENTES ", present_waits, present_sync ? " (ATTENTE ALLUMEE)" : " (ATTENTE ETEINTE)");
    xo_netlog_line(line);
    xo_menu_input(0);
}

/* START on that page: the first write to the chip (docs/PUCE-GRAPHIQUE.md),
 * decided by the user on 2026-11-30. For three seconds the chip is told to
 * show the hidden image, in which a green band was drawn and never copied
 * to the screen; then it is told to show the usual image again, whatever
 * happened. Nothing is written when the chip does not show what the kernel
 * believes it shows. */
static void gpu_flip(void) {
    char line[XO_NETLOG_WIDTH];
    struct xo_gpu_screen usual, other;
    xo_gpu_screen(&usual);
    flip.before = usual.surface;
    flip.during = flip.after = 0;
    if (!hidden_image() || !ui.on || usual.surface != video.base || usual.width != video.width
        || usual.height != video.height || usual.pitch != video.pitch) {
        flip.tried = 2;
        xo_netlog_line("PUCE GRAPHIQUE : AUTRE IMAGE, RIEN ECRIT (IMAGE INATTENDUE)");
        gpu_page();
        return;
    }
    u32 n = put(line, 0, "PUCE GRAPHIQUE : AUTRE IMAGE, DE ");
    n = put_hex(line, n, usual.surface, 8);
    n = put(line, n, " VERS ");
    put_hex(line, n, XO_BACK_BASE, 8);
    xo_netlog_line(line);
    for (u32 i = 0; i < 300u; ++i) {            /* The journal leaves before anything is written. */
        step();
        xo_delay_ms(1);
    }
    /* What only the hidden image holds: seen on the screen, it proves that
     * the chip shows that image, since nothing copies it. */
    xo_gfx_fill(0, 0, video.width & ~31u, 96, 0x00008000u);
    xo_gfx_text(64, 30, 4, 0x00ffffffu, 0x00008000u, "IMAGE CACHEE, MONTREE PAR LA PUCE");
    xo_flush_framebuffer(XO_BACK_BASE, video.bytes);
    other.surface = XO_BACK_BASE;
    other.pitch = usual.pitch;
    other.width = usual.width;
    other.height = usual.height;
    xo_gpu_wait_blank(timebase_low, XO_TIMEBASE_HZ / 25u);
    flip.during = xo_gpu_show(&other);
    xo_delay_ms(3000);
    xo_gpu_wait_blank(timebase_low, XO_TIMEBASE_HZ / 25u);
    flip.after = xo_gpu_show(&usual);
    flip.tried = 1;
    clock();
    n = put(line, 0, "PUCE GRAPHIQUE : AUTRE IMAGE, PENDANT ");
    n = put_hex(line, n, flip.during, 8);
    n = put(line, n, " APRES ");
    put_hex(line, n, flip.after, 8);
    xo_netlog_line(line);
    ui.face = FACE_NONE;                        /* The band goes: everything is drawn again. */
    xo_gfx_touch_all();
    gpu_page();
}

/* Y on that page: drawings wait for the blank, or no longer do. The page
 * measures again, and refuses when the signal does not move. */
static void gpu_sync(void) {
    present_sync = !present_sync;
    present_misses = present_failed = 0;
    gpu_page();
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
static struct {
    u32 done, seen, moved;                      /* Images finished; with a drawing in the middle; where the middle changed. */
    u32 missed, ms;                             /* Screen images that never came; how long it all took. */
} cube;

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

/* Step 6: the example's loop, one turn of it for each image of the screen.
 * A turn begun as the screen ends an image is copied to the image shown
 * before the screen gets there. A screen signal that does not move is
 * waited for a few times, then no longer. The cube carries the hidden
 * image, where the kernel's page is and where the chip draws nothing: the
 * image shown, which the example uses, is drawn into at every turn and soon
 * holds nothing but the clear colour (seen on the console with M52). */
static void gpu3d_cube(void) {
    u32 poses = xo_xe_cube_poses(), last = 0;
    cube.done = cube.seen = cube.moved = cube.missed = 0;
    for (u32 turn = 0; turn < poses; ++turn) {
        if (cube.missed < 8u && !blank_begins()) cube.missed++;
        if (xo_xe_cube(turn, XO_DRAW_COLOR, XO_BACK_BASE, (volatile u32 *)XO_BACK_BASE, &draw_report)) break;
        cube.done++;
        if (draw_report.centre != draw_report.corner) cube.seen++;
        if (turn && draw_report.centre != last) cube.moved++;
        last = draw_report.centre;
    }
}

/* Steps 4, 5 and 6. Nothing is sent when the chip does not show the image
 * the kernel draws in. */
static void gpu3d_draw(void) {
    char line[XO_NETLOG_WIDTH];
    struct xo_gpu_screen shown;
    u32 which = !xo_xe_cleared() ? 4u : !xo_xe_drawn() ? 5u : 6u, n;
    u32 fifth = which == 5u;
    xo_gpu_screen(&shown);
    draw_ran = which;
    if (!hidden_image() || !ui.on || shown.surface != video.base || shown.width != video.width
        || shown.height != video.height || shown.pitch != video.pitch) {
        draw_report.code = XO_DRAW_NOT_READY;
        draw_report.line = draw_report.frames = draw_report.points = draw_report.same = 0;
        xo_netlog_line("3D : DESSIN, RIEN ENVOYE (IMAGE INATTENDUE)");
        return;
    }
    if (!draw_block) draw_block = xe_take(XO_DRAW_MEMORY_BYTES, XO_DRAW_MEMORY_ALIGN);
    if (which == 6u) {
        n = put(line, 0, "3D : ETAPE 6, LE CUBE QUI TOURNE, IMAGES ");
        put_hex(line, n, xo_xe_cube_poses(), 4);
    } else if (fifth) {
        put(line, 0, "3D : ETAPE 5, UN TRIANGLE");
    } else {
        n = put(line, 0, "3D : ETAPE 4, EFFACER L'ECRAN, BLOC ");
        n = put_hex(line, n, (u32)draw_block, 8);
        n = put(line, n, " IMAGE ");
        put_hex(line, n, shown.surface, 8);
    }
    xo_netlog_line(line);
    for (u32 i = 0; i < 300u; ++i) {            /* The journal leaves before the chip is touched. */
        step();
        xo_delay_ms(1);
    }
    u32 started = loop.uptime_ms;
    if (which == 6u) gpu3d_cube();
    else if (fifth) xo_xe_triangle(XO_DRAW_COLOR, &draw_report);
    else xo_xe_clear(draw_block, (u32)draw_block, &shown, (volatile u32 *)video.base, XO_DRAW_COLOR, &draw_report);
    clock();
    u32 took = loop.uptime_ms - started;
    if (which == 6u) cube.ms = took;
    else xo_delay_ms(XO_DRAW_SHOWN_MS);         /* What the chip drew stays long enough to be seen. */
    clock();
    n = put(line, 0, which == 6u ? "3D : ETAPE 6, RESULTAT " : fifth ? "3D : ETAPE 5, RESULTAT " : "3D : ETAPE 4, RESULTAT ");
    n = put_hex(line, n, draw_report.code, 2);
    n = put(line, n, " LIGNE ");
    n = put_hex(line, n, draw_report.line, 8);
    n = put(line, n, " IMAGES ");
    put_hex(line, n, draw_report.frames, 4);
    xo_netlog_line(line);
    n = put(line, 0, "3D : AVANT ");
    n = put_hex(line, n, draw_report.before, 8);
    n = put(line, n, " COIN ");
    n = put_hex(line, n, draw_report.corner, 8);
    n = put(line, n, " MILIEU ");
    n = put_hex(line, n, draw_report.centre, 8);
    n = put(line, n, " POINTS ");
    n = put_hex(line, n, draw_report.same, 2);
    n = put(line, n, "/");
    put_hex(line, n, draw_report.points, 2);
    xo_netlog_line(line);
    if (which == 6u) {
        n = put(line, 0, "3D : CUBE, IMAGES FAITES ");
        n = put_hex(line, n, cube.done, 4);
        n = put(line, n, " AVEC DESSIN ");
        n = put_hex(line, n, cube.seen, 4);
        n = put(line, n, " CHANGEES ");
        n = put_hex(line, n, cube.moved, 4);
        n = put(line, n, " RETOURS MANQUES ");
        put_hex(line, n, cube.missed, 2);
        xo_netlog_line(line);
    }
    log_number(line, "3D : DESSIN, DUREE EN MS ", took, "");
    xo_netlog_line(line);
    ui.face = FACE_NONE;                        /* The chip's drawing goes: everything is drawn again. */
    xo_gfx_touch_all();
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

static u32 api_g3d_start(u32 rgb) {
    char line[XO_NETLOG_WIDTH];
    struct xo_gpu_screen shown;
    u32 code = XO_DRAW_NOT_READY, n;
    if (g3d.on || !display || !hidden_image()) return 0;
    xo_gpu_screen(&shown);
    if (shown.surface != video.base || shown.width != video.width || shown.height != video.height
        || shown.pitch != video.pitch) {
        xo_netlog_line("3D : PROGRAMME, RIEN ENVOYE (IMAGE INATTENDUE)");
        return 0;
    }
    api_gfx_start(rgb);                         /* The image is the program's from here on. */
    if (!xo_gfx_active()) return 0;
    xo_netlog_line(xo_xe_edram_ready() ? "3D : PROGRAMME, LA PUCE EST DEJA EN ROUTE"
                                        : "3D : PROGRAMME, MISE EN ROUTE DE LA PUCE (ETAPES 1 A 3)");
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
        code = xo_xe_scene_start(draw_block, (u32)draw_block, &shown, (volatile u32 *)video.base, chip_color(rgb),
                                 &draw_report);
    }
    clock();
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
    g3d.on = 0;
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

static void gpu3d_page(u32 run) {
    char line[XO_NETLOG_WIDTH];
    if (run && xo_xe_edram_ready()) {
        gpu3d_draw();
    } else if (run && xo_xe_settled()) {
        /* Step 3. The chip's number decides some of what libxenon does:
         * without it, nothing is tried. */
        if (!hardware.gpu) xo_hardware_read(&hardware, cpu_version());
        if (!edram_block) edram_block = xe_take(XO_EDRAM_MEMORY_BYTES, XO_EDRAM_MEMORY_ALIGN);
        u32 n = put(line, 0, "3D : ETAPE 3, MEMOIRE D'IMAGE, BLOC ");
        n = put_hex(line, n, (u32)edram_block, 8);
        n = put(line, n, " PUCE ");
        put_hex(line, n, hardware.gpu, 4);
        xo_netlog_line(line);
        for (u32 i = 0; i < 300u; ++i) {        /* The journal leaves before the chip is touched. */
            step();
            xo_delay_ms(1);
        }
        u32 started = loop.uptime_ms;
        xo_xe_edram(hardware.gpu ? edram_block : 0, (u32)edram_block, hardware.gpu, &edram_report);
        edram_ran = 1;
        clock();
        n = put(line, 0, "3D : ETAPE 3, RESULTAT ");
        n = put_hex(line, n, edram_report.code, 2);
        n = put(line, n, " LIGNE ");
        n = put_hex(line, n, edram_report.line, 8);
        n = put(line, n, " NUMERO ");
        n = put_hex(line, n, edram_report.id, 8);
        n = put(line, n, " LECTURES ");
        put_hex(line, n, edram_report.reads, 8);
        xo_netlog_line(line);
        log_number(line, "3D : ETAPE 3, DUREE EN MS ", loop.uptime_ms - started, "");
        xo_netlog_line(line);
    } else if (run) {
        u32 first = !xo_xe_on(), n;
        if (first && !xe_block) xe_block = xe_take(XO_XE_MEMORY_BYTES, XO_XE_MEMORY_ALIGN);
        if (first) {
            n = put(line, 0, "3D : ETAPE 1, MEMOIRE ");
            put_hex(line, n, (u32)xe_block, 8);
            edram_ran = draw_ran = 0;           /* A new start: what was reported belongs to the one before. */
        } else {
            put(line, 0, "3D : ETAPE 2, REGLAGES DE DEPART");
        }
        xo_netlog_line(line);
        for (u32 i = 0; i < 300u; ++i) {        /* The journal leaves before the chip is touched. */
            step();
            xo_delay_ms(1);
        }
        xe_last = first ? xo_xe_start(xe_block, (u32)xe_block, &xe_report) : xo_xe_settings(&xe_report);
        xe_ran = 1;
        clock();
        n = put(line, 0, "3D : RESULTAT ");
        n = put_hex(line, n, xe_last, 2);
        n = put(line, n, " DETAIL ");
        n = put_hex(line, n, xe_report.detail, 8);
        n = put(line, n, " CONTROLE ");
        n = put_hex(line, n, xe_report.check, 8);
        n = put(line, n, " ETAPES ");
        n = put_hex(line, n, xo_xe_on(), 1);
        n = put_hex(line, n, xo_xe_settled(), 1);
        put_hex(line, n, xo_xe_edram_ready(), 1);
        xo_netlog_line(line);
        n = put(line, 0, "3D : REVENU ");
        n = put_hex(line, n, xe_report.scratch, 8);
        n = put(line, n, " ALLERS-RETOURS ");
        n = put_hex(line, n, xe_report.trips, 4);
        n = put(line, n, " POINTEURS ");
        n = put_hex(line, n, xe_report.written, 4);
        n = put(line, n, " ");
        put_hex(line, n, xe_report.read, 8);
        xo_netlog_line(line);
    }
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts("LA 3D, ETAPE PAR ETAPE\n\n");
    xo_console_color(xo_xe_on() ? XO_GREEN : XO_WHITE);
    xo_console_puts("1. METTRE EN ROUTE LA FILE DE COMMANDES DE LA PUCE : ");
    xo_console_puts(xo_xe_on() ? "FAITE\n" : "PAS FAITE\n");
    xo_console_color(xo_xe_settled() ? XO_GREEN : XO_WHITE);
    xo_console_puts("2. LUI ENVOYER SES REGLAGES DE DEPART (1472 MOTS) : ");
    xo_console_puts(xo_xe_settled() ? "FAITE\n" : "PAS FAITE\n");
    xo_console_color(xo_xe_edram_ready() ? XO_GREEN : XO_WHITE);
    xo_console_puts("3. REGLER ET VERIFIER SA MEMOIRE D'IMAGE : ");
    xo_console_puts(xo_xe_edram_ready() ? "FAITE\n" : "PAS FAITE\n");
    xo_console_color(xo_xe_cleared() ? XO_GREEN : XO_WHITE);
    xo_console_puts("4. EFFACER L'ECRAN PAR LA PUCE : ");
    xo_console_puts(xo_xe_cleared() ? "FAITE\n" : "PAS FAITE\n");
    xo_console_color(xo_xe_drawn() ? XO_GREEN : XO_WHITE);
    xo_console_puts("5. DESSINER UN TRIANGLE : ");
    xo_console_puts(xo_xe_drawn() ? "FAITE\n" : "PAS FAITE\n");
    xo_console_color(xo_xe_turned() ? XO_GREEN : XO_WHITE);
    xo_console_puts("6. FAIRE TOURNER LE CUBE : ");
    xo_console_puts(xo_xe_turned() ? "FAITE\n" : "PAS FAITE\n");
    xo_console_color(XO_WHITE);
    if (xe_ran && xe_last) {
        xo_console_color(XO_AMBER);
        xo_console_puts(xe_last == XO_XE_MEMORY ? "\nPAS DE MEMOIRE POUR LA PUCE : RIEN N'A ETE ECRIT.\n"
                        : xe_last == XO_XE_BUSY ? "\nLA PUCE ETAIT OCCUPEE : RIEN N'A ETE ECRIT.\n"
                                                : "\nLA PUCE S'EST ARRETEE EN CHEMIN.\n");
        xo_console_puts("POINT ");
        xo_console_dec(xe_last);
        xo_console_puts(", DETAIL ");
        console_hex(xe_report.detail, 8);
        xo_console_puts(", REVENU ");
        console_hex(xe_report.scratch, 8);
        xo_console_puts("\nX REPART DE L'ETAPE 1.\n");
        xo_console_color(XO_WHITE);
    } else if (xe_ran) {
        xo_console_puts("\nCONTROLE AVANT DEPART : ");
        console_hex(xe_report.check, 8);
        xo_console_puts(" (ATTENDU : F00 DEDANS)\n");
    }
    if (edram_ran) {
        xo_console_puts("MEMOIRE D'IMAGE : NUMERO ");
        console_hex(edram_report.id, 8);
        xo_console_puts(", ");
        xo_console_dec(edram_report.reads);
        xo_console_puts(" LECTURES\n");
        if (edram_report.code) {
            static const char *const why[] = {"", "RIEN N'A ETE ECRIT (ETAPES 1 ET 2, BLOC OU PUCE INCONNUE)",
                                              "UN CONTROLE DE LA REFERENCE A ECHOUE", "LA REFERENCE ABANDONNE ICI",
                                              "QUATRE ESSAIS, AUCUN BON", "LA PUCE NE REPOND PLUS",
                                              "UNE ATTENTE NE FINIT PAS"};
            xo_console_color(XO_AMBER);
            xo_console_puts("  ARRET ");
            xo_console_dec(edram_report.code);
            xo_console_puts(" : ");
            xo_console_puts(edram_report.code < 7u ? why[edram_report.code] : "");
            xo_console_puts("\n  LIGNE (OU REGISTRE) : ");
            xo_console_dec(edram_report.line);
            xo_console_puts(" = ");
            console_hex(edram_report.line, 8);
            xo_console_putc('\n');
            xo_console_color(XO_WHITE);
        }
    }
    if (draw_ran && draw_report.code) {
        static const char *const why[] = {"", "RIEN N'A ETE ENVOYE (IMAGE OU MEMOIRE INATTENDUE)",
                                          "UN CONTROLE DE LA REFERENCE A ECHOUE", "LA REFERENCE ABANDONNE ICI",
                                          "LA REFERENCE ABANDONNE ICI", "LA PUCE NE REPOND PLUS",
                                          "PLUS DE PLACE POUR DESSINER"};
        xo_console_color(XO_AMBER);
        xo_console_puts(draw_ran == 6u ? "ETAPE 6, ARRET " : draw_ran == 5u ? "ETAPE 5, ARRET " : "ETAPE 4, ARRET ");
        xo_console_dec(draw_report.code);
        xo_console_puts(" : ");
        xo_console_puts(draw_report.code < 7u ? why[draw_report.code] : "");
        xo_console_puts("\n  LIGNE : ");
        xo_console_dec(draw_report.line);
        if (draw_ran == 6u) {
            xo_console_puts(", APRES ");
            xo_console_dec(cube.done);
            xo_console_puts(" IMAGES");
        }
        xo_console_putc('\n');
        xo_console_color(XO_WHITE);
    } else if (draw_ran == 6u) {
        u32 good = cube.done == xo_xe_cube_poses() && cube.seen == cube.done && cube.moved;
        xo_console_color(good ? XO_GREEN : XO_AMBER);
        xo_console_puts("CUBE : ");
        xo_console_dec(cube.done);
        xo_console_puts(" IMAGES SUR ");
        xo_console_dec(xo_xe_cube_poses());
        xo_console_puts(" EN ");
        xo_console_dec(cube.ms);
        xo_console_puts(" MS\n  DESSIN AU MILIEU SUR ");
        xo_console_dec(cube.seen);
        xo_console_puts(", CHANGE ");
        xo_console_dec(cube.moved);
        xo_console_puts(good ? " FOIS : LE CUBE A TOURNE\n" : " FOIS : INATTENDU\n");
        if (cube.missed) {
            xo_console_puts("  RETOURS D'IMAGE MANQUES : ");
            xo_console_dec(cube.missed);
            xo_console_putc('\n');
        }
        xo_console_color(XO_WHITE);
    } else if (draw_ran == 4u) {
        u32 good = draw_report.same == draw_report.points && draw_report.corner != draw_report.before;
        xo_console_color(good ? XO_GREEN : XO_AMBER);
        xo_console_puts("IMAGE RELUE : ");
        xo_console_dec(draw_report.same);
        xo_console_puts(" POINTS SUR ");
        xo_console_dec(draw_report.points);
        xo_console_puts(" ONT LA MEME VALEUR\n  AVANT ");
        console_hex(draw_report.before, 8);
        xo_console_puts(", APRES ");
        console_hex(draw_report.corner, 8);
        xo_console_puts(good ? " : LA PUCE A EFFACE L'ECRAN\n" : " : PAS CE QUI ETAIT ATTENDU\n");
        xo_console_color(XO_WHITE);
    } else if (draw_ran == 5u) {
        u32 good = draw_report.centre != draw_report.corner;
        xo_console_color(good ? XO_GREEN : XO_AMBER);
        xo_console_puts("IMAGE RELUE : FOND ");
        console_hex(draw_report.corner, 8);
        xo_console_puts(", MILIEU DU TRIANGLE ");
        console_hex(draw_report.centre, 8);
        xo_console_puts(good ? "\n  LE MILIEU DIFFERE DU FOND : UN DESSIN EST LA\n"
                             : "\n  LE MILIEU EST COMME LE FOND : RIEN N'A ETE DESSINE\n");
        xo_console_color(XO_WHITE);
    }
    xo_console_color(XO_GREY);
    xo_console_puts("\n7. LA 3D POUR LES PROGRAMMES : LANCER CUBE3D.XOA DEPUIS LA CLE\n");
    xo_console_puts("L'IMAGE CHANGE 4 SECONDES AUX ETAPES 4 ET 5, 10 A L'ETAPE 6.\n");
    xo_console_puts("\nX : ETAPE SUIVANTE (PUIS LE CUBE A NOUVEAU)     B : RETOUR\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
    xo_menu_input(0);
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
    u32 n = put(note, 0, "Bonjour !\r\nCe fichier a ete ecrit par XenonOS M97 sur le disque dur\r\n");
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

static void copy_screen(u32 done, u32 size) {
    u32 big = size >= 10u * 1048576u;
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts("COPIE SUR LE DISQUE DUR\n\n");
    xo_console_color(XO_WHITE);
    xo_console_puts("VERS XENONOS");
    if (copy_folder[0]) {
        xo_console_putc('/');
        xo_console_puts(copy_folder);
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
    char line[XO_NETLOG_WIDTH], name[XO_DISK_COPY_NAME], path[128];     /* XENONOS/, a folder, a name: 93 at most. */
    const struct xo_fat_entry *file = xo_files_selected();
    u32 written = 0, stopped = 0, start = loop.uptime_ms, waits_before[3], waits_after[3];
    if (programs_open() || !file) {
        xo_netlog_line("DISQUE DUR : COPIE, RIEN FAIT (UN PROGRAMME EST OUVERT)");
        xo_files_after_copy(XO_DISK_COPY_REFUSED, 0, 0);
        return;
    }
    copy_folder = xo_files_copy_folder();      /* Chosen with X, or by its kind (M97). */
    xo_disk_copy_name(file->name, name);
    u32 n = put(path, 0, "XENONOS/");
    if (copy_folder[0]) {
        n = put(path, n, copy_folder);
        n = put(path, n, "/");
    }
    put(path, n, name);
    n = put(line, 0, "DISQUE DUR : COPIE CONFIRMEE VERS XENONOS");
    if (copy_folder[0]) {
        n = put(line, n, "/");
        n = put(line, n, copy_folder);
    }
    n = put(line, n, ", ");
    n = put_dec(line, n, file->size);
    put(line, n, " OCTETS");
    xo_netlog_line(line);
    copy_shown = 0;
    copy_previous = 0xffffu;                    /* A still held from the confirmation stops nothing. */
    copy_screen(0, file->size);
    xo_hdd_waits(waits_before);
    u32 code = xo_disk_copy(file, path, fatx_stamp(), copy_tick, &written, &stopped);
    xo_hdd_waits(waits_after);
    n = put(line, 0, code ? "DISQUE DUR : COPIE ARRETEE, CODE "
                   : stopped ? "DISQUE DUR : COPIE ARRETEE PAR B, TOUT RENDU" : "DISQUE DUR : COPIE FAITE");
    if (code) n = put_dec(line, n, code);
    n = put(line, n, ", ");
    n = put_dec(line, n, written);
    n = put(line, n, " SECTEURS ECRITS EN ");
    n = put_dec(line, n, (loop.uptime_ms - start) / 1000u);
    put(line, n, " S");
    xo_netlog_line(line);
    /* How fast, and how the driver waited (M93). */
    u32 seconds = (loop.uptime_ms - start) / 1000u;
    n = put(line, 0, "DISQUE DUR : ");
    n = put_dec(line, n, written / 2u / (seconds ? seconds : 1u));
    n = put(line, n, " KO/S ECRITS, ATTENTES ");
    n = put_dec(line, n, waits_after[0] - waits_before[0]);
    n = put(line, n, ", ETATS LUS ");
    n = put_dec(line, n, waits_after[1] - waits_before[1]);
    n = put(line, n, ", PAUSES ");
    put_dec(line, n, waits_after[2] - waits_before[2]);
    xo_netlog_line(line);
    xo_files_after_copy(code, written, stopped);
}

/* Deleting and moving inside XENONOS (M97, step 5's second part), after
 * the confirmation on the screen of the hard disk's files; never with a
 * program open. The journal never names the file nor the folders. */
static void change_log(const char *what, u32 code, u32 written) {
    char line[XO_NETLOG_WIDTH];
    u32 n = put(line, 0, "DISQUE DUR : ");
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
        xo_netlog_line("DISQUE DUR : EFFACEMENT, RIEN FAIT (UN PROGRAMME EST OUVERT)");
    } else {
        xo_netlog_line("DISQUE DUR : EFFACEMENT CONFIRME");
        code = xo_disk_delete(path, &written);
        change_log("EFFACEMENT", code, written);
    }
    xo_files_after_delete(code, written);
}

static void hdd_move(void) {
    const char *path = xo_files_target(), *folder = xo_files_destination();
    u32 written = 0, code = XO_DISK_PROGRAM_OPEN;
    if (programs_open() || !path || !folder) {
        xo_netlog_line("DISQUE DUR : DEPLACEMENT, RIEN FAIT (UN PROGRAMME EST OUVERT)");
    } else {
        xo_netlog_line("DISQUE DUR : DEPLACEMENT CONFIRME");
        code = xo_disk_move(path, folder, &written);
        change_log("DEPLACEMENT", code, written);
    }
    xo_files_after_move(code, written);
}

static void clock_log(void) {
    char line[XO_NETLOG_WIDTH], text[CLOCK_TEXT];
    u32 code = clock_text(text, 0);
    u32 n = put(line, 0, "HORLOGE : ");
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

static u32 reserve_changed(void) {
    xo_dma_sync(__reserve_start, reserve_bytes());
    return xo_watch_changed(__reserve_start, reserve_bytes() / 4u);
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
        {XO_FILE_BASE, XO_FILE_BYTES, XO_ZONE_WORK, "FICHIER D'IMAGE"},
        {XO_WORK_BASE, XO_WORK_BYTES, XO_ZONE_WORK, "DECODAGE"},
        {XO_PIXELS_BASE, XO_PIXELS_BYTES, XO_ZONE_WORK, "IMAGE DECODEE"},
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

/* On the console's own memory: pieces are taken, filled, read back and
 * given back. Returns the number of things that went wrong. */
static u32 heap_trial(u32 *takes, u32 *gives) {
    static const u32 sizes[3] = {0x00100000u, 0x00010000u, 0x01000000u};
    void *piece[3] = {0, 0, 0};
    struct xo_heap_state before, after;
    u32 wrong = 0;
    *takes = *gives = 0;
    xo_heap_state(&before);
    for (u32 i = 0; i < 3u; ++i) {
        piece[i] = xo_heap_take(sizes[i], XO_OWNER_TRIAL);
        if (!piece[i]) {
            wrong++;
            continue;
        }
        (*takes)++;
        if (xo_heap_size(piece[i]) != sizes[i] || (i && piece[i] <= piece[i - 1u])) wrong++;
        volatile u32 *words = (volatile u32 *)piece[i];
        u32 count = sizes[i] / 4u, mark = (u32)piece[i] ^ 0x5a5a5a5au;
        for (u32 k = 0; k < count; ++k) words[k] = mark + k;
        for (u32 k = 0; k < count; ++k)
            if (words[k] != mark + k) {
                wrong++;
                break;
            }
        step();
    }
    /* The hole left by the middle piece is the first place that fits. */
    if (piece[1] && !xo_heap_give(piece[1])) {
        (*gives)++;
        void *again = xo_heap_take(sizes[1], XO_OWNER_TRIAL);
        if (again) (*takes)++;
        if (again != piece[1]) wrong++;
        piece[1] = again;
    }
    for (u32 i = 0; i < 3u; ++i) {
        if (!piece[i]) continue;
        if (xo_heap_give(piece[i])) wrong++;
        else (*gives)++;
    }
    if (xo_heap_give_all(XO_OWNER_TRIAL)) wrong++;  /* Nothing may be left. */
    xo_heap_state(&after);
    if (after.taken != before.taken || after.pieces != before.pieces) wrong++;
    return wrong;
}

static void memory_mib(u32 bytes) {
    xo_console_dec(bytes >> 20);
    xo_console_puts(" MO");
}

static void memory_page(u32 trial) {
    char line[XO_NETLOG_WIDTH];
    struct xo_heap_state heap;
    u32 takes = 0, gives = 0, wrong = 0, tried = trial && xo_heap_is_open();
    if (tried) wrong = heap_trial(&takes, &gives);
    xo_heap_state(&heap);
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts("MEMOIRE DE LA CONSOLE\n\n");
    xo_console_color(XO_WHITE);
    xo_console_puts("512 MO D'APRES LE MODELE : RIEN NE PERMET DE LA MESURER.\n");
    for (u32 i = 0; i < xo_zones_count(); ++i) {
        const struct xo_zone *zone = xo_zones_at(i);
        xo_console_color(zone->kind == XO_ZONE_HEAP ? XO_GREEN : zone->kind == XO_ZONE_KEPT ? XO_GREY : XO_WHITE);
        console_hex(zone->base, 8);
        xo_console_puts("  ");
        memory_mib(zone->bytes);
        xo_console_puts("  ");
        xo_console_puts(zone->name);
        xo_console_putc('\n');
        u32 n = put(line, 0, "MEMOIRE : ZONE ");
        n = put_hex(line, n, zone->base, 8);
        n = put(line, n, " ");
        n = put_hex(line, n, zone->bytes, 8);
        n = put(line, n, " ");
        put(line, n, zone->name);
        xo_netlog_line(line);
    }
    xo_console_color(XO_WHITE);
    xo_console_puts("SANS EMPLOI : ");
    memory_mib(xo_zones_unclaimed());
    xo_console_puts("     IMAGE A L'ECRAN : ");
    console_hex(video.base, 8);
    xo_console_putc('\n');
    u32 changed = reserve_changed(), n_line;
    xo_console_color(reserve_dirty || changed ? XO_RED : XO_GREEN);
    xo_console_puts("NOYAU : ");
    xo_console_dec(reserve_bytes() / 1024u);
    xo_console_puts(" KO DE LIBRES, ");
    if (reserve_dirty || changed) {
        xo_console_puts("ABIMES : ");
        xo_console_dec(reserve_dirty);
        xo_console_puts(" AU DEPART, ");
        xo_console_dec(changed);
        xo_console_puts(" DEPUIS\n");
    } else {
        xo_console_puts("INTACTS\n");
    }
    xo_console_color(XO_WHITE);
    n_line = put(line, 0, "NOYAU : RESERVE, OCTETS ");
    n_line = put_hex(line, n_line, reserve_bytes(), 8);
    n_line = put(line, n_line, " NON VIDES AU DEPART ");
    n_line = put_hex(line, n_line, reserve_dirty, 8);
    n_line = put(line, n_line, " CHANGES DEPUIS ");
    put_hex(line, n_line, changed, 8);
    xo_netlog_line(line);
    if (zones_problem) {
        xo_console_color(XO_RED);
        xo_console_puts("CARTE INCOHERENTE (");
        console_hex(zones_problem, 4);
        xo_console_puts(") : RIEN N'EST DISTRIBUE.\n");
    } else {
        xo_console_puts("DISTRIBUTION : ");
        memory_mib(heap.total - heap.taken);
        xo_console_puts(" LIBRES, ");
        xo_console_dec(heap.pieces);
        xo_console_puts(" MORCEAUX PRIS, MAXIMUM ");
        memory_mib(heap.peak);
        xo_console_putc('\n');
    }
    if (tried) {
        xo_console_color(wrong ? XO_RED : XO_GREEN);
        xo_console_puts("ESSAI : ");
        xo_console_dec(takes);
        xo_console_puts(" PRISES, ");
        xo_console_dec(gives);
        xo_console_puts(" RENDUES, ");
        xo_console_dec(wrong);
        xo_console_puts(wrong == 1u ? " ERREUR\n" : " ERREURS\n");
        u32 n = put(line, 0, "MEMOIRE : ESSAI DE DISTRIBUTION, PRISES ");
        n = put_hex(line, n, takes, 2);
        n = put(line, n, " RENDUES ");
        n = put_hex(line, n, gives, 2);
        n = put(line, n, " ERREURS ");
        put_hex(line, n, wrong, 2);
        xo_netlog_line(line);
    }
    xo_console_color(XO_GREY);
    xo_console_puts("\nX : ESSAI MEMOIRE   Y : ESSAI DISTRIBUTION   B : RETOUR\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
    xo_menu_input(0);
}

__attribute__((noreturn)) void kernel_main(u32 dtb, u32 entry, u32 pir) {
    u32 msr;
    __asm__ volatile("mfmsr %0" : "=r"(msr));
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
    xenonos_mailbox.video_error = xo_video_validate(&xenonos_video_snapshot, &video);
    if (!xenonos_mailbox.video_error) {
        xenonos_mailbox.video_base = video.base;
        xenonos_mailbox.video_width = video.width;
        xenonos_mailbox.video_height = video.height;
        xenonos_mailbox.video_error = xo_console_init(&video, (volatile u32 *)video.base,
                                                     video.bytes, XO_BACKGROUND_NORMAL);
    }
    display = !xenonos_mailbox.video_error;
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
#ifdef XO_CRASH_TEST
    xo_console_color(XO_AMBER);
    xo_console_puts("VERSION D'ESSAI : FAUTE VOLONTAIRE A 10 SECONDES\n");
    xo_console_color(XO_WHITE);
#endif
    publish();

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
    xo_ticker_init(&loop.ticker, timebase_low());
    loop.last_poll = loop.last_pad = loop.last_time = timebase_low();
    loop.refresh = 1;
    __asm__ volatile("sync" ::: "memory");
    u32 guide_before = 1;
    for (;;) {
        step();
        serve_behind();                         /* The one that waits, for what touches no screen, pad or sound. */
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
        if (!action) {                          /* Nothing asked this turn. */
            if (sleep_level == 2u && irq_active && !xo_irq_stopped(0)) main_pause();
            else xo_smp_rest_main();
        }
        /* The key at high speed first: the Wi-Fi reconnection reads the key. */
        if (!loop.fast_auto_done && !action && xo_menu_screen() == XO_MENU_MAIN && loop.uptime_ms >= 2000u
            && loop.uptime_ms - loop.fast_auto_tried >= 250u) {
            loop.fast_auto_tried = loop.uptime_ms;
            if (!loop.usb_running || fast_boot() || loop.uptime_ms >= 20000u) loop.fast_auto_done = 1;
            publish();
        }
        /* Translation on for thread 0 (row 4, M70): once, when the timer, the
         * fast key and the Wi-Fi have had their turn, from the main menu. */
        if (!vm_boot_done && irq_tried && loop.fast_auto_done && loop.wifi_auto_done && !action
            && xo_menu_screen() == XO_MENU_MAIN && loop.uptime_ms >= 8000u) {
            vm_boot();
            publish();
        }
        /* The system controller served by interrupt (row 1, M79): once, after
         * the translation's turn, from the main menu. */
        if (!smcserve_boot_done && vm_boot_done && !action && xo_menu_screen() == XO_MENU_MAIN
            && loop.uptime_ms >= 10000u) {
            smcserve_boot();
            publish();
        }
        if (!loop.wifi_auto_done && loop.fast_auto_done && !action && xo_menu_screen() == XO_MENU_MAIN
            && loop.uptime_ms >= 4000u && loop.uptime_ms - loop.wifi_auto_tried >= 1000u) {
            u32 problem = 0;
            loop.wifi_auto_tried = loop.uptime_ms;
            if (xo_disk_volume(&problem)) {
                loop.wifi_auto_done = 1;
                wifi_reconnect();
                publish();
            } else if (loop.uptime_ms >= 20000u) {
                loop.wifi_auto_done = 1;                 /* No key: nothing to reconnect with. */
            }
        }
        /* The controller's page follows what happens: a message, or the clock. */
        if (!action && xo_menu_screen() == XO_MENU_POWER
            && (power_changed || loop.uptime_ms - loop.power_drawn >= 1000u)) {
            power_page(0);
            publish();
        }
        if (action == XO_ACTION_FAULT) {
            publish();
            xo_crash_test_trap();
        } else if (action == XO_ACTION_POWER_OFF) {
            xo_console_color(XO_AMBER);
            xo_console_puts(xo_smc_power_off() ? "ECHEC : LE CONTROLEUR D'ALIMENTATION NE REPOND PAS\n"
                                               : "EXTINCTION DEMANDEE\n");
            xo_console_color(XO_WHITE);
            publish();
        } else if (action == XO_ACTION_RUN) {
            run_program();
            publish();
        } else if (action == XO_ACTION_PICTURE) {
            view_picture();
            publish();
        } else if (action == XO_ACTION_TRACK) {
            play_track();
            publish();
        } else if (action == XO_ACTION_SOUND_FILE) {
            play_file();
            publish();
        } else if (action == XO_ACTION_SOUND) {
            sound_test();
            publish();
        } else if (action == XO_ACTION_CORES) {
            cores_test();
            publish();
        } else if (action == XO_ACTION_HARDWARE) {
            hardware_page();
            publish();
        } else if (action == XO_ACTION_VM_PAGE || action == XO_ACTION_VM_STEP) {
            vm_page(action == XO_ACTION_VM_STEP);
            publish();
        } else if (action == XO_ACTION_COPIES_PAGE || action == XO_ACTION_COPIES_TRIAL
                   || action == XO_ACTION_COPIES_SWITCH) {
            copies_page(action == XO_ACTION_COPIES_TRIAL ? 1u : action == XO_ACTION_COPIES_SWITCH ? 2u : 0);
            publish();
        } else if (action == XO_ACTION_GPU3D_PAGE || action == XO_ACTION_GPU3D_STEP) {
            gpu3d_page(action == XO_ACTION_GPU3D_STEP);
            publish();
        } else if (action == XO_ACTION_GPU_FLIP) {
            gpu_flip();
            publish();
        } else if (action == XO_ACTION_GPU_SYNC) {
            gpu_sync();
            publish();
        } else if (action == XO_ACTION_GPU_PAGE) {
            gpu_page();
            publish();
        } else if (action == XO_ACTION_POWER_PAGE) {
            power_page(1);
            publish();
        } else if (action == XO_ACTION_MEMORY || action == XO_ACTION_HEAP_TRIAL) {
            memory_page(action == XO_ACTION_HEAP_TRIAL);
            publish();
        } else if (action == XO_ACTION_RAM_TEST) {
            ram_test();
            publish();
        } else if (action == XO_ACTION_IRQ_TEST) {
            irq_test();
            publish();
        } else if (action == XO_ACTION_SIGNAL) {
            smcserve_stop(SMCSERVE_TRIAL);      /* Each trial sets the level itself. */
            signal_trial();
            processor_page(0);
            publish();
        } else if (action == XO_ACTION_BRIDGE) {
            bridge_page();
            publish();
        } else if (action == XO_ACTION_CLOCK) {
            smcserve_stop(SMCSERVE_TRIAL);
            clock_trial();
            bridge_page();
            publish();
        } else if (action == XO_ACTION_BRIDGE_ORIENT) {
            smcserve_stop(SMCSERVE_TRIAL);      /* Thread 0 holds everything back meanwhile. */
            bridge_orient();
            bridge_page();
            publish();
        } else if (action == XO_ACTION_HDD_LOOK) {
            smcserve_stop(SMCSERVE_TRIAL);      /* Thread 0 holds everything back meanwhile. */
            hdd_look();
            bridge_page();
            publish();
        } else if (action == XO_ACTION_HDD_IRQ) {
            smcserve_stop(SMCSERVE_TRIAL);      /* Each trial sets the level itself. */
            hdd_trial();
            bridge_page();
            publish();
        } else if (action == XO_ACTION_HDD_DELETE) {
            hdd_delete();                       /* Confirmed on screen (M97). */
            publish();
        } else if (action == XO_ACTION_HDD_MOVE) {
            hdd_move();                         /* Confirmed on screen (M97). */
            publish();
        } else if (action == XO_ACTION_HDD_COPY) {
            hdd_copy();                         /* Confirmed on screen (M92). */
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
        } else if (action == XO_ACTION_HDD_SERVE) {
            if (smcserve.hdd_on) smcserve_hdd_stop();
            else smcserve_hdd_start(0);
            power_page(1);
            publish();
        } else if (action == XO_ACTION_SMC_SERVE) {
            if (smcserve.on) smcserve_stop(SMCSERVE_ASKED);
            else smcserve_start();
            power_page(1);
            publish();
        } else if (action == XO_ACTION_SMC) {
            smcserve_stop(SMCSERVE_TRIAL);
            smcirq.ran = 3;                     /* The page says what to do while the screen stands still. */
            power_page(0);
            publish();
            smc_trial();
            power_page(1);
            publish();
        } else if (action == XO_ACTION_SLEEP) {
            sleep_test();
            publish();
        } else if (action == XO_ACTION_USB_FAST) {
            fast_key();
            publish();
        } else if (action == XO_ACTION_REST) {
            xo_smp_rest_set(!xo_smp_rest_on());
            xo_console_color(XO_GREY);
            xo_console_puts(xo_smp_rest_on() ? "REPOS DES FILS : OUI\n" : "REPOS DES FILS : NON\n");
            xo_console_color(XO_WHITE);
            publish();
        } else if (action == XO_ACTION_WIFI) {
            xo_wifi_report(1);
            publish();
        } else if (action == XO_ACTION_WIFI_SCAN) {
            xo_wifi_scan_page();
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
