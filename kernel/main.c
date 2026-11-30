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
#include "dvd.h"
#include "iso.h"
#include "launcher.h"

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
    u32 app_running, app_directory;
    u32 app_remote, app_stop, app_lost;     /* Program on another thread; stop asked; thread not given back. */
    char app_save[XO_FAT_NAME_BYTES];   /* Save file of the running program; "" = none. */
    u32 net_checked, net_link, net_beats;
    u32 net_line_at;        /* When the last log line left. */
    u32 wifi_auto_done, wifi_auto_tried;    /* Reconnection to a known network, once per power-on. */
    u32 remote_buttons, remote_until, remote_changed;   /* Pad presses sent by the PC. */
    u32 remote_last_id;     /* Number of the last numbered command carried out. */
    u32 sound_report;       /* Uptime at which the sound test reports; 0 = none. */
    u32 sound_before;
} loop;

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

static void publish(void) {
    if (display && xo_console_take_dirty())
        xo_flush_framebuffer(video.base, video.bytes);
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
static void launcher_update(void);

static void log_number(char *out, const char *label, u32 value, const char *tail) {
    u32 n = 0;
    while (*label) out[n++] = *label++;
    char digits[10];
    u32 count = 0;
    do { digits[count++] = (char)('0' + value % 10u); value /= 10u; } while (value);
    while (count) out[n++] = digits[--count];
    while (*tail) out[n++] = *tail++;
    out[n] = 0;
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
        u32 repeated = command.id == loop.remote_last_id;
        loop.remote_last_id = command.id;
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
        loop.remote_buttons = command.buttons & 0xffffu;
        loop.remote_until = loop.uptime_ms + command.milliseconds;
        loop.remote_changed = 1;
        break;
    case XO_COMMAND_INFO:
        xo_netlog_line("XENONOS M35");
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
            char line[40];
            log_number(line, "VIVANT ", loop.uptime_ms / 1000u, xo_wifi_online() ? " S WIFI" : " S");
            xo_netlog_line(line);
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
    clock();
    u32 now = loop.last_time;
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
    if (loop.usb_running && now - loop.last_poll >= XO_TIMEBASE_HZ / 20u) {
        loop.last_poll = now;
        xo_usb_poll();
        publish();
    }
    if (now - loop.last_pad >= XO_TIMEBASE_HZ / 1000u) {
        loop.last_pad = now;
        u32 event = loop.usb_running ? xo_usb_poll_pad() : 0;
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
    launcher_update();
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
    xo_console_puts(" MS\n");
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
    if (!stopped && display && hidden_image()) drawing_test();
    if (!stopped) xo_console_puts("ESSAI TERMINE\n");
    xo_console_color(XO_GREY);
    xo_console_puts("\nB : RETOUR AU MENU\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
}

/* What the drive and the disc answered, for the log: nothing here names
 * the files of the disc. */
static void disc_report(void) {
    char line[XO_NETLOG_WIDTH];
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
    if (!xo_disk_disc_problem()) {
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
    struct xo_fat *fs = xo_disk_current(&problem);
    if (!fs || !out || xo_app_find(fs, loop.app_directory, name, &file)) return 0;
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

static void api_gfx_present(void) {
    u32 offset = 0, bytes = 0;
    if (!xo_gfx_dirty(&offset, &bytes)) return;
    if (hidden_image())
        xo_spread_copy((volatile u32 *)(video.base + offset), (const u32 *)(XO_BACK_BASE + offset), bytes / 4u);
    xo_flush_framebuffer(video.base + offset, bytes);
}

static void api_gfx_start(u32 rgb) {
    if (!display || xo_gfx_begin(&video, drawing_target(), video.bytes)) return;
    xo_console_hold(1);
    xo_gfx_clear(rgb);
    api_gfx_present();
}

static void api_gfx_end(void) {
    if (!xo_gfx_active()) return;
    xo_gfx_stop();
    xo_console_hold(0);
    publish();
}

/* ---- the graphical main menu (docs/LANCEUR.md) ----
 * While the main menu is on screen and no program runs, the text screen is
 * frozen and the launcher is drawn instead, in the hidden image. The text
 * menu underneath is still kept up to date: it is what the PC reads, and
 * what comes back when the kernel leaves the main menu. */
static struct {
    u32 on, refreshed, sensors_at, degrees;
} face;

static u32 put(char *out, u32 n, const char *text) {
    while (*text && n < XO_LAUNCHER_TEXT - 1u) out[n++] = *text++;
    out[n] = 0;
    return n;
}

static void launcher_update(void) {
    u32 want = display && hidden_image() && !loop.app_running && xo_menu_screen() == XO_MENU_MAIN;
#ifdef XO_CRASH_TEST
    want = 0;                                   /* That build has no menu: its text stays. */
#endif
    if (!want) {
        if (face.on) {
            face.on = 0;
            xo_gfx_stop();
            xo_console_hold(0);                 /* The text screen comes back, redrawn. */
            publish();
        }
        return;
    }
    if (!face.on) {
        if (xo_gfx_begin(&video, drawing_target(), video.bytes)) return;
        xo_console_hold(1);
        xo_launcher_forget();
        face.on = 1;
        face.refreshed = 0;
    } else if (loop.uptime_ms - face.refreshed < 100u) {
        return;                                 /* Ten looks a second are plenty. */
    }
    face.refreshed = loop.uptime_ms | 1u;

    /* The processor's temperature, asked every five seconds. */
    if (!face.sensors_at || loop.uptime_ms - face.sensors_at >= 5000u) {
        u32 degrees[4];
        face.sensors_at = loop.uptime_ms | 1u;
        face.degrees = xo_smc_sensors(degrees) ? 0 : degrees[0];
    }
    char status[XO_LAUNCHER_TEXT], notice[XO_LAUNCHER_TEXT];
    u32 n = put(status, 0, "M35   ");
    n = put(status, n, xo_wifi_online() ? "Wifi connect\xe9" : "Wifi non connect\xe9");
    if (face.degrees) {
        char digits[4];
        u32 value = face.degrees, count = 0;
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
}

static struct xo_image picture;        /* One picture at a time: 1 KiB of palette. */

static u32 api_image_load(const char *name, u32 *pixels, u32 capacity, u32 *width, u32 *height) {
    struct xo_fat_entry file;
    u32 problem = 0;
    struct xo_fat *fs = xo_disk_current(&problem);
    if (!fs || !pixels || !width || !height || xo_app_find(fs, loop.app_directory, name, &file)) return 0;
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
    u32 error = (fs && file) ? xo_image_open(fs, file, &picture) : XO_IMAGE_READ_ERROR;
    if (!error && (!display || xo_gfx_begin(&video, drawing_target(), video.bytes)))
        error = XO_IMAGE_BAD_ARGUMENT;
    if (error) {
        xo_files_after_picture(error);
        return;
    }
    xo_console_hold(1);
    xo_gfx_clear(0x000000u);
    picture_previous = 0xffffffffu;         /* The A that opened it is still held. */
    loop.app_running = 1;                   /* The menu must not see the pad meanwhile. */
    error = xo_image_show(&picture, video.width, video.height, picture_progress);
    /* Fully shown: stays until B. Stopped or failed: back at once. */
    while (!error && !picture_progress()) {}
    loop.app_running = 0;
    api_gfx_end();
    xo_menu_input(0);                       /* B must be released before it acts again. */
    xo_files_after_picture(error == XO_IMAGE_CANCELLED ? 0 : error);
}

static u32 api_save_read(void *out, u32 capacity) {
    u32 problem = 0, length = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    if (!fs || !loop.app_save[0]) return 0;
    if (xo_save_read(fs, loop.app_directory, loop.app_save, out, capacity, &length)) return 0;
    return length < capacity ? length : capacity;
}

static u32 api_save_write(const void *data, u32 bytes) {
    u32 problem = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    if (!fs || !loop.app_save[0]) return 0;
    return xo_save_write(fs, loop.app_directory, loop.app_save, data, bytes, xo_disk_write) == XO_SAVE_OK;
}

_Static_assert(XO_COLOR_WHITE == XO_WHITE && XO_COLOR_TITLE == XO_TITLE
               && XO_COLOR_GREEN == XO_GREEN && XO_COLOR_RED == XO_RED
               && XO_COLOR_AMBER == XO_AMBER && XO_COLOR_GREY == XO_GREY, "program colours");

static struct xo_api api = {
    XO_API_VERSION, 0, 0, api_clear, xo_console_goto, xo_console_color, xo_console_puts,
    xo_console_dec, xo_console_hex, api_pad, api_sleep_ms, api_uptime_ms, api_file_read,
    0, 0, api_gfx_start, xo_gfx_fill, xo_gfx_blit, xo_gfx_text, api_gfx_present, api_gfx_end,
    api_sound_note, xo_sound_stop, api_image_load, api_save_read, api_save_write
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
    CALL_SAVE_WRITE
};

/* Runs on the program's thread. No answer means "stop": the program is
 * left at once, on its own thread, as if it had returned. */
static u32 relay(u32 call, u32 a, u32 b, u32 c, u32 d, u32 e, u32 f) {
    u32 values[XO_SMP_ASK_VALUES] = {a, b, c, d, e, f}, answer = 0;
    if (!xo_smp_ask(call, values, &answer)) xo_app_abort(0xffffffffu);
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

static struct xo_api remote_api = {
    XO_API_VERSION, 0, 0, remote_clear, remote_locate, remote_color, remote_puts,
    remote_dec, remote_hex, remote_pad, remote_sleep, remote_uptime, remote_file_read,
    0, 0, remote_gfx_start, remote_gfx_fill, remote_gfx_blit, remote_gfx_text, remote_gfx_present,
    remote_gfx_end, remote_note, remote_sound_stop, remote_image_load, remote_save_read,
    remote_save_write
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
    case CALL_GFX_FILL: xo_gfx_fill(v[0], v[1], v[2], v[3], v[4]); return 0;
    case CALL_GFX_BLIT: xo_gfx_blit(v[0], v[1], v[2], v[3], (const u32 *)v[4]); return 0;
    case CALL_GFX_TEXT: xo_gfx_text(v[0], v[1], v[2], v[3], v[4], (const char *)v[5]); return 0;
    case CALL_GFX_PRESENT: api_gfx_present(); return 0;
    case CALL_GFX_END: api_gfx_end(); return 0;
    case CALL_NOTE: api_sound_note(v[0], v[1], v[2]); return 0;
    case CALL_SOUND_STOP: xo_sound_stop(); return 0;
    case CALL_IMAGE_LOAD:
        return api_image_load((const char *)v[0], (u32 *)v[1], v[2], (u32 *)v[3], (u32 *)v[4]);
    case CALL_SAVE_READ: return api_save_read((void *)v[0], v[1]);
    case CALL_SAVE_WRITE: return api_save_write((const void *)v[0], v[1]);
    default: return 0;
    }
}

/* The job: on its own thread, the program from its first instruction to
 * its last. The program's instructions were written by thread 0: they are
 * published again from here, for this core. */
static u32 program_job(void *entry) {
    xo_flush_code(XO_APP_BASE, XO_APP_END - XO_APP_STACK_BYTES - XO_APP_BASE);
    return xo_app_call((u32)entry, &remote_api, XO_APP_END);
}

/* Thread 0 while the program runs elsewhere: it answers the program's
 * requests and keeps the kernel going (pad, USB, network, sound) whether
 * the program asks for anything or not. Returns the program's result,
 * 0xffffffff when it was stopped from the pad, or 0xfffffffe when it was
 * asked to stop and did not: its thread is then lost until power-off. */
/* ---- the system panel (docs/LANCEUR.md) ----
 * Guide button while a program runs on its own thread: thread 0 stops
 * answering the program, which simply waits at its next request, and
 * shows a panel over the program's picture. The picture is copied aside
 * first and put back afterwards, so the program finds it as it left it.
 * Returns 1 when the user chose to stop the program. */
#define XO_ASIDE_BASE (XO_BACK_BASE + XO_BACK_BYTES)

static u32 pad_buttons(void) {
    const struct xo_pad_state *state = effective_pad();
    return (state && state->connected) ? state->buttons & 0xffffu : 0;
}

static u32 system_panel(u32 helper) {
    static const char *const choices[2] = {"Reprendre le programme", "Arr\xeater le programme"};
    u32 words = video.bytes / 4u, was_drawing = xo_gfx_active(), choice = 0, stop = 0, result = 0;
    if (!display || !hidden_image()) return 0;
    if (was_drawing) {
        xo_spread_copy((volatile u32 *)XO_ASIDE_BASE, (const u32 *)XO_BACK_BASE, words);
    } else {
        /* A program in text: the text screen is frozen and comes back as it was. */
        if (xo_gfx_begin(&video, drawing_target(), video.bytes)) return 0;
        xo_console_hold(1);
        xo_gfx_clear(0x000b1026u);
    }
    char line1[XO_LAUNCHER_TEXT], line2[XO_LAUNCHER_TEXT];
    u32 n = put(line1, 0, "Programme sur le fil ");
    line1[n++] = (char)('0' + helper);
    line1[n] = 0;
    n = put(line2, 0, xo_wifi_online() ? "Wifi connect\xe9" : "Wifi non connect\xe9");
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
    for (u32 redraw = 1; !stop;) {
        if (redraw) {
            xo_launcher_panel(video.width, video.height, line1, line2, choices, 2, choice);
            api_gfx_present();
            redraw = 0;
        }
        step();
        if (loop.app_stop || xo_smp_done(helper, &result)) break;   /* Four buttons, or it ended. */
        u32 now = pad_buttons(), pressed = now & ~previous;
        previous = now;
        if (pressed & (XO_PAD_UP | XO_PAD_DOWN)) {
            choice ^= 1u;
            redraw = 1;
        } else if (pressed & XO_PAD_A) {
            stop = 1 + choice;                  /* 1: resume, 2: stop the program. */
        } else if (pressed & (XO_PAD_B | XO_PAD_GUIDE)) {
            stop = 1;
        }
    }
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
    return stop == 2u;
}

static u32 attend_program(u32 helper) {
    u32 result = 0, served = 0, stop_since = 0, guide_before = 1;
    for (;;) {
        u32 call = 0, values[XO_SMP_ASK_VALUES];
        if (xo_smp_asked(&call, values)) {
            xo_smp_answer(serve(call, values));
            /* A program that never stops asking must not starve the kernel. */
            if (++served % 256u) continue;
        }
        if (xo_smp_done(helper, &result)) return result;
        step();
        u32 guide = (pad_buttons() & XO_PAD_GUIDE) != 0;
        if (guide && !guide_before && !loop.app_stop && system_panel(helper)) loop.app_stop = 1;
        guide_before = guide;
        if (loop.app_stop) {
            xo_smp_ask_stop(1);
            if (!stop_since) stop_since = loop.uptime_ms | 1u;
            else if (loop.uptime_ms - stop_since >= 3000u) {
                loop.app_lost = helper;
                return 0xfffffffeu;
            }
        }
    }
}

/* Loads the program chosen in the file browser and runs it to its end. */
static void run_program(void) {
    u32 problem = 0, entry = 0;
    struct xo_fat *fs = xo_disk_current(&problem);
    const struct xo_fat_entry *file = xo_files_selected();
    if (loop.app_lost && !(xo_smp_busy() >> loop.app_lost & 1u)) loop.app_lost = 0;   /* It came back. */
    if (loop.app_lost) {
        /* Its code is still running in the program area: nothing may be loaded there. */
        xo_files_resume(1, XO_APP_READ_ERROR);
        xo_console_color(XO_AMBER);
        xo_console_puts("UN PROGRAMME BLOQUE OCCUPE ENCORE LA MEMOIRE : ETEINS LA CONSOLE.\n");
        xo_console_color(XO_WHITE);
        return;
    }
    u32 error = (fs && file) ? xo_app_load(fs, file, &entry) : XO_APP_READ_ERROR;
    if (error) {
        xo_files_resume(1, error);
        return;
    }
    loop.app_directory = xo_files_directory();
    /* A program started from a disc has no save file: nothing can be
     * written there, and its folder number means nothing on the key. */
    if (xo_disk_on_disc() || xo_save_name(file->name, loop.app_save)) loop.app_save[0] = 0;
    api.columns = xo_console_cols();
    api.rows = xo_console_rows();
    api.width = video.width;
    api.height = video.height;
    api_clear();
    publish();
    xenonos_mailbox.stage = 6;
    loop.app_running = 1;
    loop.app_stop = 0;
    xo_smp_ask_stop(0);
    remote_api.columns = api.columns;
    remote_api.rows = api.rows;
    remote_api.width = api.width;
    remote_api.height = api.height;
    u32 helper = xo_smp_run(program_job, (void *)entry), result;
    if (helper) {
        char line[XO_NETLOG_WIDTH];
        log_number(line, "PROGRAMME : LANCE SUR LE FIL ", helper, "");
        xo_netlog_line(line);
        loop.app_remote = 1;
        result = attend_program(helper);
        loop.app_remote = 0;
    } else {
        xo_netlog_line("PROGRAMME : LANCE SUR LE FIL DU NOYAU");
        result = xo_app_call(entry, &api, XO_APP_END);
    }
    loop.app_running = 0;
    loop.app_save[0] = 0;                   /* No program, no save file. */
    api_gfx_end();                          /* Whatever the program left behind. */
    xo_sound_stop();
    xenonos_mailbox.stage = 5;
    xo_console_color(XO_WHITE);
    /* Buttons still held when the program ends must be released first. */
    xo_menu_input(0);
    xo_files_resume(0, result == 0xfffffffeu ? 0xffffffffu : result);
    if (result == 0xfffffffeu) {
        xo_console_color(XO_AMBER);
        xo_console_puts("LE PROGRAMME NE REPOND PLUS : IL RESTE BLOQUE SUR SON FIL.\n");
        xo_console_puts("AUCUN AUTRE PROGRAMME AVANT D'AVOIR ETEINT LA CONSOLE.\n");
        xo_console_color(XO_WHITE);
        xo_netlog_line("PROGRAMME : NE REPOND PLUS, FIL PERDU");
    }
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

    xo_ticker_init(&loop.ticker, timebase_low());
    loop.last_poll = loop.last_pad = loop.last_time = timebase_low();
    loop.refresh = 1;
    __asm__ volatile("sync" ::: "memory");
    for (;;) {
        step();
        u32 action = loop.action;
        loop.action = XO_ACTION_NONE;
        if (!action) xo_smp_rest_main();        /* Nothing asked this turn. */
        if (!loop.wifi_auto_done && !action && xo_menu_screen() == XO_MENU_MAIN && loop.uptime_ms >= 4000u
            && loop.uptime_ms - loop.wifi_auto_tried >= 1000u) {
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
        } else if (action == XO_ACTION_SOUND) {
            sound_test();
            publish();
        } else if (action == XO_ACTION_CORES) {
            cores_test();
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
