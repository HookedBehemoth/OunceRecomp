// Verified against 0x809ccbc0..0x809cccd4 by line on 2026-11-27: 0 deviations fixed
//
// A fragment of the shadow module's init shadow_module_init 0x809ccbc0 (~534 instructions; not ported whole):
// 0x809ccbc0..0x809cccd4, from the entry to the cfg+0xa80 block. Called once per module from the scene build
// (job_list_build_b), not per frame.
//
// It stores two pointers, sets up the depth shadow set (depth_shadow_set_init, when "create_depth_shadow" (+0xa40) == 1)
// and registers it as the parameter "depth_shadow_parameter_0", marks every view in the module's view mask
// (A+0x360) and picks each sun shadow's bounding calc type from "depth_shadow_check_only": kPlanesOnly when set,
// else kType1. The rest (0x809cccd8..: the cfg+0xa80 block, the +0x1f38 arrays, +0xbc0, +0xa60 / +0xb40, +0xda0,
// +0xb60, f_809cd5a0) is in shadow/shadow_module_init_tail.h (UNVERIFIED), which also holds the whole function.
#pragma once

#include <cstdint>

#include "port/shadow/depth_shadow_types.h"

namespace hr::port::shadow {

/// [A+8], the module's parameter nodes (gfx_param_nodes_ctor 0x80723ef0: 0x20-byte nodes, the name's crc32 at +8, the
/// value at +0x18; names decoded from the constructor's inline crc32 chains, or its "create_%s" loop; defaults are
/// the constructor's)
struct ShadowModuleConfig {
    uint8_t create_depth_shadow = 0;      // +0xa40: "create_depth_shadow" (node 3 of the "create_%s" loop
                                          //   0x807260b0 over g_84c2b1f8, name "depth_shadow"; default its +0x12 = 0,
                                          //   0x80726164): == 1: the depth shadow set is used
    uint32_t ex_clip_plane_num = 0;       // +0x1a78: "depth_shadow_ex_clip_plane_num" (hash 0x80727320; default 0:
                                          //   0x807245dc, 0x80727280)
    uint8_t check_only = 0;               // +0x1bb8: "depth_shadow_check_only" (hash 0x80726eb0; default 0:
                                          //   0x8072445c, 0x80726e2c)
    DepthShadowConfig depth;              // the fields depth_shadow_set_init reads (the same object)
    // The fields shadow_module_init_tail reads (shadow_module_init_tail.h; the "create_%s" nodes are node k of the
    // loop 0x807260b0 over g_84c2b1f8 at +0x9e0 + 0x20k, names read from the table; the others by offset, names U):
    uint8_t create_masked_light = 0;      // +0xa60: "create_masked_light" (node 4) == 1, with +0xb40: the 14 entries
    uint8_t create_static_depth_shadow = 0;   // +0xa80: "create_static_depth_shadow" (node 5) == 1
    uint8_t create_light_pre_pass = 0;    // +0xb40: "create_light_pre_pass" (node 11)
    uint8_t create_shadow_pre_pass = 0;   // +0xb60: "create_shadow_pre_pass" (node 12) == 1: A+0x228
    uint8_t create_ssocclusion = 0;       // +0xbc0: "create_ssocclusion" (node 15), bit 0: A+0x218
    uint8_t create_shadow_mask = 0;       // +0xda0: "create_shadow_mask" (node 30) == 1: A+0x220
    uint32_t unk_fe8 = 0;                 // +0xfe8: the static depth shadow desc +0x08 (f_809cd420)
    uint32_t unk_fec = 0;                 // +0xfec: desc +0x0c (f_809cd430)
    uint32_t unk_18c8 = 0;                // +0x18c8: desc +0x10 through f_809cd440 (2 stays 2, 1 stays 1, else 0)
    uint32_t unk_18e8 = 0;                // +0x18e8: desc +0x00
    uint32_t unk_1908 = 0;                // +0x1908: desc +0x04
    float unk_19b8 = 0;                   // +0x19b8: into A+0xe24
    float unk_19d8 = 0;                   // +0x19d8: into A+0xe28
    int32_t projection_shadow_num = 0;    // +0x1f38: the projection shadows (A+0xed8 / +0xee0), when >= 1
};

struct MaskedLightEntry;

/// The shadow module's projection shadows (A+0xee0, 0x5d8 bytes each, f_80cfa390 constructs them): engine memory
/// the init writes at these offsets
namespace ProjectionShadowOffset {
constexpr uint64_t kSize = 0x5d8;
constexpr uint64_t kParamObject = 0x308;      // registered as "projection_shadow_%d"; the owner of the params below
constexpr uint64_t kName = 0x4a0;             // "proj_name" (a string parameter, default "")
constexpr uint64_t kDensity = 0x4e8;          // "density" (濃さ); its value at +0x500 = 1.0
constexpr uint64_t kDensityDrc = 0x508;       // "density_drc" (濃さ（DRC）); its value at +0x520 = 1.0
constexpr uint64_t kUseDensityDrc = 0x528;    // "use_density_drc" (濃さとTVとDRCでわける); its value at +0x540 = 0
constexpr uint64_t kParamValue = 0x18;        // a parameter's value from the parameter
}  // namespace ProjectionShadowOffset

/// The shadow module A (the fields this fragment writes; the depth shadow set at +0x240)
struct ShadowModuleSetup {
    const ShadowModuleConfig* config = nullptr;   // +0x08
    const void* unk_210 = nullptr;                // +0x210: the init's x2 (meaning U)
    const void* unk_238 = nullptr;                // +0x238: the init's x3 (meaning U)
    DepthShadowSet set;                           // +0x240 (shadow_count +0x278, shadows +0x280)
    uint32_t view_mask = 0;                       // +0x360: bit v for view v
    // written by shadow_module_init_tail (shadow_module_init_tail.h)
    void* ssao = nullptr;                         // +0x218: 0x7f0 bytes (f_80cfd9c0, f_809e8e10), "ssao_parameter"
    void* shadow_mask = nullptr;                  // +0x220: 0x600 bytes (f_83625760, f_83625940)
    void* shadow_pre_pass = nullptr;              // +0x228: 0x5f8 bytes (agl_shpp_params_ctor, f_809cd720)
    uint16_t flags_234 = 0;                       // +0x234: bit 0 set with the static depth shadow (ModuleFlag, shadow/types.h)
    float unk_e24 = 0;                            // +0xe24: cfg +0x19b8
    float unk_e28 = 0;                            // +0xe28: cfg +0x19d8
    int32_t projection_shadow_count = 0;          // +0xed8 (ldrsw)
    uint8_t* projection_shadows = nullptr;        // +0xee0: ProjectionShadowOffset::kSize each
    int32_t masked_light_count = 0;               // +0xee8 (ldrsw; shadow::ShadowModule::entry_count)
    MaskedLightEntry* masked_lights = nullptr;    // +0xef0 (shadow::ShadowModule::entries)
};

// ---- hooks ----------------------------------------------------------------------------------------------------

/// f_809cd4f0 (A+0x5f8, heap): the object at A+0x5f8's init (meaning U)
void shadow_module_5f8_init(ShadowModuleSetup& module, void* heap);
/// f_8022a4b0 (&fixed string, "depth_shadow_parameter_%d", 0), the NUL at its last byte, then f_80723d70 (A+0x18,
/// A+0x240, &string): registers the depth shadow set as a named parameter object
void shadow_module_register_param(ShadowModuleSetup& module, const char* name);
/// f_809cd460 (A+0xef8, count, heap): the extra clip planes (meaning of the object U)
void shadow_module_ex_clip_planes_init(ShadowModuleSetup& module, uint32_t count, void* heap);

// ---- the fragment ---------------------------------------------------------------------------------------------

/// shadow_module_init 0x809ccbc0..0x809cccd4 (A = x0, view count = w1, x2, x3, heap = [x4+8])
void shadow_module_init_views(ShadowModuleSetup& module, uint32_t view_count, const void* arg2, const void* arg3,
                              void* heap);

}  // namespace hr::port::shadow
