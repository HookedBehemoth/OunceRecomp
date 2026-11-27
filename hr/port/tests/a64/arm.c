// aarch64 freestanding: hashes of frecpe / fcvtzs / fmax / fmin / fmaxv over input sets; prints hex
typedef unsigned int u32; typedef unsigned long u64;
static long sys(long n,long a,long b,long c){register long x8 asm("x8")=n,x0 asm("x0")=a,x1 asm("x1")=b,x2 asm("x2")=c;asm volatile("svc 0":"+r"(x0):"r"(x8),"r"(x1),"r"(x2):"memory");return x0;}
static void out(u64 h){char b[17];for(int i=0;i<16;i++){int d=(h>>(60-4*i))&15;b[i]=d<10?'0'+d:'a'+d-10;}b[16]='\n';sys(64,1,(long)b,17);}
static inline u64 mix(u64 h,u32 v){h^=v;h*=0x100000001b3ull;return h;}
static inline u32 lcg(u32*s){*s=*s*1664525u+1013904223u;return *s;}
void _start(void){
  u64 h=0xcbf29ce484222325ull; u32 i=0;
  do{ float x,r; __builtin_memcpy(&x,&i,4); asm("frecpe %s0,%s1":"=w"(r):"w"(x)); u32 o;__builtin_memcpy(&o,&r,4); h=mix(h,o); i+=1; }while(i!=0);
  out(h);
  h=0xcbf29ce484222325ull; i=0;
  do{ float x; int r; __builtin_memcpy(&x,&i,4); asm("fcvtzs %w0,%s1":"=r"(r):"w"(x)); h=mix(h,(u32)r); i+=1; }while(i!=0);
  out(h);
  h=0xcbf29ce484222325ull; u32 s=1;
  for(u32 k=0;k<200000000u;k++){ u64 b=((u64)lcg(&s)<<32)|lcg(&s); if(k&1) b=(b&0xfff0000000000000ull)|((u64)(lcg(&s)&0xff)<<44); if((k&7)==3) b=0xc1e0000000000000ull+(lcg(&s)&0xfffff)*0x1000000ull;
    double x; int r; __builtin_memcpy(&x,&b,8); asm("fcvtzs %w0,%d1":"=r"(r):"w"(x)); h=mix(h,(u32)r); }
  out(h);
  static const u32 sp[]={0,0x80000000,0x7f800000,0xff800000,0x7fc00000,0xffc00001,0x7f800001,0xff812345,0x00000001,0x80000001,0x3f800000,0xbf800000,0x007fffff,0x7f7fffff};
  u64 hx=0xcbf29ce484222325ull, hn=hx, hv=hx; s=7;
  for(u32 k=0;k<100000000u;k++){ u32 a=lcg(&s),b=lcg(&s),c=lcg(&s),d=lcg(&s);
    if(k&1){a=sp[a%14];} if(k&2){b=sp[b%14];} if((k&12)==4){c=sp[c%14];d=sp[d%14];}
    if((k&15)==9){b=a^0x80000000;}
    float fa,fb,fc,fd,r1,r2; __builtin_memcpy(&fa,&a,4);__builtin_memcpy(&fb,&b,4);__builtin_memcpy(&fc,&c,4);__builtin_memcpy(&fd,&d,4);
    asm("fmax %s0,%s1,%s2":"=w"(r1):"w"(fa),"w"(fb)); asm("fmin %s0,%s1,%s2":"=w"(r2):"w"(fa),"w"(fb));
    u32 o1,o2; __builtin_memcpy(&o1,&r1,4);__builtin_memcpy(&o2,&r2,4); hx=mix(hx,o1); hn=mix(hn,o2);
    u32 v[4]={a,b,c,d}; float r3; asm("ld1 {v16.4s},[%1]\n fmaxv %s0,v16.4s":"=w"(r3):"r"(v):"v16","memory"); u32 o3;__builtin_memcpy(&o3,&r3,4); hv=mix(hv,o3);
  }
  out(hx);out(hn);out(hv);
  sys(93,0,0,0);
}
