// Runs hr/port/render/record_loop_gated.cpp's record_loop_gated on the cases emu.py wrote (draw_occlusion_gated under
// unicorn) and compares bitwise: the call log (the state group / class binds, the block count call, the counter reset,
// the render enable and conditional render with its address, the drawers with LOD and draw flags, the block address
// and the report address), the context's class and group bytes and its conditional block and index, every view block
// list's +0x28 and its dirty bytes.
// Usage: host <cases.bin>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/render/record_loop_gated.h"

namespace pr = hr::port::render;

namespace {
constexpr int NV = 4, NM = 3, NI = 4, NR = 8;
constexpr uint64_t kCmd = 0x30100000, kGpu = 0x1000000000;
struct Entry { uint32_t id; uint64_t a, b, c; bool operator==(const Entry&) const = default; };
std::vector<Entry> g_log;
pr::ShapeItem* g_items = nullptr;
pr::DrawModel* g_models = nullptr;
}  // namespace

namespace hr::port::render {
void bind_state_group(DrawContext& ctx, const QueueRecord&, uint32_t group) {
    g_log.push_back({0, group, 0, 0}); ctx.state_group = (int8_t)group;
}
void bind_state_class(DrawContext& ctx, const QueueRecord&, uint32_t c) {
    g_log.push_back({1, c, 0, 0}); ctx.state_class = (uint8_t)c;
}
static uint64_t g_call[NM];
uint32_t model_blocks_per_view(const DrawModel* m) {
    const uint64_t i = (uint64_t)(m - g_models);
    g_log.push_back({2, i, 0, 0}); return (uint32_t)g_call[i];
}
void command_reset_counter(uint64_t cmd) { g_log.push_back({3, cmd, 1, 0}); }
void draw_occlusion_helper(const ShapeItem& item, DrawContext&, uint32_t lod, uint32_t flags) {
    g_log.push_back({4, (uint64_t)(&item - g_items), lod, flags});
}
void item_draw_self(const ShapeItem* item, DrawContext*, uint32_t lod, uint32_t flags) {
    g_log.push_back({5, (uint64_t)(item - g_items), lod, flags});
}
uint64_t block_buffer_gpu_address(const uint64_t* buffer) {
    g_log.push_back({6, *buffer, 0, 0}); return kGpu + (*buffer << 20);
}
void command_report_counter(uint64_t cmd, uint64_t address) { g_log.push_back({7, cmd, address, 1}); }
void command_set_render_enable(uint64_t cmd, uint32_t enable) { g_log.push_back({8, cmd, enable, 0}); }
void command_set_render_enable_conditional(uint64_t cmd, uint32_t mode, uint64_t address) {
    g_log.push_back({9, cmd, address, mode});
}
}  // namespace hr::port::render

int main(int argc, char** argv) {
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (std::fread(p, 1, n, f) != n) { std::fprintf(stderr, "short file\n"); std::exit(2); } };
    uint32_t n; rd(&n, 4);
    const pr::RecordLoopDefaults defaults{100, 1000};
    int differ = 0;
    for (uint32_t c = 0; c < n; ++c) {
        uint32_t k; rd(&k, 4);
        std::vector<uint64_t> in(k); rd(in.data(), 8 * k);
        size_t at = 0;
        auto nx = [&] { return in.at(at++); };
        const int32_t count = (int32_t)(uint32_t)nx();
        const uint32_t item_mask = (uint32_t)nx(), draw_flags = (uint32_t)nx();
        pr::InstanceDrawContext ctx;
        pr::JobHolder job; job.command_buffer = kCmd;
        ctx.job = &job;
        ctx.view_slot = (uint8_t)nx(); ctx.unk_4c = (uint32_t)nx(); ctx.state_class = (uint8_t)nx();
        ctx.state_group = (int8_t)(uint8_t)nx(); ctx.flags = (uint32_t)nx(); ctx.state_class_mask = (uint32_t)nx();
        const uint64_t cond = nx();
        ctx.conditional_index = (int32_t)(uint32_t)nx();
        pr::DrawModel models[NM];
        pr::ViewBlockList blocks[NM][NV];
        pr::ViewBlockList* lists[NM][NV];
        uint32_t bases[NM][NV];
        std::vector<uint8_t> dirty[NM][NV];
        for (int m = 0; m < NM; ++m) {
            const uint64_t kind = nx();
            models[m].blocks_per_view_function = kind == 0 ? 100 : kind == 1 ? 200 : 300;
            models[m].blocks_per_view = (uint16_t)nx(); models[m].unk_c8 = (uint32_t)nx();
            pr::g_call[m] = nx(); models[m].unk_48 = nx();
            for (int v = 0; v < NV; ++v) {
                const bool has = nx() != 0;
                bases[m][v] = (uint32_t)nx();
                pr::ViewBlockList& x = blocks[m][v];
                x.unk_0c = (uint16_t)nx(); x.unk_0f = (uint8_t)nx(); x.dirty_count = (uint32_t)nx(); x.unk_28 = (uint32_t)nx();
                dirty[m][v].resize(64);
                for (int b = 0; b < 64; ++b) dirty[m][v][b] = (uint8_t)nx();
                dirty[m][v].resize(x.dirty_count ? x.dirty_count : 1);
                x.dirty = dirty[m][v].data();
                x.buffer = (uint64_t)(m * NV + v);
                lists[m][v] = has ? &x : nullptr;
            }
            models[m].view_block_lists = lists[m]; models[m].view_block_bases = bases[m];
        }
        ctx.conditional_block = cond ? reinterpret_cast<const pr::QueryReportBlock*>(&blocks[(cond - 1) / NV][(cond - 1) % NV]) : nullptr;
        pr::ShapeItem items[NI];
        for (int i = 0; i < NI; ++i) {
            const uint64_t kind = nx();
            items[i].drawer = kind == 0 ? 1000 : kind == 1 ? 2000 : 3000;
            items[i].model = &models[nx()]; items[i].shape_index = (uint16_t)nx();
        }
        pr::QueueRecord recs[NR];
        const pr::QueueRecord* rp[NR];
        for (int r = 0; r < NR; ++r) {
            recs[r].pass_mask = (uint32_t)nx(); recs[r].state = (uint16_t)nx(); recs[r].item = &items[nx()];
            rp[r] = &recs[r];
        }
        g_items = items; g_models = models; g_log.clear();
        pr::record_loop_gated(ctx, rp, count, item_mask, draw_flags, defaults);

        uint32_t ne; rd(&ne, 4);
        std::vector<Entry> want(ne);
        for (auto& e : want) { rd(&e.id, 4); rd(&e.a, 8); rd(&e.b, 8); rd(&e.c, 8); }
        uint8_t cg[2]; rd(cg, 2);
        uint32_t cb; int32_t ci; rd(&cb, 4); rd(&ci, 4);
        const uint32_t cb_port = ctx.conditional_block == nullptr ? 0u
            : (uint32_t)(reinterpret_cast<const pr::ViewBlockList*>(ctx.conditional_block) - &blocks[0][0]) + 1;
        bool bad = want != g_log || cg[0] != ctx.state_class || cg[1] != (uint8_t)ctx.state_group || cb != cb_port ||
                   ci != ctx.conditional_index;
        for (int m = 0; m < NM; ++m)
            for (int v = 0; v < NV; ++v) {
                uint32_t u28, len; rd(&u28, 4); rd(&len, 4);
                std::vector<uint8_t> d(len); rd(d.data(), len);
                if (u28 != blocks[m][v].unk_28 || d != dirty[m][v]) bad = true;
            }
        if (bad) {
            if (differ < 5) {
                std::printf("case %u differs: log %zu / %zu entries\n", c, g_log.size(), want.size());
                for (size_t i = 0; i < want.size() || i < g_log.size(); ++i) {
                    const Entry e = i < want.size() ? want[i] : Entry{}, h = i < g_log.size() ? g_log[i] : Entry{};
                    std::printf("  %zu engine %u %llx %llx %llx  port %u %llx %llx %llx\n", i, e.id, (unsigned long long)e.a,
                                (unsigned long long)e.b, (unsigned long long)e.c, h.id, (unsigned long long)h.a,
                                (unsigned long long)h.b, (unsigned long long)h.c);
                }
            }
            ++differ;
        }
    }
    std::printf("record_loop_gated: %u cases, %d differ\n", n, differ);
    return differ ? 1 : 0;
}
