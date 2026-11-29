#include "usb.h"
#include "smc.h"

/* System management controller: message port at 0xea001080, as used by
 * libxenon drivers/xenon_smc/xenon_smc.c. Only the power-off message is
 * sent; it changes nothing that survives the power cycle it causes.
 */
#define SMC_DATA 0xea001080u
#define SMC_STATUS 0xea001084u
#define SMC_READY 4u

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
