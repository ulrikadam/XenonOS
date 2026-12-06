#ifndef XENONOS_LOGO_H
#define XENONOS_LOGO_H
#include "xenonos.h"
#include "video.h"

/* M122: XenonOS's logo, a tile of the periodic table (xenon, element 54),
 * and the start-up screen that shows it (kernel/logo.c). The tile's shapes
 * are drawn on the PC (scripts/make_logo.py, kernel/logo_data.c, never
 * edited by hand); its small texts are the kernel's own font. */
#define XO_LOGO_SIZE 216u
#define XO_BOOT_BAR_WIDTH 240u
#define XO_BOOT_BAR_HEIGHT 8u

extern const u32 xo_logo_colors, xo_logo_run_bytes;
extern const u32 xo_logo_palette[];
extern const u8 xo_logo_runs[];

/* The start-up screen on the image `c` describes: with `whole`, the
 * background, the logo and `label` under the bar (32 characters at most:
 * "CHARGEMENT" for the loader, "DEMARRAGE" for the kernel, M123); always
 * the bar, `done` steps of `steps`. 0 when drawn; 1 when the image is too
 * small (nothing drawn). */
#define XO_BOOT_LABEL_MOST 32u
u32 xo_boot_screen(const struct xo_video_config *c, volatile u32 *fb, u32 done, u32 steps, u32 whole,
                   const char *label);

#endif
