typedef unsigned int uint32_t; typedef int int32_t; typedef unsigned long uint64_t;
static inline uint32_t f32_bits(float v){ uint32_t u; __builtin_memcpy(&u,&v,4); return u; }
static inline float f32_from_bits(uint32_t u){ float v; __builtin_memcpy(&v,&u,4); return v; }
void *memcpy(void*d,const void*s,unsigned long n){ char*a=d; const char*b=s; while(n--)*a++=*b++; return d; }
static int isnan_(float x){ return x!=x; }
static int isinf_(float x){ return (f32_bits(x)&0x7fffffffu)==0x7f800000u; }
static float fma_(float a,float b,float c){ float r; __asm__("fmadd %s0,%s1,%s2,%s3":"=w"(r):"w"(a),"w"(b),"w"(c)); return r; }
static int a64_nan2(float a, float b, float* out) {
    const uint32_t ua = f32_bits(a), ub = f32_bits(b);
    const int na = isnan_(a), nb = isnan_(b);
    if (!na && !nb) return 0;
    const int sa = na && !(ua & 0x400000u), sb = nb && !(ub & 0x400000u);
    if (sa) *out = f32_from_bits(ua | 0x400000u);
    else if (sb) *out = f32_from_bits(ub | 0x400000u);
    else if (na) *out = a;
    else *out = b;
    return 1;
}
float frecps_f32(float a, float b) {
    float n; 
    if (a64_nan2(-a, b, &n)) return n;
    if ((isinf_(a) && b == 0.0f) || (a == 0.0f && isinf_(b))) return 2.0f;
    return fma_(-a, b, 2.0f);
}
float frsqrts_f32(float a, float b) {
    float n; 
    if (a64_nan2(-a, b, &n)) return n;
    if ((isinf_(a) && b == 0.0f) || (a == 0.0f && isinf_(b))) return 1.5f;
    return fma_(-a, b, 3.0f) * 0.5f;
}
static float hw_recps(float a,float b){ float r; __asm__("frecps %s0,%s1,%s2":"=w"(r):"w"(a),"w"(b)); return r; }
static float hw_rsqrts(float a,float b){ float r; __asm__("frsqrts %s0,%s1,%s2":"=w"(r):"w"(a),"w"(b)); return r; }
static void wr(const char*s,long n){ register long x0 __asm__("x0")=1; register const char*x1 __asm__("x1")=s; register long x2 __asm__("x2")=n; register long x8 __asm__("x8")=64; __asm__ volatile("svc #0":"+r"(x0):"r"(x1),"r"(x2),"r"(x8):"memory"); }
static void hex(const char*tag,uint32_t a,uint32_t b,uint32_t c,uint32_t d){ char buf[80]; int p=0; while(*tag)buf[p++]=*tag++; uint32_t v[4]={a,b,c,d}; for(int k=0;k<4;k++){buf[p++]=' '; for(int i=7;i>=0;i--)buf[p++]="0123456789abcdef"[(v[k]>>(4*i))&15];} buf[p++]='\n'; wr(buf,p); }
static uint64_t st=0x9e3779b97f4a7c15ull; static uint32_t rnd(void){ st^=st<<13; st^=st>>7; st^=st<<17; return (uint32_t)st; }
static const uint32_t sp[]={0,0x80000000,0x7f800000,0xff800000,0x7fc00000,0x7f800001,0xffc12345,0x7fa00000,1,0x807fffff,0x3f800000,0x40400000,0x7f7fffff,0xff7fffff,0x00800000};
static uint32_t pick(void){ uint32_t r=rnd(); switch(r&7){ case 0: return sp[(r>>3)%15]; case 1: return (r&0x807fffff)|0x3f000000; default: return rnd(); } }
void _start(void){
  uint64_t b1=0,b2=0;
  for(uint64_t i=0;i<200000000ull;i++){
    uint32_t ua=pick(), ub=pick();
    if(i%3==0){ /* a b near 1 or 3 */ float a=f32_from_bits((rnd()&0x7fffff)|0x3f800000); float b=f32_from_bits(f32_bits(1.0f/a)+(rnd()%5)-2); ua=f32_bits(a); ub=f32_bits(b*((i&4)?3.0f:2.0f)); }
    float a=f32_from_bits(ua), b=f32_from_bits(ub);
    uint32_t h=f32_bits(hw_recps(a,b)), p=f32_bits(frecps_f32(a,b));
    if(h!=p){ if(b1<10) hex("recps",ua,ub,h,p); b1++; }
    h=f32_bits(hw_rsqrts(a,b)); p=f32_bits(frsqrts_f32(a,b));
    if(h!=p){ if(b2<10) hex("rsqrts",ua,ub,h,p); b2++; }
  }
  hex("done",(uint32_t)b1,(uint32_t)b2,0,0);
  __asm__ volatile("mov x0,#0\n mov x8,#93\n svc #0");
}
