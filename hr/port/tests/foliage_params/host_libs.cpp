// gsys::VegetationManager's parameter packing (libs/src/gsys/gsys_FoliageParam.cpp) against the engine's packers
// (emu.py): the case's memory mapped at the engine's addresses, libs run on it in place, all of it compared after.
// Every word must be equal, but for a float within the tolerance (libs does not fuse the multiply and add).
// Build and run: LIBS=1 hr/port/tests/run.sh foliage_params [seed]
#include <sys/mman.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../libs_compare.h"
#include "gsys/gsys_FoliageParam.h"
#include "gsys/gsys_Env.h"

// (the test never writes the environment block)
void gsys::RmViewRecord::WriteEnvBlock(s32) { std::abort(); }

namespace {
constexpr uint64_t kBase = 0x10000000, kSize = 0x100000;
constexpr uint64_t kStride8 = 0x834b03d0, kStrideC = 0x834afa30, kStride10 = 0x834aff20;   // the arrays' getters
uint64_t q(uint64_t a) { uint64_t v; std::memcpy(&v, reinterpret_cast<const void*>(a), 8); return v; }
struct Block { uint64_t at; uint32_t size, kind; };
// Whether a word of the two leaf blocks is four packed bytes (member 1's records: 0x40 bytes, the first 0x20 of them
// bytes; 0x90 bytes, the first 8)
bool packed(uint64_t manager, const Block& b, uint64_t at) {
    if (b.kind != 1 && b.kind != 2) return false;
    const uint64_t layout = q(manager + (b.kind == 1 ? 0x130 : 0x1b8) + 0x10);
    const uint64_t member = b.at + static_cast<uint32_t>(q(q(layout) + 12 + 4));
    if (at < member) return false;
    return b.kind == 1 ? (at - member) % 0x40 < 0x20 : (at - member) % 0x90 < 8;
}
uint32_t w(const unsigned char* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
}  // namespace

const void* agl::utl::CastParameterObject(const void* pObject, const ParameterTypeId&) {
    return reinterpret_cast<const void*>(q(reinterpret_cast<uint64_t>(pObject) + 8));
}
const void* gsys::GetOwnArrayElement(const FoliageParamArray& array, s32 index) {
    const uint64_t getter = q(reinterpret_cast<uint64_t>(array.pVtable) + 0x78);
    const size_t stride = getter == kStride8 ? 8 : getter == kStrideC ? 0xc : getter == kStride10 ? 0x10 : 0;
    if (stride == 0) std::abort();
    return static_cast<const char*>(array.pElements) + stride * (index < array.ownCount ? index : 0);
}
namespace gsys {
// (no block has a memory pool)
u32 GetMemoryPoolFlags(const agl::detail::MemoryPool&) { std::abort(); }
void FlushMappedRange(const agl::detail::MemoryPool&, u64, u64) { std::abort(); }
const agl::utl::ParameterTypeId FoliageResModColor::TypeId, FoliageResShapeParamEx::TypeId, FoliageResShootBranch::TypeId,
    FoliageResShootLeaf::TypeId, FoliageResDefaultLeaf::TypeId, FoliageResFlower::TypeId, FoliageResTexture::TypeId, FoliageResTexSet::TypeId,
    FoliageResTexArray::TypeId;
}

int main(int argc, char** argv) {
    auto* mem = static_cast<unsigned char*>(mmap(reinterpret_cast<void*>(kBase), kSize, PROT_READ | PROT_WRITE,
                                                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0));
    std::FILE* f = argc < 2 ? nullptr : std::fopen(argv[1], "rb");
    unsigned n, bad = 0, words = 0;
    if (reinterpret_cast<uint64_t>(mem) != kBase || !f || std::fread(&n, 4, 1, f) != 1) return 2;
    for (unsigned c = 0; c < n; c++) {
        struct { uint64_t which, manager; uint32_t size, blocks; } h;
        if (std::fread(&h, sizeof h, 1, f) != 1) return 2;
        std::vector<Block> blocks(h.blocks);
        std::vector<unsigned char> before(h.size), after(h.size);
        if (std::fread(blocks.data(), sizeof(Block), h.blocks, f) != h.blocks) return 2;
        if (std::fread(before.data(), 1, h.size, f) != h.size || std::fread(after.data(), 1, h.size, f) != h.size) return 2;
        std::memcpy(mem, before.data(), h.size);
        // the blocks' host class for the call
        const uint64_t at[] = {0xa8, 0x130, 0x1b8, 0x250, 0x2d8, 0x4f8, 0x580, 0x610};
        uint64_t saved[8];
        const agl::UniformBlock host;
        for (int k = 0; k < 8; k++) {
            saved[k] = q(h.manager + at[k]);
            std::memcpy(reinterpret_cast<void*>(h.manager + at[k]), &host, 8);
        }
        auto& manager = *reinterpret_cast<gsys::VegetationManager*>(h.manager);
        if (h.which == 0) manager.UpdateShootBranchParams();
        else if (h.which == 1) manager.UpdateShootLeafParams();
        else if (h.which == 2) manager.UpdateFlowerParams();
        else if (h.which == 6) manager.UpdateDefault4LeafParams();
        else if (h.which == 7) manager.UpdateDefault8LeafParams();
        else manager.UpdateTexSetParams();
        for (int k = 0; k < 8; k++) std::memcpy(reinterpret_cast<void*>(h.manager + at[k]), &saved[k], 8);
        bool ok = true;
        for (uint32_t o = 0; o < h.size; o += 4) {
            const uint32_t g = w(mem + o), e = w(after.data() + o);
            if (e != w(before.data() + o)) words++;
            if (g == e) continue;
            const Block* b = nullptr;
            for (const Block& k : blocks)
                if (kBase + o >= k.at && kBase + o < k.at + k.size) b = &k;
            if (b && b->kind <= 5 && !packed(h.manager, *b, kBase + o) && libs_compare::near(g, e)) continue;
            if (ok && bad < 8)
                std::printf("case %u (%u): block kind %d +%llx: %08x, engine %08x\n", c, (unsigned)h.which, b ? (int)b->kind : -1,
                            (unsigned long long)(b ? kBase + o - b->at : o), g, e);
            ok = false;
        }
        bad += !ok;
    }
    std::printf("%u cases (%u words written): %u differ\n", n, words, bad);
    return bad != 0;
}
