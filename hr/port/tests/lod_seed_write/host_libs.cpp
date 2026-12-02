// The libs/ variant of shape_block_lod_seed_write: runs nn::g3d::WriteShapeBlockLodSeed (libs/src/g3d/g3d_ShapeObj.cpp)
// on the cases emu.py wrote and compares the shape blocks (the instances' ring blocks and the unit shapes' slots), the
// dirty words, ring states and flags, the unit info's LOD words and the map / flush log of the unit's slots with the
// engine's 0x800a9540. libs takes the placement's BYML values and its model unit already resolved (in the engine: the
// inline dictionary lookups and the controller gates, which emu.py records); the shapes are the engine's ShapeObj layout
// built from the case. The instance's ring is libs' RingBuffer, one buffer per block over the same memory (its map /
// flush calls are not the engine's, whose ring is a CPU pointer: they are left out of the log). Everything is copied
// or converted the same way: the comparison is exact.
// Build and run: LIBS=1 hr/port/tests/run.sh lod_seed_write [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "nn/g3d/g3d_ShapeObj.h"
#include "port/tests/libs_compare.h"

namespace {

constexpr int kEntries = 3, kItems = 4, kSlots = 16, kRsz = 0x200, kIrsz = 0x2000;
constexpr uint64_t kNvn0 = 0x1000, kRing0 = 0x100000;   // the unit slots' handles, the ring blocks' handles
constexpr size_t kWords = (kEntries * kIrsz + kItems * kSlots * kRsz) / 4;

struct LogEntry {
    uint32_t kind;
    uint64_t nvn, off, size;
    bool operator==(const LogEntry&) const = default;
};
std::vector<LogEntry> g_log;
std::vector<uint32_t> g_mem(kWords);
uint32_t g_stride[kEntries];

uint64_t Id(void* pHandle) { return reinterpret_cast<uintptr_t>(pHandle); }
void* Handle(uint64_t id) { return reinterpret_cast<void*>(static_cast<uintptr_t>(id)); }

template <typename T>
void Poke(void* pObject, size_t offset, const T& value) {
    std::memcpy(static_cast<uint8_t*>(pObject) + offset, &value, sizeof value);
}

nn::gfx::Buffer MakeBuffer(uint8_t flags, uint64_t nvn) {
    nn::gfx::Buffer b;
    Poke(&b, 1, flags);
    Poke(&b, 8, nvn);
    return b;
}

float Float(uint32_t w) { float f; std::memcpy(&f, &w, 4); return f; }

FILE* g_in;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, g_in) != 1) std::exit(2);
}

}  // namespace

namespace nn::gfx::detail {
void* MapBufferHandle(void* pHandle) {
    const uint64_t id = Id(pHandle);
    uint8_t* const base = reinterpret_cast<uint8_t*>(g_mem.data());
    if (id >= kRing0) {
        const uint64_t e = (id - kRing0) / kSlots, k = (id - kRing0) % kSlots;
        if (e >= kEntries || (k + 1) * g_stride[e] > kIrsz) std::abort();
        return base + kIrsz * e + g_stride[e] * k;
    }
    g_log.push_back({0, id, 0, 0});
    const uint64_t k = id - kNvn0;
    if (k >= kItems * kSlots) std::abort();
    return base + kEntries * kIrsz + kRsz * k;
}
void FlushBufferHandle(void* pHandle, isize offset, usize size) {
    if (Id(pHandle) < kRing0) g_log.push_back({2, Id(pHandle), (uint64_t)offset, size});
}
void InvalidateBufferHandle(void* pHandle, isize offset, usize size) {
    if (Id(pHandle) < kRing0) g_log.push_back({1, Id(pHandle), (uint64_t)offset, size});
}
}  // namespace nn::gfx::detail

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    g_in = std::fopen(argv[1], "rb");
    if (!g_in) return 2;
    uint32_t n = 0, bad = 0;
    uint32_t paths[3] = {};   // entries written to the instance, to the unit's shapes, without a unit
    rd(&n, 4);
    for (uint32_t ci = 0; ci < n; ci++) {
        uint32_t off2, off14, infoFlags, uDirtyIn[2 * kItems] = {};
        uint8_t defaultCount, instanceSet;
        int32_t count, ne;
        uint16_t shapeCount, uRing;
        float infoBefore[2];
        uint8_t items[kItems][3], slotFlags[kItems][kSlots];
        rd(&off2, 4); rd(&off14, 4);
        rd(&defaultCount, 1); rd(&count, 4); rd(&shapeCount, 2); rd(&uRing, 2); rd(&instanceSet, 1); rd(&infoFlags, 4);
        rd(infoBefore, 8);
        for (int s = 0; s < kItems; s++) { rd(items[s], 3); rd(slotFlags[s], kSlots); }
        uint64_t uDirty[2 * kItems] = {};
        for (int s = 0; s < kItems; s++) rd(&uDirty[2 * s], 8);
        (void)uDirtyIn;
        rd(&ne, 4);

        nn::g3d::ShapeMemberTable table;
        table.offset[nn::g3d::ShapeMemberTable::Member_Seed] = off2;
        table.offset[nn::g3d::ShapeMemberTable::Member_Rows] = off14;

        // The unit: four shapes in the engine's ShapeObj layout (+0x0c the copy count, +0x0d per view, +0x0f the
        // view stride, +0x20 the slots).
        nn::gfx::Buffer slots[kItems][kSlots];
        nn::g3d::ShapeObj shapes[kItems];
        for (int s = 0; s < kItems; s++) {
            for (int k = 0; k < kSlots; k++) slots[s][k] = MakeBuffer(slotFlags[s][k], kNvn0 + kSlots * s + k);
            Poke(&shapes[s], 0x0c, items[s][0]);
            Poke(&shapes[s], 0x0d, items[s][1]);
            Poke(&shapes[s], 0x0f, items[s][2]);
            Poke(&shapes[s], 0x20, static_cast<nn::gfx::Buffer*>(slots[s]));
        }
        nn::g3d::LodSeedUnitInfo info;
        info.flags = infoFlags;
        info.lodStartDistCoef = infoBefore[0];
        info.lodMaxLevelDistScale = infoBefore[1];
        nn::g3d::LodSeedUnit unit;
        unit.shapes.countIsDefault = defaultCount != 0;
        unit.shapes.countOverride = count;
        unit.shapes.ring = uRing;
        unit.shapes.shapeCount = shapeCount;
        unit.shapes.pItems = shapes;
        unit.shapes.pDirty = uDirty;
        unit.pInfo = &info;
        unit.hasInstanceSet = instanceSet != 0;

        nn::g3d::ShapeInstance inst[kEntries];
        nn::g3d::LodSeedPlacement place[kEntries];
        nn::g3d::LodSeedBounds bounds[kEntries];
        nn::g3d::LodSeedEntry entries[kEntries];
        nn::gfx::Buffer ringSlots[kEntries][kSlots];
        nn::g3d::RingBuffer rings[kEntries];
        float spheres[kEntries][4] = {};
        for (int e = 0; e < ne; e++) {
            uint32_t word18, hash, block, pflags, row5[3], gip[4], start, maxScale, unitResolved = 0;
            int32_t fog;
            float radius, scale[3], box[6];
            uint64_t dirty;
            uint16_t index, flags, ring;
            uint8_t hasBounds, resolved;
            rd(&word18, 4); rd(&hash, 4); rd(&radius, 4); rd(scale, 12); rd(&dirty, 8);
            rd(&index, 2); rd(&flags, 2); rd(&ring, 2); rd(&block, 4);
            rd(&pflags, 4); rd(row5, 12); rd(&hasBounds, 1); rd(box, 24); rd(gip, 16); rd(&start, 4); rd(&maxScale, 4);
            rd(&fog, 4); rd(&resolved, 1);
            (void)unitResolved;
            g_stride[e] = (block + 0xff) & ~0xffu;
            for (int k = 0; k < kSlots; k++) ringSlots[e][k] = MakeBuffer(0, kRing0 + kSlots * e + k);
            rings[e].SetSlots(ringSlots[e], kSlots);
            spheres[e][3] = radius;
            inst[e].pRingBuffer = &rings[e];
            inst[e].placementHash = hash;
            inst[e].pSphere = spheres[e];
            for (int i = 0; i < 3; i++) inst[e].scale[i] = scale[i];
            inst[e].dirty = dirty;
            inst[e].ringIndex = index;
            inst[e].flags = flags;
            inst[e].ring = ring;
            for (int i = 0; i < 3; i++) { bounds[e].boxMax[i] = box[i]; bounds[e].boxMin[i] = box[3 + i]; }
            place[e].flags = pflags;
            for (int i = 0; i < 3; i++) place[e].row5[i] = row5[i];
            place[e].pBounds = hasBounds ? &bounds[e] : nullptr;
            place[e].pUnit = resolved ? &unit : nullptr;
            for (int i = 0; i < 4; i++) place[e].generalInstanceParams[i] = Float(gip[i]);
            place[e].lodStartDistCoef = Float(start);
            place[e].lodMaxLevelDistScale = Float(maxScale);
            place[e].waterFogType = fog;
            entries[e].pInstance = &inst[e];
            entries[e].pPlacement = &place[e];
            entries[e].word18 = word18;
            paths[!resolved ? 2 : instanceSet ? 0 : 1]++;
        }
        uint32_t salt;
        rd(&salt, 4);
        for (size_t i = 0; i < kWords; i++) g_mem[i] = static_cast<uint32_t>(i * 0x9e3779b1u + salt);
        std::vector<uint32_t> want = g_mem;
        uint32_t nChanged;
        rd(&nChanged, 4);
        for (uint32_t i = 0; i < nChanged; i++) {
            uint32_t at, w;
            rd(&at, 4); rd(&w, 4);
            if (at >= kWords) return 2;
            want[at] = w;
        }
        uint16_t wantRing;
        float wantInfo[2];
        uint64_t wantUDirty[kItems];
        rd(&wantRing, 2); rd(wantInfo, 8);
        for (int s = 0; s < kItems; s++) rd(&wantUDirty[s], 8);
        std::vector<uint32_t> got, wantObj;
        for (int e = 0; e < ne; e++) {
            uint64_t d; uint16_t f; uint32_t p;
            rd(&d, 8); rd(&f, 2); rd(&p, 4);
            wantObj.insert(wantObj.end(), {(uint32_t)d, (uint32_t)(d >> 32), f, p});
        }
        uint32_t nLog;
        rd(&nLog, 4);
        std::vector<LogEntry> wantLog(nLog);
        for (auto& l : wantLog) { rd(&l.kind, 4); rd(&l.nvn, 8); rd(&l.off, 8); rd(&l.size, 8); }

        nn::g3d::LodSeedList list;
        list.count = ne;
        list.pEntries = entries;
        g_log.clear();
        nn::g3d::WriteShapeBlockLodSeed(list, table);

        for (int e = 0; e < ne; e++)
            got.insert(got.end(), {(uint32_t)inst[e].dirty, (uint32_t)(inst[e].dirty >> 32), inst[e].flags,
                                   place[e].flags});
        uint32_t gotInfo[2], wInfo[2];
        std::memcpy(gotInfo, &info.lodStartDistCoef, 4);
        std::memcpy(gotInfo + 1, &info.lodMaxLevelDistScale, 4);
        std::memcpy(wInfo, wantInfo, 8);
        got.insert(got.end(), {unit.shapes.ring, gotInfo[0], gotInfo[1]});
        wantObj.insert(wantObj.end(), {wantRing, wInfo[0], wInfo[1]});
        for (int s = 0; s < kItems; s++) {
            got.insert(got.end(), {(uint32_t)uDirty[2 * s], (uint32_t)(uDirty[2 * s] >> 32)});
            wantObj.insert(wantObj.end(), {(uint32_t)wantUDirty[s], (uint32_t)(wantUDirty[s] >> 32)});
        }
        const bool blocksDiffer = g_mem != want;
        const bool objDiffer = got != wantObj;
        const bool logDiffer = g_log != wantLog;
        if (blocksDiffer || objDiffer || logDiffer) {
            if (bad++ < 10) {
                std::printf("case %u differs (entries %d, blocks %d, objects %d, log %d: %zu / %zu)\n", ci, ne,
                            blocksDiffer, objDiffer, logDiffer, g_log.size(), wantLog.size());
                for (size_t i = 0; i < kWords && blocksDiffer; i++)
                    if (g_mem[i] != want[i]) { std::printf("  word %zu: %08x / %08x\n", i, g_mem[i], want[i]); break; }
                for (size_t i = 0; i < got.size() && objDiffer; i++)
                    if (got[i] != wantObj[i]) std::printf("  object word %zu: %08x / %08x\n", i, got[i], wantObj[i]);
            }
        }
    }
    std::printf("entries: %u to the instance, %u to the unit's shapes, %u without a unit\n", paths[0], paths[1],
                paths[2]);
    libs_compare::summary(n, bad, 0);
    return bad != 0;
}
