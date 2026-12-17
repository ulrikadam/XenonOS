#ifndef XSNES_SAVE_H
#define XSNES_SAVE_H
#include "snes.h"
u32 save_encode(const Snes*n,u8*out);
int save_decode(Snes*n,const u8*in,u32 len);
#endif
