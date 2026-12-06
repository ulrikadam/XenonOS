#include "leftover.h"
#include "xenos_init.h"
#include "cpu.h"
#include "usb.h"

/* M113 (the user's decision, 4 December 2026, "Oui, écris M113"): what the
 * loader left, read once at power-on and written to the journal, nothing
 * written anywhere (docs/DEMARRAGE-SANS-XELL.md). Today the loader is
 * XeLL: these are the model the next steps redo. The day XenonOS starts
 * without it, the same lines will say what the dashboard left.
 *
 * Only places libxenon itself reads:
 *  - the processor's speed, xenon_get_speed (drivers/xenon_soc/xenon_power.c):
 *    the register 64 bits wide at 0x20061188 (0x200_0006_1188), its 3 low
 *    bits;
 *  - the hard disk's and the drive's controllers, as xenon_ata_init and
 *    xenon_atapi_init (drivers/diskio/ata.c) set them: two configuration
 *    words of each (0xD0110060, 0xD0110080; 0xD0108060, 0xD0108080) and
 *    the word whose 4 low bits they clear (0xEA001318, 0xEA001218);
 *  - the three general outputs xenon_sound_init (drivers/xenon_sound/
 *    sound.c) changes through xenon_gpio_control: 0xEA001020, 0xEA001034,
 *    0xEA001038, bit 0x1000 of each.
 * The system controller's own registers are not read here: reading some of
 * them takes what they hold. */
void xo_leftover_read(struct xo_leftover *out) {
    if (!out) return;
    out->speed = xo_mmio_read64be_low(0x00061188u) & 7u;
    out->hdd_config = xo_mmio_read32le(0xd0110060u);
    out->hdd_timing = xo_mmio_read32le(0xd0110080u);
    out->hdd_control = xo_mmio_read32le(0xea001318u);
    out->dvd_config = xo_mmio_read32le(0xd0108060u);
    out->dvd_timing = xo_mmio_read32le(0xd0108080u);
    out->dvd_control = xo_mmio_read32le(0xea001218u);
    out->gpio_enable = xo_mmio_read32le(0xea001020u);
    out->gpio_out = xo_mmio_read32le(0xea001034u);
    out->gpio_other = xo_mmio_read32le(0xea001038u);
    for (u32 i = 0; i < 5u; ++i) out->sound[i] = xo_mmio_read32le(XO_LEFTOVER_SOUND_BASE + xo_leftover_sound_places[i]);
    out->sound_line = xo_mmio_read32le(0xea000040u);
}

const u32 xo_leftover_sound_places[5] = {0x00u, 0x04u, 0x08u, 0x14u, 0x18u};

u32 xo_survey_take(const volatile struct xo_survey *at, struct xo_survey *out) {
    if (!at || !out || at->magic != XO_SURVEY_MAGIC) return 0;
    const volatile u32 *from = (const volatile u32 *)at;
    u32 *to = (u32 *)out;
    for (u32 i = 0; i < (u32)(sizeof(*out) / 4u); ++i) to[i] = from[i];
    if (out->magic != XO_SURVEY_MAGIC || xo_survey_sum(out) != out->sum) {
        out->magic = 0;
        return 0;
    }
    return 1;
}

/* What XeLL leaves, from libxenon's own values: 1 where the word is as
 * libxenon set it. */
u32 xo_leftover_as_xell(const struct xo_leftover *in) {
    if (!in) return 0;
    u32 seen = 0;
    if (in->speed == XO_LEFTOVER_SPEED_FULL) seen |= 1u;
    if (in->hdd_config == 0x00112400u && in->hdd_timing == 0x407231beu && !(in->hdd_control & 0xfu)) seen |= 2u;
    if (in->dvd_config == 0x00112400u && in->dvd_timing == 0x407231beu && !(in->dvd_control & 0xfu)) seen |= 4u;
    if ((in->gpio_enable & 0x1000u) && (in->gpio_out & 0x1000u) && (in->gpio_other & 0x1000u)) seen |= 8u;
    return seen;
}
