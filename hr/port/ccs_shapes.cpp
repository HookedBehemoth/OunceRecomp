// cull_cpu_shapes region E2: the per-view shape-list cache (header: hr/port/ccs_shapes.h).
#include "port/ccs_shapes.h"

#include <cmath>
#include <cstring>

#include "port/a64.h"

namespace hr::port {

namespace {

CcsShItem* fetch_item(const CcsShModel& model, uint32_t k, const CcsShGlobals& g) {
    const uint16_t idx = model.q30[k];                                     // ldrh w1, [x8, x4, lsl #1]
    if (model.vt1f0 != g.g84ca3100) return hook_ccs_item_fetch(model.vt1f0, model, idx);   // 0x800a1b90
    return model.q158[idx];
}

/// The item's sphere (0x800a04ec..0x800a0548 / 0x800a0718..0x800a0780): zeroed, then M2's or the shape entry's
void item_sphere(const CcsShItem& si, const CcsShGlobals& g, float sph[4]) {
    sph[0] = sph[1] = sph[2] = sph[3] = 0;                                 // str xzr ×2
    const CcsShItemModel& m2 = *si.q08;
    if (!m2.q60_inline) {                                                  // [M2+0x60] != M2+0x68
        std::memcpy(sph, m2.q60, 16);
        return;
    }
    if (si.q00->q40 != g.g84cb5d80) {
        hook_ccs_item_sphere(si, sph);
        return;
    }
    const float* rec = m2.q100[si.h18].q38;                                // [[M2+0x100] + 0x70·h18 + 0x38]
    sph[0] = rec[0];
    sph[1] = rec[1];
    sph[2] = rec[2];
    sph[3] = rec[4];                                                       // +0x10
}

const CcsShadow& view_shadow(const CcsShadowSet& s, uint32_t view) {
    return s.qd60[view < s.wd58 ? view : 0];                               // b.ls: index 0
}

/// The cascade test of one item (0x800a0464..0x800a069c, 0x800a3650..0x800a36ec): the bits ORed into w21
uint32_t cascade_bits(const CcsShItem& si, const CcsShCtx& ctx, const CcsShGlobals& g, uint32_t view, uint32_t T,
                      uint32_t a5) {
    int32_t n = 0;
    bool multi = false;
    if (si.q00->q30 != g.g84cb5d60) {                                      // 0x800a359c
        n = hook_ccs_item_parts(si, 0);
        multi = true;
    } else if (si.q68->q08->b5b != 0) {
        n = si.q08->q100[si.h18].q00->q18[0].h34;                          // LOD 0's submesh count
        multi = true;
    }
    if (multi && n >= 2 && view_shadow(ctx.shadows, view).w2b0 != 2) {
        const float fmax = f32_from_bits(0x7f7fffffu), fmin = f32_from_bits(0xff7fffffu);
        float box[6] = {fmax, fmax, fmax, fmin, fmin, fmin};               // once, not per part
        uint32_t bits = 0;
        int32_t p = 0;
        do {
            hook_ccs_item_part_box(si, 0, p, box);                         // blr [[SI]+0x38]
            bits |= cascade_box_test(ctx.shadows, 1.0f, view, box, a5, T) & 0xff;
            p = p + 1;
        } while (n != p);
        return bits;
    }
    float sph[4];
    item_sphere(si, g, sph);
    const CcsShadow& F = view_shadow(ctx.shadows, view);
    uint32_t skip = T ^ 0xff;                                              // eor w9, w20, #0xff
    const int32_t nc = F.w250;
    if (nc >= 1)
        for (int64_t k = 0; k != (int64_t)(uint32_t)nc; k++) {             // 0x800a0584..0x800a05b0
            const uint32_t bit = (1u << (k & 31)) & 0xff;
            if (skip & bit) continue;
            if (ctx.shadows.fd88[k] >= 1.0f) skip |= bit;                  // fcmp s0, s8; b.ge (0x800a1c2c)
        }
    const CcsShadow* obj;
    const uint64_t fn = ccs_shadow_class_fn(F, F.q1d0, F.q1d8, F.adj1d8, F.vt1d0, obj);
    uint32_t res = 0;
    if (fn != g.g84cb5928) {
        res = hook_ccs_shadow_sphere_fn(fn, *obj, sph, a5, skip);          // 0x800a3614
    } else if (obj->w250 >= 1 && !(sph[3] <= 0.0f)) {                      // b.lt / b.ls (0x800a3498: 0)
        const float cx = sph[0], cy = sph[1], cz = sph[2], r = sph[3];
        const uint32_t m = (uint32_t)obj->w250;
        for (uint32_t k = 0; k != m; k++) {                                // 0x800a0604..0x800a0690
            uint32_t bit = 1u << (k & 31);
            if (bit & skip) continue;
            const CcsCascadeRecord& R = obj->q390[k < obj->w388 ? k : 0];
            const int32_t np = R.w490;
            if (np >= 1)
                for (int64_t j = 0; j != (int64_t)(uint32_t)np; j++) {
                    const float* p = R.f494[j < 0x18 ? j : 0];
                    const float yy = cy * p[1];                            // fmul s5, s2, s5
                    const float d = std::fma(p[2], cz, std::fma(p[0], cx, yy)) - p[3];
                    if (r < d) {                                           // fcmp s0, s4; b.mi
                        bit = 0;
                        break;
                    }
                }
            res = bit | res;
        }
    }
    return res & 0xdf;                                                     // 0x800a0694
}

/// The record's flags +0xe from the item's material byte, h1e bit 2 and the LOD / b11 nibble (shifted by 6)
uint16_t record_flags(const CcsShItem& si, uint32_t nib6) {
    const uint32_t b10 = si.q08->q38->q08[si.h1a].b10 & 0xf;
    return (uint16_t)(b10 | ((uint32_t)(si.h1e >> 2) & 1) << 4 | nib6);
}

void queue_push(CcsShQueue& q, CcsShRecord* rec) {
    const uint16_t i = q.h08;
    q.h08 = (uint16_t)(i + 1);
    q.q00[i] = rec;
}

}  // namespace

uint32_t ccs_item_pass_word(const CcsShItem& si, int32_t k, const CcsShGlobals& g) {
    if (si.q00->q60 != g.g84cb5d88) return hook_ccs_item_pass_word(si, k);
    return si.q68->w38[k];                                                 // w[[SI+0x68] + 0x40·sxtw(k) + 0x38]
}

void ccs_shapes_views(CcsShModel& model, const CcsShViewRecord* vrs, const CcsShCtx& ctx, const CcsShGlobals& g,
                      uint32_t a5) {
    for (const CcsShViewRecord* vr = vrs; vr->q00; vr++) {                 // 0x800a0004 / 0x800a00bc
        CcsShView& V = *vr->q00;
        CcsShModel38& D = *model.q38;
        CcsShViewCache& R = D.q00[V.h00];
        const uint64_t q10 = (uint64_t)vr->w14 << 32 | vr->w10;
        const bool rebuild = (R.b74 & 1) || (vr->b1b() & 0x18) || q10 != R.q68 || vr->w18 != R.w70;
        if (rebuild) {                                                     // 0x800a0200
            for (auto& q : R.queues) q.h08 = 0;
            const uint32_t view = V.h00;
            const uint32_t cam = D.b22;
            CcsShViewLocals loc;
            loc.view = view;
            loc.cam = cam;
            loc.lod = vr->b1a();
            loc.c = V.q18[cam];
            loc.o = V.q818;
            loc.cv = V.q0f8[cam];
            loc.slot = ctx.q3b78;
            loc.local = &loc.f68;
            const uint32_t u57 = vr->w10, u55 = vr->w14;
            const uint8_t b10 = vr->b1b(), b11 = vr->b19();
            // [sp+0x30]: the LOD for the record flags. The default LOD test and the runs read view / lod / c / o /
            // cv / slot / local from the locals (x29-0xc0..-0x90) at each use: vfunc +0x50 gets &loc and may change them
            const int32_t lod = loc.lod;
            const uint32_t camBit = (1u << (cam & 31)) & u57;              // [sp+0xb0]
            const uint32_t S = ((b10 & 0x40) ? (0x20u | ((u57 >> 5) & 0xf)) : 0u) | ((u57 >> 5) & 0x10);   // [sp+0xc0]
            const uint64_t key63 = (uint64_t)(b10 & 2) << 62;               // [sp+0x98]
            const uint32_t nibLod = ((uint32_t)lod & 0xf) << 6;            // [sp+0x90]
            const uint32_t nibB11 = ((uint32_t)b11 & 0xf) << 6;            // [sp+0x68]
            CcsShRecord* recs = R.q00;
            int32_t cnt = 0;                                               // w5
            const uint32_t count = model.h24;
            for (uint32_t k = 0; k < count;) {                             // 0x800a033c
                CcsShItem& si = *fetch_item(model, k, g);
                k = k + 1;
                if (k < count && model.vt1f0 != g.g84ca3100) (void)fetch_item(model, k, g);   // the prefetch's call
                const uint32_t mat = si.h1a;
                if (!(V.b03 & D.q08[mat].b11)) continue;                   // 0x800a03b8
                const CcsShVariant& e = D.q10[(uint32_t)(D.b20 * mat + view)];   // madd w8 (32-bit)
                const uint32_t e4 = e.b04;
                const uint32_t u50 = (e4 & 8) == 0;                        // [sp+0x118]
                const uint32_t i46 = ccs_item_pass_word(si, (e4 & 0x10) ? 3 : 0, g);   // [sp+0xf8]
                const uint32_t b9 = si.b20;
                const uint64_t h22 = si.h22;
                loc.f68 = vr->f20;                                         // stur s0, [x29, #-0x68]
                const uint32_t u146src = e.w08;                            // [sp+0x140]
                uint32_t w21 = e.b05 & S;
                if ((b10 & 0x10) && (w21 & 0x20)) {                        // 0x800a045c / 0x800a0460
                    const uint32_t T = (S & 0xf) & e.b05;                  // w20
                    w21 &= 0x30;
                    w21 |= cascade_bits(si, ctx, g, view, T, a5);
                }
                if (w21 != 0) {                                            // 0x800a1780: the shadow record
                    const uint32_t i58 = ccs_item_pass_word(si, 8, g);
                    CcsShRecord& rec = recs[cnt];
                    cnt = cnt + 1;
                    rec.q10 = &si;
                    rec.w08 = w21;
                    rec.h0c = 0;
                    rec.q00 = (uint64_t)(uint32_t)(si.b20 | i58 << 8) << 12;   // ubfiz #12, #32
                    rec.h0e = (uint16_t)(((uint32_t)si.h1e << 2 & 0x10) | nibB11 | (si.q08->q38->q08[mat].b10 & 0xf));
                    queue_push(R.queues[4], &rec);
                    D.w18 |= 0x10;
                }
                if ((e4 & 5) == 0) continue;                               // 0x800a06ac
                uint32_t b48;                                              // w20
                if (!(b10 & 8)) {
                    b48 = 1;                                               // 0x800a1b88
                } else if (si.q00->q50 != g.g84cb5d90) {
                    b48 = hook_ccs_item_lod_test(si, loc);                 // 0x800a350c
                } else {
                    uint32_t b44;                                          // w5
                    bool decided = false;
                    if (si.q78) {                                          // 0x800a06d8
                        CcsSubmeshList& L = si.q78[(int32_t)loc.view];     // ldursw [x29-0xc0]
                        L.b10 = 0xff;
                        if (!(L.b11 & 1)) {                                // 0x800a355c
                            b44 = 0;
                            b48 = 1;
                            decided = true;
                        }
                    }
                    if (!decided) {
                        if (loc.lod >= (int32_t)((si.h1e >> 4) & 0xf)) {   // ldur [x29-0xb8]; b.ge 0x800a1a60
                            b44 = 0;
                            b48 = 0;
                        } else {
                            float sph[4];
                            item_sphere(si, g, sph);
                            const CcsShCamera& C = *loc.c;
                            const float x = sph[0], y = sph[1], z = sph[2], r = sph[3];
                            const float zv = std::fma(C.f0a8[2][2], z, std::fma(C.f0a8[2][0], x, C.f0a8[2][1] * y)) +
                                             C.f0a8[2][3];                 // fmul / fmadd ×2 / fadd s2, s1, s6
                            const float nzv = -zv;
                            const float near = C.f1c8;
                            if (near - r > nzv) {                          // b.gt (0x800a1840)
                                const float s0 = zv + r;
                                *loc.local = (near - s0) * C.f1e4;
                                b44 = 0;
                                b48 = 0;
                            } else {
                                const float vx = C.f0a8[0][3] +
                                    std::fma(C.f0a8[0][2], z, std::fma(C.f0a8[0][1], y, C.f0a8[0][0] * x));
                                const float vy = C.f0a8[1][3] +
                                    std::fma(C.f0a8[1][2], z, std::fma(C.f0a8[1][1], y, C.f0a8[1][0] * x));
                                float d[4];
                                for (int i = 0; i < 4; i++)                // ld4; fmul / fmla ×2; fsub
                                    d[i] = std::fma(C.f08[i][2], zv, std::fma(C.f08[i][1], vy, C.f08[i][0] * vx)) -
                                           C.f08[i][3];
                                const float s2 = zv + r;
                                *loc.local = (near - s2) * C.f1e4;          // str s1, [x21]
                                const float m = fmaxv4(d);
                                if (!(m < r)) {                            // fcmp s3, s0; b.pl
                                    b44 = 0;
                                    b48 = 0;
                                } else {
                                    int32_t n = 0;
                                    bool have = true;
                                    const CcsShapeEntry& entry = si.q08->q100[si.h18];
                                    if (si.q00->q30 != g.g84cb5d60) {
                                        n = hook_ccs_item_parts(si, loc.lod);   // 0x800a358c
                                    } else if (si.q68->q08->b5b != 0) {
                                        n = entry.q00->q18[loc.lod].h34;   // smaddl (0x800a085c)
                                    } else {
                                        have = false;
                                    }
                                    if (!have || n < 2) {                  // 0x800a1aac
                                        b44 = 1;
                                        b48 = 1;
                                    } else {
                                        b44 = 1;                           // mov w5, #1
                                        if ((~si.w54 & 3) != 0 || !si.q78) {   // 0x800a1be8 / 0x800a1b88 path
                                            b48 = 1;
                                        } else {
                                            CcsSubmeshList& L = si.q78[(int32_t)loc.view];
                                            const bool any =
                                                ccs_submesh_runs(L, entry, loc.lod, si.w54, loc.o, *loc.cv);
                                            b44 = any;
                                            b48 = any;
                                        }
                                    }
                                }
                            }
                        }
                    }
                    if (si.w54 & 8)                                        // ldrb [x24, #0x54]; tbnz #3
                        hook_ccs_slot_alloc(loc.slot, si.q80, loc.view, loc.lod, 1, b44);   // 0x800a353c
                }
                // 0x800a1870: the camera records
                const uint32_t u146 = u146src & u55;
                const bool drawn = (u57 & 8) || ((camBit != 0) && (b48 & 1)) || (u146 & 0x40000000);
                if (drawn && (e4 & 1)) {                                   // tbz w6, #0
                    CcsShRecord& rec = recs[cnt];
                    rec.q10 = &si;
                    rec.w08 = u146;
                    rec.h0c = 0;
                    rec.q00 = h22 << 48 | (uint64_t)(uint32_t)(b9 | i46 << 8) << 12 | key63;
                    const CcsShMat& dm = D.q08[mat];
                    uint32_t f = record_flags(si, nibLod);
                    if (dm.w00 & (1u << 20)) f |= 0x400;                   // b+2 bit 4 (0x800a2c78)
                    if ((e4 & 8) && (dm.w00 & (1u << 25))) f |= 0x800;     // b+3 bit 1
                    rec.h0e = (uint16_t)f;
                    const uint32_t second = (e4 >> 3) & ((b10 & 0x20u) >> 5);
                    queue_push(R.queues[u50], &rec);                       // R+8 + 0x10·u50
                    D.w18 |= 1u << u50;
                    if (second == 0) {
                        cnt = cnt + 1;                                     // 0x800a030c
                    } else {
                        const uint32_t i2 = ccs_item_pass_word(si, 2, g);  // 0x800a1994
                        CcsShRecord& r2 = recs[(int64_t)cnt + 1];
                        r2.q10 = &si;
                        r2.w08 = u146;
                        r2.h0c = 0;
                        r2.q00 = h22 << 48 | (uint64_t)(uint32_t)(si.b20 | i2 << 8) << 12 | key63;
                        uint32_t f2 = record_flags(si, nibLod);
                        const uint32_t w = D.q08[mat].w00;
                        if (w & (1u << 20)) f2 |= 0x400;                   // 0x800a2c94
                        if (w & (1u << 25)) f2 |= 0x800;
                        r2.h0e = (uint16_t)f2;
                        cnt = cnt + 2;
                        queue_push(R.queues[5], &r2);                      // R+0x58 / R+0x60: no D+0x18 bit
                    }
                } else if (!drawn) {
                    continue;                                              // tbz w21, #30, 0x800a0330
                }
                // 0x800a0320: the third record
                if (((e4 & 4) | (b10 & 1)) == 0) continue;
                const uint32_t w9 = (u146 & 0x30) ? (e4 >> 3) & 1 : 1;    // csinc
                uint32_t m;
                if (!(D.q08[mat].w00 & (1u << 22))) {                      // b+2 bit 6 clear (0x800a2c48)
                    m = u146 & 0xfff87fffu;
                    if (w9 == 0) m |= 0x20000;
                    const uint32_t w8 = (m & 0x81) ? (e4 >> 3) & 1 : 1;
                    if (w8 == 0) m |= 0x40000;
                    m |= 0x80000000u;
                } else {
                    m = (w9 ? 0x8000u : 0x18000u) | (u146 & 0x7ff87fffu);
                }
                // blr [[SI]+0x60] (0x800a2aec, always the virtual call): the default 0x800a8780 reads the slot word
                const uint32_t i9 = si.q00->q60 == 0x800a8780u ? si.q68->w38[9] : hook_ccs_item_pass_word(si, 9);
                CcsShRecord& r3 = recs[cnt];
                cnt = cnt + 1;
                r3.q10 = &si;
                r3.w08 = m;
                r3.h0c = 0;
                r3.q00 = h22 << 48 | (uint64_t)(uint32_t)(si.b20 | i9 << 8) << 12;
                r3.h0e = record_flags(si, nibLod);
                queue_push(R.queues[(e4 & 8) ? 2 : 3], &r3);               // R+8 + 0x20 / 0x30
                D.w18 |= 4u << u50;
            }
            R.q68 = q10;                                                   // 0x800a1c34
            R.w70 = vr->w18;
            R.b74 &= 0xfe;
        }
        // 0x800a0088..0x800a01fc: the copy into the view's lists
        for (int q = 0; q < 6; q++) {
            const uint16_t n = R.queues[q].h08;
            if (n == 0) continue;
            CcsShViewList& L = V.lists[q];
            const int32_t old = L.w204;                                    // ldadd (atomic in the engine)
            L.w204 = (int32_t)((uint32_t)old + n);
            std::memcpy(L.q1f8 + old, R.queues[q].q00, (size_t)n * 8);    // one ldr / str, or memcpy when n > 1
        }
    }
    // 0x800a1c5c: the tail push
    if (model.q50 && model.q50_h12 != 0) {
        CcsShPushList& P = *ctx.q3b70;
        auto push = [&](const void* obj) {
            const int32_t i = P.w08;                                       // ldadd w11 (1)
            P.w08 = i + 1;
            if (i < P.w0c) P.q10[i] = obj;
        };
        if (!model.q48) {
            push(model.q50);                                               // 0x800a395c
        } else {
            const CcsShInstanceSet& set = *model.q48;
            for (uint32_t i = 0; i < set.h24; i++) {
                const CcsShInstance& I = *set.q10[i];
                if ((I.h86 & 0x200) && I.q90 && I.q90_h12 != 0) push(I.q90);
            }
        }
    }
}

}  // namespace hr::port
