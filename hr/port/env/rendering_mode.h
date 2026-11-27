// UNVERIFIED. scene_rendering_mode_apply 0x80ea2840 (237 instructions, whole) with its tail call
// scene_banc_shadow_setting_apply 0x80839fc0 (361 instructions, whole) and the leaves they call, ported with them:
// sun_shadow_quality_reset 0x80ea27b0, f_80ea2c20, f_80ea2c60, env_cube_cull_far_set 0x80ea2d60 with its tail call
// f_80ea2dc0, exposure_env_set 0x803e16a0, f_80ea2cb0, f_803c8690, f_80ea2700, f_80ea2c00, f_836c2cc0, f_80ecc030
// (the euler rotation; math_sincosf is math/sincosf.h) and f_8083ad30 (the record copy). Test:
// hr/port/tests/rendering_mode/.
//
// Callers: gfx_system_update 0x831dff00 (+0xf4) and job_scheduler (bl), when the scene's render flags have bit 1.
//
// What it decides (C, docs/graphics/shadows.md "The rendering mode", sky.md "the rendering-mode apply"): from the
// rendering mode m = b[G+0x2e5] (G = *g_84e5e258, env::Player) the sun shadow quality class (1 for m 1 / 6, 2 for
// m 4 / 5, else 0), the cascades' gate byte [[L+0x168]+0x4e0] (1 unless m is 1, 4 or 6), env 0x4cc's [scene+0xdc8]
// (0 for m 1), both skies' ground colour (0, 0, 0, m in {1, 6}), the cube cull far (45 for m 0, else 100), the
// exposure (EV 0), the dynamic cloud ratio 1, the depth shadow off / scale (0 / 1, unless [scene+0x1178] & 0xc), the
// cascade records' +0x7364 (0.01 for m 5, else 0.1); then the GameBancParam SceneShadowSetting copy (the tail call):
// screen-space shadow enable, the cloud shadow fade, the local depth shadow's bits and distances, the shadow boxes
// ([scene+0xb60]'s records, one per item of the setting's groups, last group first) and the caustics override.
//
// Inputs. Game state (hr takes it from captures): the scene's objects below (the mode byte, the param handle and its
// nodes, the record list [scene+0xb60], the counts); the rest is computed here. L = [[*g_84eb50a8 + 0x58]] (the main
// ModelScene, I) is re-read as the engine re-reads it. Outputs: the stores listed per function in the .cpp.
//
// Hooks (RenderingModeHooks): the mutex on scene+0xcf8 (os_lock_mutex / os_unlock_mutex), the shader parameter
// objects' vfuncs +0xe0 (find by name) / +0x128 (set a float), L's vfunc +0x228 (the view count), the parameter
// getters ($parent walks of the GameBancParam objects, BancGetter; f_80ea2e30 for the cube far), the stage parent
// f_80839480, the handle acquire / release f_809d7530 / f_8051e9d0, [scene+0xb60]'s reset f_8083aa40 and its record
// allocation f_808a5090.
#pragma once

#include <cstddef>
#include <cstdint>

namespace hr::port::env {

// ---- the objects the apply writes (guest layouts; pointers are host pointers at the engine offsets) ----

/// [scene+0x968]: +8 = 0xff, 0 for m 3 (U)
struct RmGate968 {
    uint8_t unk_0[8];
    uint32_t value;                       // +0x08
};

/// A shader parameter object ([scene+0x978] / +0x980; vfuncs +0xe0 / +0x128 are hooks)
struct RmParamSet {
    const void* vtable;
};

/// [L+0x168] (the shadow module's parameter nodes, I): +0x4e0 the cascades' gate byte
struct RmShadowParams {
    uint8_t unk_0[0x4e0];
    uint8_t cascades_on;                  // +0x4e0
};
/// [L+0x19c0]
struct RmL19c0 {
    uint8_t unk_0[0x5c4];
    float unk_5c4, unk_5c8;               // +0x5c4, +0x5c8 = [scene+0xdb4]
};
/// [L+0x1a70]
struct RmL1a70 {
    uint8_t unk_0[0x1d0];
    uint32_t unk_1d0;                     // +0x1d0: 0 for m 5, else 6
};
/// [L+0x2ed8] (f_836c2cc0: +8 bit 1)
struct RmL2ed8 {
    uint8_t unk_0[8];
    uint8_t flags;                        // +0x08
};
/// [L+0x30f0] (env_cube_cull_far_set): +0x14 the cube cull far
struct RmCubeCull {
    uint8_t unk_0[0x14];
    float far_distance;                   // +0x14
};
/// A view record of L ([L+0x138], 0x5548 bytes)
struct RmViewRecord {
    uint8_t unk_0[0x5f8];
    const uint8_t* groups;                // +0x5f8: its +0x100 the depth shadow words' object (+0x40 / +0x44)
};
/// L: the main ModelScene (I); its vtable +0x228 is the view count (hook)
struct RmModelScene {
    const void* vtable;
    uint8_t unk_8[0x128];
    uint32_t view_record_count;           // +0x130
    uint8_t unk_134[4];
    uint8_t* view_records;                // +0x138 (stride 0x5548)
    uint8_t unk_140[0x28];
    RmShadowParams* shadow_params;        // +0x168
    uint8_t unk_170[0x19c0 - 0x170];
    RmL19c0* obj_19c0;                    // +0x19c0
    uint8_t unk_19c8[0x1a70 - 0x19c8];
    RmL1a70* obj_1a70;                    // +0x1a70
    uint8_t unk_1a78[0x2ed8 - 0x1a78];
    RmL2ed8* obj_2ed8;                    // +0x2ed8
    uint8_t unk_2ee0[0x30f0 - 0x2ee0];
    RmCubeCull* cube_cull;                // +0x30f0
};
static_assert(offsetof(RmModelScene, view_record_count) == 0x130 && offsetof(RmModelScene, view_records) == 0x138);
static_assert(offsetof(RmModelScene, shadow_params) == 0x168 && offsetof(RmModelScene, obj_19c0) == 0x19c0);
static_assert(offsetof(RmModelScene, obj_1a70) == 0x1a70 && offsetof(RmModelScene, obj_2ed8) == 0x2ed8);
static_assert(offsetof(RmModelScene, cube_cull) == 0x30f0);

/// *g_84eb50a8: its +0x58 points at the variable holding L
struct RmRoot {
    uint8_t unk_0[0x58];
    RmModelScene* const* main_scene;      // +0x58
};

/// *g_84e41668 (the gsys object; the vfx callbacks read it too): +0xeea0 written
struct RmGsys {
    uint8_t unk_0[0xeea0];
    uint32_t unk_eea0;                    // +0xeea0: 1 for m 1 / 6, else 0
};

/// The sun shadow quality object [scene+0xb30] (sun_shadow_quality_reset's stores; the split update reads them)
struct RmShadowQuality {
    uint8_t unk_0[0x20];
    uint8_t quality_class;                // +0x20
    uint8_t unk_21[7];
    uint32_t words_28[4];                 // +0x28..+0x37
    uint32_t words_38[4];                 // +0x38..+0x47
    uint32_t words_48[4];                 // +0x48..+0x57
    uint32_t words_58[2];                 // +0x58, +0x5c
    uint32_t unk_60;                      // +0x60
    uint32_t unk_64, unk_68;              // +0x64, +0x68
    float unk_6c;                         // +0x6c = +0xc0 + 0.5
    uint32_t unk_70, unk_74;              // +0x70, +0x74
    uint8_t unk_78[0x12];
    uint8_t unk_8a;                       // +0x8a: the banc copy (f_8083a5d0)
    uint8_t unk_8b[0x25];
    uint32_t unk_b0, unk_b4, unk_b8;      // +0xb0, +0xb4, +0xb8
    uint8_t unk_bc[4];
    float unk_c0;                         // +0xc0
    uint8_t unk_c4[0x18];
    uint32_t unk_dc;                      // +0xdc
};
static_assert(offsetof(RmShadowQuality, quality_class) == 0x20 && offsetof(RmShadowQuality, unk_6c) == 0x6c);
static_assert(offsetof(RmShadowQuality, unk_8a) == 0x8a && offsetof(RmShadowQuality, unk_b0) == 0xb0);
static_assert(offsetof(RmShadowQuality, unk_c0) == 0xc0 && offsetof(RmShadowQuality, unk_dc) == 0xdc);

/// [scene+0xb28]: the cascade records' owner (CascadeRecord: +0x7364, stride 0x7408)
struct RmCascadeOwner {
    uint8_t unk_0[0x10];
    uint32_t count;                       // +0x10
    uint8_t unk_14[4];
    uint8_t* records;                     // +0x18
};

/// [scene+0xb10] (f_80ea2dc0): [[+0x28]+0x150] the node of the getter f_80ea2e30; +0x1c / +0x20 written
struct RmCubeFar {
    uint8_t unk_0[0x1c];
    float near_fade;                      // +0x1c: max(far - v, 0) (I: names)
    float far_fade;                       // +0x20: max(+0x1c + 0.01, far)
    uint8_t unk_24[4];
    const uint8_t* param_owner;           // +0x28
};

/// The record of [scene+0xb60]'s list (0x70 bytes; f_8083ad30 copies +0x08..+0x6f into an allocated one)
struct RmShadowBox {
    uint64_t vtable;                      // +0x00: 0x84baa1e8 (g_84ca9ce0's value + 0x10; not copied)
    int32_t unk_08;                       // +0x08: -1
    uint32_t unk_0c, unk_10;              // +0x0c, +0x10: 0
    uint32_t value_14[3];                 // +0x14: getter f_80839970
    float value_20;                       // +0x20: getter f_80839910
    float matrix[3][4];                   // +0x24: rows; the rotation f_80ecc030 of getter f_8083acd0, columns scaled by
                                          //        2 x getter f_80839850, translation getter f_808398b0
    uint32_t extent[3];                   // +0x54: getter f_80839850
    uint32_t unk_60;                      // +0x60: 0
    float unk_64;                         // +0x64: 1
    uint32_t unk_68;                      // +0x68: 0
    float unk_6c;                         // +0x6c: -1
};
static_assert(sizeof(RmShadowBox) == 0x70 && offsetof(RmShadowBox, matrix) == 0x24);

/// [scene+0xb60] (the shadow box list): +0x88 its record pool (hooks), +0xe8 a word from the stage node
struct RmShadowBoxList {
    uint8_t unk_0[0xe8];
    uint32_t unk_e8;                      // +0xe8: getter f_8083abe0
};

/// [scene+0xba8]: the local depth shadow (env::LocalDepthShadow's object; the fields written here)
struct RmLocalShadow {
    uint8_t unk_0[0xbac];
    float unk_bac, unk_bb0, unk_bb4, unk_bb8;   // +0xbac..+0xbb8
    uint8_t unk_bbc[0x42];
    uint8_t unk_bfe;                      // +0xbfe: 0
    uint8_t unk_bff;
    uint8_t unk_c00;                      // +0xc00: 1
    uint8_t unk_c01[3];
    uint32_t unk_c04;                     // +0xc04: 1 for m 1, 2 for m 6, else 0
    uint8_t unk_c08[4];
    uint32_t flags_c0c;                   // +0xc0c: bits 14, 19, 20, 21 from the banc
    uint8_t unk_c10[0x1c];
    uint32_t unk_c2c;                     // +0xc2c
};
static_assert(offsetof(RmLocalShadow, unk_bac) == 0xbac && offsetof(RmLocalShadow, unk_bfe) == 0xbfe);
static_assert(offsetof(RmLocalShadow, unk_c04) == 0xc04 && offsetof(RmLocalShadow, flags_c0c) == 0xc0c);
static_assert(offsetof(RmLocalShadow, unk_c2c) == 0xc2c);

/// [[scene+0xbf0]]: +0xb a byte (1 or 7)
struct RmBf0Inner {
    uint8_t unk_0[0xb];
    uint8_t unk_b;
};
/// [scene+0xbf0]
struct RmBf0 {
    RmBf0Inner* inner;                    // +0x00
    uint8_t unk_8[0x10];
    float unk_18, unk_1c;                 // +0x18, +0x1c
    uint8_t unk_20[0x18];
    uint8_t unk_38;                       // +0x38
    uint8_t unk_39[7];
    uint32_t flags_40;                    // +0x40: bits 2..3 (0xc / 4), bit 6
};
static_assert(offsetof(RmBf0, unk_18) == 0x18 && offsetof(RmBf0, unk_38) == 0x38 && offsetof(RmBf0, flags_40) == 0x40);

/// [scene+0xc00]: three counted word arrays cleared by f_80ea2700, the exposure words, +0x398
struct RmC00 {
    uint8_t unk_0[0x2fc];
    float ev_2fc;                         // +0x2fc
    uint8_t unk_300[0x18];
    int32_t count_318;                    // +0x318
    uint8_t unk_31c[4];
    uint32_t* array_320;                  // +0x320
    uint32_t unk_328, unk_32c;            // +0x328, +0x32c
    uint16_t unk_330;                     // +0x330
    uint8_t unk_332[6];
    int32_t count_338;                    // +0x338
    uint8_t unk_33c[4];
    uint32_t* array_340;                  // +0x340
    uint32_t unk_348, unk_34c;            // +0x348, +0x34c
    uint16_t unk_350;                     // +0x350
    uint8_t unk_352[6];
    int32_t count_358;                    // +0x358
    uint8_t unk_35c[4];
    uint32_t* array_360;                  // +0x360
    uint32_t unk_368, unk_36c;            // +0x368, +0x36c
    uint16_t unk_370;                     // +0x370
    uint8_t unk_372[6];
    float ev_378;                         // +0x378 (unless +0x3a0 bit 2)
    uint8_t unk_37c[0x1c];
    uint32_t unk_398;                     // +0x398: 1 for m 1 / 6, else 0
    uint8_t unk_39c[4];
    uint8_t flags_3a0;                    // +0x3a0
    uint8_t unk_3a1[3];
    uint32_t flags_3a4;                   // +0x3a4: |= 1 (ldset)
};
static_assert(offsetof(RmC00, ev_2fc) == 0x2fc && offsetof(RmC00, count_318) == 0x318);
static_assert(offsetof(RmC00, array_340) == 0x340 && offsetof(RmC00, unk_370) == 0x370);
static_assert(offsetof(RmC00, ev_378) == 0x378 && offsetof(RmC00, unk_398) == 0x398);
static_assert(offsetof(RmC00, flags_3a0) == 0x3a0 && offsetof(RmC00, flags_3a4) == 0x3a4);

/// A sky ([scene+0xc98] / +0xca0, env::Sky): the ground colour (ground_color, sky.md)
struct RmSkyGround {
    uint8_t unk_0[0xa48];
    uint64_t ground_rg;                   // +0xa48: 0
    uint32_t ground_b;                    // +0xa50: 0
    float ground_a;                       // +0xa54: 1 for m 1 / 6, else 0
};

/// An object with one byte the apply writes at a fixed offset
template <size_t kOffset>
struct RmByteAt {
    uint8_t unk_0[kOffset];
    uint8_t value;
};
/// [scene+0xc60]: +0x290 |= 1
struct RmC60 {
    uint8_t unk_0[0x290];
    uint32_t flags_290;
};

/// The environment items ([scene+0x990], 0x8d0 bytes): the exposure words +0x190..+0x19c (env 0x380..0x38c)
struct RmItem {
    uint8_t unk_0[0x190];
    float exposure[4];                    // +0x190: [scene+0xdb0], +0xdac, +0xdb0 / +0xdac, +0xda8
};

/// The scene environment (a0; env::Scene's object): the fields the apply reads and writes
struct RmScene {
    uint8_t unk_0[0x968];
    RmGate968* gate_968;                  // +0x968
    uint8_t unk_970[8];
    RmParamSet* params_978;               // +0x978
    RmParamSet* params_980;               // +0x980 (f_80ea2cb0 with w2 == 1; not used here)
    uint32_t item_count;                  // +0x988
    uint8_t unk_98c[4];
    uint8_t* items;                       // +0x990 (stride 0x8d0, RmItem)
    uint8_t unk_998[0xb00 - 0x998];
    RmByteAt<8>* b00;                     // +0xb00: +8 from the stage node (getter f_80839c00)
    uint8_t unk_b08[8];
    RmCubeFar* cube_far;                  // +0xb10
    uint8_t unk_b18[0x10];
    RmCascadeOwner* cascades;             // +0xb28
    RmShadowQuality* quality;             // +0xb30
    uint8_t unk_b38[0x28];
    RmShadowBoxList* shadow_boxes;        // +0xb60
    uint8_t unk_b68[0x20];
    RmByteAt<0x11>* b88;                  // +0xb88: f_80ea2c00 (bit 0 of +0x11)
    uint8_t unk_b90[0x18];
    RmLocalShadow* local_shadow;          // +0xba8
    uint8_t unk_bb0[0x40];
    RmBf0* bf0;                           // +0xbf0
    uint8_t unk_bf8[8];
    RmC00* c00;                           // +0xc00
    RmByteAt<0x318>* c08;                 // +0xc08: +0x318 bit 0 (screen-space shadow enable)
    uint8_t unk_c10[0x18];
    RmByteAt<0x1e8>* c28;                 // +0xc28 (may be null)
    uint8_t unk_c30[0x30];
    RmC60* c60;                           // +0xc60
    uint8_t unk_c68[0x30];
    RmSkyGround* sky_source;              // +0xc98
    RmSkyGround* sky;                     // +0xca0
    uint8_t unk_ca8[0x50];
    uint8_t mutex_cf8[0xb0];              // +0xcf8: the parameter mutex (os_lock_mutex)
    float ev;                             // +0xda8
    float exposure_dac;                   // +0xdac
    float exposure_db0;                   // +0xdb0
    float unk_db4;                        // +0xdb4: 1 when m is 0 (with +0x968: and +0x968 unset), else 0
    uint8_t unk_db8[0x10];
    float unk_dc8;                        // +0xdc8: 0 for m 1, else 1 (env 0x4cc's second word)
    float rain_exposure_rate;             // +0xdcc: 0
    uint8_t unk_dd0[4];
    float blend_weight;                   // +0xdd4: 0
    uint8_t unk_dd8[0x48];
    uint64_t render_flags;                // +0xe20 (SceneRenderFlag; bit 20 set for m 2 / 4 / 5)
    uint8_t unk_e28[4];
    uint32_t flags_e2c;                   // +0xe2c: |= 3
    uint32_t lod_flags;                   // +0xe30 (SceneLodFlag: bits 0 and 2 from the banc)
    uint8_t unk_e34[0x30];
    int8_t param_context;                 // +0xe64
    uint8_t unk_e65[0x1b];
    uint8_t caustics_override;            // +0xe80
    uint8_t unk_e81[3];
    uint32_t caustics_frame_cycle_override;   // +0xe84
    uint32_t caustics_dir_override[3];    // +0xe88
    uint8_t unk_e94[0x1178 - 0xe94];
    uint8_t flags_1178;                   // +0x1178: & 0xc: no depth shadow words
    uint8_t unk_1179[0x11bc - 0x1179];
    uint32_t unk_11bc[3];                 // +0x11bc: getter f_80839e40
    uint32_t unk_11c8[3];                 // +0x11c8: getter f_80839de0
    uint8_t unk_11d4;                     // +0x11d4: getter f_8083a690
    uint8_t static_depth_shadow_on;       // +0x11d5: getter f_80839f00
    uint8_t unk_11d6[0x1528 - 0x11d6];
    float cloud_shadow_fade_in_start;     // +0x1528
    float cloud_shadow_fade_in_range;     // +0x152c
    uint8_t unk_1530[0x25];
    uint8_t unk_1555;                     // +0x1555: m == 1
    uint8_t unk_1556[0x15f1 - 0x1556];
    uint8_t unk_15f1;                     // +0x15f1: 0, then getter f_8083aaf0
};
static_assert(offsetof(RmScene, gate_968) == 0x968 && offsetof(RmScene, item_count) == 0x988);
static_assert(offsetof(RmScene, items) == 0x990 && offsetof(RmScene, b00) == 0xb00);
static_assert(offsetof(RmScene, cube_far) == 0xb10 && offsetof(RmScene, cascades) == 0xb28);
static_assert(offsetof(RmScene, quality) == 0xb30 && offsetof(RmScene, shadow_boxes) == 0xb60);
static_assert(offsetof(RmScene, b88) == 0xb88 && offsetof(RmScene, local_shadow) == 0xba8);
static_assert(offsetof(RmScene, bf0) == 0xbf0 && offsetof(RmScene, c00) == 0xc00 && offsetof(RmScene, c08) == 0xc08);
static_assert(offsetof(RmScene, c28) == 0xc28 && offsetof(RmScene, c60) == 0xc60);
static_assert(offsetof(RmScene, sky_source) == 0xc98 && offsetof(RmScene, sky) == 0xca0);
static_assert(offsetof(RmScene, mutex_cf8) == 0xcf8 && offsetof(RmScene, ev) == 0xda8);
static_assert(offsetof(RmScene, unk_db4) == 0xdb4 && offsetof(RmScene, unk_dc8) == 0xdc8);
static_assert(offsetof(RmScene, blend_weight) == 0xdd4 && offsetof(RmScene, render_flags) == 0xe20);
static_assert(offsetof(RmScene, flags_e2c) == 0xe2c && offsetof(RmScene, lod_flags) == 0xe30);
static_assert(offsetof(RmScene, param_context) == 0xe64 && offsetof(RmScene, caustics_override) == 0xe80);
static_assert(offsetof(RmScene, caustics_dir_override) == 0xe88 && offsetof(RmScene, flags_1178) == 0x1178);
static_assert(offsetof(RmScene, unk_11bc) == 0x11bc && offsetof(RmScene, static_depth_shadow_on) == 0x11d5);
static_assert(offsetof(RmScene, cloud_shadow_fade_in_start) == 0x1528 && offsetof(RmScene, unk_1555) == 0x1555);
static_assert(offsetof(RmScene, unk_15f1) == 0x15f1);

/// A group of a GameBancParam node's list (the same shape as env::ParamGroup in the guest)
struct RmParamGroup {
    uint8_t unk_0[8];
    int32_t count;                        // +0x08 (signed compares)
    uint8_t unk_c[4];
    const uint8_t* const* items;          // +0x10
    const RmParamGroup* next;             // +0x18
};

/// The parameter getters the banc copy calls: each returns the field's address in the first node of the $parent
/// chain that sets it (else the object's own default). The value is the engine address.
enum class BancGetter : uint32_t {
    // on the SceneShadowSetting object S = [node+0x240]
    kSsEnable = 0x80839f60,               // scene_shadow_setting_ss_enable (u8 -> [scene+0xc08]+0x318)
    kQuality8a = 0x8083a5d0,              // u8 -> [scene+0xb30]+0x8a
    kCloudFadeInStart = 0x80839d20,       // f32 -> scene+0x1528
    kCloudFadeInRange = 0x80839cc0,       // f32 -> scene+0x152c
    kLodBit0 = 0x8083a630,                // u8 == 1 -> scene+0xe30 bit 0
    kLodBit2 = 0x80839d80,                // u8 == 1 -> bit 2
    k11d4 = 0x8083a690,                   // u8 -> scene+0x11d4
    k11bc = 0x80839e40,                   // 12 bytes -> scene+0x11bc
    k11c8 = 0x80839de0,                   // 12 bytes -> scene+0x11c8
    kStaticDepthShadowOn = 0x80839f00,    // u8 -> scene+0x11d5
    kLocalBit20 = 0x8083a800,             // bit 0 -> [scene+0xba8]+0xc0c bit 20
    kLocalBb8 = 0x8083a8c0,               // f32 -> +0xbb8
    kLocalBb4 = 0x8083a860,               // f32 -> +0xbb4
    kLocalBit21 = 0x8083a920,             // bit 21
    kLocalBb0 = 0x80839ea0,               // f32 -> +0xbb0
    kLocalBac = 0x8083a980,               // f32 -> +0xbac
    kLocalC2c = 0x8083a570,               // word -> +0xc2c
    kLocalBit19 = 0x8083a6f0,             // bit 19
    kLocalBit14 = 0x8083a9e0,             // bit 14
    // on the stage node N = [H+0x150]
    kBoxGroups = 0x80839c60,              // the group list head (N+0x268, own byte +0x3ac)
    kListE8 = 0x8083abe0,                 // word -> [scene+0xb60]+0xe8
    k15f1 = 0x8083aaf0,                   // u8 -> scene+0x15f1
    kB00 = 0x80839c00,                    // u8 -> [scene+0xb00]+8
    kCausticsOverride = 0x80839a30,       // u8 -> scene+0xe80
    kCausticsFrameCycle = 0x80839ba0,     // word -> scene+0xe84
    kCausticsDir = 0x808399d0,            // 12 bytes -> scene+0xe88
    // on a box item
    kBox14 = 0x80839970,                  // 12 bytes -> record +0x14
    kBox20 = 0x80839910,                  // f32 -> record +0x20
    kBoxTranslation = 0x808398b0,         // vec3
    kBoxRotation = 0x8083acd0,            // vec3 (f_80ecc030's angles)
    kBoxExtent = 0x80839850,              // vec3 (half extents: the matrix columns are scaled by 2x)
};

/// The engine calls the apply leaves to the integration
struct RenderingModeHooks {
    virtual ~RenderingModeHooks() = default;
    /// os_lock_mutex / os_unlock_mutex (scene+0xcf8)
    virtual void lock(void* mutex) = 0;
    virtual void unlock(void* mutex) = 0;
    /// blr [[o]+0xe0](o, w1 = sxtb [scene+0xe64], x2 = &name): the parameter's index, -1: none
    virtual int32_t param_find(RmParamSet* o, int32_t context, const char* name) = 0;
    /// blr [[o]+0x128](o, context, index, s0 = value)
    virtual void param_set(RmParamSet* o, int32_t context, int32_t index, float value) = 0;
    /// blr [[L]+0x228](L): the view count
    virtual int32_t view_count(RmModelScene* l) = 0;
    /// f_80ea2e30 ([[cube_far+0x28]+0x150]): the address of the float the cube far fade subtracts
    virtual const float* cube_far_param(const void* node) = 0;
    /// f_809d7530 (x0 stage_owner + 0x38, x8 &local): the stage parameter handle H (referenced), null: none
    virtual const uint8_t* handle_acquire(const uint8_t* owner_38) = 0;
    /// f_8051e9d0 (&local): releases H
    virtual void handle_release(const uint8_t* handle) = 0;
    /// f_8083aa40 ([scene+0xb60]): the box list's reset (f_8083aa50 on +0x88)
    virtual void box_list_reset(RmShadowBoxList* list) = 0;
    /// f_80839480 (node + 0x10): the stage node's parent, null: none
    virtual const uint8_t* stage_parent(const uint8_t* node) = 0;
    /// A BancGetter on object (the node, S or an item): the field's address
    virtual const void* banc_get(BancGetter getter, const uint8_t* object) = 0;
    /// f_808a5090 (list + 0x88): a record from the pool, null: none
    virtual RmShadowBox* box_alloc(RmShadowBoxList* list) = 0;
};

/// The guest globals the apply reads (each the object the GOT slot's variable points at)
struct RenderingModeGlobals {
    const uint8_t* graphics = nullptr;    // G = *g_84e5e258: b[G+0x2e5] the rendering mode
    const RmRoot* root = nullptr;         // R = *g_84eb50a8 (GOT g_84c9e880)
    RmGsys* gsys = nullptr;               // *g_84e41668 (GOT g_84c9e870)
    const uint8_t* stage_owner = nullptr; // *g_84eb19d0 (GOT g_84c9e8a0): f_809d7530's x0 is its +0x38
};

/// sun_shadow_quality_reset 0x80ea27b0 (q, class)
void sun_shadow_quality_reset(RmShadowQuality* q, uint8_t quality_class);

/// f_80ecc030 (out rows, angles): the rotation matrix of the three angles (math_sincosf of each)
void euler_rotation_rows(float out[3][4], const float angles[3]);

/// exposure_env_set 0x803e16a0 (scene, s0 EV, s1, s2)
void exposure_env_set(RmScene* s, float ev, float s1, float s2, const RenderingModeGlobals& g,
                      RenderingModeHooks& hooks);

/// scene_banc_shadow_setting_apply 0x80839fc0 (scene)
void scene_banc_shadow_setting_apply(RmScene* s, const RenderingModeGlobals& g, RenderingModeHooks& hooks);

/// scene_rendering_mode_apply 0x80ea2840 (scene)
void scene_rendering_mode_apply(RmScene* s, const RenderingModeGlobals& g, RenderingModeHooks& hooks);

}  // namespace hr::port::env
