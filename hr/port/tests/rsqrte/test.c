typedef unsigned int uint32_t; typedef int int32_t; typedef unsigned long uint64_t;
static inline uint32_t f32_bits(float v){ uint32_t u; __builtin_memcpy(&u,&v,4); return u; }
static inline float f32_from_bits(uint32_t u){ float v; __builtin_memcpy(&v,&u,4); return v; }
void *memcpy(void*d,const void*s,unsigned long n){ char*a=d; const char*b=s; while(n--)*a++=*b++; return d; }
float frsqrte_f32(float x) {
    const uint32_t u = f32_bits(x);
    const uint32_t sign = u & 0x80000000u;
    const uint32_t abs = u & 0x7fffffffu;
    if (abs > 0x7f800000u) return f32_from_bits(u | 0x400000u);   // NaN: quieted
    if (abs == 0) return f32_from_bits(sign | 0x7f800000u);         // zero: infinity of its sign
    if (sign) return f32_from_bits(0x7fc00000u);                    // negative: the default NaN
    if (abs == 0x7f800000u) return 0.0f;                            // +infinity: +0
    int32_t exp = (int32_t)(abs >> 23);
    uint64_t fraction = (uint64_t)(abs & 0x7fffffu) << 29;          // 52 bits
    if (exp == 0) {
        while (!(fraction >> 51 & 1)) {
            fraction = (fraction << 1) & ((1ull << 52) - 1);
            exp--;
        }
        fraction = (fraction << 1) & ((1ull << 52) - 1);
    }
    uint32_t scaled;
    if (!(exp & 1)) scaled = 0x100u | (uint32_t)(fraction >> 44 & 0xff);   // '1':fraction<51:44>
    else scaled = 0x80u | (uint32_t)(fraction >> 45 & 0x7f);              // '01':fraction<51:45>
    const int32_t result_exp = (380 - exp) / 2;
    // RecipSqrtEstimate (ARMv8.0)
    uint32_t a = scaled;
    if (a < 256) a = a * 2 + 1;
    else {
        a = (a >> 1) << 1;
        a = (a + 1) * 2;
    }
    uint32_t b = 512;
    while ((uint64_t)a * (b + 1) * (b + 1) < (1ull << 28)) b++;
    const uint32_t estimate = (b + 1) / 2;
    return f32_from_bits(((uint32_t)result_exp & 0xff) << 23 | (estimate & 0xff) << 15);
}
float frecpe_f32(float x) {
    const uint32_t u = f32_bits(x);
    const uint32_t sign = u & 0x80000000u;
    const uint32_t abs = u & 0x7fffffffu;
    if (abs > 0x7f800000u) return f32_from_bits(u | 0x400000u);          // NaN: quieted
    if (abs == 0x7f800000u) return f32_from_bits(sign);                   // infinity: zero
    if (abs == 0) return f32_from_bits(sign | 0x7f800000u);               // zero: infinity
    if (abs < 0x00200000u) return f32_from_bits(sign | 0x7f800000u);      // |x| < 2^-128: overflow to infinity
    int32_t exp = (int32_t)(abs >> 23);
    uint64_t fraction = (uint64_t)(abs & 0x7fffffu) << 29;                // 52 bits
    if (exp == 0) {
        if (!(fraction >> 51 & 1)) {
            exp = -1;
            fraction = (fraction & ((1ull << 50) - 1)) << 2;
        } else {
            fraction = (fraction & ((1ull << 51) - 1)) << 1;
        }
    }
    const uint32_t scaled = 0x100u | (uint32_t)(fraction >> 44 & 0xff);  // UInt('1':fraction<51:44>)
    int32_t result_exp = 253 - exp;
    // RecipEstimate: a = 2a + 1, b = 2^19 / a, r = (b + 1) / 2
    const uint32_t a = scaled * 2 + 1;
    const uint32_t b = (1u << 19) / a;
    const uint32_t estimate = (b + 1) / 2;
    fraction = (uint64_t)(estimate & 0xff) << 44;
    if (result_exp == 0) {
        fraction = (1ull << 51) | (fraction >> 1);
    } else if (result_exp == -1) {
        fraction = (1ull << 50) | (fraction >> 2);
        result_exp = 0;
    }
    return f32_from_bits(sign | ((uint32_t)result_exp & 0xff) << 23 | (uint32_t)(fraction >> 29));
}
static float hw_rsqrte(float x){ float r; __asm__("frsqrte %s0, %s1":"=w"(r):"w"(x)); return r; }
static float hw_recpe(float x){ float r; __asm__("frecpe %s0, %s1":"=w"(r):"w"(x)); return r; }
static float hw_v4rsqrte(float x){ float r; __asm__("dup v16.4s, %w1\n frsqrte v16.4s, v16.4s\n mov %w0, v16.s[0]":"=r"(*(uint32_t*)&r):"r"(f32_bits(x)):"v16"); return r; }
static void wr(const char*s,long n){ register long x0 __asm__("x0")=1; register const char*x1 __asm__("x1")=s; register long x2 __asm__("x2")=n; register long x8 __asm__("x8")=64; __asm__ volatile("svc #0":"+r"(x0):"r"(x1),"r"(x2),"r"(x8):"memory"); }
static void hex(const char*tag,uint32_t a,uint32_t b,uint32_t c){ char buf[64]; int p=0; while(*tag)buf[p++]=*tag++; uint32_t v[3]={a,b,c}; for(int k=0;k<3;k++){buf[p++]=' '; for(int i=7;i>=0;i--)buf[p++]="0123456789abcdef"[(v[k]>>(4*i))&15];} buf[p++]='\n'; wr(buf,p); }
void _start(void){
  uint64_t bad1=0,bad2=0,bad3=0; uint32_t u=0;
  do {
    float x=f32_from_bits(u);
    uint32_t h=f32_bits(hw_rsqrte(x)), p=f32_bits(frsqrte_f32(x));
    if(h!=p){ if(bad1<8) hex("rsqrte",u,h,p); bad1++; }
    uint32_t h2=f32_bits(hw_recpe(x)), p2=f32_bits(frecpe_f32(x));
    if(h2!=p2){ if(bad2<8) hex("recpe",u,h2,p2); bad2++; }
    if((u & 0xfff)==0x123){ uint32_t h3=f32_bits(hw_v4rsqrte(x)); if(h3!=h){ if(bad3<8) hex("vec",u,h3,h); bad3++; } }
    u++;
  } while(u!=0);
  hex("done", (uint32_t)bad1,(uint32_t)bad2,(uint32_t)bad3);
  __asm__ volatile("mov x0,#0\n mov x8,#93\n svc #0");
}
