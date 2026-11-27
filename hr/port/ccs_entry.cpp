// cull_cpu_shapes region A (header: hr/port/ccs_entry.h). Addresses are those of work/re-scratch/p2/ccs.s; the
// comments name the instruction or block each step is.
#include "port/ccs_entry.h"

#include <cmath>
#include <cstring>

#include "port/a64.h"

namespace hr::port::ccs {

namespace {

inline uint64_t lsl64(uint64_t v, uint32_t s) { return v << (s & 63); }
inline uint64_t lsr64(uint64_t v, uint32_t s) { return v >> (s & 63); }

// udiv w, msub: a - (a / b) · b; udiv by 0 gives 0 (so a)
inline uint32_t urem_a64(uint32_t a, uint32_t b) { return a - (b ? a / b : 0u) * b; }

// The event (0x8009cb50..0x8009cba8): model+0x12 bit 0
void model_event(Model& model, Frame& fr) {
    const uint32_t has = hook_event_sink_has(model.q90->vf10, &model);  // 0x8009cb64
    if (!(has & 1)) return;
    EventRecord& r = fr.event;
    r.w00 = 0;
    r.q08 = &model;
    r.q10 = nullptr;
    r.q18 = 0;
    r.q28 = r.q30 = r.q38 = r.q40 = 0;
    r.w20 = -1;
    hook_event_sink_invoke(model.q90->vf00, &model, &r);                // 0x8009cb9c
}

// One animation item list of the inlined vfunc +0x2a0 (0x8009d838..0x8009d8a0, 0x8009c54c..0x8009c5b4,
// 0x8009c5ec..0x8009c658)
void anim_list(Model& model, AnimCtl& a, AnimItem* const* list, uint32_t n, float s8) {
    for (uint32_t i = 0; i < n; i++) {
        AnimItem* t = list[i];
        if (&model == a.q08) {
            t->q08->f0c = s8;                                           // str s8, [x8, #0xc]
            AnimParam* p = t->q08;
            const float s0 = p->f00 + p->f0c;                           // fadd s0, s0, s3
            p->f00 = hook_anim_param_fn(p->q10, s0, p->f04, p->f08, p->q18);
            hook_anim_item_vf18(t->q00->vf18, t);
        }
        hook_anim_item_vf38(t->q00->vf38, t, &model);                   // x1 = model + 0xd8
    }
}

// The inlined default vfunc +0x2a0 (g_84ca3148), 0x8009bc4c and 0x8009c510..0x8009c65c
void anim_step_inline(Model& model, Ctx& ctx) {
    AnimCtl* a = model.q168;
    if (!a) return;
    if (!(a->b44 >> 4 & 1)) return;
    const float s8 = ctx.f3b40 * a->f40;                                // fmul s8, s0, s1
    if (!(a->b44 >> 1 & 1) && a->w10 >= 1) {                            // 0x8009c528..0x8009c534
        anim_list(model, *a, a->q18, (uint32_t)a->w10, s8);
        model.h12 = (uint16_t)(model.h12 | 0x100);                      // 0x8009d8a4
    }
    if (a->w20 >= 1 && !(a->b44 >> 2 & 1)) {                            // 0x8009c538..0x8009c548
        anim_list(model, *a, a->q28, (uint32_t)a->w20, s8);
        const uint32_t h = model.h14;                                   // 0x8009c5b8
        const uint32_t w9 = h & 0xfffffc7fu;
        const uint32_t n = h >> 2 & 3;
        const uint32_t w8 = ~(0xffffffffu << n);
        model.h14 = (uint16_t)(w9 | w8 << 7);
    }
    if (a->w30 >= 1 && !(a->b44 >> 3 & 1)) {                            // 0x8009c5d8..0x8009c5e8
        anim_list(model, *a, a->q38, (uint32_t)a->w30, s8);
    }
}

// The model offset +0x2d0..+0x2d8 added to 4 lanes (0x8009c274..0x8009c288 and the like): lane 3 + 0
void add_offset(const Model& model, float v[4]) {
    const float o[4] = {model.f2d0, model.f2d4, model.f2d8, 0.0f};
    for (int i = 0; i < 4; i++) v[i] = v[i] + o[i];                     // fadd v0, v1, v0
}

// The boxes' offset for LOD k (0x8009d8b8..0x8009d920, 0x8009d5c8..0x8009d630); box advances across k
void boxes_offset(const Model& model, const ShapeEntry& e, uint32_t k, WorldBox*& box) {
    const uint32_t n = e.q00->q18[k].h34;
    if (n == 0) return;
    uint32_t j = 0;
    do {
        j++;
        add_offset(model, box->lo);
        add_offset(model, box->hi);
        box++;
    } while (j < e.q00->q18[k].h34);                                    // re-read each pass
}

// One shape's sphere and boxes, the part after the def lookup (0x8009c250..0x8009c2cc for the list's shapes, with
// first; 0x8009d528..0x8009d640 for the linked shapes, never first)
void shape_update(Model& model, uint32_t idx, const ShapeDef* def, bool first) {
    ShapeEntry& e = model.q100[idx];                                    // umaddl x23, w28, w25, x9
    const MatrixBuffer& mb = *model.qf8;
    shape_sphere_world_update(e, mb);                                   // 0x8009c264 / 0x8009d548
    SphereRec* rec = e.q38;
    if (model.h2fc >> 8 & 1) add_offset(model, rec->c);                // 0x8009c26c..0x8009c288
    SphereRec& acc = *model.q118;
    if (first) {
        // 0x8009c2e8..0x8009c304: the 32 bytes copied
        SphereRec t;
        std::memcpy(&t, rec, sizeof t);
        std::memcpy(&acc, &t, sizeof t);
    } else {
        shape_sphere_merge(acc, acc, *rec);                             // f_800a8000(acc, acc, rec)
    }
    WorldBox* boxes = e.q40;                                            // 0x8009c2a0
    if (boxes && (def->w54 & 0x41) != 0) {                              // ccmp; b.ne 0x8009cab0
        const uint32_t n = e.q00->b5b;
        if (n != 0) {
            WorldBox* box = boxes;
            uint32_t k = 0;
            do {
                submesh_boxes_world_update(e, mb, (int32_t)k);          // 0x8009cad0 / 0x8009d5bc
                if (model.h2fc >> 8 & 1) boxes_offset(model, e, k, box);
                k++;
            } while (k != n);
        }
    }
}

// The shape spheres, 0x8009c1e8..0x8009c330 (h12 as read at 0x8009bc54 / 0x8009c678)
void shape_spheres(Model& model, uint32_t h12, const Globals& g) {
    if (model.q00->vf2e8 != g.g_84ca3158) {                             // 0x8009c1fc
        hook_model_vf2e8(model.q00->vf2e8, &model);
        return;
    }
    model.h12 = (uint16_t)(h12 & 0xfffffdffu);                          // 0x8009c200
    if (model.h24 == 0) return;
    bool first = true;                                                  // w26
    uint64_t i = 0;                                                     // x21
    do {
        const uint32_t entry = model.q30[i];                            // ldrh w1, [x8, x21, lsl #1]
        const ShapeDef* d0;
        if (model.q00->vf1f0 == g.g_84ca3100) d0 = model.q158[entry];
        else d0 = hook_model_vf1f0(model.q00->vf1f0, &model, entry);   // 0x8009d65c
        const uint32_t idx = d0->h18;                                   // w28
        const ShapeDef* def = model.q158[idx];                          // x24
        shape_update(model, idx, def, first);
        // 0x8009c2b8: the shapes linked from [[[model+0x100] + 0x70·idx]+0x48]+0x640
        for (const ShapeLink* l = model.q100[idx].q00->q48->q640; l; l = l->q08) {
            const uint32_t li = l->q00->h50;
            shape_update(model, li, model.q158[li], false);
        }
        i++;
        first = false;
    } while (i < model.h24);                                            // b.lo (re-read)
    // 0x8009c30c..0x8009c328: [model+0x60] = (acc.x, acc.y, acc.z, acc+0x10)
    const SphereRec& acc = *model.q118;
    float* s = model.q60;
    s[0] = acc.c[0];
    s[1] = acc.c[1];
    s[2] = acc.c[2];
    model.q60[3] = acc.r;
}

// One instance's slot copy (I+0x86 bit 4), 0x8009c7cc..0x8009c848 and 0x8009cc34..0x8009d508
void instance_slot_copy(Instance& I, uint32_t h86, const Globals& g) {
    InstBufView v;                                                      // sp+0x8c0
    const uint32_t h88 = I.h88;
    v.q18 = &I.h88;
    v.q00 = I.q10;
    const uint32_t N = h88 >> 2 & 3;                                    // w13
    v.q08 = (uint64_t)N * (uint64_t)I.h84;                              // umull x14, w13, w8
    v.q10 = &I.q78;
    uint32_t w10 = (h88 & 0xfffc) | urem_a64((h88 & 3) + 1, N);
    I.h88 = (uint16_t)w10;                                              // 0x8009c810
    if (h86 >> 7 & 1) {                                                 // 0x8009d680..0x8009d70c
        hook_f_80a3dfc0(&v, 0, g.g_84c9dee0);
        hook_f_835b2450(&v, 5, g.g_84c9ddc0, *v.q18 & 3);
        hook_f_835b2450(&v, 7, g.g_84c9ddc0, *v.q18 & 3);
        w10 = *v.q18;
    }
    // 0x8009c818
    const uint32_t cur = w10 & 3;                                       // w12
    uint64_t mask = *v.q10;                                             // x8
    const uint32_t n = w10 >> 2 & 3;                                    // w11
    const uint32_t s = cur * 2 | (w10 & 3) << 4;                        // w24 (lsl #1; bfi #4, #2): 18 · cur
    const uint64_t x20 = lsl64(0x3ffff, s);
    if ((x20 & mask) == 0 || n < 2) return;                             // ccmp w11, #2; b.hs
    uint32_t k = 1;                                                     // [sp+0xb8]
    uint32_t j = cur - 1;                                               // [sp+0x130]
    const InstLayout& L = *g.layout;
    for (;;) {
        // 0x8009cd1c
        const uint32_t wrap = k > cur ? n : 0;                          // csel w9, w11, wzr, hi
        const uint32_t prev = wrap + j;
        const uint32_t s2 = prev * 18;                                  // add w10, w10, w10, lsl #3; lsl #1
        const uint32_t fresh = (uint32_t)lsr64(mask, s) & ~(uint32_t)lsr64(mask, s2);   // bic w10, w11, w10
        if (fresh & 0x3ffff) {
            // 0x8009cd50: the source (the previous slot) and the destination (the current one)
            // (q18 and w40 are read before the two vfunc +0x28 calls, 0x8009cd68 / 0x8009cd70)
            InstBuf* B = v.q00;
            const uint32_t isrc = j + wrap + (uint32_t)v.q08;           // w27
            uint8_t* base = B->q18;                                     // [sp+0x140]
            uint32_t a = B->w40;                                        // [sp+0x138]
            a = a + hook_instbuf_align(B->q00->vf28, B) - 1;
            a &= (uint32_t)-(int32_t)hook_instbuf_align(B->q00->vf28, B);
            uint8_t* src = (uint8_t*)((uintptr_t)base + (uint64_t)a * (uint64_t)(int64_t)(int32_t)isrc);   // madd
            B = v.q00;
            const uint32_t idst = (uint32_t)v.q08 + cur;                // [sp+0xb0]
            base = B->q18;                                              // 0x8009cdd0
            a = B->w40;                                                 // [sp+0x128]
            a = a + hook_instbuf_align(B->q00->vf28, B) - 1;
            a &= (uint32_t)-(int32_t)hook_instbuf_align(B->q00->vf28, B);
            uint8_t* dst = (uint8_t*)((uintptr_t)base + (uint64_t)a * (uint64_t)(int64_t)(int32_t)idst);
            uint64_t* mp = v.q10;
            mask = *mp;
            // members 0..9 (0x8009ce4c..0x8009cf34): copied when the bit is clear in the previous slot and set in
            // the current one; the current slot's bit then cleared
            struct M {
                int32_t off;
                uint32_t size;
            };
            const M mem[10] = {{L.w04, 0x30}, {L.w10, 4}, {L.w1c, 4}, {L.w28, 4}, {L.w34, 4},
                               {L.w40, 12},   {L.w4c, 4}, {L.w58, 12}, {L.w64, 4}, {L.w70, 4}};
            for (uint32_t b = 0; b < 10; b++) {
                if (lsr64(mask, s2) >> b & 1) continue;                 // tbnz w9, #b
                const uint64_t bit = lsl64(1ull << b, s);
                if (!(mask & bit)) continue;
                const int64_t o = mem[b].off;
                if (b == 0) {
                    std::memmove(dst + o, src + o, 0x30);               // libc_memmove 0x83c623f0
                } else if (mem[b].size == 12) {
                    uint64_t lo;                                        // ldr x10, [src]; ldr w8, [src+8]
                    uint32_t hi;
                    std::memcpy(&lo, src + o, 8);
                    std::memcpy(&hi, src + o + 8, 4);
                    std::memcpy(dst + o + 8, &hi, 4);
                    std::memcpy(dst + o, &lo, 8);
                } else {
                    uint32_t w;
                    std::memcpy(&w, src + o, 4);
                    std::memcpy(dst + o, &w, 4);
                }
                *mp = *mp & ~bit;
                mask = *mp;
            }
            // members 10..17 (0x8009cf38..0x8009d228): 16 bytes at +0xac's offset + 0x10·(m - 10)
            for (uint32_t b = 10; b < 18; b++) {
                const uint64_t bit = lsl64(1ull << b, s);
                if (!(mask & bit)) continue;
                if (mask & lsl64(1ull << b, s2)) continue;
                const int64_t o = (int64_t)(int32_t)(L.wac + (int32_t)(0x10 * (b - 10)));   // add w8, w8, #..; sxtw
                uint64_t q[2];
                std::memcpy(q, src + o, 16);                            // ldp x10, x8
                std::memcpy(dst + o, q, 16);                            // stp x10, x8
                *mp = *mp & ~bit;
                if (b != 17) mask = *mp;
            }
            // 0x8009d22c: the flush of the current slot's element
            B = v.q00;
            const uint32_t h48 = B->h48;
            const uint32_t b4a = B->b4a;
            const uint32_t w40 = B->w40;
            const uint32_t a1 = hook_instbuf_align(B->q00->vf28, B);
            const uint32_t a2 = hook_instbuf_align(B->q00->vf28, B);
            const uint64_t pool = B->q30;
            if (pool) {
                const uint64_t sz = B->w40;                             // [sp+0x58]
                const uint64_t base = B->q20;
                const uint32_t flags = hook_nvn_pool_get_flags(g.g_84cad820, pool);
                if (flags >> 2 & 1) {                                   // 0x8009d364
                    const uint32_t idx = (b4a >> 4) * h48 + idst;       // madd w8, w8, w10, w9
                    const uint32_t stride = (w40 + a1 - 1) & (uint32_t)-(int32_t)a2;
                    const uint64_t addr = (uint64_t)stride * (uint64_t)(int64_t)(int32_t)idx + base;
                    const uint64_t x1 = addr & ~0x3full;
                    const uint64_t x8 = (sz + addr + 0x3f) & ~0x3full;
                    hook_nvn_pool_flush(g.g_84cadbd0, pool, x1, x8 - x1);
                }
            }
            // 0x8009d2a0
            mask = *v.q10;
            if ((mask & x20) == 0) return;
        }
        // 0x8009d2d8
        k++;
        j--;
        if (n == k) return;
    }
}

// The instance set update, 0x8009c334..0x8009ca54 (and the out-of-line blocks)
void instance_set_update(Model& model, InstanceSet& X, Globals& g, Frame& fr) {
    const Globals& gc = g;
    uint32_t b70 = X.b70;                                               // w20
    if (b70 >> 5 & 1) {                                                 // 0x8009c33c
        X.h24 = X.h26;
        model.h12 = (uint16_t)(model.h12 & 0xfffffeffu);
        return;
    }
    // 0x8009c684: the event record for the instances
    Model* M = X.q08;
    EventRecord& r = fr.event;
    r.q18 = 0;
    r.q28 = r.q30 = r.q38 = r.q40 = 0;
    r.w00 = 1;
    r.w20 = -1;
    r.q08 = M;
    r.q10 = nullptr;
    if (M->h12 & 0x180) {                                               // 0x8009cba8: the rows scaled
        float sc[3] = {};
        hook_model_vf68(M->q00->vf068, M, &X.f40[0], sc, 0);
        const float s0 = sc[0], s1 = sc[1];
        const float r40 = s0 * X.f40[0], r44 = s1 * X.f40[1];
        const float r50 = s0 * X.f40[4], r60 = s0 * X.f40[8];
        const float r54 = s1 * X.f40[5], r64 = s1 * X.f40[9];
        b70 = X.b70 | 1;
        M = X.q08;
        X.b70 = (uint8_t)b70;
        X.f40[0] = r40, X.f40[1] = r44;
        const float s2 = sc[2];
        X.f40[8] = r60, X.f40[9] = r64;
        X.f40[4] = r50, X.f40[5] = r54;
        X.f40[2] = s2 * X.f40[2];
        X.f40[6] = s2 * X.f40[6];
        X.f40[10] = s2 * X.f40[10];
    }
    // 0x8009c6b4: the guard, the cast, M+0x2fc bit 7
    if (!(g.g_84ca3058 & 1)) {                                          // 0x8009d710
        if (hook_cxa_guard_acquire(&g.g_84ca3058)) {
            g.g_84ca3050 = g.g_84ca3060 + 0x10;
            hook_cxa_guard_release(&g.g_84ca3058);
        }
    }
    uint32_t w15 = b70 & 1;
    const Model* cast;
    if (M->q00->vf000 == gc.g_84ca3010) {
        if (!(g.g_84ca3058 & 1)) {                                      // 0x8009d778
            if (hook_cxa_guard_acquire(&g.g_84ca3058)) {
                g.g_84ca3050 = g.g_84ca3060 + 0x10;
                hook_cxa_guard_release(&g.g_84ca3058);
            }
        }
        cast = M;
    } else {
        cast = hook_model_cast(M->q00->vf000, M, gc.g_84ca3050_addr);   // 0x8009d75c
    }
    if (cast) w15 = (cast->h2fc >> 4 & 8) | w15;                        // 0x8009c6e8
    // 0x8009c6f8: [X+8]+0x90's has-listeners
    M = X.q08;
    uint32_t w16;
    if (M->q90->vf10 == gc.g_84cb5d20) w16 = 1;
    else w16 = hook_event_sink_has(M->q90->vf10, M);                    // 0x8009d7c0
    // 0x8009c718
    const uint32_t count = X.h22;                                       // x25
    X.h26 = 0;
    X.h28 = 0;                                                          // stur wzr, [x21, #0x26]
    X.f74 = f32_from_bits(0x7f7fffffu), X.f78 = f32_from_bits(0x7f7fffffu);
    X.f7c = f32_from_bits(0x7f7fffffu), X.f80 = f32_from_bits(0xff7fffffu);
    X.f84 = f32_from_bits(0xff7fffffu), X.f88 = f32_from_bits(0xff7fffffu);
    uint32_t none_ev, none_set;                                         // w9, w10
    if (count == 0) {                                                   // 0x8009d508
        none_ev = 1, none_set = 1;
        X.h24 = 0;
        X.f94 = 0, X.f98 = 0, X.f8c = 0, X.f90 = 0;                     // 0x8009d518
    } else {
        // 0x8009c748
        float s1 = f32_from_bits(0x7f7fffffu), s5 = f32_from_bits(0xff7fffffu);
        float s2 = s1, s0 = s1, s4 = s5, s3 = s5;                       // min x s0, y s2, z s1; max x s3, y s4, z s5
        uint32_t w8 = 0;
        uint64_t k = 0;                                                 // x26
        uint32_t ev = 0, set = 0;                                       // w17, w27
        do {
            Instance& I = *X.q10[k];
            k++;                                                        // (prfm: no effect)
            uint32_t h86 = I.h86;
            if (!(h86 >> 6 & 1)) continue;                              // 0x8009c7a8
            if ((h86 & 4) != 0 && (w16 & 1)) {                          // 0x8009c924: the instance's event
                r.q10 = &I;
                Model* m = X.q08;
                const uint64_t fn = m->q90->vf00;
                if (fn != gc.g_84cd98e8) {
                    hook_event_sink_invoke(fn, m, &r);                  // 0x8009d7dc
                } else if (m->q98 != 0) {
                    uint64_t f = m->qa0;
                    const uint64_t adj = m->qa8;
                    const uint64_t virt = adj & 1;
                    if ((virt | f) != 0) {
                        const uint64_t obj = m->q98 + (uint64_t)((int64_t)adj >> 1);   // add x0, x10, x11, asr #1
                        if (virt) f = hook_pmf_virtual_fn(obj, f);      // 0x8009d820
                        if (f == gc.g_84cd98e0) hook_f_800ac0c0(obj, &r);
                        else hook_pmf_call(f, obj, &r);                 // 0x8009d82c
                    }
                }
                h86 = I.h86;                                            // 0x8009c9ac
                ev++;
            }
            // 0x8009c7bc
            const uint32_t w28 = (h86 >> 1 & 1) ? 1u : (w15 & 1);
            if (w28) {
                // 0x8009caf0
                Model* m = X.q08;
                float* sp = m->q60;
                hook_model_world_matrix_set_full(&I, sp, &m->q48->f40[0], w15 >> 3, sp[3]);
            } else if (h86 >> 4 & 1) {
                instance_slot_copy(I, h86, gc);
                I.h86 = (uint16_t)(I.h86 & 0xffef);                     // 0x8009c840
            }
            // 0x8009c84c: the AABB
            const float* c = I.q28;
            const float cx = c[0], cy = c[1], cz = c[2], cr = c[3];
            s0 = X.f74;
            s1 = cx - cr;
            if (s0 > s1) s0 = s1, X.f74 = s1;
            s2 = X.f78;
            s1 = cy - cr;
            if (s2 > s1) s2 = s1, X.f78 = s1;
            s1 = X.f7c;
            float s7 = cz - cr;
            if (s1 > s7) s1 = s7, X.f7c = s7;
            s7 = cr + cx;
            s3 = X.f80;
            if (s3 < s7) s3 = s7, X.f80 = s7;
            s7 = cr + cy;
            s4 = X.f84;
            if (s4 < s7) s4 = s7, X.f84 = s7;
            const float s6 = cr + cz;
            s5 = X.f88;
            if (s5 < s6) s5 = s6, X.f88 = s6;
            // 0x8009c8b8
            set += w28;
            X.h26 = (uint16_t)k;
            X.h28 = (uint16_t)(X.h28 + 1);
            w8 = (uint32_t)k;
        } while (k != count);
        // 0x8009c9b8
        X.h24 = (uint16_t)w8;
        none_ev = ev == 0;
        none_set = set == 0;
        if (s0 > s3 || s2 > s4 || s1 > s5) {                            // b.gt 0x8009d7d4 / 0x8009d518
            X.f94 = 0, X.f98 = 0, X.f8c = 0, X.f90 = 0;
        } else {
            const float s16 = s4 + s2, dy = s4 - s2;
            const float s6 = s3 + s0, dx = s3 - s0;
            const float s17 = s5 + s1, dz = s5 - s1;
            const float dy2 = dy * dy;
            X.f8c = s6 * 0.5f;
            X.f90 = s16 * 0.5f;
            float q = std::fma(dx, dx, dy2);                            // fmadd s0, s0, s0, s2
            q = std::fma(dz, dz, q);                                    // fmadd s0, s1, s1, s0
            X.f94 = s17 * 0.5f;
            X.f98 = std::sqrt(q) * 0.5f;
        }
    }
    // 0x8009ca30
    const uint32_t b = X.b70;
    const uint32_t w11 = b & 0xf6;
    const uint32_t w8 = none_ev & (b & 0x10) >> 4;
    X.b70 = (uint8_t)((w8 & none_set) ? (w11 | 0x20) : w11);
    // 0x8009c344
    model.h12 = (uint16_t)(model.h12 & 0xfffffeffu);
}

}  // namespace

void ccs_view_records_init(uint8_t (&rec)[11][0xa8]) {
    const uint32_t one = 0x3f800000u;
    for (int i = 0; i < 11; i++) {
        for (int k = 0; k < 3; k++) {
            uint8_t* p = rec[i] + 0x38 * k;
            std::memset(p + 0x00, 0, 0x18);          // q +0x00, +0x08, +0x10
            p[0x1b] = 4;                             // strb w10
            p[0x2c] = 0;
            std::memset(p + 0x30, 0, 4);
            std::memset(p + 0x17, 0, 4);             // stur wzr, [.., #0x17]
            std::memset(p + 0x1c, 0, 8);
            std::memset(p + 0x24, 0, 4);             // x11 = 0x3f80000000000000: f+0x24 = 0, f+0x28 = 1
            std::memcpy(p + 0x28, &one, 4);
        }
    }
}

uint32_t ccs_entry(Model& model, uint32_t flags, const View* views, uint32_t view_count, Ctx& ctx, uint32_t w5,
                   Globals& g, Frame& fr) {
    // 0x8009bbb4
    model.b16 = (uint8_t)(model.b16 & 0xfe);
    fr.sp104 = w5;
    fr.sp148 = &ctx;
    fr.sp158 = view_count;
    if (model.h12 & 1) model_event(model, fr);                          // 0x8009cb50
    // 0x8009bbdc
    PassBits* R = model.q38;
    R->w18 = 0;
    if (R->b21 & 1) {                                                   // 0x8009ca58
        hook_model_shape_pass_bits_build(R, &model);
        R->b21 = (uint8_t)(R->b21 & 0xfe);
        if (R->b20 != 0) {
            uint64_t off = 0x74, i = 0;
            do {
                i++;
                R->q00[off] = (uint8_t)(R->q00[off] | 1);
                off += 0x78;
            } while (i < R->b20);
        }
    }
    // 0x8009bbec
    const uint32_t w27 = model.w08 & ctx.w3b2c;
    const uint32_t F = flags & model.h10;
    fr.w27 = w27;
    fr.F = F;
    if (F >> 7 & 1) {                                                   // 0x8009bc08
        const uint32_t h = model.h14;
        const uint32_t w9 = urem_a64((h & 3) + 1, h >> 2 & 3);
        model.h14 = (uint16_t)((h & 0xfffc) | w9);
    }
    // 0x8009bc2c: vfunc +0x2a0
    fr.sp168 = views;
    uint32_t h12;
    if (model.q00->vf2a0 == g.g_84ca3148) {
        anim_step_inline(model, ctx);
        h12 = model.h12;                                                // 0x8009bc54
    } else {
        hook_model_vf2a0(model.q00->vf2a0, &model, &ctx, F, w27, views, view_count);   // 0x8009c674
        h12 = model.h12;                                                // 0x8009c678
    }
    // 0x8009bc58: the shape spheres
    if ((h12 >> 9 & 1) && model.q60 == model.f68) shape_spheres(model, h12, g);
    // 0x8009bc6c: the instance set
    if (InstanceSet* X = model.q48) instance_set_update(model, *X, g, fr);
    // 0x8009bc74
    Obj50* y = model.q50;
    fr.spe8 = y;
    if (y) y->h12 = 0;                                                  // 0x8009d654
    // 0x8009bc84
    ccs_view_records_init(fr.sp188);
    // 0x8009bd3c: the dispatch flags and index
    const uint32_t w6 = F;
    fr.sp180[1] = (uint8_t)(w6 >> 3 & 1);
    const bool b180 = (0x48 & ~w6) == 0 && model.q48 == nullptr;        // bics; ccmp; cset eq
    fr.sp180[0] = b180;
    uint32_t w8 = 0;                                                    // the record loop's x8, 0 at its end
    if ((w6 >> 3 & 1) && (model.q38->w2c >> 5 & 1)) w8 = views->b02 & 1u;   // 0x8009bd70
    fr.sp180[2] = (uint8_t)w8;
    fr.spb8 = w6 & 8;
    fr.sp180[3] = (uint8_t)(w6 & 1);
    fr.sp180[4] = (uint8_t)(w6 >> 1 & 1);
    fr.sp180[5] = (uint8_t)(w6 >> 2 & 1);
    uint32_t idx = b180 ? 0x20u : 0u;                                   // csel w9, w9, wzr, ne
    idx = (idx & ~0x10u) | ((w6 & 8) >> 3) << 4;                        // bfi w9, w10, #4, #1
    uint32_t w = (w8 != 0 ? 8u : 0u) | idx;                             // csel; orr
    w = (w & ~4u) | (w6 & 1) << 2;                                      // bfi w8, w6, #2, #1
    w = (w & ~2u) | ((w6 >> 1) & 1) << 1;                               // bfi w8, w11, #1, #1
    w = (w & ~1u) | (w6 >> 2 & 1);                                      // bfxil w8, w6, #2, #1
    return w;                                                           // ubfiz x8, x8, #4, #32: the table offset
}

}  // namespace hr::port::ccs
