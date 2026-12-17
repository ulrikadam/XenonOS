/* GB.XOA: what main.c calls of Gambatte (gb_glue.cpp), in C. Written for XenonOS, GPL-2.0. */
#ifndef GB_CORE_H
#define GB_CORE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* The game (copied by the core; its byte 0x147 may be changed, gb_glue.cpp): 0 when it plays, else the core's
 * refusal (a cartridge it does not know). */
int gb_load(uint8_t *rom, uint32_t size);
int gb_is_cgb(void);                    /* 1 played as a Game Boy Color game, 0 as a Game Boy one. */
/* The buttons (gambatte::InputGetter's: A 1, B 2, SELECT 4, START 8, RIGHT 16, LEFT 32, UP 64, DOWN 128). */
void gb_set_pad(uint32_t buttons);
/* Runs the machine up to its next picture, or a picture's time when its screen is off; *pictured says whether a
 * picture was made. Returns the machine's sound samples emulated (2 097 152 a second, 35 112 a picture): the time
 * that went by. */
uint32_t gb_frame(int *pictured);
/* The last picture: 160 x 144 words 0x00RRGGBB, 160 a row. */
const uint32_t *gb_picture(void);
/* The sound made by the last gb_frame, at 48 000 frames a second, stereo. */
const int16_t *gb_sound(uint32_t *frames);
/* The machine's state (the game kept), and the cartridge's memory with its clock (kept for each game). */
uint32_t gb_state_size(void);
uint32_t gb_state_save(void *out, uint32_t room);
int gb_state_load(const void *in, uint32_t bytes);
uint32_t gb_battery_size(void);
void gb_battery_read(void *out);
void gb_battery_write(const void *in);
void gb_reset(void);
#ifdef __cplusplus
}
#endif
#endif
