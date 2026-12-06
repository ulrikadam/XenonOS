#ifndef XENONOS_LEFTOVER_H
#define XENONOS_LEFTOVER_H
#include "xenonos.h"

/* M113: what the loader (today XeLL) left, read only (kernel/leftover.c,
 * docs/DEMARRAGE-SANS-XELL.md). */
#define XO_LEFTOVER_SPEED_FULL 1u       /* libxenon's XENON_SPEED_FULL. */

struct xo_leftover {
    u32 speed;                          /* 0x20061188 & 7: libxenon's xenon_get_speed. */
    u32 hdd_config, hdd_timing, hdd_control;
    u32 dvd_config, dvd_timing, dvd_control;
    u32 gpio_enable, gpio_out, gpio_other;
    /* V1.11.0, the sound's lead: the audio controller's words libxenon or
     * Linux read (0xEA001600 + 0, 4, 8, 0x14, 0x18), and the bridge's line 12
     * (the sound's, 0xEA000040), as the console came; read only. */
    u32 sound[5], sound_line;
};
#define XO_LEFTOVER_SOUND_BASE 0xea001600u
extern const u32 xo_leftover_sound_places[5];

void xo_leftover_read(struct xo_leftover *out);
/* Bit 0: full speed; 1: the hard disk's controller as libxenon prepares it;
 * 2: the drive's; 3: the three outputs of the sound's reset raised. */
u32 xo_leftover_as_xell(const struct xo_leftover *in);

/* V1.11.0: the 1080's survey the small loader left at `at`, copied to
 * `out` if its mark and sum are right (1), else nothing (0). */
struct xo_survey;
u32 xo_survey_take(const volatile struct xo_survey *at, struct xo_survey *out);

#endif
