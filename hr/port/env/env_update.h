// Verified against 0x80494700 .. 0x8049972c by line on 2026-11-27 (the literal files' ranges, together the whole
//   function: 0x80494700 .. 0x804947dc, 0x80494a38 .. 0x80494a50, 0x804950cc .. 0x804950d4, 0x804956c4 .. 0x80495734,
//   0x80498b14 .. 0x80498b44 (the dispatch); 0x804947dc .. 0x80494bbc, 0x80495a74 .. 0x80495ad8, 0x80495c2c ..
//   0x80495c80 (the sky; 2 deviations fixed: the INF rescale constant's bits, fmaxnm's NaN rule); 0x80494bbc ..
//   0x80494d40, 0x80495a0c .. 0x80495a18, 0x80495b24 .. 0x80495b48, 0x80497520 .. 0x80497550 (the scalar inputs);
//   0x80494d40 .. 0x80494fa0, 0x8049576c .. 0x80495814, 0x8049586c .. 0x804958bc, 0x80495afc .. 0x80495b10,
//   0x80495b48 .. 0x80495b54, 0x804972ac .. 0x804972e0, 0x804975e8 .. 0x80497624, 0x80495484 .. 0x804956c4, 0x80495814
//   .. 0x80495864, 0x804958bc .. 0x80495964, 0x80495b10 .. 0x80495b24, 0x80495ccc .. 0x80495cd4, 0x804974ec ..
//   0x80497520, 0x8049765c .. 0x8049768c (the light slot loops); 0x80494fa0 .. 0x8049541c, 0x80495734 .. 0x80495768,
//   0x80495964 .. 0x80495a74, 0x80495ad8 .. 0x80495af8, 0x80495b54 .. 0x80495c2c, 0x80495864 .. 0x8049586c, 0x80497550
//   .. 0x80497580, 0x80497814 .. 0x80497860, 0x80499474 .. 0x8049948c (phases 1 and 2; 1 deviation fixed: fminnm's
//   NaN rule); 0x8049541c .. 0x80495484, 0x80495c80 .. 0x80495f10, 0x80496654 .. 0x804966c0, 0x80496b7c ..
//   0x80496bd0, 0x80496e10 .. 0x80496e64, 0x80496ff4 .. 0x80497154, 0x80497580 .. 0x804975e8, 0x80497c5c ..
//   0x80497c8c, 0x80498e9c .. 0x80498f54 (the handle and the stage section; 1 deviation fixed: the release queue's
//   fullness test computed wrapping); 0x80495f10 .. 0x80496ff4, 0x804970ac .. 0x804970f0, 0x80497154 .. 0x80497520,
//   0x8049786c .. 0x8049789c, 0x80497c54 .. 0x804980f0, 0x80498b78 .. 0x80498f54, 0x8049903c .. 0x804990c4 (the fog
//   sets; 0 deviations fixed, 1 listed: byte 7 of each fog record is never written, the game copies stack garbage,
//   the port 0); 0x804980f0 .. 0x80498354, 0x80498354 .. 0x80498b78, 0x80498f54 .. 0x80499040, 0x804990c4 ..
//   0x80499128 (the tail; 1 deviation fixed: fmaxnm's NaN rule); every call's arguments (1 deviation fixed: the
//   small view block hook gets the block, the engine adds +0x170)) (on the literal form, hr/port/env_procedural_*.
//   {h,cpp}, env_param_handle.{h,cpp}, env_hooks.h; this file is its readability pass, object code identical:
//   work/handover/tools/port_neutral.py)
//
// Translation unit: 0x80494300..0x80499790, the environment update scene_env_procedural_update 0x80494700..0x8049972c
// (5131 instructions, 947 blocks with the cold ones) and the parameter getters around it (f_80494300,
// scene_env_param_handle_list 0x804946a0 just before it, scene_env_param_node_list 0x80499730 just after; their walk
// is env/param_walk.h). Likely original unit (I): the scene environment class (gsys ModelSceneEnv) of the model
// scene, whose per-view update fills the c6 gsys_environment block.
//
// The update fills the per-view environment item [scene+0x990] + view * 0x8d0 (c6 is item+0x1f0..) and the scene /
// frame state around it. a0 is the scene (x19); a1 = {+0 frame (x24), +8 view (x25), +0x10 phase}; the view index is
// b[view+8] (x22). By phase:
//   phase 0  0x804947a8..0x80498b14: the item (update_item: the hooks volume_fog_update, fluid_update,
//            water_surface_sim_update; then the sky copy and fog, the scalar inputs, the light slots, the stage
//            section, the water fog and the fog sets, the volume fog / caustics words, the player and wind words,
//            the shadow / camera / view tail)
//   phase 1  0x804950cc..0x80495418: the lights and the frame shadow record (phase1_lights_and_shadows)
//   phase 2  0x80494fa0..0x804950c8: frame and view record flags (phase2_frame_flags)
//   phase 3  0x80494764..0x804947a0: tail call f_80492e10([scene+0xb60], frame, view) (phase3_update)
//   phase 4  0x804956c4..0x80495730: f_80493d90([scene+0xba0], view, item +8, item +0x10); then, when [scene+0xc10]
//            is set, tail call f_80499dd0([c10], view index)
//   any other phase: nothing (0x8049474c..0x80494760, 0x804950d0, 0x804956c8)
// The type statics' guard-init blocks (__cxa_guard_acquire / release around `static = g_84c9dbd8 + 0x10` etc., e.g.
// 0x80497624, 0x804976c4, 0x80499404..) run once and do not change results; the port has none.
//
// Caller: scene_env_state 0x80494360 (bl at 0x8049438c, when w[a1+0x14] == 0; C).
//
// Where hr's hand code differs (hr/scene_inputs.cpp BlankScene::environment, called from BlankScene::block): it
// writes layout::kProceduralDefaults and, only when player_wind.have, the player position (env 0x230..0x23c), the
// fluid words (0x240..), the wind (0x260..0x26c) and 0x2a0..0x2ac. hrhost/mirror_draw.cpp builds a BlankScene without
// player_wind (only zoo sets it), so those words stay at the defaults (0). hr has no counterpart of the rest (the sky
// copy, the light slots, the fog sets, the shadow words).
#pragma once

#include <cstdint>

#include "port/env/types.h"

namespace hr::port::env {

// ==== the engine functions the update calls and the port does not have: defined by the integration ===============
// None of them writes the c6 words the comparator's rank 6 names (env 0x234, 0x240..0x248, 0x260, 0x2a8); the
// update writes those itself (player_and_wind_write, scalar_inputs_write), but three write the scene / fluid fields
// it copies (marked "feeds").

/// math_powf 0x83c61d10 (PLT, libm powf): x^y. C: every call is (10, y) or (x, 4).
float math_powf(float x, float y);
/// 0x83c61e30 (PLT, libm log10f)
float math_log10f(float x);
/// 0x83c62370 (PLT, memcpy)
void libc_memcpy(void* dst, const void* src, uint64_t n);

/// volume_fog_update 0x80491580 (a0 = [scene+0xc50], frame, view)
void volume_fog_update(VolumeFog* fog, Frame* frame, View* view);
/// fluid_update 0x8048b8a0 (a0 = [scene+0xb68], frame, view). Feeds: writes Fluid::grid_words (C: 0x8048cb08..),
/// which the scalar inputs copy to the item's fluid_grid (env 0x240..0x25f)
void fluid_update(Fluid* fluid, Frame* frame, View* view);
/// water_surface_sim_update 0x8048d9a0 (a0 = [scene+0xc58], frame, view). Feeds Item::water_surface.
void water_surface_sim_update(const WaterSurface* water, Frame* frame, View* view);
/// sky_atmosphere_update 0x80499fc0 (sky, view index, camera record, s0 = camera unk_228, s1 = camera unk_22c)
void sky_atmosphere_update(Sky* sky, uint32_t view_index, const Camera* camera, float s0, float s1);
/// scene_env_height_map_params 0x8048ea60 (s0 = G's height, out item +0x1a0, out item +0x1b0, the stage's
/// HeightMapParam, the fluid's height map layer or 0)
void scene_env_height_map_params(float y, Raw<float>* param0, Raw<float>* param1, const void* height_map_param,
                                 uint32_t layer);
/// scene_env_height_map_params_b 0x8048f4e0 (s0, out 16 bytes, out 16 bytes, the HeightMapParam)
void scene_env_height_map_params_b(float y, uint8_t* param0, uint8_t* param1, const void* height_map_param);
/// util_hash_murmur64a_cstr 0x80689bf0 (string, seed)
uint64_t util_hash_murmur64a_cstr(const char* s, uint64_t seed);
/// (virtual: [Q+0x18] vfunc +0x20, (filter, H)): bit 0 set: H's release is queued
bool release_queue_accepts(const void* filter, const ParamHandle* h);
/// (virtual: [H+0x150] vfunc +0x60): the hash seed of H's object
uint64_t handle_hash_seed(const ParamObject* object);
/// (virtual: a flag table object's vfunc +0x20): its ready count (>= 1: its value word is read)
int32_t flag_object_ready_count(const FlagObject* object);
/// (virtual: the caster's vfunc +0x30 / +0x20): the shadow caster's two floats (C: 0x80495294 / 0x804952a8;
/// meaning unknown: they replace phase 1's split divisor and its s8)
float caster_value_30(const void* caster);
float caster_value_20(const void* caster);
/// (virtual: the object's vfunc 0 with g_84c9fea0, ParamType::kShadowCaster): the shadow record's object as a
/// caster, or null
const void* cast_shadow_caster(const void* object);

/// scene_env_procedural_lights 0x80493480 (scene, scene+0x9a8, item+0x20, view index)
void scene_env_procedural_lights(Scene* scene, Item* item, uint32_t view_index);
/// f_8048fee0 (*g_84c9e870, view index, the light set or null, view): meaning unknown, takes the light set
void light_set_consume(const void* owner, uint32_t view_index, LightSet* light_set, View* view);
/// f_831b0320 ([scene+0xef8], 0, frame, view): meaning unknown
void ef8_object_update(const void* object, Frame* frame, View* view);
/// f_8007b3c0 (view, 0, 0, 0, 0, [g_84c9dee0], [g_84ca9d50]): meaning unknown, after phase 1 sets the view's setup
void view_setup_refresh(View* view, const void* a5, const void* a6);
/// f_80492e10 ([scene+0xb60], frame, view): phase 3 (meaning unknown)
void phase3_update(const void* object, Frame* frame, View* view);
/// f_80493d90 ([scene+0xba0], view, item +8, item +0x10): phase 4 (meaning unknown)
void phase4_update(const void* object, View* view, const void* a2, const void* a3);
/// f_80499dd0 ([scene+0xc10], view index): phase 4's tail call (meaning unknown)
void phase4_c10_update(C10Object* c10, uint32_t view_index);
/// sun_shadow_split_update 0x80492370 ([b30], view index, camera +0x60, shadow record +0x608, the cascade record,
/// [frame+0x1b28]). Ported: shadow/sun_shadow_split_update.h, hr::port::shadow::sun_shadow_split_update(Q = sun,
/// view index, C = camera_60, R+0x608 = cascade_area, the cascade record (its +0x7220), b28) on the engine layouts
/// (SunShadowQuality, SplitCamera, SplitDepthRange, SplitDepthSource, SplitB28); Sun / CascadeRecord / B28Object
/// here are host models, so the hook's implementation adapts them (or holds the guest bytes) and calls it.
void sun_shadow_split_update(Sun* sun, uint32_t view_index, const uint8_t* camera_60, uint8_t* cascade_area,
                             CascadeRecord* cascade, B28Object* b28);
/// f_80494020 (frame d60 record + 0x398): meaning unknown
void d60_record_update(uint8_t* p);
/// light_local_shadow_update 0x8049dd00 ([ba8], view, view index, camera +0x60, shadow record +0x608, the light
/// position, s0, s1)
void light_local_shadow_update(LocalDepthShadow* shadow, View* view, uint32_t view_index, const uint8_t* camera_60,
                               uint8_t* cascade_area, const float position[3], float s0, float s1);
/// f_80493950 ([scene+0xca8], view index): meaning unknown
void ca8_update(void* object, uint32_t view_index);
/// f_80499c70 ([c18], view, [ba0]+0x1c830, [ba0]+0x1c8c0; the hook gets [ba0]): meaning unknown
void view_blocks_update(const void* view_blocks, View* view, const void* phase4_object);
/// f_80366e00 ([ba0], 0), view 0 only: meaning unknown
void phase4_object_view0_update(const void* phase4_object);
/// mutex lock / unlock 0x83c62460 / 0x83c62470 ([c18]+0x28)
void mutex_lock(const void* view_blocks);
void mutex_unlock(const void* view_blocks);
/// ubo_view_small_block_write 0x80075d40 for each of [c18]'s blocks: the hook gets the block pointer; the engine
/// call's argument is that pointer + 0x170 (C: 0x80499004), which the hook adds
void ubo_view_small_block_write(void* block);

// ==== the update ======================================================================================================

/// a1 of the update
struct UpdateArgs {
    Frame* frame = nullptr;   // +0
    View* view = nullptr;     // +8
    int32_t phase = 0;        // +0x10
};

/// The player words the scalar inputs load early (kept on the stack: sp+0x78, +0x48, +0x4c)
struct PlayerInputs {
    const Player* player = nullptr;
    float unk_2ac = 0;
    float height = 0;
};

/// scene_env_procedural_update 0x80494700: the phase dispatch (the overview above)
void scene_env_procedural_update(Scene& scene, const UpdateArgs& args, const Globals& globals);

// The sub-steps, in address order (separate functions of the literal form, kept out of line).
uint32_t sky_copy(Scene& scene, View& view, uint32_t view_index);
void sky_fog_write(Scene& scene, View& view, Item& item, uint32_t view_index, uint32_t sky_flags);
PlayerInputs scalar_inputs_write(Scene& scene, Item& item, const Globals& globals);
void light_slots_write(Item& item, const ParamGroup* head);
void phase2_frame_flags(Scene& scene, Frame& frame, View& view, uint32_t view_index);
void phase1_lights_and_shadows(Scene& scene, Frame& frame, View& view, uint32_t view_index, const Globals& globals);
ParamHandle* param_handle_acquire(const Globals& globals);
float stage_section(Scene& scene, Item& item, const Globals& globals, const Player* player);
uint32_t flag_table_lookup(const FlagTable* table);
void param_handle_release(ParamHandle* h, const Globals& globals);
void water_fog_blend(Scene& scene, Item& item);
void fog_records_default(FogRecord records[5]);
void fog_records_from_entries(FogRecord records[5], const ParamGroup* head);
void fog_record_blend(Scene& scene, FogRecord records[5]);
void fog_records_store(Scene& scene, const FogRecord records[5]);
void volume_fog_and_caustics_write(Scene& scene, Item& item, float stage_flag);
void player_and_wind_write(Scene& scene, const Frame& frame, Item& item, const PlayerInputs& player);
void shadow_and_view_tail(Scene& scene, Frame& frame, View& view, Item& item, uint32_t view_index,
                          const Globals& globals);

}  // namespace hr::port::env
