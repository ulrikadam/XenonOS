#include "wifi.h"
#include "usb.h"
#include "console.h"

/* Wi-Fi study, steps 2 and 3 (docs/WIFI.md). The message formats come from
 * the Linux mwifiex driver; the start sequence from the published patch
 * Free60Project/linux-xbox360-wifi, whose first claim (the boot program's
 * 8-byte answer) was observed on the console with M16.
 *
 * Rule kept here: the start message is sent only after the boot program has
 * answered in this very call. Per the patch, sending it to a running
 * firmware blocks the module's command pipe.
 */
#define TYPE_COMMAND 0xf00dfaceu
#define TYPE_EVENT 0xbeeffaceu
#define COMMAND_FUNC_INIT 0x00a9u
#define COMMAND_ANSWER 0x8000u
#define EVENT_INIT_DONE 7u

static u32 sequence;

static u32 get16(const u8 *p) { return p[0] | ((u32)p[1] << 8); }
static u32 get32(const u8 *p) { return get16(p) | (get16(p + 2) << 16); }

static void put32(u8 *p, u32 value) {
    p[0] = (u8)value;
    p[1] = (u8)(value >> 8);
    p[2] = (u8)(value >> 16);
    p[3] = (u8)(value >> 24);
}

static struct xo_wifi_message *record(struct xo_wifi_probe *out, u32 sent, const u8 *data, u32 bytes) {
    if (out->messages >= XO_WIFI_MESSAGES) return 0;
    struct xo_wifi_message *m = &out->message[out->messages++];
    m->sent = sent;
    m->bytes = bytes > XO_WIFI_MESSAGE_BYTES ? XO_WIFI_MESSAGE_BYTES : bytes;
    for (u32 i = 0; i < m->bytes; ++i) m->data[i] = data[i];
    return m;
}

/* Sends one message. Returns 0, or sets the outcome and returns 1. */
static u32 send(struct xo_wifi_probe *out, const u8 *data, u32 bytes) {
    u32 code = xo_usb_wifi_send(data, bytes, 1000);
    if (code) {
        out->code = code;
        out->outcome = XO_WIFI_SEND;
        return 1;
    }
    record(out, 1, data, bytes);
    return 0;
}

/* Reads one message. Returns it, or 0 when nothing came in `limit_ms`;
 * `*failed` is set (with the outcome) when the read failed otherwise. */
static struct xo_wifi_message *receive(struct xo_wifi_probe *out, u32 limit_ms, u32 *failed) {
    u8 data[XO_WIFI_MESSAGE_BYTES];
    u32 bytes = 0, code = xo_usb_wifi_receive(data, sizeof(data), &bytes, limit_ms);
    *failed = 0;
    if (code == 1u) return 0;
    if (code) {
        out->code = code;
        out->outcome = XO_WIFI_RECEIVE;
        *failed = 1;
        return 0;
    }
    return record(out, 0, data, bytes);
}

/* The initialisation command, as the published patch sends it: type word,
 * command FUNC_INIT with size 8, a sequence number, result 0. */
static u32 send_func_init(struct xo_wifi_probe *out) {
    u8 message[12];
    sequence = sequence % 255u + 1u;
    put32(message, TYPE_COMMAND);
    put32(message + 4, COMMAND_FUNC_INIT | (8u << 16));
    put32(message + 8, sequence);
    return send(out, message, sizeof(message));
}

static u32 is_init_answer(const struct xo_wifi_message *m) {
    return m->bytes >= 12u && get32(m->data) == TYPE_COMMAND
        && get16(m->data + 4) == (COMMAND_FUNC_INIT | COMMAND_ANSWER);
}

static u32 probe_once(struct xo_wifi_probe *out, u32 start) {
    u32 failed = 0;
    if (!out) return XO_WIFI_ABSENT;
    for (u32 i = 0; i < sizeof(*out); ++i) ((u8 *)out)[i] = 0;
    u32 opened = xo_usb_wifi_open(&out->controller, &out->port, &out->code);
    if (opened == XO_USB_WIFI_ABSENT) return out->outcome = XO_WIFI_ABSENT;
    if (opened == XO_USB_WIFI_NO_PIPE) return out->outcome = XO_WIFI_NO_PIPE;
    if (opened) return out->outcome = XO_WIFI_ACTIVATION;

    /* First question. Both the boot program and a running firmware answer. */
    if (send_func_init(out)) return out->outcome;
    for (u32 attempt = 0; attempt < 3u && !out->state; ++attempt) {
        struct xo_wifi_message *m = receive(out, 2000, &failed);
        if (failed) return out->outcome;
        if (!m) continue;
        u32 first = m->bytes >= 4u ? get32(m->data) : 0;
        if (m->bytes >= 4u && (first == TYPE_COMMAND || first == TYPE_EVENT)) {
            out->state = XO_WIFI_FIRMWARE;
            if (is_init_answer(m)) {
                out->initialised = 1;
                out->init_result = get16(m->data + 10);
            }
        } else if (m->bytes == 8u && first == 1u) {
            out->state = XO_WIFI_BOOT_ROM;
        }
    }
    if (!out->state) return out->outcome = out->messages > 1u ? XO_WIFI_UNEXPECTED : XO_WIFI_SILENT;
    if (out->state == XO_WIFI_FIRMWARE || !start) return out->outcome = XO_WIFI_OK;

    /* The boot program answered: start the firmware stored in the module.
     * It acknowledges with 8 bytes, then reports "initialisation done". */
    static const u8 start_message[16] = {'M', 'R', 'V', 'L', 1};
    if (send(out, start_message, sizeof(start_message))) return out->outcome;
    for (u32 attempt = 0; attempt < 4u && !out->started; ++attempt) {
        struct xo_wifi_message *m = receive(out, 3000, &failed);
        if (failed) return out->outcome;
        if (m && m->bytes >= 8u && get32(m->data) == TYPE_EVENT && get32(m->data + 4) == EVENT_INIT_DONE)
            out->started = 1;
    }
    if (!out->started) return out->outcome = XO_WIFI_NOT_STARTED;

    /* The firmware runs: the same command is now a real initialisation. */
    if (send_func_init(out)) return out->outcome;
    for (u32 attempt = 0; attempt < 3u && !out->initialised; ++attempt) {
        struct xo_wifi_message *m = receive(out, 2000, &failed);
        if (failed) return out->outcome;
        if (m && is_init_answer(m)) {
            out->initialised = 1;
            out->init_result = get16(m->data + 10);
        }
    }
    return out->outcome = out->initialised ? XO_WIFI_OK : XO_WIFI_NO_INIT;
}

u32 xo_wifi_probe(struct xo_wifi_probe *out, u32 start) {
    u32 outcome = probe_once(out, start);
    /* V1.41.0: nothing to be done with the module at high speed: given back to the ordinary controller,
     * found there again, then asked once more, the way it always was. */
    if (out && outcome != XO_WIFI_OK && xo_usb_wifi_slow()) {
        xo_usb_poll();
        outcome = probe_once(out, start);
    }
    return outcome;
}

/* ---- on the console ---- */

static void line(u32 color, const char *text) {
    xo_console_color(color);
    xo_console_puts(text);
    xo_console_putc('\n');
}

static void failure(const char *text, u32 code) {
    xo_console_color(XO_AMBER);
    xo_console_puts(text);
    xo_console_putc(' ');
    xo_console_hex(code);
    xo_console_putc('\n');
}

static void hex4(u32 value) {
    for (u32 shift = 16; shift;) {
        shift -= 4;
        xo_console_putc("0123456789ABCDEF"[(value >> shift) & 15u]);
    }
}

/* 24 bytes per line: 50 characters, inside the narrowest text screen. */
static void bytes(const u8 *data, u32 count) {
    xo_console_color(XO_GREY);
    for (u32 i = 0; i < count; ++i) {
        if (i % 24u == 0) xo_console_puts(i ? "\n  " : "  ");
        xo_console_putc("0123456789ABCDEF"[data[i] >> 4]);
        xo_console_putc("0123456789ABCDEF"[data[i] & 15u]);
    }
    if (count) xo_console_putc('\n');
}

/* V1.6.0 (step 3): the module started again the way of its trial
 * (xo_wifi_probe with start), quietly: nothing on the screen. */
u32 xo_wifi_restart(void) {
    static struct xo_wifi_probe probe;
    xo_wifi_disconnect();
    return xo_wifi_probe(&probe, 1);
}

u32 xo_wifi_report(u32 start) {
    static struct xo_wifi_probe probe;
    xo_wifi_disconnect();
    u32 outcome = xo_wifi_probe(&probe, start);
    if (outcome == XO_WIFI_ABSENT) {
        line(XO_AMBER, "MODULE WIFI : ABSENT");
    } else {
        xo_console_color(XO_WHITE);
        xo_console_puts("MODULE WIFI : USB");
        xo_console_dec(probe.controller);
        xo_console_puts(" PORT ");
        xo_console_dec(probe.port + 1u);
        xo_console_putc('\n');
    }
    for (u32 i = 0; i < probe.messages; ++i) {
        xo_console_color(XO_WHITE);
        xo_console_puts(probe.message[i].sent ? "MODULE WIFI : ENVOI, " : "MODULE WIFI : RECU, ");
        xo_console_dec(probe.message[i].bytes);
        xo_console_puts(" OCTETS\n");
        bytes(probe.message[i].data, probe.message[i].bytes);
    }
    if (probe.state == XO_WIFI_BOOT_ROM)
        line(XO_GREEN, probe.started ? "MODULE WIFI : PROGRAMME D'AMORCE, PUIS MICROLOGICIEL LANCE"
                       : start ? "MODULE WIFI : PROGRAMME D'AMORCE"
                       : "MODULE WIFI : PROGRAMME D'AMORCE, MICROLOGICIEL NON LANCE");
    else if (probe.state == XO_WIFI_FIRMWARE)
        line(XO_GREEN, "MODULE WIFI : MICROLOGICIEL DEJA EN MARCHE");
    if (probe.initialised) {
        xo_console_color(probe.init_result ? XO_AMBER : XO_GREEN);
        xo_console_puts("MODULE WIFI : INITIALISATION, RESULTAT ");
        hex4(probe.init_result);
        xo_console_putc('\n');
    }
    switch (outcome) {
    case XO_WIFI_NO_PIPE:
        line(XO_AMBER, "MODULE WIFI : VOIE DE COMMANDE INTROUVABLE");
        break;
    case XO_WIFI_ACTIVATION:
        failure("MODULE WIFI : ECHEC ACTIVATION", probe.code);
        break;
    case XO_WIFI_SEND:
        failure("MODULE WIFI : ECHEC ENVOI", probe.code);
        break;
    case XO_WIFI_RECEIVE:
        failure("MODULE WIFI : ECHEC LECTURE", probe.code);
        break;
    case XO_WIFI_SILENT:
        line(XO_AMBER, "MODULE WIFI : QUESTION ENVOYEE, AUCUNE REPONSE");
        break;
    case XO_WIFI_UNEXPECTED:
        line(XO_AMBER, "MODULE WIFI : REPONSE NON RECONNUE");
        break;
    case XO_WIFI_NOT_STARTED:
        line(XO_AMBER, "MODULE WIFI : LANCEMENT DEMANDE, NON CONFIRME");
        break;
    case XO_WIFI_NO_INIT:
        line(XO_AMBER, "MODULE WIFI : PAS DE REPONSE A L'INITIALISATION");
        break;
    default:
        break;
    }
    xo_console_color(XO_WHITE);
    return outcome;
}
