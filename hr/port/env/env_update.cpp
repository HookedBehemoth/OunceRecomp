// The environment update scene_env_procedural_update 0x80494700 and its sub-steps, in address order; the overview and
// the verified ranges are in env/env_update.h. Exactness: every float operation, its order and each std::fma are the
// engine's; the compares keep the A64 NaN behaviour noted where it matters; the integer widths and signedness are the
// code's; a value the code loads twice is read twice.
#include "port/env/env_update.h"

#include <cmath>
#include <cstring>
#include <initializer_list>

#include "port/a64.h"
#include "port/env/param_walk.h"

// The literal form had the sub-steps in separate translation units, so each call between them was an external call.
// Merged into one unit they stay out of line and opaque to the caller (no inlining, no interprocedural register or
// side-effect analysis), which keeps every caller's code as before: g++'s noipa, clang++'s noinline.
#if defined(__clang__)
#define HR_PORT_SEPARATE [[gnu::noinline]]
#else
#define HR_PORT_SEPARATE [[gnu::noipa]]
#endif

namespace hr::port::env {

namespace {

constexpr ParamType kEnv = ParamType::kEnvParam;   // g_84ca99f0 / g_84ca99e0 (C: 0x80494f90, 0x804970d4)
constexpr ParamType kStage = ParamType::kStageParam;

/// The view index clamped to a record count (cmp; csel hi): out of range takes record 0
inline uint32_t clamp_index(uint32_t count, uint32_t idx) { return count > idx ? idx : 0; }

inline float clamp0_mi(float x) { return x < 0.0f ? 0.0f : x; }  // fcmp x, #0; fcsel zero, x, mi (NaN kept)

inline bool is_qnan(float v) { return std::isnan(v) && (f32_bits(v) & 0x400000u); }

/// fmaxnm s (FPMaxNum): a quiet NaN against a non-quiet-NaN operand becomes -inf, then fmax (a signalling NaN still
/// propagates, quieted); max(+0, -0) = +0
inline float fmaxnm_a64(float a, float b) {
    const bool qa = is_qnan(a), qb = is_qnan(b);
    if (qa && !qb) a = -INFINITY;
    else if (qb && !qa) b = -INFINITY;
    return fmax_a64(a, b);
}

/// fminnm s (FPMinNum): a quiet NaN against a non-quiet-NaN operand becomes +inf, then fmin (a signalling NaN still
/// propagates, quieted); min(-0, +0) = -0
inline float fminnm_a64(float a, float b) {
    const bool qa = is_qnan(a), qb = is_qnan(b);
    if (qa && !qb) a = INFINITY;
    else if (qb && !qa) b = INFINITY;
    return fmin_a64(a, b);
}

/// A 16-byte copy whose alignment the compilers do not know (the literal form's copy helper took the offsets as
/// arguments): kept so, as clang++ would otherwise use aligned moves where the code's are not
inline void copy16(void* d, const void* s) { std::memcpy(d, s, 16); }

/// Two adjacent float words as one 8-byte store (lo at p, hi at p + 4), as the code writes constant pairs
inline void store_pair(void* p, float lo, float hi) {
    const uint64_t v = (uint64_t)f32_bits(hi) << 32 | f32_bits(lo);
    std::memcpy(p, &v, 8);
}
inline void zero_pair(void* p) { store_pair(p, 0.0f, 0.0f); }  // a zero 8-byte store (not memset: g++ keeps a call)

inline float fmsub(float n, float m, float a) { return std::fma(-n, m, a); }  // a - n * m, one rounding

// Constants (the image's literal pool; C: the loads cited)
const float kLengthFloor = f32_from_bits(0x29cccccdu);   // g_83e604ac 9.0949e-14 (C: 0x80494808)
const float kInfScale = f32_from_bits(0x1f13cd3bu);      // g_83e60ccc 3.1298e-20 (C: 0x80495c34)
const float kFogMax = f32_from_bits(0x3f7fffecu);        // g_83e61200 0.9999988 (C: 0x80494b70)

/// The view's camera record (umaddl x2, w8(b[view+0x54e0]), 0x480, [view+0x18]; C: 0x80494a28)
const Camera* camera_record(const View& view) { return view.cameras + view.camera_index; }

}  // namespace

// ==== 0x80494700: the dispatch and phase 0 ===========================================================================

namespace {

/// Phase 0, the item: three engine updates of the scene's fluid, fog and water objects, then every sub-step that
/// writes the item, in the code's order. P's entry list is fetched twice per loop as the code does (the second result
/// unused: the getter only reads); the stage handle is taken a second time around the fog records' second loop.
/// 0x804947a8..0x80498b14.
void update_item(Scene& scene, Frame& frame, View& view, uint32_t idx, const Globals& g) {
    volume_fog_update(scene.volume_fog, &frame, &view);                // 0x804947b8
    fluid_update(scene.fluid, &frame, &view);                          // 0x804947c8
    water_surface_sim_update(scene.water_surface, &frame, &view);      // 0x804947d8

    const uint32_t sky_flags = sky_copy(scene, view, idx);             // 0x804947dc..0x80494a34
    Item& it = scene.items[scene.item_count > idx ? idx : 0];          // 0x80494a38..0x80494a4c (x28)
    sky_fog_write(scene, view, it, idx, sky_flags);                    // 0x80494a50..0x80494bb8

    const PlayerInputs player = scalar_inputs_write(scene, it, g);     // 0x80494bbc..0x80494d3c

    // loop 1 (0x80494d40..): scene_env_param_node_list(P) twice (the second at 0x80494d8c, after the first group is
    // chosen; the game's order differs, the getter has no side effect)
    const ParamGroup* head = env_param_entries(scene.env_param);
    (void)env_param_entries(scene.env_param);
    light_slots_write(it, head);

    const float stage_flag = stage_section(scene, it, g, player.player);   // 0x8049541c..0x80495f0c

    water_fog_blend(scene, it);                                        // 0x80495f10..0x804960e0
    FogRecord records[5];
    fog_records_default(records);                                      // 0x804960e4..0x80496248
    head = env_param_entries(scene.env_param);                         // 0x80496250
    (void)env_param_entries(scene.env_param);                          // 0x80496290 (unused)
    fog_records_from_entries(records, head);                           // loop 3

    if (ParamHandle* h = param_handle_acquire(g)) {                    // 0x80496654..0x804966b0
        if (h->node) fog_records_from_entries(records, stage_param_children(h->node));  // loop 4 (else 0x80497c5c)
        param_handle_release(h, g);                                    // 0x80497c68
    }
    fog_record_blend(scene, records);                                  // 0x80497c8c..0x80498094
    fog_records_store(scene, records);                                 // 0x80498098..0x804980ec

    volume_fog_and_caustics_write(scene, it, stage_flag);              // 0x804980f0..0x804982bc
    player_and_wind_write(scene, frame, it, player);                   // 0x804982c0..0x80498350
    shadow_and_view_tail(scene, frame, view, it, idx, g);              // 0x80498354..0x80498b14
}

}  // namespace

/// The per-view environment update: a phase dispatch on a1's phase word. Phase 0 fills the view's environment item,
/// phase 1 the lights and the frame's shadow record, phase 2 frame / view record flags, phases 3 and 4 are engine
/// calls the port does not have. The item index is the view index clamped to the item count.
void scene_env_procedural_update(Scene& scene, const UpdateArgs& a, const Globals& g) {
    Frame& frame = *a.frame;
    View& view = *a.view;
    const uint32_t idx = view.index;                                   // ldrb w22, [x25, #8]
    const int32_t phase = a.phase;
    if (phase <= 1) {                                                  // b.le 0x804947a4
        if (phase == 0) update_item(scene, frame, view, idx, g);
        else if (phase == 1) phase1_lights_and_shadows(scene, frame, view, idx, g);   // 0x804950cc
        return;
    }
    if (phase == 2) {
        phase2_frame_flags(scene, frame, view, idx);                   // 0x80494fa0
        return;
    }
    if (phase == 3) {
        phase3_update(scene.phase3_object, &frame, &view);             // 0x804947a0 (tail call)
        return;
    }
    if (phase == 4) {                                                  // 0x804956c4
        const Item& it = scene.items[scene.item_count > idx ? idx : 0];
        phase4_update(scene.phase4_object, &view, it.unk_08_object, it.unk_10_object);   // ldp x2, x3, [x8, #8]
        if (scene.c10) phase4_c10_update(scene.c10, idx);              // 0x80495730 (tail call)
    }
}

// ==== 0x804947dc: the sky ============================================================================================

/// When the sky source asks for it (SkyFlag::kCopy), copy the source into the per-frame sky with the sun direction
/// normalised (an infinite length is rescaled first, a tiny one gives zero) and the fog ranges clamped, then run the
/// atmosphere update on the copy. Returns the source's flags, as reloaded after (C: 0x80494a30 / 0x804947e0).
/// 0x804947dc..0x80494a34 (+ cold 0x80495a74..0x80495a7c, 0x80495c2c..0x80495c7c). Most of the sky's fields are
/// unknown (unk_).
HR_PORT_SEPARATE uint32_t sky_copy(Scene& scene, View& view, uint32_t idx) {
    Sky* s = scene.sky_source;                                         // 0x804947dc
    uint32_t flags = s->flags;
    if (!(flags & SkyFlag::kCopy)) return flags;                       // tbz w9, #2 -> 0x80494a38
    Sky* d = scene.sky;                                                // 0x804947f4

    // 0x804947e8..0x8049484c: the sun direction, normalised
    float x = s->sun_direction[0];
    float len = std::fma(s->sun_direction[1], s->sun_direction[1], x * x);
    len = std::fma(s->sun_direction[2], s->sun_direction[2], len);
    len = std::sqrt(len);
    if (len <= kLengthFloor) {                                         // b.ls 0x80495a74 (NaN goes on)
        zero_pair(&d->sun_direction[0]);
        d->sun_direction[2].set_bits(0u);
    } else if (len == INFINITY) {                                      // 0x80495c2c
        float x0 = x * kInfScale;
        d->sun_direction[0] = x0;
        float y0 = s->sun_direction[1] * kInfScale;
        d->sun_direction[1] = y0;
        float z0 = s->sun_direction[2] * kInfScale;
        float l2 = std::fma(z0, z0, std::fma(y0, y0, x0 * x0));
        l2 = 1.0f / std::sqrt(l2);
        d->sun_direction[0] = l2 * x0;
        d->sun_direction[1] = l2 * y0;
        d->sun_direction[2] = l2 * z0;                                 // 0x80495c78 -> 0x8049484c
    } else {
        float inv = 1.0f / len;
        d->sun_direction[0] = inv * x;
        d->sun_direction[1] = s->sun_direction[1] * inv;
        d->sun_direction[2] = s->sun_direction[2] * inv;
    }

    // 0x80494850..0x80494890
    {
        float a = s->unk_6f0[0], b = s->unk_6f0[1], c = s->unk_6f0[2];
        float k = s->unk_718, w = s->unk_6fc;
        float r0 = k * a, r1 = k * b, r2 = k * c;
        d->unk_6fc.set_bits(bits_of(1.0f));
        d->unk_718 = w;
        d->unk_6f0[0] = r0;
        d->unk_6f0[1] = r1;
        d->unk_6f0[2] = r2;
    }
    // 0x80494894..0x80494900: seven 16-byte words in unk_760 (0x28 apart), each loaded +0 / +8 then stored +8 then
    // +0; the offsets are the sky's, the halves addressed as the code does (o and o + 8 from the object)
    {
        const uint8_t* src = reinterpret_cast<const uint8_t*>(s);
        uint8_t* dst = reinterpret_cast<uint8_t*>(d);
        for (uint32_t o : {0x760u, 0x788u, 0x7b0u, 0x7d8u, 0x800u, 0x828u, 0x850u}) {
            uint64_t lo, hi;
            std::memcpy(&lo, src + o, 8);
            std::memcpy(&hi, src + (o + 8), 8);
            std::memcpy(dst + (o + 8), &hi, 8);
            std::memcpy(dst + o, &lo, 8);
        }
    }
    d->unk_ab0 = s->unk_ab0;
    d->unk_ad0 = s->unk_ad0;
    d->unk_af0 = s->unk_af0;
    d->unk_860 = s->unk_860;
    {
        float s2 = s->unk_8c0, s4 = s->unk_8e0, s5 = s->unk_900;
        float s0 = s->fog_start, s1 = s->fog_end;
        d->fog_start = s0;
        d->fog_end = s1;
        d->unk_8c0 = clamp0_mi(s2);
        d->unk_8e0 = clamp0_mi(s4);
        d->unk_900 = clamp0_mi(s5);
    }
    {
        float s5 = s->unk_960, s6 = s->unk_980;
        float s16 = scene.unk_db0, s17 = scene.unk_dbc;
        float s1 = s->unk_9c0[3], s0 = s->unk_9c0[2], s2 = s->unk_920, s4 = s->unk_940;
        uint64_t q9c0;
        std::memcpy(&q9c0, s->unk_9c0[0].bytes, 8);
        s16 = s16 * s17;                                               // 0x8049498c
        s5 = clamp0_mi(s5);
        s1 = s16 * s1;                                                 // 0x80494998
        s6 = s6 < 0.5f ? 0.5f : s6;                                    // fcsel s6, s7(0.5), s6, mi
        float s7 = s->unk_9a0;
        std::memcpy(d->unk_9c0[0].bytes, &q9c0, 8);
        d->unk_9c0[2] = s0;
        d->unk_920 = s2;
        d->unk_940 = s4;
        d->unk_960 = s5;
        d->unk_9c0[3] = s1;
        d->unk_980 = s6;
        d->unk_9a0 = clamp0_mi(s7);
    }
    {
        float s0 = s->unk_678, s1 = s->unk_6b8, s2 = s->unk_698;
        s0 = clamp0_mi(s0);
        s1 = clamp0_mi(s1);
        float s4 = s2 > 1.0f ? 1.0f : s2;                              // fcsel s4, s4(1), s2, gt
        d->unk_678 = s0;
        d->unk_6b8 = s1;
        s2 = s2 < 0.0f ? 0.0f : s4;                                    // fcsel s2, zero, s4, mi (on the old s2)
        s0 = s2 < 0.0f ? 0.0f : s2;
        d->unk_698 = s0;
    }
    const Camera* cam = view.cameras;                                  // x23 = [view+0x18]
    sky_atmosphere_update(scene.sky, idx, camera_record(view), cam->unk_228, cam->unk_22c);   // 0x80494a2c
    return scene.sky_source->flags;                                    // 0x80494a30
}

/// The item's sky fog words (env 0x400..0x45f): from the sky source when it is copied with fog on and both fog
/// settings bytes are set, else fixed defaults; then the atmosphere update on the source. The words are mostly the
/// source's fog ranges as scale / offset pairs and clamped values (meaning of most unknown).
/// 0x80494a50..0x80494bb8 (+ cold 0x80495a80..0x80495ad4).
HR_PORT_SEPARATE void sky_fog_write(Scene& scene, View& view, Item& it, uint32_t idx, uint32_t sky_flags) {
    const Sky* s = scene.sky_source;
    const bool on = ((SkyFlag::kCopy | SkyFlag::kFog) & ~sky_flags) == 0 && s->fog_settings->enabled_a == 1 &&
                    s->fog_settings->enabled_b == 1;                   // 0x80494a50..0x80494a74
    if (on) {
        const SkyFogSettings* f = s->fog_settings;
        float s0 = s->unk_8c0;
        float s4 = s->fog_start, s5 = s->fog_end;
        float s21 = s->unk_960, s22 = s->unk_980;
        s5 = s5 - s4;                                                  // 0x80494a9c
        float s18 = f->unk_b74;
        float s1 = s->unk_9c0[1], s2 = s->unk_9c0[2], s3 = s->unk_9c0[3];
        float s19 = s->unk_920, s20 = s->unk_940;
        float s7 = clamp0_mi(s0);
        float s16 = clamp0_mi(s->unk_8e0);
        s5 = 1.0f / s5;                                                // 0x80494ac0
        float s17 = clamp0_mi(s->unk_900);
        s4 = s5 * s4;                                                  // 0x80494ad0
        float v9c0 = s->unk_9c0[0];
        s21 = clamp0_mi(s21);
        s22 = s22 < 0.5f ? 0.5f : s22;
        float s23 = s->unk_9a0;
        it.sky_fog_scale = s5;
        it.sky_fog_offset = s4;
        it.unk_608 = scene.sky_source->unk_860;                        // reloaded (0x80494afc)
        s23 = clamp0_mi(s23);
        it.unk_614 = s17;
        it.unk_618 = s7;
        it.unk_61c = s18;
        it.unk_60c = scene.unk_de8;
        const float eps = f32_from_bits(0x35a00000u);                  // 1.1920929e-06
        it.unk_610 = fmaxnm_a64(s16, eps);
        float r = 1.0f / (s20 - s19);                                  // 0x80494b34
        it.unk_620 = r;
        it.unk_624 = r * s19;
        it.unk_62c.set_bits(bits_of(1.0f));
        it.unk_628 = (scene.env_flags & SceneEnvFlag::kSkyFog628Off) == 0 ? 1.0f : 0.0f;   // fcsel s24, s6, eq
        it.unk_638 = fmaxnm_a64(s22, eps);
        it.unk_630 = fmaxnm_a64(s21, eps);
        float m = s23 > kFogMax ? kFogMax : s23;                       // 0x80494b78
        it.unk_63c = 1.0f - m;
        it.unk_640[0] = v9c0;
        it.unk_640[1] = s1;
        it.unk_640[2] = s2;
        it.unk_640[3] = s3;
    } else {                                                           // 0x80495a80: the defaults
        zero_pair(&it.unk_608);                           // unk_608, unk_60c
        zero_pair(&it.unk_618);                           // unk_618, unk_61c
        zero_pair(&it.unk_628);                           // unk_628, unk_62c
        zero_pair(&it.unk_5f0[0]);
        zero_pair(&it.unk_5f0[2]);
        store_pair(&it.sky_fog_scale, 5e-4f, f32_from_bits(0x3851b718u));   // sky_fog_offset: 5.0000002e-05
        store_pair(&it.unk_610, 1.0f, 1.0f);                           // unk_610, unk_614
        store_pair(&it.unk_620, 1.0f, 0.0f);                           // unk_620, unk_624
        store_pair(&it.unk_630, 1.0f, 0.0f);                           // unk_630, unk_634
        it.unk_638.set_bits(bits_of(1.0f));
        it.unk_63c = 0.0f;                                             // 0x80494b84 with s4 = 0
        it.unk_640[0] = 1.0f;
        it.unk_640[1] = 0.0f;
        it.unk_640[2] = 1.0f;
        it.unk_640[3] = 0.0f;
    }
    const Camera* cam = view.cameras;                                  // 0x80494ba0..0x80494bb8
    sky_atmosphere_update(scene.sky_source, idx, view.cameras + view.camera_index, cam->unk_228, cam->unk_22c);
}

// ==== 0x80494bbc: the scalar inputs ==================================================================================

/// The item's scalar inputs: scene values copied as they are (wetness, cloud fade, the fluid and water surface
/// words), a few derived ones (an inverse power, a guarded reciprocal, the rain intensity scaled by the clamped
/// frame size), and P's unk_134 unless the scene overrides it. Also loads the player object and two of its words,
/// which the player / wind step stores much later. Most of the copied words' meaning is unknown.
/// 0x80494bbc..0x80494d3c (+ cold 0x80495a0c..0x80495a14, 0x80495b24..0x80495b44, 0x80497520..0x8049754c).
HR_PORT_SEPARATE PlayerInputs scalar_inputs_write(Scene& scene, Item& it, const Globals& globals) {
    PlayerInputs p;
    p.player = globals.player;                                         // 0x80494bbc..0x80494bc4
    p.height = p.player->height;
    p.unk_2ac = p.player->unk_2ac;

    it.unk_3d0 = scene.unk_d94;                                        // 0x80494bd8
    float v3d4 = scene.unk_1544 == kByteTrue                           // b[x21+0x59c] (C: 0x80494be0)
                     ? scene.unk_1540                                  // 0x80495a0c
                     : param_walk(scene.env_param, EnvParamOwn::kUnk134, kEnv)->env.unk_134;   // f_80494300
    it.unk_3d4 = v3d4;
    it.unk_3d8 = 1.0f / math_powf(v3d4, 4.0f);                         // 0x80494c08..0x80494c14
    it.unk_3dc = scene.unk_ef0;
    it.unk_3e0 = scene.unk_d78;
    it.unk_3e4 = scene.unk_d7c;
    if (scene.env_flags & SceneEnvFlag::kOverrideD78) {                // tbnz w8, #9 -> 0x80495b24 (s1 = 1.0)
        it.unk_3e0 = (scene.env_flags & SceneEnvFlag::kD78On) == 0 ? 0.0f : 1.0f;
        it.unk_3e4 = (scene.env_flags & SceneEnvFlag::kD7cOn) == 0 ? 0.0f : 1.0f;   // reloaded (0x80495b34)
    }

    std::memcpy(it.water_surface[0].bytes, scene.water_surface->words[0].bytes, 8);   // 0x80494c44..0x80494c4c
    std::memcpy(it.water_surface[2].bytes, scene.water_surface->words[2].bytes, 8);
    std::memcpy(it.fluid_grid[0].bytes, scene.fluid->grid_words[0].bytes, 8);   // 0x80494c50..0x80494c6c
    std::memcpy(it.fluid_grid[2].bytes, scene.fluid->grid_words[2].bytes, 8);
    std::memcpy(it.fluid_grid[4].bytes, scene.fluid->grid_words[4].bytes, 8);
    std::memcpy(it.fluid_grid[6].bytes, scene.fluid->grid_words[6].bytes, 8);

    it.unk_90 = scene.b90->unk_18 * scene.b90->unk_28;                 // 0x80494c70..0x80494c80
    {
        float a = scene.b90->unk_18 * scene.b90->unk_28;               // reloaded (0x80494c84..0x80494c9c)
        double ad = (double)a;
        float inv = 1.0f / a;
        it.unk_94 = ad > 1e-5 ? inv : 1e6f;                            // g_83ca3510, g_83e60c64; fcsel gt
    }
    float rain_scale;
    {
        float s0 = scene.base_frame_size * scene.resolution_scale;     // 0x80494cc8
        s0 = s0 * f32_from_bits(0x3a72b9d6u);                          // g_83e61318 (1/1080)
        float s1 = s0 > 1.0f ? 1.0f : s0;
        rain_scale = s0 < 0.5f ? 0.5f : s1;                            // fcsel s8, s2, s1, mi (on s0)
    }
    it.rain_exposure_rate = scene.rain_exposure_rate;
    it.humidity_wet_ratio = scene.humidity_wet_ratio;
    float rain = param_walk(scene.env_param, EnvParamOwn::kRainFallIntensity, kEnv)->env.rain_fall_intensity;
    it.unk_18c.set_bits(0u);                                                // 0x80494cf4..0x80494d30
    it.rain_fall_intensity = rain * rain_scale;
    return p;
}

// ==== 0x80494d40: the light slots ====================================================================================


/// Two vec4 per water fog entry into the item's light slot table (env 0x2d0..), indexed by the entry's type: the
/// first the entry's colour and mul colour each scaled by 10^(8a - 7), the second its far density and unk_38. Runs
/// over P's entries (loop 1, 0x80494d40..0x80494f9c) and over the stage node's children (loop 2, 0x80495484..
/// 0x804956c0, inside the stage section); groups last to first, nodes in order.
HR_PORT_SEPARATE void light_slots_write(Item& it, const ParamGroup* head) {
    param_groups_last_to_first(head, [&](const ParamGroup* g) {
        int32_t k = 0;                                                 // 0x80494da0: the first node before the test
        do {
            const ParamNode* n = g->nodes[k];
            const int64_t i2 = (int64_t)param_walk(n, WaterFogOwn::kType, kEnv)->water_fog_entry.type << 1;  // lsl
            const int64_t i2b = (int64_t)(int32_t)i2 | 1;              // sxtw w23; orr #1

            const WaterFogEntry& a = param_walk(n, WaterFogOwn::kColor, kEnv)->water_fog_entry;
            float c1r = a.color[0], c1g = a.color[1], c1b = a.color[2], c1w = a.color[3];
            float p1 = math_powf(10.0f, std::fma(c1w, 8.0f, -7.0f));   // fmadd s1, s3, s12(8), s0(-7)
            float s15 = c1r * p1, s11 = c1g * p1, s14 = c1b * p1;

            const WaterFogEntry& b = param_walk(n, WaterFogOwn::kMulColor, kEnv)->water_fog_entry;
            float c2r = b.mul_color[0], c2g = b.mul_color[1], c2b = b.mul_color[2], c2w = b.mul_color[3];
            float p2 = math_powf(10.0f, std::fma(c2w, 8.0f, -7.0f));
            // the slot by its byte offset, as the code forms it (the type from the file is not range checked)
            auto* slot = reinterpret_cast<Raw<float>*>(it.light_slots[0][0].bytes + i2 * 0x10);   // add x8, x22, x23, lsl #4
            slot[3] = 0.0f;
            float r = std::fma(1.0f - c2r, p2, s15);                   // fmadd s1, s1, s0, s15
            float gg = std::fma(1.0f - c2g, p2, s11);
            float bb = std::fma(1.0f - c2b, p2, s14);
            slot[0] = r;
            slot[1] = gg;
            slot[2] = bb;

            float far = param_walk(n, WaterFogOwn::kFarDensity, kEnv)->water_fog_entry.far_density;   // 0x80494e6c
            float v38 = param_walk(n, WaterFogOwn::kUnk38, kEnv)->water_fog_entry.unk_38;            // 0x80494e84
            auto* slot2 = reinterpret_cast<Raw<float>*>(it.light_slots[0][0].bytes + i2b * 0x10);
            std::memset(slot2[2].bytes, 0, 8);
            slot2[0] = far;
            slot2[1] = v38;
            ++k;
        } while (k < (int32_t)g->count);                               // 0x80494eac..0x80494eb4 (count reloaded)
    });
}

// ==== 0x80494fa0: phase 2 ============================================================================================

/// Phase 2: the frame's two flag bits from the view state's gated bits (each gate enables reading a value bit of the
/// same word, when its count is positive) and the scene's bytes; then fixed flags on the frame's view record and
/// one bit cleared in the 0x3280 record the view names. Meaning of every bit unknown.
/// 0x80494fa0..0x804950c8 (+ cold 0x80495a18..0x80495a28, 0x80495ad8..0x80495af0, 0x80495b54..0x80495b88).
HR_PORT_SEPARATE void phase2_frame_flags(Scene& scene, Frame& frame, View& view, uint32_t idx) {
    uint32_t a = 0, b = 0;                                             // w9, w10
    if (view.state_object) {                                           // 0x80494fa8
        const ViewState& v = view.state;
        if ((int32_t)v.count_a >= 1 && (v.flags_a & ViewStateFlag::kGateA0))   // -> 0x80495b5c
            a = (int32_t)v.count_a <= 0 ? 0 : (v.flags_a >> ViewStateFlag::kValue0Bit) & 1;
        if ((int32_t)v.count_b >= 1 && (v.flags_b & ViewStateFlag::kGateB0))   // else 0x80495864
            b = (int32_t)v.count_b <= 0 ? 0 : (v.flags_b >> ViewStateFlag::kValue0Bit) & 1;
    }
    uint8_t f = frame.flags;
    if (((a & 1) || (b & 1)) && masked_byte(scene.render_flags, SceneRenderFlag::kFrameFlagUnk0))  // 0x80495ad8
        f |= FrameFlag::kUnk0;
    else f &= (uint8_t)~FrameFlag::kUnk0;
    frame.flags = f;                                                   // 0x80495000
    uint32_t c = 0, d = 0;                                             // w10, w11
    if (view.state_object) {
        const ViewState& v = view.state;
        if ((int32_t)v.count_a >= 1 && (v.flags_a & ViewStateFlag::kGateA1))   // -> 0x80495a18
            c = (int32_t)v.count_a <= 0 ? 0 : (v.flags_a >> ViewStateFlag::kValue1Bit) & 1;
        if ((int32_t)v.count_b >= 1 && (v.flags_b & ViewStateFlag::kGateB1))   // -> 0x80495b78
            d = (int32_t)v.count_b <= 0 ? 0 : (v.flags_b >> ViewStateFlag::kValue1Bit) & 1;
    }
    if ((scene.unk_15f1 & 1) || ((d | c | scene.unk_15f2) & 1)) f |= FrameFlag::kUnk1;   // 0x80495044..0x80495058
    else f &= (uint8_t)~FrameFlag::kUnk1;
    frame.flags = f;

    Frame::ViewRecords* vr = frame.view_records;                       // 0x80495064..0x8049509c
    FrameViewRecord* rec = vr->count <= idx ? vr->records : vr->records + idx;   // csel ls
    rec->flags = (rec->flags & ~FrameViewFlag::kClearedByPhase2) | FrameViewFlag::kSetByPhase2;

    const int64_t i = (int8_t)view.record_3280_index;                  // ldrsb x8, [x20, #0x4df]
    const int64_t j = frame.record_3280_count > (uint32_t)i ? i : 0;   // cmp w9, w8; csel hi
    frame.records_3280[j].flags = frame.records_3280[j].flags & 0xfe;
}

// ==== 0x804950d4: phase 1 ============================================================================================

namespace {

/// Whether the running event is "Dm_SY_Ocarina" (the event name, cut at its buffer end, compared inline unless it is
/// the literal itself); with the frame's a58 state on, the c10 object's event fields are set, else cleared (unless
/// C10Flag::kKeepOcarinaEvent); the fluid's FluidFlag::kOcarinaEvent follows the match.
/// 0x804953d4..0x80495414 (+ cold 0x80495734..0x80495a08, 0x80497814..0x8049785c, 0x80499474..0x80499488,
/// 0x80495c14..0x80495c28).
void ocarina_event_check(Scene& scene, const Frame& frame, const Globals& g) {
    C10Object* c10 = scene.c10;
    uint32_t event_flag;
    if (!g.event) {                                                    // 0x80495c14
        if (!(c10->flags & C10Flag::kKeepOcarinaEvent)) c10->ocarina_event = 0;
        event_flag = 0;
    } else {
        bool match = false;
        if (g.event_name_object) {                                     // 0x804953e4
            g.event_name[g.event_name_size - 1] = 0;                   // sturb wzr, [x9, #-1] (0x80495740)
            if (g.event_name_is_literal) {
                match = true;                                          // 0x80495754 -> 0x804959fc
            } else {
                static const char kName[] = "Dm_SY_Ocarina";           // g_83cb8b71; the bytes compared inline
                const char* p = g.event_name;
                match = true;
                for (int i = 0; i < 14; ++i)
                    if (p[i] != kName[i]) { match = false; break; }
            }
        }
        if (match && frame.a58) {                                      // 0x804959fc -> 0x80497814
            const A58Object* a = frame.a58;
            if (a->unk_10e0 != kByteTrue || !(a->unk_268 >= 2.0f)) {   // b.ne / b.lt (NaN: taken) -> 0x80499474
                if (!(c10->flags & C10Flag::kKeepOcarinaEvent)) c10->ocarina_event = 0;
            } else if (!(c10->flags & C10Flag::kKeepOcarinaEvent)) {
                float s0 = a->unk_208;
                c10->ocarina_event = 1;
                c10->ocarina_event_range.set_bits(bits_of(100000.0f));
                c10->ocarina_event_value = s0;
            }
            event_flag = FluidFlag::kOcarinaEvent;                     // 0x80499484
        } else {
            if (!(c10->flags & C10Flag::kKeepOcarinaEvent)) c10->ocarina_event = 0;   // 0x804953ec
            event_flag = match ? FluidFlag::kOcarinaEvent : 0u;        // a match without a58: 0x80499484
        }
    }
    Fluid* fluid = scene.fluid;                                        // 0x80495404
    fluid->flags = (fluid->flags & ~FluidFlag::kOcarinaEvent) | event_flag;
}

}  // namespace

/// Phase 1: the procedural lights, the frame shadow record's light set from the scene's light state, two engine
/// calls, the record's split distances (the cascade record's distances over the shadow caster's divisor, clamped,
/// subtracted from the light list's values), the scene's LOD distance limit, the view setup when the frame asks,
/// and the Ocarina event check. Most values' meaning unknown (unk_).
/// 0x804950d4..0x80495418 (+ cold 0x80495734..0x80495a08, 0x80495a2c..0x80495a70, 0x80495af4..0x80495af8,
/// 0x80495b8c..0x80495c28, 0x80497550..0x8049757c, 0x80497814..0x8049785c, 0x80499474..0x80499488).
HR_PORT_SEPARATE void phase1_lights_and_shadows(Scene& scene, Frame& frame, View& view, uint32_t idx,
                                                const Globals& g) {
    scene_env_procedural_lights(&scene, &scene.items[clamp_index(scene.item_count, idx)], idx);   // 0x80495100
    const uint32_t ri = clamp_index(frame.shadow_record_count, idx);
    LightSet* ls = frame.shadow_record_links[ri].light_set;            // 0x80495104..0x80495120
    if (ls) {
        const LightState* l = scene.light_state;
        float s0;
        if (!l) {                                                      // 0x80495b8c
            ls->direction[0].set_bits(bits_of(0.0f));                           // the constants as integer words
            ls->direction[1].set_bits(bits_of(0.0f));
            ls->direction[2].set_bits(bits_of(1.0f));
            ls->unk_0c.set_bits(bits_of(0.0f));
            ls->color[0].set_bits(bits_of(1.0f));
            ls->color[1].set_bits(bits_of(1.0f));
            s0 = 1.0f;
        } else {
            ls->direction[0] = l->unk_198[0];
            ls->direction[1] = l->unk_198[1];
            ls->unk_0c.set_bits(bits_of(0.0f));
            ls->direction[2] = l->unk_198[2];
            float k = l->intensity;
            ls->color[0] = l->color[0] * k;
            ls->color[1] = l->color[1] * k;
            s0 = l->color[2] * k;
        }
        ls->color[2] = s0;                                             // 0x80495184
        ls->unk_1c.set_bits(bits_of(0.0f));
        ls->unk_2c.set_bits(bits_of(1.0f));
        ls->unk_48 = scene.sky_source->unk_ad0;
        ls->unk_4c = scene.sky_source->unk_af0;
    }
    light_set_consume(g.light_set_owner, idx, ls, &view);              // 0x804951c0
    if (scene.ef8_object) ef8_object_update(scene.ef8_object, &frame, &view);   // 0x80495ba4

    // 0x804951cc..0x80495370: the split distances
    const CascadeRecord& cr = scene.cascades[clamp_index(scene.cascade_count, idx)];
    const float s10 = cr.unk_7358;
    float s8 = cr.unk_7364;
    float s9 = s10;
    const Frame::ShadowRecordLinks& rp = frame.shadow_record_links[ri];
    if (rp.caster_record) {
        const uint16_t h = rp.caster_record_mem->flags;
        const void* obj;
        bool have = true;
        if ((h & (CasterRecordFlag::kUnk0 | CasterRecordFlag::kUnk5)) && (h & CasterRecordFlag::kUnk1)) {   // ccmp
            if (rp.caster_1f0) obj = rp.caster_1f0_160;                // 0x80495bc0
            else obj = rp.caster_80 ? rp.caster_80 : g.caster_fallback;
        } else {
            obj = rp.caster_80 ? rp.caster_80 : g.caster_fallback;     // 0x80495248..0x80495258
        }
        if (!obj) have = false;                                        // cbz x0 -> 0x80495af4
        if (have) {
            const void* c = cast_shadow_caster(obj);                   // vfunc 0 with g_84c9fea0
            if (c) {
                s9 = caster_value_30(c);
                s8 = caster_value_20(c);
            }
        }
    }
    {
        float s0 = s10 / s9;                                           // 0x804952b4
        float s16 = fminnm_a64(s8, 1.0f) * scene.unk_d98;
        s0 = s0 + -1.0f;
        s9 = s0 < 0.0f ? 0.0f : s0;                                    // fcsel s9, zero, s0, mi
        float s6 = fminnm_a64(s9, 4.0f);
        float s7 = scene.unk_d9c * s6;
        s6 = s6 * s16;
        const LightList* L = frame.light_list;
        ShadowRecord& R = frame.shadow_records[ri];
        R.split_distances[1] = L->unk_1028 - s7;
        R.split_distances[0] = L->unk_1008 - s6;
        R.split_distances[3] = L->unk_1068 - s7;
        R.split_distances[2] = L->unk_1048 - s6;
        R.split_distances[5] = L->unk_10a8;
        R.split_distances[4] = L->unk_1088;
    }
    {
        float offset = scene.lod_distance_offset;                      // 0x80495374..0x804953c4
        float n = param_walk(scene.lod_param, ModelLodOwn::kStaticOffset, kEnv)->lod.static_offset;   // g_84ca99b8
        float s0 = n + offset;
        scene.lod_distance_limit = std::fma(-scene.lod_fovy, s9, -s0);  // fnmadd s0, s1, s9, s0: -s0 - s1 * s9
    }
    if (frame.view_setup_flags & 3) {                                  // 0x804953c8 -> 0x80495a2c
        store_pair(&view.unk_4e8, 6.0f, 7.0f);
        view.setup_flags = (view.setup_flags & ~ViewSetupFlag::kClearedByPhase1) | ViewSetupFlag::kSetByPhase1;
        view_setup_refresh(&view, g.view_setup_a, g.view_setup_b);
    }
    ocarina_event_check(scene, frame, g);
}

// ==== 0x8049541c: the stage handle and section =======================================================================

/// Takes the parameter handle H when it exists and its object casts to a stage node: the reference count goes up
/// (ldadd). Returns null when it is not taken. The handle is re-read after the cast as the code does.
/// 0x8049541c..0x80495478 (+ cold 0x80495c80..0x80495cc8); the second acquire 0x80496654..0x804966b0 (+ 0x80497108..).
HR_PORT_SEPARATE ParamHandle* param_handle_acquire(const Globals& g) {
    ParamHandle* h = g.handle;                                         // ldr x8, [x20, #0x38] (0x80495430)
    if (!h) return nullptr;                                            // cbz x8 -> 0x80495f10
    if (!h->object) return nullptr;                                    // 0x80495448
    if (!cast_param_object(h->object, kStage)) return nullptr;         // 0x8049545c / 0x80495460
    h = g.handle;                                                      // reloaded (0x80495464)
    if (!h) return nullptr;
    h->ref_count += 1;                                                 // ldadd (0x80495474)
    return h;
}

/// The stage section: with the handle taken and its node set, the light slots from the stage's children (loop 2),
/// the stage's unk_346 flag (returned, kept for item unk_3c), the height map words from the stage's HeightMapParam
/// at the player's height, and the c10 object's mode bytes from the scene's stage mode (StageMode::kFromParam takes
/// the stage's mode, or kMode3 when the flag table or E898 says so). Then the handle is released.
/// 0x8049541c..0x80495f0c (+ cold 0x80495cd4..0x80495f10, 0x80496b7c.., 0x80496e10.., 0x804970f0.., 0x80497580..).
HR_PORT_SEPARATE float stage_section(Scene& scene, Item& it, const Globals& globals, const Player* g) {
    float flag = 0.0f;                                                 // movi d8, #0 (0x80495424)
    ParamHandle* h = param_handle_acquire(globals);
    if (!h) return flag;                                               // -> 0x80495f10
    if (h->node) {                                                     // cbz x0 -> 0x80495eec (the release)
        light_slots_write(it, stage_param_children(h->node));          // loop 2 (0x80495484..)

        flag = param_walk(h->node, StageOwn::kUnk346, kStage)->stage.unk_346 != 0 ? 1.0f : 0.0f;   // 0x80495cdc
        const ParamNode* n = param_walk(h->node, StageOwn::kHeightMap, kStage);   // 0x80495d08 (f_80839480 cold)
        const void* src = n->height_map_param;
        uint32_t layer = scene.fluid ? scene.fluid->height_map_layer : 0;   // 0x80495d18..0x80495d24, 0x80497100
        scene_env_height_map_params(g->position[1], it.height_map_param0, it.height_map_param1, src, layer);
        alignas(16) uint8_t a[16], b[16];
        scene_env_height_map_params_b(g->position[1], a, b, src);   // 0x80495d58 (G's +0x2a0 reloaded)
        std::memcpy(scene.volume_fog_context->height_map_param0[0].bytes, a, 16);   // 0x80495d5c..0x80495d68
        std::memcpy(scene.volume_fog_context->height_map_param1[0].bytes, b, 16);   // 0x80495d6c..0x80495d74

        const uint32_t table_flag = flag_table_lookup(globals.flag_table);
        const ParamNode* m = param_walk(h->node, StageOwn::kMode, kStage);   // 0x80495e50..0x80495e64
        StageMode mode = scene.stage_mode;
        if (mode == StageMode::kFromParam) {                           // 0x80495e6c
            StageMode v = m->stage.mode;
            uint32_t bit = table_flag | (uint8_t)(globals.e898->flags >> E898Flag::kStageMode3Bit);
            mode = (bit & 1) ? StageMode::kMode3 : v;
        }
        C10Object* c10 = scene.c10;
        c10->mode_not_1 = mode != StageMode::kMode1;
        c10->mode_is_2 = mode == StageMode::kMode2;
        c10->mode_not_3 = mode != StageMode::kMode3;
        const uint32_t env = scene.env_flags;
        const uint64_t render = scene.render_flags;
        c10->unk_2c = (env & SceneEnvFlag::kC10FromEnv) == 0
                          ? (uint8_t)((render >> std::countr_zero(SceneRenderFlag::kC10Unk2c)) & 1)
                          : (uint8_t)((env >> SceneEnvFlag::kC10ValueBit) & 1);   // csel eq
    }
    param_handle_release(h, globals);                                  // 0x80495eec
    return flag;
}

/// The flag table lookup of the key 0xaae0bd8b (its string unknown): table 1 by open addressing (the value's byte),
/// else table 2 (the object's value word when its ready count is at least 1), else 0. The probe index is the key
/// modulo the slot count, stepping by one and wrapping, until an empty slot or the start.
/// 0x80495d78..0x80495e4c (+ cold 0x80497580..0x804975e4).
HR_PORT_SEPARATE uint32_t flag_table_lookup(const FlagTable* t) {
    constexpr uint32_t kKey = 0xaae0bd8bu;                             // mov w21, #0xbd8b; movk #0xaae0, lsl #16
    if (t->slots && t->slot_count) {                                   // 0x80495d84..0x80495d90
        const uint32_t n = t->slot_count;
        const uint32_t start = kKey % n;                               // udiv / msub
        uint32_t s = start;
        for (;;) {
            const int64_t si = (int32_t)s;                             // sxtw x12, w13; sbfiz
            const uint32_t key = t->slots[si * 2];
            if (key == kKey) {                                         // 0x80495e2c
                uint32_t vi = t->slots[si * 2 + 1];
                vi = vi < t->value_count ? vi : 0;                     // csel lo
                // smaddl; ldrb w20, [x8, #0x16] (the byte offset formed as the code does)
                return reinterpret_cast<const uint8_t*>(t->values)[(int64_t)(int32_t)vi * sizeof(FlagValue) +
                                                                   offsetof(FlagValue, value)];
            }
            if (key == 0) break;                                       // cbz w13 -> table 2
            const uint32_t nx = (uint32_t)(int32_t)si + 1;
            s = ((int32_t)nx >= (int32_t)n) ? 0 : nx;                  // cmp w13, w9; csinc w13, wzr, w12, ge
            if (s == start) break;
        }
    }
    if (t->object_slots && t->object_slot_count) {                     // 0x80495dd4..0x80495de0
        const uint32_t n = t->object_slot_count;
        const uint32_t start = kKey % n;
        uint32_t s = start;
        for (;;) {
            const uint32_t key = t->object_slots[(int64_t)(int32_t)s * 2];   // sbfiz x13, x12, #3, #32
            if (key == 0) return 0;                                    // cbz w13 -> 0x80495e24
            const int64_t si = (int32_t)s;
            if (key == kKey) {                                         // 0x80497580
                const uint32_t* vw = &t->object_slots[si * 2 + 1];
                uint32_t vi = *vw < t->object_count ? *vw : 0;
                const FlagObject* obj = &t->objects[(int64_t)(int32_t)vi];
                if (flag_object_ready_count(obj) < 1) return 0;        // cmp w0, #1; b.lt -> 0x804975e0
                vi = *vw < t->object_count ? *vw : 0;                  // reloaded (0x804975b4..0x804975c4)
                return *t->objects[(int64_t)(int32_t)vi].value;        // ldr x8, [x8, #0x28]; ldr w20, [x8]
            }
            const uint32_t nx = (uint32_t)si + 1;
            s = ((int32_t)nx >= (int32_t)n) ? 0 : nx;
            if (s == start) return 0;
        }
    }
    return 0;                                                          // 0x80495e24
}

/// Releases the handle: the reference count goes down by CAS; the last reference (count 1) first queues the
/// handle's name hash in the release queue when the queue's filter accepts it (the name cut at its buffer end,
/// hashed with the object's seed; a zero hash or a full ring queues nothing), then sets the count to 0.
/// Single-threaded here, so each CAS succeeds. 0x80495eec..0x80495f0c with 0x80496ff4..0x804970a8, and
/// 0x80497c68..0x80497c88 with 0x80498e9c..0x80498f50.
HR_PORT_SEPARATE void param_handle_release(ParamHandle* h, const Globals& g) {
    for (;;) {
        uint32_t c = h->ref_count;                                     // 0x80495eec
        if (c - 1 == 0) {                                              // subs; b.eq 0x80496ff4
            ReleaseQueue* q = g.release_queue;
            if (release_queue_accepts(q->filter, h)) {                 // tbz w0, #0
                h->name[h->name_size - 1] = 0;                         // sturb wzr, [x8, #-1] (0x80497024)
                uint64_t seed = handle_hash_seed(h->object);
                uint64_t hash = util_hash_murmur64a_cstr(h->name, seed);
                if (hash != 0) {                                       // cbz x0
                    for (;;) {
                        int32_t head = q->head;                        // 0x8049704c
                        // sub; b.ge (signed, the 32-bit difference wrapping): full
                        if ((int32_t)((uint32_t)head - (uint32_t)q->tail) >= q->capacity) break;
                        q->head = head + 1;                            // CAS head -> head + 1
                        q->ring[(uint32_t)(q->capacity - 1) & (uint32_t)head] = hash;   // dmb; str x0, [x8, w9, uxtw #3]
                        break;
                    }
                }
            }
            if (h->ref_count == 1) { h->ref_count = 0; return; }       // cas w9(1), wzr; cmp w9, #1
            continue;
        }
        h->ref_count = c - 1;                                          // cas
        return;
    }
}

// ==== 0x80495f10: the water fog and the fog sets =====================================================================

namespace {

/// F, P's water fog node (the walk's parent is f_831c8970, C: 0x804970d4; ldr x23, [x20, #0x38])
const ParamNode* water_fog_node(const Scene& scene) {
    return param_walk(scene.env_param, EnvParamOwn::kWaterFog, kEnv)->water_fog;
}

}  // namespace

/// The item's water fog words (env 0x350..0x36c) each move toward F's target by the scene's blend weight w
/// (x += w * (target - x)): the colour target is F's colour and mul colour scaled by 10^(8a - 7), then F's far
/// density and unk_38; the colour's w and the last two words move toward 0. 0x80495f10..0x804960e0.
HR_PORT_SEPARATE void water_fog_blend(Scene& scene, Item& it) {
    const ParamNode* f = water_fog_node(scene);
    const WaterFogEntry& a = param_walk(f, WaterFogOwn::kColor, kEnv)->water_fog_entry;   // 0x80495f2c..0x80495f70
    float c1r = a.color[0], c1g = a.color[1], c1b = a.color[2], c1w = a.color[3];
    float p1 = math_powf(10.0f, std::fma(c1w, 8.0f, -7.0f));
    float s11 = c1r * p1, s13 = c1g * p1, s12 = c1b * p1;
    const WaterFogEntry& b = param_walk(f, WaterFogOwn::kMulColor, kEnv)->water_fog_entry;   // 0x80495f6c..
    float c2r = b.mul_color[0], c2g = b.mul_color[1], c2b = b.mul_color[2], c2w = b.mul_color[3];
    float p2 = math_powf(10.0f, std::fma(c2w, 8.0f, -7.0f));

    float s4 = it.water_fog_color[0];                                  // 0x80495fa8..0x80496004
    float s5 = scene.blend_weight;
    float s2 = 1.0f - c2r, s3 = 1.0f - c2g, s1 = 1.0f - c2b;
    s3 = std::fma(s3, p2, s13);
    s1 = std::fma(s1, p2, s12);
    float s6 = s11 - s4;
    float s0 = std::fma(s2, p2, s6);
    it.water_fog_color[0] = std::fma(s0, s5, s4);
    s0 = it.water_fog_color[1];
    it.water_fog_color[1] = std::fma(s3 - s0, s5, s0);
    s0 = it.water_fog_color[2];
    it.water_fog_color[2] = std::fma(s1 - s0, s5, s0);
    s0 = it.water_fog_color[3];
    it.water_fog_color[3] = fmsub(s0, s5, s0);                         // fmsub s0, s0, s5, s0

    float far = param_walk(f, WaterFogOwn::kFarDensity, kEnv)->water_fog_entry.far_density;   // 0x80496008..
    float v38 = param_walk(f, WaterFogOwn::kUnk38, kEnv)->water_fog_entry.unk_38;            // 0x80496020..
    float k = scene.blend_weight;
    float t = it.unk_178[0];
    it.unk_178[0] = std::fma(-t, k, t);                               // fmsub: t - t * k
    t = it.unk_178[1];
    it.unk_178[1] = std::fma(-t, k, t);
    t = it.water_fog_far_density;
    it.water_fog_far_density = std::fma(far - t, k, t);
    t = it.unk_174;
    it.unk_174 = std::fma(v38 - t, k, t);
}

/// The five fog records' defaults (the stack records sp+0xa0 + k * 0x74). The stores interleave across the records
/// in the code; each record ends with the same bytes. Byte 7 is never written (the game copies stack garbage on;
/// here 0). 0x804960e4..0x80496248.
HR_PORT_SEPARATE void fog_records_default(FogRecord records[5]) {
    // Each pair of words is one 8-byte store, as the code moves them (stp / str d of a literal)
    for (int k = 0; k < 5; ++k) {
        FogRecord& r = records[k];
        r.unk_00 = 0x01010101u;
        r.unk_04 = 1;
        r.unk_05 = 0;
        r.unk_06 = 0;
        store_pair(&r.unk_08, 7.0f, 1.0f);                             // unk_08, unk_0c[0]
        store_pair(&r.unk_0c[1], 1.0f, 1.0f);
        store_pair(&r.unk_0c[3], 1.0f, 7.0f);                          // unk_0c[3], color_density
        store_pair(&r.color[0], 1.0f, 1.0f);
        store_pair(&r.color[2], 1.0f, 1.0f);
        store_pair(&r.unk_30, 0.4f, 7.0f);                             // unk_30, unk_34
        store_pair(&r.mul_color_density, 7.0f, 0.0f);                  // mul_color_density, mul_color[0]
        store_pair(&r.mul_color[1], 0.0f, 0.0f);
        store_pair(&r.mul_color[3], 1.0f, 0.5f);                       // mul_color[3], unk_4c[0]
        store_pair(&r.unk_4c[1], 100.0f, 0.0f);
        store_pair(&r.unk_58[0], 1.0f, 3.0f);
        store_pair(&r.unk_58[2], 4.0f, 1.0f);
        store_pair(&r.unk_58[4], 30.0f, 100.0f);
        r.unk_70 = 1.0f;
    }
}

/// The fog records from water fog entries: each entry's type picks the record (an out-of-range type takes record 0);
/// its three colours (with each exponent turned into a density 7 - 8a) and nine scalars are copied in. Runs over P's
/// entries (loop 3, 0x80496250..0x80496650) and the stage's children (loop 4, 0x804966c0..0x80497c58, inside the
/// second handle acquire); groups last to first, nodes in order. (+ cold 0x80496cec.., 0x80496d54.., 0x80496e64..,
/// 0x8049718c.., 0x804971d4.., 0x8049721c.., 0x80497264.., 0x80497378.., 0x804973c0.., 0x80497408.., 0x8049786c..)
HR_PORT_SEPARATE void fog_records_from_entries(FogRecord records[5], const ParamGroup* head) {
    param_groups_last_to_first(head, [&](const ParamGroup* g) {
        int32_t k = 0;
        do {
            const ParamNode* n = g->nodes[k];
            const uint32_t i = param_walk(n, WaterFogOwn::kType, kEnv)->water_fog_entry.type;   // ldr w20, [x20, #0x8c]
            FogRecord& r = i < 5 ? records[i] : records[0];            // cmp w20, #5; csel lo
            copy16(&r.mul_color, &param_walk(n, WaterFogOwn::kMulColor, kEnv)->water_fog_entry.mul_color);
            r.mul_color_density = std::fma(r.mul_color[3], -8.0f, 7.0f);   // fmadd s0, s0, s9(-8), s8(7)
            copy16(&r.color, &param_walk(n, WaterFogOwn::kColor, kEnv)->water_fog_entry.color);
            r.color_density = std::fma(r.color[3], -8.0f, 7.0f);
            r.unk_30 = param_walk(n, WaterFogOwn::kUnk6c, kEnv)->water_fog_entry.unk_6c;
            copy16(&r.unk_0c, &param_walk(n, WaterFogOwn::kUnk4c, kEnv)->water_fog_entry.unk_4c);
            r.unk_08 = std::fma(r.unk_0c[3], -8.0f, 7.0f);
            float s10 = param_walk(n, WaterFogOwn::kUnk80, kEnv)->water_fog_entry.unk_80;
            float s11 = param_walk(n, WaterFogOwn::kUnk88, kEnv)->water_fog_entry.unk_88;
            float s0 = param_walk(n, WaterFogOwn::kUnk84, kEnv)->water_fog_entry.unk_84;
            r.unk_58[0] = s10;
            r.unk_58[1] = s11;
            r.unk_58[2] = s0;
            s10 = param_walk(n, WaterFogOwn::kUnk5c, kEnv)->water_fog_entry.unk_5c;
            s11 = param_walk(n, WaterFogOwn::kUnk64, kEnv)->water_fog_entry.unk_64;
            s0 = param_walk(n, WaterFogOwn::kUnk60, kEnv)->water_fog_entry.unk_60;
            r.unk_58[3] = s10;
            r.unk_58[4] = s11;
            r.unk_58[5] = s0;
            ++k;
        } while (k < (int32_t)g->count);                               // 0x804964bc..0x804964c4
    });
}

/// Record 4 moves toward F's words by the blend weight: the colours by the weight clamped to [0, 1], the densities in
/// the 10^x domain (powf / log10f), the scalars by the raw weight (reloaded per group as the code does).
/// 0x80497c8c..0x80498094.
HR_PORT_SEPARATE void fog_record_blend(Scene& scene, FogRecord records[5]) {
    FogRecord& r = records[4];                                         // sp+0x270
    const ParamNode* f = water_fog_node(scene);                        // 0x80497c8c..0x80497ca0
    const WaterFogEntry& n91 = param_walk(f, WaterFogOwn::kMulColor, kEnv)->water_fog_entry;
    const float a70 = n91.mul_color[0], a74 = n91.mul_color[1], a78 = n91.mul_color[2], a7c = n91.mul_color[3];
    const float sp70 = a7c * 8.0f;
    const WaterFogEntry& n92 = param_walk(f, WaterFogOwn::kColor, kEnv)->water_fog_entry;
    const float b3c = n92.color[0], b40 = n92.color[1], b44 = n92.color[2], b48 = n92.color[3];
    const float sp68 = b48 * 8.0f;
    const float c6c = param_walk(f, WaterFogOwn::kUnk6c, kEnv)->water_fog_entry.unk_6c;
    const WaterFogEntry& n94 = param_walk(f, WaterFogOwn::kUnk4c, kEnv)->water_fog_entry;
    const float d4c = n94.unk_4c[0], d50 = n94.unk_4c[1], d54 = n94.unk_4c[2], d58 = n94.unk_4c[3];
    const float sp24 = d58 * 8.0f;
    const float e80 = param_walk(f, WaterFogOwn::kUnk80, kEnv)->water_fog_entry.unk_80;
    const float e88 = param_walk(f, WaterFogOwn::kUnk88, kEnv)->water_fog_entry.unk_88;
    const float e84 = param_walk(f, WaterFogOwn::kUnk84, kEnv)->water_fog_entry.unk_84;
    const float s15 = param_walk(f, WaterFogOwn::kUnk5c, kEnv)->water_fog_entry.unk_5c;
    const float s9 = param_walk(f, WaterFogOwn::kUnk64, kEnv)->water_fog_entry.unk_64;
    const float s10 = param_walk(f, WaterFogOwn::kUnk60, kEnv)->water_fog_entry.unk_60;

    auto clamp01 = [](float x) {                                       // fcmp x, 1; fcsel 1, x, gt; fcmp x, 0; fcsel 0, ., mi
        float s3 = x > 1.0f ? 1.0f : x;
        return x < 0.0f ? 0.0f : s3;
    };
    auto density = [](float old_neg_log, float w8, float k) {         // -log10(fma(10^(8w - 7) - 10^-old, k, 10^-old))
        float a = math_powf(10.0f, -old_neg_log);
        float b = math_powf(10.0f, w8 + -7.0f);                        // fadd s1, s0, s14(-7): not fused with the * 8
        return -math_log10f(std::fma(b - a, k, a));
    };

    // 0x80497e3c..0x80497edc: the mul colour
    float s12 = scene.blend_weight;
    float k = clamp01(s12);
    float o = r.mul_color[3];
    r.mul_color[3] = std::fma(k, a7c - o, o);                          // fmadd s1, s3, s1, s2
    o = r.mul_color[0];
    r.mul_color[0] = std::fma(a70 - o, k, o);
    o = r.mul_color[1];
    r.mul_color[1] = std::fma(a74 - o, k, o);
    o = r.mul_color[2];
    r.mul_color[2] = std::fma(a78 - o, k, o);
    r.mul_color_density = density(r.mul_color_density, sp70, s12);

    // 0x80497ed0..0x80497f7c: the colour
    s12 = scene.blend_weight;
    k = clamp01(s12);
    o = r.color[3];
    r.color[3] = std::fma(k, b48 - o, o);
    o = r.color[0];
    r.color[0] = std::fma(b3c - o, k, o);
    o = r.color[1];
    r.color[1] = std::fma(b40 - o, k, o);
    o = r.color[2];
    r.color[2] = std::fma(b44 - o, k, o);
    r.color_density = density(r.color_density, sp68, s12);

    // 0x80497f70..0x80498014: unk_30 (the raw weight) and the third colour
    s12 = scene.blend_weight;
    k = clamp01(s12);
    o = r.unk_30;
    r.unk_30 = std::fma(c6c - o, s12, o);                              // fmadd s0, s1, s12, s0: the raw weight
    o = r.unk_0c[3];
    r.unk_0c[3] = std::fma(d58 - o, k, o);
    o = r.unk_0c[0];
    r.unk_0c[0] = std::fma(d4c - o, k, o);
    o = r.unk_0c[1];
    r.unk_0c[1] = std::fma(d50 - o, k, o);
    o = r.unk_0c[2];
    r.unk_0c[2] = std::fma(d54 - o, k, o);
    r.unk_08 = density(r.unk_08, sp24, s12);

    // 0x80498018..0x80498094: the scalars (the raw weight, reloaded)
    const float s1 = scene.blend_weight;
    o = r.unk_58[0];
    r.unk_58[0] = std::fma(e80 - o, s1, o);
    o = r.unk_58[1];
    r.unk_58[1] = std::fma(e88 - o, s1, o);
    o = r.unk_58[2];
    r.unk_58[2] = std::fma(e84 - o, s1, o);
    o = r.unk_58[3];
    r.unk_58[3] = std::fma(s15 - o, s1, o);
    o = r.unk_58[4];
    r.unk_58[4] = std::fma(s9 - o, s1, o);
    o = r.unk_58[5];
    r.unk_58[5] = std::fma(s10 - o, s1, o);
}

/// The five records copied into the volume fog's fog sets (0x74 bytes each, memcpy). 0x80498098..0x804980ec.
HR_PORT_SEPARATE void fog_records_store(Scene& scene, const FogRecord records[5]) {
    static constexpr uint32_t kFogSet[5] = {0xe30, 0xea4, 0xf18, 0xf8c, 0x1000};   // offsetof(VolumeFog, fog_sets) + k * 0x74
    for (int k = 0; k < 5; ++k) libc_memcpy(reinterpret_cast<uint8_t*>(scene.volume_fog) + kFogSet[k], &records[k], 0x74);
}

// ==== 0x804980f0: the volume fog and caustics words ==================================================================

namespace {

/// math_vec4_scale 0x834a5280 (8 instructions): v[0..3] * s
void vec4_scale(const Raw<float> v[4], float s, float out[4]) {
    out[0] = v[0] * s;
    out[1] = v[1] * s;
    out[2] = v[2] * s;
    out[3] = v[3] * s;
}

}  // namespace

/// Item words after the fog sets: the c60 word, the stage flag, eight volume fog words, a 0 / 1 flag from the scene's
/// bytes (also stored to the scene), and the caustics words (P's colour times the scene's intensities, P's
/// directions times the caustics clock over P's cycles, which the scene can override). Most words' meaning unknown.
/// 0x804980f0..0x804982bc (+ cold 0x80498f64..0x80498f94, 0x80499018..0x8049902c).
HR_PORT_SEPARATE void volume_fog_and_caustics_write(Scene& scene, Item& it, float stage_flag) {
    const ParamNode* P = scene.env_param;
    it.unk_300 = scene.c60->unk_29c;                                   // 0x804980f0
    it.unk_3c = stage_flag;                                            // sp+0x44 (0x804980fc)
    const VolumeFog* fog = scene.volume_fog;
    it.volume_fog_words[0] = fog->unk_1258;                            // f_831fad80
    it.volume_fog_words[1] = fog->unk_125c;
    it.volume_fog_words[2] = fog->unk_11a8;
    it.volume_fog_words[3] = fog->unk_1170;
    it.volume_fog_words[4] = fog->unk_1168;                            // f_831fada0
    it.volume_fog_words[5] = fog->unk_116c;
    it.volume_fog_words[6] = fog->unk_1170;
    it.volume_fog_words[7] = 0.0f;

    float s11 = 0.0f;                                                  // d11 = 0 since 0x80497e48
    if (scene.unk_11a3 == kByteTrue) {                                 // b[x9+0x1fb] (0x80498138)
        scene.unk_14f0.set_bits(0u);                                       // 0x80498f64
    } else if (scene.unk_11a1 == kByteTrue) {
        scene.unk_14f0.set_bits(bits_of(1.0f));
        s11 = 1.0f;
    } else if (scene.flags_1178 & SceneFlag1178::kUnk14f0) {           // 0x80498f6c
        scene.unk_14f0.set_bits(bits_of(1.0f));                                       // 0x80499018
        s11 = 1.0f;
    } else {
        scene.unk_14f0.set_bits(0u);                                       // 0x80498f78
    }
    it.unk_250[0] = s11;                                               // 0x8049815c
    {
        float s0 = scene.unk_11a2 != 0 ? 0.0f : 1.0f;                  // fcsel s1, s0, ne
        s0 = scene.unk_11a0 != 0 ? s0 : 0.0f;
        it.unk_250[1] = s0;
    }
    it.unk_250[3].set_bits(0u);
    it.unk_250[2] = scene.unk_14f8;

    const EnvParam& dir = param_walk(P, EnvParamOwn::kCausticsDir, kEnv)->env;   // f_8049aed0
    float s8 = dir.caustics_dir[0], s9 = dir.caustics_dir[1], s10 = dir.caustics_dir[2];
    const EnvParam& cycle = param_walk(P, EnvParamOwn::kCausticsFrameCycle, kEnv)->env;   // f_8049a730
    if (scene.caustics_override == kByteTrue) {                        // 0x80498f80
        s8 = scene.caustics_dir_override[0];
        s9 = scene.caustics_dir_override[1];
        s11 = (float)scene.caustics_frame_cycle_override;              // ucvtf s11, s0 (the word as unsigned)
        s10 = scene.caustics_dir_override[2];
    } else {
        s11 = cycle.caustics_frame_cycle;
    }
    float v[4];
    vec4_scale(param_walk(P, EnvParamOwn::kCausticsColor, kEnv)->env.caustics_color, scene.caustics_intensity, v);
    it.caustics_color[0] = v[0];                                       // f_80499790; math_vec4_scale
    it.caustics_color[1] = v[1];
    it.caustics_color[2] = v[2];
    it.caustics_color[3] = v[3];
    {
        float a = scene.unk_dc4, b = scene.unk_dc8;
        it.caustics_color[3] = a < b ? a : b;                          // fcsel s0, s0, s1, mi
    }
    vec4_scale(param_walk(P, EnvParamOwn::kCausticsColor, kEnv)->env.caustics_color,
               scene.caustics_reflection_intensity, v);
    it.caustics_reflection_color[0] = v[0];
    it.caustics_reflection_color[1] = v[1];
    it.caustics_reflection_color[2] = v[2];
    it.caustics_reflection_color[3] = v[3];
    {
        float s0 = scene.caustics_clock / s11;                         // 0x80498228
        float r8 = s0 * s8, r9 = s0 * s9, r10 = s0 * s10;
        float uv = param_walk(P, EnvParamOwn::kCausticsUvScale, kEnv)->env.caustics_uv_scale;   // f_804997f0
        it.caustics_dir[0] = r8;
        it.caustics_dir[1] = r9;
        it.caustics_dir[2] = r10;
        it.caustics_dir[3] = uv;
    }
    {
        float t = scene.caustics_clock;
        float k = t / param_walk(P, EnvParamOwn::kCausticsReflectionFrameCycle, kEnv)
                          ->env.caustics_reflection_frame_cycle;      // f_8049af90
        const EnvParam& rd = param_walk(P, EnvParamOwn::kCausticsReflectionDir, kEnv)->env;   // f_8049af30
        float r9 = rd.caustics_reflection_dir[0] * k, r10 = rd.caustics_reflection_dir[1] * k;
        float r8 = rd.caustics_reflection_dir[2] * k;
        float uv = param_walk(P, EnvParamOwn::kCausticsReflectionUvScale, kEnv)->env.caustics_reflection_uv_scale;
        it.caustics_reflection_dir[0] = r9;                            // (uv: f_80499850)
        it.caustics_reflection_dir[1] = r10;
        it.caustics_reflection_dir[2] = r8;
        it.caustics_reflection_dir[3] = uv;
    }
}

// ==== 0x804982c0: the player and wind words ==========================================================================

/// The wind, the wind clock and the player words of the item (env 0x220..0x2ac): copies of the scene's wind and time
/// words, the time in days, the wind clock advanced by speed / 120 per frame step and wrapped at 10000 (stored back
/// to the scene), and the player position and the two words loaded early. 0x804982c0..0x80498350.
HR_PORT_SEPARATE void player_and_wind_write(Scene& scene, const Frame& frame, Item& it, const PlayerInputs& g) {
    const float k24 = f32_from_bits(0x3d2aaaabu);                      // g_83e6094c 1/24 (0x804982ac)
    const float k120 = f32_from_bits(0x3c088889u);                     // g_83e61430 1/120 (0x804982b4)
    it.unk_30 = scene.unk_ddc;                                         // 0x804982c0
    it.unk_34 = scene.unk_de0;
    it.wind_speed = scene.wind_speed;                                  // 0x804982d0
    it.wind_direction[0] = scene.wind_direction[0];
    it.wind_direction[1] = scene.wind_direction[1];
    it.wind_direction[2] = scene.wind_direction[2];
    it.ssr_intensity_scale = scene.ssr_intensity_scale;
    {
        float s0 = scene.time_hours;                                   // 0x804982f8
        float s1 = s0 * k24;
        it.time_hours = s0;
        it.time_days = s1;
    }
    {
        float s1 = scene.wind_speed;                                   // 0x80498304
        float s0 = scene.wind_clock;
        float s2 = frame.delta_time;
        s1 = s1 * k120;
        s0 = std::fma(s1, s2, s0);                                     // fmadd s0, s1, s2, s0
        float w = s0 + f32_from_bits(0xc61c4000u);                     // g_83e60144 (-10000)
        s2 = s0 > f32_from_bits(0x461c4000u) ? w : s0;                 // g_83e61388 (10000); fcsel gt
        scene.wind_clock = s2;
        it.wind_clock = s2;
        it.unk_bc = g.unk_2ac;                                         // stp s2, s0(sp+0x48), [x28, #0xb8]
    }
    std::memcpy(it.player_position[0].bytes, g.player->position[0].bytes, 8);    // 0x80498324..0x8049834c
    it.player_position[2] = g.player->position[2];
    it.player_height = g.height;                                       // stp s1, s0(sp+0x4c), [x28, #0x48]
}

// ==== 0x80498354: the shadow, camera and view tail ===================================================================

/// The rest of the item and the per-view engine state: the static and local depth shadow words, a few scene flags
/// as 0 / 1, P's shadow and bake parameters, the hemisphere colours and cloud fade, the camera position, the sky fog
/// copies; then the sun's per-view record and the sun / local shadow updates (the local light position from the
/// caster's transform, else the item's fallback), the camera copies into the scene, the ca8 records and the small
/// view blocks under their mutex. Most words' meaning unknown. 0x80498354..0x80498b14 (+ cold 0x80498b44..
/// 0x80498b6c, 0x80498f98..0x80499038).
HR_PORT_SEPARATE void shadow_and_view_tail(Scene& scene, Frame& frame, View& view, Item& it, uint32_t idx,
                                           const Globals& globals) {
    const ParamNode* P = scene.env_param;
    it.static_depth_shadow_clamp_min = scene.static_depth_shadow_clamp_min;   // 0x80498354
    it.static_depth_shadow_clamp_max = scene.static_depth_shadow_clamp_max;
    if (frame.cf8) {                                                   // 0x80498364
        float s8 = frame.cf8->unk_528;
        float s0 = s8 - param_walk(P, EnvParamOwn::kUnk180, kEnv)->env.unk_180;   // f_804998b0
        it.unk_1d8 = s0 < 0.0f ? 0.0f : s0;
        const float k = f32_from_bits(0x3c23d70au);                    // g_83e60aac 0.01
        it.unk_1dc = s8 < k ? k : s8;
    }
    it.unk_218 = (scene.render_flags & SceneRenderFlag::kItem218) == 0 ? 0.0f : 1.0f;
    it.unk_21c = (scene.render_flags & SceneRenderFlag::kItem21c) == 0 ? 0.0f : 1.0f;
    it.shadow_offset_viewz = scene.unk_e68 * param_walk(P, EnvParamOwn::kShadowOffsetViewzScale, kEnv)
                                                 ->env.shadow_offset_viewz_scale;   // fmul s1(e68), s0
    it.unk_23c = param_walk(P, EnvParamOwn::kUnk170, kEnv)->env.unk_170;
    it.unk_240[0] = param_walk(P, EnvParamOwn::kUnk128, kEnv)->env.unk_128;   // f_80499970
    it.unk_240[1] = param_walk(P, EnvParamOwn::kUnk124, kEnv)->env.unk_124;   // f_804999d0
    it.unk_240[2] = param_walk(P, EnvParamOwn::kUnk12c, kEnv)->env.unk_12c;   // f_80499a30
    it.unk_240[3] = param_walk(P, EnvParamOwn::kUnk120, kEnv)->env.unk_120;   // f_80499a90
    {
        const uint32_t d = clamp_index(frame.d60_count, idx);          // 0x80498484..0x804984b8
        const float* p = frame.d60_vectors[d];
        it.unk_220[0] = p[0];
        it.unk_220[1] = p[1];
        it.unk_220[2] = p[2];
    }
    {
        float end = param_walk(P, EnvParamOwn::kStaticShadowEndDist, kEnv)->env.static_shadow_end_dist;
        const EnvParam& nb = param_walk(P, EnvParamOwn::kBakeShadowStartDist, kEnv)->env;
        const float k7 = f32_from_bits(0x33d6bf95u);                   // g_83e61094 1e-7
        float s0, s1;
        if (scene.static_depth_shadow_on == kByteTrue &&
            masked_byte(scene.env_flags, SceneEnvFlag::kNoStaticShadow) == 0) {   // 0x804984e0..0x804984f4
            s0 = fmaxnm_a64(nb.bake_shadow_start_dist, 0.0f);
            s1 = fmaxnm_a64(end, k7);
        } else {                                                       // 0x80498b44
            s1 = k7;
            s0 = 0.0f;
        }
        it.static_shadow[1] = s1;
        it.static_shadow[2] = s0;
        float s2 = fmaxnm_a64(s0, 0.0f);
        it.static_shadow[3] = s1;
        it.static_shadow[0] = s2;
        scene.local_shadow->static_shadow_end = s1;
    }
    {
        LocalDepthShadow* l = scene.local_shadow;                      // 0x80498530..0x80498568
        float s0 = l->unk_b88 * f32_from_bits(0x38aaaaabu);            // g_83e60944
        float s3 = l->static_shadow_end;
        float s4 = l->unk_c24 + s3;
        float s2 = l->unk_ba8;
        float s1 = l->unk_ba4;
        it.local_shadow[3] = s2;
        it.local_shadow[4] = s3;
        it.local_shadow[5] = s4;
        it.local_shadow[0] = s0;
        it.local_shadow[1] = s0;
        it.local_shadow[2] = s1;
    }
    if (!(scene.lod_flags & SceneLodFlag::kLocalShadowKeep)) {         // tbz w8, #2 -> 0x80498b50
        if ((scene.lod_flags & SceneLodFlag::kLocalShadowA) || (scene.lod_flags & SceneLodFlag::kLocalShadowB)) {
            store_pair(&it.local_shadow[4], 0.0f, 0.001f);
        }
    }
    it.unk_80[0] = scene.unk_ebc[0];                                   // 0x80498574
    it.unk_80[1] = scene.unk_ebc[1];
    it.unk_80[2] = scene.unk_ebc[2];
    it.unk_80[3] = scene.unk_ebc[3];
    if (masked_byte(scene.env_flags, SceneEnvFlag::kClearItem80)) {    // 0x80498f98
        zero_pair(&it.unk_80[0]);
        zero_pair(&it.unk_80[2]);
    }
    std::memcpy(it.hemisphere_colors[2].bytes, scene.hemisphere_colors[2].bytes, 8);   // 0x804985a0..0x804985c0
    std::memcpy(it.hemisphere_colors[0].bytes, scene.hemisphere_colors[0].bytes, 8);
    std::memcpy(it.hemisphere_colors[6].bytes, scene.hemisphere_colors[6].bytes, 8);
    std::memcpy(it.hemisphere_colors[4].bytes, scene.hemisphere_colors[4].bytes, 8);
    it.cloud_shadow_fade_in_start = scene.cloud_shadow_fade_in_start;
    it.cloud_shadow_fade_in_range_inverse = 1.0f / scene.cloud_shadow_fade_in_range;
    it.unk_1c0 = scene.unk_1555 != 0 ? 1.0f : 0.0f;                    // b[x10+0x5ad]
    it.unk_260 = scene.unk_1534;
    it.unk_264 = globals.player->rendering_mode == 0 ? f32_from_bits(0x3e4ccccdu) : 0.5f;   // g_83e60998 0.2
    {
        uint64_t a, b;                                                 // ldp x9, x8, [x8]
        std::memcpy(&a, scene.unk_ed4[0].bytes, 8);
        std::memcpy(&b, scene.unk_ed4[2].bytes, 8);
        std::memcpy(it.unk_270[2].bytes, &b, 8);
        std::memcpy(it.unk_270[0].bytes, &a, 8);
    }
    it.unk_38 = scene.unk_ed0;
    {
        const Sky* s = scene.sky_source;
        float z = s->sun_direction[2];
        uint64_t xy;
        std::memcpy(&xy, s->sun_direction[0].bytes, 8);
        it.sky_sun_direction[3].set_bits(0u);
        std::memcpy(it.sky_sun_direction[0].bytes, &xy, 8);
        it.sky_sun_direction[2] = z;
    }
    {
        const Camera* cam = view.cameras;                              // [x25+0x18]
        float s0 = cam->matrix[0][3], s1 = cam->matrix[1][3], s2 = cam->matrix[2][3];
        it.camera_position[3].set_bits(bits_of(1.0f));
        it.camera_position[0] = s0;
        it.camera_position[1] = s1;
        it.camera_position[2] = s2;
    }
    {
        float s8 = scene.sun->unk_b0, s9 = scene.sun->unk_b4;          // 0x8049866c
        float n = param_walk(P, EnvParamOwn::kUnkF0, kEnv)->env.unk_f0;
        float s1 = s8 - s9;
        uint64_t q648;
        std::memcpy(&q648, it.unk_640[2].bytes, 8);
        float s0 = n + s1;
        s0 = fmaxnm_a64(s0, 1.0f);
        float s2 = s8 - s0;
        s0 = 1.0f / s0;
        it.unk_230 = s0;
        it.unk_234 = s2 * s0;
        uint32_t w = frame.f30f0->count;                               // 0x804986dc
        std::memcpy(it.unk_498.bytes, &q648, 8);
        zero_pair(&it.unk_430[6]);
        zero_pair(&it.unk_430[4]);
        zero_pair(&it.unk_430[2]);
        zero_pair(&it.unk_430[0]);
        it.unk_420 = (float)(uint32_t)(w - 1);                         // sub; ucvtf
        std::memcpy(it.sky_fog_copy[0].bytes, it.sky_fog_scale.bytes, 8);        // 0x600, 0x604
        std::memcpy(it.sky_fog_copy[2].bytes, it.unk_608.bytes, 8);
        std::memcpy(it.sky_fog_copy[4].bytes, it.unk_620.bytes, 8);
        std::memcpy(it.sky_fog_copy[6].bytes, it.unk_628.bytes, 8);
        std::memcpy(it.sky_fog_copy[8].bytes, it.unk_610.bytes, 8);
        std::memcpy(it.sky_fog_copy[10].bytes, it.unk_618.bytes, 8);
        std::memcpy(it.sky_fog_copy[12].bytes, it.unk_630.bytes, 8);
        std::memcpy(it.sky_fog_copy[14].bytes, it.unk_638.bytes, 8);
        std::memcpy(it.sky_fog_copy[16].bytes, it.unk_640[0].bytes, 8);
    }
    it.unk_510[0] = param_walk(P, EnvParamOwn::kUnk168, kEnv)->env.unk_168;   // f_804942a0
    it.unk_510[1] = param_walk(P, EnvParamOwn::kUnk164, kEnv)->env.unk_164;   // f_80499bb0
    it.unk_510[2] = param_walk(P, EnvParamOwn::kUnk16c, kEnv)->env.unk_16c;   // f_80494240
    it.unk_510[3] = param_walk(P, EnvParamOwn::kUnk160, kEnv)->env.unk_160;   // f_80499c10
    {
        const VolumeFog* v = scene.volume_fog;                         // [c50] + 0x1000
        if (v->clear_item_49c == kByteTrue) it.unk_49c.set_bits(0u);
        if (v->clear_item_478 == kByteTrue) it.sky_fog_copy[10].set_bits(0u);   // 0x80498b70
        if (frame.b28) frame.b28->unk_2b0 = v->unk_1276 ^ 1;          // 0x80498fa0
    }

    // 0x804987cc..0x80498874: the sun record
    {
        const LightState* l = scene.light_state;
        Sun* s = scene.sun;
        s->light_direction[2].copy_bits(l->unk_198[2]);
        std::memcpy(s->light_direction[0].bytes, l->unk_198[0].bytes, 8);        // stur x10, [x8, #0x8c]
        float v = scene.b78_records[clamp_index(scene.b78_count, idx)].unk_00;
        scene.sun_views[clamp_index(s->view_count, idx)].unk_00 = v;
        scene.sun_views[clamp_index(s->view_count, idx)].unk_08.set_bits(bits_of(1.0f));
        const uint8_t fl = frame.a58->unk_148;
        SunViewRecord& r = scene.sun_views[clamp_index(s->view_count, idx)];
        uint8_t b = r.flags;
        b = fl == kByteTrue ? (uint8_t)(b | SunViewFlag::kUnk1) : (uint8_t)(b & ~SunViewFlag::kUnk1);
        r.flags = b;                                                   // 0x80498fb0 / 0x80498870
    }
    const uint32_t ri = clamp_index(frame.shadow_record_count, idx);
    ShadowRecord& R = frame.shadow_records[ri];
    const Camera* cam = view.cameras;                                  // sp+0x58 = [view+0x18]
    sun_shadow_split_update(scene.sun, idx, cam->unk_60, reinterpret_cast<uint8_t*>(&R) + offsetof(ShadowRecord, cascade_area),
                            &scene.cascades[clamp_index(scene.cascade_count, idx)], frame.b28);   // 0x804988c0
    if (!masked_byte(scene.render_flags, SceneRenderFlag::kSkipD60Update))
        d60_record_update(reinterpret_cast<uint8_t*>(&frame.d60_records[clamp_index(frame.d60_count, idx)]) +
                          offsetof(D60Record, unk_398));
    {
        float s0 = scene.light_state->intensity;                       // 0x804988ec..0x80498908
        scene.c00->unk_310 = s0 > 1.0f ? 1.0f : s0;
    }

    // 0x8049892c..0x8049896c: the local light position from the caster's transform
    float pos[3];
    const float* lt = frame.shadow_record_links[ri].light_transform;
    if (lt) {
        float s0 = lt[2], s1 = lt[3], s3 = lt[4], s2 = lt[5];          // +8, +0xc, +0x10, +0x14
        float s4 = lt[6], s5 = lt[7], s7 = lt[8], s6 = lt[9];          // +0x18, +0x1c, +0x20, +0x24
        float s18 = lt[12], s17 = lt[13];                              // +0x30, +0x34
        s0 = s2 * s0;
        s1 = s1 * s2;
        s2 = s3 * s2;
        s0 = std::fma(s6, s4, s0);
        s4 = lt[10];                                                   // +0x28
        float s16 = lt[11];                                            // +0x2c
        s1 = std::fma(s5, s6, s1);
        s2 = std::fma(s7, s6, s2);
        s2 = std::fma(-s18, s17, -s2);                                 // fnmadd: -a - n * m (+0 for an exact 0)
        s0 = std::fma(-s17, s4, -s0);
        s1 = std::fma(-s16, s17, -s1);
        pos[0] = s0;
        pos[1] = s1;
        pos[2] = s2;
    } else {                                                           // 0x80498fb8
        const Item& it0 = scene.items[clamp_index(scene.item_count, idx)];
        if (it0.unk_08_object) {
            pos[0] = it0.unk_08_position[0];
            pos[1] = it0.unk_08_position[1];
            pos[2] = it0.unk_08_position[2];
        } else {                                                       // 0x80499030
            pos[0] = pos[1] = pos[2] = 0.0f;
        }
    }
    light_local_shadow_update(scene.local_shadow, &view, idx, cam->unk_60, reinterpret_cast<uint8_t*>(&R) + offsetof(ShadowRecord, cascade_area), pos,
                              frame.delta_time * 0.5f, scene.unk_ef4);   // 0x80498998
    libc_memcpy(scene.camera_copy_68, cam->unk_60 + 0x8, 0x40);
    libc_memcpy(scene.camera_copy_a8, cam->unk_60 + 0x48, 0x60);
    std::memcpy(scene.camera_copy_108, cam->unk_60 + 0xa8, 0x120);     // 18 q copies (0x804989c8..0x80498a5c)
    libc_memcpy(scene.camera_copy_228, &cam->unk_228, 0xa2);

    if (scene.ca8_object) {                                            // 0x80498a64
        if (frame.a70) {
            float v = frame.a70_records[clamp_index(frame.a70->record_count, idx)].unk_128;
            scene.ca8_records[clamp_index(scene.ca8->record_count, idx)].unk_380 = v;
            uint32_t w = frame.a70->flags;
            w = (w & ~(1u << A70Flag::kCa8Bit)) | ((uint32_t)(scene.ca8->flags & 1) << A70Flag::kCa8Bit);   // bfi
            frame.a70->flags = w;
        }
        ca8_update(scene.ca8_object, idx);
    }
    view_blocks_update(scene.view_blocks, &view, scene.phase4_object);   // a2 / a3 = [ba0]+0x1c830 / +0x1c8c0
    if (view.index == 0) phase4_object_view0_update(scene.phase4_object);
    mutex_lock(scene.view_blocks);
    {
        int64_t bytes = (int64_t)scene.view_block_count * 8;           // ldrsw; lsl #3
        if (scene.view_block_count != 0) {
            void* const* p = scene.view_block_list;
            do {
                ubo_view_small_block_write(*p++);
                bytes -= 8;
            } while (bytes != 0);
        }
    }
    mutex_unlock(scene.view_blocks);
}

}  // namespace hr::port::env
