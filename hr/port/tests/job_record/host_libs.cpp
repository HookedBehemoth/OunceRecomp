// The libs/ variant of job_record: runs gsys::ComputeJobMask and gsys::RunInlineRecordLoop (libs/src/gsys/
// gsys_JobRecord.cpp, render_job_record's job mask and its inline record loop) on the cases emu.py wrote and compares
// bitwise. The job mask: the call log (the pass's two state calls, the key delegate's isNoDummy when its class is
// neither the empty one nor the bound Delegate1), the mask, the draw flags, the context's flags and the pass's first view. The inline loop: the call log (the
// state group / class binds, the model's blocks per view, the counter reset, a drawer, the material bind, the occlusion
// gates, the geometry mode, the stored list, the whole mesh's draw (by its index count: the case's submeshes are
// counted 1, 2, .. so the count is the submesh count), the mesh tasks, the block address and the report), the
// context's class, group, geometry mode, flags and triangle count, every view block list's dirty bytes.
// Build and run: LIBS=1 hr/port/tests/run.sh job_record [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_JobRecord.h"
#include "port/tests/libs_backend.h"

namespace {
constexpr int NV = 4, NM = 3, NI = 5, NR = 8, NS = 3, NL = 16;
constexpr uint64_t kCmd = 0x30100000, kGpu = 0x1000000000;
struct Entry { uint32_t id; uint64_t a, b, c; bool operator==(const Entry&) const = default; };
std::vector<Entry> g_log;
int g_gate_at = 0;   // (emu.py's one sequence of gate results across the queries)
bool g_verbose = false;
const gsys::JobLodDrawList* g_lists = nullptr;   // [NS][NL]

uint32_t Bits(f32 f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
f32 Float(uint64_t u) { const uint32_t v = (uint32_t)u; f32 f; std::memcpy(&f, &v, 4); return f; }
uint64_t Cmd(void* p) { return reinterpret_cast<uint64_t>(p); }

struct Backend final : libs_compare::NullBackend {
    void SetLineWidth(void* p, f32 w) override { g_log.push_back({0, Cmd(p), Bits(w), 0}); }
    void SetPointSize(void* p, f32 s) override { g_log.push_back({1, Cmd(p), Bits(s), 0}); }
    void ResetCounter(void* p) override { g_log.push_back({3, Cmd(p), 1, 0}); }
    void SetGeometryMode(void* p, u8 mode) override { g_log.push_back({9, Cmd(p), mode, 0}); }
    void CallCommands(void* p, const u64* pList) override {
        const gsys::JobLodDrawList* l = reinterpret_cast<const gsys::JobLodDrawList*>(
            reinterpret_cast<const uint8_t*>(pList) - offsetof(gsys::JobLodDrawList, commandList));
        const int64_t i = l - g_lists;
        g_log.push_back({10, Cmd(p), (uint64_t)(i / NL), (uint64_t)(i % NL)});
    }
    void DrawElementsInstanced(void*, u32, u32, u64 address, s32 count, s32, s32 instances, s32) override {
        g_log.push_back({11, (address >> 32) - 1, (uint32_t)count, (uint32_t)instances});
    }
    void DrawMeshTasks(void* p, u32 first, u32 count) override { g_log.push_back({12, Cmd(p), first, count}); }
    void ReportCounter(void* p, u64 address) override { g_log.push_back({14, Cmd(p), address, 1}); }
};

// the key's delegate: the empty one, a bound Delegate1 or another class (its isNoDummy logged, the case's bit)
struct ShapeDraw {
    void Draw(const gsys::PassShapeDraw&) {}
};
ShapeDraw g_shape_draw;
struct OtherDelegate final : sead::IDelegate1<const gsys::PassShapeDraw&> {
    uint64_t bit = 0;
    void invoke(const gsys::PassShapeDraw&) override {}
    sead::IDelegate1<const gsys::PassShapeDraw&>* clone(sead::Heap*) const override { return nullptr; }
    bool isNoDummy() const override { g_log.push_back({2, 0, 0, 0}); return (bit & 1) != 0; }
};

struct Pass final : gsys::JobRenderPass {
    void BindStateGroup(gsys::JobDrawContext& ctx, const gsys::JobQueueRecord&, u32 group) const override {
        g_log.push_back({0, group, 0, 0});
        ctx.stateGroup = (int8_t)group;
    }
    void BindStateClass(gsys::JobDrawContext& ctx, const gsys::JobQueueRecord&, u32 c) const override {
        g_log.push_back({1, c, 0, 0});
        ctx.stateClass = (uint8_t)c;
    }
};

struct Model final : gsys::JobDrawModel {
    uint64_t index = 0, kind = 0, call_value = 0;
    u32 GetBlocksPerView() const override {
        if (kind == 0) return gsys::JobDrawModel::GetBlocksPerView();
        g_log.push_back({2, index, 0, 0});
        return (u32)call_value;
    }
};

struct Blocks final : gsys::JobViewBlockList {
    u64 GetBufferAddress() const override {
        g_log.push_back({13, buffer, 0, 0});
        return kGpu + (buffer << 20);
    }
};

struct Query final : gsys::JobOcclusionQuery {
    uint64_t index = 0;
    const uint64_t* pBits = nullptr;
    u32 BeginGate(agl::JobHolder*, u8 view) const override {
        g_log.push_back({6, index, view, 0});
        return (u32)pBits[g_gate_at++ % 16];
    }
    void EndGate(agl::JobHolder*, u8 view) const override { g_log.push_back({8, index, view, 0}); }
    void OnGatedDraw(const gsys::JobShapeItem* pItem, const gsys::JobDrawContext*) const override;
};

struct Item final : gsys::JobShapeItem {
    uint64_t index = 0, kind = 0, material = 0;
    void Draw(gsys::JobDrawContext& ctx, u32 lod, u32 flags) const override {
        if (kind == 0) return gsys::JobShapeItem::Draw(ctx, lod, flags);
        g_log.push_back({4, index, lod, flags});
    }
    u32 BindMaterial(gsys::JobDrawContext*) const override {
        g_log.push_back({5, index, 0, 0});
        return (u32)material;
    }
};

void Query::OnGatedDraw(const gsys::JobShapeItem* pItem, const gsys::JobDrawContext*) const {
    g_log.push_back({7, static_cast<const Item*>(pItem)->index, 0, 0});
}

template <class T> void Rd(FILE* f, T* p, size_t n = 1) {
    if (std::fread(p, sizeof(T), n, f) != n) { std::fprintf(stderr, "short file\n"); std::exit(2); }
}

std::vector<Entry> ReadLog(FILE* f) {
    uint32_t ne; Rd(f, &ne);
    std::vector<Entry> want(ne);
    for (auto& e : want) { Rd(f, &e.id); Rd(f, &e.a); Rd(f, &e.b); Rd(f, &e.c); }
    return want;
}

void PrintLog(const std::vector<Entry>& want) {
    for (size_t i = 0; i < want.size() || i < g_log.size(); ++i) {
        const Entry e = i < want.size() ? want[i] : Entry{}, h = i < g_log.size() ? g_log[i] : Entry{};
        std::printf("  %zu engine %u %llx %llx %llx  libs %u %llx %llx %llx\n", i, e.id, (unsigned long long)e.a,
                    (unsigned long long)e.b, (unsigned long long)e.c, h.id, (unsigned long long)h.a,
                    (unsigned long long)h.b, (unsigned long long)h.c);
    }
}

bool MaskCase(FILE* f, const std::vector<uint64_t>& in) {
    size_t at = 0;
    auto nx = [&] { return in.at(at++); };
    Backend backend;
    agl::JobHolder job;
    job.commandBuffer.SetBackend(&backend);
    job.commandBuffer.SetNativeCommandBuffer(reinterpret_cast<void*>(kCmd));
    gsys::JobDrawContext ctx;
    ctx.pJob = &job;
    Pass pass;
    gsys::RenderPassKey key;
    gsys::JobDrawQueue queue;
    ctx.passWord = nx();
    pass.flags = (uint16_t)nx(); pass.queueFlags = (uint8_t)nx(); pass.mainViewIndex = (int8_t)(uint8_t)nx();
    pass.firstView = (int8_t)(uint8_t)nx(); pass.lineWidth = Float(nx()); pass.pointSize = Float(nx());
    ctx.viewIndex = (uint8_t)nx(); ctx.flags = (uint32_t)nx();
    key.viewIndex = (uint32_t)nx(); key.unk0c = (uint32_t)nx();
    const uint64_t delegate = nx(), bit = nx();
    if (delegate == 1) key.perShapeDraw.bind(&g_shape_draw, &ShapeDraw::Draw);
    if (delegate == 2) {   // (another class: put in the delegate's storage, as the engine's object of that class)
        static_assert(sizeof(OtherDelegate) <= sizeof(key.perShapeDraw));
        (new (static_cast<void*>(&key.perShapeDraw)) OtherDelegate)->bit = bit;
    }
    queue.flags = (uint8_t)nx();
    g_log.clear();
    const gsys::JobMaskResult m = gsys::ComputeJobMask(ctx, pass, key, queue);
    const std::vector<Entry> want = ReadLog(f);
    uint32_t mask, draw_flags, flags; uint8_t first;
    Rd(f, &mask); Rd(f, &draw_flags); Rd(f, &flags); Rd(f, &first);
    const bool bad = want != g_log || mask != m.mask || draw_flags != m.drawFlags || flags != ctx.flags ||
                     first != (uint8_t)pass.firstView;
    if (bad && g_verbose) {
        std::printf("  mask %x / %x, draw flags %x / %x, flags %x / %x, first view %x / %x\n", mask, m.mask, draw_flags,
                    m.drawFlags, flags, ctx.flags, first, (uint8_t)pass.firstView);
        PrintLog(want);
    }
    return bad;
}

bool LoopCase(FILE* f, const std::vector<uint64_t>& in) {
    size_t at = 0;
    auto nx = [&] { return in.at(at++); };
    Backend backend;
    agl::JobHolder job;
    job.commandBuffer.SetBackend(&backend);
    job.commandBuffer.SetNativeCommandBuffer(reinterpret_cast<void*>(kCmd));
    Pass pass;
    gsys::JobDrawContext ctx;
    ctx.pJob = &job, ctx.pPass = &pass;
    const int32_t count = (int32_t)nx();
    const uint32_t item_mask = (uint32_t)nx(), draw_flags = (uint32_t)nx();
    ctx.viewSlot = (uint8_t)nx(); ctx.stateClass = (uint8_t)nx(); ctx.stateGroup = (int8_t)(uint8_t)nx();
    ctx.flags = (uint32_t)nx(); ctx.stateClassMask = (uint32_t)nx(); ctx.geometryMode = (uint8_t)nx();
    ctx.triangleCount = (int32_t)nx();

    Model models[NM];
    Blocks blocks[NM][NV];
    gsys::JobViewBlockList* lists[NM][NV];
    std::vector<uint8_t> dirty[NM][NV];
    for (int m = 0; m < NM; ++m) {
        models[m].index = m; models[m].kind = nx(); models[m].blocksPerView = (uint16_t)nx();
        models[m].call_value = nx(); models[m].unk48 = nx();
        for (int v = 0; v < NV; ++v) {
            const bool has = nx() != 0;
            Blocks& x = blocks[m][v];
            x.unk0c = (uint16_t)nx(); x.unk0f = (uint8_t)nx(); x.dirtyCount = (uint32_t)nx();
            dirty[m][v].resize(64);
            for (int b = 0; b < 64; ++b) dirty[m][v][b] = (uint8_t)nx();
            dirty[m][v].resize(x.dirtyCount ? x.dirtyCount : 1);
            x.pDirty = dirty[m][v].data();
            x.buffer = (uint64_t)(m * NV + v);
            lists[m][v] = has ? &x : nullptr;
        }
        models[m].ppViewBlockLists = lists[m];
    }
    // the whole mesh's submeshes: index counts 1, 2, .. (a leading entry for a count of 0), all at offset 0
    static gsys::MeshSubmesh submeshes[0x10001];
    for (int i = 0; i < 0x10001; ++i) submeshes[i] = {0, i};
    gsys::JobShapeResource shapes[NS];
    gsys::ShapeFshpDesc fshps[NS];
    gsys::LodMesh meshes[NS][NL];
    gsys::JobLodDrawList lod_lists[NS][NL];
    g_lists = &lod_lists[0][0];
    for (int s = 0; s < NS; ++s) {
        shapes[s].geometryMode = (uint8_t)nx(); shapes[s].meshKind = (gsys::JobMeshKind)(uint8_t)nx();
        shapes[s].meshTaskCount = (uint32_t)nx();
        for (int l = 0; l < NL; ++l) {
            lod_lists[s][l].flags = (uint8_t)nx(); lod_lists[s][l].triangleCount = (int32_t)nx();
            meshes[s][l].submeshCount = (uint16_t)nx();
            meshes[s][l].pSubmeshes = &submeshes[1];
            meshes[s][l].pIndexBuffer = reinterpret_cast<const void*>((uint64_t)(s * 16 + l + 1) << 32);
        }
        fshps[s].pLodMeshes = meshes[s];
        shapes[s].pFshp = &fshps[s]; shapes[s].pLodDrawLists = lod_lists[s];
    }
    Item items[NI];
    Query queries[3];
    for (int i = 0; i < NI; ++i) {
        Item& it = items[i];
        it.index = i; it.kind = nx(); it.pModel = &models[nx()]; it.shapeIndex = (uint16_t)nx();
        it.lodLimitBits = (uint16_t)nx(); it.pathFlags = (uint32_t)nx(); it.instanceCount = (uint16_t)nx();
        it.pShape = &shapes[nx()]; it.pOcclusionQuery = &queries[nx()]; it.material = nx();
    }
    gsys::JobQueueRecord recs[NR];
    const gsys::JobQueueRecord* rp[NR];
    for (int r = 0; r < NR; ++r) {
        recs[r].passMask = (uint32_t)nx(); recs[r].state = (uint16_t)nx(); recs[r].pItem = &items[nx()];
        rp[r] = &recs[r];
    }
    uint64_t gate_bits[16];
    for (auto& b : gate_bits) b = nx();
    for (int q = 0; q < 3; ++q) queries[q].index = q, queries[q].pBits = gate_bits;
    g_log.clear(), g_gate_at = 0;
    gsys::RunInlineRecordLoop(ctx, rp, 0, count, item_mask, draw_flags);

    const std::vector<Entry> want = ReadLog(f);
    uint8_t cgm[3]; uint32_t flags; int32_t tris;
    Rd(f, cgm, 3); Rd(f, &flags); Rd(f, &tris);
    bool bad = want != g_log || cgm[0] != ctx.stateClass || cgm[1] != (uint8_t)ctx.stateGroup ||
               cgm[2] != ctx.geometryMode || flags != ctx.flags || tris != ctx.triangleCount;
    for (int m = 0; m < NM; ++m)
        for (int v = 0; v < NV; ++v) {
            uint32_t len; Rd(f, &len);
            std::vector<uint8_t> d(len); Rd(f, d.data(), len);
            if (d != dirty[m][v]) bad = true;
        }
    if (bad && g_verbose) {
        std::printf("  class %x / %x, group %x / %x, mode %x / %x, flags %x / %x, tris %d / %d\n", cgm[0], ctx.stateClass,
                    cgm[1], (uint8_t)ctx.stateGroup, cgm[2], ctx.geometryMode, flags, ctx.flags, tris, ctx.triangleCount);
        PrintLog(want);
    }
    return bad;
}
}  // namespace

// (sead's heap allocation: the delegates' clone, not called here)
void* operator new(std::size_t, sead::Heap*, s32) { std::abort(); }

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n; Rd(f, &n);
    int differ = 0;
    for (uint32_t c = 0; c < n; ++c) {
        uint32_t kind, k; Rd(f, &kind); Rd(f, &k);
        std::vector<uint64_t> in(k); Rd(f, in.data(), k);
        g_verbose = differ < 5;
        const bool bad = kind == 0 ? MaskCase(f, in) : LoopCase(f, in);
        if (bad && differ++ < 5) std::printf("case %u (kind %u) differs (above)\n", c, kind);
    }
    std::printf("%u cases, %d differ\n", n, differ);
    return differ ? 1 : 0;
}
