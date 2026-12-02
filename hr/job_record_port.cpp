// render_job_record per render job on libs (gsys_JobRecord): job_record_port.h.
#include "job_record_port.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <set>
#include <string>
#include <tuple>

#include "cull_shapes_port.h"
#include "foliage_gather_port.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_JobRecord.h"
#include "tera/tera_ShapeDrawer.h"
// (hr takes the draws' state from its own state class; the jobs' command buffers have no native one)
#include "nvn/nvn_StateInert.h"
#include "queue_jobs_port.h"
#include "scene_inputs.h"
#include "view_occluder.h"
#include "port/render/occlusion_gated_draw_types.h"

namespace hr {
namespace pr = port::render;

namespace {

/// A job left out: not handed over, or reaching a hook the adapter does not provide (counted by reason)
struct JobLeft {
    std::string what;
};

[[noreturn]] void unreached(const char* what) { throw JobLeft{std::string("not adapted: ") + what}; }

/// A LOD mesh's stand-in index buffer: the draws name the LOD mesh by it
struct LodTag {
    uint32_t lod = 0;
    uint32_t shift = 0;   // log2 of the index size (LodMesh::indexFormat & 63)
};
/// An fshp of region E2's converted to gsys::LodMesh with stand-in index buffers
struct StandIn {
    gsys::JobShapeFshp f{};
    std::vector<gsys::LodMesh> meshes;
    std::vector<gsys::MeshSubmesh> submeshes;
};

/// draw_occlusion_gated_b 0x800955a0: the instance sets' item drawer [[SI]+0x58] (shape_item_create_b's class)
constexpr uint64_t kInstancedDrawer = 0x800955a0;
/// draw_shape 0x8008f8e0: the item drawer of delegate-drawn shapes
constexpr uint64_t kDrawShape = 0x8008f8e0;
/// the foliage gather class's slots +0x20 / +0x58 (gsys::FoliageGatherDrawer, hr/foliage_gather_port.h)
constexpr uint64_t kFoliageGatherGate = 0x82c03980, kMeshDrawerGather = 0x82c039c0;
/// The job mask render_job_record's table sends to draw_occlusion_gated (g_84c29878[0xa0])
constexpr uint32_t kGatedMask = gsys::JobMask::kSel80 | gsys::JobMask::kSel20;

/// The item's delegate's member object's vtable slot +0x58 ([SI+0x88]: D; this = [D+0x10] + ([D+0x20] >> 1); [[this]+0x58]
/// as draw_shape resolves it), 0: not read
uint64_t delegate_slot58(GuestMemory& m, uint64_t si) {
    auto q = [&](uint64_t a, uint64_t& v) {
        const uint8_t* p = m.at(a, 8);
        if (p) std::memcpy(&v, p, 8);
        return p != nullptr;
    };
    uint64_t D, obj, adj, vt, f;
    if (!q(si + 0x88, D) || !q(D + 0x10, obj) || !obj || !q(D + 0x20, adj) || !q(obj + (uint64_t)((int64_t)adj >> 1), vt) || !q(vt + 0x58, f)) return 0;
    return f;
}

/// The terrain's draw globals during a terrain drawer's gate
const tera::DrawGlobals* g_tera_globals = nullptr;

/// draw_shape's calls at the last run: (pass byte, delegate kind (-1: a gate refused), the function) -> items
std::map<std::tuple<int, int, uint64_t>, size_t> g_ds_tally;
/// mesh_drawer_gather_a's mesh-task draws at the last run, by pass byte
std::map<int, size_t> g_gather_tally;

/// draw_shape's guest memory: its records' segments (record tag 87), then the hand-over's ranges (the item, its resource)
struct DrawShapeMemory final : GuestMemory {
    std::multimap<uint64_t, std::vector<uint8_t>> segs;
    size_t largest = 0;
    const GuestObjects* go = nullptr;
    uint8_t* at(uint64_t a, size_t n) override {
        for (auto it = segs.upper_bound(a); it != segs.begin();) {
            --it;
            if (a - it->first > largest) break;
            if (a + n <= it->first + it->second.size()) return it->second.data() + (a - it->first);
        }
        return const_cast<uint8_t*>(go->find(a, n));   // (read only: draw_shape writes no guest memory)
    }
};

/// The model's block count vfunc +0x1e8 (record tag 49): the image's default reads +0xf4 (libs' default), the
/// helper clone's second default reads +0xc8; hr has no other
struct HostDrawModel final : gsys::JobDrawModel {
    uint64_t blocks_function = 0;
    uint32_t GetBlocksPerView() const override;
};

/// An item's delegate [SI+0x88], read from the job's guest memory: a terrain or foliage drawer runs libs' gate, the
/// rest are noted
struct HostDrawDelegate final : gsys::ShapeDrawFunction {
    struct Outcome {
        uint64_t called = 0, self = 0;
        int kind = -1;   // (JobDraw::delegate_kind)
        std::vector<uint64_t> gather;   // (gsys::FoliageGatherDrawer::Draw's mesh-task draws)
    };
    void invoke(const gsys::ShapeDrawRecord& r) override;
    gsys::ShapeDrawFunction* clone(sead::Heap*) const override { return nullptr; }
    bool isNoDummy() const override { return true; }
};
HostDrawDelegate g_draw_delegate;
HostDrawDelegate::Outcome g_delegate;

/// The item's drawer [[SI]+0x58] (record tag 53): the image's default is libs' DrawOcclusionHelper
struct HostShapeItem final : gsys::JobShapeItem {
    uint64_t drawer = 0;
    void Draw(gsys::JobDrawContext& ctx, uint32_t lod, uint32_t draw_flags) const override;
    uint32_t BindMaterial(gsys::JobDrawContext* ctx) const override;
};

/// The pass's observer (record tag 76: its notify and enabled vfuncs, the image's defaults); its listener the pass's
/// delegate (+0x570 object, +0x578 member function, +0x580 adjust). hr runs none of their own functions (as before:
/// a non-default notify, an enabled test other than the two defaults and the listener's member do nothing)
struct HostObserverListener final : gsys::JobObserverListener {
    void Invoke(const gsys::JobObserverEvent&) const override {}
};
struct HostObserver final : gsys::JobPassObserver {
    uint64_t enabled = 0, no_observer = 0, always_enabled = 0, notify = 0, default_notify = 0;
    bool IsEnabled() const override { return enabled != no_observer && enabled == always_enabled; }
    void Notify(const gsys::JobObserverEvent& e) const override {
        if (notify == default_notify) gsys::JobPassObserver::Notify(e);
    }
};

struct HostRenderPass final : gsys::JobRenderPass {
    void BindStateGroup(gsys::JobDrawContext& ctx, const gsys::JobQueueRecord&, uint32_t group) const override {
        ctx.stateGroup = (int8_t)group;
    }
    void BindStateClass(gsys::JobDrawContext& ctx, const gsys::JobQueueRecord&, uint32_t stateClass) const override {
        ctx.stateClass = (uint8_t)stateClass;
    }
    void RunSpecialisedLoop(uint32_t mask, const gsys::JobQueueRecord* const* records, int32_t count,
                            gsys::JobDrawContext* ctx, uint32_t item_mask, uint32_t unk0c,
                            uint32_t draw_flags) const override;
};

/// The object a key's bound per-shape draw (the image's Delegate1 class, record tag 70's second word) is bound to
/// here: the job mask only asks whether it is bound; hr draws no shape through it
struct BoundShapeDraw {
    void Draw(const gsys::PassShapeDraw&) { unreached("a key's per-shape draw ([K+0x50]'s delegate)"); }
};
BoundShapeDraw g_bound_shape_draw;

/// A guest pass key's words (+0x00..+0x4f, +0x78..): its delegate stays the empty one, its name null
void copy_guest_key(gsys::RenderPassKey& key, const uint8_t* b, size_t size) {
    std::memcpy(static_cast<void*>(&key), b, offsetof(gsys::RenderPassKey, perShapeDraw));
    std::memcpy(static_cast<void*>(key.scissor), b + offsetof(gsys::RenderPassKey, scissor),
                size - offsetof(gsys::RenderPassKey, scissor));
}

struct HostOcclusionQuery final : gsys::JobOcclusionQuery {
    uint32_t BeginGate(agl::JobHolder*, uint8_t) const override;
    void EndGate(agl::JobHolder*, uint8_t) const override;
};

struct ModelHost {
    HostDrawModel dm{};
    std::vector<gsys::ShapeCullEntry> entries;
    std::vector<gsys::JobViewBlockList> blocks;
    std::vector<gsys::JobViewBlockList*> block_ptrs;
    std::vector<uint32_t> bases;   // per view slot: [[m+0x40] + 0x100 v + 0x78] (tag 4)
    std::deque<std::vector<sead::CullBox>> boxes;   // (the entries' world boxes E2 did not read)
    std::vector<uint8_t> dirty;
};

struct ItemHost {
    HostShapeItem si{};
    HostOcclusionQuery occl{};
    gsys::JobShapeResource res{};
    std::vector<uint8_t> entries;
    std::vector<gsys::JobLodDrawList> lists;
    std::vector<gsys::JobViewSubmeshList> views;
    std::deque<std::vector<gsys::SubmeshRun>> guest_runs;
    uint32_t inst = 0;
    uint16_t shape = 0;
    uint64_t guest_item = 0;
    uint64_t guest_model = 0;
};

struct PassHost {
    gsys::JobPass P{};
    std::vector<uint8_t> raw;   // E's 0x5d0 bytes (+0x4c8 polygon offsets, +0x568 observer)
    std::vector<gsys::JobPassView> views;
    std::vector<gsys::JobPassTableEntry> table;
    std::deque<std::vector<uint64_t>> table_items;
    HostRenderPass rp{};
    std::vector<gsys::JobPassViewDesc> pviews;
    std::deque<sead::CameraVolume> volumes;
};

struct Frame {
    std::map<uint64_t, uint64_t> mask_function;   // the key K -> [[K+0x50]+0x10] (record tag 75)
    std::map<uint64_t, uint64_t> item_drawer;     // [SI] -> [[SI]+0x58] (record tag 53)
    std::map<uint64_t, uint64_t> blocks_function; // m -> [[m]+0x1e8] (record tag 49)
    bool have_defaults = false;
    uint64_t default_blocks_function = 0;         // [g_84ca30f8] (tag 58)
    uint64_t default_drawer = 0;                  // [g_84cb5dc0] (tag 54)
    const ViewOccluder* occ = nullptr;
    uint64_t occ_guest = 0;
    std::map<const gsys::ShapeFshpDesc*, std::unique_ptr<StandIn>> stand_ins;
    std::deque<LodTag> tags;
    std::set<const void*> tag_set;
    std::map<std::pair<uint64_t, uint32_t>, std::unique_ptr<ModelHost>> models;
    std::map<std::pair<const gsys::ShapeListItem*, uint32_t>, std::unique_ptr<ItemHost>> items;
    std::map<const gsys::JobShapeItem*, ItemHost*> host_of;
    std::map<uint64_t, std::unique_ptr<PassHost>> passes;
    std::map<uint64_t, std::array<uint64_t, 8>> observers;   // E -> its observer and the defaults (record tag 76)
    std::unique_ptr<DrawShapeMemory> ds_mem;                // draw_shape's inputs (record tag 87; null: none)
    bool have_helper_defaults = false;
    uint64_t helper_blocks_function = 0;          // [g_84ca3468] (record tag 77; its drawer [g_84cb5d50] unused)
};
std::unique_ptr<Frame> g_frame;
std::map<int, JobLayer> g_layers;
std::map<uint32_t, PassCull> g_job_culls;   // (N8: by the engine block's key pass byte << 16 | k << 8 | w21)
std::map<std::tuple<uint64_t, uint64_t, int32_t>, JobLayer> g_probe_jobs;   // (guest queue, guest key, range start)

/// The running job: the layer it records into (null: a job of no hr layer, run and not recorded), the item drawn
struct Current {
    bool on = false;
    JobLayer* layer = nullptr;
    const std::map<const gsys::JobShapeItem*, int>* lods = nullptr;   // the job's records' LOD per item (-1: two LODs)
    JobDraw* draw = nullptr;
    const ItemHost* item = nullptr;
    gsys::JobStateBindContext* sb = nullptr;
    const gsys::JobPassBindState* pb = nullptr;
    bool probe = false;               // (a probe set job)
    const uint8_t* view = nullptr;    // (the job's pass view, 0x480 bytes)
    uint8_t cascade = 0;              // (ctx+0x64: the job context's cascade, JobContext::cascade's low byte)
} g_cur;

gsys::JobStateBindContext state_bind_context(const gsys::JobContext& jc) {
    gsys::JobStateBindContext s{};
    s.unk3a = jc.unk3a, s.polygonOffsetMode = jc.polygonOffsetMode, s.groupBits = jc.groupBits, s.unk60 = jc.unk60;
    s.cascade = (int8_t)jc.cascade, s.channelMask = jc.channelMask;
    s.unk78[0] = jc.unk78[0], s.unk78[1] = jc.unk78[1], s.unk88[0] = jc.unk78[2], s.unk88[1] = jc.unk78[3];
    s.unk98 = jc.unk98, s.passKind = (int32_t)jc.passKind;
    std::memcpy(s.blendColorSource, jc.blendColorSource, 16);
    s.unkB2 = jc.unkB2, s.renderDisabled = jc.renderDisabled, s.unkC8 = jc.unkC8, s.unkD0 = jc.unkD0[0], s.unkD8 = jc.unkD0[1];
    s.depthTest = jc.depthTest, s.depthWrite = jc.depthWrite, s.unkF2 = jc.unkF2, s.stencilTest = jc.stencilTest;
    s.blendTargets = jc.blendTargets;
    std::memcpy(s.blendColor, jc.blendColor, 16);
    s.boundChannelMask = (uint32_t)jc.boundChannelMask, s.stencilRef = jc.stencilRef;
    s.stencilValueMask = (uint32_t)jc.stencilValueMask;
    static_assert(sizeof(gsys::JobBlendTarget) == 6);
    std::memcpy(s.blend, jc.blend, sizeof s.blend);
    std::memcpy(&s.offsetFactor, &jc.offsetFactor, 4), std::memcpy(&s.offsetUnits, &jc.offsetUnits, 4);
    std::memcpy(&s.offsetClamp, &jc.offsetClamp, 4);
    s.depthFunc = jc.depthFunc, s.cullFace = jc.cullFace, s.unk156 = jc.unk156;
    s.stencilFail = jc.stencil[0], s.stencilDepthFail = jc.stencil[1], s.stencilDepthPass = jc.stencil[2], s.stencilFunc = jc.stencil[3];
    s.polygonMode = jc.polygonMode, s.polygonModeLast = jc.polygonModeLast;
    s.polygonOffsetEnables = jc.polygonOffsetEnables, s.depthClamp = jc.depthClamp;
    return s;
}

template <typename T> T rd(const uint8_t* b, size_t off) {
    T v;
    std::memcpy(&v, b + off, sizeof v);
    return v;
}

const StandIn& stand_in(const gsys::ShapeFshpDesc* f) {
    auto& s = g_frame->stand_ins[f];
    if (s) return *s;
    s = std::make_unique<StandIn>();
    s->meshes.resize(f->lodCount);
    for (uint32_t l = 0; l < f->lodCount; l++) {
        gsys::LodMesh& dst = s->meshes[l];
        dst = f->pLodMeshes[l];
        LodTag& t = g_frame->tags.emplace_back();
        const uint64_t tag_idx = g_frame->tags.size();  // 1-based
        t.lod = l, t.shift = static_cast<uint32_t>(dst.indexFormat) & 63;
        g_frame->tag_set.insert(&t);
        dst.pIndexBuffer = reinterpret_cast<const void*>(tag_idx << 32);
    }
    s->f.pLodMeshes = s->meshes.data(), s->f.lodCount = f->lodCount;
    return *s;
}

ModelHost& model_host(const GuestObjects& go, const PortItemObjects& po, uint32_t vs) {
    auto& h = g_frame->models[{po.guest_model, vs}];
    if (h) return *h;
    auto m = std::make_unique<ModelHost>();
    const uint64_t M = po.guest_model;
    std::array<uint8_t, 0x100> mb{};
    if (!go.read(M, mb.data(), mb.size())) throw JobLeft{"not handed over: the model (tag 2)"};
    const auto bf = g_frame->blocks_function.find(M);
    if (bf == g_frame->blocks_function.end()) throw JobLeft{"not handed over: the model's vtable +0x1e8 (record tag 49)"};
    m->dm.blocks_function = bf->second;
    m->dm.unk48 = rd<uint64_t>(mb.data(), 0x48), m->dm.blocksPerView = rd<uint16_t>(mb.data(), 0xf4);
    m->block_ptrs.assign(vs + 1u, nullptr);
    m->bases.assign(vs + 1u, 0);
    m->dm.unkC8 = rd<uint32_t>(mb.data(), 0xc8);
    if (const uint64_t MV = rd<uint64_t>(mb.data(), 0x40)) {
        uint64_t X = 0;
        if (!go.read(MV + 0x100ull * vs + 0x68, &X, 8) || !go.read(MV + 0x100ull * vs + 0x78, &m->bases[vs], 4))
            throw JobLeft{"not handed over: the model's LOD blocks [m+0x40] 0x100 per view (tag 4)"};
        if (X) {
            std::array<uint8_t, 0x58> xb{};
            if (!go.read(X, xb.data(), xb.size())) throw JobLeft{"not handed over: a view's block list (tag 74)"};
            gsys::JobViewBlockList& b = m->blocks.emplace_back();
            b.unk0c = rd<uint16_t>(xb.data(), 0x0c), b.unk0f = xb[0x0f], b.dirtyCount = rd<uint32_t>(xb.data(), 0x18);
            b.buffer = rd<uint64_t>(xb.data(), 0x50);
            m->dirty.assign(std::max<uint32_t>(b.dirtyCount, 1u), 0);
            b.pDirty = m->dirty.data();
            m->block_ptrs[vs] = &b;
        }
    }
    m->dm.ppViewBlockLists = m->block_ptrs.data();
    m->dm.pViewBlockBases = m->bases.data();
    m->entries.resize(po.entry_count);
    for (size_t k = 0; k < po.entry_count; k++) {
        const gsys::ShapeCullEntry& src = po.entries[k];
        gsys::ShapeCullEntry& dst = m->entries[k];
        dst = src;
        if (!src.pWorldBoxes && src.pFshp && src.pFshp->pLodMeshes) {
            size_t nb = 0;
            for (uint32_t l = 0; l < src.pFshp->lodCount; l++) {
                if (!src.pFshp->pLodMeshes[l].pSubmeshes) throw JobLeft{"not handed over: an fshp's LOD mesh submeshes (tag 56)"};
                nb += src.pFshp->pLodMeshes[l].submeshCount;
            }
            uint64_t WB = 0, EN = 0;
            go.read(M + 0x100, &EN, 8);
            std::vector<sead::CullBox>& bx = m->boxes.emplace_back(nb);
            if (!EN || !go.read(EN + 0x70ull * k + 0x40, &WB, 8)) throw JobLeft{"not handed over: a shape entry [m+0x100] + 0x70 e (tag 13)"};
            if (WB) {
                if (nb && !go.read(WB, bx.data(), 0x20ull * nb)) throw JobLeft{"not handed over: a shape entry's world boxes [E+0x40] (tag 56)"};
                dst.pWorldBoxes = bx.data();
            }
        }
    }
    m->dm.pShapeEntries = m->entries.data();
    h = std::move(m);
    return *h;
}

const gsys::JobShapeItem* item_host(const GuestObjects& go, const gsys::ShapeListItem* li, uint32_t vs) {
    auto& h = g_frame->items[{li, vs}];
    if (h) return &h->si;
    PortItemObjects po;
    if (!li || !cull_port_item(li, po)) throw JobLeft{"not adapted: a record's item not region E2's on the port"};
    auto ih = std::make_unique<ItemHost>();
    std::array<uint8_t, 0x90> b{};
    if (!go.read(po.guest_item, b.data(), b.size())) throw JobLeft{"not handed over: a shape item (tag 12)"};
    const auto dr = g_frame->item_drawer.find(rd<uint64_t>(b.data(), 0));
    if (dr == g_frame->item_drawer.end()) throw JobLeft{"not handed over: a shape item's drawer [[SI]+0x58] (record tag 53)"};
    HostShapeItem& si = ih->si;
    si.drawer = dr->second;
    si.pModel = &model_host(go, po, vs).dm;
    si.shapeIndex = rd<uint16_t>(b.data(), 0x18), si.lodLimitBits = rd<uint16_t>(b.data(), 0x1e);
    std::memcpy(si.passSlot, &b[0x2c], sizeof si.passSlot), std::memcpy(si.slotEntry, &b[0x3b], sizeof si.slotEntry);
    si.pathFlags = rd<uint32_t>(b.data(), 0x54), si.instanceCount = rd<uint16_t>(b.data(), 0x5c), si.entryStride = b[0x5f];
    int n_e = 0;
    for (int8_t e : si.slotEntry) n_e = std::max(n_e, e + 1);
    if (n_e > 0 && si.entryStride) {
        const size_t n = (size_t)si.entryStride * (size_t)n_e;
        const uint8_t* eb = go.find(rd<uint64_t>(b.data(), 0x60), n, GuestTag::kItemEntries);
        if (!eb) throw JobLeft{"not handed over: a shape item's program entries [SI+0x60] (tag 73)"};
        ih->entries.assign(eb, eb + n);
        si.pEntries = ih->entries.data();
    }
    const uint64_t SL = rd<uint64_t>(b.data(), 0x68);
    gsys::JobShapeResource& r = ih->res;
    if (!SL || !go.read(SL, &r, sizeof(r))) throw JobLeft{"not handed over: a shape item's resource [SI+0x68] (tag 21)"};
    const uint32_t nl = std::max<uint32_t>(r.lodCount, 1u);
    const uint64_t LL = reinterpret_cast<uint64_t>(r.pLodDrawLists);
    ih->lists.resize(nl);
    for (uint32_t l = 0; l < nl; l++) {
        const uint8_t* lb = go.find(LL + 0x270ull * l, 0x270, GuestTag::kLodList);
        if (!lb) throw JobLeft{"not handed over: a shape's LOD lists [[SI+0x68]+0x638] 0x270 per LOD (tag 23)"};
        ih->lists[l].commandList = rd<uint64_t>(lb, 0x50), ih->lists[l].flags = lb[0x58], ih->lists[l].triangleCount = rd<int32_t>(lb, 0x268);
    }
    r.pLodDrawLists = ih->lists.data();
    r.pFshp = nullptr;
    if (li->pSlots && li->pSlots->pFshp) r.pFshp = &stand_in(li->pSlots->pFshp).f;
    else if (r.meshKind == gsys::JobMeshKind::kIndexed) throw JobLeft{"not handed over: a shape item's fshp [[SI+0x68]+8] (region E2's)"};
    si.pShape = &r;
    si.pDrawFunction = &g_draw_delegate;
    si.pBindingQueryArg = reinterpret_cast<const void*>(rd<uint64_t>(b.data(), 0x70));
    si.pOcclusionQuery = rd<uint64_t>(b.data(), 0x80) ? &ih->occl : nullptr;
    if (const uint64_t RU = rd<uint64_t>(b.data(), 0x78); RU && !li->pSubmeshRuns) {
        ih->views.resize(vs + 1u);
        for (uint32_t w = 0; w <= vs; w++) {
            gsys::JobViewSubmeshList& v = ih->views[w];
            uint8_t lod = 0;
            uint64_t RA = 0, second = 0;
            if (!go.read(RU + 0x18ull * w + 0x10, &lod, 1, GuestTag::kItemRuns) || !go.read(RU + 0x18ull * w, &RA, 8, GuestTag::kItemRuns) ||
                !go.read(RU + 0x18ull * w + 8, &second, 8, GuestTag::kItemRuns))
                throw JobLeft{"not handed over: a shape item's run list [SI+0x78] (tag 22)"};
            if (second) throw JobLeft{"not adapted: a shape item's second run list [L+8]"};
            v.lod = (int8_t)lod;
            if (lod == gsys::ItemSubmeshRuns::kCulledLod || !RA) continue;
            std::vector<gsys::SubmeshRun>& rs = ih->guest_runs.emplace_back();
            for (uint32_t k = 0; k <= 4096; k++) {
                gsys::SubmeshRun run{};
                if (!go.read(RA + 6ull * k, &run, 6, GuestTag::kItemRuns)) throw JobLeft{"not handed over: a shape item's runs [L+0] (tag 22)"};
                rs.push_back(run);
                if (run.count == 0) break;
            }
            v.pRuns = rs.data();
        }
        si.pViewLists = ih->views.data();
    } else if (RU) {
        ih->views.resize(po.view_count);
        for (uint32_t w = 0; w < po.view_count; w++) {
            const gsys::ItemSubmeshRuns& x = li->pSubmeshRuns[w];
            gsys::JobViewSubmeshList& v = ih->views[w];
            uint64_t second = 0;
            if (!go.read(RU + 0x18ull * w + 8, &second, 8)) throw JobLeft{"not handed over: a shape item's run lists [SI+0x78] (tag 22)"};
            v.lod = (int8_t)x.lod;
            v.pRuns = x.pRuns;
            if (second) throw JobLeft{"not adapted: a shape item's second run list [L+8]"};
            if (!x.pRuns && x.lod != gsys::ItemSubmeshRuns::kCulledLod && (si.pathFlags & gsys::SubmeshPathFlag::kViewList))
                throw JobLeft{"not handed over: a view run list region E2 did not rebuild (the guest's [L+0])"};
        }
        if ((si.pathFlags & gsys::SubmeshPathFlag::kViewList) && vs >= po.view_count) throw JobLeft{"not handed over: an item's run list of the job's view slot"};
        si.pViewLists = ih->views.data();
    }
    ih->inst = po.inst, ih->shape = li->entryIndex, ih->guest_item = po.guest_item, ih->guest_model = po.guest_model;
    g_frame->host_of[&ih->si] = ih.get();
    h = std::move(ih);
    return &h->si;
}

PassHost& pass_host(const GuestObjects& go, uint64_t E) {
    auto& h = g_frame->passes[E];
    if (h) return *h;
    auto p = std::make_unique<PassHost>();
    const uint8_t* eb = go.find(E, sizeof(gsys::JobPass), GuestTag::kViewPassesObj);
    if (!eb) throw JobLeft{"not handed over: the view element E 0x5d0 (tag 71)"};
    std::memcpy(&p->P, eb, sizeof(gsys::JobPass));
    {
        const uint8_t* all = go.find(E, 0x5d0, GuestTag::kViewPassesObj);
        if (!all) throw JobLeft{"not handed over: the view element E 0x5d0 (tag 71)"};
        p->raw.assign(all, all + 0x5d0);
    }
    const uint32_t nv = p->P.viewCount;
    const uint8_t* vb = nv ? go.find(rd<uint64_t>(eb, 0x18), 0x480ull * nv, GuestTag::kViewPassesObj) : nullptr;
    if (nv && !vb) throw JobLeft{"not handed over: E's views [E+0x18] 0x480 each (tag 71)"};
    p->views.resize(std::max<uint32_t>(nv, 1u));
    if (nv) std::memcpy(p->views.data(), vb, 0x480ull * nv);
    p->P.pViews = p->views.data();
    const uint32_t nt = p->P.tableCount;
    p->P.pTable = nullptr;
    if (nt) {
        const uint8_t* tb = go.find(rd<uint64_t>(eb, 0x450), 0x18ull * nt, GuestTag::kViewPassesObj);
        if (!tb) throw JobLeft{"not handed over: E's table [E+0x450] (tag 71)"};
        p->table.resize(nt);
        std::memcpy(p->table.data(), tb, 0x18ull * nt);
        for (uint32_t i = 0; i < nt; i++) {
            gsys::JobPassTableEntry& e = p->table[i];
            std::vector<uint64_t>& items = p->table_items.emplace_back(std::max<uint32_t>(e.count, 1u), 0);
            const uint64_t IA = rd<uint64_t>(tb + 0x18ull * i, 8);
            if (e.count && !go.read(IA, items.data(), 8ull * e.count, GuestTag::kViewPassesObj)) throw JobLeft{"not handed over: E's table items (tag 71)"};
            e.pItems = items.data();
        }
        p->P.pTable = p->table.data();
    }
    gsys::JobRenderPass& rp = p->rp;
    rp.viewSlot = p->P.viewSlot, rp.unk09 = p->P.modeSelect, rp.queueFlags = p->P.queueFlags, rp.mainViewIndex = (int8_t)p->P.unk0b;
    rp.flags = p->P.flags, rp.firstView = (int8_t)eb[0x0e], rp.viewCount = nv;
    rp.lineWidth = rd<float>(eb, 0x560), rp.pointSize = rd<float>(eb, 0x564);
    p->pviews.resize(std::max<uint32_t>(nv, 1u));
    for (uint32_t i = 0; i < nv; i++) {
        const uint8_t* v = vb + 0x480ull * i;
        gsys::JobPassViewDesc& pv = p->pviews[i];
        const uint64_t O = rd<uint64_t>(v, 0x2d0);
        pv.pOccluder = O && g_frame->occ && O == g_frame->occ_guest ? &g_frame->occ->occ : nullptr;
        pv.occluderIndexThreshold = rd<int32_t>(v, 0x2e8), pv.flags = v[0x46a];
        sead::CameraVolume& cv = p->volumes.emplace_back();
        std::memcpy(&cv.min, v + 0x2f0, 16), std::memcpy(&cv.max, v + 0x300, 16);
        for (int k = 0; k < 6; k++) std::memcpy(&cv.planes[k].normal, v + 0x310 + 0x20 * k, 16), std::memcpy(&cv.planes[k].d, v + 0x320 + 0x20 * k, 4);
        cv.planeCount = rd<int32_t>(v, 0x3d0), cv.testBox = rd<uint32_t>(v, 0x3d4);
        pv.pCullVolume = &cv;
    }
    rp.pViews = p->pviews.data();
    h = std::move(p);
    return *h;
}

int hr_layer(const QueuePortJob& j) {
    if (j.view < 0 || j.pass_index < 0 || !j.pipeline || j.pipeline->pQueueSets[j.view].viewBlockIndex != 0) return INT32_MIN;
    switch (j.pass_index) {
    case 5: case 6: return SceneInputs::kPassCullDepth;
    case 0x14: case 0x15: case 0x16: case 0x17: case 0x19: case 0x1a: return SceneInputs::kPassCullColour;
    case 1: case 2: case 3: case 4: return j.pass_index - 1;
    default: return INT32_MIN;
    }
}

struct Tally {
    size_t jobs = 0, run = 0, records = 0, drawn = 0, self = 0, other_lod = 0;
    std::map<uint32_t, size_t> masks;
    std::map<int, std::map<uint32_t, size_t>> masks_by_pass;
    int pass = -1;
    std::map<std::string, size_t> left;
};

uint32_t on_material_bind(void*, gsys::JobDrawContext* ctx, const gsys::JobShapeItem* item) {
    if (!g_cur.lods) unreached("draw_material_bind outside the record loop");
    const auto h = g_frame->host_of.find(item);
    if (h == g_frame->host_of.end()) unreached("draw_material_bind of an item the adapter did not build");
    g_cur.item = h->second, g_cur.draw = nullptr;
    if (!gsys::SelectMaterialBindEntry(*ctx, *item)) return 0;
    if (g_cur.layer) {
        JobDraw& d = g_cur.layer->drawn[h->second->inst][h->second->shape];
        const auto l = g_cur.lods->find(item);
        if (l == g_cur.lods->end() || l->second < 0) unreached("an item of two LODs in one job");
        if (d.lod >= 0 && d.lod != l->second) unreached("an item drawn at two LODs in one layer");
        d.lod = l->second;
        g_cur.draw = &d;
    }
    return 1;
}

void on_call_list(const uint64_t* list) {
    if (!g_cur.item) unreached("command_call_list outside an item's draw");
    const auto* p = reinterpret_cast<const uint8_t*>(list) - offsetof(gsys::JobLodDrawList, commandList);
    const auto* base = reinterpret_cast<const uint8_t*>(g_cur.item->lists.data());
    if (p < base || p >= base + sizeof(gsys::JobLodDrawList) * g_cur.item->lists.size() || (p - base) % sizeof(gsys::JobLodDrawList))
        unreached("command_call_list of another list than the item's LOD lists");
    if (g_cur.draw) {
        if ((int)((p - base) / sizeof(gsys::JobLodDrawList)) != g_cur.draw->lod) g_cur.draw->other_lod_runs++;
        else g_cur.draw->whole = true;
    }
}

void on_draw_mesh_tasks(uint32_t, uint32_t) {
    if (!g_cur.item) unreached("command_draw_mesh_tasks outside an item's draw");
    if (g_cur.draw) g_cur.draw->whole = true;
}

void on_draw_indexed(uint64_t indexBufferAddress, int32_t indexCount) {
    const uint64_t tag_idx = indexBufferAddress >> 32;
    const uint32_t firstOffset = static_cast<uint32_t>(indexBufferAddress & 0xffffffffu);
    if (tag_idx == 0 || tag_idx > g_frame->tags.size()) unreached("a LOD mesh draw of another index buffer");
    if (!g_cur.item) unreached("an index draw without a LOD mesh's index buffer");
    const LodTag& tag = g_frame->tags[tag_idx - 1];
    if (g_cur.draw) {
        if ((int)tag.lod != g_cur.draw->lod) g_cur.draw->other_lod_runs++;
        else g_cur.draw->runs.emplace_back(firstOffset >> tag.shift, (uint32_t)indexCount);
    }
}

struct JobCmdBackend final : nn::gfx::CommandBufferBackend {
    void BindBlendState(void*, const nn::gfx::BlendTargetState*) override {}
    void BindChannelMaskState(void*, const void*) override {}
    void BindColorState(void*, const void*) override {}
    void SetBlendColor(void*, const float[4]) override {}
    void BindDepthStencilState(void*, const void*) override {}
    void SetStencilValueMask(void*, uint32_t, uint32_t) override {}
    void SetStencilMask(void*, uint32_t, uint32_t) override {}
    void SetStencilRef(void*, uint32_t, uint32_t) override {}
    void SetDepthBounds(void*, bool, float, float) override {}
    void BindPolygonState(void*, const void*) override {}
    void SetPolygonOffsetClamp(void*, float, float, float) override {}
    void BindMultisampleState(void*, const void*) override {}
    void SetSampleMask(void*, uint32_t) override {}
    void SetDepthClamp(void*, bool) override {}
    void SetRasterizerDiscard(void*, bool) override {}
    void SetConservativeRasterEnable(void*, bool) override {}
    void BindProgram(void*, const void*, uint32_t) override {}
    void BindVertexAttribState(void*, int32_t, const void*) override {}
    void BindVertexStreamState(void*, int32_t, const void*) override {}
    void BindVertexBuffer(void*, int32_t, uint64_t, size_t) override {}
    void BindUniformBuffer(void*, uint32_t, int32_t, uint64_t, size_t) override {}
    void BindStorageBuffer(void*, uint32_t, int32_t, uint64_t, size_t) override {}
    uint64_t GetTextureHandle(void*, uint32_t, uint32_t) override { return 0; }
    void BindTexture(void*, uint32_t, int32_t, uint64_t) override {}
    void DrawElementsInstanced(void*, uint32_t, uint32_t, uint64_t indexBufferAddress, int32_t indexCount, int32_t,
                               int32_t, int32_t) override {
        on_draw_indexed(indexBufferAddress, indexCount);
    }
    void CallCommands(void*, const uint64_t* pList) override { on_call_list(pList); }
    void DrawMeshTasks(void*, uint32_t first, uint32_t count) override { on_draw_mesh_tasks(first, count); }
};

/// The drawer functions draw_shape's delegates name: each class's gate (libs' DrawShape), and the member delegates'
/// invokes of the two classes
constexpr uint64_t kTeraShapeGate = 0x83ac90d0, kFoliageShapeGate = 0x82c01120;
constexpr uint64_t kTeraInvokeSlot = 0x84cd9190, kFoliageInvoke = 0x82c015e0;
constexpr uint64_t kDrawableDefault = 0x84ca3020;   // the image word of FoliageMeshDrawer::IsDrawable's address

struct HostFoliageDrawer final : gsys::FoliageMeshDrawer {
    uint64_t self = 0, gate = 0, draw = 0;
    gsys::JobDrawContext* ctx = nullptr;
    bool IsDrawable() const override {
        GuestMemory& m = *g_frame->ds_mem;
        uint64_t fallback = 0;
        if (const uint8_t* p = m.at(kDrawableDefault, 8)) std::memcpy(&fallback, p, 8);
        if (gate == fallback) return gsys::FoliageMeshDrawer::IsDrawable();
        if (gate == kFoliageGatherGate) return foliage_gather_gate(m, self) != 0;
        g_delegate.called = gate, g_delegate.kind = 5;
        return false;
    }
    void Draw(const gsys::MeshDrawRecord&, uint32_t view) const override {
        g_delegate.called = draw, g_delegate.kind = 2;
        std::string why;
        if (draw == kMeshDrawerGather && !foliage_gather_draw(*g_frame->ds_mem, self, *ctx, g_cur.cascade, view, g_delegate.gather, why))
            unreached(why.c_str());
    }
};

struct HostTeraDrawer final : tera::ShapeDrawer {
    uint64_t self = 0, draw = 0;
    void Draw(int32_t, const gsys::ShapeDrawRecord&) override { g_delegate.called = draw, g_delegate.kind = 1, g_delegate.self = self; }
};

/// The bytes of a guest field the drawers' gates read
template <class T> T ds_read(uint64_t a) {
    T v{};
    const uint8_t* p = g_frame->ds_mem->at(a, sizeof v);
    if (!p) unreached("a draw_shape input the hand-over does not hold");
    std::memcpy(&v, p, sizeof v);
    return v;
}

void run_tera_drawer(uint64_t self, const gsys::ShapeDrawRecord& r) {
    // (the fields the gate reads, each only when the engine reads it: the parts not handed over stay zero)
    const uint64_t G = ds_read<uint64_t>(0x84eb0cf8), config_at = ds_read<uint64_t>(G + 0x68);
    auto globals = std::make_unique<tera::DrawGlobals>();
    auto config = std::make_unique<tera::GraphicsConfig>();
    auto scene = std::make_unique<tera::Scene>();
    const uint32_t count = ds_read<uint32_t>(config_at + 0x150), slot = r.pContext->viewSlot;
    const uint32_t used = slot < count ? slot : 0;
    std::vector<tera::ViewSlotEntry> slots(used + 1);
    slots[used].view = ds_read<int8_t>(ds_read<uint64_t>(config_at + 0x158) + 2ull * used);
    config->view_slot_count = count, config->view_slots = slots.data();
    globals->config = config.get();
    globals->flags = ds_read<uint32_t>(G + 0xaa8), globals->draw_off = ds_read<uint32_t>(G + 0x200);
    HostTeraDrawer d;
    d.self = self, d.scene = scene.get();
    std::vector<tera::DrawViewEntry> views;
    const int view = slots[used].view;
    const uint32_t need = tera::ShapeDrawer::kDrawFlags;
    if (view != -1 && (globals->flags & need) == need && globals->draw_off == 0) {
        const uint64_t T = ds_read<uint64_t>(self + 0x18);
        scene->flags = ds_read<uint32_t>(T);
        if ((scene->flags & need) == need) {
            const uint32_t n = ds_read<uint32_t>(T + 0x1e28), k = (uint32_t)view < n ? (uint32_t)view : 0;
            views.resize(k + 1);
            views[k].visible = ds_read<uint8_t>(ds_read<uint64_t>(T + 0x1e30) + 0xf8ull * k + 0xc6);
            scene->views.setBuffer(static_cast<int32_t>(n), views.data());
            const uint64_t vt = ds_read<uint64_t>(self);
            d.draw = ds_read<uint64_t>(vt + 0x30);
        }
    }
    g_tera_globals = globals.get();
    d.DrawShape(r);
    g_tera_globals = nullptr;
}

void HostDrawDelegate::invoke(const gsys::ShapeDrawRecord& r) {
    const uint64_t si = g_frame->host_of.find(r.pItem)->second->guest_item;
    const uint64_t D = ds_read<uint64_t>(si + 0x88), inv = ds_read<uint64_t>(ds_read<uint64_t>(D + 8));
    const bool tera_member = inv == ds_read<uint64_t>(kTeraInvokeSlot);
    if (!tera_member && inv != kFoliageInvoke) {
        g_delegate.called = inv, g_delegate.kind = 4;
        return;
    }
    const uint64_t obj = ds_read<uint64_t>(D + 0x10);
    if (obj == 0) return;
    uint64_t fn = ds_read<uint64_t>(D + 0x18);
    const uint64_t adjust = ds_read<uint64_t>(D + 0x20);
    if (fn == 0 && (adjust & 1) == 0) return;
    const uint64_t self = obj + (uint64_t)((int64_t)adjust >> 1);
    if (adjust & 1) fn = ds_read<uint64_t>(ds_read<uint64_t>(self) + fn);
    if (tera_member && fn == kTeraShapeGate) return run_tera_drawer(self, r);
    if (tera_member || fn != kFoliageShapeGate) {
        g_delegate.called = fn, g_delegate.kind = 3;
        return;
    }
    const uint64_t vt = ds_read<uint64_t>(self);
    HostFoliageDrawer d;
    d.self = self, d.ctx = r.pContext, d.gate = ds_read<uint64_t>(vt + 0x20);
    if (const uint8_t* p = g_frame->ds_mem->at(vt + 0x58, 8)) std::memcpy(&d.draw, p, 8);
    foliage_mesh_drawer_shape(*g_frame->ds_mem, d, self, si, r);
}

void on_item_draw_self(void*, const gsys::JobShapeItem* item, gsys::JobDrawContext* ctx, uint32_t lod, uint32_t draw_flags) {
    const auto h = g_frame->host_of.find(item);
    if (h == g_frame->host_of.end()) unreached("item_draw_self of an item the adapter did not build");
    if (static_cast<const HostShapeItem*>(item)->drawer == kDrawShape) {
        if (!g_frame->ds_mem) unreached("draw_shape's inputs (record tag 87)");
        g_delegate = HostDrawDelegate::Outcome{};
        gsys::DrawShapeByItem(*item, *ctx, lod, draw_flags);
        const HostDrawDelegate::Outcome& dh = g_delegate;
        g_ds_tally[{ctx->passByte, dh.kind, dh.called}]++;
        if (g_cur.layer) {
            const uint64_t drawer = delegate_slot58(*g_frame->ds_mem, h->second->guest_item);
            if (drawer == kMeshDrawerGather) g_cur.layer->foliage_draws[drawer] += dh.kind == 2 ? (uint32_t)dh.gather.size() : 0;
            if (dh.kind == 5) g_cur.layer->foliage_unported[dh.called]++;
        }
        if (dh.kind == 2 && dh.called == kMeshDrawerGather) g_gather_tally[ctx->passByte] += dh.gather.size();
        if (g_cur.draw) {
            if (dh.kind < 0) g_cur.layer->drawn[h->second->inst].erase(h->second->shape);
            else {
                g_cur.draw->delegate = dh.called, g_cur.draw->delegate_kind = dh.kind;
                g_cur.draw->mesh_tasks = dh.gather;
                if (dh.kind == 1)
                    if (const uint8_t* t = g_frame->ds_mem->at(dh.self + 0x18, 8)) std::memcpy(&g_cur.draw->delegate_scene, t, 8);
            }
        }
        g_cur.draw = nullptr, g_cur.item = nullptr;
        return;
    }
    if (!g_cur.layer) return;
    JobDraw& d = g_cur.layer->drawn[h->second->inst][h->second->shape];
    const uint64_t drawer = static_cast<const HostShapeItem*>(item)->drawer;
    d.self = true, d.lod = (int)lod, d.drawer = drawer;
    if (g_cur.probe && drawer == kInstancedDrawer) {
        std::string why;
        if (!cull_port_set_draw(h->second->guest_model, h->second->guest_item, *ctx, lod, draw_flags, g_cur.view, d.set_drawn, why))
            unreached(("the instanced drawer in a probe set job: " + why).c_str());
    }
}

uint32_t HostDrawModel::GetBlocksPerView() const {
    if (blocks_function == g_frame->default_blocks_function) return gsys::JobDrawModel::GetBlocksPerView();
    if (blocks_function == g_frame->helper_blocks_function && g_frame->have_helper_defaults) return unkC8;
    unreached("model_blocks_per_view (a model's own block count [[M]+0x1e8])");
}

void HostShapeItem::Draw(gsys::JobDrawContext& ctx, uint32_t lod, uint32_t draw_flags) const {
    if (drawer == g_frame->default_drawer) return gsys::JobShapeItem::Draw(ctx, lod, draw_flags);
    on_item_draw_self(nullptr, this, &ctx, lod, draw_flags);
}

uint32_t HostShapeItem::BindMaterial(gsys::JobDrawContext* ctx) const {
    return on_material_bind(nullptr, ctx, this);
}

uint32_t HostOcclusionQuery::BeginGate(agl::JobHolder*, uint8_t) const {
    unreached("occl_gating_a (the occlusion gate A)");
}

void HostOcclusionQuery::EndGate(agl::JobHolder*, uint8_t) const {
    unreached("occl_gating_c (the stored list's count)");
}

void HostRenderPass::RunSpecialisedLoop(uint32_t mask, const gsys::JobQueueRecord* const* records, int32_t count,
                                        gsys::JobDrawContext* ctx, uint32_t item_mask, uint32_t,
                                        uint32_t draw_flags) const {
    if (mask == kGatedMask) {
        gsys::RunGatedRecordLoop(*ctx, records, count, item_mask, draw_flags);
        return;
    }
    if (mask == gsys::JobMask::kSel80) {
        gsys::RunHelperRecordLoop(*ctx, records, count, item_mask, draw_flags);
        return;
    }
    if (mask != 0 || !g_cur.sb) unreached("record_loop_specialised (a clone other than the inline, plain and 0x80 ones)");
    gsys::RunPlainRecordLoop(*ctx, *g_cur.sb, *g_cur.pb, records, count, item_mask, draw_flags);
}

void run_job(const GuestObjects& go, const QueuePortJob& j, JobLayer* layer, Tally& t) {
    struct Active {
        Active() { g_cur = {}, g_cur.on = true; }
        ~Active() { g_cur = {}; }
    } active;
    const gsys::RenderJobEntry& e = *j.entry;
    if (!j.guest_pass || (j.pass_index < 0 && !j.probe) || !j.guest_key) throw JobLeft{"not adapted: a job of no view element's pass entry"};
    if (!e.pQueue) throw JobLeft{"not adapted: a job without a queue"};
    PassHost& ph = pass_host(go, j.guest_pass);
    const auto* kb = reinterpret_cast<const uint8_t*>(e.pKey);
    gsys::RenderPassKey K;
    copy_guest_key(K, kb, sizeof(gsys::RenderPassKey));
    // the delegate's class by its isNoDummy ([[K+0x50]+0x10]): the empty one's or the bound Delegate1's
    const auto mf = g_frame->mask_function.find(j.guest_key);
    if (mf == g_frame->mask_function.end()) throw JobLeft{"not handed over: the key's delegate's isNoDummy [[K+0x50]+0x10] (record tag 75)"};
    if (mf->second == j.mask_functions[1]) K.perShapeDraw.bind(&g_bound_shape_draw, &BoundShapeDraw::Draw);
    else if (mf->second != j.mask_functions[0]) throw JobLeft{"not adapted: a key's per-shape draw of another delegate class"};
    std::array<gsys::ArenaSlot, 3> slots{};
    JobCmdBackend cmd_backend{};
    nn::gfx::CommandBuffer cmd_buf{};
    cmd_buf.SetBackend(&cmd_backend);
    agl::JobHolder holder;
        holder.commandBuffer = cmd_buf;
    gsys::JobContext jc{};
    gsys::JobContextInputs in{};
    in.job = reinterpret_cast<uint64_t>(&holder), in.pSlots = slots.data(), in.coreIndex = 0;
    gsys::SetupJobContext(jc, ph.P, K, in);
    gsys::JobDrawContext ctx{};
    gsys::CopyDrawContextValues(ctx, jc);
    ctx.pPass = &ph.rp, ctx.pJob = &holder;
    ctx.instanceMask = jc.unk0c, ctx.unk4c = jc.rectArea, ctx.pConditionalBlock = nullptr, ctx.conditionalIndex = jc.unkC8;
    if (jc.pOccluder) {
        if (!g_frame->occ || reinterpret_cast<uint64_t>(jc.pOccluder) != g_frame->occ_guest) throw JobLeft{"not handed over: the job's occluder (not view 0's [V+0x818])"};
        ctx.pOccluder = &g_frame->occ->occ;
    }
    std::vector<uint8_t> scratch(std::max<uint32_t>(ctx.scratchSize, 1u));
    ctx.pScratch = scratch.data();
    if (ctx.viewIndex >= ph.pviews.size() || ctx.viewIndex >= ph.rp.viewCount) throw JobLeft{"not adapted: a job's view index past E's views"};
    const gsys::RenderQueue& vq = *e.pQueue;
    std::vector<gsys::JobQueueRecord> recs((size_t)std::max(vq.recordCount, 0));
    std::vector<const gsys::JobQueueRecord*> ptrs(recs.size());
    const int32_t start = e.range.start;
    const int32_t end = e.range.count == gsys::JobQueueRange::kToEnd ? vq.recordCount : start + e.range.count;
    std::map<const gsys::JobShapeItem*, int> lods;
    for (int32_t i = 0; i < vq.recordCount; i++) {
        const gsys::ShapeListRecord& x = *vq.ppRecords[i];
        gsys::JobQueueRecord& q = recs[(size_t)i];
        q.sortKey = x.sortKey, q.passMask = x.mask, q.unk0c = x.subIndex, q.state = x.state;
        if (i >= start && i < end && (x.mask & K.itemMask)) {
            q.pItem = item_host(go, x.pItem, ctx.viewSlot);
            const int lod = x.state >> gsys::RecordState::kLodShift & gsys::RecordState::kLodMask;
            const auto [it, fresh] = lods.emplace(q.pItem, lod);
            if (!fresh && it->second != lod) it->second = -1;
            t.records++;
        }
        ptrs[(size_t)i] = &q;
    }
    gsys::JobDrawQueue q{};
    q.flags = vq.flags, q.ppRecords = ptrs.data(), q.recordCount = vq.recordCount;
    const gsys::JobMaskResult m = gsys::ComputeJobMask(ctx, ph.rp, K, q);
    t.masks[m.mask]++, t.masks_by_pass[j.pass_index][m.mask]++;
    {   // (the job's draw flags and its camera record's cull volume, as mirror_rjr_cull hands them over: 0x40000000 |
        // pass byte << 16 | k << 8 | w21, k the context's view index)
        const uint32_t key = 0x40000000u | (uint32_t)jc.passByte << 16 | (uint32_t)ctx.viewIndex << 8 | (m.mask & 0xffu);
        PassCull& pc = g_job_culls[key];
        pc.w21 = m.mask;
        if (const sead::CameraVolume* cv = ph.pviews[ctx.viewIndex].pCullVolume) pc.volume = *cv;
    }
    gsys::JobStateBindContext sb{};
    gsys::JobPassBindState pb{};
    HostObserver observer{};
    HostObserverListener listener{};
    if (m.mask == 0) {
        const auto o = g_frame->observers.find(j.guest_pass);
        if (o == g_frame->observers.end()) throw JobLeft{"not handed over: the pass's observer (record tag 76)"};
        const std::array<uint64_t, 8>& w = o->second;
        sb = state_bind_context(jc);
        pb.pPolygonOffsets = reinterpret_cast<const gsys::JobPolygonOffset*>(ph.raw.data() + 0x4c8);
        observer.notify = w[1], observer.enabled = w[2];
        observer.no_observer = w[4], observer.always_enabled = w[5], observer.default_notify = w[6];
        // the delegate: an object, and its member function (virtual: bit 0 of the adjust, the vfunc w[3]) other
        // than the image's empty one w[7]
        // (w[3]: the member function the record resolved)
        const uint64_t target = rd<uint64_t>(ph.raw.data(), 0x570);
        const int64_t adjust = rd<int64_t>(ph.raw.data(), 0x580);
        if (target && ((adjust & 1) || w[3]) && w[3] != w[7]) observer.pListener = &listener;
        pb.pObserver = &observer;
        g_cur.sb = &sb, g_cur.pb = &pb;
    }
    if (m.mask == gsys::JobMask::kSel80 && !g_frame->have_helper_defaults)
        throw JobLeft{"not handed over: the 0x80 loop's defaults [g_84ca3468], [g_84cb5d50] (record tag 77)"};
    if (m.mask != gsys::JobMask::kInlineLoop && m.mask != 0 && m.mask != gsys::JobMask::kSel80 && m.mask != kGatedMask) {
        char w[160];
        std::snprintf(w, sizeof w, "not adapted: job mask %#x's record loop (record_loop_specialised: hr runs the inline clone 0x40 only)", m.mask);
        throw JobLeft{w};
    }
    g_cur.layer = layer, g_cur.lods = &lods;
    g_cur.probe = j.probe, g_cur.view = reinterpret_cast<const uint8_t*>(&ph.views[ctx.viewIndex]);
    g_cur.cascade = (uint8_t)jc.cascade;
    gsys::DispatchJobRecords(ctx, K, q, e.range, m);
}

}  // namespace

void job_record_port_run(const GuestObjects& go, const SceneInputs& scene) {
    g_frame = std::make_unique<Frame>();
    g_layers.clear(), g_probe_jobs.clear(), g_job_culls.clear();
    Frame& f = *g_frame;
    for (const GuestObjects::Range* r : go.records(GuestTag::kKeyMaskFn))
        if (r->bytes.size() >= 16) f.mask_function[rd<uint64_t>(r->bytes.data(), 0)] = rd<uint64_t>(r->bytes.data(), 8);
    for (const GuestObjects::Range* r : go.records(GuestTag::kItemClass))
        if (r->bytes.size() >= 56) f.item_drawer[rd<uint64_t>(r->bytes.data(), 0)] = rd<uint64_t>(r->bytes.data(), 48);
    for (const GuestObjects::Range* r : go.records(GuestTag::kModelClass))
        if (r->bytes.size() >= 19 * 8) f.blocks_function[rd<uint64_t>(r->bytes.data(), 0)] = rd<uint64_t>(r->bytes.data(), 32);
    bool have_drawer = false, have_blocks = false;
    for (const GuestObjects::Range* r : go.records(GuestTag::kShapeDefaults))
        if (r->bytes.size() >= 56) f.default_drawer = rd<uint64_t>(r->bytes.data(), 48), have_drawer = true;
    for (const GuestObjects::Range* r : go.records(GuestTag::kBlocksDefaults))
        if (r->bytes.size() >= 32) f.default_blocks_function = rd<uint64_t>(r->bytes.data(), 16), have_blocks = true;
    f.have_defaults = have_drawer && have_blocks;
    for (const GuestObjects::Range* r : go.records(GuestTag::kLoopDefaults))
        if (r->bytes.size() >= 16)
            f.helper_blocks_function = rd<uint64_t>(r->bytes.data(), 0), f.have_helper_defaults = true;
    for (const GuestObjects::Range* r : go.records(GuestTag::kPassObserver))
        if (r->bytes.size() >= 64) {
            std::array<uint64_t, 8> w;
            std::memcpy(w.data(), r->bytes.data(), 64);
            f.observers[w[0]] = w;
        }
    {
        auto dm = std::make_unique<DrawShapeMemory>();
        dm->go = &go;
        for (const GuestObjects::Range* r : go.records(GuestTag::kDrawShape)) {
            const std::vector<uint8_t>& b = r->bytes;
            if (b.size() < 24) continue;
            uint32_t ns;
            std::memcpy(&ns, b.data() + 4, 4);
            size_t o = 24;
            for (uint32_t k = 0; k < ns && o + 16 <= b.size(); k++) {
                uint64_t a;
                uint32_t n;
                std::memcpy(&a, b.data() + o, 8), std::memcpy(&n, b.data() + o + 8, 4);
                if (o + 16 + n > b.size()) break;
                dm->segs.emplace(a, std::vector<uint8_t>(b.begin() + (ptrdiff_t)(o + 16), b.begin() + (ptrdiff_t)(o + 16 + n)));
                dm->largest = std::max<size_t>(dm->largest, n);
                o += 16 + ((size_t(n) + 7) & ~size_t(7));
            }
        }
        if (!dm->segs.empty()) f.ds_mem = std::move(dm);
    }
    f.occ_guest = cull_port_main_occluder();
    f.occ = f.occ_guest ? scene.engine_occluder() : nullptr;
    Tally t;
    g_ds_tally.clear(), g_gather_tally.clear();
    std::map<std::pair<int, int>, std::map<int, size_t>> by_pass;
    for (const QueuePortJob& j : queue_port_jobs()) {
        t.jobs++;
        by_pass[{j.view >= 0 && j.pipeline ? (int)j.pipeline->pQueueSets[j.view].viewBlockIndex : -1, j.pass_index}][j.queue]++;
        const int hl = hr_layer(j);
        JobLayer* layer = hl != INT32_MIN ? &g_layers[hl] : nullptr;
        if (j.probe) layer = &g_probe_jobs[{j.guest_queue, j.guest_key, j.entry->range.start}];
        if (layer) layer->jobs++;
        try {
            if (!f.have_defaults) throw JobLeft{"not handed over: the record loop's defaults [g_84ca30f8] (record tag 58), [g_84cb5dc0] (tag 54)"};
            run_job(go, j, layer, t);
            t.run++;
        } catch (const JobLeft& e) {
            t.left[e.what]++;
            if (layer) layer->failed++;
        }
    }
    std::string w;
    for (auto& [k, L] : g_probe_jobs) {
        L.covered = L.jobs && !L.failed;
        size_t n = 0;
        for (const auto& [i, sh] : L.drawn) n += sh.size();
        char b[160];
        std::snprintf(b, sizeof b, "queue %#llx key %#llx start %d: %s, %zu items drawn; ", (unsigned long long)std::get<0>(k),
                      (unsigned long long)std::get<1>(k), std::get<2>(k), L.covered ? "ran" : "left out", n);
        w += b;
    }
    if (!w.empty()) std::fprintf(stderr, "hr: render jobs of the probe set: %s\n", w.c_str());
    w.clear();
    for (auto& [l, L] : g_layers) {
        L.covered = L.jobs && !L.failed;
        size_t n = 0;
        for (const auto& [i, s] : L.drawn) n += s.size();
        for (const auto& [i, s] : L.drawn)
            for (const auto& [k, d] : s) t.self += d.self, t.other_lod += d.other_lod_runs;
        t.drawn += n;
        w += "layer " + std::to_string(l) + ": " + std::to_string(L.jobs) + " jobs, " + std::to_string(L.failed) + " left, " + std::to_string(n) +
             " items drawn" + (L.covered ? " (covered)" : "");
        for (const auto& [fn, c] : L.foliage_draws) {
            char b[64];
            std::snprintf(b, sizeof b, ", foliage drawer %#llx: %u draws", (unsigned long long)fn, c);
            w += b;
        }
        if (!L.foliage_unported.empty()) w += ", " + std::to_string(L.foliage_unported.size()) + " unported foliage checks";
        w += "; ";
    }
    std::string ms;
    for (const auto& [p, mc] : t.masks_by_pass) {
        ms += "pass " + std::to_string(p) + ":";
        for (const auto& [m, c] : mc) {
            char b[48];
            std::snprintf(b, sizeof b, " %zu x %#x", c, m);
            ms += b;
        }
        ms += "; ";
    }
    std::fprintf(stderr, "hr: render jobs (render_job_record) on the port at present %lld: %zu jobs, %zu run, %zu records reached, %zu item draws "
                 "(%zu self-drawn, %zu runs of another LOD); masks: %s\n",
                 go.present, t.jobs, t.run, t.records, t.drawn, t.self, t.other_lod, ms.c_str());
    std::fprintf(stderr, "hr: render jobs by hr layer: %s\n", w.c_str());
    w.clear();
    for (const auto& [vp, qs] : by_pass) {
        w += "view " + std::to_string(vp.first) + " pass " + std::to_string(vp.second) + ":";
        for (const auto& [qi, n] : qs) w += " q" + std::to_string(qi) + " x" + std::to_string(n);
        w += "; ";
    }
    std::fprintf(stderr, "hr: render jobs by view and pass entry: %s\n", w.c_str());
    w.clear();
    for (const auto& [k, c] : t.left) w += std::to_string(c) + " " + k + "; ";
    if (!w.empty()) std::fprintf(stderr, "hr: render jobs left out: %s\n", w.c_str());
    w.clear();
    for (const auto& [k, c] : g_ds_tally) {
        char b[96];
        std::snprintf(b, sizeof b, "pass %d kind %d %#llx x%zu; ", std::get<0>(k), std::get<1>(k), (unsigned long long)std::get<2>(k), c);
        w += b;
    }
    if (!w.empty()) std::fprintf(stderr, "hr: render jobs' draw_shape calls (pass byte, delegate kind, function): %s\n", w.c_str());
    w.clear();
    for (const auto& [p, c] : g_gather_tally) w += " pass " + std::to_string(p) + ": " + std::to_string(c) + ";";
    if (!w.empty()) std::fprintf(stderr, "hr: render jobs' mesh_drawer_gather_a draws (port, recorded; hr's foliage draws its own):%s\n", w.c_str());
}

const JobLayer* job_record_port_probe_job(uint64_t guest_queue, uint64_t guest_key, int32_t range_start) {
    const auto it = g_probe_jobs.find({guest_queue, guest_key, range_start});
    return it == g_probe_jobs.end() ? nullptr : &it->second;
}

const JobLayer* job_record_port_layer(int layer) {
    const auto it = g_layers.find(layer);
    return it == g_layers.end() ? nullptr : &it->second;
}


void job_record_port_clear() { g_layers.clear(), g_probe_jobs.clear(), g_job_culls.clear(); }
const std::map<uint32_t, PassCull>& job_record_port_culls() { return g_job_culls; }

}  // namespace hr

const tera::DrawGlobals* tera::DrawGlobals::GetInstance() { return hr::g_tera_globals; }
