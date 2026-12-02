// The libs/ variant of host.cpp: runs gsys::CullCpuShapesBlocks (libs/src/gsys/gsys_ShapeCull.cpp, region G) on the
// cases emu.py wrote and compares it with the engine's region G: the hook log (ids, arguments, the billboard matrix and
// the event record, its unwritten words +0x04 and +0x24 included: the stack fill) and the data region chunks after the
// run, bitwise. The views (gsys::ModelView, 0x830 each), their cameras (gsys::ViewCamera, the view rows at +0xa8) and
// the shape records (gsys::BlocksShapeRecord) are used in place; the model is a host gsys::BlocksModel loaded from
// the engine layout, its words written back after the run. Its virtuals log the engine's vfuncs when the case's
// vtable slot is not the image's default (and run libs' default otherwise); the shape slots (0x48 each) are host
// BlocksShapeSlot objects whose Map / Flush / Release log gfx_buffer_map / flush / f_80021a00 with the slot's engine
// address; the event sink logs its +0x10 / +0 vfuncs.
// Build and run: LIBS=1 hr/port/tests/run.sh cull_shapes_blocks [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_ShapeCull.h"

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x40000;
constexpr uint64_t MODEL = 0x10000000, VT = 0x10001000, CTX = 0x10002000, VIEWS = 0x10006000;
constexpr uint64_t ITEMS = 0x1000e000, SLOTS = 0x1000f000, BUFS = 0x10012000, TABLE = 0x1001a000, CHAIN = 0x1001a400,
                   SINKVT = 0x1001b000;
constexpr uint64_t STUBS = 0x20100000, S_SCNT = STUBS + 0x20;
constexpr int NS = 6, NSLOT = 16;
constexpr uint64_t kSlotSize = 0x48;
// the image's defaults (g_84ca3150 / g_84ca3160 / g_84ca30f8 / g_84ca30c8; emu.py reads them)
constexpr uint64_t kDefaultBlocksUpdate = 0x835b8550, kDefaultUnitUpdate = 0x835b9b00;
constexpr uint64_t kDefaultShapeCount = 0x80517330, kDefaultMaterialCount = 0x80519830;

template <class T> T rdm(uint64_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
template <class T> void wrm(uint64_t a, T v) { std::memcpy(reinterpret_cast<void*>(a), &v, sizeof v); }
template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }

struct Entry {
    uint32_t id;
    uint64_t a[4];
    uint8_t extra[64];
};

std::vector<Entry> g_log;
int32_t g_cnt[2], g_has;
const gsys::ModelView* g_views;

void log(uint32_t id, uint64_t a0, uint64_t a1 = 0, uint64_t a2 = 0, uint64_t a3 = 0, const void* extra = nullptr) {
    Entry e{id, {a0, a1, a2, a3}, {}};
    if (extra) std::memcpy(e.extra, extra, 64);
    g_log.push_back(e);
}

// The engine slots as host slots, one per 0x48 (the items index their slot arrays as gsys::BlocksShapeSlot, so the
// host slot adds no fields: its engine address is its place in the array)
struct HostSlot;
extern HostSlot g_slots[];
struct HostSlot final : gsys::BlocksShapeSlot {
    uint64_t Guest() const;
    u8* Map() override {
        log(13, Guest());
        return reinterpret_cast<u8*>(BUFS + 0x100 * ((Guest() - SLOTS) / kSlotSize));
    }
    void Flush(u64 offset, u64 size) override { log(14, Guest(), offset, size); }
    void Release() override { log(15, Guest()); }
};
static_assert(sizeof(HostSlot) == sizeof(gsys::BlocksShapeSlot));
// with room past the last engine slot for an index the items' strides can reach
HostSlot g_slots[NS * NSLOT * 2];
uint64_t HostSlot::Guest() const { return SLOTS + kSlotSize * static_cast<uint64_t>(this - g_slots); }

struct HostSink final : gsys::ShapeEventSink {
    bool HasListeners() const override {
        log(6, MODEL + 0x90);
        return (g_has & 1) != 0;
    }
    void Invoke(const gsys::ShapeEventRecord& r) override;
};

struct HostModel final : gsys::BlocksModel {
    uint64_t material_count_fn = 0, shape_count_fn = 0, blocks_update_fn = 0, unit_update_fn = 0;
    int32_t CountCall(uint64_t fn) const {
        const int k = fn == S_SCNT ? 0 : 1;
        log(3 + k, MODEL);
        return g_cnt[k];
    }
    s32 GetMaterialCount() const override {
        return material_count_fn == kDefaultMaterialCount ? gsys::BlocksModel::GetMaterialCount()
                                                          : CountCall(material_count_fn);
    }
    s32 GetShapeCount() const override {
        return shape_count_fn == kDefaultShapeCount ? gsys::BlocksModel::GetShapeCount() : CountCall(shape_count_fn);
    }
    void PreUpdate(void* ctx) override { log(1, MODEL, reinterpret_cast<uint64_t>(ctx)); }
    void UpdateBlocks(void* ctx, const gsys::ModelView* views, s32 count, const gsys::BlocksGlobals& g,
                      gsys::ShapeEventRecord& rec) override {
        if (blocks_update_fn == kDefaultBlocksUpdate) return gsys::BlocksModel::UpdateBlocks(ctx, views, count, g, rec);
        log(2, MODEL, reinterpret_cast<uint64_t>(ctx), views == g_views ? VIEWS : 0xbad, (uint32_t)count);
    }
    void UpdateUnits(const gsys::BlocksGlobals& g) override {
        if (unit_update_fn == kDefaultUnitUpdate) return gsys::BlocksModel::UpdateUnits(g);
        log(5, MODEL);
    }
    void WriteWorldBillboard(void* sm, u32 view, const f32 colMajor[16], u32 copy) override {
        log(8, reinterpret_cast<uint64_t>(sm), view, 0, copy, colMajor);
    }
    void WriteSkeletonPalette(void* sm, u32 copy) override { log(9, reinterpret_cast<uint64_t>(sm), copy); }
    void WriteWorldUnits(void* sm, u32 copy) override { log(10, reinterpret_cast<uint64_t>(sm), copy); }
    void BuildShapeList(void* shape, u32 copy) override { log(11, reinterpret_cast<uint64_t>(shape), copy); }
    void WriteMaterialCopy(void* mat, u32 copy) override { log(12, reinterpret_cast<uint64_t>(mat), copy); }
};
const HostModel* g_m;

void HostSink::Invoke(const gsys::ShapeEventRecord& r) {
    static_assert(sizeof(gsys::ShapeEventRecord) >= 64);
    uint8_t b[64];
    std::memcpy(b, &r, 64);
    wrm<uint64_t>(reinterpret_cast<uint64_t>(b + 8), r.pModel == g_m ? MODEL : 0xbad);
    log(7, MODEL + 0x90, 0, 0, 0, b);
}

}  // namespace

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

        // the shape items (0x70 each): their slot arrays as host slots
        static gsys::BlocksShapeItem items[NS];
        for (int s = 0; s < NS; s++) {
            const uint64_t ia = ITEMS + 0x70 * s;
            items[s] = {};
            items[s].copyCount = rdm<uint8_t>(ia + 0xc);
            items[s].perView = rdm<uint8_t>(ia + 0xd);
            items[s].viewStride = rdm<uint8_t>(ia + 0xf);
            const uint64_t sa = rdm<uint64_t>(ia + 0x20);
            if (sa && (sa < SLOTS || (sa - SLOTS) % kSlotSize || (sa - SLOTS) / kSlotSize >= NS * NSLOT)) return 4;
            items[s].pSlots = sa ? &g_slots[(sa - SLOTS) / kSlotSize] : nullptr;
        }
        HostModel m;
        m.material_count_fn = rdm<uint64_t>(VT + 0xc8);
        m.shape_count_fn = rdm<uint64_t>(VT + 0x1e8);
        m.blocks_update_fn = rdm<uint64_t>(VT + 0x2a8);
        m.unit_update_fn = rdm<uint64_t>(VT + 0x320);
        m.viewResult = rdm<uint32_t>(MODEL + 0xc);
        m.state = rdm<uint16_t>(MODEL + 0x12);
        m.ring = rdm<uint16_t>(MODEL + 0x14);
        m.frame = rdm<uint32_t>(MODEL + 0x18);
        m.cameraIndex = rdm<uint8_t>(rdm<uint64_t>(MODEL + 0x38) + 0x22);
        m.pLodBlocks = reinterpret_cast<const u8*>(rdm<uint64_t>(MODEL + 0x40));
        m.pInstanceSet = reinterpret_cast<const void*>(rdm<uint64_t>(MODEL + 0x48));
        m.pShapeModel = reinterpret_cast<void*>(MODEL + 0xd8);
        m.billboard = rdm<uint8_t>(MODEL + 0xf1);
        m.shapeCount = rdm<uint16_t>(MODEL + 0xf4);
        m.materialCount = rdm<uint16_t>(MODEL + 0xf6);
        if (rdm<uint64_t>(MODEL + 0x100) != ITEMS) return 4;
        m.pItems = items;
        m.pMaterials = reinterpret_cast<u8*>(rdm<uint64_t>(MODEL + 0x108));
        m.ppMaterials = reinterpret_cast<void* const*>(rdm<uint64_t>(MODEL + 0x110));
        m.ppShapes = reinterpret_cast<void* const*>(rdm<uint64_t>(MODEL + 0x158));
        m.pRecords = reinterpret_cast<gsys::BlocksShapeRecord*>(rdm<uint64_t>(MODEL + 0x160));
        std::memcpy(m.offset, reinterpret_cast<const void*>(MODEL + 0x2d0), 12);
        std::memcpy(m.translation, reinterpret_cast<const void*>(MODEL + 0x2ec), 12);
        m.lodMask = rdm<uint32_t>(MODEL + 0x2f8);
        m.placementFlags = rdm<uint16_t>(MODEL + 0x2fc);
        if (rdm<uint64_t>(MODEL + 0x90) != SINKVT) return 4;
        HostSink sink;
        m.pEventSink = &sink;
        gsys::BlocksGlobals g;
        g.frameHalf = rdm<uint32_t>(CHAIN + 0x38c);
        for (int i = 0; i < 16; i++) g.members.offset[i] = rdm<uint32_t>(TABLE + 0xc * i + 4);
        gsys::ShapeEventRecord rec;
        rec.unk04 = rec.unk24 = 0xa5a5a5a5u;  // emu.py's stack fill: the frame's earlier contents
        const auto* views = reinterpret_cast<const gsys::ModelView*>(VIEWS);
        g_m = &m;
        g_views = views;
        g_log.clear();
        gsys::CullCpuShapesBlocks(m, reinterpret_cast<void*>(CTX), rdm<uint32_t>(CTX + 0x3bf8), views, count, g, rec);
        // the words region G writes, back at their engine offsets
        wrm<uint16_t>(MODEL + 0x12, m.state);
        wrm<uint16_t>(MODEL + 0x14, m.ring);
        wrm<uint32_t>(MODEL + 0x18, m.frame);
        wrm<uint32_t>(MODEL + 0x2f8, m.lodMask);
        wrm<uint16_t>(MODEL + 0x2fc, m.placementFlags);

        bool ok_log = g_log.size() == want.size();
        for (size_t i = 0; ok_log && i < want.size(); i++) {
            const Entry &w = want[i], &gt = g_log[i];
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
