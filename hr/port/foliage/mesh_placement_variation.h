// Verified against vegetation_mesh_placement 0x808833e0..0x80883c28 by line on 2026-11-27: 0 deviations fixed
//
// Translation unit (I): vegetation_mesh_placement 0x808833e0..0x80884a04 (1418 instructions), one function, called by
// cull_pass_vegetation 0x808832f0 once per item (after the grid draw-list dispatch when C+0x138 bit 13 is set). This
// port covers its gates and variation choices only (the turf block 0x80883500..0x808835c4 and the leaf groups
// 0x808838d4..0x80883c28 with their out-of-line blocks B142..B148, B165..B167); the binds and the indirect dispatches
// that follow each choice are mesh_placement.cpp's (vegetation_mesh_placement, which calls this).
#pragma once

#include <vector>

#include "port/foliage/types.h"

namespace hr::port::foliage {

/// The mesh placement passes' groups in the code's order
enum class MeshPlacementGroup : uint8_t {
    kTurf,          // foliage_mesh_turf on grid record 3 (scn+0xc10)
    kUndergrowth4,  // foliage_mesh_leaf FOLIAGE_TYPE 0, grid record 0 (scn+0x880)
    kUndergrowth8,  // foliage_mesh_leaf FOLIAGE_TYPE 1, grid record 1 (scn+0x9b0)
    kOrnament,      // foliage_mesh_leaf FOLIAGE_TYPE 2, STEP 1 pass only
    kLowTree,       // foliage_mesh_leaf FOLIAGE_TYPE 3
};

/// One chosen dispatch: the group, its STEP pass, the program variation and the occlusion bind
struct MeshPlacementChoice {
    MeshPlacementGroup group;
    uint32_t step;                      // 0 the first pass, 1 the second
    const ShaderProgram* program;       // the variation bound
    uint32_t variation_index;           // idx (0: the set's default)
    bool occlusion;                     // AglOcclusionDepthData bound (ENABLE_VFOC; turf, groups 0, 1 and LowTree in STEP 0 only)
    const char* occlusion_label;        // "TurfTemp", "GridLeafMesh", "BancLeafMesh(Ornament)", "BancLeafMesh(LowTree)"
};

/// vegetation_mesh_placement 0x808833e0 (ctx, cmd, pipeline): the gates and variations of its two STEP passes. Each
/// pass runs the turf (gate F+0x2b1 bit 0 clear, grid record 3 loaded; ENABLE_VFOC from (flags & 0x1844) == 0x44),
/// then the leaf groups 0..3 (Undergrowth4 / 8 when their grid record is loaded and F+0x2b0 bits 6 / 7 and 12 clear,
/// Ornament in the second pass only, LowTree when F+0x2b0 & 0x2010 is clear; Ornament and LowTree when a unit record
/// of the kind is filled and non-empty), each leaf variation STEP, FOLIAGE_TYPE, ENABLE_VFOC ((flags & 0x1814) ==
/// 0x14) and SPECIAL. Returns the choices in the engine's order.
std::vector<MeshPlacementChoice> vegetation_mesh_placement_choices(const DispatchInputs& in);

}  // namespace hr::port::foliage
