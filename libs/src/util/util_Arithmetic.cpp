#include <cstring>
#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Math.h"

namespace nn::util {

namespace {

constexpr f32 kPi = 3.14159265358979323846f;
constexpr f32 kHalfPi = 1.57079632679489661923f;
constexpr f32 kTwoPi = 6.28318530717958647692f;
constexpr f32 kInvTwoPi = 0.15915494309189533577f;

constexpr u32 kOneBits = 0x3f800000u;
constexpr u32 kMinNormalBits = 0x00800000u;
constexpr u32 kInfBits = 0x7f800000u;
constexpr u32 kNegInfBits = 0xff800000u;
constexpr u32 kDefaultNaNBits = 0x7fc00000u;

inline u32 FloatToBits(f32 x) {
    return __builtin_bit_cast(u32, x);
}

inline f32 BitsToFloat(u32 u) {
    return __builtin_bit_cast(f32, u);
}

inline u64 DoubleToBits(f64 x) {
    return __builtin_bit_cast(u64, x);
}

inline f64 BitsToDouble(u64 u) {
    return __builtin_bit_cast(f64, u);
}

inline f32 InvalidFloat(f32 x) {
    const u32 b = FloatToBits(x);
    if ((b & 0x7fffffffu) > kInfBits) {
        return BitsToFloat(b | 0x00400000u);
    }
    return BitsToFloat(kDefaultNaNBits);
}

inline f32 RoundNearestF32(f32 x) {
    return static_cast<f32>(static_cast<s64>(x >= 0.0f ? (x + 0.5f) : (x - 0.5f)));
}

inline f64 RoundAwayFromZero(f64 x) {
    return static_cast<f64>(static_cast<s64>(x >= 0.0 ? (x + 0.5) : (x - 0.5)));
}

inline f64 FloorDouble(f64 x) {
    if (x >= 4503599627370496.0 || x <= -4503599627370496.0) return x;
    const s64 i = static_cast<s64>(x);
    const f64 d = static_cast<f64>(i);
    return x < d ? (d - 1.0) : d;
}

inline s32 DoubleToS32Trunc(f64 d) {
    if (d >= 2147483647.0) return 0x7fffffff;
    if (d <= -2147483648.0) return static_cast<s32>(0x80000000u);
    return static_cast<s32>(d);
}

// --- Log table & constants ---

struct LogEntry {
    f64 invC;
    f64 logC;
};

constexpr LogEntry kLogTable[16] = {
    {0x1.661ec79f8f3bep+0, -0x1.57bf7808caadep-2}, {0x1.571ed4aaf883dp+0, -0x1.2bef0a7c06ddbp-2},
    {0x1.49539f0f010b0p+0, -0x1.01eae7f513a67p-2}, {0x1.3c995b0b80385p+0, -0x1.b31d8a68224e9p-3},
    {0x1.30d190c8864a5p+0, -0x1.6574f0ac07758p-3}, {0x1.25e227b0b8ea0p+0, -0x1.1aa2bc79c8100p-3},
    {0x1.1bb4a4a1a343fp+0, -0x1.a4e76ce8c0e5ep-4}, {0x1.12358f08ae5bap+0, -0x1.1973c5a611cccp-4},
    {0x1.0953f419900a7p+0, -0x1.252f438e10c1ep-5}, {0x1.0000000000000p+0, 0x0.0p+0},
    {0x1.e608cfd9a47acp-1, 0x1.aa5aa5df25984p-5},  {0x1.ca4b31f026aa0p-1, 0x1.c5e53aa362eb4p-4},
    {0x1.b2036576afce6p-1, 0x1.526e57720db08p-3},  {0x1.9c2d163a1aa2dp-1, 0x1.bc2860d224770p-3},
    {0x1.886e6037841edp-1, 0x1.1058bc8a07ee1p-2},  {0x1.767dcf5534862p-1, 0x1.4043057b6ee09p-2},
};
constexpr f64 kLn2 = 0x1.62e42fefa39efp-1;
constexpr f64 kLogPoly0 = -0x1.00ea348b88334p-2;
constexpr f64 kLogPoly1 = 0x1.5575b0be00b6ap-2;
constexpr f64 kLogPoly2 = -0x1.ffffef20a4123p-2;

// --- Exp / Pow tables & constants ---

struct Log2Entry {
    f64 invC;
    f64 log2C;
};

constexpr Log2Entry kLog2Table[16] = {
    {0x1.661ec79f8f3bep+0, -0x1.efec65b963019p+3}, {0x1.571ed4aaf883dp+0, -0x1.b0b6832d4fca4p+3},
    {0x1.49539f0f010b0p+0, -0x1.7418b0a1fb77bp+3}, {0x1.3c995b0b80385p+0, -0x1.39de91a6dcf7bp+3},
    {0x1.30d190c8864a5p+0, -0x1.01d9bf3f2b631p+3}, {0x1.25e227b0b8ea0p+0, -0x1.97c1d1b3b7af0p+2},
    {0x1.1bb4a4a1a343fp+0, -0x1.2f9e393af3c9fp+2}, {0x1.12358f08ae5bap+0, -0x1.960cbbf788d5cp+1},
    {0x1.0953f419900a7p+0, -0x1.a6f9db6475fcep+0}, {0x1.0000000000000p+0, 0x0.0p+0},
    {0x1.e608cfd9a47acp-1, 0x1.338ca9f24f53dp+1},  {0x1.ca4b31f026aa0p-1, 0x1.476a9543891bap+2},
    {0x1.b2036576afce6p-1, 0x1.e840b4ac4e4d2p+2},  {0x1.9c2d163a1aa2dp-1, 0x1.40645f0c6651cp+3},
    {0x1.886e6037841edp-1, 0x1.88e9c2c1b9ff8p+3},  {0x1.767dcf5534862p-1, 0x1.ce0a44eb17bccp+3},
};
constexpr f64 kLog2A0 = 0x1.27616c9496e0bp+3;
constexpr f64 kLog2A1 = -0x1.71969a075c67ap+3;
constexpr f64 kLog2A2 = 0x1.ec70a6ca7baddp+3;
constexpr f64 kLog2A3 = -0x1.7154748bef6c8p+4;
constexpr f64 kLog2A4 = 0x1.71547652ab82bp+5;

constexpr u64 kExp2Table[32] = {
    0x3ff0000000000000ull, 0x3fefd9b0d3158574ull, 0x3fefb5586cf9890full, 0x3fef9301d0125b51ull,
    0x3fef72b83c7d517bull, 0x3fef54873168b9aaull, 0x3fef387a6e756238ull, 0x3fef1e9df51fdee1ull,
    0x3fef06fe0a31b715ull, 0x3feef1a7373aa9cbull, 0x3feedea64c123422ull, 0x3feece086061892dull,
    0x3feebfdad5362a27ull, 0x3feeb42b569d4f82ull, 0x3feeab07dd485429ull, 0x3feea47eb03a5585ull,
    0x3feea09e667f3bcdull, 0x3fee9f75e8ec5f74ull, 0x3feea11473eb0187ull, 0x3feea589994cce13ull,
    0x3feeace5422aa0dbull, 0x3feeb737b0cdc5e5ull, 0x3feec49182a3f090ull, 0x3feed503b23e255dull,
    0x3feee89f995ad3adull, 0x3feeff76f2fb5e47ull, 0x3fef199bdd85529cull, 0x3fef3720dcef9069ull,
    0x3fef5818dcfba487ull, 0x3fef7c97337b9b5full, 0x3fefa4afa2a490daull, 0x3fefd0765b6e4540ull,
};
constexpr f64 kExp2C0 = 0x1.c6af84b912394p-20;
constexpr f64 kExp2C1 = 0x1.ebfce50fac4f3p-13;
constexpr f64 kExp2C2 = 0x1.62e42ff0c52d6p-6;
constexpr f64 kInvLn2x32 = 0x1.71547652b82fep+5;

constexpr u64 kExpOverflowBoundBits = 0x40afffffffd1d571ull;
constexpr u64 kExpUnderflowBoundBits = 0xc0b2c00000000000ull;
constexpr u64 kExpBigTopBits = 0x40af800000000000ull;

f32 Exp2Scaled(f64 scaledLog2, u32 signBias) {
    if ((DoubleToBits(scaledLog2) & 0x7fff800000000000ull) >= kExpBigTopBits) {
        if (!(scaledLog2 <= BitsToDouble(kExpOverflowBoundBits))) {
            return BitsToFloat(signBias == 0 ? kInfBits : kNegInfBits);
        }
        if (!(scaledLog2 > BitsToDouble(kExpUnderflowBoundBits))) {
            return signBias == 0 ? 0.0f : -0.0f;
        }
    }
    const f64 kd = RoundAwayFromZero(scaledLog2);
    const s64 ki = static_cast<s64>(kd);
    const f64 rr = scaledLog2 - kd;
    const u64 t0 = kExp2Table[static_cast<u64>(ki) & 0x1fu];
    const u32 e = static_cast<u32>(ki) + signBias;
    const u64 t = t0 + (static_cast<u64>(e) << 47);
    const f64 zz = kExp2C0 * rr + kExp2C1;
    const f64 rr2 = rr * rr;
    f64 yy = kExp2C2 * rr + 1.0;
    yy = zz * rr2 + yy;
    yy *= BitsToDouble(t);
    return static_cast<f32>(yy);
}

f32 PowCore(u32 ix, f32 y, u32 signBias) {
    const f64 yd = static_cast<f64>(y);
    const u32 tmp = ix - 0x3f330000u;
    const u32 i = (tmp >> 19) & 0xfu;
    const u32 top = tmp & 0xff800000u;
    const u32 iz = ix - top;
    const s32 k = static_cast<s32>(top) >> 18;
    const f64 z = static_cast<f64>(BitsToFloat(iz));
    const f64 r = z * kLog2Table[i].invC - 1.0;
    const f64 y0 = kLog2Table[i].log2C + static_cast<f64>(k);
    const f64 r2 = r * r;
    const f64 p0 = kLog2A0 * r + kLog2A1;
    const f64 p1 = kLog2A2 * r + kLog2A3;
    f64 q = kLog2A4 * r + y0;
    const f64 r4 = r2 * r2;
    q = p1 * r2 + q;
    q = p0 * r4 + q;
    return Exp2Scaled(q * yd, signBias);
}

// --- SinCos tables & helpers ---

struct SincosTable {
    f64 c0, c1, c2, c3, c4;
    f64 s1, s2, s3;
};

constexpr f64 kQuadSign[4] = {1.0, -1.0, -1.0, 1.0};
constexpr f64 kHpiInv = 0x1.45f306dc9c883p-1;
constexpr f64 kHpi = 0x1.921fb54442d18p+0;
constexpr f64 kPi63 = 0x1.921fb54442d18p-62;

constexpr SincosTable kSincosTable0 = {
    0x1.0000000000000p+0,
    -0x1.ffffffd0c621cp-2,
    0x1.55553e1068f19p-5,
    -0x1.6c087e89a359dp-10,
    0x1.99343027bf8c3p-16,
    -0x1.555545995a603p-3,
    0x1.1107605230bc4p-7,
    -0x1.994eb3774cf24p-13,
};

constexpr SincosTable kSincosTable1 = {
    -0x1.0000000000000p+0,
    0x1.ffffffd0c621cp-2,
    -0x1.55553e1068f19p-5,
    0x1.6c087e89a359dp-10,
    -0x1.99343027bf8c3p-16,
    -0x1.555545995a603p-3,
    0x1.1107605230bc4p-7,
    -0x1.994eb3774cf24p-13,
};

constexpr u32 kInvPio4[24] = {
    0x000000a2u, 0x0000a2f9u, 0x00a2f983u, 0xa2f9836eu, 0xf9836e4eu, 0x836e4e44u, 0x6e4e4415u, 0x4e441529u,
    0x441529fcu, 0x1529fc27u, 0x29fc2757u, 0xfc2757d1u, 0x2757d1f5u, 0x57d1f534u, 0xd1f534ddu, 0xf534ddc0u,
    0x34ddc0dbu, 0xddc0db62u, 0xc0db6295u, 0xdb629599u, 0x6295993cu, 0x95993c43u, 0x993c4390u, 0x3c439041u,
};

void SincosPoly(f64 xs, f64 x2, const SincosTable& p, f32* pFirst, f32* pSecond) {
    const f64 x3 = xs * x2;
    const f64 x4 = x2 * x2;
    const f64 c2 = x2 * p.c4 + p.c3;
    const f64 s1 = x2 * p.s3 + p.s2;
    f64 cs = x2 * p.c1 + p.c0;
    const f64 x5 = x2 * x3;
    const f64 x6 = x2 * x4;
    f64 sn = x3 * p.s1 + xs;
    sn = x5 * s1 + sn;
    cs = x4 * p.c2 + cs;
    *pFirst = static_cast<f32>(sn);
    cs = x6 * c2 + cs;
    *pSecond = static_cast<f32>(cs);
}

// --- Tan tables & helpers ---

constexpr f64 kTanT0 = 0x1.5554d3418c99fp-2;
constexpr f64 kTanT1 = 0x1.112fd38999f72p-3;
constexpr f64 kTanT2 = 0x1.b54c91d865afep-5;
constexpr f64 kTanT3 = 0x1.91df3908c33cep-6;
constexpr f64 kTanT4 = 0x1.85dadfcecf44ep-9;
constexpr f64 kTanT5 = 0x1.362b9bf971bcdp-7;

constexpr f64 kPio2x1[2] = {-0x1.921fb54442d18p+0, 0x1.921fb54442d18p+0};
constexpr f64 kPio2x2[2] = {-0x1.921fb54442d18p+1, 0x1.921fb54442d18p+1};
constexpr f64 kPio2x3[2] = {-0x1.2d97c7f3321d2p+2, 0x1.2d97c7f3321d2p+2};
constexpr f64 kPio2x4[2] = {-0x1.921fb54442d18p+2, 0x1.921fb54442d18p+2};

constexpr f64 kToInt = 0x1.8p52;
constexpr f64 kNegPio2Hi = -0x1.921fb5p+0;
constexpr f64 kNegPio2Lo = -0x1.110b4611a6263p-26;
constexpr f64 kNegPio4 = -0x1.921fb6p-1;
constexpr f64 kPio4 = 0x1.921fb6p-1;

f32 TanKernel(f64 x, s32 odd) {
    const f64 z = x * x;
    f64 r = z * kTanT5 + kTanT4;
    const f64 s = x * z;
    const f64 t = z * kTanT3 + kTanT2;
    const f64 w = z * z;
    const f64 u = z * kTanT1 + kTanT0;
    r = w * r + t;
    f64 y = s * u + x;
    const f64 sw = s * w;
    y = sw * r + y;
    if (odd != 0) y = -1.0 / y;
    return static_cast<f32>(y);
}

constexpr s32 kInitJk[4] = {3, 4, 4, 6};

constexpr s32 kIpio2[690] = {
    0xa2f983, 0x6e4e44, 0x1529fc, 0x2757d1, 0xf534dd, 0xc0db62, 0x95993c, 0x439041, 0xfe5163, 0xabdebb,
    0xc561b7, 0x246e3a, 0x424dd2, 0xe00649, 0x2eea09, 0xd1921c, 0xfe1deb, 0x1cb129, 0xa73ee8, 0x8235f5,
    0x2ebb44, 0x84e99c, 0x7026b4, 0x5f7e41, 0x3991d6, 0x398353, 0x39f49c, 0x845f8b, 0xbdf928, 0x3b1ff8,
    0x97ffde, 0x05980f, 0xef2f11, 0x8b5a0a, 0x6d1f6d, 0x367ecf, 0x27cb09, 0xb74f46, 0x3f669e, 0x5fea2d,
    0x7527ba, 0xc7ebe5, 0xf17b3d, 0x0739f7, 0x8a5292, 0xea6bfb, 0x5fb11f, 0x8d5d08, 0x560330, 0x46fc7b,
    0x6babf0, 0xcfbc20, 0x9af436, 0x1da9e3, 0x91615e, 0xe61b08, 0x659985, 0x5f14a0, 0x68408d, 0xffd880,
    0x4d7327, 0x310606, 0x1556ca, 0x73a8c9, 0x60e27b, 0xc08c6b, 0x47c419, 0xc367cd, 0xdce809, 0x2a8359,
    0xc4768b, 0x961ca6, 0xddaf44, 0xd15719, 0x053ea5, 0xff0705, 0x3f7e33, 0xe832c2, 0xde4f98, 0x327dbb,
    0xc33d26, 0xef6b1e, 0x5ef89f, 0x3a1f35, 0xcaf27f, 0x1d87f1, 0x21907c, 0x7c246a, 0xfa6ed5, 0x772d30,
    0x433b15, 0xc614b5, 0x9d19c3, 0xc2c4ad, 0x414d2c, 0x5d000c, 0x467d86, 0x2d71e3, 0x9ac69b, 0x006233,
    0x7cd2b4, 0x97a7b4, 0xd55537, 0xf63ed7, 0x1810a3, 0xfc764d, 0x2a9d64, 0xabd770, 0xf87c63, 0x57b07a,
    0xe71517, 0x5649c0, 0xd9d63b, 0x3884a7, 0xcb2324, 0x778ad6, 0x23545a, 0xb91f00, 0x1b0af1, 0xdfce19,
    0xff319f, 0x6a1e66, 0x615799, 0x47fbac, 0xd87f7e, 0xb76522, 0x89e832, 0x60bfe6, 0xcdc4ef, 0x09366c,
    0xd43f5d, 0xd7de16, 0xde3b58, 0x929bde, 0x2822d2, 0xe88628, 0x4d58e2, 0x32cac6, 0x16e308, 0xcb7de0,
    0x50c017, 0xa71df3, 0x5be018, 0x34132e, 0x621283, 0x014883, 0x5b8ef5, 0x7fb0ad, 0xf2e91e, 0x434a48,
    0xd36710, 0xd8ddaa, 0x425fae, 0xce616a, 0xa4280a, 0xb499d3, 0xf2a606, 0x7f775c, 0x83c2a3, 0x883c61,
    0x78738a, 0x5a8caf, 0xbdd76f, 0x63a62d, 0xcbbff4, 0xef818d, 0x67c126, 0x45ca55, 0x36d9ca, 0xd2a828,
    0x8d61c2, 0x77c912, 0x142604, 0x9b4612, 0xc459c4, 0x44c5c8, 0x91b24d, 0xf31700, 0xad43d4, 0xe54929,
    0x10d5fd, 0xfcbe00, 0xcc941e, 0xeece70, 0xf53e13, 0x80f1ec, 0xc3e7b3, 0x28f8c7, 0x940593, 0x3e71c1,
    0xb3092e, 0xf3450b, 0x9c1288, 0x7b20ab, 0x9fb52e, 0xc29247, 0x2f327b, 0x6d550c, 0x90a772, 0x1fe76b,
    0x96cb31, 0x4a1679, 0xe27941, 0x89dff4, 0x9794e8, 0x84e6e2, 0x973199, 0x6bed88, 0x365f5f, 0x0efdbb,
    0xb49a48, 0x6ca467, 0x427271, 0x325d8d, 0xb8159f, 0x09e5bc, 0x25318d, 0x3974f7, 0x1c0530, 0x010c0d,
    0x68084b, 0x58ee2c, 0x90aa47, 0x02e774, 0x24d6bd, 0xa67df7, 0x72486e, 0xef169f, 0xa6948e, 0xf691b4,
    0x5153d1, 0xf20acf, 0x339820, 0x7e4bf5, 0x6863b2, 0x5f3edd, 0x035d40, 0x7f8985, 0x295255, 0xc06437,
    0x10d86d, 0x324832, 0x754c5b, 0xd4714e, 0x6e5445, 0xc1090b, 0x69f52a, 0xd56614, 0x9d0727, 0x50045d,
    0xdb3bb4, 0xc576ea, 0x17f987, 0x7d6b49, 0xba271d, 0x296996, 0xacccc6, 0x5414ad, 0x6ae290, 0x89d988,
    0x50722c, 0xbea404, 0x940777, 0x7030f3, 0x27fc00, 0xa871ea, 0x49c266, 0x3de064, 0x83dd97, 0x973fa3,
    0xfd9443, 0x8c860d, 0xde4131, 0x9d3992, 0x8c70dd, 0xe7b717, 0x3bdf08, 0x2b3715, 0xa0805c, 0x93805a,
    0x921110, 0xd8e80f, 0xaf806c, 0x4bffdb, 0x0f9038, 0x761859, 0x15a562, 0xbbcb61, 0xb989c7, 0xbd4010,
    0x04f2d2, 0x277549, 0xf6b6eb, 0xbb22db, 0xaa140a, 0x2f2689, 0x768364, 0x333b09, 0x1a940e, 0xaa3a51,
    0xc2a31d, 0xaeedaf, 0x12265c, 0x4dc26d, 0x9c7a2d, 0x9756c0, 0x833f03, 0xf6f009, 0x8c402b, 0x99316d,
    0x07b439, 0x15200c, 0x5bc3d8, 0xc492f5, 0x4badc6, 0xa5ca4e, 0xcd37a7, 0x36a9e6, 0x9492ab, 0x6842dd,
    0xde6319, 0xef8c76, 0x528b68, 0x37dbfc, 0xaba1ae, 0x3115df, 0xa1ae00, 0xdafb0c, 0x664d64, 0xb705ed,
    0x306529, 0xbf5657, 0x3aff47, 0xb9f96a, 0xf3be75, 0xdf9328, 0x3080ab, 0xf68c66, 0x15cb04, 0x0622fa,
    0x1de4d9, 0xa4b33d, 0x8f1b57, 0x09cd36, 0xe9424e, 0xa4be13, 0xb52333, 0x1aaaf0, 0xa8654f, 0xa5c1d2,
    0x0f3f0b, 0xcd785b, 0x76f923, 0x048b7b, 0x721789, 0x53a6c6, 0xe26e6f, 0x00ebef, 0x584a9b, 0xb7dac4,
    0xba66aa, 0xcfcf76, 0x1d02d1, 0x2df1b1, 0xc1998c, 0x77adc3, 0xda4886, 0xa05df7, 0xf480c6, 0x2ff0ac,
    0x9aecdd, 0xbc5c3f, 0x6dded0, 0x1fc790, 0xb6db2a, 0x3a25a3, 0x9aaf00, 0x9353ad, 0x0457b6, 0xb42d29,
    0x7e804b, 0xa707da, 0x0eaa76, 0xa1597b, 0x2a1216, 0x2db7dc, 0xfde5fa, 0xfedb89, 0xfdbe89, 0x6c76e4,
    0xfca906, 0x70803e, 0x156e85, 0xff87fd, 0x073e28, 0x336761, 0x86182a, 0xeabd4d, 0xafe7b3, 0x6e6d8f,
    0x396795, 0x5bbf31, 0x48d784, 0x16df30, 0x432dc7, 0x356125, 0xce70c9, 0xb8cb30, 0xfd6cbf, 0xa200a4,
    0xe46c05, 0xa0dd5a, 0x476f21, 0xd21262, 0x845cb9, 0x496170, 0xe0566b, 0x015299, 0x375550, 0xb7d51e,
    0xc4f133, 0x5f6e13, 0xe4305d, 0xa92e85, 0xc3b21d, 0x3632a1, 0xa4b708, 0xd4b1ea, 0x21f716, 0xe4698f,
    0x77ff27, 0x80030c, 0x2d408d, 0xa0cd4f, 0x99a520, 0xd3a2b3, 0x0a5d2f, 0x42f9b4, 0xcbda11, 0xd0be7d,
    0xc1db9b, 0xbd17ab, 0x81a2ca, 0x5c6a08, 0x17552e, 0x550027, 0xf0147f, 0x8607e1, 0x640b14, 0x8d4196,
    0xdebe87, 0x2afdda, 0xb6256b, 0x34897b, 0xfef305, 0x9ebfb9, 0x4f6a68, 0xa82a4a, 0x5ac44f, 0xbcf82d,
    0x985ad7, 0x95c7f4, 0x8d4d0d, 0xa63a20, 0x5f57a4, 0xb13f14, 0x953880, 0x0120cc, 0x86dd71, 0xb6dec9,
    0xf560bf, 0x11654d, 0x6b0701, 0xacb08c, 0xd0c0b2, 0x485551, 0x0efb1e, 0xc37295, 0x3b06a3, 0x3540c0,
    0x7bdc06, 0xcc45e0, 0xfa294e, 0xc8cad6, 0x41f3e8, 0xde647c, 0xd8649b, 0x31bed9, 0xc397a4, 0xd45877,
    0xc5e369, 0x13daf0, 0x3c3aba, 0x461846, 0x5f7555, 0xf5bdd2, 0xc6926e, 0x5d2eac, 0xed440e, 0x423e1c,
    0x87c461, 0xe9fd29, 0xf3d6e7, 0xca7c22, 0x35916f, 0xc5e008, 0x8dd7ff, 0xe26a6e, 0xc6fdb0, 0xc10893,
    0x745d7c, 0xb2ad6b, 0x9d6ecd, 0x7b723e, 0x6a11c6, 0xa9cff7, 0xdf7329, 0xbac9b5, 0x5100b7, 0x0db2e2,
    0x24ba74, 0x607de5, 0x8ad874, 0x2c150d, 0x0c1881, 0x94667e, 0x162901, 0x767a9f, 0xbefdfd, 0xef4556,
    0x367ed9, 0x13d9ec, 0xb9ba8b, 0xfc97c4, 0x27a831, 0xc36ef1, 0x36c594, 0x56a8d8, 0xb5a8b4, 0x0ecccf,
    0x2d8912, 0x34576f, 0x89562c, 0xe3ce99, 0xb920d6, 0xaa5e6b, 0x9c2a3e, 0xcc5f11, 0x4a0bfd, 0xfbf4e1,
    0x6d3b8e, 0x2c86e2, 0x84d4e9, 0xa9b4fc, 0xd1eeef, 0xc9352e, 0x61392f, 0x442138, 0xc8d91b, 0x0afc81,
    0x6a4afb, 0xd81c2f, 0x84b453, 0x8c994e, 0xcc2254, 0xdc552a, 0xd6c6c0, 0x96190b, 0xb8701a, 0x649569,
    0x605a26, 0xee523f, 0x0f117f, 0x11b5f4, 0xf5cbfc, 0x2dbc34, 0xeebc34, 0xcc5de8, 0x605edd, 0x9b8e67,
    0xef3392, 0xb817c9, 0x9b5861, 0xbc57e1, 0xc68351, 0x103ed8, 0x4871dd, 0xdd1c2d, 0xa118af, 0x462c21,
    0xd7f359, 0x987ad9, 0xc0549e, 0xfa864f, 0xfc0656, 0xae79e5, 0x362289, 0x22ad38, 0xdc9367, 0xaae855,
    0x382682, 0x9be7ca, 0xa40d51, 0xb13399, 0x0ed7a9, 0x480569, 0xf0b265, 0xa7887f, 0x974c88, 0x36d1f9,
    0xb39221, 0x4a827b, 0x21cf98, 0xdc9f40, 0x5547dc, 0x3a74e1, 0x42eb67, 0xdf9dfe, 0x5fd45e, 0xa4677b,
    0x7aacba, 0xa2f655, 0x23882b, 0x55ba41, 0x086e59, 0x862a21, 0x834739, 0xe6e389, 0xd49ee5, 0x40fb49,
    0xe956ff, 0xca0f1c, 0x8a59c5, 0x2bfa94, 0xc5c1d3, 0xcfc50f, 0xae5adb, 0x86c547, 0x624385, 0x3b8621,
    0x94792c, 0x876110, 0x7b4c2a, 0x1a2c80, 0x12bf43, 0x902688, 0x893c78, 0xe4c4a8, 0x7bdbe5, 0xc23ac4,
    0xeaf426, 0x8a67f7, 0xbf920d, 0x2ba365, 0xb1933d, 0x0b7cbd, 0xdc51a4, 0x63dd27, 0xdde169, 0x19949a,
    0x9529a8, 0x28ce68, 0xb4ed09, 0x209f44, 0xca984e, 0x638270, 0x237c7e, 0x32b90f, 0x8ef5a7, 0xe75614,
    0x08f121, 0x2a9db5, 0x4d7e6f, 0x5119a5, 0xabf9b5, 0xd6df82, 0x61dd96, 0x023616, 0x9f3ac4, 0xa1a283,
    0x6ded72, 0x7a8d39, 0xa9b882, 0x5c326b, 0x5b2746, 0xed3400, 0x7700d2, 0x55f4fc, 0x4d5901, 0x8071e0,
};

constexpr u64 kPio2Chunks[8] = {
    0x3ff921fb40000000ull, 0x3e74442d00000000ull, 0x3cf8469880000000ull, 0x3b78cc5160000000ull,
    0x39f01b8380000000ull, 0x387a252040000000ull, 0x36e3822280000000ull, 0x3569f31d00000000ull,
};

constexpr f64 kTwo24 = 16777216.0;
constexpr f64 kTwon24 = 5.9604644775390625e-08;

f64 ScalbnDouble(f64 x, s32 n) {
    f64 y = x;
    if (n >= 0x400) {
        y *= BitsToDouble(0x7fe0000000000000ull);
        if (static_cast<u32>(n) < 0x7ffu) {
            n -= 0x3ff;
        } else {
            n = (static_cast<u32>(n) < 0xbfdu ? n : 0xbfd) - 0x7fe;
            y *= BitsToDouble(0x7fe0000000000000ull);
        }
    } else if (n <= -0x3ff) {
        y *= BitsToDouble(0x0360000000000000ull);
        if (n > -0x7c8) {
            n += 0x3c9;
        } else {
            const s32 m = (n > -0xb90) ? n : -0xb90;
            n = m + 0x792;
            y *= BitsToDouble(0x0360000000000000ull);
        }
    }
    const u64 e = static_cast<u64>(static_cast<u32>(n + 0x3ff)) << 52;
    return y * BitsToDouble(e);
}

s32 RemPio2Large(const f64* x, f64* y, s32 e0, s32 nx, s32 prec) {
    s32 iq[20];
    f64 f[20];
    f64 fq[20] = {};
    f64 q[20];

    const s32 jk = kInitJk[prec];
    const s32 jp = jk;
    const s32 jx = nx - 1;
    s32 jv = (e0 - 3) / 24;
    if (jv < 0) jv = 0;
    s32 q0 = e0 - 24 * (jv + 1);

    s32 j = jv - jx;
    const s32 m = jx + jk;
    for (s32 i = 0; i <= m; ++i, ++j) {
        f[i] = j < 0 ? 0.0 : static_cast<f64>(kIpio2[j]);
    }

    for (s32 i = 0; i <= jk; ++i) {
        f64 fw = 0.0;
        for (j = 0; j <= jx; ++j) fw += x[j] * f[jx + i - j];
        q[i] = fw;
    }

    s32 jz = jk;
    s32 n = 0;
    s32 ih = 0;
    f64 z = 0.0;

    for (;;) {
        z = q[jz];
        for (s32 i = 0, jj = jz; jj > 0; ++i, --jj) {
            const f64 fw = static_cast<f64>(DoubleToS32Trunc(kTwon24 * z));
            iq[i] = DoubleToS32Trunc(z - fw * kTwo24);
            z = q[jj - 1] + fw;
        }

        z = ScalbnDouble(z, q0);
        z -= 8.0 * FloorDouble(z * 0.125);
        n = DoubleToS32Trunc(z);
        z -= static_cast<f64>(n);
        ih = 0;
        if (q0 > 0) {
            const s32 i = iq[jz - 1] >> (24 - q0);
            n += i;
            iq[jz - 1] -= i << (24 - q0);
            ih = iq[jz - 1] >> (23 - q0);
        } else if (q0 == 0) {
            ih = iq[jz - 1] >> 23;
        } else if (z >= 0.5) {
            ih = 2;
        }

        if (ih > 0) {
            n += 1;
            s32 carry = 0;
            for (s32 i = 0; i < jz; ++i) {
                const s32 val = iq[i];
                if (carry == 0) {
                    if (val != 0) {
                        carry = 1;
                        iq[i] = 0x1000000 - val;
                    }
                } else {
                    iq[i] = 0xffffff - val;
                }
            }
            if (q0 > 0) {
                if (q0 == 1) iq[jz - 1] &= 0x7fffff;
                else if (q0 == 2) iq[jz - 1] &= 0x3fffff;
            }
            if (ih == 2) {
                z = 1.0 - z;
                if (carry != 0) z -= ScalbnDouble(1.0, q0);
            }
        }

        if (z == 0.0) {
            s32 mask = 0;
            for (s32 i = jz - 1; i >= jk; --i) mask |= iq[i];
            if (mask == 0) {
                s32 k = 1;
                while (iq[jk - k] == 0) ++k;
                for (s32 i = jz + 1; i <= jz + k; ++i) {
                    f[jx + i] = static_cast<f64>(kIpio2[jv + i]);
                    f64 fw = 0.0;
                    for (j = 0; j <= jx; ++j) fw += x[j] * f[jx + i - j];
                    q[i] = fw;
                }
                jz += k;
                continue;
            }
        }
        break;
    }

    if (z == 0.0) {
        jz -= 1;
        q0 -= 24;
        while (iq[jz] == 0) {
            --jz;
            q0 -= 24;
        }
    } else {
        z = ScalbnDouble(z, -q0);
        if (z >= kTwo24) {
            const f64 fw = static_cast<f64>(DoubleToS32Trunc(kTwon24 * z));
            iq[jz] = DoubleToS32Trunc(z - fw * kTwo24);
            jz += 1;
            q0 += 24;
            iq[jz] = DoubleToS32Trunc(fw);
        } else {
            iq[jz] = DoubleToS32Trunc(z);
        }
    }

    f64 fw = ScalbnDouble(1.0, q0);
    for (s32 i = jz; i >= 0; --i) {
        q[i] = fw * static_cast<f64>(iq[i]);
        fw *= kTwon24;
    }

    for (s32 i = jz; i >= 0; --i) {
        fw = 0.0;
        for (s32 k = 0; k <= jp && k <= jz - i; ++k) {
            fw += BitsToDouble(kPio2Chunks[k]) * q[i + k];
        }
        fq[jz - i] = fw;
    }

    fw = 0.0;
    for (s32 i = jz; i >= 0; --i) fw += fq[i];
    y[0] = ih == 0 ? fw : -fw;
    return n & 7;
}

s32 RemPio2(f32 x, f64* pOutY) {
    const u32 bits = FloatToBits(x);
    const u32 ix = bits & 0x7fffffffu;
    if (ix <= 0x4dc90fdau) {
        const f64 xd = static_cast<f64>(x);
        f64 fn = xd * kHpiInv + kToInt;
        fn -= kToInt;
        s32 n = DoubleToS32Trunc(fn);
        f64 r = fn * kNegPio2Hi + xd;
        r = fn * kNegPio2Lo + r;
        *pOutY = r;
        f64 step = 0.0;
        if (r < kNegPio4) {
            step = -1.0;
            n = static_cast<s32>(static_cast<u32>(n) - 1u);
        } else if (r > kPio4) {
            step = 1.0;
            n = static_cast<s32>(static_cast<u32>(n) + 1u);
        } else {
            return n;
        }
        fn += step;
        r = fn * kNegPio2Hi + xd;
        r = fn * kNegPio2Lo + r;
        *pOutY = r;
        return n;
    }

    const u32 e = ix >> 23;
    if (e >= 0xffu) {
        *pOutY = static_cast<f64>(InvalidFloat(x));
        return 0;
    }

    const s32 e0 = static_cast<s32>(e) - 0x96;
    const f64 tx = static_cast<f64>(BitsToFloat(ix - (static_cast<u32>(e0) << 23)));
    f64 ty = 0.0;
    const s32 n = RemPio2Large(&tx, &ty, e0, 1, 0);
    if ((bits >> 31) != 0) {
        *pOutY = -ty;
        return static_cast<s32>(0u - static_cast<u32>(n));
    }
    *pOutY = ty;
    return n;
}

}  // namespace

f32 Sqrt(f32 x) {
    return nn::util::math::sqrt(x);
}

f32 Log(f32 x) {
    u32 ix = FloatToBits(x);
    if (ix == kOneBits) return 0.0f;
    if (ix - kMinNormalBits >= kInfBits - kMinNormalBits) {
        if ((ix << 1) == 0u) return BitsToFloat(kNegInfBits);
        if (ix == kInfBits) return x;
        if ((ix >> 31) != 0 || ((ix << 1) >> 24) >= 0xffu) return InvalidFloat(x);
        ix = FloatToBits(x * BitsToFloat(0x4b000000u)) - (23u << 23);
    }

    const u32 tmp = ix - 0x3f330000u;
    const u32 i = (tmp >> 19) & 0xfu;
    const s32 k = static_cast<s32>(tmp) >> 23;
    const u32 iz = ix - (tmp & 0xff800000u);
    const f64 z = static_cast<f64>(BitsToFloat(iz));
    const f64 r = z * kLogTable[i].invC - 1.0;
    const f64 y0 = static_cast<f64>(k) * kLn2 + kLogTable[i].logC;
    f64 y = kLogPoly1 * r + kLogPoly2;
    const f64 r2 = r * r;
    const f64 y1 = y0 + r;
    y = kLogPoly0 * r2 + y;
    y = y * r2 + y1;
    return static_cast<f32>(y);
}

f32 Exp(f32 x) {
    const u32 ix = FloatToBits(x);
    if ((ix & 0x7fffffffu) > kInfBits) return InvalidFloat(x);
    if (ix == kInfBits) return x;
    if (ix == kNegInfBits) return 0.0f;
    return Exp2Scaled(static_cast<f64>(x) * kInvLn2x32, 0);
}

f32 Pow(f32 x, f32 y) {
    u32 ix = FloatToBits(x);
    const u32 iy = FloatToBits(y);

    if ((iy & 0x7fffffffu) == kOneBits) {
        if ((iy >> 31) == 0) return x;
        return 1.0f / x;
    }

    const bool xNormalPos = (ix - kMinNormalBits) < (kInfBits - kMinNormalBits);
    const u32 y2 = iy << 1;
    const bool yFiniteNonZero = (y2 - 1u) < 0xfeffffffu;
    if (xNormalPos && yFiniteNonZero) {
        return PowCore(ix, y, 0);
    }

    if (!yFiniteNonZero) {
        if (y2 == 0u) return 1.0f;
        if (ix == kOneBits && y2 <= 0xff000000u) return 1.0f;
        const u32 x2 = ix << 1;
        if (x2 > 0xff000000u || y2 > 0xff000000u) return x + y;
        if (x2 == 0x7f000000u) return 1.0f;
        const bool belowOne = (x2 >> 24) < 0x7fu;
        const bool yNeg = static_cast<s32>(iy) < 0;
        return (belowOne != yNeg) ? 0.0f : (y * y);
    }

    if (((ix << 1) - 1u) >= 0xfeffffffu) {
        const f32 x2 = x * x;
        f32 r = x2;
        if ((ix >> 31) != 0) {
            const u32 e = (iy >> 23) & 0xffu;
            if (e >= 0x7fu && e <= 0x96u) {
                const u32 m = 1u << (0x96u - e);
                const bool isInt = ((m - 1u) & iy) == 0u;
                const bool isOdd = isInt && ((m & iy) != 0u);
                if (isOdd) r = -x2;
            }
        }
        return (iy >> 31) == 0 ? r : (1.0f / r);
    }

    u32 signBias = 0;
    f32 xs = x;
    if ((ix >> 31) != 0) {
        const u32 e = (iy >> 23) & 0xffu;
        if (e < 0x7fu) return InvalidFloat(x);
        if (e <= 0x96u) {
            const u32 m = 1u << (0x96u - e);
            if (((m - 1u) & iy) != 0u) return InvalidFloat(x);
            if ((m & iy) != 0u) signBias = 0x10000u;
        }
        ix &= 0x7fffffffu;
    }

    if ((ix >> 23) == 0u) {
        xs *= BitsToFloat(0x4b000000u);
        ix = (FloatToBits(xs) & 0x7fffffffu) - (23u << 23);
    }
    return PowCore(ix, y, signBias);
}

void SinCos(f32* pOutSin, f32* pOutCos, f32 radian) {
    constexpr u32 kTopPio4 = 0x3f3u;
    constexpr u32 kTopTiny = 0x397u;
    constexpr u32 kTop120 = 0x42eu;
    constexpr u32 kTopFinite = 0x7f7u;

    const u32 xi = FloatToBits(radian);
    const f64 xd = static_cast<f64>(radian);
    const u32 top = (xi >> 20) & 0x7ffu;

    f32 s = 0.0f;
    f32 c = 0.0f;

    if (top <= kTopPio4) {
        if (top <= kTopTiny) {
            s = radian;
            c = 1.0f;
        } else {
            const f64 x2 = xd * xd;
            const SincosTable& p = kSincosTable0;
            const f64 x4 = x2 * x2;
            const f64 c2 = x2 * p.c4 + p.c3;
            const f64 s1 = x2 * p.s3 + p.s2;
            f64 cs = x2 * p.c1 + p.c0;
            const f64 x3 = x2 * xd;
            f64 sn = x3 * p.s1 + xd;
            const f64 x5 = x2 * x3;
            const f64 x6 = x2 * x4;
            cs = x4 * p.c2 + cs;
            sn = x5 * s1 + sn;
            cs = x6 * c2 + cs;
            s = static_cast<f32>(sn);
            c = static_cast<f32>(cs);
        }
    } else if (top <= kTop120) {
        const f64 t = kHpiInv * xd;
        const f64 nd = RoundAwayFromZero(t);
        const s64 n = static_cast<s64>(nd);
        const f64 r = xd - nd * kHpi;
        const f64 xs = r * kQuadSign[n & 3];
        const f64 x2 = r * r;
        const SincosTable& p = (n & 2) ? kSincosTable1 : kSincosTable0;
        if (n & 1) SincosPoly(xs, x2, p, &c, &s);
        else SincosPoly(xs, x2, p, &s, &c);
    } else if (top <= kTopFinite) {
        const u32* arr = &kInvPio4[(xi >> 26) & 15u];
        const u32 shift = (xi >> 23) & 7u;
        const u32 m = ((xi & 0x7fffffu) | 0x800000u) << shift;
        const u32 res0 = m * arr[0];
        const u64 res2 = static_cast<u64>(arr[8]) * m;
        u64 res = (static_cast<u64>(res0) << 32) | (res2 >> 32);
        res += static_cast<u64>(arr[4]) * m;
        const u64 rounded = res + 0x2000000000000000ull;
        const u32 n = static_cast<u32>(rounded >> 62);
        res -= rounded & 0xc000000000000000ull;
        const u32 q = n + (xi >> 31);
        const f64 r = static_cast<f64>(static_cast<s64>(res)) * kPi63;
        const f64 xs = kQuadSign[q & 3u] * r;
        const f64 x2 = r * r;
        const SincosTable& p = (q & 2u) ? kSincosTable1 : kSincosTable0;
        if (n & 1u) SincosPoly(xs, x2, p, &c, &s);
        else SincosPoly(xs, x2, p, &s, &c);
    } else {
        const f32 y = InvalidFloat(radian);
        s = y;
        c = y;
    }

    if (pOutSin) *pOutSin = s;
    if (pOutCos) *pOutCos = c;
}

void SinCosEst(f32* pOutSin, f32* pOutCos, f32 radian) {
    f32 r = radian - kTwoPi * RoundNearestF32(radian * kInvTwoPi);
    f32 cosSign = 1.0f;

    if (r > kHalfPi) {
        r = kPi - r;
        cosSign = -1.0f;
    } else if (r < -kHalfPi) {
        r = -kPi - r;
        cosSign = -1.0f;
    }

    const f32 x2 = r * r;

    if (pOutSin) {
        f32 s = -2.3889859e-08f;
        s = s * x2 + 2.7525562e-06f;
        s = s * x2 - 1.9840874e-04f;
        s = s * x2 + 8.3333310e-03f;
        s = s * x2 - 1.6666667e-01f;
        s = s * x2 + 1.0f;
        *pOutSin = r * s;
    }

    if (pOutCos) {
        f32 c = -2.6051615e-07f;
        c = c * x2 + 2.4760495e-05f;
        c = c * x2 - 1.3888378e-03f;
        c = c * x2 + 4.1666638e-02f;
        c = c * x2 - 5.0000000e-01f;
        c = c * x2 + 1.0f;
        *pOutCos = cosSign * c;
    }
}

f32 Tan(f32 radian) {
    const u32 bits = FloatToBits(radian);
    const u32 ix = bits & 0x7fffffffu;
    const s32 idx = static_cast<s32>(bits) < 0 ? 1 : 0;

    if (ix <= 0x3f490fdau) {
        if ((ix >> 23) > 0x72u) return TanKernel(static_cast<f64>(radian), 0);
        return radian;
    }
    if (ix <= 0x407b53d1u) {
        const f64 xd = static_cast<f64>(radian);
        if (ix <= 0x4016cbe3u) return TanKernel(kPio2x1[idx] + xd, 1);
        return TanKernel(kPio2x2[idx] + xd, 0);
    }
    if (ix <= 0x40e231d5u) {
        const f64 xd = static_cast<f64>(radian);
        if (ix <= 0x40afeddfu) return TanKernel(kPio2x3[idx] + xd, 1);
        return TanKernel(kPio2x4[idx] + xd, 0);
    }
    if ((ix >> 23) >= 0xffu) return InvalidFloat(radian);

    f64 y = 0.0;
    const s32 n = RemPio2(radian, &y);
    return TanKernel(y, n & 1);
}

// The estimate as the architecture defines it: 1 / x to 8 bits, from the top 8 bits of x's fraction
f32 ReciprocalEst(f32 x) {
    u32 bits;
    std::memcpy(&bits, &x, sizeof(bits));
    const u32 sign = bits & 0x80000000u;
    s32 exponent = static_cast<s32>((bits >> 23) & 0xff);
    u64 fraction = static_cast<u64>(bits & 0x7fffffu) << 29;   // as a 52-bit fraction
    u32 out;
    if (exponent == 0xff) {
        if (fraction != 0) return x + x;                         // a NaN, quieted
        out = sign;                                              // 1 / inf
    } else if (exponent == 0 && (fraction >> 50) == 0) {
        out = sign | 0x7f800000u;                                // zero, or too small: inf
    } else {
        if (exponent == 0) {
            if (((fraction >> 51) & 1) == 0) {
                exponent = -1;
                fraction = (fraction << 2) & ((1ull << 52) - 1);
            } else {
                fraction = (fraction << 1) & ((1ull << 52) - 1);
            }
        }
        const u32 scaled = 0x100u | static_cast<u32>(fraction >> 44);
        const u32 a = scaled * 2 + 1;
        const u32 estimate = ((1u << 19) / a + 1) / 2;
        s32 resultExponent = 253 - exponent;
        u64 resultFraction = static_cast<u64>(estimate & 0xff) << 44;
        if (resultExponent == 0) {
            resultFraction = (1ull << 51) | (resultFraction >> 1);
        } else if (resultExponent == -1) {
            resultFraction = (1ull << 50) | (resultFraction >> 2);
            resultExponent = 0;
        }
        out = sign | (static_cast<u32>(resultExponent & 0xff) << 23) | static_cast<u32>(resultFraction >> 29);
    }
    f32 result;
    std::memcpy(&result, &out, sizeof(result));
    return result;
}

namespace {

// One Newton step's factor, 2 - a * b fused (infinity times zero gives 2)
f32 ReciprocalStep(f32 a, f32 b) {
    if ((nn::util::math::isinf(a) && b == 0.0f) || (a == 0.0f && nn::util::math::isinf(b))) return 2.0f;
    return nn::util::math::fma(-a, b, 2.0f);
}

}  // namespace

f32 VectorReciprocal(f32 x) {
    f32 r = ReciprocalEst(x);
    r = r * ReciprocalStep(r, x);
    r = r * ReciprocalStep(r, x);
    return r;
}

// The estimate as the architecture defines it: 1 / sqrt(x) to 8 bits, from x's exponent parity and fraction
f32 ReciprocalSqrtEst(f32 x) {
    u32 bits;
    std::memcpy(&bits, &x, sizeof(bits));
    const u32 sign = bits & 0x80000000u;
    s32 exponent = static_cast<s32>((bits >> 23) & 0xff);
    u64 fraction = static_cast<u64>(bits & 0x7fffffu) << 29;
    u32 out;
    if (exponent == 0xff && fraction != 0) return x + x;               // NaN
    if (exponent == 0 && fraction == 0) {
        out = sign | 0x7f800000u;                                        // ±0: ±inf
    } else if (sign != 0) {
        out = 0x7fc00000u;                                               // negative: the default NaN
    } else if (exponent == 0xff) {
        out = 0;                                                         // inf: +0
    } else {
        if (exponent == 0) {
            while (((fraction >> 51) & 1) == 0) {
                fraction <<= 1;
                exponent -= 1;
            }
            fraction = (fraction << 1) & ((1ull << 52) - 1);
        }
        u32 a = (exponent & 1) == 0 ? (0x100u | static_cast<u32>(fraction >> 44))
                                    : (0x80u | static_cast<u32>(fraction >> 45));
        if (a < 256) {
            a = a * 2 + 1;
        } else {
            a = (a >> 1) << 1;
            a = (a + 1) * 2;
        }
        u32 b = 512;
        while (static_cast<u64>(a) * (b + 1) * (b + 1) < (1ull << 28)) ++b;
        const u32 estimate = (b + 1) / 2;
        const s32 resultExponent = (380 - exponent) / 2;
        out = (static_cast<u32>(resultExponent & 0xff) << 23) | ((estimate & 0xff) << 15);
    }
    f32 result;
    std::memcpy(&result, &out, sizeof(result));
    return result;
}

namespace {

// One Newton step's factor, (3 - a * b) / 2 fused (infinity times zero gives 1.5)
f32 ReciprocalSqrtStep(f32 a, f32 b) {
    if ((nn::util::math::isinf(a) && b == 0.0f) || (a == 0.0f && nn::util::math::isinf(b))) return 1.5f;
    return nn::util::math::fma(-a, b, 3.0f) * 0.5f;
}

}  // namespace

f32 VectorReciprocalSqrt(f32 x) {
    f32 e = ReciprocalSqrtEst(x);
    e = e * ReciprocalSqrtStep(e, x * e);
    e = e * ReciprocalSqrtStep(e, x * e);
    return e;
}

}  // namespace nn::util
