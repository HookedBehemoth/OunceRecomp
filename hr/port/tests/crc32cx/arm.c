// aarch64 freestanding: hashes of crc32cx w, w, x over random and edge (crc, value) pairs; prints hex
typedef unsigned int u32; typedef unsigned long u64;
static long sys(long n,long a,long b,long c){register long x8 asm("x8")=n,x0 asm("x0")=a,x1 asm("x1")=b,x2 asm("x2")=c;asm volatile("svc 0":"+r"(x0):"r"(x8),"r"(x1),"r"(x2):"memory");return x0;}
static void out(u64 h){char b[17];for(int i=0;i<16;i++){int d=(h>>(60-4*i))&15;b[i]=d<10?'0'+d:'a'+d-10;}b[16]='\n';sys(64,1,(long)b,17);}
static inline u64 mix(u64 h,u32 v){h^=v;h*=0x100000001b3ull;return h;}
static inline u64 rng(u64*s){*s^=*s<<13;*s^=*s>>7;*s^=*s<<17;return *s;}
static inline u32 op(u32 c,u64 v){u32 r;asm("crc32cx %w0,%w1,%x2":"=r"(r):"r"(c),"r"(v));return r;}
void _start(void){
  u64 h=0xcbf29ce484222325ull,s=0x9e3779b97f4a7c15ull;
  for(u32 k=0;k<50000000u;k++){u64 v=rng(&s);u32 c=(k&1)?0xffffffffu:(u32)rng(&s);if((k&7)==2)v=(u64)1<<(k%64);if((k&15)==5)v=0;if((k&15)==7)v=~0ull;h=mix(h,op(c,v));}
  out(h);
  // the engine's use: ~crc32cx(-1, program_object)
  u32 a=op(0xffffffffu,0),b=op(0xffffffffu,0x123456789abcdef0ull),c=op(0,1);
  out(((u64)a<<32)|b);out(c);
  sys(93,0,0,0);
}
