#ifndef XENONOS_BOOTANIM_H
#define XENONOS_BOOTANIM_H
#include "xenonos.h"
#include "video.h"

/* V1.55.0 (the user's "au démarrage on n'exploite pas le plein potentiel de la Xbox 360", then "Oui, étape 1";
 * docs/DEMARRAGE-ANIME.md): the start-up screen alive: kernel/main.c has a helper thread draw it about thirty times
 * a second, so that it never stops while thread 0 waits for a device. Drawing only, on the image's memory.
 *
 * V1.77.0 (the user's "le démarrage animé", of the draft "Arc" they chose): its own start-up, XenonOS's: on the
 * dark, a filament of light grows from the middle and flares; the lines of xenon's light rise from it, the nearest
 * first, then come down to a mark; under it the name appears in the large light letters, its letters coming
 * together; then what the start-up is doing, in small letters, and a fine line that fills as the steps go, a light
 * running along it. Xenon's own light, drawn in shapes: nobody's animation. The loader's screen (kernel/logo.c)
 * is not this one and does not change. */
#define XO_BOOT_ANIM_BAR 240u               /* The line of the steps: its length, in 720ths of the image's height. */
#define XO_BOOT_ANIM_LABEL 32u              /* The words' letters at most. */
struct xo_boot_anim {
    volatile u32 done, steps;               /* Given by thread 0. */
    const char *volatile label;
    u32 *scratch;                           /* V1.77.0: where an image is made before it is shown, `scratch_words` */
    u32 scratch_words;                      /* words of it; none: drawn straight on the screen. */
    /* The drawing's own. */
    u32 shown;                              /* The line's points done, x 256. */
    u32 last_ms, started;
};
/* One image at `time_ms` (from the animation's start); `whole`: the dark everywhere first (and always the first
 * time). 1 when the image is too small (nothing drawn). */
u32 xo_boot_anim_frame(const struct xo_video_config *c, volatile u32 *fb, struct xo_boot_anim *a, u32 time_ms, u32 whole);
/* V1.81.0 (the user's "l'écran d'extinction avec une petite animation"): the power-off's farewell, `ms` after it
 * began: the start-up's animation backwards and faster, from the name over its mark ("À bientôt" under it, going)
 * to xenon's lines going down into the filament, and the filament going out into the middle. XO_BOOT_FAREWELL_MS
 * long; 1 once it is over (the dark only), else 0 (2: the image too small, nothing drawn). */
#define XO_BOOT_FAREWELL_MS 1500u
u32 xo_boot_anim_farewell(const struct xo_video_config *c, volatile u32 *fb, struct xo_boot_anim *a, u32 ms);

#endif
