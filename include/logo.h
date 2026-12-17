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

/* The start-up screen on the image `c` describes (V1.81.0, the small loader's: kernel/logo.c): with `whole`, the
 * dark everywhere; always xenon's filament, `done` steps of `steps` of its length (`label`: nothing since V1.81.0).
 * 0 when drawn; 1 when the image is too small (under 640 x 400: nothing drawn). */
#define XO_BOOT_LABEL_MOST 32u
/* V1.81.0: the loader's mark that its screen shows the whole filament, for the kernel (its animation then goes on
 * from it, at XO_BOOT_MARK_MS): the magic, the image's width and height. Beside the survey (include/xenos_init.h). */
#define XO_BOOT_MARK_BASE 0x010f0800u
#define XO_BOOT_MARK_MAGIC 0x584f4631u          /* "XOF1". */
#define XO_BOOT_MARK_MS 620u
u32 xo_boot_screen(const struct xo_video_config *c, volatile u32 *fb, u32 done, u32 steps, u32 whole,
                   const char *label);

#endif
