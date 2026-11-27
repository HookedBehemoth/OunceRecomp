// UNVERIFIED: vegetation_mesh_placement 0x808833e0..0x80884a04, checked by tests/mesh_placement
// vegetation_mesh_placement 0x808833e0: the binds and dispatches after each variation choice. Per group and pass
// (S0 the first, STEP 0; S1 the second), in the engine's order:
//   turf (B15..B32):   UboCtx(1, [[C+0x2a0]+0x488]), SsboUnitPlacement(scn+0xc40), SsboMeshTemp(a+0x610);
//                      S1: Env(0), UboShootLeafParam(2, mgr+0x470), SsboMeshPlacement1(a+0x188),
//                          SsboMeshPlacement4(a+0x1c0), texture 0, texture 1 (slot 1); flush + dispatch a+0x610;
//                      S0: [AglOcclusionDepthData "TurfTemp"], flush scn+0xd10, SsboUnitPlacement_DrawList(scn+0xd10),
//                          dispatch scn+0xd10
//   groups 0 / 1 (B85..B99, B113..B116): UboCtx, SsboUnitPlacement(grid g +0x38), textures 0 / 3 (texture 1) / 1 / 2
//                      (projection shadows), SsboMeshTemp(a+0x70+g*0x28);
//                      S1: Env, SsboNodeTree(mgr+0x18), UboShootLeafParam(2, mgr+0x130), SsboMeshPlacement_Leaf(a+0x38),
//                          SsboMeshPlacement_Stalk(a+0x148), FoliageSsboFlower(a+8), FoliageSsboGather(scn+0x1b0);
//                          flush + dispatch the SsboMeshTemp list;
//                      S0: SsboUnitPlacement_DrawList(grid g +0x108), [AglOcclusionDepthData "GridLeafMesh"], flush +
//                          dispatch grid g +0x108
//   LowTree (B101..B123, B138..B141): UboCtx, UboShootLeafParam, SsboNodeTree, [SsboUnitPlacement file kind 0],
//                      [SsboUnitPlacementDynamic], textures 0 / 3 / 1 / 2, SsboMeshTemp(a+0xe8);
//                      S1: Env, SsboMeshPlacement_Leaf, _Blade(a+0x110), _Stalk, SsboLieState(scn+0x760),
//                          FoliageSsboFlower, FoliageSsboGather(scn+0x88); flush + dispatch a+0xe8;
//                      S0: [AglOcclusionDepthData "BancLeafMesh(LowTree)"], UboShootBranchParam(3, mgr+0xa8),
//                          SsboVegeBehaviour(mgr+0x610), SsboMeshPlacement_Stalk, flush scn+0x6d0,
//                          SsboUnitPlacement_DrawList(scn+0x6d0), dispatch scn+0x6d0 at +0x10
//   Ornament, S1 only (B125..B141): Env, UboCtx, UboShootLeafParam, SsboNodeTree, [SsboUnitPlacement file kind 1],
//                      [SsboUnitPlacementDynamic], textures 0 / 3 / 1 / 2, SsboMeshPlacement_Leaf, _Blade, _Stalk,
//                      SsboLieState(scn+0x738), FoliageSsboFlower, FoliageSsboGather(scn+0x88),
//                      [AglOcclusionDepthData "BancLeafMesh(Ornament)"], SsboUnitPlacement_DrawList(scn+0x710),
//                      SsboVegeBehaviour(mgr+0x580), flush scn+0x710, dispatch scn+0x710 at +0x10
#include "port/foliage/mesh_placement.h"

namespace hr::port::foliage {

namespace {

constexpr const char* kUnitPlacement = "SsboUnitPlacement";
constexpr const char* kDrawList = "SsboUnitPlacement_DrawList";
constexpr const char* kMeshTemp = "SsboMeshTemp";
constexpr const char* kOcclusion = "AglOcclusionDepthData";

/// The ring's current block (cmp; csel lo; smaddl #0x90)
const GpuBlock& current_block(const ObjectRing& r) { return r.blocks[ring_slot(r)]; }

}  // namespace

void vegetation_mesh_placement(const DispatchInputs& in, GuestAddr cmd, const PipelineInputs& pipe,
                               const ImpostorTextureSource& tex, const MeshTempLists& temps, FoliageHooks& h) {
    // the gates (0x80883410..0x80883434) and every choice: mesh_placement_variation.cpp
    const std::vector<MeshPlacementChoice> choices = vegetation_mesh_placement_choices(in);
    if (choices.empty()) return;

    // B4..B6, B176: the prologue's reads
    const FoliageSystem& sys = *in.system;
    const CullCtx& c = *in.ctx;
    const GuestAddr objs = c.mesh_objects;                                           // [C+0x340] ([x29-0x18])
    const GuestAddr texture0 = tex.flags == 1 ? tex.owner + 0xe70 : tex.fallback;    // cmp w12, #1; b.ne B176
    const GuestAddr mgr = sys.manager;                                               // [F+0x120] ([x29-0x28])
    const GuestAddr occlusion = occlusion_depth_block(in.depth);                     // umaddl (0x808834c8) + 0x2d70
    const GuestAddr texture1 = pipe.texture_f0;                                      // [a2+0xf0] (sp+0x30)
    const GuestAddr proj0 = proj_shadow_texture0(in.depth);                          // [Z0+0x19c0] + 0x1c0
    const GuestAddr proj1 = proj_shadow_texture1(in.depth);                          // cmp [Z0+0x19b8], #1; csel hi

    auto env_bind = [&](const ShaderProgram* p) {                                    // B16..B18 and copies
        if (h.env_block_claim(pipe.env) == 0) h.env_block_write(pipe.address, 0);    // ldset; cbnz
        h.ubo_bind_named(cmd, p, "Env", 0, pipe.env);
    };
    auto leaf_textures = [&](const ShaderProgram* p) {                               // 0x80883c90..0x80883cfc and copies
        h.texture_bind(p, cmd, 0, texture0);
        h.texture_bind(p, cmd, 3, texture1);
        h.texture_bind(p, cmd, 1, proj0);
        h.texture_bind(p, cmd, 2, proj1);
    };
    auto unit_headers = [&](const ShaderProgram* p, const FoliageScene& scn, uint32_t kind) {   // B102..B104, B128..B130
        if (scn.units[1][kind].flags & 1u)                                           // the file record (+0x630 / +0x678)
            h.header_bind_named(cmd, p, kUnitPlacement, ring_element(scn.units[1][kind].headers, 0x90), nullptr);
        if (scn.units[0][kind].flags & 1u)                                           // the dynamic record (+0x5a0 / +0x5e8)
            h.header_bind_named(cmd, p, "SsboUnitPlacementDynamic", ring_element(scn.units[0][kind].headers, 0x90),
                                nullptr);
    };
    auto dispatch = [&](const ObjectRing& r, uint64_t offset) {                      // B30..B32, B114..B116, B138..B141
        h.dispatch_indirect(cmd, block_copy_address(current_block(r), h) + offset);
    };

    for (const MeshPlacementChoice& m : choices) {
        const ShaderProgram* p = m.program;
        const FoliageScene& scn = *c.scene;                                          // [C+0x338], re-read per group
        const GuestAddr sa = scn.address;
        h.program_bind(p, cmd);
        switch (m.group) {
        case MeshPlacementGroup::kTurf: {
            const GridRecord& g3 = scn.grids[3];
            const GuestAddr grid = sa + SceneOffset::kGrids + 3 * SceneOffset::kGridRecord;   // scn+0xc08
            h.ubo_bind_named(cmd, p, "UboCtx", 1, c.view->ubo_ctx);                  // 0x808835f4
            h.header_bind_named(cmd, p, kUnitPlacement, grid + SceneOffset::kGridHeader, nullptr);   // scn+0xc40
            h.list_bind_named(cmd, p, kMeshTemp, objs + MeshObjectOffset::kTurfTemp);   // a+0x610 (0x80883634)
            if (m.step != 0) {                                                       // tbz [x29-0xc] #0 (0x8088363c)
                env_bind(p);
                h.ubo_bind_named(cmd, p, "UboShootLeafParam", 2, mgr + ManagerOffset::kTurfParam);   // 0x808836a8
                h.list_bind_named(cmd, p, "SsboMeshPlacement1", objs + MeshObjectOffset::kMeshPlacement1);
                h.list_bind_named(cmd, p, "SsboMeshPlacement4", objs + MeshObjectOffset::kMeshPlacement4);
                h.texture_bind(p, cmd, 0, texture0);                                 // 0x808836f8
                h.texture_bind(p, cmd, 1, texture1);                                 // 0x8088370c
                block_flush_for_read(current_block(temps.turf), cmd, h);             // B18..B21
                dispatch(temps.turf, 0);                                             // B22, B30..B32
            } else {
                if (m.occlusion) h.header_bind_named(cmd, p, kOcclusion, occlusion, "TurfTemp");   // B23, B24
                block_flush_for_read(current_block(g3.draw_list), cmd, h);           // B25..B28 (scn+0xd20..)
                h.list_bind_named(cmd, p, kDrawList, grid + SceneOffset::kGridDrawList);   // scn+0xd10 (0x80883854)
                dispatch(g3.draw_list, 0);                                           // B30..B32
            }
            break;
        }
        case MeshPlacementGroup::kUndergrowth4:
        case MeshPlacementGroup::kUndergrowth8: {
            const uint32_t g = m.group == MeshPlacementGroup::kUndergrowth4 ? 0u : 1u;   // w25
            const GridRecord& rec = scn.grids[g];
            const GuestAddr grid = sa + SceneOffset::kGrids + (uint64_t)g * SceneOffset::kGridRecord;   // umull #0x130
            h.ubo_bind_named(cmd, p, "UboCtx", 1, c.view->ubo_ctx);                  // 0x80883c68
            h.header_bind_named(cmd, p, kUnitPlacement, grid + SceneOffset::kGridHeader, nullptr);   // +0x8b0
            leaf_textures(p);
            h.list_bind_named(cmd, p, kMeshTemp,
                              objs + MeshObjectOffset::kMeshTemp + (uint64_t)g * MeshObjectOffset::kMeshTempStride);
            if (m.step != 0) {                                                       // tbz [x29-0xc] #0 (0x80883d2c)
                env_bind(p);
                h.header_bind_named(cmd, p, "SsboNodeTree", mgr + ManagerOffset::kNodeTree, nullptr);   // 0x80883d94
                h.ubo_bind_named(cmd, p, "UboShootLeafParam", 2, mgr + ManagerOffset::kShootLeafParam);
                h.list_bind_named(cmd, p, "SsboMeshPlacement_Leaf", objs + MeshObjectOffset::kLeaf);
                h.list_bind_named(cmd, p, "SsboMeshPlacement_Stalk", objs + MeshObjectOffset::kStalk);
                h.list_bind_named(cmd, p, "FoliageSsboFlower", objs + MeshObjectOffset::kFlower);
                h.list_bind_named(cmd, p, "FoliageSsboGather", sa + SceneOffset::kGridGather);   // scn+0x1b0
                block_flush_for_read(current_block(temps.groups[g]), cmd, h);        // B88..B91
                dispatch(temps.groups[g], 0);                                        // B92, B113..B116
            } else {
                h.list_bind_named(cmd, p, kDrawList, grid + SceneOffset::kGridDrawList);   // +0x980 (0x80883ecc)
                if (m.occlusion) h.header_bind_named(cmd, p, kOcclusion, occlusion, "GridLeafMesh");   // B94
                block_flush_for_read(current_block(rec.draw_list), cmd, h);          // B95..B98 (+0x990..)
                dispatch(rec.draw_list, 0);                                          // B99, B114..B116
            }
            break;
        }
        case MeshPlacementGroup::kLowTree: {
            h.ubo_bind_named(cmd, p, "UboCtx", 1, c.view->ubo_ctx);                  // 0x80883fd0
            h.ubo_bind_named(cmd, p, "UboShootLeafParam", 2, mgr + ManagerOffset::kShootLeafParam);
            h.header_bind_named(cmd, p, "SsboNodeTree", mgr + ManagerOffset::kNodeTree, nullptr);
            unit_headers(p, scn, 0);
            leaf_textures(p);
            const ObjectRing& temp = temps.groups[3];
            h.list_bind_named(cmd, p, kMeshTemp,
                              objs + MeshObjectOffset::kMeshTemp + 3 * MeshObjectOffset::kMeshTempStride);   // a+0xe8
            if (m.step != 0) {                                                       // tbz [x29-0xc] #0 (0x80884120)
                env_bind(p);
                h.list_bind_named(cmd, p, "SsboMeshPlacement_Leaf", objs + MeshObjectOffset::kLeaf);
                h.list_bind_named(cmd, p, "SsboMeshPlacement_Blade", objs + MeshObjectOffset::kBlade);
                h.list_bind_named(cmd, p, "SsboMeshPlacement_Stalk", objs + MeshObjectOffset::kStalk);
                h.list_bind_named(cmd, p, "SsboLieState", sa + SceneOffset::kLieStateLowTree);   // scn+0x760
                h.list_bind_named(cmd, p, "FoliageSsboFlower", objs + MeshObjectOffset::kFlower);
                h.list_bind_named(cmd, p, "FoliageSsboGather", sa + SceneOffset::kGather);   // scn+0x88
                block_flush_for_read(current_block(temp), cmd, h);                   // B108..B111
                dispatch(temp, 0);                                                   // B112..B116
            } else {
                if (m.occlusion) h.header_bind_named(cmd, p, kOcclusion, occlusion, "BancLeafMesh(LowTree)");   // B118
                h.ubo_bind_named(cmd, p, "UboShootBranchParam", 3, mgr + ManagerOffset::kShootBranchParam);
                h.header_bind_named(cmd, p, "SsboVegeBehaviour", mgr + ManagerOffset::kBehaviourLowTree, nullptr);
                h.list_bind_named(cmd, p, "SsboMeshPlacement_Stalk", objs + MeshObjectOffset::kStalk);
                const DrawListRecord& list = scn.draw_lists[0];                      // scn+0x6d0
                block_flush_for_read(current_block(list.ring), cmd, h);              // B119..B122
                h.list_bind_named(cmd, p, kDrawList, sa + SceneOffset::kDrawLists);  // 0x80884410
                dispatch(list.ring, 0x10);                                           // B138..B140 (add #0x10)
            }
            break;
        }
        case MeshPlacementGroup::kOrnament: {                                        // the second pass only
            env_bind(p);                                                             // B125..B127
            h.ubo_bind_named(cmd, p, "UboCtx", 1, c.view->ubo_ctx);                  // 0x80884498
            h.ubo_bind_named(cmd, p, "UboShootLeafParam", 2, mgr + ManagerOffset::kShootLeafParam);
            h.header_bind_named(cmd, p, "SsboNodeTree", mgr + ManagerOffset::kNodeTree, nullptr);
            unit_headers(p, scn, 1);
            leaf_textures(p);
            h.list_bind_named(cmd, p, "SsboMeshPlacement_Leaf", objs + MeshObjectOffset::kLeaf);
            h.list_bind_named(cmd, p, "SsboMeshPlacement_Blade", objs + MeshObjectOffset::kBlade);
            h.list_bind_named(cmd, p, "SsboMeshPlacement_Stalk", objs + MeshObjectOffset::kStalk);
            h.list_bind_named(cmd, p, "SsboLieState", sa + SceneOffset::kLieStateOrnament);   // scn+0x738
            h.list_bind_named(cmd, p, "FoliageSsboFlower", objs + MeshObjectOffset::kFlower);
            h.list_bind_named(cmd, p, "FoliageSsboGather", sa + SceneOffset::kGather);
            if (m.occlusion) h.header_bind_named(cmd, p, kOcclusion, occlusion, "BancLeafMesh(Ornament)");   // B132
            h.list_bind_named(cmd, p, kDrawList, sa + SceneOffset::kDrawLists + 0x40);   // scn+0x710 (0x808846c4)
            h.header_bind_named(cmd, p, "SsboVegeBehaviour", mgr + ManagerOffset::kBehaviourOrnament, nullptr);
            const DrawListRecord& list = scn.draw_lists[1];
            block_flush_for_read(current_block(list.ring), cmd, h);                  // B133..B136
            dispatch(list.ring, 0x10);                                               // B137..B140
            break;
        }
        }
    }
}

}  // namespace hr::port::foliage
