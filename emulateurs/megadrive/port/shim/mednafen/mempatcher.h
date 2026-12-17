/* MD.XOA: Mednafen's cheats (mempatcher.h) are not offered: the module's calls do nothing. GPL-2.0. */
#ifndef MD_SHIM_MEMPATCHER_H
#define MD_SHIM_MEMPATCHER_H
#include <mednafen/mednafen.h>
namespace Mednafen
{
static INLINE void MDFNMP_Init(uint32 ps, uint32 numpages) { (void)ps; (void)numpages; }
static INLINE void MDFNMP_AddRAM(uint32 size, uint32 address, uint8 *ram, bool use_in_search = true) { (void)size; (void)address; (void)ram; (void)use_in_search; }
static INLINE void MDFNMP_ApplyPeriodicCheats(void) { }
}
#endif
