/* MD.XOA: Mednafen's state.h, cut down to what its Mega Drive module uses to describe what a saved game holds
 * (SFORMAT and its SF* macros, as Mednafen writes them), and a StateMem of MD.XOA's own: the parts one after the
 * other in a piece of memory, in the order the module names them (md_glue.cpp), for game_store and game_fetch.
 *
 * Mednafen's state.h: Copyright (C) 2005-2020 Mednafen Team, GPL-2.0-or-later. This cut, for XenonOS, GPL-2.0. */
#ifndef MD_SHIM_STATE_H
#define MD_SHIM_STATE_H

namespace Mednafen
{

/* MD.XOA's: `data` null only measures (size counts what would be written). */
struct StateMem
{
 uint8 *data;
 uint32 room;
 uint32 size;	/* Written so far (saving), read so far (loading). */
 bool failed;
};

struct SFORMAT
{
 enum class FORM : uint8
 {
  GENERIC = 0,
  CONFIG_VALIDATE,
  NVMEM,
  NVMEM_INIT,
 };

 const char* name;
 void* data;
 uint32 size;
 uint8 type;
 FORM form;
 uint32 repcount;
 uint32 repstride;
};

static INLINE int8* SF_FORCE_A8(int8* p) { return p; }
static INLINE uint8* SF_FORCE_A8(uint8* p) { return p; }
static INLINE int16* SF_FORCE_A16(int16* p) { return p; }
static INLINE uint16* SF_FORCE_A16(uint16* p) { return p; }
static INLINE int32* SF_FORCE_A32(int32* p) { return p; }
static INLINE uint32* SF_FORCE_A32(uint32* p) { return p; }
static INLINE int64* SF_FORCE_A64(int64* p) { return p; }
static INLINE uint64* SF_FORCE_A64(uint64* p) { return p; }

template<typename T>
static INLINE void SF_FORCE_ANY(typename std::enable_if<!std::is_enum<T>::value>::type* = nullptr)
{
 static_assert(	std::is_same<T, bool>::value ||
		std::is_same<T, int8>::value || std::is_same<T, uint8>::value ||
		std::is_same<T, int16>::value || std::is_same<T, uint16>::value ||
		std::is_same<T, int32>::value || std::is_same<T, uint32>::value || std::is_same<T, float>::value ||
		std::is_same<T, int64>::value || std::is_same<T, uint64>::value || std::is_same<T, double>::value, "Unsupported type");
}

template<typename T>
static INLINE void SF_FORCE_ANY(typename std::enable_if<std::is_enum<T>::value>::type* = nullptr)
{
 SF_FORCE_ANY<typename std::underlying_type<T>::type>();
}

template<typename IT>
static INLINE SFORMAT SFBASE_(IT* const iv, uint32 icount, const uint32 totalcount, const size_t repstride, void* repbase, const SFORMAT::FORM form, const char* const name)
{
 typedef typename std::remove_all_extents<IT>::type T;
 uint32 count = icount * (sizeof(IT) / sizeof(T));
 SF_FORCE_ANY<T>();
 SFORMAT ret;

 ret.data = iv ? (char*)repbase + ((char*)iv - (char*)repbase) : nullptr;
 ret.name = name;
 ret.repcount = totalcount - 1;
 ret.repstride = repstride;
 if(std::is_same<T, bool>::value)
 {
  ret.size = count;
  ret.type = 0;
 }
 else
 {
  ret.size = sizeof(T) * count;
  ret.type = sizeof(T);
 }
 ret.form = form;

 return ret;
}

template<typename T>
static INLINE SFORMAT SFBASE_(T* const v, const uint32 count, const SFORMAT::FORM form, const char* const name)
{
 return SFBASE_(v, count, 1, 0, v, form, name);
}

template<typename IT>
static INLINE SFORMAT SFBASE_(IT* const iv, uint32 icount, const uint32 totalcount, const size_t repstride, void* repbase, const char* const name)
{
 return SFBASE_(iv, icount, totalcount, repstride, repbase, SFORMAT::FORM::GENERIC, name);
}

template<typename T>
static INLINE SFORMAT SFBASE_(T* const v, const uint32 count, const char* const name)
{
 return SFBASE_(v, count, 1, 0, v, SFORMAT::FORM::GENERIC, name);
}

#define SFVARN(x, ...)	SFBASE_(&(x), 1, __VA_ARGS__)
#define SFVAR(x, ...)   SFBASE_(&(x), 1, ## __VA_ARGS__, #x)

static INLINE SFORMAT SFCONDVAR_(const bool cond, const SFORMAT sf)
{
 return cond ? sf : SFORMAT({ sf.name, sf.data, 0, 0, SFORMAT::FORM::GENERIC, 0, 0 });
}
#define SFCONDVAR(cond, x, ...) SFCONDVAR_(cond, SFVAR(x, ## __VA_ARGS__))

#define SFPTR8N(x, ...)		SFBASE_(SF_FORCE_A8(x), __VA_ARGS__)
#define SFPTR8(x, ...)		SFBASE_(SF_FORCE_A8(x), __VA_ARGS__, #x)
#define SFPTRBN(x, ...)		SFBASE_<bool>((x), __VA_ARGS__)
#define SFPTRB(x, ...)		SFBASE_<bool>((x), __VA_ARGS__, #x)
#define SFPTR16N(x, ...)	SFBASE_(SF_FORCE_A16(x), __VA_ARGS__)
#define SFPTR16(x, ...)		SFBASE_(SF_FORCE_A16(x), __VA_ARGS__, #x)
#define SFPTR32N(x, ...)	SFBASE_(SF_FORCE_A32(x), __VA_ARGS__)
#define SFPTR32(x, ...)		SFBASE_(SF_FORCE_A32(x), __VA_ARGS__, #x)
#define SFPTR64N(x, ...)	SFBASE_(SF_FORCE_A64(x), __VA_ARGS__)
#define SFPTR64(x, ...)		SFBASE_(SF_FORCE_A64(x), __VA_ARGS__, #x)

#define SFEND { nullptr, nullptr, 0, 0, SFORMAT::FORM::GENERIC, 0, 0 }

/* 'load' is 0 when saving; when loading, the state's version (MD.XOA: a recent one, 0x10000). Returns false
 * when loading failed (or the section was missing and optional). Never throws. */
bool MDFNSS_StateAction(StateMem *sm, const unsigned load, const bool data_only, const SFORMAT *sf, const char *name, const bool optional = false) noexcept;

}

#endif
