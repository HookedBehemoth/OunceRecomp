// gsys::SetupShapeItem::InitBindings (libs/src/gsys/gsys_ShapeBindings.cpp), ShapeOcclusionQuery::ResolveIndexStream
// (gsys_ShapeOcclusionQuery.cpp) and nn::g3d::ResShaderProgram::FindStorageBlockLocation (libs/src/g3d) against the
// engine's draw_binding_entries_init and its callees (emu.py): the item, its entries byte for byte (programs as their
// index), the view caches, the query, the allocations. Exact.
// Build and run: LIBS=1 hr/port/tests/run.sh shape_bindings [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <vector>

#include "agl/agl_GPUMemBlock.h"
#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_ModelItems.h"

namespace {
constexpr int kS = 23;
constexpr uint64_t kProgram = 0x100000 + 0x1000 * 3;   // (emu.py's PROG)
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
using nn::util::ResDic;
struct Str { uint16_t length; char text[62]; };
std::deque<Str> g_strings;
std::deque<std::vector<uint64_t>> g_dics;
const ResDic* dic() {
    const int n = get<int32_t>();
    ResDic* d = reinterpret_cast<ResDic*>(g_dics.emplace_back(2 + 2 * (size_t)(n + 1)).data());
    d->count = n;
    for (int i = 0; i <= n; i++) {
        d->entries[i].refBit = get<int32_t>(), d->entries[i].children[0] = get<uint16_t>(), d->entries[i].children[1] = get<uint16_t>();
        Str& s = g_strings.emplace_back();
        s = {}, s.length = get<uint8_t>(), rd(s.text, s.length);
        d->entries[i].pKey = reinterpret_cast<const nn::util::ResString*>(&s);
    }
    return d;
}
alignas(16) uint8_t g_memory[0x1000];
uint32_t g_size, g_align;
struct Block { uint32_t size; uint64_t heap; uint32_t alignment, kind; uint64_t unk18; bool name; uint64_t unk28; uint32_t copies; } g_block;
}  // namespace
namespace gsys {
void* AllocSetupMemory(void*, u64 size, s32 alignment) { return g_size = (uint32_t)size, g_align = (uint32_t)alignment, g_memory; }
}
namespace agl {
bool AllocGPUMemBlock(GPUMemBlockBase&, const GPUMemBlockDesc& d, s32 copies) {
    g_block = {d.size, (uint64_t)(uintptr_t)d.pHeap, d.alignment, d.kind, d.unk18, std::strcmp(d.pName, "gsys::ShapeDL") == 0, d.unk28, (uint32_t)copies};
    return true;
}
}

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, streams = 0, variations = 0;
    for (uint32_t c = 0; c < n; c++) {
        g_strings.clear(), g_dics.clear(), g_size = g_align = 0, g_block = {};
        auto pRes = std::make_unique<gsys::ShapeResource>();
        gsys::ShapeResource& res = *pRes;
        res.cacheCount = get<uint8_t>(), res.cacheDataSize = get<uint16_t>(), res.entryBlockSize = get<uint32_t>();
        const uint8_t views = get<uint8_t>(), ptrs = get<uint8_t>(), shape = get<uint8_t>(), mat = get<uint8_t>(), setp = get<uint8_t>();
        res.unk66c = get<uint32_t>();
        const uint32_t path = get<uint32_t>();
        const uint16_t kind = get<uint16_t>();
        const uint8_t b58 = get<uint8_t>(), flags59 = get<uint8_t>();
        const int32_t fmt = get<int32_t>();
        nn::g3d::ResShaderProgram programs[2];
        nn::g3d::ResShadingModelData models[2];
        uint8_t cols[2][8];
        uint32_t rows[2][64];
        for (int p = 0; p < 2; p++) {
            const bool has = get<uint8_t>();
            models[p].stageCount = get<uint8_t>(), models[p].rowSize = get<uint8_t>();
            rd(cols[p], 8), rd(rows[p], 256);
            const ResDic* d = dic();
            models[p].pStorageBlockDic = has ? d : nullptr, models[p].pStageColumns = cols[p];
            programs[p].pStorageBlockSlots = rows[p], programs[p].pModel = &models[p];
        }
        gsys::ShapeProgramState states[2];
        for (int i = 0; i < kS; i++) {
            gsys::ShapeProgramSlot& s = res.slots[i];
            const int8_t prog = get<int8_t>();
            s.owner = get<uint8_t>();
            s.pProgram = prog < 0 ? nullptr : &programs[prog];
            s.pProgramObject = reinterpret_cast<const void*>((uintptr_t)get<uint32_t>());
            const int8_t state = get<int8_t>();
            s.pState = state < 0 ? nullptr : &states[state];
            res.slotEntries[i] = get<int8_t>();
        }
        res.entryCount = get<uint8_t>();
        gsys::SetupUnit unit;
        gsys::SetupShapeItem item;
        item.entryCount = get<uint8_t>();
        states[0].flags = get<uint8_t>(), states[1].flags = get<uint8_t>();
        uint8_t caches[3][0x78] = {};
        for (auto& v : caches) v[0x74] = get<uint8_t>();
        gsys::MaterialResource material;
        material.flags158 = get<uint8_t>(), material.unk15a = get<uint8_t>(), material.unk15b = get<uint8_t>(), material.layer = get<int8_t>(), get<uint8_t>();
        alignas(16) uint8_t ents[0x800];
        rd(ents, sizeof ents), rd(g_memory + 0x40, 0x800);
        gsys::PassMaterialSet set;
        set.viewCount = views, set.pViewCaches = reinterpret_cast<gsys::ShapeViewCache*>(caches[0]);
        gsys::ShapeFile file;
        file.pResource = &res;
        gsys::SetupShapeEntry entries[3];
        entries[shape].pShape = &file;
        gsys::MaterialShading shading;
        shading.pParams = &material;
        gsys::Material mats[3];
        const gsys::Material* matPtrs[3] = {&mats[2], &mats[1], &mats[0]};
        mats[ptrs ? 2 - mat : mat].pShading = &shading;
        unit.pMaterialSet = setp ? &set : nullptr, unit.pShapeEntries = entries, unit.pMaterials = mats, unit.ppMaterials = ptrs ? matPtrs : nullptr;
        item.pModel = &unit, item.shapeIndex = shape, item.materialIndex = mat, item.kindFlags = kind, item.pathFlags = path;
        item.stateFlags = b58, item.bindingFlags = flags59, item.entryStride = (uint8_t)(0x10 + 0x10 * res.cacheCount), item.pEntries = ents;
        std::memcpy(item.slotEntries, res.slotEntries, kS);
        gsys::ShapeOcclusionQuery query;
        query.indexFormat = fmt, query.indexStreamLocation = 0x5555;
        item.pOcclusionQuery = fmt == -100 ? nullptr : &query;
        uint8_t passes[15];
        gsys::SetupAllocContext ctx;
        ctx.pGpuHeap = reinterpret_cast<void*>(0x77770000ull);
        item.InitBindings(&ctx);

        bool ok = item.unk10 == get<uint32_t>();
        ok &= item.kindFlags == get<uint16_t>();
        rd(passes, 15);
        int8_t slots[kS];
        rd(slots, kS);
        // (a kept entry list keeps its slots)
        ok &= !std::memcmp(passes, item.passSlots, 15) && !std::memcmp(slots, item.slotEntries, kS);
        const uint32_t wantPath = get<uint32_t>();
        ok &= item.pathFlags == wantPath;
        ok &= item.stateFlags == get<uint8_t>();
        const uint8_t want59 = get<uint8_t>();
        ok &= item.bindingFlags == want59;
        variations += (want59 >> 2) & 1, streams += (wantPath >> 3) & 1;
        ok &= item.entryCount == get<uint8_t>();
        ok &= item.entryStride == get<uint8_t>();
        const uint8_t where = get<uint8_t>();
        ok &= item.pEntries == (where == 0 ? nullptr : where == 1 ? ents : where == 2 ? g_memory + 0x40 : nullptr) && where < 3;
        ok &= (item.pShape == &res) == get<uint8_t>();
        ok &= (item.pMaterialResource == &material) == get<uint8_t>();
        for (auto& v : caches) ok &= v[0x74] == get<uint8_t>();
        const int32_t wantFormat = get<int32_t>();
        const uint32_t wantLocation = get<uint32_t>();
        if (item.pOcclusionQuery) ok &= query.indexFormat == wantFormat && query.indexStreamLocation == wantLocation;
        ok &= g_size == get<uint32_t>();
        ok &= g_align == get<uint32_t>();
        Block b;
        b.size = get<uint32_t>(), b.heap = get<uint64_t>(), b.alignment = get<uint32_t>(), b.kind = get<uint32_t>(), b.unk18 = get<uint64_t>();
        b.name = get<uint64_t>() == 0x83d6e7b1, b.unk28 = get<uint64_t>(), b.copies = get<uint32_t>();
        ok &= b.size == g_block.size && b.heap == g_block.heap && b.alignment == g_block.alignment && b.kind == g_block.kind && b.unk18 == g_block.unk18 &&
              b.name == g_block.name && b.unk28 == g_block.unk28 && b.copies == g_block.copies;
        uint8_t header[3], body[0x800], mine[0x800] = {};
        rd(header, 3), rd(body, sizeof body);
        if (where == 2) ok &= !std::memcmp(g_memory + 0x38, header, 3);
        if (item.pEntries) std::memcpy(mine, item.pEntries, sizeof mine);
        for (int e = 0; item.pEntries && e < item.entryCount; e++) {
            uint64_t p;
            std::memcpy(&p, mine + item.entryStride * e, 8);
            for (int k = 0; k < 2; k++) {
                if (p == (uint64_t)(uintptr_t)&programs[k]) {
                    p = kProgram + 0x40 * k;
                    std::memcpy(mine + item.entryStride * e, &p, 8);
                    break;
                }
            }
        }
        ok &= !std::memcmp(mine, body, sizeof mine);
        if (!ok && bad++ < 10) std::printf("case %u: flags %x where %u kind %x path %x/%x location %x/%x\n", c, flags59, where, item.kindFlags, item.pathFlags, wantPath, query.indexStreamLocation, wantLocation);
    }
    std::printf("%u cases, %u differ\n%u with the index stream, %u with a variation\n", n, bad, streams, variations);
    return bad != 0;
}
