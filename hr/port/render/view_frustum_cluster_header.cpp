#include "port/render/view_frustum_cluster_header.h"

#include <bit>
#include <cstring>

#include "port/math/a64_arith.h"
#include "port/math/logf.h"
#include "port/math/powf.h"

namespace hr::port::render {

namespace {
using namespace hr::port::math;
using namespace hr::port::a64;
inline uint32_t u(float f) { return std::bit_cast<uint32_t>(f); }
inline float f(uint32_t w) { return std::bit_cast<float>(w); }
constexpr float kOne = 1.0f, kThousand = 1000.0f;   // fmov #1.0; mov w9, #0x447a0000
/// fcvtzs w, s: toward zero, saturating (NaN 0; not reached: the caller filters non-finite values)
int32_t fcvtzs(float s) {
    if (is_nan(s)) return 0;
    if (s >= 2147483648.0f) return INT32_MAX;
    if (s <= -2147483648.0f) return INT32_MIN;
    return (int32_t)s;
}
/// fnmul: -(n · m) (the sign flip of the product, NaN included: FPCR.AH 0)
float fnmul(float n, float m) { return f(u(fmul(n, m)) ^ 0x80000000u); }
}  // namespace

int32_t view_frustum_cluster_header(const ClusterHeaderInput& in, bool any, uint32_t h[kClusterHeaderWords]) {
    auto H = [&](uint32_t o) -> uint32_t& { return h[(o - 0x390) / 4]; };
    const float s0 = in.near_limit, s1 = in.far_limit;
    H(0x3c8) = u(in.near);
    H(0x39c) = (uint32_t)in.types << 1;
    H(0x3e4) = u(s0 > in.near ? s0 : in.near);             // fcmp s0, s2; fcsel gt
    H(0x3e0) = u(in.far);
    H(0x3e8) = u(s1 < in.far ? s1 : in.far);               // fcsel mi
    if (!(in.flags >> 4 & 1)) {
        const float dmin = fdiv((float)in.depth_min, kThousand), dmax = fdiv((float)in.depth_max, kThousand);   // ucvtf
        H(0x3e4) = u(s0 > dmin ? s0 : dmin);
        H(0x3e8) = u(s1 < dmax ? s1 : dmax);
    }
    H(0x3ec) = in.word_3c;
    int32_t z;
    if (!any || !(in.flags >> 1 & 1)) {                     // 0x80075bb8..
        H(0x3a4) = 1, H(0x390) = 1, H(0x3b4) = u(kOne), H(0x3bc) = 0, H(0x3c0) = 0, H(0x3c4) = u(kOne);
        z = 1;
    } else {
        const int32_t x = in.size_x, y = in.size_y;
        H(0x3a4) = (uint32_t)x, H(0x390) = (uint32_t)y;
        const float t2 = fadd(in.t, in.t);
        const float r = fdiv(kOne, (float)y);              // scvtf
        H(0x3b4) = u(r);
        const float inv_log = fdiv(kOne, math_logf(fmadd(t2, r, kOne)));   // fmadd s0, s1, s0, s8: t2 · r + 1
        H(0x3bc) = u(inv_log);
        const float neg_inv_near = fdiv(-kOne, f(H(0x3e4)));
        H(0x3c0) = u(neg_inv_near);
        H(0x3c4) = u(fadd(fdiv(fadd(in.t, in.t), (float)y), kOne));
        const float s = fmul(math_logf(fnmul(f(H(0x3e8)), neg_inv_near)), f(H(0x3bc)));
        const int32_t max_z = in.max_z;
        if ((int32_t)(u(s) & 0x7fffffffu) >= (int32_t)0x7f800000) {         // cmp w8, w9; b.ge
            z = max_z < 1 ? max_z : 1;                                       // csinc w8, w9, wzr, lt
        } else if (f(u(s) & 0x7fffffffu) > 2147483648.0f) {                           // movi #0x4f000000; fcmp; b.gt
            z = 1;
        } else {
            const int32_t zi = fcvtzs(s);
            const int32_t z1 = (int32_t)((uint32_t)zi + 1u);
            z = z1 >= max_z ? max_z : z1;                                    // cmp w8, w9; csinc w8, w9, w10, ge
            if (zi < 0) z = 1;                                               // tbnz w10, #31
        }
        if (!(in.flags >> 4 & 1)) {                                          // 0x80075b08
            const int32_t z1 = (int32_t)((uint32_t)z + 1u);
            z = z1 >= max_z ? max_z : z1;                                    // csinc w8, w9, w8, ge
            const float near_p = f(H(0x3e4));
            H(0x3e0) = u(fmul(near_p, math_powf(f(H(0x3c4)), (float)z)));
        }
    }
    // 0x80075b38..0x80075ba8
    const uint32_t x = H(0x3a4), y = H(0x390);
    H(0x3a8) = (uint32_t)z;
    H(0x398) = 0;
    const uint32_t xy = y * x, xyz = xy * (uint32_t)z;
    H(0x394) = xy;
    H(0x3d8) = xyz;
    H(0x3ac) = in.types;
    H(0x3b8) = u(fdiv(kOne, (float)z));
    H(0x3a0) = (xyz * in.types) << 1;
    H(0x3d0) = u(fdiv(kOne, in.proj_1b8));
    H(0x3d4) = u(fdiv(kOne, in.proj_1cc));
    H(0x3b0) = u(fdiv(kOne, (float)(int32_t)x));
    H(0x3dc) = in.word_28;
    return z;
}

bool view_frustum_cluster_counters(const uint32_t* counters, int32_t count, uint32_t lanes[16]) {
    bool any = false;
    for (int64_t k = 0; k < count; k++) {
        lanes[k < 16 ? k : 0] = counters[k];   // cmp x8, #0x10; csel x14, x12, x11, lo
        any = any || counters[k] != 0;
    }
    return any;
}

void view_frustum_cluster_ubo(const uint32_t header[kClusterHeaderWords], const uint8_t view_118[0x30],
                              const uint32_t lanes[16], uint8_t types, uint8_t out[0x100]) {
    std::memcpy(out, header, 0x90);
    std::memcpy(out + 0x90, view_118, 0x30);
    const uint32_t n = ((uint32_t)types + 3) >> 2;   // (the member holds 4; the engine copies n << 4 bytes from its stack)
    std::memcpy(out + 0xc0, lanes, (n < 4 ? n : 4) * 16);
}

}  // namespace hr::port::render
