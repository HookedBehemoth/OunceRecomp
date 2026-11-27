// Verified against view_frustum_cluster_dispatch 0x80295f30..0x80296540 by line and by differential test
// (tests/view_frustum_cluster: the function under emulation with its callees, call logs compared) on 2026-11-27: 1
// deviation fixed (the location entry choice, count > k); the block roles from the program's slot names; ubo_object_bind 0x80296c30 and ubo_object_bind_uniform 0x8029f590 are render/ubo_object_bind.h's port.
//
// Translation unit: 0x80295f30..0x80296540 (388 instructions), one function, inside the pass helpers 0x80294..0x8029f
// (exposure_pass_sum_*, pass_fluid_fog, ubo_object_bind, ubo_object_bind_uniform). Callers (C, `re callers`):
// pass_env_cube_capture_face 0x80288e50 (+0x60), pass_snapshot 0x8065afe0 (+0x1c4), pass_compute_242 0x80664d00
// (+0x2bc). x0 = the view's cluster object (view + 0x3160), x1 = the pass context (command buffer at +0xd8).
//
// What it does, in order (C, the listing):
//  1. Nothing unless (w[a0] & 9) == 1, [a0+0x420] and [a0+0x428] are set (0x80295f30..0x80295f78).
//     The blocks by the slot names the program setup gives them (system program 249, its case 0x80b76978 of
//     heap_graphics_rest's jump table: 0x80b769a0..0x80b76a90): uniform 0 AglViewFrustumClusterUBO; storage 0
//     AglViewFrustumClusterDataSSBO, 1 AglEnvObjBoundingDataSSBO, 2 AglEnvObjIndexSSBO, 3 AglTempSSBO, 4
//     AglOcclusionDepthData. The locations: resolved lazily from the stage's reflection by name (f_80656420 storage,
//     f_80655ea0 uniform; compute: 0xfdffff00 | the reflection entry's +8 word; 0xffffffff when not found).
//  The programs: P0 = system program 249 ([[g_84caa4a8]+0x10] + 0x7c8; heap_graphics_rest 0x80b72340 matches the
//     name "view_frustum_cluster" in archive 0, 0x80b72548), the holder H = [P0+8] (f_80b66980): H+0x10 = P0 itself =
//     sharcb variation 0, H+0x20 the variations 1.. (H+0x18 of them) 0x170 apart: index 0 = variation 1, 1 = variation 2.
//  2. The clear program P0 = [[[[[g_84caa4a8]+0x10]+0x7c8]+8]+0x10] (0x80295f7c..0x80295f98): shader_program_bind;
//     the temp block a0+0x548 bound at P0's location word [[P0+0x60] + (w[P0+0x58] > 3 ? 0x30 : 0)] (cmp #3, csel hi:
//     unsigned) (0x80295fb0..0x80295fd4); DispatchCompute(1, 1, 1) (0x80295ff4).
//  3. A barrier 0x21 when [a0+0x578] != 0 (0x80295ff8..0x80296014).
//  4. The occlusion block O = [a0+0x5e8] + 0x90 · b[[a0+0x5e8]+0x13] + 0x2bb0 when [a0+0x5e8] != 0, else none
//     (0x80296018..0x80296030, umaddl: the byte unsigned); u = (w[a0] & 0x800000) == 0 && O (tst, ccmp, cset:
//     0x80296034..0x8029604c). The cluster program P = [[P0+8]+0x20] + 0x170 · (w[[P0+8]+0x18] <= u ? 0 : u) (cmp,
//     csel ls: unsigned) (0x80296044..0x80296060); shader_program_bind (0x80296068).
//  5. Binds, each at a location word of P (0x80296078..0x80296178): the header a0+0x430 at w[[P+0x50]]
//     (ubo_object_bind_uniform); [a0+0x420] at w[[P+0x60]]; [a0+0x428] at word 0x10 (w[P+0x58] > 1, else 0); a0+0x4b8 at
//     0x20 (> 2); a0+0x548 at 0x30 (> 3); when u, O at 0x40 (> 4). (Each "else" reads word 0.)
//  6. DispatchCompute(((w[a0+0x14] · w[a0+0x10]) · w[a0+0x18] + 0x5f) / 0x60, 1, 1): 32-bit wrapping mul / madd, the
//     division unsigned (umull by 0xaaaaaaab, lsr #0x26) (0x8029617c..0x802961b0).
//  7. [a0+0x420]'s (ClusterData's) vfunc +0x58 (x0 the object, x1 the context, x2 = &u64 0x100000000) (0x802961b4..0x802961d0).
// Not reproduced (engine detail behind the hooks): the program lock before each bind (w[P+0x14]: ldseta, f_80654d70 or
// the sleep loop f_80e5a5c0 / f_809667e0, then the swap to 0); it orders the program's lazy setup, no value.
#pragma once

#include <cstdint>

#include "port/render/job_record_types.h"
#include "port/render/occlusion_gated_draw_types.h"

namespace hr::port::render {

struct ClusterProgramSet;

/// An agl shader program object (0x170 bytes in its set's array): the fields the function reads
struct ClusterProgram {
    const ClusterProgramSet* set = nullptr;    // +0x08: the program's variation set
    const uint32_t* uniform_location = nullptr;// +0x50: its first word is the uniform block's location word
    uint32_t location_count = 0;               // +0x58
    const uint32_t* locations = nullptr;       // +0x60: location words, 16-byte entries (word k at [k * 4])
    static constexpr uint32_t kStride = 0x170;
    static constexpr uint32_t kEntryWords = 4;
};

/// The variation set [prog+8]
struct ClusterProgramSet {
    uint32_t count = 0;                        // +0x18
    const ClusterProgram* programs = nullptr;  // +0x20: count programs, ClusterProgram::kStride apart
};

/// The cluster object (view + 0x3160): what the function reads
struct ViewFrustumCluster {
    uint32_t flags = 0;                            // +0x000: bits 0 / 3 gate the function, 0x800000 drops occlusion
    uint32_t size_x = 0, size_y = 0, size_z = 0;   // +0x010, +0x014, +0x018
    // (the names: the program's slot names, set for system program 249 at 0x80b769a0..0x80b76a90; the slot a block
    // is bound at says which it is)
    const UniformObject* cluster_data = nullptr;   // +0x420: storage slot 0 "AglViewFrustumClusterDataSSBO" (the output)
    const UniformObject* bounding = nullptr;       // +0x428: slot 1 "AglEnvObjBoundingDataSSBO"
    UniformObject header;                          // +0x430: uniform slot 0 "AglViewFrustumClusterUBO"
    UniformObject index;                           // +0x4b8: slot 2 "AglEnvObjIndexSSBO"
    UniformObject temp;                            // +0x548: slot 3 "AglTempSSBO" (the list allocator)
    uint64_t barrier = 0;                          // +0x578: nonzero, a barrier between the two dispatches
    /// +0x5e8: the occlusion depth holder (null: none): its blocks at +0x2bb0, 0x90 apart, the current one by byte +0x13
    const UniformObject* occlusion_blocks = nullptr;
    uint8_t occlusion_current = 0;
    static constexpr uint32_t kFlagGateMask = 9, kFlagGate = 1;
    static constexpr uint32_t kFlagNoOcclusion = 0x800000;
};

namespace ClusterBarrier {
constexpr uint32_t kBits = 0x21;   // nvnCommandBufferBarrier's bits at 0x80296008
}

/// The function's engine calls other than the binds (those go through render/occlusion_gated_draw.h's
/// command_bind_uniform_buffer / command_bind_storage_buffer, as ubo_object_bind's port makes them)
struct ViewFrustumClusterHooks {
    virtual ~ViewFrustumClusterHooks() = default;
    virtual void bind_program(const ClusterProgram& prog) = 0;               // shader_program_bind 0x802a1760
    virtual void dispatch(uint32_t x, uint32_t y, uint32_t z) = 0;           // nvnCommandBufferDispatchCompute
    virtual void barrier(uint32_t bits) = 0;                                 // nvnCommandBufferBarrier
    /// [+0x420]'s vfunc +0x58 (object, context, &{u32 0, u32 1})
    virtual void cluster_data_after(const UniformObject* cluster_data, uint32_t lo, uint32_t hi) = 0;
};

/// view_frustum_cluster_dispatch 0x80295f30 (a0, ctx): clear is P0, the program of step 2
void view_frustum_cluster_dispatch(const ViewFrustumCluster& c, const ClusterProgram& clear, const JobHolder& job,
                                   ViewFrustumClusterHooks& h);

/// Step 4's choice: the index into [[P0+8]+0x20] (0 or 1)
uint32_t view_frustum_cluster_variation(const ViewFrustumCluster& c, const ClusterProgramSet& set);

}  // namespace hr::port::render
