// Verified against cull_grass_cut_dispatch 0x80582be0..0x80583164 and cull_dispatch_lists 0x80583e70..0x805848c8 by line on 2026-11-27: 0 deviations fixed
//
// Translation unit (I, by address): 0x80582be0..0x805846e8 and its out-of-line blocks to 0x805848c8:
// cull_grass_cut_dispatch 0x80582be0, the named ubo bind f_80583170 (a hook), cull_dispatch_lists 0x80583e70, then
// cull_header_bind_named 0x805848d0 and cull_list_bind_named 0x80585c40 (hooks). Likely original unit: the culling
// context's foliage pass (the methods cull_pass_calls_a 0x80290f20 / cull_pass_calls_c call).
//
// Callers (C): cull_pass_calls_a: when C+0x138 bit 8 (the default), cull_grass_cut_dispatch(C, cmd, _, (C+0x138 &
// 0x2000) == 0); then cull_dispatch_lists(C, cmd, pipeline, 0). cull_pass_calls_c (the cascades):
// cull_dispatch_lists(..., 1). Bit 7 wraps the pass in f_834bb770(cmd, 1 / 0).
#pragma once

#include "port/foliage/types.h"

namespace hr::port::foliage {

/// cull_grass_cut_dispatch 0x80582be0 (ctx, cmd, _, include_grids). Despite its label, the foliage_draw_list_unified
/// dispatch: one program for every unit set, kind and (with include_grids) grid record. Binds each filled kind's
/// parameters and behaviour, counts 32-unit subgroups (a grid record's count without a zero check), and when any,
/// binds the context, bindless block, gather, grass cut, occlusion depth and projection-shadow textures and
/// dispatches one group per 4 subgroups. The variation: VFC_TYPE, ENABLE_GRASS_CUT, UPDATE_PROJ_SHADOW_CULLING,
/// IS_OUTPUT_GATHER_QUERY.
void cull_grass_cut_dispatch(const DispatchInputs& in, GuestAddr cmd, uint32_t include_grids, FoliageHooks& hooks);

/// The impostor texture 0's source (C: 0x80583ea8..0x80583ec4, B68): X = [[[g_84c9e740]+0x1e8]+0xb68]; X+0x30 bit 0
/// ? [X+0x80] + 0xe70 : [[g_84ca2d50]+0x18]
struct ImpostorTextureSource {
    uint8_t flags = 0;                  // X+0x30
    GuestAddr owner = 0;                // [X+0x80]
    GuestAddr fallback = 0;             // [[g_84ca2d50]+0x18]
};

/// The pipeline argument (x2) of cull_dispatch_lists
struct PipelineInputs {
    GuestAddr address = 0;
    GuestAddr texture_f0 = 0;           // [a2+0xf0]: the impostor texture 1
    GuestAddr env = 0;                  // [a2+0x598]: the environment block (Env)
};

/// cull_dispatch_lists 0x80583e70 (ctx, cmd, pipeline, depth_shadow). The foliage_mesh_impostor dispatches, LowTree
/// then Ornament: flushes the kind's draw list for read, and when the kind has filled units picks the variation
/// (LowTree: FOLIAGE_TYPE 1, VFC_TYPE from the stage's DisableVfocImpostor and the context flags; IS_DEPTH_SHADOW;
/// SPECIAL), binds textures, parameters, placements, transition states and mesh placements, and dispatches indirect
/// from the draw list's current copy (+0x20 for the depth-shadow record).
void cull_dispatch_lists(const DispatchInputs& in, GuestAddr cmd, const PipelineInputs& pipeline,
                         const ImpostorTextureSource& textures, uint32_t depth_shadow, FoliageHooks& hooks);

}  // namespace hr::port::foliage
