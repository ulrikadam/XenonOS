#include "usb.h"
#include "smc.h"

/* System management controller: message port at 0xea001080, as used by
 * libxenon drivers/xenon_smc/xenon_smc.c. Two messages are sent: power
 * off, which changes nothing that survives the power cycle it causes, and
 * the sensor query (0x07), which changes nothing at all. No message that
 * sets a fan speed, a light or a voltage is ever sent.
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

u32 xo_smc_sensors(u32 degrees[4]) {
    static const u8 query[16] = {0x07};
    u8 message[16];
    /* Older messages (a button, the remote control) are not the answer. */
    for (u32 i = 0; i < 8u && receive(message); ++i) {}
    if (send(query)) return 1;
    for (u32 ms = 0, others = 0; ms < 100u && others < 16u;) {
        if (!receive(message)) {
            xo_delay_ms(1);
            ms++;
            continue;
        }
        if (message[0] != 0x07) { others++; continue; }
        /* Four values of 1/256 degree, low byte first. */
        for (u32 i = 0; i < 4u; ++i) {
            u32 value = message[1u + 2u * i] | ((u32)message[2u + 2u * i] << 8);
            degrees[i] = value >> 8;
            if (value == 0 || degrees[i] > 150u) return 3;
        }
        return 0;
    }
    return 2;
}
