#ifndef XNES_SAVE_H
#define XNES_SAVE_H
#include "nes.h"
u32 nes_save_encode(Nes*n,u8*out);
int nes_save_decode(Nes*n,const u8*in,u32 len);
#endif
