#include "port/a64.h"
#include <cstdio>
using namespace hr::port; typedef uint32_t u32; typedef uint64_t u64;
static inline u64 mix(u64 h,u32 v){h^=v;h*=0x100000001b3ull;return h;}
static inline u32 lcg(u32*s){*s=*s*1664525u+1013904223u;return *s;}
int main(){
  u64 h=0xcbf29ce484222325ull; u32 i=0;
  do{ h=mix(h,f32_bits(frecpe_f32(f32_from_bits(i)))); i+=1; }while(i!=0); printf("%016llx\n",(unsigned long long)h);
  h=0xcbf29ce484222325ull; i=0;
  do{ h=mix(h,(u32)fcvtzs_w(f32_from_bits(i))); i+=1; }while(i!=0); printf("%016llx\n",(unsigned long long)h);
  h=0xcbf29ce484222325ull; u32 s=1;
  for(u32 k=0;k<200000000u;k++){ u64 b=((u64)lcg(&s)<<32)|lcg(&s); if(k&1) b=(b&0xfff0000000000000ull)|((u64)(lcg(&s)&0xff)<<44); if((k&7)==3) b=0xc1e0000000000000ull+(lcg(&s)&0xfffff)*0x1000000ull;
    double x; memcpy(&x,&b,8); h=mix(h,(u32)fcvtzs_w(x)); }
  printf("%016llx\n",(unsigned long long)h);
  static const u32 sp[]={0,0x80000000,0x7f800000,0xff800000,0x7fc00000,0xffc00001,0x7f800001,0xff812345,0x00000001,0x80000001,0x3f800000,0xbf800000,0x007fffff,0x7f7fffff};
  u64 hx=0xcbf29ce484222325ull, hn=hx, hv=hx; s=7;
  for(u32 k=0;k<100000000u;k++){ u32 a=lcg(&s),b=lcg(&s),c=lcg(&s),d=lcg(&s);
    if(k&1){a=sp[a%14];} if(k&2){b=sp[b%14];} if((k&12)==4){c=sp[c%14];d=sp[d%14];}
    if((k&15)==9){b=a^0x80000000;}
    hx=mix(hx,f32_bits(fmax_a64(f32_from_bits(a),f32_from_bits(b))));
    hn=mix(hn,f32_bits(fmin_a64(f32_from_bits(a),f32_from_bits(b))));
    float v[4]={f32_from_bits(a),f32_from_bits(b),f32_from_bits(c),f32_from_bits(d)}; hv=mix(hv,f32_bits(fmaxv4(v)));
  }
  printf("%016llx\n%016llx\n%016llx\n",(unsigned long long)hx,(unsigned long long)hn,(unsigned long long)hv);
}
