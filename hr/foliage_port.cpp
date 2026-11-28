// The foliage dispatches through the ports (foliage_port.h).
#include "foliage_port.h"

#include <cstdio>
#include <memory>

#include "gsys/gsys_Foliage.h"
#include "port/foliage/cull_dispatch.h"
#include "port/foliage/mesh_placement.h"
#include "sharcb.h"

namespace hr {

namespace pf = port::foliage;

namespace {

// (the plan's address space: an object's tag in bits 40.., the port's offsets below; the ports compute every bind
// address as object + offset, so an address names the object and the field it binds)
enum Tag : uint64_t {
    kMgr = 1, kCtx, kScene, kUboCtx, kObjects, kDepth, kShadowTex, kUnitHeader, kPipe, kEnv, kTex0, kTex1, kDrawList,
    kIndirect,   // (the mesh placement's indirect blocks: off >> 16 = kIndirectGrid + u (grid u's draw list), kIndirectTemp +
                 // g (object a's SsboMeshTemp of leaf group g), kIndirectTurf (a+0x610))
};
constexpr uint64_t kIndirectGrid = 0x10, kIndirectTemp = 0x20, kIndirectTurf = 0x30;
constexpr uint64_t tag(Tag t) { return (uint64_t)t << 40; }
constexpr uint64_t kOffMask = (1ull << 40) - 1;

/// FoliageShader.sharcb's five programs (types.h FoliageProgram order) as the ports see them: a variation set whose
/// option strides are the archive's mixed radix (the last option varying fastest, tools/dump/sharcb.py; the engine reads
/// the stride from the option record +0x20, which the archive's loader fills), variation i = element i
struct Programs {
    static constexpr const char* kNames[5] = {"foliage_draw_list", "foliage_draw_list_unified", "foliage_mesh_turf", "foliage_mesh_leaf",
                                              "foliage_mesh_impostor"};
    std::vector<pf::ProgramOption> options[5];
    std::vector<pf::ShaderProgram> variations[5];
    pf::ProgramVariationSet sets[5];
    pf::FoliageProgramTable table;

    bool build(const Sharcb& a, std::string& why) {
        table.count = 5;
        for (int p = 0; p < 5; p++) {
            const Sharcb::ProgramEntry* e = a.program(kNames[p]);
            if (!e) return why = std::string("FoliageShader.sharcb: no ") + kNames[p], false;
            uint32_t n = 1;
            options[p].resize(e->options.size());
            for (size_t k = e->options.size(); k-- > 0;) {
                options[p][k].stride = (uint16_t)n;
                n *= (uint32_t)std::max<size_t>(1, e->options[k].second.size());
            }
            variations[p].resize(n);
            for (uint32_t v = 0; v < n; v++) variations[p][v].address = v, variations[p][v].set = &sets[p];
            sets[p].default_program = &variations[p][0];
            sets[p].variation_count = n - 1;
            sets[p].variations = n > 1 ? &variations[p][1] : &variations[p][0];
            sets[p].option_count = (uint32_t)options[p].size();
            sets[p].options = options[p].data();
            table.programs.push_back(&variations[p][0]);
        }
        return true;
    }
    /// The program name and variation of a variation object
    bool which(const pf::ShaderProgram* s, const char*& name, uint32_t& v) const {
        for (int p = 0; p < 5; p++)
            if (!variations[p].empty() && s >= variations[p].data() && s < variations[p].data() + variations[p].size())
                return name = kNames[p], v = (uint32_t)(s - variations[p].data()), true;
        return false;
    }
};

/// An address back to what hr binds for it
bool decode(uint64_t a, FoliagePlan::Bind& b) {
    using Src = Foliage::Src;
    const uint64_t off = a & kOffMask;
    switch ((Tag)(a >> 40)) {
    case kMgr:
        switch (off) {
        case pf::ManagerOffset::kNodeTree: b.src = Src::Buf, b.buf = "SsboNodeTree"; return true;
        case pf::ManagerOffset::kShootBranchParam: b.src = Src::ShootBranch; return true;
        case pf::ManagerOffset::kShootLeafParam: b.src = Src::ShootLeaf; return true;
        case pf::ManagerOffset::kTurfParam: b.src = Src::TurfParam; return true;
        case pf::ManagerOffset::kBehaviourOrnament: b.src = Src::Behaviour, b.type = 3; return true;
        case pf::ManagerOffset::kBehaviourLowTree: b.src = Src::Behaviour, b.type = 2; return true;
        }
        return false;
    case kCtx:
        if (off == pf::CtxOffset::kBindless) return b.src = Src::Bindless, true;
        return false;
    case kScene: {
        if (off == pf::SceneOffset::kGrassCut) return b.src = Src::GrassCut, true;
        if (off == pf::SceneOffset::kGather) return b.src = Src::Gather, true;
        if (off == pf::SceneOffset::kGridGather) return b.src = Src::Buf, b.buf = "FoliageSsboGather", true;
        if (off == pf::SceneOffset::kLieStateOrnament) return b.src = Src::Buf, b.buf = "LieState_Ornament", true;
        if (off == pf::SceneOffset::kLieStateLowTree) return b.src = Src::Buf, b.buf = "LieState_LowTree", true;
        // (grid record u (placement type u + 4): its SsboUnitPlacement +0x38 and draw list +0x108)
        if (off >= pf::SceneOffset::kGrids && off < pf::SceneOffset::kGrids + 6 * pf::SceneOffset::kGridRecord) {
            const uint64_t u = (off - pf::SceneOffset::kGrids) / pf::SceneOffset::kGridRecord, r = (off - pf::SceneOffset::kGrids) % pf::SceneOffset::kGridRecord;
            if (r == pf::SceneOffset::kGridHeader) return b.src = Src::Header, b.type = (int)u + 4, true;
            if (r == pf::SceneOffset::kGridDrawList) return b.src = Src::List, b.type = (int)u + 4, true;
            return false;
        }
        if (off == pf::SceneOffset::kDrawLists || off == pf::SceneOffset::kDrawLists + 0x40)
            return b.src = Src::List, b.type = 2 + (int)((off - pf::SceneOffset::kDrawLists) / 0x40), true;
        // (the transition states, scn+0x788 + n x 0x28 (hr/foliage.cpp kBufs))
        static const char* const kTs[] = {"TS_ShootLeaf_Ornament", "TS_ShootLeaf_LowTree", "TS_ShootBranch_LowTree", nullptr, nullptr,
                                          nullptr, nullptr, nullptr, nullptr, nullptr};
        if (off >= pf::SceneOffset::kTransState && off < pf::SceneOffset::kTransState + 0xf0 && (off - pf::SceneOffset::kTransState) % 0x28 == 0) {
            const uint64_t n = (off - pf::SceneOffset::kTransState) / 0x28;
            static const char* const kAll[6] = {"TS_ShootLeaf_Ornament", "TS_ShootLeaf_LowTree", "TS_ShootBranch_LowTree",
                                                "TS_ShootLeaf_Ornament_Shadow", "TS_ShootLeaf_LowTree_Shadow", "TS_ShootBranch_LowTree_Shadow"};
            (void)kTs;
            return b.src = Src::Buf, b.buf = kAll[n], true;
        }
        return false;
    }
    case kUboCtx: return off == 0 ? (b.src = Src::Ctx, true) : false;
    case kObjects: {
        if (off == pf::MeshObjectOffset::kStalk) return b.src = Src::Buf, b.buf = "SsboMeshPlacement_Stalk", true;
        // (the mesh placement's lists (hr/foliage.cpp kBufs); leaf group 1's (Undergrowth8) SsboMeshTemp has no hr buffer)
        struct { uint64_t off; const char* buf; } kMesh[] = {
            {pf::MeshObjectOffset::kTurfTemp, "TurfTemp"}, {pf::MeshObjectOffset::kMeshTemp, "LeafTemp"},
            {pf::MeshObjectOffset::kMeshTemp + 3 * pf::MeshObjectOffset::kMeshTempStride, "LowTreeLeafTemp"},
            {pf::MeshObjectOffset::kMeshPlacement1, "SsboMeshPlacement1"}, {pf::MeshObjectOffset::kMeshPlacement4, "SsboMeshPlacement4"},
            {pf::MeshObjectOffset::kLeaf, "SsboMeshPlacement_Leaf"}, {pf::MeshObjectOffset::kBlade, "SsboMeshPlacement_Blade"},
            {pf::MeshObjectOffset::kFlower, "FoliageSsboFlower"},
        };
        for (const auto& l : kMesh)
            if (off == l.off) return b.src = Src::Buf, b.buf = l.buf, true;
        // (culling object a's result lists (hr/foliage.cpp kBufs): +0x1f0 + shadow x 0x210, Ornament +8, LowTree leaf +0xb8 /
        // branch +0x168)
        struct { uint64_t off; const char* buf; } kLists[] = {
            {0x1f0 + 8, "MP_ShootLeaf_Ornament"}, {0x1f0 + 0x218, "MP_ShootLeaf_Ornament_Shadow"},
            {0x1f0 + 0xb8, "MP_ShootLeaf_LowTree"}, {0x1f0 + 0x210 + 0xb8, "MP_ShootLeaf_LowTree_Shadow"},
            {0x1f0 + 0x168, "MP_ShootBranch_LowTree"}, {0x1f0 + 0x210 + 0x168, "MP_ShootBranch_LowTree_Shadow"},
        };
        for (const auto& l : kLists)
            if (off == l.off) return b.src = Src::Buf, b.buf = l.buf, true;
        return false;
    }
    case kDepth: return b.src = Src::Occlusion, true;
    case kShadowTex: return b.src = off == 0x1c0 ? Src::Projection0 : Src::Projection1, true;
    case kUnitHeader: {
        // (set << 8 | kind << 4: set 1 the files (hr types 2 / 3), set 0 the dynamic units (hr types 0 / 1))
        const int set = (int)(off >> 8), kind = (int)((off >> 4) & 0xf);
        return b.src = Src::Header, b.type = (set == 1 ? 2 : 0) + kind, true;
    }
    case kEnv: return b.src = Src::Env, true;
    case kTex0: return b.src = Src::FluidVelocity, true;
    case kTex1: return b.src = Src::HeightMap, true;
    default: return false;
    }
}

struct Recorder final : pf::FoliageHooks {
    const Programs* programs = nullptr;
    std::vector<FoliagePlan::Dispatch>* out = nullptr;
    std::vector<std::string>* notes = nullptr;
    pf::GatherQueryItem item;
    bool have_item = false;
    FoliagePlan::Dispatch* cur() { return out->empty() ? nullptr : &out->back(); }
    void bind(FoliagePlan::Bind::Kind k, const char* name, uint32_t index, uint64_t a) {
        FoliagePlan::Dispatch* d = cur();
        if (!d) return;
        FoliagePlan::Bind b;
        b.kind = k, b.name = name ? name : "", b.index = index, b.guest = a;
        if (!decode(a, b)) {
            char line[160];
            std::snprintf(line, sizeof line, "%s: %s at tag %llu +0x%llx: no hr source", d->what.c_str(), name ? name : "texture",
                          (unsigned long long)(a >> 40), (unsigned long long)(a & kOffMask));
            notes->push_back(line);
        }
        d->binds.push_back(b);
    }
    void program_bind(const pf::ShaderProgram* prog, pf::GuestAddr) override {
        FoliagePlan::Dispatch d;
        if (!programs->which(prog, d.program, d.variation)) d.program = "?";
        d.what = std::string(d.program) + " " + std::to_string(d.variation);
        out->push_back(d);
    }
    void ubo_bind_named(pf::GuestAddr, const pf::ShaderProgram*, const char* name, int32_t, pf::GuestAddr ubo) override {
        bind(FoliagePlan::Bind::Kind::Ubo, name, 0, ubo);
    }
    void header_bind_named(pf::GuestAddr, const pf::ShaderProgram*, const char* name, pf::GuestAddr object, const char*) override {
        bind(FoliagePlan::Bind::Kind::Storage, name, 0, object);
    }
    void list_bind_named(pf::GuestAddr, const pf::ShaderProgram*, const char* name, pf::GuestAddr list) override {
        bind(FoliagePlan::Bind::Kind::Storage, name, 0, list);
    }
    void gather_query_bind(pf::GuestAddr, const pf::ShaderProgram*, const pf::GatherQueryList&) override {
        // (the gather query's stack List: no hr source yet)
        if (FoliagePlan::Dispatch* d = cur()) {
            FoliagePlan::Bind b;
            b.kind = FoliagePlan::Bind::Kind::Storage, b.name = "SsboGatherQuery";
            d->binds.push_back(b);
            notes->push_back(d->what + ": SsboGatherQuery (the gather query's List): no hr source");
        }
    }
    void texture_bind(const pf::ShaderProgram*, pf::GuestAddr, uint32_t index, pf::GuestAddr t) override {
        bind(FoliagePlan::Bind::Kind::Texture, nullptr, index, t);
    }
    void dispatch(pf::GuestAddr, uint32_t x, uint32_t, uint32_t) override {
        if (FoliagePlan::Dispatch* d = cur()) d->direct = true, d->groups = x;
    }
    void dispatch_indirect(pf::GuestAddr, uint64_t a) override {
        FoliagePlan::Dispatch* d = cur();
        if (!d) return;
        const uint64_t off = a & kOffMask, id = off >> 16;
        d->list_off = (uint32_t)(off & 0xffff);
        if ((Tag)(a >> 40) == kDrawList) return void(d->list_type = 2 + (int)id);
        if ((Tag)(a >> 40) != kIndirect) return notes->push_back(d->what + ": an indirect head of no known block");
        if (id >= kIndirectGrid && id < kIndirectGrid + 6) d->list_type = (int)(id - kIndirectGrid) + 4;
        else if (id == kIndirectTemp + 0) d->indirect_buf = "LeafTemp";
        else if (id == kIndirectTemp + 3) d->indirect_buf = "LowTreeLeafTemp";
        else if (id == kIndirectTurf) d->indirect_buf = "TurfTemp";
        else notes->push_back(d->what + ": an indirect head with no hr buffer");
    }
    void barrier(pf::GuestAddr, uint32_t) override {}
    void block_flush_for_read(const pf::GpuBlock&, pf::GuestAddr, uint32_t) override {}
    void block_barrier(const pf::GpuBlock&, pf::GuestAddr, uint32_t, uint32_t) override {}
    uint32_t block_alignment(const pf::GpuBlock& b) override { return b.storage_alignment; }
    const pf::GatherQueryItem* gather_queue_pop(pf::GuestAddr) override { return have_item ? &item : nullptr; }
    void gather_done_push(pf::GuestAddr, const pf::GatherQueryItem&) override {}
    uint32_t env_block_claim(pf::GuestAddr) override { return 1; }
    void env_block_write(pf::GuestAddr, uint32_t) override {}
    const pf::FoliageParamNode* param_cast(pf::GuestAddr) override { return nullptr; }
};

}  // namespace

bool foliage_plan(const SceneInputs::FoliageStateInputs& s, const Sharcb& sharcb, FoliagePlan& out, std::string& why) {
    out = {};
    auto programs = std::make_unique<Programs>();
    if (!programs->build(sharcb, why)) return false;

    pf::FoliageSystem sys;
    sys.flags_30 = s.system_30, sys.programs = &programs->table, sys.manager = tag(kMgr), sys.flags_141 = s.system_141, sys.flags = s.system_flags;
    pf::CullView view;
    view.ubo_ctx = tag(kUboCtx), view.proj_shadow = s.proj_shadow;
    // (the draw lists' indirect blocks: one copy, its address the list's hr type << 16)
    pf::GpuBlockVtable vt{pf::kBlockFlushForReadDefault, pf::kSsbAlignmentGet, pf::kBlockBarrierDefault};
    pf::GpuBlock list_blocks[2];
    pf::FoliageScene scn;
    scn.address = tag(kScene), scn.state = s.scene_state, scn.grass_cut_off = s.grass_cut_off;
    for (int set = 0; set < 2; set++)
        for (int kind = 0; kind < 2; kind++) {
            pf::UnitRecord& r = scn.units[set][kind];
            r.flags = s.units[set][kind].flags, r.kind = (uint32_t)kind, r.enabled = s.units[set][kind].enabled, r.count = s.units[set][kind].count;
            r.headers = {0, 1, tag(kUnitHeader) | (uint64_t)set << 8 | (uint64_t)kind << 4, nullptr};
        }
    for (int kind = 0; kind < 2; kind++) {
        list_blocks[kind].vtable = &vt, list_blocks[kind].gpu_address = tag(kDrawList) | (uint64_t)kind << 16;
        list_blocks[kind].storage_alignment = 0x100;
        scn.draw_lists[kind].address = tag(kScene) + pf::SceneOffset::kDrawLists + 0x40ull * kind;
        scn.draw_lists[kind].ring = {0, 1, 0, &list_blocks[kind]};
    }
    for (int u = 0; u < 6; u++) {
        scn.grids[u].address = tag(kScene) + pf::SceneOffset::kGrids + pf::SceneOffset::kGridRecord * u;
        scn.grids[u].loaded = s.grids[u].loaded, scn.grids[u].cell_count = s.grids[u].cells;
    }
    pf::FoliageParamNode stage;
    stage.own_flags = 1, stage.disable_vfoc_impostor = s.disable_vfoc_impostor;
    pf::CullCtx c;
    c.address = tag(kCtx), c.flags = s.mode_word, c.view = &view, c.scene = &scn, c.mesh_objects = tag(kObjects);
    c.has_stage = s.has_stage, c.stage_params = s.has_stage ? &stage : nullptr, c.special_mode = s.special_mode;
    pf::DispatchInputs in;
    in.system = &sys, in.ctx = &c;
    // (DBX and Z0: their addresses are the plan's own; [Z0+0x19b8] (the projection-shadow textures' count) is not
    // handed over: 2, so texture 1 is the second (STOPGAP(foliage-proj-count)))
    in.depth.dbx = tag(kDepth), in.depth.slot = (uint8_t)s.occlusion_index, in.depth.shadow_textures = tag(kShadowTex), in.depth.shadow_texture_count = 2;

    Recorder rec;
    rec.programs = programs.get(), rec.notes = &out.notes, rec.have_item = s.gather_item;
    // (cull_pass_calls_a 0x80290f20: the unified dispatch when C+0x138 bit 8, else the per-kind and grid ones (not run
    // here: hr has no binds for them); then cull_dispatch_lists(0). cull_pass_calls_c: cull_dispatch_lists(1))
    std::vector<FoliagePlan::Dispatch> unified;
    if (c.flags & pf::CullFlag::kUnifiedDrawList) {
        rec.out = &unified;
        pf::cull_grass_cut_dispatch(in, 0, (c.flags & pf::CullFlag::kGridInVegetationPass) == 0, rec);
        if (!unified.empty() && unified.back().direct) out.unified_run = true, out.unified = unified.back();
    } else
        out.notes.push_back("C+0x138 bit 8 clear: the per-kind draw-list dispatches (vegetation_draw_list_dispatch), which hr does not run");
    pf::PipelineInputs pipe;
    pipe.address = tag(kPipe), pipe.texture_f0 = tag(kTex1), pipe.env = tag(kEnv);
    pf::ImpostorTextureSource tex;
    tex.flags = 1, tex.owner = tag(kTex0) - 0xe70;   // (texture 0: the fluid texture the state hand-over names)
    for (uint32_t shadow = 0; shadow < 2; shadow++) {
        rec.out = &out.impostors[shadow];
        pf::cull_dispatch_lists(in, 0, pipe, tex, shadow, rec);
    }
    // (vegetation_mesh_placement whole: the grid records' draw lists and object a's mesh temp lists as one-block rings
    // whose GPU addresses name them (kIndirect))
    pf::GpuBlock grid_blocks[6], temp_blocks[4], turf_block;
    auto tagged = [&](pf::GpuBlock& b, uint64_t id) {
        b.vtable = &vt, b.gpu_address = tag(kIndirect) | id << 16, b.storage_alignment = 0x100;
    };
    for (int u = 0; u < 6; u++) tagged(grid_blocks[u], kIndirectGrid + u), scn.grids[u].draw_list = {0, 1, 0, &grid_blocks[u]};
    pf::MeshTempLists temps;
    for (int g = 0; g < 4; g++) tagged(temp_blocks[g], kIndirectTemp + g), temps.groups[g] = {0, 1, 0, &temp_blocks[g]};
    tagged(turf_block, kIndirectTurf), temps.turf = {0, 1, 0, &turf_block};
    rec.out = &out.mesh_dispatches;
    pf::vegetation_mesh_placement(in, 0, pipe, tex, temps, rec);
    // Choose foliage mesh placements via gsys::ChooseFoliageMeshPlacements.
    std::vector<gsys::FoliageProgramOption> gsys_opts[5];
    std::vector<gsys::FoliageShaderProgram> gsys_vars[5];
    gsys::FoliageProgramVariationSet gsys_sets[5];
    const gsys::FoliageShaderProgram* gsys_progs[5] = {};
    for (int p = 0; p < 5; p++) {
        gsys_opts[p].resize(programs->options[p].size());
        for (size_t k = 0; k < programs->options[p].size(); k++) gsys_opts[p][k].stride = programs->options[p][k].stride;
        const size_t nv = programs->variations[p].size();
        gsys_vars[p].resize(nv);
        for (size_t v = 0; v < nv; v++) {
            gsys_vars[p][v].id = v;
            gsys_vars[p][v].pSet = &gsys_sets[p];
        }
        gsys_sets[p].pDefaultProgram = &gsys_vars[p][0];
        gsys_sets[p].variationCount = (uint32_t)(nv - 1);
        gsys_sets[p].pVariations = nv > 1 ? &gsys_vars[p][1] : &gsys_vars[p][0];
        gsys_sets[p].optionCount = (uint32_t)gsys_opts[p].size();
        gsys_sets[p].pOptions = gsys_opts[p].data();
        gsys_progs[p] = &gsys_vars[p][0];
    }
    gsys::FoliageProgramTable gsys_table{5u, gsys_progs};
    gsys::FoliageSystem gsys_sys{};
    gsys_sys.flags30 = s.system_30;
    gsys_sys.pPrograms = &gsys_table;
    gsys_sys.flags141 = s.system_141;
    gsys_sys.flags = s.system_flags;
    gsys::FoliageScene gsys_scn{};
    gsys_scn.state = s.scene_state;
    gsys_scn.grassCutOff = s.grass_cut_off;
    for (int set = 0; set < 2; set++)
        for (int kind = 0; kind < 2; kind++) {
            gsys_scn.units[set][kind].flags = s.units[set][kind].flags;
            gsys_scn.units[set][kind].count = s.units[set][kind].count;
        }
    for (int u = 0; u < 6; u++) {
        gsys_scn.grids[u].loaded = s.grids[u].loaded;
        gsys_scn.grids[u].cellCount = s.grids[u].cells;
    }
    gsys::FoliageCullContext gsys_ctx{};
    gsys_ctx.flags = s.mode_word;
    gsys_ctx.pScene = &gsys_scn;
    gsys_ctx.specialMode = s.special_mode;
    gsys::MeshPlacementChoice choices[gsys::MaxMeshPlacementChoices];
    const int32_t choice_count = gsys::ChooseFoliageMeshPlacements(gsys_sys, gsys_ctx, choices, gsys::MaxMeshPlacementChoices);
    for (int32_t i = 0; i < choice_count; i++) {
        const gsys::MeshPlacementChoice& m = choices[i];
        FoliagePlan::Mesh x;
        static const int kType[] = {7, 4, 5, 3, 2};   // (kTurf, kUndergrowth4, kUndergrowth8, kOrnament, kLowTree)
        static const uint32_t kFt[] = {0, 0, 1, 2, 3};
        x.type = kType[(int)m.group], x.ft = kFt[(int)m.group], x.step = m.step, x.occlusion = m.bindOcclusion,
        x.label = m.pOcclusionLabel ? m.pOcclusionLabel : "";
        x.program = "?";
        for (int p = 0; p < 5; p++) {
            if (!gsys_vars[p].empty() && m.pProgram >= gsys_vars[p].data() && m.pProgram < gsys_vars[p].data() + gsys_vars[p].size()) {
                x.program = Programs::kNames[p];
                x.variation = (uint32_t)(m.pProgram - gsys_vars[p].data());
                break;
            }
        }
        out.mesh.push_back(x);
    }
    return true;
}

}  // namespace hr
