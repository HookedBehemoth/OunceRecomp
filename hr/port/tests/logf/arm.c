// aarch64 freestanding: the engine's logf over every float bit pattern (2^32) plus fixed cases; prints hashes.
typedef unsigned int u32; typedef unsigned long u64;
float eng_logf(float);
static long sys(long n,long a,long b,long c){register long x8 asm("x8")=n,x0 asm("x0")=a,x1 asm("x1")=b,x2 asm("x2")=c;asm volatile("svc 0":"+r"(x0):"r"(x8),"r"(x1),"r"(x2):"memory");return x0;}
static void out(u64 h){char b[17];for(int i=0;i<16;i++){int d=(h>>(60-4*i))&15;b[i]=d<10?'0'+d:'a'+d-10;}b[16]='\n';sys(64,1,(long)b,17);}
static inline u64 mix(u64 h,u32 v){h^=v;h*=0x100000001b3ull;return h;}
static inline u32 bits(float f){union{float f;u32 u;}x;x.f=f;return x.u;}
static inline float flt(u32 u){union{float f;u32 u;}x;x.u=u;return x.f;}
void _start(void){
  u64 h=0xcbf29ce484222325ull; u32 i=0;
  do{h=mix(h,bits(eng_logf(flt(i))));if((i&0x0fffffffu)==0x0fffffffu)out(h);}while(++i!=0);
  out(h);
  static const u32 c[]={0x3f800000u,0,0x80000000u,0x7f800000u,0xff800000u,0x7fc00000u,0x7f800001u,0xffc00001u,0xbf800000u,1u,0x007fffffu,0x00800000u,0x3f7fffffu,0x3f800001u,0x40000000u};
  for(unsigned k=0;k<sizeof c/sizeof*c;k++)out(((u64)c[k]<<32)|bits(eng_logf(flt(c[k]))));
  sys(93,0,0,0);
}
