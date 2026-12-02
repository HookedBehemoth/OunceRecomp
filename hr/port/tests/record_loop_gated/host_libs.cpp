// The libs/ variant of host.cpp: runs gsys::RunGatedRecordLoop (libs/src/gsys/gsys_JobRecord.cpp, draw_occlusion_gated)
// on the cases emu.py wrote and compares bitwise: the call log (the state group / class binds, the block count call,
// the counter reset, the render enable and conditional render with its address, the drawers with LOD and draw flags,
// the block address and the report address), the context's class and group bytes and its conditional block and index,
// every view block list's +0x28 and its dirty bytes.
// The host objects: the pass binds the group / class (logging them); a model's GetBlocksPerView by its vfunc +0x1e8:
// the image's default (libs' default, +0xf4) or another (logged, the case's value); an item's Draw by its drawer: the
// image's default is draw_occlusion_helper (a logging stub in emu.py), any other draws itself (logged); the block
// lists' buffer address and the command ops log.
// Build and run: LIBS=1 hr/port/tests/run.sh record_loop_gated [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_JobRecord.h"
#include "port/tests/libs_backend.h"

namespace {
constexpr int NV = 4, NM = 3, NI = 4, NR = 8;
constexpr uint64_t kCmd = 0x30100000, kGpu = 0x1000000000;
// the case's function words (host.cpp's): the defaults, the clone's second defaults, another
constexpr uint64_t kDefaultBlocks = 100, kDefaultDrawer = 1000;
struct Entry { uint32_t id; uint64_t a, b, c; bool operator==(const Entry&) const = default; };
std::vector<Entry> g_log;

struct Backend final : libs_compare::NullBackend {
    void ResetCounter(void* p) override { g_log.push_back({3, reinterpret_cast<uint64_t>(p), 1, 0}); }
    void ReportCounter(void* p, u64 address) override { g_log.push_back({7, reinterpret_cast<uint64_t>(p), address, 1}); }
    void SetRenderEnable(void* p, bool enable) override { g_log.push_back({8, reinterpret_cast<uint64_t>(p), enable, 0}); }
    void SetRenderEnableConditional(void* p, u32 mode, u64 address) override {
        g_log.push_back({9, reinterpret_cast<uint64_t>(p), address, mode});
    }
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
    uint64_t index = 0, function = 0, call_value = 0;
    u32 GetBlocksPerView() const override {
        if (function == kDefaultBlocks) return gsys::JobDrawModel::GetBlocksPerView();
        g_log.push_back({2, index, 0, 0});
        return (u32)call_value;
    }
};

struct Item final : gsys::JobShapeItem {
    uint64_t index = 0, drawer = 0;
    void Draw(gsys::JobDrawContext&, u32 lod, u32 flags) const override {
        g_log.push_back({drawer == kDefaultDrawer ? 4u : 5u, index, lod, flags});
    }
};

struct Blocks final : gsys::JobViewBlockList {
    u64 GetBufferAddress() const override {
        g_log.push_back({6, buffer, 0, 0});
        return kGpu + (buffer << 20);
    }
};
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (std::fread(p, 1, n, f) != n) { std::fprintf(stderr, "short file\n"); std::exit(2); } };
    uint32_t n; rd(&n, 4);
    int differ = 0;
    for (uint32_t c = 0; c < n; ++c) {
        uint32_t k; rd(&k, 4);
        std::vector<uint64_t> in(k); rd(in.data(), 8 * k);
        size_t at = 0;
        auto nx = [&] { return in.at(at++); };
        const int32_t count = (int32_t)(uint32_t)nx();
        const uint32_t item_mask = (uint32_t)nx(), draw_flags = (uint32_t)nx();
        Backend backend;
        nn::gfx::CommandBuffer cmd;
        cmd.SetBackend(&backend);
        cmd.SetNativeCommandBuffer(reinterpret_cast<void*>(kCmd));
        agl::JobHolder job;
        job.commandBuffer = cmd;
        Pass pass;
        gsys::JobDrawContext ctx;
        ctx.pJob = &job, ctx.pPass = &pass;
        ctx.viewSlot = (uint8_t)nx(); ctx.unk4c = (uint32_t)nx(); ctx.stateClass = (uint8_t)nx();
        ctx.stateGroup = (int8_t)(uint8_t)nx(); ctx.flags = (uint32_t)nx(); ctx.stateClassMask = (uint32_t)nx();
        const uint64_t cond = nx();
        ctx.conditionalIndex = (int32_t)(uint32_t)nx();
        Model models[NM];
        Blocks blocks[NM][NV];
        gsys::JobViewBlockList* lists[NM][NV];
        uint32_t bases[NM][NV];
        std::vector<uint8_t> dirty[NM][NV];
        for (int m = 0; m < NM; ++m) {
            const uint64_t kind = nx();
            models[m].index = m;
            models[m].function = kind == 0 ? kDefaultBlocks : kind == 1 ? 200 : 300;
            models[m].blocksPerView = (uint16_t)nx(); models[m].unkC8 = (uint32_t)nx();
            models[m].call_value = nx(); models[m].unk48 = nx();
            for (int v = 0; v < NV; ++v) {
                const bool has = nx() != 0;
                bases[m][v] = (uint32_t)nx();
                Blocks& x = blocks[m][v];
                x.unk0c = (uint16_t)nx(); x.unk0f = (uint8_t)nx(); x.dirtyCount = (uint32_t)nx(); x.unk28 = (uint32_t)nx();
                dirty[m][v].resize(64);
                for (int b = 0; b < 64; ++b) dirty[m][v][b] = (uint8_t)nx();
                dirty[m][v].resize(x.dirtyCount ? x.dirtyCount : 1);
                x.pDirty = dirty[m][v].data();
                x.buffer = (uint64_t)(m * NV + v);
                lists[m][v] = has ? &x : nullptr;
            }
            models[m].ppViewBlockLists = lists[m]; models[m].pViewBlockBases = bases[m];
        }
        ctx.pConditionalBlock = cond ? &blocks[(cond - 1) / NV][(cond - 1) % NV] : nullptr;
        Item items[NI];
        for (int i = 0; i < NI; ++i) {
            const uint64_t kind = nx();
            items[i].index = i;
            items[i].drawer = kind == 0 ? kDefaultDrawer : kind == 1 ? 2000 : 3000;
            items[i].pModel = &models[nx()]; items[i].shapeIndex = (uint16_t)nx();
        }
        gsys::JobQueueRecord recs[NR];
        const gsys::JobQueueRecord* rp[NR];
        for (int r = 0; r < NR; ++r) {
            recs[r].passMask = (uint32_t)nx(); recs[r].state = (uint16_t)nx(); recs[r].pItem = &items[nx()];
            rp[r] = &recs[r];
        }
        g_log.clear();
        gsys::RunGatedRecordLoop(ctx, rp, count, item_mask, draw_flags);

        uint32_t ne; rd(&ne, 4);
        std::vector<Entry> want(ne);
        for (auto& e : want) { rd(&e.id, 4); rd(&e.a, 8); rd(&e.b, 8); rd(&e.c, 8); }
        uint8_t cg[2]; rd(cg, 2);
        uint32_t cb; int32_t ci; rd(&cb, 4); rd(&ci, 4);
        const uint32_t cb_libs = ctx.pConditionalBlock == nullptr ? 0u
            : (uint32_t)(static_cast<const Blocks*>(static_cast<const gsys::JobViewBlockList*>(ctx.pConditionalBlock)) - &blocks[0][0]) + 1;
        bool bad = want != g_log || cg[0] != ctx.stateClass || cg[1] != (uint8_t)ctx.stateGroup || cb != cb_libs ||
                   ci != ctx.conditionalIndex;
        for (int m = 0; m < NM; ++m)
            for (int v = 0; v < NV; ++v) {
                uint32_t u28, len; rd(&u28, 4); rd(&len, 4);
                std::vector<uint8_t> d(len); rd(d.data(), len);
                if (u28 != blocks[m][v].unk28 || d != dirty[m][v]) bad = true;
            }
        if (bad) {
            if (differ < 5) {
                std::printf("case %u differs: log %zu / %zu entries\n", c, g_log.size(), want.size());
                for (size_t i = 0; i < want.size() || i < g_log.size(); ++i) {
                    const Entry e = i < want.size() ? want[i] : Entry{}, h = i < g_log.size() ? g_log[i] : Entry{};
                    std::printf("  %zu engine %u %llx %llx %llx  libs %u %llx %llx %llx\n", i, e.id, (unsigned long long)e.a,
                                (unsigned long long)e.b, (unsigned long long)e.c, h.id, (unsigned long long)h.a,
                                (unsigned long long)h.b, (unsigned long long)h.c);
                }
            }
            ++differ;
        }
    }
    std::printf("%u cases, %d differ\n", n, differ);
    return differ ? 1 : 0;
}
