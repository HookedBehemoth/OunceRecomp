// aarch64 freestanding: the engine's sincosf over every float bit pattern (2^32), hashed like host.cpp, and compared
// in the same process against hr/port/math/sincosf.cpp built for aarch64 (bit patterns of both outputs); prints the
// hashes, the first deviations, the deviation count, then fixed cases.
#include "port/math/sincosf.h"
typedef unsigned int u32; typedef unsigned long u64;
extern "C" void eng_sincosf(float, float*, float*);
static long sys(long n,long a,long b,long c){register long x8 asm("x8")=n,x0 asm("x0")=a,x1 asm("x1")=b,x2 asm("x2")=c;asm volatile("svc 0":"+r"(x0):"r"(x8),"r"(x1),"r"(x2):"memory");return x0;}
static void out(u64 h){char b[17];for(int i=0;i<16;i++){int d=(h>>(60-4*i))&15;b[i]=d<10?'0'+d:'a'+d-10;}b[16]='\n';sys(64,1,(long)b,17);}
static inline u64 mix(u64 h,u32 v){h^=v;h*=0x100000001b3ull;return h;}
static inline u32 bits(float f){return __builtin_bit_cast(u32,f);}
static inline float flt(u32 u){return __builtin_bit_cast(float,u);}
extern "C" void _start(void){
  u64 h=0xcbf29ce484222325ull, dev=0; u32 i=0;
  do{
    float s,c,ps,pc; eng_sincosf(flt(i),&s,&c); hr::port::math::math_sincosf(flt(i),&ps,&pc);
    h=mix(mix(h,bits(s)),bits(c));
    if(bits(s)!=bits(ps)||bits(c)!=bits(pc)){ if(dev<16){out(((u64)0xdead<<48)|i);out(((u64)bits(s)<<32)|bits(c));out(((u64)bits(ps)<<32)|bits(pc));} dev++; }
    if((i&0x0fffffffu)==0x0fffffffu)out(h);
  }while(++i!=0);
  out(h); out(dev);
  static const u32 k[]={0,0x80000000u,1u,0x80000001u,0x007fffffu,0x00800000u,0x39800000u,0x3f490fdbu,0x3f800000u,0x42f00000u,0x42effffeu,0x7f7fffffu,0xff7fffffu,0x7f800000u,0xff800000u,0x7fc00000u,0x7f800001u,0xffc00001u};
  for(unsigned j=0;j<sizeof k/sizeof*k;j++){float s,c;eng_sincosf(flt(k[j]),&s,&c);out(((u64)k[j]<<32)|bits(s));out(((u64)k[j]<<32)|bits(c));}
  sys(93,0,0,0);
}
