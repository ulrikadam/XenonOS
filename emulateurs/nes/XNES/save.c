#include "save.h"
static u32 hash(const u8*p,u32 n,u32 h){while(n--)h=(h^*p++)*16777619u;return h;}
static u32 romhash(Nes*n){return hash(n->chr,n->chr_ram?0:n->chrsize,hash(n->prg,n->prgsize,2166136261u));}
static void put(u8*p,u32 v){for(u32 i=0;i<4;i++)p[i]=v>>(i*8);}
static u32 get(const u8*p){return (u32)p[0]|((u32)p[1]<<8)|((u32)p[2]<<16)|((u32)p[3]<<24);}
u32 nes_save_encode(Nes*n,u8*out){
 if(!n->battery)return 0;
 put(out,0x32534e58);put(out+4,romhash(n));put(out+8,hash(n->sram,8192,2166136261u));
 u32 i=0,j=12;while(i<8192){u32 k=1;while(i+k<8192&&n->sram[i+k]==n->sram[i])k++;if(j+3>496)return 0;out[j++]=k;out[j++]=k>>8;out[j++]=n->sram[i];i+=k;}return j;
}
int nes_save_decode(Nes*n,const u8*in,u32 len){
 if(!n->battery||len<15||len>496||(len-12)%3||get(in)!=0x32534e58||get(in+4)!=romhash(n))return 0;
 u32 count=0,h=2166136261u;for(u32 i=12;i<len;i+=3){u32 k=in[i]|((u32)in[i+1]<<8);if(!k||count+k>8192)return 0;count+=k;while(k--)h=(h^in[i+2])*16777619u;}
 if(count!=8192||h!=get(in+8))return 0;
 count=0;for(u32 i=12;i<len;i+=3){u32 k=in[i]|((u32)in[i+1]<<8);while(k--)n->sram[count++]=in[i+2];}return 1;
}
