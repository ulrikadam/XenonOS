#include "usb.h"
#include "smc.h"

/* System management controller: message port at 0xea001080, as used by
 * libxenon drivers/xenon_smc/xenon_smc.c. Four messages are sent: power
 * off, which changes nothing that survives the power cycle it causes, and
 * three questions that change nothing at all: the sensors (0x07), the
 * video cable (0x0f) and the clock (0x04). No message that sets a fan
 * speed, a light, a voltage or the clock is ever sent. What the controller
 * says by itself (buttons, remote control, tray) is read and kept.
 *
 * Since M111 (the user's decision), and only while the screen's trial runs
 * (kernel/xenos_init.c, xo_smc_bridge_gate): message 0x11, the controller's
 * I2C bridge to the ANA chip and the HDMI DDC, with the sub-commands
 * libxenon's xenon_smc.c sends (0x10/0x11 read, 0x20/0x21 and 0x60 write,
 * 0x03/0x05 the DDC's lock), as XeLL does at every power-on. Since M116,
 * during the same kind of trial: 8D 01 01, the sound switch.
 *
 * Since M129 (the user's request, 5 December 2026: "un réglage des led
 * avant"): the front's lights, with libxenon's two messages and their
 * layout, from Réglages › Avancé only: 0x99 (xenon_smc_set_led: whether
 * the kernel overrides the controller, then which of the four lights; XeLL
 * sends 99 00 00 at every power-on, Linux 99 01 63 for its logo) and 0x8C
 * (xenon_smc_set_power_led: override, plus 2 when the light is off, then
 * the start animation, 0 here; XeLL sends 8C 01 00). Still no fan, voltage,
 * speed or clock message.
 */
#define SMC_DATA 0xea001080u
#define SMC_STATUS 0xea001084u
#define SMC_READY 4u
#define SMC_IN_DATA 0xea001090u
#define SMC_IN_STATUS 0xea001094u

static u32 word(const u8 *bytes) {
    /* The four bytes must reach the port in memory order. */
    return bytes[0] | ((u32)bytes[1] << 8) | ((u32)bytes[2] << 16) | ((u32)bytes[3] << 24);
}

#ifndef XO_IN_LOADER                   /* The kernel's only; the loader stays as it is (M118). */
/* V1.63.1 (the journal of 15 December 2026, 19 h: 1 916 messages in 2.1 s; their answers came after 1 or 2
 * eighths of a millisecond for a quarter of them, 5 to 7 for the others: 1.2 s in all; the rest is not the
 * answers'). A message is sent once the controller says it is ready for one, and this was looked at once a
 * millisecond: now that the answer is taken sooner, the controller may still be at the one before. Looked at
 * every eighth of a millisecond here too, a hundred milliseconds at most as before; the journal says how many
 * eighths were waited (xo_smc_send_waited). */
static u32 send_waited;
u32 xo_smc_send_waited(void) { return send_waited; }
#endif

/* Returns 0 when the message was handed to the controller, 1 when the
 * controller never became ready (nothing is written in that case). */
static u32 send(const u8 message[16]) {
#ifndef XO_IN_LOADER
    for (u32 eighths = 0; !(xo_mmio_read32le(SMC_STATUS) & SMC_READY); ++eighths) {
        if (eighths >= 800u) return 1;
        xo_delay_eighth();
        send_waited++;
    }
#else
    for (u32 ms = 0; !(xo_mmio_read32le(SMC_STATUS) & SMC_READY); ++ms) {
        if (ms >= 100u) return 1;
        xo_delay_ms(1);
    }
#endif
    xo_mmio_write32le(SMC_STATUS, SMC_READY);
    for (u32 i = 0; i < 16u; i += 4u) xo_mmio_write32le(SMC_DATA, word(message + i));
    xo_mmio_write32le(SMC_STATUS, 0);
    return 0;
}

u32 xo_smc_power_off(void) {
    static const u8 message[16] = {0x82, 0x01};
    return send(message);
}

#ifndef XO_IN_LOADER                   /* M129: the kernel's only; the loader stays as it is (M118). */
/* M129: the four lights (libxenon's xenon_smc_set_led). 0: sent; 1: not ready. */
u32 xo_smc_set_led(u32 override, u32 lights) {
    u8 message[16];
    for (u32 i = 0; i < 16u; ++i) message[i] = 0;
    message[0] = 0x99;
    message[1] = override ? 1u : 0u;
    message[2] = (u8)lights;
    return send(message);
}

/* M129: the light in the middle (libxenon's xenon_smc_set_power_led, the
 * start animation 0). 0: sent; 1: not ready. */
u32 xo_smc_set_power_led(u32 override, u32 on) {
    u8 message[16];
    for (u32 i = 0; i < 16u; ++i) message[i] = 0;
    message[0] = 0x8c;
    message[1] = (u8)((override ? 1u : 0u) | (on ? 0u : 2u));
    return send(message);
}
#endif

/* One message from the controller, if one is waiting. */
static u32 receive(u8 message[16]) {
    if (!(xo_mmio_read32le(SMC_IN_STATUS) & SMC_READY)) return 0;
    xo_mmio_write32le(SMC_IN_STATUS, SMC_READY);
    for (u32 i = 0; i < 16u; i += 4u) {
        u32 value = xo_mmio_read32le(SMC_IN_DATA);
        message[i] = (u8)value;
        message[i + 1u] = (u8)(value >> 8);
        message[i + 2u] = (u8)(value >> 16);
        message[i + 3u] = (u8)(value >> 24);
    }
    xo_mmio_write32le(SMC_IN_STATUS, 0);
    return 1;
}

/* ---- what the controller says by itself ---- */
#define EVENTS 16u
static struct {
    u8 code, first, second;
} events[EVENTS];
static u32 event_head, event_count, event_lost;

static void keep(const u8 message[16]) {
    if (message[0] != 0x83u) return;            /* A late answer to an old question: nobody waits for it. */
    if (event_count == EVENTS) {
        event_lost++;
        return;
    }
    u32 at = (event_head + event_count) % EVENTS;
    events[at].code = message[1];
    events[at].first = message[2];
    events[at].second = message[3];
    event_count++;
}

u32 xo_smc_poll(void) {
    u8 message[16];
    u32 taken = 0;
    for (; taken < 4u && receive(message); ++taken) keep(message);
    return taken;
}

u32 xo_smc_event(struct xo_smc_event *out) {
    if (!out || !event_count) return 0;
    u32 code = events[event_head].code;
    out->code = code;
    out->first = events[event_head].first;
    out->second = events[event_head].second;
    /* The kinds libxenon knows (xenon_smc_handle_bulk). */
    out->kind = (code == 0x11u || code == 0x20u) ? XO_SMC_POWER
              : code == 0x23u ? XO_SMC_REMOTE
              : (code >= 0x60u && code <= 0x65u) ? XO_SMC_TRAY : XO_SMC_OTHER;
    event_head = (event_head + 1u) % EVENTS;
    event_count--;
    return 1;
}

u32 xo_smc_events_lost(void) { return event_lost; }

#ifndef XO_IN_LOADER                   /* The kernel's only; the loader stays as it is (M118). */
/* V1.62.0 (lot 6; the journal of 15 December 2026: 3 103 messages for the screen's EDID at power-on, 3.7 s, a
 * little over a millisecond each): the answer was looked for once, then once after each wait of a millisecond,
 * so no message took less than one. libxenon waits for none (xenon_smc_receive_response reads the port again
 * at once, until the answer is there): here too now, ASK_SOON readings of the port before the first wait; then
 * as before, the hundred waits of a millisecond. Readings of the port's state only: no message new, none
 * changed.
 *
 * V1.62.1 (the journal of the trial of V1.62.0, 15 December 2026, 18 h 12: 1 816 messages in 2.8 s, 1.56 ms
 * each, and 13 in 21 ms; not one wait of a millisecond): asked without a pause, the controller itself answers
 * more slowly than when it was looked at once a millisecond (3 089 messages in 3.5 s then: under a millisecond
 * each). So the port is read again every eighth of a millisecond (xo_delay_eighth, on the time base: nothing
 * of the controller is touched meanwhile), eight of them counted as one of the hundred milliseconds as before.
 * The journal says after how many eighths the answers came (xo_smc_ask_spread: 0 to 8, then later), to set
 * this right from what the console says. */
#define ASK_EIGHTHS 8u
static u32 ask_waited, ask_after[ASK_EIGHTHS + 2u];
u32 xo_smc_ask_waited(void) { return ask_waited; }
void xo_smc_ask_spread(u32 out[ASK_EIGHTHS + 2u]) {
    for (u32 i = 0; i < ASK_EIGHTHS + 2u; ++i) out[i] = ask_after[i];
}
#endif

/* Sends a message and waits for the answer that starts with the same
 * number. 0: answered; 1: the controller is not ready; 2: no answer. */
static u32 ask_message(const u8 query[16], u8 message[16]) {
    /* Older messages (a button, the remote control) are not the answer:
     * they are kept for whoever listens. */
    for (u32 i = 0; i < 8u && receive(message); ++i) keep(message);
    if (send(query)) return 1;
#ifndef XO_IN_LOADER
    u32 eighths = 0;
#endif
    for (u32 ms = 0, others = 0; ms < 100u && others < 16u;) {
        if (!receive(message)) {
#ifndef XO_IN_LOADER
            xo_delay_eighth();                  /* V1.62.1: an eighth of a millisecond, then read again. */
            if (++eighths % ASK_EIGHTHS) continue;
            ask_waited++;
#else
            xo_delay_ms(1);
#endif
            ms++;
            continue;
        }
        if (message[0] == query[0]) {
#ifndef XO_IN_LOADER
            ask_after[eighths <= ASK_EIGHTHS ? eighths : ASK_EIGHTHS + 1u]++;
#endif
            return 0;
        }
        keep(message);
        others++;
    }
    return 2;
}

/* A question: its number alone. */
static u32 ask(u8 number, u8 message[16]) {
    u8 query[16];
    for (u32 i = 0; i < 16u; ++i) query[i] = 0;
    query[0] = number;
    return ask_message(query, message);
}

/* ---- M111: the I2C bridge, while the screen or the HDMI sound is prepared only */
static u32 bridge_open;

void xo_smc_bridge_gate(u32 open) { bridge_open = open != 0u; }

static u32 bridge_allowed(const u8 query[16]) {
    if (query[0] == 0x0fu) return 1;            /* The video cable: a question asked anyway. */
    if (query[0] != 0x11u || !bridge_open) return 0;
    switch (query[1]) {
    case 0x10u: case 0x11u:                     /* Read: the ANA chip, an I2C register. */
    case 0x20u: case 0x21u: case 0x60u:         /* Write: an I2C register, the ANA chip. */
    case 0x03u: case 0x05u:                     /* The DDC: locked, let go. */
        return 1;
    default:
        return 0;
    }
}

u32 xo_smc_bridge(const u8 query[16], u8 answer[16]) {
    if (!query || !answer || !bridge_allowed(query)) return 4;
    return ask_message(query, answer);
}

/* M116 (the user's decision): the controller's sound switch, as libxenon's
 * xenon_sound_init sends it (no answer awaited), only while a trial holds
 * the gate open. 0: sent; 1: not ready; 4: refused. */
u32 xo_smc_sound_on(void) {
    static const u8 message[16] = {0x8d, 0x01, 0x01};
    if (!bridge_open) return 4;
    return send(message);
}

u32 xo_smc_sensors(u32 degrees[4]) {
    u8 message[16];
    u32 code = ask(0x07, message);
    if (code) return code;
    /* Four values of 1/256 degree, low byte first. */
    for (u32 i = 0; i < 4u; ++i) {
        u32 value = message[1u + 2u * i] | ((u32)message[2u + 2u * i] << 8);
        degrees[i] = value >> 8;
        if (value == 0 || degrees[i] > 150u) return 3;
    }
    return 0;
}

u32 xo_smc_cable(u32 *code) {
    u8 message[16];
    if (!code) return 2;
    u32 problem = ask(0x0f, message);
    if (!problem) *code = message[1];
    return problem;
}

u32 xo_smc_clock(u32 *seconds, u32 *milliseconds) {
    u8 message[16];
    if (!seconds || !milliseconds) return 2;
    u32 code = ask(0x04, message);
    if (code) return code;
    /* Five bytes of milliseconds, low byte first (libxenon, gettimeofday).
     * Divided by 1000 without 64-bit arithmetic: 2^32 = 4294967 * 1000 + 296. */
    u32 low = message[1] | ((u32)message[2] << 8) | ((u32)message[3] << 16) | ((u32)message[4] << 24);
    u32 high = message[5];
    u32 rest = high * 296u + low % 1000u;
    *seconds = high * 4294967u + low / 1000u + rest / 1000u;
    *milliseconds = rest % 1000u;
    return 0;
}

void xo_date_from_seconds(u32 seconds, struct xo_date *out) {
    if (!out) return;
    u32 days = seconds / 86400u, left = seconds % 86400u;
    out->hour = left / 3600u;
    out->minute = left % 3600u / 60u;
    out->second = left % 60u;
    out->weekday = (days + 4u) % 7u;            /* 1 January 1970 was a Thursday. */
    /* Days to a date, in whole numbers: years are counted from 1 March so
     * that the leap day comes last. */
    u32 z = days + 719468u, era = z / 146097u, day_of_era = z - era * 146097u;
    u32 year_of_era = (day_of_era - day_of_era / 1460u + day_of_era / 36524u - day_of_era / 146096u) / 365u;
    u32 day_of_year = day_of_era - (365u * year_of_era + year_of_era / 4u - year_of_era / 100u);
    u32 shifted = (5u * day_of_year + 2u) / 153u;
    out->day = day_of_year - (153u * shifted + 2u) / 5u + 1u;
    out->month = shifted < 10u ? shifted + 3u : shifted - 9u;
    out->year = year_of_era + era * 400u + (out->month <= 2u ? 1u : 0u);
}
