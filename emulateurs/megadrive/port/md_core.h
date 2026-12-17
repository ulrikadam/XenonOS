/* MD.XOA: what main.c (the program's XenonOS side) calls in md_glue.cpp (Mednafen's Mega Drive module). GPL-2.0. */
#ifndef MD_CORE_H
#define MD_CORE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* The game (its bytes stay main.c's; the module keeps its own copy); european: its file's name says so. */
int md_load(const uint8_t *rom, uint32_t size, int european);
int md_header_has(const uint8_t *rom, uint32_t size, char device);   /* The header's list of devices ('6'). */
int md_six_buttons(void);
int md_pal(void);                                   /* 1: 50 pictures a second (313 lines), 0: 60 (262). */
/* A pad's buttons, in the order of the module's descriptions: up 0, down 1, left 2, right 3, B 4, C 5, A 6,
 * START 7, Z 8, Y 9, X 10, MODE 11 (a three-button pad reads the first 8). */
void md_set_pad(unsigned player, uint32_t buttons);
/* One picture; the frames of its sound (made later: md_sound_take, md_sound_make). shown 0: its lines are not drawn
 * (a picture skipped); measured: the time of its parts added up (md_measures). */
uint32_t md_frame(int shown, int measured);
/* Its sound: md_sound_take names the picture done last (-1: none, or taken), md_sound_make makes its sound (it
 * calls no service: a task of XenonOS may run it while the next picture is computed), md_sound gives it (stereo,
 * 48 000 frames a second). */
int md_sound_take(void);
void md_sound_make(int which);
const int16_t *md_sound(uint32_t *frames);
void md_measures(uint32_t out[8]);                  /* 68000, Z80, VDP, its lines, YM2612, PSG, -, whole (ticks). */
/* The picture: words of 32 bits as the chip takes them (film_show), `pitch` words a row. */
const uint32_t *md_picture(uint32_t *w, uint32_t *h, uint32_t *pitch);
void md_reset(int power);
uint32_t md_state_size(void);
uint32_t md_state_save(uint8_t *out, uint32_t room);
int md_state_load(const uint8_t *in, uint32_t bytes);
uint32_t md_battery_size(void);                     /* The cartridge's memory (SRAM, EEPROM), 0 when none. */
void md_battery_read(uint8_t *out);
void md_battery_write(const uint8_t *in);
#ifdef __cplusplus
}
#endif
#endif
