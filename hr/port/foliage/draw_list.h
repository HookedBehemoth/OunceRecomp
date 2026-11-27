// Verified against vegetation_draw_list_dispatch 0x82c222a0..0x82c22814 and vegetation_grid_draw_list_dispatch 0x82c22820..0x82c22ae0 by line on 2026-11-27: 0 deviations fixed
//
// Translation unit (I, by address): 0x82c222a0..0x82c22ae0, vegetation_draw_list_dispatch and
// vegetation_grid_draw_list_dispatch back to back, followed by the gather done-list push f_82c235c0. Likely original
// unit: the foliage culling's per-type draw-list builder (the non-unified path of cull_pass_calls_a 0x80290f20).
//
// Callers (C): cull_pass_calls_a runs vegetation_draw_list_dispatch, then vegetation_grid_draw_list_dispatch, only when
// C+0x138 bit 8 is clear (the default 0x17c has it set, so the default path is cull_grass_cut_dispatch, the unified
// program); cull_pass_vegetation 0x808832f0 runs the grid dispatch instead when bit 13 is set.
#pragma once

#include "port/foliage/types.h"

namespace hr::port::foliage {

/// vegetation_draw_list_dispatch 0x82c222a0 (ctx, cmd). The per-kind foliage_draw_list dispatches: for each unit set
/// (0 dynamic, 1 the placement files) and kind (0 LowTree, 1 Ornament) whose record is filled and non-empty, it picks
/// the variation (FOLIAGE_TYPE kind 0, VFC_TYPE, ENABLE_GRASS_CUT, UPDATE_PROJ_SHADOW_CULLING, IS_DYNAMIC,
/// IS_OUTPUT_GATHER_QUERY), binds the kind's parameters, placements, draw list and behaviour, and dispatches one group
/// per 128 units. A gather query taken from the context's queue is pushed to the done list before the loop.
void vegetation_draw_list_dispatch(const DispatchInputs& in, GuestAddr cmd, FoliageHooks& hooks);

/// vegetation_grid_draw_list_dispatch 0x82c22820 (ctx, cmd). The grid placements' foliage_draw_list dispatches: for
/// each loaded grid record (types 4..9) it picks the variation from FOLIAGE_TYPE (the table g_83f0ffc0 = {2, 2, 3, 4, 5,
/// 6}) and VFC_TYPE, flushes the record's header block for read, binds the header and draw list (and the occlusion
/// depth, label "GridDrawList"), and dispatches one group per 128 cells.
void vegetation_grid_draw_list_dispatch(const DispatchInputs& in, GuestAddr cmd, FoliageHooks& hooks);

/// g_83f0ffc0: the grid types' FOLIAGE_TYPE (type 4 + u)
inline constexpr uint32_t kGridFoliageType[6] = {2, 2, 3, 4, 5, 6};

}  // namespace hr::port::foliage
