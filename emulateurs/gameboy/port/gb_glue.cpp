/* GB.XOA: Gambatte (libretro's fork, Sindre Aamas: GPL-2.0) as main.c sees it (gb_core.h): the game loaded, a
 * picture's run, the sound brought to 48 000 frames a second, the pad, the state and the cartridge's memory. In the
 * place of libretro's front end (libretro.cpp, not kept), with its default settings: a Game Boy Color game in its
 * colours, corrected as the Game Boy Color's screen showed them; a Game Boy game in the colours the Game Boy Color
 * gives it (its title in the console's own list, else its "dark green"), as on that console. Written for XenonOS,
 * GPL-2.0. */
#include <stdint.h>
#include <string.h>
#include "gambatte.h"
#include "gb_core.h"
#include "port.h"

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-variable"
#pragma clang diagnostic ignored "-Wunused-const-variable"
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#include "gbcpalettes.h"
#pragma clang diagnostic pop

namespace {

/* The machine's sound: 35 112 stereo samples a picture (2 097 152 a second); runFor may go 2 064 past what it is
 * asked (gambatte.h), and stops at the end of its buffer. */
enum { SAMPLES_PER_PICTURE = 35112, SOUND_ROOM = SAMPLES_PER_PICTURE + 2064 + 64, NATIVE_HZ = 2097152,
       OUT_HZ = 48000, OUT_ROOM = 2048, RISE = 24000 };

struct Pad : public gambatte::InputGetter {
    unsigned buttons;
    Pad() : buttons(0) {}
    unsigned operator()() { return buttons; }
};

gambatte::GB *gb;
Pad *pad;
uint32_t picture[160 * 144];
uint32_t native[SOUND_ROOM];
int16_t out[OUT_ROOM * 2];
uint32_t out_frames;

/* From 2 097 152 to 48 000 frames a second: each frame out is the mean of the machine's samples in its time (about
 * 43.7), then a first-order high-pass at about 20 Hz (the Game Boy's channels sit below zero when silent). */
struct Resampler {
    int32_t sum_l, sum_r;
    uint32_t count, phase;
    int32_t last_in_l, last_in_r, last_out_l, last_out_r;      /* The high-pass, in 1/256 for its output. */
    uint32_t primed;                    /* Its first input taken as the one before (no click at the start). */
    uint32_t rising;                    /* Frames out since the game began: the sound rises over the first 24 000. */
} rs;

int16_t clip(int32_t v) { return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }

void resample(const uint32_t *in, unsigned samples) {
    const int16_t *s = (const int16_t *)in;    /* Each stereo sample: left then right, as the machine's own words. */
    for (unsigned i = 0; i < samples; i++) {
        rs.sum_l += s[2 * i];
        rs.sum_r += s[2 * i + 1];
        rs.count++;
        rs.phase += OUT_HZ;
        if (rs.phase < (uint32_t)NATIVE_HZ) continue;
        rs.phase -= NATIVE_HZ;
        int32_t l = rs.sum_l / (int32_t)rs.count, r = rs.sum_r / (int32_t)rs.count;
        rs.sum_l = rs.sum_r = 0;
        rs.count = 0;
        if (!rs.primed) {
            rs.last_in_l = l;
            rs.last_in_r = r;
            rs.primed = 1;
        }
        /* y = x - x' + 0.9974 y' (R = 1 - 2 pi 20 / 48000), y kept in 1/256. */
        int32_t yl = ((l - rs.last_in_l) << 8) + (int32_t)(((int64_t)rs.last_out_l * 65365) >> 16);
        int32_t yr = ((r - rs.last_in_r) << 8) + (int32_t)(((int64_t)rs.last_out_r * 65365) >> 16);
        rs.last_in_l = l;
        rs.last_in_r = r;
        rs.last_out_l = yl;
        rs.last_out_r = yr;
        int32_t ol = yl >> 8, or_ = yr >> 8;
        /* The first half second rises from silence: a game that sets its sound up at the start (the console's
         * channels switched off from the state its boot program left) would otherwise begin with a click. */
        if (rs.rising < (uint32_t)RISE) {
            ol = (int32_t)((int64_t)ol * (int32_t)rs.rising / RISE);
            or_ = (int32_t)((int64_t)or_ * (int32_t)rs.rising / RISE);
            rs.rising++;
        }
        if (out_frames < (uint32_t)OUT_ROOM) {
            out[2 * out_frames] = clip(ol);
            out[2 * out_frames + 1] = clip(or_);
            out_frames++;
        }
    }
}

/* A Game Boy game's colours: those the Game Boy Color gives it (its title, 16 bytes at 0x134, in the console's own
 * list), else the console's own default, "dark green" (libretro's "GBC" colourisation). */
void colour_dmg(const uint8_t *rom) {
    char title[17];
    memcpy(title, rom + 0x134, 16);
    title[16] = 0;                              /* Read up to its first zero, as libretro's strncpy. */
    const unsigned short *palette = findGbcTitlePal(title);
    if (!palette) palette = findGbcDirPal("GBC - Dark Green");
    if (!palette) return;
    gb->setColorCorrection(true);
    for (unsigned p = 0; p < 3; ++p)
        for (unsigned c = 0; c < 4; ++c) gb->setDmgPaletteColor(p, c, gb->gbcToRgb32(palette[p * 4 + c]));
}

/* The kinds of cartridge Nintendo's own headers give (Pan Docs), whether the core plays them or not. */
bool known_kind(uint8_t kind) {
    static const uint8_t kinds[] = {0x00, 0x01, 0x02, 0x03, 0x05, 0x06, 0x08, 0x09, 0x0B, 0x0C, 0x0D, 0x0F, 0x10,
                                    0x11, 0x12, 0x13, 0x15, 0x16, 0x17, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x20,
                                    0x22, 0xFC, 0xFD, 0xFE, 0xFF};
    for (unsigned i = 0; i < sizeof(kinds); i++)
        if (kinds[i] == kind) return true;
    return false;
}

}  // namespace

/* Mbc5's rumble (cartridge.cpp): the pad does not shake. */
void cartridge_set_rumble(unsigned active) { (void)active; }

extern "C" {

int gb_load(uint8_t *rom, uint32_t size) {
    if (size < 0x150u) return -1;
    if (!gb) {
        gb = new gambatte::GB;
        pad = new Pad;
        gb->setInputGetter(pad);
    }
    int failed = gb->load(rom, size, 0);
    /* A cartridge's kind (its byte 0x147) that no Nintendo cartridge has: the core refuses it. Games made without
     * Nintendo's licence say so (0x97, 0x99 on the key) on a chip that works as the MBC1: loaded again as one (with
     * its memory and battery when the header gives it memory). On the PC, 12 of the key's 13 such games play so (3
     * as an MBC5). */
    if (failed && !known_kind(rom[0x147])) {
        rom[0x147] = rom[0x149] ? 0x03 : 0x01;
        failed = gb->load(rom, size, 0);
    }
    if (failed) return failed;
    if (!gb->isCgb()) colour_dmg(rom);
    else gb->setColorCorrection(true);
    memset(&rs, 0, sizeof(rs));
    return 0;
}

int gb_is_cgb(void) { return gb && gb->isCgb() ? 1 : 0; }

void gb_set_pad(uint32_t buttons) {
    if (pad) pad->buttons = buttons;
}

uint32_t gb_frame(int *pictured) {
    uint32_t total = 0;
    out_frames = 0;
    *pictured = 0;
    while (total < (uint32_t)SAMPLES_PER_PICTURE) {
        unsigned samples = SAMPLES_PER_PICTURE - total;
        long at = gb->runFor(picture, 160, native, SOUND_ROOM, samples);
        resample(native, samples);
        total += samples;
        if (at >= 0) {
            *pictured = 1;
            break;
        }
        if (!samples) break;                    /* Nothing more came: never loops for ever. */
    }
    return total;
}

const uint32_t *gb_picture(void) { return picture; }

const int16_t *gb_sound(uint32_t *frames) {
    *frames = out_frames;
    return out;
}

uint32_t gb_state_size(void) { return gb ? (uint32_t)gb->stateSize() : 0u; }

uint32_t gb_state_save(void *where, uint32_t room) {
    uint32_t n = gb_state_size();
    if (!n || n > room) return 0;
    gb->saveState(where);
    return n;
}

int gb_state_load(const void *in, uint32_t bytes) { return gb && gb->loadState(in, bytes) ? 1 : 0; }

uint32_t gb_battery_size(void) { return gb ? gb->savedata_size() + gb->rtcdata_size() : 0u; }

void gb_battery_read(void *where) {
    uint8_t *o = (uint8_t *)where;
    unsigned s = gb->savedata_size(), r = gb->rtcdata_size();
    if (s) memcpy(o, gb->savedata_ptr(), s);
    if (r) memcpy(o + s, gb->rtcdata_ptr(), r);
}

void gb_battery_write(const void *in) {
    const uint8_t *i = (const uint8_t *)in;
    unsigned s = gb->savedata_size(), r = gb->rtcdata_size();
    if (s) memcpy(gb->savedata_ptr(), i, s);
    if (r) memcpy(gb->rtcdata_ptr(), i + s, r);
}

void gb_reset(void) {
    if (gb) gb->reset();
}

}  // extern "C"
