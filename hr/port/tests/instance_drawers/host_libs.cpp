// The libs/ variant of the instance_drawers test: gsys::DrawOcclusionGated with the three visible-list drawers (kind 0)
// and gsys::CallInstanceDrawer for every entry of the drawer table (kind 1; the three visible-list entries: the set's
// members), against emu.py's runs of draw_occlusion_gated_b 0x800955a0 and the table 0x84c304a0. The objects are built
// from the case's arena; the host objects and the command buffer's backend log as emu.py's stubs do. Everything is
// compared exactly. The sphere test's floats are the only ones; a case it flips would show as a difference (none does).
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>

#include "gsys/gsys_InstanceDraw.h"
#include "port/tests/libs_backend.h"

namespace {

constexpr uint32_t SI = 0, M = 0x100, VTM = 0x200, SR = 0x400, LISTS = 0xc00, CTX = 0x1600, PASS = 0x1800, VIEWS = 0x1900,
                   X = 0x2700, XPAR = 0x2780, INST = 0x2900, VREC = 0x2d00, SPH = 0x3200, VLIST = 0x3300, ENT = 0x3400,
                   UBO = 0x3800, UVT = 0x4180, QBLK = 0x3c00, FLAGS = 0x3e00, MESH = 0x3f80, LOCS = 0x4080;
constexpr uint32_t kArena = 0x4300, kBase = 0x10000000;
constexpr int NI = 6, NV = 3, NU = 3, NQ = 4;
uint8_t g_a[kArena];
template <class T> T rd(uint32_t o) { T v; std::memcpy(&v, g_a + o, sizeof v); return v; }
uint64_t q(uint32_t o) { return rd<uint64_t>(o); }
uint32_t w(uint32_t o) { return rd<uint32_t>(o); }

struct Entry {
    uint32_t id;
    uint64_t v[4];
    bool operator==(const Entry& o) const { return id == o.id && !std::memcmp(v, o.v, sizeof v); }
};
std::vector<Entry> g_want, g_got;
void L(uint32_t id, uint64_t a = 0, uint64_t b = 0, uint64_t c = 0, uint64_t d = 0) { g_got.push_back({id, {a, b, c, d}}); }

gsys::LodMesh g_meshes[3];
std::vector<gsys::MeshSubmesh> g_submeshes[3];
gsys::JobLodDrawList g_lists[3];
int g_cmd_mark;

struct Backend final : libs_compare::NullBackend {
    void BindUniformBuffer(void*, u32 stage, s32 slot, u64 address, usize size) override { L(3, stage, (uint64_t)(int64_t)slot, address, size); }
    void BindStorageBuffer(void*, u32 stage, s32 slot, u64 address, usize size) override { L(4, stage, (uint64_t)(int64_t)slot, address, size); }
    void DrawElementsInstanced(void*, u32, u32, u64 address, s32, s32, s32 instances, s32) override {
        L(14, (address >> 32) - 1, (uint32_t)instances);   // (the LOD from its index buffer)
    }
    void CallCommands(void*, const u64* p) override {
        L(13, (uint64_t)(reinterpret_cast<const gsys::JobLodDrawList*>(reinterpret_cast<const char*>(p) -
                                                                       offsetof(gsys::JobLodDrawList, commandList)) - g_lists));
    }
    void DrawMeshTasks(void*, u32, u32 count) override { L(15, count); }
    void ResetCounter(void*) override { L(9); }
    void ReportCounter(void*, u64 address) override { L(10, address); }
    void SetRenderEnable(void*, bool enable) override { L(11, enable); }
    void SetRenderEnableConditional(void*, u32 mode, u64 address) override { L(12, mode, address); }
    void SetGeometryMode(void*, u8 mode) override { L(2, mode); }
};

// a uniform object with its own alignment and bind
struct OwnBlock final : agl::UniformBlock {
    u32 index = 0;
    u32 GetAlignment() const override { return 0x40; }
    void BindStage(nn::gfx::CommandBuffer*, nvn::ShaderStage stage, s32 slot, u64 address, usize size) const override {
        L(17, index, (uint64_t)(uint32_t)stage << 32 | (uint32_t)slot, address, size);
    }
};

struct Model final : gsys::JobDrawModel {
    bool own = false;
    u32 GetBlocksPerView() const override {
        if (own) L(8);
        return blocksPerView;
    }
};
struct OcclusionQuery final : gsys::JobOcclusionQuery {
    u32 BeginInstanceGate(agl::JobHolder*, u8 view, u32 index) const override { return L(5, view, index), 0x5a5a; }
    void DrawIndirect(agl::JobHolder*, u8 view, u32 index) const override { L(6, view, index); }
    void SetPrimitiveRestart(agl::JobHolder*, u32 enable) const override { L(7, enable); }
};
struct Item final : gsys::JobShapeItem {
    u32 BindMaterial(gsys::JobDrawContext*) const override {
        // (the engine's answer: the log's next entry)
        const uint64_t bit = g_got.size() < g_want.size() && g_want[g_got.size()].id == 1 ? g_want[g_got.size()].v[0] : 0;
        L(1, bit);
        return (u32)bit;
    }
};
struct Pass final : gsys::JobRenderPass {
    gsys::PassViewCamera cameras[NV];
    const gsys::PassViewCamera* GetPassViewCamera(u32 view) const override { return &cameras[view]; }
};

// kind 0: the table's entries but the three visible-list drawers
struct Set : gsys::InstanceDrawSet {
    template <u32 I> void Other(gsys::JobDrawContext&, const gsys::JobShapeItem&, u32 lod, u32 mask) const { L(16, I, lod, mask); }
};
using S = gsys::ModelInstanceSet;
template <u32... I> std::array<gsys::InstanceDrawer, 512> make_table(std::integer_sequence<u32, I...>) {
    std::array<gsys::InstanceDrawer, 512> t{static_cast<gsys::InstanceDrawer>(&Set::Other<I>)...};
    t[0x00c] = &S::DrawVisibleListLoop, t[0x08c] = &S::DrawVisibleListQueried, t[0x14c] = &S::DrawVisibleListGated;
    return t;
}
const auto g_table = make_table(std::make_integer_sequence<u32, 512>{});

template <class T> bool get(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }

}  // namespace

int main(int argc, char** argv) {
    FILE* f = argc > 1 ? std::fopen(argv[1], "rb") : nullptr;
    uint32_t n = 0, differ = 0;
    if (!f || !get(f, n)) return 2;
    Backend backend;
    for (uint32_t c = 0; c < n; c++) {
        uint32_t head[5];
        if (!get(f, head)) return 2;
        std::memset(g_a, 0, sizeof g_a);
        for (uint32_t k = 0; k < head[4]; k++) {
            uint32_t o;
            uint64_t v;
            if (!get(f, o) || !get(f, v)) return 2;
            std::memcpy(g_a + o, &v, 8);
        }
        uint32_t nl;
        if (!get(f, nl)) return 2;
        g_want.resize(nl), g_got.clear();
        for (Entry& e : g_want)
            if (!get(f, e.id) || !get(f, e.v)) return 2;
        uint64_t result, cblock;
        uint32_t after[4], totals[NQ];
        uint8_t flags[256];
        if (!get(f, result) || !get(f, after) || !get(f, cblock) || !get(f, totals) || !get(f, flags)) return 2;

        // the objects
        agl::JobHolder job;
        job.commandBuffer.SetBackend(&backend), job.commandBuffer.SetNativeCommandBuffer(&g_cmd_mark);
        gsys::QueryReportBlock blocks[NQ];
        uint8_t slot_flags[256];
        std::memcpy(slot_flags, g_a + FLAGS, 256);
        for (int k = 0; k < NQ; k++) {
            const uint32_t a = QBLK + 0x80 * k;
            blocks[k].slotsPerRow = rd<uint16_t>(a + 0xc), blocks[k].row = g_a[a + 0xf], blocks[k].nearViews = rd<uint16_t>(a + 0x12);
            blocks[k].flagCount = w(a + 0x18), blocks[k].pSlotFlags = slot_flags, blocks[k].slotTotal = w(a + 0x28), blocks[k].buffer = q(a + 0x50);
        }
        auto block = [&](uint64_t g) -> gsys::QueryReportBlock* { return g ? &blocks[(g - kBase - QBLK) / 0x80] : nullptr; };
        agl::UniformBlock ubo[NU];
        agl::ShaderStorageBlock ssb[NU];
        OwnBlock own[NU];
        const agl::UniformBlock* objects[NU];
        for (uint32_t u = 0; u < NU; u++) {
            const uint32_t a = UBO + 0x100 * u;
            const uint64_t align = q(UVT + 0x60 * u + 0x28);
            agl::UniformBlock& b = align == 0x8002a580 ? ubo[u] : align == 0x80365940 ? static_cast<agl::UniformBlock&>(ssb[u]) : own[u];
            own[u].index = u, ssb[u].SetAlignment(w(a + 0x88));
            b.SetSize(w(a + 0x40)), b.SetElementCount(rd<uint16_t>(a + 0x48)), b.SetCopies(g_a[a + 0x4a]), b.SetBaseAddress(q(a + 0x80));
            objects[u] = &b;
        }
        auto object = [&](uint64_t g) { return objects[(g - kBase - UBO) / 0x100]; };
        gsys::ModelInstance inst[NI];
        gsys::ModelInstance* ptrs[NI];
        gsys::InstanceViewRecord recs[NI][NV];
        for (int i = 0; i < NI; i++) {
            const uint32_t a = INST + 0xa0 * i;
            ptrs[i] = &inst[i];
            inst[i].pViewRecords = recs[i], inst[i].pUniformBlock = object(q(a + 0x10));
            inst[i].pWorldSphere = reinterpret_cast<const f32*>(g_a + SPH + 16 * i);
            inst[i].viewMask = w(a + 0x70), inst[i].unk80 = w(a + 0x80), inst[i].index = rd<uint16_t>(a + 0x84);
            inst[i].flags = rd<uint16_t>(a + 0x86), inst[i].ring = rd<uint16_t>(a + 0x88), inst[i].pConditionalBlock = static_cast<gsys::InstanceConditionalBlock*>(block(q(a + 0x90)));
            for (int v = 0; v < NV; v++) {
                recs[i][v].pQueryBlock = block(q(VREC + 0xc0 * i + 0x40 * v + 0x18));
                recs[i][v].querySlotCount = w(VREC + 0xc0 * i + 0x40 * v + 0x28);
            }
        }
        gsys::ModelVisibleEntry entries[NV][NI];
        gsys::ModelVisibleList lists[NV];
        for (int v = 0; v < NV; v++) {
            lists[v].count = rd<int32_t>(VLIST + 16 * v), lists[v].pEntries = q(VLIST + 16 * v + 8) ? entries[v] : nullptr;
            for (int i = 0; i < NI; i++) {
                const uint32_t a = ENT + 0xf0 * v + 0x28 * i;
                auto& e = entries[v][i];
                e.pUniformBlock = object(q(a)), e.pConditionalBlock = static_cast<gsys::InstanceConditionalBlock*>(block(q(a + 8))), e.pQueryBlock = block(q(a + 0x10));
                e.querySlotCount = w(a + 0x18), e.visibilityMask = w(a + 0x1c), e.unk20 = w(a + 0x20);
                e.slot = rd<uint16_t>(a + 0x24), e.lod = g_a[a + 0x26];
            }
        }
        gsys::InstanceSetParams params;
        params.flags = rd<uint16_t>(XPAR + 0x10);
        Set set;
        set.ppInstances = ptrs, set.drawCount = rd<uint16_t>(X + 0x22), set.viewCount = w(X + 0x30), set.pVisibleLists = lists;
        set.pParams = &params;
        Model model;
        model.own = q(VTM + 0x1e8) >> 28 == 3, model.blocksPerView = rd<uint16_t>(M + 0xf4), model.pInstanceSet = &set;
        gsys::ShapeFshpDesc fshp{};
        fshp.pLodMeshes = g_meshes;
        for (int l = 0; l < 3; l++) {
            g_lists[l] = {};
            g_lists[l].flags = g_a[LISTS + 0x270 * l + 0x58], g_lists[l].triangleCount = rd<int32_t>(LISTS + 0x270 * l + 0x268);
            g_meshes[l] = {};
            g_meshes[l].submeshCount = rd<uint16_t>(MESH + 0x38 * l + 0x34);
            g_submeshes[l].assign(g_meshes[l].submeshCount, {});
            g_meshes[l].pSubmeshes = g_submeshes[l].data(), g_meshes[l].pIndexBuffer = reinterpret_cast<const void*>(uint64_t(l + 1) << 32);
        }
        gsys::JobShapeResource shape{};
        shape.pFshp = &fshp, shape.pLodDrawLists = g_lists, shape.lodCount = g_a[SR + 0x69c], shape.geometryMode = g_a[SR + 0x69e];
        shape.meshKind = (gsys::JobMeshKind)g_a[SR + 0x69f], shape.meshTaskCount = w(SR + 0x6a4);
        OcclusionQuery query;
        Item item;
        item.pModel = &model, item.shapeIndex = rd<uint16_t>(SI + 0x18), item.pathFlags = w(SI + 0x54), item.pShape = &shape;
        item.pOcclusionQuery = &query;
        Pass pass;
        pass.queueFlags = g_a[PASS + 0xa];
        for (int v = 0; v < NV; v++) std::memcpy(static_cast<void*>(&pass.cameras[v]), g_a + VIEWS + 0x480 * v + 0x60, sizeof pass.cameras[v]);
        gsys::ProgramLocations locations;
        locations.instanceLocation = w(LOCS + 0x20), locations.secondLocation = w(LOCS + 0x24);
        gsys::BoundProgram program;
        program.pLocations = &locations;
        gsys::JobDrawContext ctx;
        ctx.instanceMask = w(CTX + 0xc), ctx.pPass = &pass, ctx.pJob = &job, ctx.viewSlot = g_a[CTX + 0x38], ctx.geometryMode = g_a[CTX + 0x3b];
        ctx.unk4c = w(CTX + 0x4c), ctx.triangleCount = rd<int32_t>(CTX + 0x50), ctx.flags = w(CTX + 0x5c), ctx.viewIndex = g_a[CTX + 0x63];
        ctx.pConditionalBlock = block(q(CTX + 0xc0)), ctx.conditionalIndex = rd<int32_t>(CTX + 0xc8), ctx.pBoundProgram = &program;

        uint32_t res = 0;
        if (head[0] == 0) gsys::DrawOcclusionGated(item, ctx, head[2], head[3], g_table.data());
        else if (head[1] == 0x00c || head[1] == 0x08c || head[1] == 0x14c) (set.*g_table[head[1]])(ctx, item, head[2], head[3]);
        else res = (uint32_t)gsys::CallInstanceDrawer(head[1], set, ctx, item, (int32_t)head[2], head[3]);

        bool ok = g_got == g_want && res == (uint32_t)result && ctx.geometryMode == after[0] && ctx.flags == after[1] &&
                  (uint32_t)ctx.triangleCount == after[2] && (uint32_t)ctx.conditionalIndex == after[3] &&
                  ctx.pConditionalBlock == block(cblock) && !std::memcmp(slot_flags, flags, 256);
        for (int k = 0; k < NQ; k++) ok = ok && blocks[k].slotTotal == totals[k];
        if (!ok && differ++ < 6) {
            size_t k = 0;
            while (k < g_got.size() && k < g_want.size() && g_got[k] == g_want[k]) k++;
            std::printf("case %u kind %u index %x log %zu/%zu first %zu result %x/%x geom %u/%u flags %x/%x tris %d/%d cond %d/%d\n", c,
                        head[0], head[1], g_got.size(), g_want.size(), k, res, (uint32_t)result, ctx.geometryMode, after[0], ctx.flags,
                        after[1], ctx.triangleCount, (int)after[2], ctx.conditionalIndex, (int)after[3]);
            auto show = [](const char* s, const std::vector<Entry>& v, size_t i) {
                if (i < v.size()) std::printf("  %s %u %llx %llx %llx %llx\n", s, v[i].id, (unsigned long long)v[i].v[0], (unsigned long long)v[i].v[1],
                                              (unsigned long long)v[i].v[2], (unsigned long long)v[i].v[3]);
            };
            show("engine", g_want, k), show("libs", g_got, k);
        }
    }
    std::printf("instance_drawers: %u cases, %u differ\n", n, differ);
    return differ ? 1 : 0;
}
