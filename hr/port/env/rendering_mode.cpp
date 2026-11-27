// UNVERIFIED. scene_rendering_mode_apply 0x80ea2840 and scene_banc_shadow_setting_apply 0x80839fc0; see the header.
// The atomics (ldset / ldclr) are plain read-modify-writes here.
#include "port/env/rendering_mode.h"

#include <cstring>
#include <initializer_list>

#include "port/math/a64_arith.h"
#include "port/math/a64_fused.h"
#include "port/math/sincosf.h"

namespace hr::port::env {

namespace {

template <class T> T ld(const void* base, size_t off) {
    T v;
    std::memcpy(&v, static_cast<const uint8_t*>(base) + off, sizeof v);
    return v;
}
template <class T> void st(void* base, size_t off, T v) { std::memcpy(static_cast<uint8_t*>(base) + off, &v, sizeof v); }
float f32(uint32_t bits) { float f; std::memcpy(&f, &bits, 4); return f; }

/// L = [[R+0x58]] (re-read where the engine re-reads it)
RmModelScene* main_scene(const RenderingModeGlobals& g) { return *g.root->main_scene; }

/// f_80ea2c20 (o, w1): bit 0 set: b[[o]+0xb] = 1, +0x40 bit 6 clear; else 7 and set
void bf0_mode_set(RmBf0* o, uint32_t w1) {
    RmBf0Inner* in = o->inner;
    if (w1 & 1) {
        in->unk_b = 1;
        o->flags_40 = o->flags_40 & 0xffffffbfu;
    } else {
        in->unk_b = 7;
        o->flags_40 = o->flags_40 | 0x40u;
    }
}

/// f_80ea2c60 (o, w1): +0x38 = w1; w1 <= 2: +0x1c = g_83f28e88[w1 & 3] ({0.2, 0.4, 0, 0}); leaving 2: +0x18 = +0x1c
void bf0_level_set(RmBf0* o, uint32_t w1) {
    static const uint32_t kTable[4] = {0x3e4ccccdu, 0x3ecccccdu, 0, 0};   // g_83f28e88
    const uint8_t old = o->unk_38;
    o->unk_38 = (uint8_t)w1;
    const bool leave = w1 != 2 && old == 2;                               // cmp w1, #2; ccmp w8, #2, #4, ne
    if ((w1 & 0xff) <= 2) o->unk_1c = f32(kTable[w1 & 3]);
    if (leave) o->unk_18 = o->unk_1c;
}

/// env_cube_cull_far_set 0x80ea2d60 with its tail call f_80ea2dc0 ([scene+0xb10], s0 far)
void cube_cull_far_set(RmScene* s, const RenderingModeGlobals& g, RenderingModeHooks& hooks) {
    RmCubeCull* o = main_scene(g)->cube_cull;
    if (!o) return;                                                       // cbz x8, B2
    const float far = g.graphics[0x2e5] == 0 ? f32(0x42340000u) : f32(0x42c80000u);   // fcsel eq: 45, 100
    o->far_distance = far;
    RmCubeFar* cf = s->cube_far;                                          // f_80ea2dc0
    const float v = *hooks.cube_far_param(ld<const uint8_t*>(cf->param_owner, 0x150));
    float a = a64::fsub(far, v);
    if (a < 0.0f) a = 0.0f;                                               // fcmp #0; fcsel mi
    float b = a64::fadd(a, f32(0x3c23d70au));                             // g_83e60aac 0.01
    b = b > far ? b : far;                                                // fcsel gt
    cf->near_fade = a;
    cf->far_fade = b;
}

/// The shader parameter pattern (exposure_env_set, f_80ea2cb0, f_803c8690): under the mutex, find name in o and set
void param_set_locked(RmScene* s, RmParamSet* o, const char* name, float value, RenderingModeHooks& hooks) {
    hooks.lock(s->mutex_cf8);
    const int32_t ctx = s->param_context;                                 // ldrsb [scene+0xe64]
    const int32_t idx = hooks.param_find(o, ctx, name);
    if (idx != -1) hooks.param_set(o, ctx, idx, value);
    hooks.unlock(s->mutex_cf8);
}

/// f_803c8690 (scene, s0, s1): p_dynamic_depth_shadow_off = 1 - s0, _scale = 1 - s1, and each view record's
/// [[rec+0x5f8]+0x100] +0x40 / +0x44 = the scale / the off
void depth_shadow_words_set(RmScene* s, float s0, float s1, const RenderingModeGlobals& g,
                            RenderingModeHooks& hooks) {
    RmModelScene* l = main_scene(g);
    if (!l) return;
    const float off = a64::fsub(1.0f, s0);                                // s8
    param_set_locked(s, s->params_978, "p_dynamic_depth_shadow_off", off, hooks);
    const float scale = a64::fsub(1.0f, s1);                              // s9
    param_set_locked(s, s->params_978, "p_dynamic_depth_shadow_scale", scale, hooks);
    if (hooks.view_count(l) < 1) return;
    int64_t k = 0;
    do {                                                                  // B7
        const uint64_t i = (uint64_t)k < l->view_record_count ? (uint64_t)k : 0;
        const uint8_t* rec = l->view_records + i * 0x5548;
        uint8_t* o = ld<uint8_t*>(ld<const uint8_t*>(rec, 0x5f8), 0x100);
        if (o) st(o, 0x40, scale), st(o, 0x44, off);                      // stp s9, s8
        k++;
    } while (k < (int64_t)hooks.view_count(l));                           // cmp x20, w0, sxtw; b.lt
}

/// f_80ea2700 ([scene+0xc00]): the three counted word arrays cleared, +0x3a4 |= 1
void c00_reset(RmC00* c) {
    int32_t n = c->count_318;
    c->unk_330 = 0, c->unk_328 = 0;
    if (n >= 1)
        for (uint64_t i = 0; i < (uint64_t)(uint32_t)n; i++) c->array_320[i] = 0;
    n = c->count_338;
    c->unk_32c = 0, c->unk_350 = 0, c->unk_348 = 0;
    if (n >= 1)
        for (uint64_t i = 0; i < (uint64_t)(uint32_t)n; i++) c->array_340[i] = 0;
    n = c->count_358;
    c->unk_34c = 0, c->unk_370 = 0, c->unk_368 = 0;
    if (n >= 1)
        for (uint64_t i = 0; i < (uint64_t)(uint32_t)n; i++) c->array_360[i] = 0;
    c->unk_36c = 0;
    c->flags_3a4 |= 1;                                                    // ldset
}

}  // namespace

void sun_shadow_quality_reset(RmShadowQuality* q, uint8_t quality_class) {
    const float c0 = a64::fadd(q->unk_c0, 0.5f);                          // fadd s0, [+0xc0], 0.5
    q->quality_class = quality_class;
    st(q, 0x60, uint32_t{0});
    st(q, 0x58, uint64_t{0x3f8000003f800000ull});
    st(q, 0x28, uint64_t{0x3ca3d70a3d4ccccdull}), st(q, 0x30, uint64_t{0x3f8000003f800000ull});
    st(q, 0x38, uint64_t{0x3d4ccccd00000000ull}), st(q, 0x40, uint64_t{0x3f8000003d23d70aull});
    st(q, 0x48, uint64_t{0x3f800000ull}), st(q, 0x50, uint64_t{0x3f8000003f800000ull});
    st(q, 0x70, uint64_t{0x3f800000ull});
    q->unk_6c = c0;
    st(q, 0xdc, uint32_t{0x3e19999au});
    st(q, 0x64, uint64_t{0x3e23d70a42480000ull});
    st(q, 0xb0, uint64_t{0x4320000043200000ull});
    st(q, 0xb8, uint32_t{0x42c80000u});
}

void euler_rotation_rows(float out[3][4], const float angles[3]) {
    float sn[3], cs[3];
    for (int i = 0; i < 3; i++) math::math_sincosf(angles[i], &sn[i], &cs[i]);
    using namespace a64;
    const float s6 = fmul(sn[1], sn[0]);
    const float s16 = fmul(sn[2], cs[0]);
    const float s3a = fmul(cs[2], cs[0]);
    const float s17 = fmul(cs[1], cs[2]);
    const float s18 = fmul(cs[1], sn[2]);
    out[0][3] = 0, out[1][3] = 0, out[2][3] = 0;
    const float s19 = fnmsub(s6, cs[2], s16);
    const float s0a = fmul(sn[0], cs[2]);
    const float s6b = fmadd(s6, sn[2], s3a);
    const float s3b = fmul(sn[1], s3a);
    const float s0b = fnmsub(s16, sn[1], s0a);
    const float s3c = fmadd(sn[2], sn[0], s3b);
    out[1][0] = s18, out[1][1] = s6b;
    out[0][0] = s17, out[0][1] = s19;
    out[1][2] = s0b;
    out[2][0] = fneg(sn[1]), out[2][1] = fmul(cs[1], sn[0]);
    out[0][2] = s3c;
    out[2][2] = fmul(cs[1], cs[0]);
}

void exposure_env_set(RmScene* s, float ev, float s1, float s2, const RenderingModeGlobals& g,
                      RenderingModeHooks& hooks) {
    RmModelScene* l = main_scene(g);
    if (l) {                                                              // B1
        const uint64_t flags = s->render_flags;
        s->ev = ev;
        s->exposure_dac = s1;
        RmC00* c = s->c00;
        s->exposure_db0 = (flags & 0x1000) == 0 ? s2 : s1;               // fcsel eq
        const uint8_t b = c->flags_3a0;
        c->ev_2fc = ev;
        if (!(b & 4)) c->ev_378 = ev;
    }
    RmParamSet* p = s->params_978;                                        // B3
    hooks.lock(s->mutex_cf8);
    const int32_t ctx = s->param_context;
    const int32_t idx = hooks.param_find(p, ctx, "p_dynamic_exposure");
    if (idx != -1)                                                        // fmadd s8, 1/18, 1/9; fminnm 1
        hooks.param_set(p, ctx, idx, a64::fminnm(a64::fmadd(ev, f32(0x3d638e39u), f32(0x3de38e39u)), 1.0f));
    hooks.unlock(s->mutex_cf8);
    const int32_t n = hooks.view_count(l);                                // l null: the engine faults here
    if (n < 1) return;
    for (uint64_t k = 0; k != (uint64_t)(uint32_t)n; k++) {               // B7: x9 = w0
        const uint64_t i = k < s->item_count ? k : 0;
        RmItem* it = reinterpret_cast<RmItem*>(s->items + i * 0x8d0);
        it->exposure[0] = s->exposure_db0;
        const float dac = s->exposure_dac;
        it->exposure[1] = dac;
        it->exposure[2] = a64::fdiv(s->exposure_db0, dac);                // ldr s1 [+0xdb0]; fdiv s1, s0
        it->exposure[3] = s->ev;
    }
}

void scene_banc_shadow_setting_apply(RmScene* s, const RenderingModeGlobals& g, RenderingModeHooks& hooks) {
    const uint8_t* h = hooks.handle_acquire(g.stage_owner + 0x38);        // f_809d7530 into sp+0xa8
    hooks.box_list_reset(s->shadow_boxes);                                // f_8083aa40
    s->unk_15f1 = 0;
    const uint8_t* stage = h ? ld<const uint8_t*>(h, 0x150) : nullptr;
    if (stage) {
        // B2: the first node of the $parent chain with b[+0x3c0] bit 0 (else the last)
        const uint8_t* n = stage;
        while (!(n[0x3c0] & 1)) {
            const uint8_t* p = hooks.stage_parent(n);                    // f_80839480 (n + 0x10)
            if (!p) break;
            n = p;
        }
        const uint8_t* o = ld<const uint8_t*>(n, 0x240);                  // B3: the SceneShadowSetting
        auto get = [&](BancGetter k, const uint8_t* obj) { return static_cast<const uint8_t*>(hooks.banc_get(k, obj)); };
        {
            RmByteAt<0x318>* c08 = s->c08;
            const uint8_t v = *get(BancGetter::kSsEnable, o);
            c08->value = (uint8_t)((c08->value & 0xfe) | v);
        }
        {
            RmShadowQuality* q = s->quality;
            q->unk_8a = *get(BancGetter::kQuality8a, o);
        }
        const float start = ld<float>(get(BancGetter::kCloudFadeInStart, o), 0);
        const float range = ld<float>(get(BancGetter::kCloudFadeInRange, o), 0);
        s->cloud_shadow_fade_in_start = start;
        s->cloud_shadow_fade_in_range = range;
        if (*get(BancGetter::kLodBit0, o) == 1) s->lod_flags |= 1u; else s->lod_flags &= ~1u;
        if (*get(BancGetter::kLodBit2, o) == 1) s->lod_flags |= 4u; else s->lod_flags &= ~4u;
        s->unk_11d4 = *get(BancGetter::k11d4, o);
        const uint8_t* a = get(BancGetter::k11bc, o);
        const uint8_t* b = get(BancGetter::k11c8, o);
        {
            const uint32_t w = ld<uint32_t>(a, 8);
            const uint64_t x = ld<uint64_t>(a, 0);
            st(s, 0x11bc, x), st(s, 0x11c4, w);
            const uint32_t w2 = ld<uint32_t>(b, 8);
            const uint64_t x2 = ld<uint64_t>(b, 0);
            st(s, 0x11c8, x2), st(s, 0x11d0, w2);
        }
        {
            const uint8_t v = *get(BancGetter::kStaticDepthShadowOn, o);
            RmLocalShadow* d = s->local_shadow;
            s->static_depth_shadow_on = v;
            const uint8_t bit = *get(BancGetter::kLocalBit20, o);
            d->flags_c0c = (d->flags_c0c & ~(1u << 20)) | ((uint32_t)(bit & 1) << 20);   // bfi #20, #1
        }
        {
            RmLocalShadow* d = s->local_shadow;
            const float v8 = ld<float>(get(BancGetter::kLocalBb8, o), 0);
            const float v4 = ld<float>(get(BancGetter::kLocalBb4, o), 0);
            d->unk_bb8 = v8;
            d->unk_bb4 = v4;
        }
        {
            RmLocalShadow* d = s->local_shadow;
            const uint8_t bit = *get(BancGetter::kLocalBit21, o);
            d->flags_c0c = (d->flags_c0c & ~(1u << 21)) | ((uint32_t)(bit & 1) << 21);
        }
        {
            RmLocalShadow* d = s->local_shadow;
            const float v0 = ld<float>(get(BancGetter::kLocalBb0, o), 0);
            const float vc = ld<float>(get(BancGetter::kLocalBac, o), 0);
            d->unk_bb0 = v0;
            d->unk_bac = vc;
        }
        {
            RmLocalShadow* d = s->local_shadow;
            d->unk_c2c = ld<uint32_t>(get(BancGetter::kLocalC2c, o), 0);
        }
        {
            RmLocalShadow* d = s->local_shadow;
            const uint8_t bit = *get(BancGetter::kLocalBit19, o);
            d->flags_c0c = (d->flags_c0c & ~(1u << 19)) | ((uint32_t)(bit & 1) << 19);
        }
        {
            RmLocalShadow* d = s->local_shadow;
            const uint8_t bit = *get(BancGetter::kLocalBit14, o);
            d->flags_c0c = (d->flags_c0c & ~(1u << 14)) | ((uint32_t)(bit & 1) << 14);
        }

        // The shadow boxes: the groups of f_80839c60's list, last to first; each group's items in order (a group with
        // count 0 skipped; a non-zero count runs its first item, then while i < count, re-read, signed)
        const RmParamGroup* head =
            reinterpret_cast<const RmParamGroup*>(get(BancGetter::kBoxGroups, ld<const uint8_t*>(h, 0x150)));
        int32_t ng = 0;
        for (const RmParamGroup* q = head; q; q = q->next) ng++;          // B10 (head non-null)
        for (int32_t k = ng - 1; k >= 0; k--) {
            const RmParamGroup* grp = head;
            for (int32_t i = 0; i < k && grp; i++) grp = grp->next;
            if (!grp) break;                                              // B34 / B36 / B38: cannot happen
            if (grp->count == 0) continue;
            int32_t i = 0;
            do {                                                          // B19
                const uint8_t* item = grp->items[i];
                const uint8_t* av = get(BancGetter::kBox14, item);
                const float v20 = ld<float>(get(BancGetter::kBox20, item), 0);
                const uint8_t* c = get(BancGetter::kBoxTranslation, item);
                const uint8_t* r = get(BancGetter::kBoxRotation, item);
                const uint8_t* e = get(BancGetter::kBoxExtent, item);
                RmShadowBox rec;
                rec.vtable = 0x84baa1e8ull;
                rec.unk_08 = -1;
                rec.unk_0c = 0, rec.unk_10 = 0;
                std::memcpy(rec.value_14, av, 12);
                rec.value_20 = v20;
                // The memcpy of 0x30 bytes from 0x83f04fc4 into +0x24 is overwritten whole below.
                float tr[3];
                std::memcpy(tr, c, 12);
                float ang[3];
                std::memcpy(ang, r, 12);
                float m[3][4];
                euler_rotation_rows(m, ang);
                using namespace a64;
                float row0[4], row1[4], row2[4];
                const float t0[4] = {0, 0, 0, tr[0]}, t1[4] = {0, 0, 0, tr[1]}, t2[4] = {0, 0, 0, tr[2]};
                for (int j = 0; j < 4; j++) {
                    const float v3 = fmul(m[0][j], 0.0f);                 // fmul v3, v0, v5
                    float v0 = fmadd(0.0f, m[1][j], m[0][j]);             // fmla v0, v5, v1
                    v0 = fmadd(0.0f, m[2][j], v0);                        // fmla v0, v5, v2
                    row0[j] = fadd(v0, t0[j]);
                    float v4 = fadd(m[1][j], v3);
                    const float v3b = fmadd(0.0f, m[1][j], v3);           // fmla v3, v5, v1
                    v4 = fmadd(0.0f, m[2][j], v4);                        // fmla v4, v5, v2
                    const float v1 = fadd(v3b, m[2][j]);
                    row1[j] = fadd(v4, t1[j]);
                    row2[j] = fadd(v1, t2[j]);
                }
                float ex[3];
                std::memcpy(ex, e, 12);
                const float e2x = fadd(ex[0], ex[0]), e2y = fadd(ex[1], ex[1]), e2z = fadd(ex[2], ex[2]);
                rec.matrix[0][0] = fmul(e2x, row0[0]), rec.matrix[0][1] = fmul(e2y, row0[1]);
                rec.matrix[0][2] = fmul(e2z, row0[2]), rec.matrix[0][3] = row0[3];
                rec.matrix[1][0] = fmul(e2x, row1[0]), rec.matrix[1][1] = fmul(e2y, row1[1]);
                rec.matrix[1][2] = fmul(e2z, row1[2]), rec.matrix[1][3] = row1[3];
                rec.matrix[2][0] = fmul(e2x, row2[0]), rec.matrix[2][1] = fmul(e2y, row2[1]);
                rec.matrix[2][2] = fmul(e2z, row2[2]), rec.matrix[2][3] = row2[3];
                std::memcpy(rec.extent, e, 12);                           // the raw words, re-read
                rec.unk_60 = 0, rec.unk_64 = 1.0f, rec.unk_68 = 0, rec.unk_6c = -1.0f;
                // f_8083ad30 ([scene+0xb60], &rec): a pool record, +0x08..+0x6f copied
                RmShadowBox* dst = hooks.box_alloc(s->shadow_boxes);
                if (dst) std::memcpy(reinterpret_cast<uint8_t*>(dst) + 8, reinterpret_cast<const uint8_t*>(&rec) + 8, 0x68);
                i++;
            } while (i < grp->count);
        }

        // B29: the stage node's words
        RmShadowBoxList* list = s->shadow_boxes;
        list->unk_e8 = ld<uint32_t>(get(BancGetter::kListE8, ld<const uint8_t*>(h, 0x150)), 0);
        s->unk_15f1 = *get(BancGetter::k15f1, ld<const uint8_t*>(h, 0x150));
        RmByteAt<8>* b00 = s->b00;
        b00->value = *get(BancGetter::kB00, ld<const uint8_t*>(h, 0x150));
        s->caustics_override = *get(BancGetter::kCausticsOverride, ld<const uint8_t*>(h, 0x150));
        s->caustics_frame_cycle_override = ld<uint32_t>(get(BancGetter::kCausticsFrameCycle, ld<const uint8_t*>(h, 0x150)), 0);
        const uint8_t* cd = get(BancGetter::kCausticsDir, ld<const uint8_t*>(h, 0x150));
        const uint32_t w = ld<uint32_t>(cd, 8);
        const uint64_t x = ld<uint64_t>(cd, 0);
        st(s, 0xe88, x), st(s, 0xe90, w);
    }
    hooks.handle_release(h);                                              // f_8051e9d0 (sp+0xa8)
}

void scene_rendering_mode_apply(RmScene* s, const RenderingModeGlobals& g, RenderingModeHooks& hooks) {
    if (!(ld<uint8_t>(s, 0xe20) & 2)) return;                             // B0: tbz #1
    const uint32_t m = g.graphics[0x2e5];
    RmModelScene* l = main_scene(g);                                      // x20
    RmGate968* gate = s->gate_968;
    float v;
    if (gate) {                                                           // B27
        gate->value = 0xff;
        if (RmL2ed8* o = l->obj_2ed8) o->flags = (uint8_t)((o->flags & 0xfd) | 2);   // f_836c2cc0 (o, 1)
        if (m == 0) v = 1.0f;
        else {
            if (m == 3) gate->value = 0;
            v = 0.0f;
        }
    } else {
        v = m == 0 ? 1.0f : 0.0f;
    }
    s->unk_db4 = v;                                                       // B3
    if (RmModelScene* l2 = main_scene(g)) {
        l2->obj_19c0->unk_5c4 = v;
        l2->obj_19c0->unk_5c8 = v;
    }
    uint32_t w22, w21;
    if (m == 1 || m == 6) sun_shadow_quality_reset(s->quality, 1), w22 = 1, w21 = 0;   // B25
    else if (m == 5) sun_shadow_quality_reset(s->quality, 2), w22 = 0, w21 = 1;         // B35
    else if (m == 4) sun_shadow_quality_reset(s->quality, 2), w22 = 0, w21 = 0;         // B36
    else sun_shadow_quality_reset(s->quality, 0), w22 = 0, w21 = 1;                     // B8
    // B10
    s->c00->unk_398 = w22;
    l->shadow_params->cascades_on = (uint8_t)w21;
    s->unk_dc8 = m == 1 ? 0.0f : 1.0f;
    s->c60->flags_290 |= 1;
    s->unk_1555 = m == 1;
    const bool bit = m <= 5 && ((1u << (m & 31)) & 0x34u) != 0;          // ccmp w8, #0, #4, ls
    uint64_t flags = s->render_flags;
    flags = bit ? flags | 0x100000ull : flags & ~0x100000ull;
    RmBf0* bf0 = s->bf0;                                                  // B12
    s->render_flags = flags;
    bf0->flags_40 = (bf0->flags_40 & 0xfffffff3u) | ((flags & 0x300000ull) == 0x100000ull ? 0xcu : 4u);
    const uint32_t not5 = m != 5, is5 = m == 5;
    bf0_mode_set(s->bf0, not5);                                           // f_80ea2c20
    bf0_level_set(s->bf0, is5);                                           // f_80ea2c60
    const float ga = (m == 6 || m == 1) ? 1.0f : 0.0f;                    // ccmp; fcsel eq
    for (RmSkyGround* sky : {s->sky_source, s->sky}) sky->ground_rg = 0, sky->ground_b = 0, sky->ground_a = ga;
    cube_cull_far_set(s, g, hooks);                                       // env_cube_cull_far_set
    exposure_env_set(s, 0.0f, 1.0f, 1.0f, g, hooks);
    s->rain_exposure_rate = 0;
    s->blend_weight = 0;
    param_set_locked(s, s->params_978, "p_dynamic_cloud_ratio", 1.0f, hooks);   // f_80ea2cb0 (scene, &name, 0, 1)
    if (!(s->flags_1178 & 0xc)) depth_shadow_words_set(s, 1.0f, 0.0f, g, hooks);    // f_803c8690 (scene, 1, 0)
    uint32_t w9, w8;                                                      // B14
    if (m == 5) l->obj_1a70->unk_1d0 = 0, w9 = 0, w8 = 0;
    else {
        l->obj_1a70->unk_1d0 = 6;
        if (m == 1) w9 = 1, w8 = 1;
        else if (m == 6) w9 = 2, w8 = 1;
        else w9 = 0, w8 = 0;
    }
    s->local_shadow->unk_c04 = w9;                                        // B18
    s->local_shadow->unk_c00 = 1;
    g.gsys->unk_eea0 = w8;
    c00_reset(s->c00);                                                    // f_80ea2700
    if (hooks.view_count(l) >= 1) {                                       // B19
        const float r = m == 5 ? f32(0x3c23d70au) : f32(0x3dcccccdu);    // g_83ca3068[m == 5]
        int64_t k = 0;
        do {
            RmCascadeOwner* c = s->cascades;
            const uint64_t i = (uint64_t)k < c->count ? (uint64_t)k : 0;
            k++;
            st(c->records + i * 0x7408, 0x7364, r);
        } while (k < (int64_t)hooks.view_count(l));
    }
    if (RmByteAt<0x1e8>* c28 = s->c28) c28->value = (uint8_t)not5;       // B22
    s->flags_e2c |= 3;                                                    // B23
    s->b88->value = (uint8_t)((s->b88->value & 0xfe) | 0);               // f_80ea2c00 (o, 0)
    s->local_shadow->unk_bfe = 0;
    scene_banc_shadow_setting_apply(s, g, hooks);
}

}  // namespace hr::port::env
