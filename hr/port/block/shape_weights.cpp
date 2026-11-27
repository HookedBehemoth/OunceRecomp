// The key shape blend, 0x814e6ec0..0x814e9f90 in part (address order); the overview is in block/shape_weights.h.
#include "port/block/shape_weights.h"

#include <bit>
#include <cstring>

#include "port/a64.h"
#include "port/math/a64_arith.h"

namespace hr::port::block {

namespace {

// ---- the kernels' element access ----------------------------------------------------------------------------------

template <class T> T ld(const uint8_t* p) { T v; std::memcpy(&v, p, sizeof v); return v; }
template <class T> void st(uint8_t* p, T v) { std::memcpy(p, &v, sizeof v); }

uint32_t clz32(uint32_t v) { return v ? (uint32_t)std::countl_zero(v) : 32u; }

/// The half to float decode the half kernels inline (0x814e8e08..0x814e8e74): h is the ldrsh value
float half_to_float(int32_t h) {
    const uint32_t u = (uint32_t)h;
    uint32_t w4 = u << 16;                                        // lsl w4, w3, #16
    uint32_t w20 = (u & 0x1ffu) << 13;                            // ubfiz w20, w3, #13, #9
    const uint32_t mant = u & 0x3ffu;                             // and w21
    const uint32_t e = u & 0x7c00u;                               // and w19
    const uint32_t sign = w4 & 0x80000000u;                       // and w6
    w4 |= 0x7f800000u;
    const uint32_t lz = clz32(mant);                              // clz w22, w21
    w20 = w20 | sign | 0x7fc00000u;
    const uint32_t w23 = lz - 8;
    const uint32_t inf_nan = mant == 0 ? w4 : w20;                // tst #0x3ff; csel eq
    uint32_t norm = (u & 0x3ffu) << 13;                           // ubfiz w20, w3, #13, #10
    uint32_t w21 = mant << (w23 & 31);                            // lsl w21, w21, w23
    const uint32_t w22 = (sign | 0x43000000u) - (lz << 23);       // orr; sub w22, w23, w22, lsl #23
    norm = norm + (e << 13);
    w21 = (w21 & 0x7fffffu) | w22;
    uint32_t r = mant == 0 ? sign : w21;                          // csel eq (denormal / zero)
    norm = norm + sign + 0x38000000u;
    if (e != 0) r = norm;                                         // cmp w19, #0; csel ne
    if (e == 0x7c00u) r = inf_nan;                                // cmp w19, w12; csel eq
    return std::bit_cast<float>(r);
}

/// The float to half encode (0x814e8e80..0x814e8f00 with 0x814e8de0, 0x814e8df0)
uint16_t float_to_half(float f) {
    const uint32_t b = std::bit_cast<uint32_t>(f);
    const uint32_t a = b & 0x7fffffffu;
    uint32_t r;
    if (((b >> 23) & 0xffu) > 0x8eu) {                            // ubfx; cmp #0x8e; b.hi
        r = a < 0x7f800001u ? 0x7c00u : (0x7e00u | ((b >> 13) & 0x1ffu));   // bfxil; csel lo
    } else if ((a >> 23) >= 0x71u) {                              // b.hs
        r = (a + ((b >> 13) & 1u) + 0xc8000fffu) >> 13;           // 0x814e8ec0..
    } else {
        const uint32_t t = (b >> 23) | 0xffffff80u;
        if (t >= 0xffffffe6u) {                                   // cmn w4, #0x1a; b.hs
            const uint32_t sh = (uint32_t)(-2 - (int32_t)t);      // sub w6, w16(-2), w4
            const uint32_t m = ~(0xffffffffu << ((uint32_t)(-3 - (int32_t)t) & 31));
            const uint32_t w19 = 0x800000u | (b & 0x7fffffu);     // bfxil
            r = (w19 + m + ((w19 >> (sh & 31)) & 1u)) >> (sh & 31);
        } else {
            r = 0;
        }
    }
    return (uint16_t)(r | (b >> 31) << 15);                       // lsr #31; orr lsl #15; strh
}

/// The kernels' arguments (x0..x7, s0)
struct Args {
    uint8_t* dst;          // x0 (the mapped output copy)
    uint64_t dst_offset;   // x1 (the base attribute's offset)
    int64_t dst_stride;    // x2 (the base attribute's buffer stride)
    uint8_t* src;          // x3 (the mapped key source)
    uint64_t src_offset;   // x4
    int64_t src_stride;    // x5
    int32_t comps;         // w6 (vertex_format_components of the base format)
    uint32_t count;        // w7 (the vertex count)
    float w;               // s0
};

/// The integer kernels (0x814e87e0, 0x814e8940, 0x814e8aa0, 0x814e8c00 set; 0x814e9360, 0x814e9500, 0x814e96a0,
/// 0x814e9840 add): per vertex, per component, fcvtzs(w * (float)src), stored truncated (set) or added to the stored
/// value (add). The eight-component unrolled body (w6 >= 8) is never reached (w6 is 1..4); it does the same.
template <class S, class U, bool kAdd> void kernel_int(const Args& a) {
    if (a.count == 0 || a.comps < 1) return;                      // cbz w7; cmp w6, #1; b.lt
    uint8_t* d = a.dst + a.dst_offset;
    const uint8_t* s = a.src + a.src_offset;
    for (uint32_t v = 0; v != a.count; v++) {
        for (int32_t c = 0; c < a.comps; c++) {
            const float x = (float)ld<S>(s + sizeof(S) * c);      // ldr(s)b / ldr(s)h; ucvtf / scvtf
            const int32_t p = fcvtzs_w(a64::fmul(a.w, x));        // fmul s1, s0, s1; fcvtzs
            if constexpr (kAdd)
                st<U>(d + sizeof(U) * c, (U)((uint32_t)ld<U>(d + sizeof(U) * c) + (uint32_t)p));   // add w16, w17, w16
            else
                st<U>(d + sizeof(U) * c, (U)p);
        }
        d += a.dst_stride;
        s += a.src_stride;
    }
}

/// The half kernels 0x814e8d60 (set) / 0x814e99e0 (add): the half decoded, w * it (+ the stored half, decoded),
/// encoded back
template <bool kAdd> void kernel_half(const Args& a) {
    if (a.count == 0 || a.comps < 1) return;
    uint8_t* d = a.dst + a.dst_offset;
    const uint8_t* s = a.src + a.src_offset;
    for (uint32_t v = 0; v != a.count; v++) {
        for (int64_t c = 0; c != (int64_t)(uint32_t)a.comps; c++) {          // cmp w11, w1 after each
            float r = a64::fmul(a.w, half_to_float(ld<int16_t>(s + 2 * c)));   // fmul s1, s0, s1
            if constexpr (kAdd) r = a64::fadd(r, half_to_float(ld<int16_t>(d + 2 * c)));   // fadd s1, s1, s2
            st<uint16_t>(d + 2 * c, float_to_half(r));
        }
        d += a.dst_stride;
        s += a.src_stride;
    }
}

/// The float kernels: 0x814e8f20 / 0x814e9c20 (w6 components), 0x814e9020 / 0x814e9d40 (3), 0x814e9120 / 0x814e9e60
/// (4): w * src (set), fmadd(src, w, dst) (add). The fixed ones load the vertex's components before storing them.
template <int kFixed, bool kAdd> void kernel_float(const Args& a) {
    if (a.count == 0) return;
    if (kFixed == 0 && a.comps < 1) return;
    const int32_t n = kFixed ? kFixed : a.comps;
    uint8_t* d = a.dst + a.dst_offset;
    const uint8_t* s = a.src + a.src_offset;
    for (uint32_t v = 0; v != a.count; v++) {
        float x[4], y[4];
        for (int32_t c = 0; c < n; c++) {
            if (kFixed) {
                x[c] = ld<float>(s + 4 * c);
                if (kAdd) y[c] = ld<float>(d + 4 * c);
                continue;
            }
            const float sx = ld<float>(s + 4 * c);
            st<float>(d + 4 * c, kAdd ? a64::fmadd(sx, a.w, ld<float>(d + 4 * c)) : a64::fmul(a.w, sx));
        }
        if (kFixed)
            for (int32_t c = 0; c < n; c++) st<float>(d + 4 * c, kAdd ? a64::fmadd(x[c], a.w, y[c]) : a64::fmul(a.w, x[c]));
        d += a.dst_stride;
        s += a.src_stride;
    }
}

/// The 10_10_10_2 kernels 0x814e9240 (set) / 0x814e9f20 (add): three sbfx fields, each fcvtzs(w * field) (+ the
/// stored field, unsigned), 10 bits each; bits 30..31 written 0
template <bool kAdd> void kernel_1010102(const Args& a) {
    if (a.count == 0) return;
    uint8_t* d = a.dst + a.dst_offset;
    const uint8_t* s = a.src + a.src_offset;
    for (uint32_t v = 0; v != a.count; v++) {
        const uint32_t sw = ld<uint32_t>(s);
        const uint32_t dw = kAdd ? ld<uint32_t>(d) : 0;
        uint32_t out = 0;
        for (int c = 0; c < 3; c++) {
            const int32_t field = (int32_t)(sw << (22 - 10 * c)) >> 22;       // sbfx #10c, #10
            uint32_t p = (uint32_t)fcvtzs_w(a64::fmul(a.w, (float)field));
            if (kAdd) p += dw >> (10 * c);                                     // add w11, w13 / w13, lsr #10 / #20
            out |= (p & 0x3ffu) << (10 * c);
        }
        st<uint32_t>(d, out);
        d += a.dst_stride;
        s += a.src_stride;
    }
}

/// shape_weights_set 0x814e8060 / shape_weights_add 0x814e8270: the components, then the kernel by the base format
template <bool kAdd> void dispatch(Args a, uint32_t format) {
    a.comps = vertex_format_components(format);                   // bl f_814e6ec0 (w6 = arg6 = the format)
    switch (format) {
    case 0x201: case 0x203: case 0x901: case 0x903: case 0xb01: case 0xb03:   // [g_84cb4dd0] / [g_84cb4e10]
        return kernel_int<uint8_t, uint8_t, kAdd>(a);              // 0x814e87e0 / 0x814e9360
    case 0x202: case 0x902: case 0xb02:
        return kernel_int<int8_t, uint8_t, kAdd>(a);               // 0x814e8940 / 0x814e9500
    case 0xa01: case 0x1201: case 0x1501:
        return kernel_int<uint16_t, uint16_t, kAdd>(a);            // 0x814e8aa0 / 0x814e96a0
    case 0x1202:
        return kernel_int<int16_t, uint16_t, kAdd>(a);             // 0x814e8c00 / 0x814e9840
    case 0xa05: case 0x1205: case 0x1505:
        return kernel_half<kAdd>(a);                               // 0x814e8d60 / 0x814e99e0
    case 0x1405: case 0x1705:
        return kernel_float<0, kAdd>(a);                           // 0x814e8f20 / 0x814e9c20
    case 0x1805:
        return kernel_float<3, kAdd>(a);                           // 0x814e9020 / 0x814e9d40
    case 0x1905:
        return kernel_float<4, kAdd>(a);                           // 0x814e9120 / 0x814e9e60
    case 0xe02:
        return kernel_1010102<kAdd>(a);                            // 0x814e9240 / 0x814e9f20
    default:
        shape_weights_unexpected(format);                          // 0x814e826c / 0x814e847c
    }
}

uint8_t* buffer_map(const GfxBuffer& b) { return shape_weights_map(b.nvn_buffer); }   // gfx_buffer_map 0x800a8df0

}  // namespace

// ---- vertex_format_components 0x814e6ec0 ---------------------------------------------------------------------------

int32_t vertex_format_components(uint32_t format) {
    switch (format) {
    case 0x201: case 0x202: case 0x203: case 0xa01: case 0xa05: case 0x1405:
        return 1;
    case 0x901: case 0x902: case 0x903: case 0x1201: case 0x1202: case 0x1205: case 0x1705:
        return 2;
    case 0xe02: case 0x1805:
        return 3;
    case 0xb01: case 0xb02: case 0xb03: case 0x1501: case 0x1505: case 0x1905:
        return 4;
    default:
        shape_weights_unexpected(format);                          // 0x814e6fcc
    }
}

// ---- shape_weights_write 0x814e7dc0..0x814e805c --------------------------------------------------------------------

void shape_weights_write(const ShapeWeightsItem& item, uint32_t copy) {
    if (!(item.flags & ShapeWeightsFlag::kEnabled)) return;        // ldrb [x0, #8]; tbz #1
    const int64_t c = (int32_t)copy;                               // sxtw x9, w1
    const ShapeVertexData& vd = *item.res->vertex;                 // x26 = [res+0x10]
    uint64_t touched[4] = {};                                      // sp+0x30..0x4f: a bit per buffer index
    for (int slot = 0; slot != kShapeWeightsSlots; slot++) {       // x25, 0x12
        const uint8_t idx = item.res->key_table[slot];             // [sp+0x10] = [res+0x28]
        if (!idx) continue;
        const VertexAttr& attr = item.res->vertex->attrs[(uint32_t)(idx - 1)];   // [[res+0x10]+8] + 0x10 (idx-1)
        const uint32_t bi = attr.buffer;                           // w23
        const GfxBuffer* out = item.outputs[bi];                   // [[item+0x48] + 8 bi]
        if (!out) continue;
        const GfxBuffer& ob = out[c];                              // smaddl x21, w9, #0x48
        uint8_t* dst = buffer_map(ob);                             // [x29-8]
        const uint64_t bit = 1ull << (bi & 63);                    // lsl x24, x8(1), x23
        if (!(touched[bi >> 6] & bit)) {
            // f_812bd450 gfx_buffer_invalidate_cached (x21, 0, w[[V+0x30] + 0x10 bi])
            if (ob.flags & GfxBufferFlag::kCpuCached) shape_weights_invalidate(ob.nvn_buffer, 0, vd.sizes[bi]);
            touched[bi >> 6] |= bit;
        }
        const uint32_t keys = item.res->key_count;                 // ldrb [res+0x5c]
        if (!keys) continue;
        // 0x814e7ee0..: the base attribute's format, offset and stride
        const uint32_t format = attr.format;                       // [sp+0x2c]
        const uint64_t base_off = attr.offset;                     // [sp+0x20]
        const int64_t base_stride = vd.strides[bi];                // [sp+0x18] ldrsw
        bool first = true;                                         // w21 = 0
        for (uint32_t k = 0; k != keys; k++) {                     // x28 = 4 k, x27 = slot + 20 k
            const float w = item.weights[k];                       // ldr s8, [[item+0x28], x28]
            // fabs; fcmp with 0.001f (0x3a83126f); b.mi: skipped when below (a NaN is not)
            const float aw = std::bit_cast<float>(std::bit_cast<uint32_t>(w) & 0x7fffffffu);
            if (aw < std::bit_cast<float>(0x3a83126fu)) continue;
            const uint8_t kidx = item.res->key_table[slot + kShapeWeightsRowBytes * k];   // [x9, x27] ([res] re-read)
            if (!kidx) continue;
            const VertexAttr& kattr = item.res->vertex->attrs[(uint32_t)(kidx - 1)];
            const uint32_t kb = kattr.buffer;                      // w23
            const GfxBuffer& sb = *vd.sources[kb];                 // x24 = [[V+0x28] + 8 kb]
            Args a{dst, base_off, base_stride, buffer_map(sb), kattr.offset, (int64_t)vd.strides[kb], 0,
                   vd.vertex_count, w};                            // x3 map, x4 h[+0xc], x5 ldrsw, w7 w[V+0x50]
            if (first) dispatch<false>(a, format);                 // bl f_814e8060   0x814e7fc0
            else dispatch<true>(a, format);                        // bl f_814e8270   0x814e7f20
            // f_80021a00(x24): ret
            first = false;                                         // w21 = 1
        }
    }
    // 0x814e7fc8..0x814e8034: every touched buffer flushed
    const uint32_t nb = item.res->vertex->buffer_count;            // ldrb [[res+0x10]+0x4d]
    for (uint32_t i = 0; i != nb; i++) {
        if (!((touched[i >> 6] >> (i & 63)) & 1)) continue;        // lsr w8, w22, #6; lsr x8, x8, x22; tbz
        const GfxBuffer& ob = item.outputs[i][c];                  // smaddl x20, w9, #0x48
        if (ob.flags & GfxBufferFlag::kCpuCached) shape_weights_flush(ob.nvn_buffer, 0, vd.sizes[i]);   // 0x814e8028
        // f_80021a00(x20): ret
    }
}

}  // namespace hr::port::block
