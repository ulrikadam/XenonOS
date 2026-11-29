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
        xo_netlog_line("XENONOS M26");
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
            }
            /* Sticks and triggers live on the status row. */
            xo_screen_status(loop.ticker.count, loop.ticker.fallback, state);
            publish();
        }
        if (!state && !loop.app_running) xo_menu_input(0);
        /* Way out of a program that does not end: four buttons held. */
        const u32 stop = XO_PAD_BACK | XO_PAD_START | XO_PAD_LB | XO_PAD_RB;
        if (loop.app_running && xo_app_saved_stack && state && state->connected
            && (state->buttons & stop) == stop) {
            loop.refresh = xo_ticker_step(&loop.ticker, now);
            xo_app_abort(0xffffffffu);
        }
    }
    network();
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
        if (timebase_low() - start >= ticks) return;
    }
}

static u32 api_uptime_ms(void) {
    step();
    return loop.uptime_ms;
}

static u32 api_file_read(const char *name, u32 offset, void *out, u32 bytes) {
    struct xo_fat_entry file;
    u32 problem = 0, done = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    if (!fs || !out || xo_app_find(fs, loop.app_directory, name, &file)) return 0;
    if (xo_fat_read(fs, file.cluster, file.size, offset, out, bytes, &done)) return 0;
    return done;
}

static void api_gfx_present(void) {
    u32 offset = 0, bytes = 0;
    if (xo_gfx_dirty(&offset, &bytes)) xo_flush_framebuffer(video.base + offset, bytes);
}

static void api_gfx_start(u32 rgb) {
    if (!display || xo_gfx_begin(&video, (volatile u32 *)video.base, video.bytes)) return;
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

static struct xo_image picture;        /* One picture at a time: 1 KiB of palette. */

static u32 api_image_load(const char *name, u32 *pixels, u32 capacity, u32 *width, u32 *height) {
    struct xo_fat_entry file;
    u32 problem = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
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
    struct xo_fat *fs = xo_disk_volume(&problem);
    const struct xo_fat_entry *file = xo_files_selected();
    u32 error = (fs && file) ? xo_image_open(fs, file, &picture) : XO_IMAGE_READ_ERROR;
    if (!error && (!display || xo_gfx_begin(&video, (volatile u32 *)video.base, video.bytes)))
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

/* Loads the program chosen in the file browser and runs it to its end. */
static void run_program(void) {
    u32 problem = 0, entry = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    const struct xo_fat_entry *file = xo_files_selected();
    u32 error = (fs && file) ? xo_app_load(fs, file, &entry) : XO_APP_READ_ERROR;
    if (error) {
        xo_files_resume(1, error);
        return;
    }
    loop.app_directory = xo_files_directory();
    if (xo_save_name(file->name, loop.app_save)) loop.app_save[0] = 0;
    api.columns = xo_console_cols();
    api.rows = xo_console_rows();
    api.width = video.width;
    api.height = video.height;
    api_clear();
    publish();
    xenonos_mailbox.stage = 6;
    loop.app_running = 1;
    u32 result = xo_app_call(entry, &api, XO_APP_END);
    loop.app_running = 0;
    loop.app_save[0] = 0;                   /* No program, no save file. */
    api_gfx_end();                          /* Whatever the program left behind. */
    xo_sound_stop();
    xenonos_mailbox.stage = 5;
    xo_console_color(XO_WHITE);
    /* Buttons still held when the program ends must be released first. */
    xo_menu_input(0);
    xo_files_resume(0, result);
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
