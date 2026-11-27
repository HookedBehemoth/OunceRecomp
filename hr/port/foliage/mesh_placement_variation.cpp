// Verified against vegetation_mesh_placement 0x808833e0..0x80883c28 (+ B84..B148, B165..B167) by line on 2026-11-27: 2 deviations fixed
// vegetation_mesh_placement 0x808833e0: the gates 0x808833e0..0x80883434, the turf choice 0x80883500..0x808835c4
// (B167), the leaf groups 0x808838d4..0x80883c28 (B142..B148), the pass loop B165. Inputs: mesh_placement_variation.h.
#include "port/foliage/mesh_placement_variation.h"

namespace hr::port::foliage {

namespace {

/// A unit kind runs when its dynamic or its file record is filled and non-empty (B38..B40 / B62..B66 LowTree,
/// B48..B50 / B73..B77 Ornament)
bool kind_has_units(const FoliageScene& scn, uint32_t kind) {
    const UnitRecord& dyn = scn.units[0][kind];
    const UnitRecord& file = scn.units[1][kind];
    return ((dyn.flags & 1u) && dyn.count != 0) || ((file.flags & 1u) && file.count != 0);
}

}  // namespace

std::vector<MeshPlacementChoice> vegetation_mesh_placement_choices(const DispatchInputs& in) {
    std::vector<MeshPlacementChoice> out;
    const FoliageSystem& sys = *in.system;
    if (sys.flags_141 & 1u) return out;                          // 0x80883418
    if (sys.flags & SystemFlag::kDrawListsOff) return out;       // 0x80883420
    const CullCtx& c = *in.ctx;
    const FoliageScene& scn = *c.scene;
    if (!(scn.state & SceneState::kReady)) return out;           // ldapr; tbnz #1 (0x80883434)
    const uint32_t special = c.special_mode;                     // [C+0x2aa0] ([x29-0x2c], 0x808834ec)
    const uint32_t special_on = special != kSpecialModeOff;

    // B7..B165: two passes, STEP 0 (first) then STEP 1
    for (uint32_t step = 0; step < 2; step++) {
        const bool first = step == 0;                            // [x29-0x1c]

        // ---- turf (0x80883504..0x808835c4, B167) ----
        if (!(sys.flags & SystemFlag::kTurfOff) && scn.grids[3].loaded == 1) {   // b[F+0x2b1] bit 0; b[scn+0xc10] == 1
            const FoliageProgramTable& table = *sys.programs;
            const ShaderProgram* prog = table.programs[table.count > 2 ? 2 : 0];   // csel 0x10 hi
            const uint32_t vfoc_bits = c.flags & CullFlag::kTurfVfocMask;          // w19
            const ProgramVariationSet& vs = *prog->set;
            uint32_t idx = step * option_stride(vs, 0);                            // STEP (mul)
            idx += vfoc_bits == CullFlag::kTurfVfocOn ? option_stride(vs, 2) : 0u;  // ENABLE_VFOC
            idx += special_on ? option_stride(vs, 3) : 0u;                          // SPECIAL_MODE
            const ShaderProgram* v = variation_select(vs, idx, IndexExtend::kUnsigned);   // umaddl (0x808835bc)
            // the occlusion bind is in the STEP 0 branch only (tbz [x29-0xc] #0 -> B23, 0x8088363c)
            const bool occ = step == 0 && vfoc_bits == CullFlag::kTurfVfocOn;      // B23 cmp #0x44
            out.push_back({MeshPlacementGroup::kTurf, step, v, idx, occ, occ ? "TurfTemp" : nullptr});
        }

        // ---- leaf groups (B33..B142): w22 = 0..3, then 4 ends the pass ----
        for (uint32_t g = 0; g < 4; g++) {
            const uint16_t f = sys.flags;                        // F+0x2b0, re-read per group
            uint32_t ft;
            MeshPlacementGroup group;
            const char* label;
            IndexExtend extend = IndexExtend::kUnsigned;
            if (g <= 1) {                                        // B41..B45, B51..B53
                if (f & (g == 0 ? SystemFlag::kUndergrowth4LeafOff : SystemFlag::kUndergrowth8LeafOff)) continue;
                if (f & SystemFlag::kGridLeafOff) continue;
                if (scn.grids[g].loaded != 1) continue;          // b[scn + g * 0x130 + 0x880] == 1
                ft = g;
                group = g == 0 ? MeshPlacementGroup::kUndergrowth4 : MeshPlacementGroup::kUndergrowth8;
                label = "GridLeafMesh";
                extend = IndexExtend::kSigned;                   // smaddl (0x80883a60)
            } else if (g == 2) {                                 // B46..B50
                if (f & SystemFlag::kOrnamentOff) continue;
                if ((uint32_t)first | ((f >> 13) & 1u)) continue;   // orr first, bit 13 (0x80883964)
                if (!kind_has_units(scn, 1)) continue;
                ft = 2;
                group = MeshPlacementGroup::kOrnament;
                label = "BancLeafMesh(Ornament)";
            } else {                                             // B37..B40
                if (f & SystemFlag::kLowTreeLeafOffMask) continue;   // ldrh; tst #0x2010
                if (!kind_has_units(scn, 0)) continue;
                ft = 3;
                group = MeshPlacementGroup::kLowTree;
                label = "BancLeafMesh(LowTree)";
            }
            const FoliageProgramTable& table = *sys.programs;
            const ShaderProgram* prog = table.programs[table.count > 3 ? 3 : 0];   // csel 0x18 hi
            const uint32_t vfoc_bits = c.flags & CullFlag::kLeafVfocMask;          // w19 / w25 / w28
            const ProgramVariationSet& vs = *prog->set;
            // STEP: the pass for groups 0, 1, 3 (Ornament runs in STEP 1 only and adds s0 once: 0x80883bc4)
            uint32_t idx = step * option_stride(vs, 0) + ft * option_stride(vs, 1);   // mul / madd; B143 / B145 / B147
            idx += vfoc_bits == CullFlag::kLeafVfocOn ? option_stride(vs, 2) : 0u;      // ENABLE_VFOC
            idx += special_on ? option_stride(vs, 4) : 0u;                               // SPECIAL
            const ShaderProgram* v = variation_select(vs, idx, extend);
            // groups 0, 1 and LowTree bind it in the STEP 0 branch only (tbz [x29-0xc] #0 -> B93 0x80883d2c, -> B117
            // 0x80884120); Ornament (STEP 1 only) binds it unconditionally (0x80884678)
            const bool occ = vfoc_bits == CullFlag::kLeafVfocOn && (group == MeshPlacementGroup::kOrnament || step == 0);
            out.push_back({group, step, v, idx, occ, occ ? label : nullptr});
        }
    }
    return out;
}

}  // namespace hr::port::foliage
