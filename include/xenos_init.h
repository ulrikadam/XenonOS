#ifndef XENONOS_XENOS_INIT_H
#define XENONOS_XENOS_INIT_H
#include "xenonos.h"

/* M111: the screen set up by XenonOS itself, with libxenon's xenos_init
 * (kernel/xenos_init.c, docs/DEMARRAGE-SANS-XELL.md). A trial, started by a
 * button, and since M119 once at power-on: it writes the graphics chip's registers and
 * the general outputs, and talks to the ANA chip and the HDMI DDC through
 * the system controller, as XeLL does at every power-on. */
enum {
    XO_XENOS_OK,
    XO_XENOS_NO_ANSWER,     /* The controller did not answer the first questions: nothing written. */
    XO_XENOS_SD,            /* A standard-definition cable: its mode lives in the flash, never read. */
    XO_XENOS_FLASH,         /* A board whose kind libxenon reads from the flash's controller. */
    XO_XENOS_FAILED,        /* libxenon's set-up did not end with a mode. */
    XO_XENOS_TROUBLE,       /* Done, but a message refused, a wait cut, or an assertion false. */
    XO_XENOS_NOT_THIS,      /* V1.12.0: not the board and cable the 1080p's numbers come from. */
};

struct xo_xenos_report {
    u32 code, avpack, dve, bridge;
    u32 writes, messages, refused, stuck, failed, flash;
    u32 width, height;
    const char *mode;       /* The mode's name in libxenon's table, or 0. */
};

/* `pvr`: the processor's version register, read by the caller. */
u32 xo_xenos_trial(u32 pvr, struct xo_xenos_report *out);

/* M116: the sound of the HDMI switched on as libxenon's xenon_sound_init
 * does (its I2C writes if the monitor is HDMI, then the controller's 8D 01
 * 01), an HDMI cable only; never its general outputs. */
enum {
    XO_HDMI_SOUND_OK,
    XO_HDMI_SOUND_NO_ANSWER,    /* The controller did not answer, or refused. */
    XO_HDMI_SOUND_NOT_HDMI,     /* Another cable: nothing written. */
    XO_HDMI_SOUND_DVI,          /* The monitor is not HDMI: only the 8D message. */
    XO_HDMI_SOUND_TROUBLE,      /* A write refused, a message unanswered or a wait cut. */
};

struct xo_hdmi_sound_report {
    u32 code, avpack, dve, monitor, written, failed, messages;
};

u32 xo_hdmi_sound_trial(struct xo_hdmi_sound_report *out);

/* V1.11.0 (the user's decision of 6 December 2026, "oui on fait ça"): the
 * 1080's survey. The settings the console comes with (the Microsoft
 * dashboard's), READ by the small loader before it prepares the screen and
 * left for the kernel at XO_SURVEY_BASE: the ANA chip's registers libxenon
 * writes or reads (xenos_init_ana_new), through libxenon's own read
 * (xenon_smc_ana_read), and the graphics chip's registers libxenon's mode
 * setting writes (xenos_set_mode and its two phases). Nothing is written to
 * either chip. The places: xo_survey_ana_places, xo_survey_gpu_places. */
#define XO_SURVEY_BASE 0x010f0000u              /* Above the loader (arch/powerpc/loader.ld), read first by the kernel. */
#define XO_SURVEY_MAGIC 0x52454c31u             /* "REL1". */
#define XO_SURVEY_ANA 98u
#define XO_SURVEY_GPU 85u
struct xo_survey {
    u32 magic, sum, ana_failed;
    u32 entry[10];                              /* The screen at the entry (struct xo_video_snapshot). */
    u32 ana[XO_SURVEY_ANA];
    u32 gpu[XO_SURVEY_GPU];
};
extern const u8 xo_survey_ana_places[XO_SURVEY_ANA];
extern const unsigned short xo_survey_gpu_places[XO_SURVEY_GPU];
void xo_xenos_survey(struct xo_survey *out, const u32 *entry);
u32 xo_survey_sum(const struct xo_survey *s);   /* Over everything after `sum`. */

#ifndef XO_IN_LOADER
/* V1.12.0: the screen in 1080p as this console's dashboard sets it (kernel/xenos_init.c). */
u32 xo_xenos_hd(u32 pvr, struct xo_xenos_report *out);
/* V1.57.0: while on, libxenon's readings of the screen's EDID are given the last good one again, without asking
 * the screen (the power-on's 1080p, which read it twice more, 3 s each); how many times it was. The kernel's only. */
void xo_xenos_edid_again(u32 on);
u32 xo_xenos_edid_given_again(void);

/* V1.62.0 (lot 6): the EDID's last reading for the HDMI sound: its passes (1 when all went well), and whether a
 * byte's budget ended it. An HDMI cable without an EDID: blind, until the probe (the EDID's first two bytes, 27
 * of libxenon's messages) says a screen answers; then the sound's trial again. */
void xo_xenos_edid_cost(u32 *passes, u32 *cut);
u32 xo_hdmi_sound_blind(void);
u32 xo_hdmi_screen_probe(void);

/* V1.10.0: the EDID read last, as libxenon left it (0: none); `bytes` its room. */
const u8 *xo_xenos_edid(u32 *bytes);
#endif

#endif
