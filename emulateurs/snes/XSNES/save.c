#include "save.h"
static u32 hash(const u8*p,u32 n){u32 h=2166136261u;while(n--)h=(h^*p++)*16777619u;return h;}
static void put32(u8*p,u32 v){for(u32 i=0;i<4;i++)p[i]=v>>(i*8);}
static u32 get32(const u8*p){u32 v=0;for(u32 i=0;i<4;i++)v|=(u32)p[i]<<(i*8);return v;}
u32 save_encode(const Snes*n,u8*out){
 if(!n->sramsize)return 0;
 put32(out,0x33534e58);put32(out+4,hash(n->rom,n->size));put32(out+8,n->sramsize);put32(out+12,hash(n->sram,n->sramsize));
 u32 i=0,j=16;while(i<n->sramsize){u32 k=1;while(k<65535&&i+k<n->sramsize&&n->sram[i+k]==n->sram[i])k++;if(j+3>496)return 0;out[j++]=k;out[j++]=k>>8;out[j++]=n->sram[i];i+=k;}return j;
}
int save_decode(Snes*n,const u8*in,u32 len){
 if(len<16||len>496||((len-16)%3)||get32(in)!=0x33534e58||get32(in+4)!=hash(n->rom,n->size)||get32(in+8)!=n->sramsize||!n->sramsize)return 0;
 u32 count=0,h=2166136261u;for(u32 i=16;i<len;i+=3){u32 run=in[i]|((u32)in[i+1]<<8);if(!run||count+run>n->sramsize)return 0;count+=run;for(u32 j=0;j<run;j++)h=(h^in[i+2])*16777619u;}
 if(count!=n->sramsize||h!=get32(in+12))return 0;
 count=0;for(u32 i=16;i<len;i+=3)for(u32 j=0;j<(in[i]|((u32)in[i+1]<<8));j++)n->sram[count++]=in[i+2];return 1;
}
