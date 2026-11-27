// Verified against 0x80494700 .. 0x8049972c (every call's arguments) by line on 2026-11-27: 1 deviation fixed
//   hook_ubo_view_small_block_write: the comment now says the hook gets the block and the engine adds +0x170
// The callees of scene_env_procedural_update 0x80494700 the port does not port: hooks, defined by the integration.
// None of them writes the c6 words the comparator's rank 6 names (+0x234, +0x240..+0x248, +0x260, +0x2a8); the
// update writes those itself (hr/port/env_procedural_player_wind.cpp, env_procedural_inputs.cpp), but three of them
// write the scene / fluid fields it copies (marked "feeds").
#pragma once

#include <cstdint>

#include "port/env_types.h"

namespace hr::port {

/// HOOK math_powf 0x83c61d10 (PLT, libm powf): x^y. C: every call is (10, y) or (x, 4).
float hook_powf(float x, float y);
/// HOOK 0x83c61e30 (PLT, libm log10f)
float hook_log10f(float x);
/// HOOK 0x83c62370 (PLT, memcpy)
void hook_memcpy(void* dst, const void* src, uint64_t n);

/// HOOK volume_fog_update 0x80491580 (a0 = [scene+0xc50], frame, view)
void hook_volume_fog_update(EnvMem<0x1300>* fog, EnvFrame* frame, EnvView* view);
/// HOOK fluid_update 0x8048b8a0 (a0 = [scene+0xb68], frame, view). Feeds: writes [b68]+0x2860..+0x287f
/// (C: 0x8048cb08..), which 0x80494c50 copies to item+0x50..+0x6f (c6 +0x240..+0x25f)
void hook_fluid_update(EnvMem<0x2900>* fluid, EnvFrame* frame, EnvView* view);
/// HOOK water_surface_sim_update 0x8048d9a0 (a0 = [scene+0xc58], frame, view). Feeds item+0xa0..+0xaf.
void hook_water_surface_sim_update(const EnvMem<0x1d0>* water, EnvFrame* frame, EnvView* view);
/// HOOK sky_atmosphere_update 0x80499fc0 (sky, view index, camera record, s0 = cam f+0x228, s1 = cam f+0x22c)
void hook_sky_atmosphere_update(EnvSky* sky, uint32_t idx, const EnvCamera* cam, float s0, float s1);
/// HOOK scene_env_height_map_params 0x8048ea60 (s0 = G f+0x2a0, out item+0x1a0, out item+0x1b0, src N+0x168, w3)
void hook_scene_env_height_map_params(float y, uint8_t* out1a0, uint8_t* out1b0, const void* src, uint32_t w3);
/// HOOK scene_env_height_map_params_b 0x8048f4e0 (s0, out 16 bytes, out 16 bytes, src)
void hook_scene_env_height_map_params_b(float y, uint8_t* out_a, uint8_t* out_b, const void* src);
/// HOOK util_hash_murmur64a_cstr 0x80689bf0 (string, seed)
uint64_t hook_murmur64a_cstr(const char* s, uint64_t seed);
/// HOOK (virtual: [Q+0x18] vfunc +0x20, (obj, H)): bit 0 set → H's release is queued
bool hook_release_filter(const void* filter, const EnvHandle* h);
/// HOOK (virtual: [H+0x150] vfunc +0x60): the hash seed of H's object
uint64_t hook_handle_hash_seed(const EnvParamObject* obj);
/// HOOK (virtual: table 2 object vfunc +0x20): the object's ready count (>= 1: its value word is read)
int32_t hook_table2_ready(const EnvHashObj* obj);
/// HOOK (virtual: the caster's vfunc +0x30 / +0x20): the shadow caster's two floats (C: 0x80495294 / 0x804952a8)
float hook_caster_f30(const void* caster);
float hook_caster_f20(const void* caster);
/// HOOK (virtual: the object's vfunc 0 with g_84c9fea0): the shadow record object as a caster, or null
const void* hook_caster_cast(const void* object);

/// HOOK scene_env_procedural_lights 0x80493480 (scene, scene+0x9a8, item+0x20, idx)
void hook_scene_env_procedural_lights(EnvScene* scene, EnvItem* item, uint32_t idx);
/// HOOK f_8048fee0 (*g_84c9e870, idx, the light set or null, view)
void hook_f_8048fee0(const void* a0, uint32_t idx, uint8_t* light_set, EnvView* view);
/// HOOK f_831b0320 ([scene+0xef8], 0, frame, view)
void hook_f_831b0320(const void* a0, EnvFrame* frame, EnvView* view);
/// HOOK f_8007b3c0 (view, 0, 0, 0, 0, [g_84c9dee0], [g_84ca9d50])
void hook_f_8007b3c0(EnvView* view, const void* a5, const void* a6);
/// HOOK f_80492e10 ([scene+0xb60], frame, view): phase 3
void hook_f_80492e10(const void* a0, EnvFrame* frame, EnvView* view);
/// HOOK f_80493d90 ([scene+0xba0], view, item q+8, item q+0x10): phase 4
void hook_f_80493d90(const void* a0, EnvView* view, const void* a2, const void* a3);
/// HOOK f_80499dd0 ([scene+0xc10], idx): phase 4, tail call
void hook_f_80499dd0(EnvMem<0x40>* a0, uint32_t idx);
/// HOOK sun_shadow_split_update 0x80492370 ([b30], idx, cam+0x60, R+0x608, [b28] rec, [frame+0x1b28])
void hook_sun_shadow_split_update(EnvMem<0x100>* sun, uint32_t idx, const uint8_t* cam60, uint8_t* r608,
                                  EnvMem<0x7408>* b28rec, EnvMem<0x2c0>* f1b28);
/// HOOK f_80494020 (frame+0xd60 rec + 0x398)
void hook_f_80494020(uint8_t* p);
/// HOOK light_local_shadow_update 0x8049dd00 ([ba8], view, idx, cam+0x60, R+0x608, the light position, s0, s1)
void hook_light_local_shadow_update(EnvMem<0xc30>* a0, EnvView* view, uint32_t idx, const uint8_t* cam60,
                                    uint8_t* r608, const float pos[3], float s0, float s1);
/// HOOK f_80493950 ([scene+0xca8], idx)
void hook_f_80493950(void* ca8, uint32_t idx);
/// HOOK f_80499c70 ([c18], view, [ba0]+0x1c830, [ba0]+0x1c8c0)
void hook_f_80499c70(const void* c18, EnvView* view, const void* ba0);
/// HOOK f_80366e00 ([ba0], 0)
void hook_f_80366e00(const void* ba0);
/// HOOK mutex lock / unlock 0x83c62460 / 0x83c62470 ([c18]+0x28)
void hook_mutex_lock(const void* c18);
void hook_mutex_unlock(const void* c18);
/// HOOK ubo_view_small_block_write 0x80075d40 for each of [c18]'s blocks: the hook gets the block pointer [q20[i]];
/// the engine call's argument is that pointer + 0x170 (C: 0x80499004), which the hook adds
void hook_ubo_view_small_block_write(void* block);

}  // namespace hr::port
