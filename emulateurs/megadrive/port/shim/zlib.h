/* MD.XOA: of zlib, the cartridge's database needs only crc32 (md_glue.cpp, zlib's polynomial). GPL-2.0. */
#ifndef MD_SHIM_ZLIB_H
#define MD_SHIM_ZLIB_H
#include <stdint.h>
#include <stddef.h>
uint32_t crc32(uint32_t crc, const uint8_t *data, size_t bytes);
#endif
