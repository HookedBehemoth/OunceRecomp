// Verified against 0x80296c30 .. 0x80297a58 by line on 2026-11-27: 0 deviations fixed
//
// Translation unit: 0x80296c30..0x80297a58 (906 instructions), one function. Its neighbours are draw_precompiled_c
// 0x80296540..0x80296c30 (render/draw_precompiled_c.h) and volume_fog_882_bind 0x80297a60, inside the pass helpers
// 0x80294..0x8029f (exposure_pass_sum_*, pass_fluid_fog, view_frustum_cluster_dispatch, ubo_object_bind_uniform
// 0x8029f590). Likely original unit (I): the engine's uniform / storage block binder (agl::UniformBlock /
// ShaderStorageBlock's bind by a program location, the non-inline copy of what the drawers inline).
//
// ubo_object_bind(obj, job, location, element) binds the member `element` of the uniform object's current ring copy
// (base + aligned size · (members per copy · current copy + element)) at the shader stages and slots the program's
// location word names (C, the listing). Phases: 0x80296c30..0x80296cb8 the aligned member size from the vtable's
// alignment slot (+0x28) called twice (devirtualized: agl::UniformBlock's 0x100, ShaderStorageBlock's [obj+0x88]);
// 0x80296cbc..0x80296cd8 no bind at all for LocationWord::kNone; 0x80296cdc..0x80296d14 the address (the element sum
// sign-extended) and the slots; then one block per LocationMode, each stage through the vtable's bind slot (+0x50,
// re-read per stage; devirtualized as nvnCommandBufferBindUniformBuffer / BindStorageBuffer). Returns location !=
// LocationWord::kNone (C; every ported caller drops it).
//
// Callers (C, `re callers`): 829 bl + 3 tail b from ~490 functions: the 507 instance loops 0x8366d820.. (two each with
// kPathBit9, render/instance_drawers.h), draw_precompiled_c, pass_closest_surface, view_frustum_cluster_dispatch,
// cull_gpu_dispatch, exposure_pass_sum_a/_b, pass_fluid_fog, volume_fog_882_bind / volume_fog_chain_record,
// shape_list_build_material, pass_deferred_lighting, cull_geometry_draw_view, depth_grid_pass_bind, ...
//
// Inputs (all game logic, from captures): the uniform object (its vtable, size, member count, the copy nibble, the GPU
// base, the storage alignment; written by its owner each frame, docs/direct/uniform-rings.md), the location word (the
// bound program's binding table: file data via the program, I), the job's command buffer. The compared globals are
// image constants (below).
#pragma once

#include <cstdint>

#include "port/render/instance_drawers.h"
#include "port/render/occlusion_gated_draw.h"
#include "port/render/occlusion_gated_draw_types.h"

namespace hr::port::render {

/// The image's pointer slots the function compares the vtable slots with (adrp + ldr; the values are those of the
/// image, R_AARCH64_RELATIVE-relocated, C: work/re/oot/export/image.bin). Some compares use an adr / adrp + add
/// constant of the same function instead; the function names which at each site.
namespace UboBindGlobal {
constexpr uint64_t kUboAlignmentGetSlot = 0x84cb56e0;      // holds kUboAlignmentGet 0x8002a580
constexpr uint64_t kSsbAlignmentGetSlot = 0x84cb4fa8;      // holds kSsbAlignmentGet 0x80365940
constexpr uint64_t kUniformBlockBindSlot = 0x84cb56e8;     // holds kUniformBlockBind 0x8353e5d0
constexpr uint64_t kStorageBlockBindSlot = 0x84cb4fb8;     // holds kStorageBlockBind 0x834bc160
constexpr uint64_t kBindUniformBufferProc = 0x84d67c78;    // pfn_nvnCommandBufferBindUniformBuffer (adrp + add)
constexpr uint64_t kBindStorageBufferProc = 0x84d67ca0;    // pfn_nvnCommandBufferBindStorageBuffer (adrp + add)
constexpr uint64_t kBindUniformBufferProcRef = 0x84cadb38; // holds kBindUniformBufferProc (the mesh block's stage 6)
constexpr uint64_t kBindStorageBufferProcRef = 0x84cadb40; // holds kBindStorageBufferProc
}  // namespace UboBindGlobal

/// ubo_object_bind 0x80296c30 (obj, job, location, element), typed: the function's whole body. Returns location !=
/// LocationWord::kNone.
bool ubo_object_bind_member(const UniformObject& obj, const JobHolder& job, uint32_t location, int32_t element);

// The extern of render/instance_drawers.h, defined in ubo_object_bind.cpp:
//   void ubo_object_bind(uint64_t object, const JobHolder* job, uint32_t location, uint32_t element);
// the object handle resolved with uniform_object_from_handle (render/occlusion_gated_draw.h), element passed as the
// engine's w3 (int32), the result dropped.

}  // namespace hr::port::render
