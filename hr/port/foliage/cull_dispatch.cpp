// Verified against cull_grass_cut_dispatch 0x80582be0..0x80583164 and cull_dispatch_lists 0x80583e70..0x805848c8 by line on 2026-11-27: 0 deviations fixed
// cull_grass_cut_dispatch 0x80582be0..0x80583164 and cull_dispatch_lists 0x80583e70..0x805848c8. Inputs and hooks:
// cull_dispatch.h, types.h.
#include "port/foliage/cull_dispatch.h"

namespace hr::port::foliage {

// ---- cull_grass_cut_dispatch 0x80582be0 (foliage_draw_list_unified) ----

void cull_grass_cut_dispatch(const DispatchInputs& in, GuestAddr cmd, uint32_t include_grids, FoliageHooks& h) {
    const FoliageSystem& sys = *in.system;                       // [[g_84c9f2c8]]
    if (sys.flags_141 & 1u) return;                              // 0x80582c14
    if (sys.flags & SystemFlag::kDrawListsOff) return;           // 0x80582c1c
    const GuestAddr mgr = sys.manager;                           // x23 (0x80582c20)
    const CullCtx& c = *in.ctx;
    const FoliageScene& scn = *c.scene;
    if (!(scn.state & SceneState::kReady)) return;               // ldapr; tbz #1 (0x80582c58)

    // 0x80582c5c..0x80582c74, B43: the gather query, pushed to the done list at once
    const GatherQueryItem* item = h.gather_queue_pop(c.address + CtxOffset::kGatherQueue);
    if (item) h.gather_done_push(c.address + CtxOffset::kGatherDone, *item);

    // 0x80582c78..0x80582d40: entry 1 when the table has more than one, the variation
    const FoliageProgramTable& table = *sys.programs;
    const ShaderProgram* prog = table.programs[table.count > 1 ? 1 : 0];   // cset hi; ldr [x9, w10, uxtw #3]
    const uint32_t vfc_bits = c.flags & CullFlag::kDrawListVfcMask;           // w28
    const uint32_t proj = c.view->proj_shadow | ((sys.flags & SystemFlag::kProjShadowCulling) >> 3);   // w27
    const ProgramVariationSet& vs = *prog->set;
    uint32_t idx = vfc_bits == CullFlag::kDrawListVfcOn ? option_stride(vs, 0) : 0u;   // VFC_TYPE
    idx += scn.grass_cut_off == 0 ? option_stride(vs, 1) : 0u;                         // ENABLE_GRASS_CUT
    idx += (proj & 1u) ? option_stride(vs, 2) : 0u;                                    // UPDATE_PROJ_SHADOW_CULLING
    idx += item ? option_stride(vs, 3) : 0u;                                           // IS_OUTPUT_GATHER_QUERY
    prog = variation_select(vs, idx, IndexExtend::kUnsigned);                          // umaddl (0x80582d40)
    h.program_bind(prog, cmd);                                                         // 0x80582d4c

    // 0x80582d50..0x80582ed0, B41, B46, B47: the kinds' binds and the subgroup count (32 units each)
    uint32_t groups = 0;                                                               // w26
    auto kind_binds = [&](uint32_t kind) {
        if (kind == 0) {
            h.ubo_bind_named(cmd, prog, "UboShootBranchParam", 3, mgr + ManagerOffset::kShootBranchParam);
            h.header_bind_named(cmd, prog, "SsboVegeBehaviour_LowTree", mgr + ManagerOffset::kBehaviourLowTree, nullptr);
        } else {
            h.ubo_bind_named(cmd, prog, "UboShootLeafParam", 2, mgr + ManagerOffset::kShootLeafParam);
            h.header_bind_named(cmd, prog, "SsboVegeBehaviour_Ornament", mgr + ManagerOffset::kBehaviourOrnament, nullptr);
        }
    };
    for (uint32_t set = 0; set < 2; set++)                      // dynamic +0x5a0 / +0x5e8, files +0x630 / +0x678
        for (uint32_t kind = 0; kind < 2; kind++) {
            const UnitRecord& rec = scn.units[set][kind];
            if (!(rec.flags & 1u) || rec.count == 0) continue;
            kind_binds(kind);                                    // B46 0x80583090.. / B47 / B17 / B20
            groups += ((scn.units[set][kind].count - 1u) >> 5) + 1u;   // re-read after the binds
        }
    if (include_grids & 1u) {                                   // [sp+0x14]; tbz #0 (0x80582e3c)
        for (uint32_t u = 0; u < 6; u++) {
            const GridRecord& g = scn.grids[u];
            const bool loaded = u == 0 ? (g.loaded & 1u) != 0 : g.loaded == 1;   // +0x880 tbz #0; the rest cmp #1
            if (loaded) groups += ((g.cell_count - 1u) >> 5) + 1u;               // no zero check
        }
    }
    if (groups == 0) return;                                    // 0x80582ed4

    // 0x80582ed8..0x80583004, B48
    h.ubo_bind_named(cmd, prog, "UboCtx", 0, c.view->ubo_ctx);                                   // 0x80582ef8
    h.ubo_bind_named(cmd, prog, "UboBindless", 1, c.address + CtxOffset::kBindless);             // 0x80582f18
    h.list_bind_named(cmd, prog, "SsboGather", scn.address + SceneOffset::kGather);              // 0x80582f38
    h.list_bind_named(cmd, prog, "SsboGrassCut", scn.address + SceneOffset::kGrassCut);          // 0x80582f58
    if (vfc_bits == CullFlag::kDrawListVfcOn)                                                    // 0x80582f5c
        h.header_bind_named(cmd, prog, "AglOcclusionDepthData", occlusion_depth_block(in.depth), "BancDrawList");   // 0x80582f90
    if (proj & 1u) {                                                                             // 0x80582f94
        h.texture_bind(prog, cmd, 0, proj_shadow_texture0(in.depth));                            // 0x80582fac
        h.texture_bind(prog, cmd, 1, proj_shadow_texture1(in.depth));                            // 0x80582fd8
    }
    if (item) h.gather_query_bind(cmd, prog, gather_query_list(*item));   // B48 0x80583160 ([g_84ca3428] = g_84b44770, + 0x10)
    h.dispatch(cmd, ((groups - 1u) >> 2) + 1u, 1, 1);                                            // 0x80583004
}

// ---- cull_dispatch_lists 0x80583e70 (foliage_mesh_impostor) ----

namespace {

/// The stage parameters' DisableVfocImpostor through the weak-link walk (C: B24..B28, B78..B81, B91..B96): the first
/// node with its own value, or the last node reached
const FoliageParamNode* vfoc_param_node(const FoliageParamNode* node, FoliageHooks& h) {
    while (!(node->own_flags & 1u)) {                            // +0xaa tbnz #0 (0x805840c0 / 0x805848ac)
        if (node->has_parent == 0) break;                        // +0x10 (0x805840c8)
        const FoliageParamLink* link = node->link;               // +0x18 (0x80584768)
        if (!link) break;
        if (link->generation != node->link_generation) break;    // +0xc vs +0x20 (0x8058477c)
        if (link->object == 0) break;                            // (0x80584784)
        const FoliageParamNode* parent = h.param_cast(link->object);   // [[obj]](obj, g_84ca3288) 0x80584890
        if (!parent) break;
        node = parent;
    }
    return node;
}

/// A unit kind runs when its dynamic or its file record is filled and non-empty (C: B12..B15 / B69..B72 for Ornament,
/// B20..B23 / B74..B77 for LowTree)
bool kind_has_units(const FoliageScene& scn, uint32_t kind) {
    const UnitRecord& dyn = scn.units[0][kind];
    const UnitRecord& file = scn.units[1][kind];
    return ((dyn.flags & 1u) && dyn.count != 0) || ((file.flags & 1u) && file.count != 0);
}

}  // namespace

void cull_dispatch_lists(const DispatchInputs& in, GuestAddr cmd, const PipelineInputs& pipe,
                         const ImpostorTextureSource& tex, uint32_t depth_shadow, FoliageHooks& h) {
    // 0x80583ea8..0x80583f34: the prologue's reads
    const GuestAddr texture0 = (tex.flags & 1u) ? tex.owner + 0xe70 : tex.fallback;   // tbz #0 (0x80583ebc), B68
    const CullCtx& c = *in.ctx;
    const uint32_t special = c.special_mode;                     // [C+0x2aa0] ([x29-0x24])
    const uint32_t shadow = depth_shadow & 1u;                   // and x10, x19, #1 (sp+0x28)
    const GuestAddr texture1 = pipe.texture_f0;                  // [a2+0xf0] (sp+0x30)
    const FoliageSystem& sys = *in.system;
    const GuestAddr mgr = sys.manager;                           // [x29-0x10]
    const GuestAddr objects = c.mesh_objects;                    // [C+0x340] (sp+0x18)
    const GuestAddr placements = objects + MeshObjectOffset::kPlacements;   // sp+0x20

    for (uint32_t kind = 0; kind < 2; kind++) {                  // w28: next = (w28 < 1 ? w28 : 0) + 1 until 2 (B62)
        if (kind == 0 ? (sys.flags & SystemFlag::kLowTreeImpostorOff) : (sys.flags & SystemFlag::kOrnamentOff))
            continue;                                            // B6 tbnz #4 / B4 tbz #5
        const FoliageScene& scn = *c.scene;
        const DrawListRecord& list = scn.draw_lists[kind];       // scn + kind * 0x40 + 0x6d0
        const GpuBlock& block = list.ring.blocks[ring_slot(list.ring)];   // smaddl (0x80583f80)
        block_flush_for_read(block, cmd, h);                     // B7..B10, B65, B66
        if (!kind_has_units(scn, kind)) continue;

        const FoliageProgramTable& table = *sys.programs;
        const ShaderProgram* prog = table.programs[table.count > 4 ? 4 : 0];   // csel 0x20 hi (0x80584028 / 0x80584110)
        const ProgramVariationSet& vs = *prog->set;
        if (kind == 1) {
            // Ornament (B16..B19, B46..B53): FOLIAGE_TYPE 0, VFC_TYPE 0
            uint32_t idx = (depth_shadow & 1u) ? option_stride(vs, 2) : 0u;                  // IS_DEPTH_SHADOW
            idx += special != kSpecialModeOff ? option_stride(vs, 4) : 0u;                    // SPECIAL
            prog = variation_select(vs, idx, IndexExtend::kUnsigned);                         // umaddl (0x80584438)
            h.program_bind(prog, cmd);                                                        // 0x80584444
            h.texture_bind(prog, cmd, 0, texture0);                                           // 0x80584458
            h.texture_bind(prog, cmd, 1, texture1);                                           // 0x8058446c
            if (h.env_block_claim(pipe.env) == 0)                                             // ldset [env+0xc0] (0x80584480)
                h.env_block_write(pipe.address, 0);                                           // B86 0x805847d4
            h.ubo_bind_named(cmd, prog, "Env", 0, pipe.env);                                  // 0x805844a0
            h.ubo_bind_named(cmd, prog, "UboCtx", 1, c.view->ubo_ctx);                        // 0x805844c4
            h.ubo_bind_named(cmd, prog, "UboShootLeafParam", 2, mgr + ManagerOffset::kShootLeafParam);   // 0x805844e8
            h.header_bind_named(cmd, prog, "SsboNodeTree", mgr + ManagerOffset::kNodeTree, nullptr);    // 0x80584504
            h.list_bind_named(cmd, prog, "SsboUnitPlacement_DrawList", list.address);         // scn+0x710 (0x80584524)
            if (scn.units[1][1].flags & 1u)                                                   // +0x678 (0x80584530)
                h.header_bind_named(cmd, prog, "SsboUnitPlacement", ring_element(scn.units[1][1].headers, 0x90), nullptr);
            if (scn.units[0][1].flags & 1u)                                                   // +0x5e8 (0x8058456c)
                h.header_bind_named(cmd, prog, "SsboUnitPlacementDynamic", ring_element(scn.units[0][1].headers, 0x90), nullptr);
            h.list_bind_named(cmd, prog, "SsboImpostorTransState_ShootLeaf",
                              scn.address + (uint64_t)shadow * 0x78 + SceneOffset::kTransState);   // umaddl (0x805845d8)
            h.header_bind_named(cmd, prog, "SsboMeshPlacement_ShootLeaf",
                                placements + ((depth_shadow & 1u) ? 0x218u : 8u), nullptr);      // csel ne (0x805845f8)
        } else {
            // LowTree (B24..B45): VFC_TYPE when the stage does not disable it, the impostor bits are set, this is not
            // the depth-shadow pass, and occlusion is not off
            uint32_t vfoc;                                                                      // w8
            if (!c.has_stage || !c.stage_params) vfoc = 1;                                       // B67
            else vfoc = vfoc_param_node(c.stage_params, h)->disable_vfoc_impostor ^ 1u;         // eor #1 (0x805840d0)
            const uint32_t cflags = c.flags;                                                     // [C+0x138] (0x805840d4)
            if ((CullFlag::kImpostorVfcBits & ~cflags) != 0) vfoc = 0;                           // bics; B82
            else vfoc &= depth_shadow ^ 1u;                                                      // eor w19, #1 (whole word)
            const uint32_t occlusion = (uint32_t)((cflags & CullFlag::kOcclusionOffMask) == 0) & vfoc;   // w27
            uint32_t idx = option_stride(vs, 0);                                                 // FOLIAGE_TYPE 1
            idx += occlusion != 0 ? option_stride(vs, 1) : 0u;                                   // VFC_TYPE
            idx += (depth_shadow & 1u) ? option_stride(vs, 2) : 0u;                              // IS_DEPTH_SHADOW
            idx += special != kSpecialModeOff ? option_stride(vs, 4) : 0u;                       // SPECIAL
            prog = variation_select(vs, idx, IndexExtend::kUnsigned);                            // umaddl (0x8058419c)
            h.program_bind(prog, cmd);                                                           // 0x805841a8
            h.texture_bind(prog, cmd, 0, texture0);                                              // 0x805841bc
            h.texture_bind(prog, cmd, 1, texture1);                                              // 0x805841d0
            h.ubo_bind_named(cmd, prog, "UboCtx", 1, c.view->ubo_ctx);                           // 0x805841f4
            h.ubo_bind_named(cmd, prog, "UboShootLeafParam", 2, mgr + ManagerOffset::kShootLeafParam);     // 0x80584218
            h.ubo_bind_named(cmd, prog, "UboShootBranchParam", 3, mgr + ManagerOffset::kShootBranchParam); // 0x80584238
            h.header_bind_named(cmd, prog, "SsboNodeTree", mgr + ManagerOffset::kNodeTree, nullptr);      // 0x80584254
            if (!(depth_shadow & 1u)) {                                                          // tbnz w19, #0 (0x80584258)
                h.list_bind_named(cmd, prog, "SsboMeshPlacement_Stalk", objects + MeshObjectOffset::kStalk);   // 0x80584278
                h.header_bind_named(cmd, prog, "SsboVegeBehaviour", mgr + ManagerOffset::kBehaviourLowTree, nullptr);   // 0x80584298
            }
            h.list_bind_named(cmd, prog, "SsboUnitPlacement_DrawList", list.address);           // scn+0x6d0 (0x805842b8)
            if (scn.units[1][0].flags & 1u)                                                      // +0x630 (0x805842c4)
                h.header_bind_named(cmd, prog, "SsboUnitPlacement", ring_element(scn.units[1][0].headers, 0x90), nullptr);
            if (scn.units[0][0].flags & 1u)                                                      // +0x5a0 (0x80584300)
                h.header_bind_named(cmd, prog, "SsboUnitPlacementDynamic", ring_element(scn.units[0][0].headers, 0x90), nullptr);
            if (occlusion != 0)                                                                  // cbz w27 (0x80584334)
                h.header_bind_named(cmd, prog, "AglOcclusionDepthData", occlusion_depth_block(in.depth), "ImpostorMesh");
            const bool sh = (depth_shadow & 1u) != 0;                                            // tst w19, #1 (0x80584364)
            h.list_bind_named(cmd, prog, "SsboImpostorTransState_ShootLeaf",
                              scn.address + (sh ? 0xa0u : 0x28u) + SceneOffset::kTransState);   // 0x805843ac
            h.list_bind_named(cmd, prog, "SsboImpostorTransState_ShootBranch",
                              scn.address + (sh ? 0xc8u : 0x50u) + SceneOffset::kTransState);   // 0x805843d0
            const GuestAddr set = placements + (uint64_t)shadow * MeshObjectOffset::kPlacementSet;   // umaddl (0x8058439c)
            h.header_bind_named(cmd, prog, "SsboMeshPlacement_ShootLeaf", set + MeshObjectOffset::kShootLeaf, nullptr);      // 0x805843ec
            h.header_bind_named(cmd, prog, "SsboMeshPlacement_ShootBranch", set + MeshObjectOffset::kShootBranch, nullptr);  // 0x80584408
        }

        // B54..B61: the indirect arguments in the draw list's current copy (record 2, +0x20, for the depth shadow)
        const ObjectRing& ring = c.scene->draw_lists[kind].ring;                                // re-read (0x8058440c / 0x805845fc)
        const GpuBlock& args = ring.blocks[ring_slot(ring)];
        uint64_t address = block_copy_address(args, h);
        if (depth_shadow & 1u) address += 0x20;                                                 // tbz w19, #0 (B57)
        h.dispatch_indirect(cmd, address);                                                      // 0x805846a8
    }
}

}  // namespace hr::port::foliage
