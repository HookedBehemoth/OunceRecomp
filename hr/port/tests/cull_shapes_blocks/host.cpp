// Runs hr/port/render/cull_cpu_shapes.cpp's cull_cpu_shapes_blocks (region G) on the cases emu.py wrote and compares
// it with the engine's region G: the hook log (ids, arguments, the billboard matrix and the event record, its
// unwritten words +0x04 and +0x24 included: the stack fill, or the last billboard matrix's) and the data region chunks after the run (the model's words written back at
// their engine offsets, the shape records and the slot blocks written in place), bitwise. The data region is mapped
// at emu.py's address, so the slot, record, material and shape pointers are the engine's.
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -ffunction-sections -Ihr
//        hr/port/tests/cull_shapes_blocks/host.cpp hr/port/render/cull_cpu_shapes.cpp -Wl,--gc-sections -o <scratch>/ccsb
// Run: <scratch>/ccsb <cases.bin>
#include <sys/mman.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/render/cull_cpu_shapes.h"

using namespace hr::port;
using namespace hr::port::render;

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x40000;
constexpr uint64_t MODEL = 0x10000000, VT = 0x10001000, CTX = 0x10002000, VIEWS = 0x10006000, CAMS = 0x10009000;
constexpr uint64_t ITEMS = 0x1000e000, SLOTS = 0x1000f000, BUFS = 0x10012000, TABLE = 0x1001a000, CHAIN = 0x1001a400,
                   SINKVT = 0x1001b000;
constexpr uint64_t STUBS = 0x20100000, S_SCNT = STUBS + 0x20;
constexpr int NS = 6, NSLOT = 16, NV = 4, NCAM = 4;

template <class T> T rdm(uint64_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
template <class T> void wrm(uint64_t a, T v) { std::memcpy(reinterpret_cast<void*>(a), &v, sizeof v); }
template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }

struct Entry {
    uint32_t id;
    uint64_t a[4];
    uint8_t extra[64];
};
static_assert(sizeof(uint32_t) + 4 * 8 + 64 == 100);

std::vector<Entry> g_log;
int32_t g_cnt[2], g_has;
const BlocksModel* g_m;
const cull::CullView* g_views;

void log(uint32_t id, uint64_t a0, uint64_t a1 = 0, uint64_t a2 = 0, uint64_t a3 = 0, const void* extra = nullptr) {
    Entry e{id, {a0, a1, a2, a3}, {}};
    if (extra) std::memcpy(e.extra, extra, 64);
    g_log.push_back(e);
}
uint64_t mp(const BlocksModel& m) { return &m == g_m ? MODEL : 0xbad; }

}  // namespace

namespace hr::port::block {
uint8_t* map_shape_slot(ShapeSlot* rec) {
    const uint64_t o = reinterpret_cast<uint64_t>(rec) - SLOTS;
    log(13, reinterpret_cast<uint64_t>(rec));
    if (o >= NS * NSLOT * 0x48 || o % 0x48) { std::fprintf(stderr, "slot out of range %lx\n", (unsigned long)o); std::abort(); }
    return reinterpret_cast<uint8_t*>(BUFS + 0x100 * (o / 0x48));
}
void flush_shape_slot(ShapeSlot* rec, uint64_t off, uint64_t size) { log(14, reinterpret_cast<uint64_t>(rec), off, size); }
void release_shape_slot(ShapeSlot* rec) { log(15, reinterpret_cast<uint64_t>(rec)); }
}  // namespace hr::port::block

namespace hr::port::render {
void blocks_pre_update_call(uint64_t, BlocksModel& m, void* ctx) { log(1, mp(m), reinterpret_cast<uint64_t>(ctx)); }
void blocks_update_call(uint64_t, BlocksModel& m, void* ctx, const cull::CullView* views, int32_t count) {
    log(2, mp(m), reinterpret_cast<uint64_t>(ctx), views == g_views ? VIEWS : 0xbad, (uint32_t)count);
}
int32_t blocks_count_call(uint64_t fn, BlocksModel& m) {
    const int k = fn == S_SCNT ? 0 : 1;
    log(3 + k, mp(m));
    return g_cnt[k];
}
void blocks_unit_update_call(uint64_t, BlocksModel& m) { log(5, mp(m)); }
void blocks_world_write_billboard(void* sm, uint32_t view, const Mat44& v, uint32_t copy) {
    log(8, reinterpret_cast<uint64_t>(sm), view, 0, copy, &v);
}
void blocks_skeleton_palette_write(void* sm, uint32_t copy) { log(9, reinterpret_cast<uint64_t>(sm), copy); }
void blocks_world_write_units(void* sm, uint32_t copy) { log(10, reinterpret_cast<uint64_t>(sm), copy); }
void blocks_shape_list_build(void* shape, uint32_t copy) { log(11, reinterpret_cast<uint64_t>(shape), copy); }
void blocks_material_copy_write(void* mat, uint32_t copy) { log(12, reinterpret_cast<uint64_t>(mat), copy); }
uint32_t blocks_event_has_listeners(uint64_t, BlocksModel& m) { log(6, mp(m) + 0x90); return (uint32_t)g_has; }
void blocks_event_invoke(uint64_t, BlocksModel& m, const EventRecord* r) {
    uint8_t b[64] = {};
    wrm<uint32_t>(reinterpret_cast<uint64_t>(b), (uint32_t)r->kind);
    wrm<uint32_t>(reinterpret_cast<uint64_t>(b + 4), r->unk_04);
    wrm<uint32_t>(reinterpret_cast<uint64_t>(b + 0x24), r->unk_24);
    wrm<uint64_t>(reinterpret_cast<uint64_t>(b + 8), r->model == &m ? MODEL : 0xbad);
    wrm<uint64_t>(reinterpret_cast<uint64_t>(b + 0x10), reinterpret_cast<uint64_t>(r->instance));
    wrm<uint64_t>(reinterpret_cast<uint64_t>(b + 0x18), r->unk_18);
    wrm<int32_t>(reinterpret_cast<uint64_t>(b + 0x20), r->unk_20);
    wrm<uint64_t>(reinterpret_cast<uint64_t>(b + 0x28), r->unk_28);
    wrm<uint64_t>(reinterpret_cast<uint64_t>(b + 0x30), r->unk_30);
    wrm<uint64_t>(reinterpret_cast<uint64_t>(b + 0x38), r->unk_38);
    log(7, mp(m) + 0x90, 0, 0, 0, b);
}
}  // namespace hr::port::render

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    uint8_t* const data = reinterpret_cast<uint8_t*>(kData);
    if (mmap(data, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t n;
    if (!f || !rd(f, n)) return 2;
    uint32_t bad = 0, bad_log = 0, bad_mem = 0;
    for (uint32_t ci = 0; ci < n; ci++) {
        uint32_t nch;
        if (!rd(f, nch)) return 3;
        std::memset(data, 0, kDataSize);
        std::vector<std::pair<uint64_t, uint32_t>> chunks;
        for (uint32_t c = 0; c < nch; c++) {
            uint64_t a;
            uint32_t len;
            if (!rd(f, a) || !rd(f, len) || a < kData || a + len > kData + kDataSize) return 3;
            if (std::fread(reinterpret_cast<void*>(a), 1, len, f) != len) return 3;
            chunks.push_back({a, len});
        }
        int32_t p[5];
        if (std::fread(p, 4, 5, f) != 5) return 3;
        uint32_t nlog;
        if (!rd(f, nlog)) return 3;
        std::vector<Entry> want(nlog);
        for (auto& e : want)
            if (!rd(f, e.id) || std::fread(e.a, 8, 4, f) != 4 || std::fread(e.extra, 1, 64, f) != 64) return 3;
        std::vector<std::vector<uint8_t>> after;
        for (auto& [a, len] : chunks) {
            after.emplace_back(len);
            if (std::fread(after.back().data(), 1, len, f) != len) return 3;
        }
        const int32_t count = p[0];
        g_cnt[0] = p[1], g_cnt[1] = p[2], g_has = p[3];

        // the typed inputs from the engine layout
        BlocksVtable vt;
        vt.material_count = rdm<uint64_t>(VT + 0xc8);
        vt.shape_count = rdm<uint64_t>(VT + 0x1e8);
        vt.blocks_update = rdm<uint64_t>(VT + 0x2a8);
        vt.pre_update = rdm<uint64_t>(VT + 0x2b0);
        vt.unit_update = rdm<uint64_t>(VT + 0x320);
        static cull::ViewCamera cams[NCAM];
        for (int c = 0; c < NCAM; c++)
            std::memcpy(cams[c].record.view_rows, reinterpret_cast<const void*>(CAMS + 0x100 * c + 0xa8), 0x30);
        static const cull::ViewCamera* camptr[NV][28];
        static cull::CullView views[NV];
        for (int v = 0; v < NV; v++) {
            const uint64_t va = VIEWS + 0x830 * v;
            views[v] = {};
            views[v].view_index = rdm<uint16_t>(va);
            for (int k = 0; k < 28; k++) camptr[v][k] = &cams[(rdm<uint64_t>(va + 0x18 + 8 * k) - CAMS) / 0x100];
            views[v].cameras = camptr[v];
        }
        static block::ShapeItem items[NS];
        for (int s = 0; s < NS; s++) {
            const uint64_t ia = ITEMS + 0x70 * s;
            items[s] = {};
            items[s].copy_count = rdm<uint8_t>(ia + 0xc);
            items[s].per_view = rdm<uint8_t>(ia + 0xd);
            items[s].view_stride = rdm<uint8_t>(ia + 0xf);
            items[s].slots = reinterpret_cast<block::ShapeSlot*>(rdm<uint64_t>(ia + 0x20));
        }
        BlocksModel m;
        m.vtable = &vt;
        m.view_result = rdm<uint32_t>(MODEL + 0xc);
        m.state = rdm<uint16_t>(MODEL + 0x12);
        m.ring = rdm<uint16_t>(MODEL + 0x14);
        m.frame = rdm<uint32_t>(MODEL + 0x18);
        m.camera_index = rdm<uint8_t>(rdm<uint64_t>(MODEL + 0x38) + 0x22);
        m.lod_blocks = reinterpret_cast<const uint8_t*>(rdm<uint64_t>(MODEL + 0x40));
        m.instance_set = reinterpret_cast<const void*>(rdm<uint64_t>(MODEL + 0x48));
        m.shape_model = reinterpret_cast<void*>(MODEL + 0xd8);
        m.billboard = rdm<uint8_t>(MODEL + 0xf1);
        m.shape_count = rdm<uint16_t>(MODEL + 0xf4);
        m.material_count = rdm<uint16_t>(MODEL + 0xf6);
        if (rdm<uint64_t>(MODEL + 0x100) != ITEMS) return 4;
        m.items = items;
        m.materials = reinterpret_cast<uint8_t*>(rdm<uint64_t>(MODEL + 0x108));
        m.material_ptrs = reinterpret_cast<void* const*>(rdm<uint64_t>(MODEL + 0x110));
        m.shapes = reinterpret_cast<void* const*>(rdm<uint64_t>(MODEL + 0x158));
        m.records = reinterpret_cast<BlocksShapeRecord*>(rdm<uint64_t>(MODEL + 0x160));
        std::memcpy(m.offset, reinterpret_cast<const void*>(MODEL + 0x2d0), 12);
        std::memcpy(m.translation, reinterpret_cast<const void*>(MODEL + 0x2ec), 12);
        m.lod_mask = rdm<uint32_t>(MODEL + 0x2f8);
        m.placement_flags = rdm<uint16_t>(MODEL + 0x2fc);
        if (rdm<uint64_t>(MODEL + 0x90) != SINKVT) return 4;
        m.event_invoke = rdm<uint64_t>(SINKVT);
        m.event_has_listeners = rdm<uint64_t>(SINKVT + 0x10);
        BlocksGlobals g;
        g.default_blocks_update = 0x835b8550;    // the image's g_84ca3150 (emu.py reads them)
        g.default_unit_update = 0x835b9b00;      // g_84ca3160
        g.default_shape_count = 0x80517330;      // g_84ca30f8
        g.default_material_count = 0x80519830;   // g_84ca30c8
        g.frame_half = rdm<uint32_t>(CHAIN + 0x38c);
        for (int i = 0; i < 16; i++) g.members.offset[i] = rdm<uint32_t>(TABLE + 0xc * i + 4);
        EventRecord rec;
        rec.unk_04 = rec.unk_24 = 0xa5a5a5a5u;   // emu.py's stack fill: the frame's earlier contents
        g_m = &m;
        g_views = views;
        g_log.clear();
        cull_cpu_shapes_blocks(m, reinterpret_cast<void*>(CTX), rdm<uint32_t>(CTX + 0x3bf8), views, count, g, rec);
        // the words region G writes, back at their engine offsets
        wrm<uint16_t>(MODEL + 0x12, m.state);
        wrm<uint16_t>(MODEL + 0x14, m.ring);
        wrm<uint32_t>(MODEL + 0x18, m.frame);
        wrm<uint32_t>(MODEL + 0x2f8, m.lod_mask);
        wrm<uint16_t>(MODEL + 0x2fc, m.placement_flags);

        bool ok_log = g_log.size() == want.size();
        for (size_t i = 0; ok_log && i < want.size(); i++) {
            Entry w = want[i], gt = g_log[i];
            ok_log = w.id == gt.id && !std::memcmp(w.a, gt.a, sizeof w.a) && !std::memcmp(w.extra, gt.extra, 64);
            if (!ok_log && bad_log < 5)
                std::fprintf(stderr, "case %u log %zu: want id %u %lx %lx %lx %lx got id %u %lx %lx %lx %lx\n", ci, i, w.id,
                             (unsigned long)w.a[0], (unsigned long)w.a[1], (unsigned long)w.a[2], (unsigned long)w.a[3], gt.id,
                             (unsigned long)gt.a[0], (unsigned long)gt.a[1], (unsigned long)gt.a[2], (unsigned long)gt.a[3]);
        }
        if (!ok_log && g_log.size() != want.size() && bad_log < 5)
            std::fprintf(stderr, "case %u log size want %zu got %zu\n", ci, want.size(), g_log.size());
        bool ok_mem = true;
        for (size_t c = 0; c < chunks.size(); c++) {
            const uint8_t* got = reinterpret_cast<const uint8_t*>(chunks[c].first);
            for (uint32_t j = 0; j < chunks[c].second; j++)
                if (got[j] != after[c][j]) {
                    if (ok_mem && bad_mem < 5)
                        std::fprintf(stderr, "case %u mem %lx: want %02x got %02x\n", ci,
                                     (unsigned long)(chunks[c].first + j), after[c][j], got[j]);
                    ok_mem = false;
                }
        }
        bad_log += !ok_log, bad_mem += !ok_mem, bad += !(ok_log && ok_mem);
    }
    std::printf("%u cases, %u differ (log %u, memory %u)\n", n, bad, bad_log, bad_mem);
    return bad ? 1 : 0;
}
