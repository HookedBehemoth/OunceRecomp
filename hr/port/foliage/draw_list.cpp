// Verified against vegetation_draw_list_dispatch 0x82c222a0..0x82c22814 and vegetation_grid_draw_list_dispatch 0x82c22820..0x82c22ae0 by line on 2026-11-27: 0 deviations fixed
// vegetation_draw_list_dispatch 0x82c222a0..0x82c227c0 (+ out-of-line blocks to 0x82c22814) and
// vegetation_grid_draw_list_dispatch 0x82c22820..0x82c22ae0. Inputs and hooks: draw_list.h, types.h.
#include "port/foliage/draw_list.h"

namespace hr::port::foliage {

namespace {

/// The unit kinds' parameter blocks: kind 0 LowTree (ShootBranch, slot 2), kind 1 Ornament (ShootLeaf, slot 1)
struct KindBinds {
    const char* param_name;
    int32_t param_slot;
    uint64_t param_offset;
    uint64_t behaviour_offset;
};
constexpr KindBinds kKindBinds[2] = {
    {"UboShootBranchParam", 2, ManagerOffset::kShootBranchParam, ManagerOffset::kBehaviourLowTree},   // 0x82c22528..48
    {"UboShootLeafParam", 1, ManagerOffset::kShootLeafParam, ManagerOffset::kBehaviourOrnament},      // 0x82c22500..20
};

}  // namespace

// ---- vegetation_draw_list_dispatch 0x82c222a0 ----

void vegetation_draw_list_dispatch(const DispatchInputs& in, GuestAddr cmd, FoliageHooks& h) {
    const FoliageSystem& sys = *in.system;                       // [g_84e42540]
    if (sys.flags_141 & 1u) return;                              // 0x82c222d4
    if (sys.flags & SystemFlag::kDrawListsOff) return;           // 0x82c222dc (byte +0x2b0 bit 2)
    const GuestAddr mgr = sys.manager;                           // [F+0x120] (sp+8; x21 in the loop)
    const CullCtx& c = *in.ctx;
    const FoliageScene& scn = *c.scene;                          // [C+0x338]
    if (!(scn.state & SceneState::kReady)) return;               // ldapr [scn+8]; tbz #1 (0x82c2231c)

    // 0x82c22320..0x82c22338, 0x82c227fc..0x82c22808: the gather query, pushed to the done list at once
    const GatherQueryItem* item = h.gather_queue_pop(c.address + CtxOffset::kGatherQueue);
    if (item) h.gather_done_push(c.address + CtxOffset::kGatherDone, *item);

    // 0x82c2233c..0x82c22358, B41: program entry 0 (foliage_draw_list), null without a table
    const ShaderProgram* prog = (sys.flags_30 & 1u) ? nullptr : sys.programs->programs[0];
    const GuestAddr occlusion = occlusion_depth_block(in.depth);   // umaddl w22, #0x90, x21 (sp+0x18)

    // 0x82c22390..0x82c227a0: set 0 (IS_DYNAMIC 1) then set 1; kind 0 then 1
    for (uint32_t set = 0; set < 2; set++) {
        const bool dynamic = set == 0;                           // [x29-0x2c]: 1, cleared at 0x82c2279c
        for (uint32_t kind = 0; kind < 2; kind++) {
            const UnitRecord& rec = scn.units[set][kind];        // scn + 0x598 + set * 0x90 + kind * 0x48
            if (!(rec.flags & 1u)) continue;                     // ldrb +0x5a0; tbnz #0 (0x82c223b4)
            if (rec.count == 0) continue;                        // ldr +0x5b8 (0x82c223d0)

            // 0x82c223d4..0x82c224c4: the variation
            const uint32_t grass_cut_off = scn.grass_cut_off;                                  // [scn+0x10]
            const uint32_t vfc_bits = c.flags & CullFlag::kDrawListVfcMask;                    // and #0x180c
            const uint32_t proj = c.view->proj_shadow | ((sys.flags & SystemFlag::kProjShadowCulling) >> 3);   // orr lsr #3
            const ProgramVariationSet& vs = *prog->set;                                        // [x28+8]
            uint32_t idx = kind == 0 ? option_stride(vs, 0) : 0u;                               // FOLIAGE_TYPE (w11: kind 0)
            idx += vfc_bits == CullFlag::kDrawListVfcOn ? option_stride(vs, 1) : 0u;            // VFC_TYPE
            idx += grass_cut_off == 0 ? option_stride(vs, 2) : 0u;                              // ENABLE_GRASS_CUT
            idx += (proj & 1u) ? option_stride(vs, 3) : 0u;                                     // UPDATE_PROJ_SHADOW_CULLING
            idx += dynamic ? option_stride(vs, 4) : 0u;                                         // IS_DYNAMIC
            idx += item ? option_stride(vs, 5) : 0u;                                            // IS_OUTPUT_GATHER_QUERY
            prog = variation_select(vs, idx, IndexExtend::kUnsigned);                           // umaddl (0x82c224c4)

            // 0x82c224c8..0x82c22738: the binds
            h.program_bind(prog, cmd);                                                          // 0x82c224d4
            h.ubo_bind_named(cmd, prog, "UboCtx", 0, c.view->ubo_ctx);                          // 0x82c224f8
            const KindBinds& kb = kKindBinds[kind];
            h.ubo_bind_named(cmd, prog, kb.param_name, kb.param_slot, mgr + kb.param_offset);   // 0x82c2251c / 0x82c22544
            h.header_bind_named(cmd, prog, "SsboUnitPlacement", ring_element(rec.headers, 0x90), nullptr);   // 0x82c22590
            h.list_bind_named(cmd, prog, "SsboUnitPlacement_DrawList", scn.address + SceneOffset::kDrawLists + (uint64_t)kind * 0x40);   // 0x82c225b4
            h.list_bind_named(cmd, prog, "SsboGather", scn.address + SceneOffset::kGather);    // 0x82c225d4
            h.header_bind_named(cmd, prog, "SsboVegeBehaviour", mgr + kb.behaviour_offset, nullptr);   // 0x82c225f0
            if (!((grass_cut_off != 0) && !dynamic))                                            // bic w8, w23, dyn; tbnz (0x82c225fc)
                h.list_bind_named(cmd, prog, "SsboGrassCut", scn.address + SceneOffset::kGrassCut);   // 0x82c2261c
            h.list_bind_named(cmd, prog, "SsboUnitPlacementForWrite", ring_element(rec.lists, 0x28));   // 0x82c22660
            if (vfc_bits == CullFlag::kDrawListVfcOn)                                           // 0x82c2266c
                h.header_bind_named(cmd, prog, "AglOcclusionDepthData", occlusion, "BancDrawList");   // 0x82c22698
            if (proj & 1u) {                                                                    // 0x82c226a0
                h.texture_bind(prog, cmd, 0, proj_shadow_texture0(in.depth));                   // 0x82c226bc
                h.texture_bind(prog, cmd, 1, proj_shadow_texture1(in.depth));                   // 0x82c226ec
            }
            if (item) h.gather_query_bind(cmd, prog, gather_query_list(*item));                 // 0x82c22738 (g_84b44770 + 0x10)

            // 0x82c2273c..0x82c2277c: one group per 128 units (the count re-read)
            const uint32_t n = scn.units[set][kind].count;
            if (n == 0) continue;
            h.dispatch(cmd, ((n - 1u) >> 7) + 1u, 1, 1);
        }
    }
}

// ---- vegetation_grid_draw_list_dispatch 0x82c22820 ----

void vegetation_grid_draw_list_dispatch(const DispatchInputs& in, GuestAddr cmd, FoliageHooks& h) {
    const FoliageSystem& sys = *in.system;
    if (sys.flags_141 & 1u) return;                              // 0x82c22854
    if (sys.flags & SystemFlag::kDrawListsOff) return;           // 0x82c2285c
    const CullCtx& c = *in.ctx;
    const FoliageScene& scn = *c.scene;
    if (!(scn.state & SceneState::kReady)) return;               // ldapr; tbnz #1 (0x82c22890)

    const ShaderProgram* prog = (sys.flags_30 & 1u) ? nullptr : sys.programs->programs[0];   // 0x82c228c0..d0, B24
    const GuestAddr occlusion = occlusion_depth_block(in.depth);   // x28 (0x82c228d4)

    // 0x82c228f4..0x82c22ac4: u = 0..5 (next = min(u, 5) + 1; the record index >= 6 would take the first record)
    for (uint32_t u = 0; u != 6; u = (u < 5 ? u : 5u) + 1u) {
        const GridRecord& rec = scn.grids[u < 6 ? u : 0];        // umaddl; csel lo (0x82c22908)
        if (rec.loaded != 1) continue;                           // cmp #1 (0x82c22910)
        const uint32_t ft = u <= 5 ? kGridFoliageType[u] : 0u;   // g_83f0ffc0 (0x82c22918..30)
        const ProgramVariationSet& vs = *prog->set;
        const uint32_t s0 = option_stride(vs, 0), s1 = option_stride(vs, 1);   // B11, B12 / B23
        const uint32_t vfc_bits = c.flags & CullFlag::kDrawListVfcMask;
        const uint32_t idx = (vfc_bits == CullFlag::kDrawListVfcOn ? s1 : 0u) + ft * s0;   // mul; csel; adds
        prog = variation_select(vs, idx, IndexExtend::kUnsigned);              // umaddl (0x82c22988)

        h.program_bind(prog, cmd);                                                                 // 0x82c22994
        block_barrier(rec.header, cmd, 0, 1, h);                         // [[rec+0x38]+0x58](rec+0x38, cmd, &{0, 1}) 0x82c229c4
        h.ubo_bind_named(cmd, prog, "UboCtx", 0, c.view->ubo_ctx);                                 // 0x82c229e8
        h.header_bind_named(cmd, prog, "SsboUnitPlacement", rec.address + SceneOffset::kGridHeader, nullptr);   // 0x82c22a14
        h.list_bind_named(cmd, prog, "SsboUnitPlacement_DrawList", rec.address + SceneOffset::kGridDrawList);   // 0x82c22a40
        if (vfc_bits == CullFlag::kDrawListVfcOn)                                                  // 0x82c22a44
            h.header_bind_named(cmd, prog, "AglOcclusionDepthData", occlusion, "GridDrawList");   // 0x82c22a6c
        const uint32_t n = rec.cell_count;                                                         // +0x14 (0x82c22a84)
        if (n == 0) continue;
        h.dispatch(cmd, ((n - 1u) >> 7) + 1u, 1, 1);                                               // 0x82c22ab0
    }
}

}  // namespace hr::port::foliage
