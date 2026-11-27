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
// +0xb60, f_809cd5a0) is not ported.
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
};

/// The shadow module A (the fields this fragment writes; the depth shadow set at +0x240)
struct ShadowModuleSetup {
    const ShadowModuleConfig* config = nullptr;   // +0x08
    const void* unk_210 = nullptr;                // +0x210: the init's x2 (meaning U)
    const void* unk_238 = nullptr;                // +0x238: the init's x3 (meaning U)
    DepthShadowSet set;                           // +0x240 (shadow_count +0x278, shadows +0x280)
    uint32_t view_mask = 0;                       // +0x360: bit v for view v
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
