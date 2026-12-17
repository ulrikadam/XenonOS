/* MD.XOA: the little of Mednafen that its Mega Drive module needs around it, in the place of Mednafen's own
 * mednafen.h (types.h, git.h, video, settings, files, errors): the types and the compiler's words, the picture
 * (MDFN_Surface, MDFN_PixelFormat, EmulateSpecStruct), the game's facts (MDFNGI), the settings MD.XOA chooses
 * (md_glue.cpp), the messages (dropped), an error (it stops MD.XOA), the game in memory (GameFile, Stream),
 * MD5 and CRC-32, and Mednafen's own endian.h (third_party, GPL-2.0-or-later).
 * Written for XenonOS, GPL-2.0, after Mednafen's headers (Mednafen Team, GPL-2.0-or-later). */
#ifndef MD_SHIM_MEDNAFEN_H
#define MD_SHIM_MEDNAFEN_H

#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <math.h>
#include <cassert>
#include <type_traits>
#include <utility>
#include <algorithm>
#include <memory>
#include <string>

#ifndef SIZE_MAX
#define SIZE_MAX ((size_t)-1)
#endif

typedef int8_t int8;
typedef int16_t int16;
typedef int32_t int32;
typedef int64_t int64;
typedef uint8_t uint8;
typedef uint16_t uint16;
typedef uint32_t uint32;
typedef uint64_t uint64;

#define INLINE inline __attribute__((always_inline))
#define NO_INLINE __attribute__((noinline))
#define NO_CLONE
#define MDFN_FASTCALL
#define MDFN_HIDE
#define MDFN_COLD __attribute__((cold))
#define MDFN_HOT __attribute__((hot))
#define MDFN_LIKELY(n) __builtin_expect((n) != 0, 1)
#define MDFN_UNLIKELY(n) __builtin_expect((n) != 0, 0)
#define MDFN_FORMATSTR(a, b, c)
#define MDFN_WARN_UNUSED_RESULT
#define MDFN_NOWARN_UNUSED __attribute__((unused))
#define MDFN_RESTRICT __restrict__
#define MDFN_ASSUME_ALIGNED(p, align) (p)
#define MDFN_UNDEFINED(cond) ((void)0)
#define MDFN_ASSUME(cond) ((void)0)
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define MDFN_IS_BIGENDIAN 1
#else
#define MDFN_IS_BIGENDIAN 0
#endif
#define TRUE 1
#define FALSE 0
#define _(String) (String)
#define gettext_noop(String) (String)
#define MDFN_MASTERCLOCK_FIXED(n) ((int64)(n) << 32)

/* A game whose file's name says European (md_glue.cpp, from MD.XOA): system.cpp's region (XenonOS: there). */
extern bool XenonOS_European;
/* A plain cartridge's ROM, read straight by the 68000 (mem68k.cpp, cart.cpp, XenonOS:); size 0 for any other. */
extern const uint8 *XenonOS_FlatROM;
extern uint32 XenonOS_FlatROMSize;
/* A picture that will not be shown: the VDP does not draw its lines (vdp_run.inc, XenonOS:). */
extern bool XenonOS_SkipRender;
/* MD.XOA's measures (md_glue.cpp): while XenonOS_Profiling (one picture in 16), the time base's ticks spent in each
 * part add up in XenonOS_Prof: 0 the 68000, 1 the Z80, 2 the VDP (its lines drawn included), 3 its lines drawn,
 * 4 the YM2612, 5 the PSG. */
extern bool XenonOS_Profiling;
extern uint32 XenonOS_Prof[8];
extern "C" uint32 XenonOS_Tick(void);
#define XENONOS_PROF_BEGIN(name) const uint32 xenonos_prof_##name = XenonOS_Profiling ? XenonOS_Tick() : 0
#define XENONOS_PROF_END(name, slot) \
 do { if(XenonOS_Profiling) XenonOS_Prof[slot] += XenonOS_Tick() - xenonos_prof_##name; } while(0)

/* Mednafen copies small things with memcpy (endian.h's reads and writes, the 68000's byte and word registers):
 * the compiler's own memcpy and memset, so that 1, 2 or 4 bytes stay one load or store (MD.XOA is built with
 * -ffreestanding -fno-builtin, as XenonOS's programs are: a plain memcpy would be a call each time); larger ones
 * still call the C library's. */
#define memcpy(to, from, bytes) __builtin_memcpy((to), (from), (bytes))
#define memset(to, value, bytes) __builtin_memset((to), (value), (bytes))
#include <mednafen/endian.h>

namespace Mednafen
{
/* ---- the picture */
struct MDFN_Rect
{
 int32 x, y, w, h;
};

/* The VDP's colours as MD.XOA gives them to the chip (film_show): each word blue, green, red, zero from its first
 * byte in memory. */
struct MDFN_PixelFormat
{
 unsigned opp = 4;	/* Bytes a point. */
 uint32 MakeColor(uint8 r, uint8 g, uint8 b) const
 {
#if MDFN_IS_BIGENDIAN
  return ((uint32)b << 24) | ((uint32)g << 16) | ((uint32)r << 8);
#else
  return ((uint32)r << 16) | ((uint32)g << 8) | (uint32)b;
#endif
 }
};

class MDFN_Surface
{
 public:
 void *pixels = nullptr;
 int32 w = 0, h = 0, pitchinpix = 0;
 MDFN_PixelFormat format;
 template<typename T> T *pix(void) { return (T *)pixels; }
};

struct EmulateSpecStruct
{
 MDFN_Surface *surface = nullptr;
 bool VideoFormatChanged = false;
 MDFN_Rect DisplayRect = { 0, 0, 0, 0 };
 int32 *LineWidths = nullptr;
 bool InterlaceOn = false;
 bool InterlaceField = false;
 int skip = false;
 bool SoundFormatChanged = false;
 double SoundRate = 0;
 int16 *SoundBuf = nullptr;
 int32 SoundBufMaxSize = 0;
 int32 SoundBufSize = 0;
 int64 MasterCycles = 0;
};

/* ---- the game's facts (system.cpp writes them, MD.XOA reads them) */
struct MDFNGI
{
 int nominal_width = 0, nominal_height = 0, lcm_width = 0, lcm_height = 0;
 int64 MasterClock = 0;
 int64 fps = 0;	/* Pictures a second << 32. */
 const char *LayerNames = nullptr;
 uint8 MD5[16] = { 0 };
 double mouse_sensitivity = 1.0;
};
extern MDFNGI *MDFNGameInfo;

enum { MDFN_MSC_RESET = 0x01, MDFN_MSC_POWER = 0x02 };
enum MDFN_NoticeType : uint8 { MDFN_NOTICE_STATUS = 0, MDFN_NOTICE_WARNING, MDFN_NOTICE_ERROR };

/* ---- the settings: MD.XOA's choices (md_glue.cpp), by name */
struct MDFNSetting_EnumList
{
 const char *string;
 int number;
 const char *description;
 const char *description_extra;
};
uint64 MDFN_GetSettingUI(const char *name);
int64 MDFN_GetSettingI(const char *name);
double MDFN_GetSettingF(const char *name);
bool MDFN_GetSettingB(const char *name);

/* ---- the messages: nobody reads them on the console */
static INLINE void MDFN_printf(const char *format, ...) { (void)format; }
static INLINE void MDFN_indent(int indent) { (void)indent; }
static INLINE void MDFN_Notify(MDFN_NoticeType t, const char *format, ...) { (void)t; (void)format; }
static INLINE void MDFND_OutputNotice(MDFN_NoticeType t, const char *s) { (void)t; (void)s; }
static INLINE void DBG_Warning(const char *format, ...) { (void)format; }

/* ---- an error: built without exceptions, it stops MD.XOA with its text (md_glue.cpp). */
class MDFN_Error
{
 public:
 MDFN_Error(int errno_code, const char *format, ...);
 int GetErrno(void) const { return 0; }
 const char *what(void) const { return ""; }
};

/* ---- the game, from MD.XOA's memory */
class Stream
{
 public:
 virtual ~Stream() { }
 virtual uint64 read(void *data, uint64 count, bool error_on_eos = true) = 0;
 virtual uint64 size(void) = 0;
};

struct GameFile
{
 Stream *stream;
 std::string ext;
 std::string fbase;
};

/* ---- MD5 (RFC 1321) and CRC-32 (zlib's), for the cartridge's database (md_glue.cpp) */
class md5_context
{
 public:
 void starts(void);
 void update(const uint8 *input, uint32 length);
 void finish(uint8 digest[16]);
 static std::string asciistr(const uint8 digest[16], bool borked_order);

 private:
 void process(const uint8 data[64]);
 uint32 total[2];
 uint32 state[4];
 uint8 buffer[64];
};

/* ---- the input devices' descriptions, for Mednafen's frontend: only their size matters here. */
struct InputDeviceInputInfoStruct
{
 int16 config_order;
};
typedef InputDeviceInputInfoStruct IDIISG[];
#define IDIIS_Button(...) InputDeviceInputInfoStruct { 0 }
#define IDIIS_ButtonCR(...) InputDeviceInputInfoStruct { 0 }
#define IDIIS_AxisRel(...) InputDeviceInputInfoStruct { 0 }
#define IDIIS_Padding(...) InputDeviceInputInfoStruct { 0 }

/* ---- texts (Mednafen's string/string.h) */
static INLINE char MDFN_azupper(char c) { return (c >= 'a' && c <= 'z') ? c - 'a' + 'A' : c; }
static INLINE char MDFN_azlower(char c) { return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c; }
void MDFN_trim(char *s);
void MDFN_zapctrlchars(char *s);
int MDFN_strazicmp(const char *s, const char *t, size_t n = SIZE_MAX);
}

#include <mednafen/state.h>

#endif
