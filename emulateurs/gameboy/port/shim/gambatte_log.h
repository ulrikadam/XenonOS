/* GB.XOA: in the place of libretro's gambatte_log.h (libretro's log, not kept): Gambatte's messages (the
 * cartridge's kind when a game is loaded) go nowhere. Written for XenonOS, GPL-2.0. */
#ifndef GB_GAMBATTE_LOG_H
#define GB_GAMBATTE_LOG_H
enum retro_log_level { RETRO_LOG_DEBUG = 0, RETRO_LOG_INFO, RETRO_LOG_WARN, RETRO_LOG_ERROR };
static inline void gambatte_log(enum retro_log_level, const char *, ...) {}
#endif
