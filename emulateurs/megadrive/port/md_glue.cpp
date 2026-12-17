/* MD.XOA: what Mednafen's Mega Drive module finds around it in Mednafen (see shim/mednafen/mednafen.h) — the
 * settings MD.XOA chooses, a stop for its errors, the game in memory, MD5 and CRC-32 for its cartridge database,
 * a saved game as one piece of memory — and the few functions main.c calls (md_core.h).
 * Written for XenonOS, GPL-2.0. MD5 after RFC 1321 (its algorithm, written again here); CRC-32 zlib's polynomial. */
#include <mednafen/md/shared.h>
#include <mednafen/md/cart/cart.h>
#include "port.h"
#include "md_core.h"

bool XenonOS_European;
bool XenonOS_SkipRender;
const uint8 *XenonOS_FlatROM;
uint32 XenonOS_FlatROMSize;
bool XenonOS_Profiling;
uint32 XenonOS_Prof[8];

/* The processor's time base: 49 875 000 ticks a second on the Xenon; on the PC, its cycle counter. */
extern "C" uint32 XenonOS_Tick(void)
{
#if defined(__powerpc__)
 uint32 t;
 __asm__ volatile("mftb %0" : "=r"(t));
 return t;
#else
 return (uint32)(__builtin_readcyclecounter() >> 6);	/* 64 cycles: the sums of a run fit in 32 bits. */
#endif
}

namespace MDFN_IEN_MD
{
void MDINPUT_SetInput(unsigned vp, const char *type, uint8 *ptr);
void XenonOS_Load(GameFile *gf);
void XenonOS_Close(void);
void XenonOS_Emulate(EmulateSpecStruct *espec);
void XenonOS_StateAction(StateMem *sm, const unsigned load);
void XenonOS_Command(int cmd);
int MDAudio_Take(void);
void MDAudio_Work(int which);
const int16 *MDAudio_Output(uint32 *frames);
}

namespace Mednafen
{

static MDFNGI game_info;
MDFNGI *MDFNGameInfo = &game_info;

/* ---- the settings (Mednafen's defaults, but for the picture's width: the VDP's own, 256 or 320 points) */
uint64 MDFN_GetSettingUI(const char *name)
{
 (void)name;	/* md.input.multitap: none (the module's database sets a game's own). */
 return 0;
}

int64 MDFN_GetSettingI(const char *name)
{
 if(!strcmp(name, "md.region"))
  return 2;	/* "game": the cartridge's header (and the file's name, XenonOS_European). */
 if(!strcmp(name, "md.reported_region"))
  return 1;	/* "same" */
 return 0;
}

double MDFN_GetSettingF(const char *name)
{
 (void)name;	/* md.input.mouse_sensitivity */
 return 1.0;
}

bool MDFN_GetSettingB(const char *name)
{
 (void)name;	/* md.correct_aspect: the picture as wide as the VDP draws it; md.input.auto: the database's taps. */
 return true;
}

/* ---- an error stops MD.XOA, with its text */
MDFN_Error::MDFN_Error(int errno_code, const char *format, ...)
{
 (void)errno_code;
 char text[96];
 va_list ap;
 va_start(ap, format);
 vsnprintf(text, sizeof(text), format, ap);
 va_end(ap);
 for(char *c = text; *c; c++)
  *c = MDFN_azupper(*c);
 video_fatal(text);
}

/* ---- texts */
void MDFN_trim(char *s)
{
 size_t n = strlen(s), first = 0;
 while(n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n'))
  s[--n] = 0;
 while(first < n && (s[first] == ' ' || s[first] == '\t'))
  first++;
 memmove(s, s + first, n - first + 1);
}

void MDFN_zapctrlchars(char *s)
{
 for(; *s; s++)
  if((unsigned char)*s < 0x20)
   *s = ' ';
}

int MDFN_strazicmp(const char *s, const char *t, size_t n)
{
 for(size_t i = 0; i < n; i++)
 {
  const char a = MDFN_azlower(s[i]), b = MDFN_azlower(t[i]);
  if(a != b)
   return a < b ? -1 : 1;
  if(!a)
   break;
 }
 return 0;
}

/* ---- MD5 (RFC 1321) */
static INLINE uint32 md5_rotate(uint32 x, int n) { return (x << n) | (x >> (32 - n)); }

void md5_context::starts(void)
{
 total[0] = total[1] = 0;
 state[0] = 0x67452301;
 state[1] = 0xEFCDAB89;
 state[2] = 0x98BADCFE;
 state[3] = 0x10325476;
}

void md5_context::process(const uint8 data[64])
{
 static const uint32 K[64] =
 {
  0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
  0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
  0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
  0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
  0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
  0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
  0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
  0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391
 };
 static const uint8 R[64] =
 {
  7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
  5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
  4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
  6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21
 };
 uint32 X[16];
 for(int i = 0; i < 16; i++)
  X[i] = MDFN_de32lsb(&data[i * 4]);
 uint32 a = state[0], b = state[1], c = state[2], d = state[3];
 for(int i = 0; i < 64; i++)
 {
  uint32 f;
  int g;
  if(i < 16) { f = (b & c) | (~b & d); g = i; }
  else if(i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) & 15; }
  else if(i < 48) { f = b ^ c ^ d; g = (3 * i + 5) & 15; }
  else { f = c ^ (b | ~d); g = (7 * i) & 15; }
  const uint32 keep = d;
  d = c;
  c = b;
  b = b + md5_rotate(a + f + K[i] + X[g], R[i]);
  a = keep;
 }
 state[0] += a;
 state[1] += b;
 state[2] += c;
 state[3] += d;
}

void md5_context::update(const uint8 *input, uint32 length)
{
 uint32 left = total[0] & 0x3F;
 const uint32 fill = 64 - left;
 total[0] += length;
 if(total[0] < length)
  total[1]++;
 if(left && length >= fill)
 {
  memcpy(buffer + left, input, fill);
  process(buffer);
  input += fill;
  length -= fill;
  left = 0;
 }
 while(length >= 64)
 {
  process(input);
  input += 64;
  length -= 64;
 }
 if(length)
  memcpy(buffer + left, input, length);
}

void md5_context::finish(uint8 digest[16])
{
 static const uint8 padding[64] = { 0x80 };
 uint8 bits[8];
 const uint32 high = (total[0] >> 29) | (total[1] << 3), low = total[0] << 3;
 MDFN_en32lsb(&bits[0], low);
 MDFN_en32lsb(&bits[4], high);
 const uint32 last = total[0] & 0x3F;
 update(padding, last < 56 ? 56 - last : 120 - last);
 update(bits, 8);
 for(int i = 0; i < 4; i++)
  MDFN_en32lsb(&digest[i * 4], state[i]);
}

std::string md5_context::asciistr(const uint8 digest[16], bool borked_order)
{
 (void)borked_order;
 char text[33];
 for(int i = 0; i < 16; i++)
  snprintf(text + i * 2, 3, "%02x", digest[i]);
 return std::string(text);
}

/* ---- a saved game: the parts one after the other, in the order the module names them */
bool MDFNSS_StateAction(StateMem *sm, const unsigned load, const bool data_only, const SFORMAT *sf, const char *name, const bool optional) noexcept
{
 (void)data_only;
 (void)name;
 (void)optional;
 if(sm->failed)
  return false;
 for(; sf->name || sf->data; sf++)
 {
  if(!sf->data || !sf->size || sf->size == ~0U)
   continue;
  for(uint32 r = 0; r <= sf->repcount; r++)
  {
   uint8 *at = (uint8 *)sf->data + (size_t)r * sf->repstride;
   if(sm->size + sf->size > sm->room && sm->data)
   {
    sm->failed = true;
    return false;
   }
   if(sm->data)
   {
    if(load)
     memcpy(at, sm->data + sm->size, sf->size);
    else
     memcpy(sm->data + sm->size, at, sf->size);
   }
   sm->size += sf->size;
  }
 }
 return true;
}

/* ---- the game, from MD.XOA's memory */
class MemoryStream : public Stream
{
 public:
 MemoryStream(const uint8 *d, uint64 n) : data(d), bytes(n), at(0) { }
 uint64 read(void *out, uint64 count, bool error_on_eos) override
 {
  (void)error_on_eos;
  const uint64 n = count < bytes - at ? count : bytes - at;
  memcpy(out, data + at, (size_t)n);
  at += n;
  return n;
 }
 uint64 size(void) override { return bytes; }

 private:
 const uint8 *data;
 uint64 bytes, at;
};

}

/* ---- CRC-32 (zlib's polynomial, 0xEDB88320 reflected) */
uint32_t crc32(uint32_t crc, const uint8_t *data, size_t bytes)
{
 static uint32_t table[256];
 if(!table[1])
 {
  for(uint32_t i = 0; i < 256; i++)
  {
   uint32_t c = i;
   for(int k = 0; k < 8; k++)
    c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
   table[i] = c;
  }
 }
 crc = ~crc;
 while(bytes--)
  crc = table[(crc ^ *data++) & 0xFF] ^ (crc >> 8);
 return ~crc;
}

/* ---------------------------------------------------------------- what main.c calls (md_core.h) */
using namespace MDFN_IEN_MD;

enum { SURFACE_W = 320, SURFACE_H = 480, SOUND_MOST = 2048 };
static uint32 surface_pixels[SURFACE_W * SURFACE_H];
static MDFN_Surface surface;
static EmulateSpecStruct espec;
static int16 sound[SOUND_MOST * 2];
static uint8 pad_data[8][2];
static bool six_buttons;
static bool loaded;

extern "C" int md_load(const uint8_t *rom, uint32_t size, int european)
{
 XenonOS_European = european != 0;
 MemoryStream stream(rom, size);
 GameFile gf;
 gf.stream = &stream;
 XenonOS_Load(&gf);
 loaded = true;

 surface.pixels = surface_pixels;
 surface.w = SURFACE_W;
 surface.h = SURFACE_H;
 surface.pitchinpix = SURFACE_W;
 espec.surface = &surface;
 espec.VideoFormatChanged = true;
 espec.SoundFormatChanged = true;
 espec.SoundRate = 48000;
 espec.SoundBuf = sound;
 espec.SoundBufMaxSize = SOUND_MOST;
 espec.DisplayRect.x = 0;
 espec.DisplayRect.y = 0;
 espec.DisplayRect.w = 320;
 espec.DisplayRect.h = 224;

 /* The pads: 6 buttons when the cartridge's header says the game knows them ('6'), else 3 (every game knows
  * those). Pads 1 to 4 on the virtual ports 1 to 4 (the module's taps take them in that order). */
 six_buttons = md_header_has(rom, size, '6');
 for(unsigned vp = 0; vp < 8; vp++)
  MDINPUT_SetInput(vp, six_buttons ? "gamepad6" : "gamepad", pad_data[vp]);
 return 0;
}

/* Whether the header's list of input devices (0x190 to 0x19F) names `device`. */
extern "C" int md_header_has(const uint8_t *rom, uint32_t size, char device)
{
 if(size < 0x1A0)
  return 0;
 for(uint32_t i = 0x190; i < 0x1A0; i++)
  if(rom[i] == (uint8_t)device)
   return 1;
 return 0;
}

extern "C" int md_six_buttons(void) { return six_buttons; }

extern "C" int md_pal(void) { return MDFNGameInfo->nominal_height == 240; }

extern "C" void md_set_pad(unsigned player, uint32_t buttons)
{
 if(player < 8)
 {
  pad_data[player][0] = (uint8)buttons;
  pad_data[player][1] = (uint8)(buttons >> 8);
 }
}

extern "C" uint32_t md_frame(int shown, int measured)
{
 espec.SoundBufSize = 0;
 XenonOS_SkipRender = !shown;
 XenonOS_Profiling = measured != 0;
 const uint32 began = measured ? XenonOS_Tick() : 0;
 XenonOS_Emulate(&espec);
 if(measured)
  XenonOS_Prof[7] += XenonOS_Tick() - began;
 XenonOS_Profiling = false;
 espec.VideoFormatChanged = false;
 espec.SoundFormatChanged = false;
 return (uint32_t)espec.SoundBufSize;
}

/* The sound of the picture done last (md_sound_take), made by md_sound_make: on another thread, or not. */
extern "C" int md_sound_take(void) { return MDAudio_Take(); }
extern "C" void md_sound_make(int which) { MDAudio_Work(which); }
extern "C" const int16_t *md_sound(uint32_t *frames) { return MDAudio_Output(frames); }

extern "C" const uint32_t *md_picture(uint32_t *w, uint32_t *h, uint32_t *pitch)
{
 const MDFN_Rect &r = espec.DisplayRect;
 uint32_t x = r.x < 0 ? 0 : (uint32_t)r.x, y = r.y < 0 ? 0 : (uint32_t)r.y;
 uint32_t ww = (uint32_t)r.w, hh = (uint32_t)r.h;
 if(x + ww > SURFACE_W) ww = SURFACE_W - x;
 if(y + hh > SURFACE_H) hh = SURFACE_H - y;
 *w = ww;
 *h = hh;
 *pitch = SURFACE_W;
 return surface_pixels + y * SURFACE_W + x;
}

extern "C" void md_reset(int power) { XenonOS_Command(power ? MDFN_MSC_POWER : MDFN_MSC_RESET); }

/* A saved game: MD.XOA's mark and the module's parts. */
enum : uint32 { STATE_MARK = 0x4D445831u, STATE_VERSION = 0x10000u };	/* "MDX1" */

extern "C" uint32_t md_state_size(void)
{
 StateMem sm = { nullptr, 0, 0, false };
 XenonOS_StateAction(&sm, 0);
 return sm.size + 8u;
}

extern "C" uint32_t md_state_save(uint8_t *out, uint32_t room)
{
 if(room < 8)
  return 0;
 StateMem sm = { out + 8, room - 8, 0, false };
 XenonOS_StateAction(&sm, 0);
 if(sm.failed)
  return 0;
 MDFN_en32msb(out, STATE_MARK);
 MDFN_en32msb(out + 4, sm.size);
 return sm.size + 8u;
}

extern "C" int md_state_load(const uint8_t *in, uint32_t bytes)
{
 if(bytes < 8 || MDFN_de32msb(in) != STATE_MARK || MDFN_de32msb(in + 4) != bytes - 8 || md_state_size() != bytes)
  return 0;
 StateMem sm = { (uint8 *)(uintptr_t)(in + 8), bytes - 8, 0, false };
 XenonOS_StateAction(&sm, STATE_VERSION);
 return !sm.failed;
}

extern "C" uint32_t md_battery_size(void) { return loaded ? MDCart_NVSize() : 0; }
extern "C" void md_battery_read(uint8_t *out) { MDCart_NVRead(out); }
extern "C" void md_battery_write(const uint8_t *in) { MDCart_NVWrite(in); }

#if defined(XENONOS_PC)
/* The PC's essays only (essais/bilan_pilote.c): where the processors are, whether the Z80 runs. */
extern "C" void md_debug(uint32_t out[4])
{
 out[0] = Main68K.PC;
 out[1] = z80_getpc();
 out[2] = (uint32_t)zreset | (uint32_t)zbusreq << 8 | (uint32_t)zbusack << 16;
 out[3] = MD_Is68KSuspended();
}
#endif

/* The measures added up since the last call (XenonOS_Prof: 0 68000, 1 Z80, 2 VDP, 3 its lines, 4 YM2612, 5 PSG,
 * 7 the whole pictures measured), in time base ticks; then 0 again. */
extern "C" void md_measures(uint32_t out[8])
{
 for(int i = 0; i < 8; i++)
 {
  out[i] = XenonOS_Prof[i];
  XenonOS_Prof[i] = 0;
 }
}
