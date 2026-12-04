#include "usb.h"
#include "smc.h"

/* System management controller: message port at 0xea001080, as used by
 * libxenon drivers/xenon_smc/xenon_smc.c. Four messages are sent: power
 * off, which changes nothing that survives the power cycle it causes, and
 * three questions that change nothing at all: the sensors (0x07), the
 * video cable (0x0f) and the clock (0x04). No message that sets a fan
 * speed, a light, a voltage or the clock is ever sent. What the controller
 * says by itself (buttons, remote control, tray) is read and kept.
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

/* Returns 0 when the message was handed to the controller, 1 when the
 * controller never became ready (nothing is written in that case). */
static u32 send(const u8 message[16]) {
    for (u32 ms = 0; !(xo_mmio_read32le(SMC_STATUS) & SMC_READY); ++ms) {
        if (ms >= 100u) return 1;
        xo_delay_ms(1);
    }
    xo_mmio_write32le(SMC_STATUS, SMC_READY);
    for (u32 i = 0; i < 16u; i += 4u) xo_mmio_write32le(SMC_DATA, word(message + i));
    xo_mmio_write32le(SMC_STATUS, 0);
    return 0;
}

u32 xo_smc_power_off(void) {
    static const u8 message[16] = {0x82, 0x01};
    return send(message);
}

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

/* Sends a question and waits for the answer that starts with the same
 * number. 0: answered; 1: the controller is not ready; 2: no answer. */
static u32 ask(u8 number, u8 message[16]) {
    u8 query[16];
    for (u32 i = 0; i < 16u; ++i) query[i] = 0;
    query[0] = number;
    /* Older messages (a button, the remote control) are not the answer:
     * they are kept for whoever listens. */
    for (u32 i = 0; i < 8u && receive(message); ++i) keep(message);
    if (send(query)) return 1;
    for (u32 ms = 0, others = 0; ms < 100u && others < 16u;) {
        if (!receive(message)) {
            xo_delay_ms(1);
            ms++;
            continue;
        }
        if (message[0] == number) return 0;
        keep(message);
        others++;
    }
    return 2;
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
