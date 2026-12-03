// The foliage dispatches through libs (foliage_port.h).
#include "foliage_port.h"
#include "stand_in.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <memory>

#include "compute_bind_sink.h"
#include "pass_draw_sink.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_Foliage.h"
#include "sharcb.h"

// hr fills the Env block itself: its view record's block counts as claimed, and the engine's write (which would read the
// record's empty environment) is not linked.
void gsys::RmViewRecord::WriteEnvBlock(s32) { HR_STAND_IN(); }

namespace hr {

namespace {

// (the indirect blocks' GPU addresses: a tag in bits 40.., the block's id << 16; the dispatches add the record offset)
enum Tag : uint64_t { kDrawList = 13, kIndirect = 14 };
constexpr uint64_t kIndirectGrid = 0x10, kIndirectTemp = 0x20, kIndirectTurf = 0x30;
constexpr uint64_t tag(Tag t) { return (uint64_t)t << 40; }
constexpr uint64_t kOffMask = (1ull << 40) - 1;

/// FoliageShader.sharcb's five programs (gsys::FoliageProgram order) as libs reads them: agl programs whose variations'
/// option strides are the archive's mixed radix (the last option varying fastest, tools/dump/sharcb.py; the engine
/// reads the stride from the option record +0x20, which the archive's loader fills), variation i = element i
struct Programs {
    static constexpr const char* kNames[5] = {"foliage_draw_list", "foliage_draw_list_unified", "foliage_mesh_turf", "foliage_mesh_leaf",
                                              "foliage_mesh_impostor"};
    std::vector<agl::ShaderProgramOption> options[5];
    std::vector<agl::ShaderProgram> variations[5];
    agl::ShaderProgramVariations sets[5];
    const agl::ShaderProgram* programs[5] = {};
    gsys::FoliageShaderTable table;

    bool build(const Sharcb& a, std::string& why) {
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
            for (agl::ShaderProgram& v : variations[p]) v.pVariations = &sets[p];
            sets[p].pDefault = &variations[p][0];
            sets[p].count = n - 1;
            sets[p].pPrograms = n > 1 ? &variations[p][1] : &variations[p][0];
            sets[p].optionCount = (uint32_t)options[p].size();
            sets[p].pOptions = options[p].data();
            programs[p] = &variations[p][0];
        }
        table.programCount = 5;
        table.ppPrograms = programs;
        return true;
    }
    /// The program name and variation of a variation object
    bool which(const agl::ShaderProgram* s, const char*& name, uint32_t& v) const {
        for (int p = 0; p < 5; p++)
            if (!variations[p].empty() && s >= variations[p].data() && s < variations[p].data() + variations[p].size())
                return name = kNames[p], v = (uint32_t)(s - variations[p].data()), true;
        return false;
    }
};

/// The programs' sampler entries by index (the agl program's sampler table, named by shader_program_sampler_name_set
/// 0x80b6c830 in foliage_shader_setup 0x80b68480; the counts set by shader_program_sampler_count_set 0x80b71d40)
struct ProgramEntryNames {
    const char* program;
    uint32_t count;
    const char* samplers[4];
};
constexpr ProgramEntryNames kSamplerNames[] = {
    {"foliage_draw_list", 2, {"cSamplerProjectionShadow0", "cSamplerProjectionShadow1"}},
    {"foliage_draw_list_unified", 2, {"cSamplerProjectionShadow0", "cSamplerProjectionShadow1"}},
    {"foliage_mesh_turf", 2, {"cFluidSimulationVelocity", "cHeightMap"}},
    {"foliage_mesh_leaf", 4, {"cFluidSimulationVelocity", "cSamplerProjectionShadow0", "cSamplerProjectionShadow1", "cHeightMap"}},
    {"foliage_mesh_impostor", 2, {"cFluidSimulationVelocity", "cHeightMap"}},
};

/// The engine-layout objects the plan runs libs on, built from the handed-over state
struct World {
    gsys::FoliageSystem system;
    gsys::VegetationManager manager;
    gsys::FoliageCullContext context;
    gsys::FoliageCullView view;
    agl::UniformBlock ctxBlock;
    gsys::FoliageScene scene;
    gsys::FoliageMeshObjects objects;
    agl::ShaderStorageBlock unitHeaders[2][2];
    agl::ShaderStorageBlock drawListBlocks[2], gridBlocks[6], tempBlocks[4], turfBlock;
    gsys::FoliageStage stage;
    gsys::FoliageStageParam stageParam;
    gsys::SceneDepthResources depth;
    gsys::OcclusionDepthHolder occlusionHolder;
    gsys::OcclusionDepthOwner occlusionOwner;
    gsys::ProjectionShadowTexture shadowTextures[2];
    gsys::FoliageFluidTextureOwner fluidOwner;
    gsys::FoliageFluidTexture fluid;
    gsys::FoliageDefaultTextures defaults;
    agl::TextureSampler heightMap;
    gsys::EnvUniformBlock env;
    gsys::RmViewRecord viewRecord;
    gsys::FoliageGatherQuery query;
    bool haveQuery = false;
    /// The bound objects: what hr binds for each
    std::map<const void*, FoliagePlan::Bind> sources;

    void source(const void* object, Foliage::Src src, int type = -1, const char* buf = nullptr) {
        FoliagePlan::Bind& b = sources[object];
        b.src = src, b.type = type, b.buf = buf ? buf : "";
    }
};

/// Where the binds go while the plan runs libs: the dispatch in progress
struct Recorder final : ProgramSink, nn::gfx::CommandBufferBackend {
    const Programs* programs = nullptr;
    const World* world = nullptr;
    std::vector<FoliagePlan::Dispatch>* out = nullptr;
    std::vector<std::string>* notes = nullptr;
    const Sharcb* sharcb = nullptr;
    FoliagePlan::Dispatch* cur() { return out->empty() ? nullptr : &out->back(); }

    void bind(FoliagePlan::Bind::Kind k, const char* name, uint32_t index, const void* object) {
        FoliagePlan::Dispatch* d = cur();
        if (!d) return;
        FoliagePlan::Bind b;
        const auto it = world->sources.find(object);
        if (it != world->sources.end()) b = it->second;
        else {
            char line[160];
            std::snprintf(line, sizeof line, "%s: %s at %p: no hr source", d->what.c_str(), name ? name : "texture", object);
            notes->push_back(line);
        }
        b.kind = k, b.name = name ? name : "", b.index = index, b.guest = reinterpret_cast<uint64_t>(object);
        d->binds.push_back(b);
    }
    /// agl::ShaderProgram::BindTextureSampler (shader_program_texture_bind 0x802a67c0): the sampler entry `index` of the
    /// program (past the count: entry 0), its location word for the variation (Sharcb::compute_sampler_location on the
    /// entry's name), nothing bound for none; the bind's index the compute location
    void texture(uint32_t index, const void* object) {
        FoliagePlan::Dispatch* d = cur();
        if (!d) return;
        const ProgramEntryNames* names = nullptr;
        for (const ProgramEntryNames& n : kSamplerNames)
            if (std::strcmp(n.program, d->program) == 0) names = &n;
        if (!names) return notes->push_back(d->what + ": a texture bind on a program with no sampler names");
        const char* name = names->samplers[index < names->count ? index : 0];
        const Sharcb::ProgramEntry* pe = sharcb->program(d->program);
        const uint32_t word = pe ? sharcb->compute_sampler_location(*pe, d->variation, name) : 0xffffffffu;
        if (word == 0xffffffffu) return;   // (the variation does not sample it)
        bind(FoliagePlan::Bind::Kind::Texture, name, word & 0xff, object);
    }
    void activate(const agl::ShaderProgram& program) override {
        FoliagePlan::Dispatch d;
        if (!programs->which(&program, d.program, d.variation)) d.program = "?";
        d.what = std::string(d.program) + " " + std::to_string(d.variation);
        out->push_back(d);
    }
    void gather_query() {
        // (the gather query's stack List: no hr source yet)
        if (FoliagePlan::Dispatch* d = cur()) {
            FoliagePlan::Bind b;
            b.kind = FoliagePlan::Bind::Kind::Storage, b.name = "SsboGatherQuery";
            d->binds.push_back(b);
            notes->push_back(d->what + ": SsboGatherQuery (the gather query's List): no hr source");
        }
    }

    void DispatchCompute(void*, s32 x, s32, s32) override {
        if (FoliagePlan::Dispatch* d = cur()) d->direct = true, d->groups = (uint32_t)x;
    }
    void DispatchComputeIndirect(void*, u64 a) override {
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
    void BindBlendState(void*, const nn::gfx::BlendTargetState*) override {}
    void BindChannelMaskState(void*, const void*) override {}
    void BindColorState(void*, const void*) override {}
    void SetBlendColor(void*, const f32*) override {}
    void BindDepthStencilState(void*, const void*) override {}
    void SetStencilValueMask(void*, u32, u32) override {}
    void SetStencilMask(void*, u32, u32) override {}
    void SetStencilRef(void*, u32, u32) override {}
    void SetDepthBounds(void*, bool, f32, f32) override {}
    void BindPolygonState(void*, const void*) override {}
    void SetPolygonOffsetClamp(void*, f32, f32, f32) override {}
    void BindMultisampleState(void*, const void*) override {}
    void SetSampleMask(void*, u32) override {}
    void SetDepthClamp(void*, bool) override {}
    void SetRasterizerDiscard(void*, bool) override {}
    void SetConservativeRasterEnable(void*, bool) override {}
    void BindProgram(void*, const void*, u32) override {}
    void BindVertexAttribState(void*, s32, const void*) override {}
    void BindVertexStreamState(void*, s32, const void*) override {}
    void BindVertexBuffer(void*, s32, u64, usize) override {}
    void BindUniformBuffer(void*, u32, s32, u64, usize) override {}
    void BindStorageBuffer(void*, u32, s32, u64, usize) override {}
    u64 GetTextureHandle(void*, u32, u32) override { return 0; }
    void BindTexture(void*, u32, s32, u64) override {}
    void DrawElementsInstanced(void*, u32, u32, u64, s32, s32, s32, s32) override {}
};
thread_local Recorder* g_recorder = nullptr;

/// A one-block ring whose block's GPU address names it (size 0: every copy at the base)
void one_block(gsys::StorageBlockList& list, agl::ShaderStorageBlock& block, uint64_t gpuAddress) {
    block.SetBaseAddress(gpuAddress);
    block.SetAlignment(0x100);
    list.bufferCount = 1, list.currentIndex = 0, list.blockCount = 1, list.pBlocks = &block;
}

void build(World& w, const SceneInputs::FoliageStateInputs& s, const Programs& programs) {
    using Src = Foliage::Src;
    w.system.pShaderTable = &programs.table;
    w.system.pManager = &w.manager;
    w.system.ctxArg.dispatchOff = s.system_141;
    w.system.flags = s.system_flags;
    w.source(&w.manager.nodeTree, Src::Buf, -1, "SsboNodeTree");
    w.source(&w.manager.shootBranchParam, Src::ShootBranch);
    w.source(&w.manager.shootLeafParam, Src::ShootLeaf);
    w.source(&w.manager.turfParam, Src::TurfParam);
    w.source(&w.manager.behaviourOrnament, Src::Behaviour, 3);
    w.source(&w.manager.behaviourLowTree, Src::Behaviour, 2);

    gsys::FoliageCullContext& c = w.context;
    c.flags = s.mode_word;
    c.viewCount = 1;
    c.pViews = &w.view;
    w.view.projShadowCulling = s.proj_shadow;
    w.view.ctxBlockCount = 1;
    w.view.pCtxBlocks = &w.ctxBlock;
    w.source(&w.ctxBlock, Src::Ctx);
    w.source(&c.bindlessBlock, Src::Bindless);
    c.pScene = &w.scene;
    c.pMeshObjects = &w.objects;
    c.ctxArg.specialMode = s.special_mode;
    if (s.has_stage) {
        w.stageParam.ownDisableVfocImpostor = 1;
        w.stageParam.disableVfocImpostor = s.disable_vfoc_impostor;
        w.stage.pParam = &w.stageParam;
        c.pStage = &w.stage;
    }

    gsys::FoliageScene& scn = w.scene;
    scn.state = s.scene_state;
    scn.grassCutOff = s.grass_cut_off;
    w.source(&scn.grassCut, Src::GrassCut);
    w.source(&scn.gather.blocks, Src::Gather);
    w.source(&scn.gridGather.blocks, Src::Buf, -1, "FoliageSsboGather");
    w.source(&scn.lieStateOrnament, Src::Buf, -1, "LieState_Ornament");
    w.source(&scn.lieStateLowTree, Src::Buf, -1, "LieState_LowTree");
    w.source(&scn.transStateShootLeafOrnament, Src::Buf, -1, "TS_ShootLeaf_Ornament");
    w.source(&scn.transStateShootLeafLowTree, Src::Buf, -1, "TS_ShootLeaf_LowTree");
    w.source(&scn.transStateShootBranchLowTree, Src::Buf, -1, "TS_ShootBranch_LowTree");
    w.source(&scn.transStateShootLeafOrnamentShadow, Src::Buf, -1, "TS_ShootLeaf_Ornament_Shadow");
    w.source(&scn.transStateShootLeafLowTreeShadow, Src::Buf, -1, "TS_ShootLeaf_LowTree_Shadow");
    w.source(&scn.transStateShootBranchLowTreeShadow, Src::Buf, -1, "TS_ShootBranch_LowTree_Shadow");
    // (the unit records: one header each; set 1 the files (hr types 2 / 3), set 0 the dynamic units (hr types 0 / 1))
    for (int set = 0; set < 2; set++)
        for (int kind = 0; kind < 2; kind++) {
            gsys::FoliageUnitRecord& r = scn.units[set][kind];
            r.flags = s.units[set][kind].flags, r.kind = (uint32_t)kind, r.enabled = s.units[set][kind].enabled;
            r.unitCount = s.units[set][kind].count;
            r.headerCount = 1, r.pHeaders = &w.unitHeaders[set][kind];
            w.source(&w.unitHeaders[set][kind], Src::Header, (set == 1 ? 2 : 0) + kind);
        }
    // (the draw lists' indirect blocks: one copy, its address the list's kind << 16)
    one_block(scn.drawListLowTree.blocks, w.drawListBlocks[0], tag(kDrawList) | 0ull << 16);
    one_block(scn.drawListOrnament.blocks, w.drawListBlocks[1], tag(kDrawList) | 1ull << 16);
    w.source(&scn.drawListLowTree.blocks, Src::List, 2);
    w.source(&scn.drawListOrnament.blocks, Src::List, 3);
    // (grid record u: placement type u + 4)
    for (int u = 0; u < 6; u++) {
        gsys::FoliageGridRecord& g = scn.grids[u];
        g.loaded = s.grids[u].loaded, g.cellCount = s.grids[u].cells;
        one_block(g.drawList.blocks, w.gridBlocks[u], tag(kIndirect) | (kIndirectGrid + u) << 16);
        w.source(&g.unitPlacement, Src::Header, u + 4);
        w.source(&g.drawList.blocks, Src::List, u + 4);
    }

    // (the mesh objects' lists (hr/foliage.cpp kBufs); leaf group 1's (Undergrowth8) SsboMeshTemp has no hr buffer)
    gsys::FoliageMeshObjects& a = w.objects;
    one_block(a.meshTempUndergrowth4, w.tempBlocks[0], tag(kIndirect) | (kIndirectTemp + 0) << 16);
    one_block(a.meshTempUndergrowth8, w.tempBlocks[1], tag(kIndirect) | (kIndirectTemp + 1) << 16);
    one_block(a.meshTempOrnament, w.tempBlocks[2], tag(kIndirect) | (kIndirectTemp + 2) << 16);
    one_block(a.meshTempLowTree, w.tempBlocks[3], tag(kIndirect) | (kIndirectTemp + 3) << 16);
    one_block(a.turfTemp, w.turfBlock, tag(kIndirect) | kIndirectTurf << 16);
    w.source(&a.stalk, Src::Buf, -1, "SsboMeshPlacement_Stalk");
    w.source(&a.turfTemp, Src::Buf, -1, "TurfTemp");
    w.source(&a.meshTempUndergrowth4, Src::Buf, -1, "LeafTemp");
    w.source(&a.meshTempLowTree, Src::Buf, -1, "LowTreeLeafTemp");
    w.source(&a.meshPlacement1, Src::Buf, -1, "SsboMeshPlacement1");
    w.source(&a.meshPlacement4, Src::Buf, -1, "SsboMeshPlacement4");
    w.source(&a.leaf, Src::Buf, -1, "SsboMeshPlacement_Leaf");
    w.source(&a.blade, Src::Buf, -1, "SsboMeshPlacement_Blade");
    w.source(&a.flower, Src::Buf, -1, "FoliageSsboFlower");
    w.source(&a.placements[0].shootLeafOrnament.block, Src::Buf, -1, "MP_ShootLeaf_Ornament");
    w.source(&a.placements[1].shootLeafOrnament.block, Src::Buf, -1, "MP_ShootLeaf_Ornament_Shadow");
    w.source(&a.placements[0].shootLeafLowTree.block, Src::Buf, -1, "MP_ShootLeaf_LowTree");
    w.source(&a.placements[1].shootLeafLowTree.block, Src::Buf, -1, "MP_ShootLeaf_LowTree_Shadow");
    w.source(&a.placements[0].shootBranchLowTree.block, Src::Buf, -1, "MP_ShootBranch_LowTree");
    w.source(&a.placements[1].shootBranchLowTree.block, Src::Buf, -1, "MP_ShootBranch_LowTree_Shadow");

    // (the depth resources: the occlusion data of the state's slot; [Z0+0x19b8] (the projection-shadow textures'
    // count) is not handed over: 2, so texture 1 is the second (STOPGAP(foliage-proj-count)))
    w.occlusionOwner.depthBuffer.currentSlot = (uint8_t)s.occlusion_index;
    w.occlusionHolder.pOwner = &w.occlusionOwner;
    w.depth.pOcclusionDepth = &w.occlusionHolder;
    w.depth.projectionShadowCount = 2;
    w.depth.pProjectionShadows = w.shadowTextures;
    w.source(&w.depth.GetOcclusionDepthData(), Src::Occlusion);
    w.source(&w.shadowTextures[0].sampler, Src::Projection0);
    w.source(&w.shadowTextures[1].sampler, Src::Projection1);
    // (texture 0: the fluid texture the state hand-over names; texture 1 the height map; the Env block claimed)
    w.fluid.flags = 1;
    w.fluid.pOwner = &w.fluidOwner;
    w.defaults.pTexture = &w.fluidOwner.velocity;
    w.source(&w.fluidOwner.velocity, Src::FluidVelocity);
    w.viewRecord.pTextures[26] = &w.heightMap;
    w.source(&w.heightMap, Src::HeightMap);
    w.env.writeClaimed = 1;
    w.viewRecord.envBlocks.mSize = 1;
    w.viewRecord.envBlocks.mBuffer = &w.env;
    w.source(&w.env.block, Src::Env);
    w.haveQuery = s.gather_item;
}

}  // namespace

bool foliage_plan(const SceneInputs::FoliageStateInputs& s, const Sharcb& sharcb, FoliagePlan& out, std::string& why) {
    out = {};
    auto programs = std::make_unique<Programs>();
    if (!programs->build(sharcb, why)) return false;
    auto world = std::make_unique<World>();
    build(*world, s, *programs);

    Recorder rec;
    rec.programs = programs.get(), rec.world = world.get(), rec.notes = &out.notes, rec.sharcb = &sharcb;
    agl::JobHolder holder;
    holder.commandBuffer.SetBackend(&rec);
    const FoliageSingletons savedSingletons = g_foliage_singletons;
    g_foliage_singletons.system = &world->system;
    g_foliage_singletons.fluid = &world->fluid;
    g_foliage_singletons.defaults = &world->defaults;
    g_foliage_singletons.depth = &world->depth;
    ProgramSink* const savedSink = g_program_sink;
    g_program_sink = &rec;
    Recorder* const savedRecorder = g_recorder;
    g_recorder = &rec;

    gsys::FoliageCullContext& c = world->context;
    // (cull_pass_calls_a: the unified dispatch when C+0x138 bit 8, else the per-kind and grid ones (not run here: hr
    // has no binds for them); then the impostor meshes (0). cull_pass_calls_c: the impostor meshes (1))
    std::vector<FoliagePlan::Dispatch> unified;
    if (c.flags & gsys::FoliageCullFlag::UnifiedDrawList) {
        rec.out = &unified;
        c.DispatchUnifiedDrawList(holder, (c.flags & gsys::FoliageCullFlag::GridInVegetationPass) == 0);
        if (!unified.empty() && unified.back().direct) out.unified_run = true, out.unified = unified.back();
    } else
        out.notes.push_back("C+0x138 bit 8 clear: the per-kind draw-list dispatches (vegetation_draw_list_dispatch), which hr does not run");
    for (uint32_t shadow = 0; shadow < 2; shadow++) {
        rec.out = &out.impostors[shadow];
        c.DispatchImpostorMeshes(holder, world->viewRecord, shadow);
    }
    rec.out = &out.mesh_dispatches;
    c.DispatchMeshPlacement(holder, world->viewRecord);

    g_recorder = savedRecorder;
    g_program_sink = savedSink;
    g_foliage_singletons = savedSingletons;
    return true;
}

}  // namespace hr

// The engine functions libs' foliage code calls (gsys_Foliage.h): the singletons, the binds into the plan's recorder
const gsys::FoliageSystem& gsys::GetFoliageSystem() { HR_STAND_IN(); return *hr::g_foliage_singletons.system; }
const gsys::FoliageFluidTexture& gsys::GetFoliageFluidTexture() { HR_STAND_IN(); return *hr::g_foliage_singletons.fluid; }
const gsys::FoliageDefaultTextures& gsys::GetFoliageDefaultTextures() { HR_STAND_IN(); return *hr::g_foliage_singletons.defaults; }
const gsys::SceneDepthResources& gsys::GetSceneDepthResources() { HR_STAND_IN(); return *hr::g_foliage_singletons.depth; }
const gsys::TiledCacheSettings& gsys::GetTiledCacheSettings() { HR_STAND_IN(); return *hr::g_foliage_singletons.tiled; }

void gsys::BindUniformBlockByName(agl::JobHolder&, const agl::ShaderProgram&, const char* pName, s32, const agl::UniformBlock& block,
                                  s32) {
    if (hr::g_recorder) hr::g_recorder->bind(hr::FoliagePlan::Bind::Kind::Ubo, pName, 0, &block);
}
void gsys::BindStorageBlockByName(agl::JobHolder&, const agl::ShaderProgram&, const char* pName, const agl::ShaderStorageBlock& block,
                                  const char*) {
    if (hr::g_recorder) hr::g_recorder->bind(hr::FoliagePlan::Bind::Kind::Storage, pName, 0, &block);
}
void gsys::BindStorageBlockListByName(agl::JobHolder&, const agl::ShaderProgram&, const char* pName, const StorageBlockList& list,
                                      s32) {
    if (!hr::g_recorder) return;
    if (std::strcmp(pName, "SsboGatherQuery") == 0) return hr::g_recorder->gather_query();
    hr::g_recorder->bind(hr::FoliagePlan::Bind::Kind::Storage, pName, 0, &list);
}
void agl::ShaderProgram::BindTextureSampler(JobHolder&, s32 slot, const TextureSampler& sampler) const { HR_STAND_IN();
    if (hr::g_draw_sink) {
        const TextureData* pData = nullptr;   // (hr/pass_draw_sink.cpp's sampler: the texture data's address first)
        std::memcpy(&pData, &sampler, sizeof pData);
        return hr::g_draw_sink->texture_sampler(slot, pData);
    }
    if (hr::g_recorder) hr::g_recorder->texture((uint32_t)slot, &sampler);
}
bool gsys::FoliageGatherQueryQueue::PushBack(FoliageGatherQuery*) { HR_STAND_IN();
    return true;   // (the readback of the queries is not run here)
}
gsys::FoliageGatherQuery* gsys::FoliageGatherQueryQueue::Pop() { HR_STAND_IN();
    // (the plan's state: whether a gather query is waiting)
    return hr::g_recorder && hr::g_recorder->world->haveQuery ? const_cast<FoliageGatherQuery*>(&hr::g_recorder->world->query) : nullptr;
}
