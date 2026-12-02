// gsys::AllocShapeItemViewLists, AllocModelViewRunBuffer, NotifyModelInstancesChanged (libs/src/gsys/gsys_ShapeBindings.cpp)
// and ShapeOcclusionQuery (gsys_ShapeOcclusionQuery.cpp) against the engine's (emu.py): the memory asked for and what is
// in it. Exact.
// Build and run: LIBS=1 hr/port/tests/run.sh shape_item_alloc [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_ModelItems.h"

namespace {
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
struct Call { uint32_t kind, a, b; };
std::vector<Call> g_calls;
alignas(16) uint8_t g_memory[2][0x1000];
uint8_t g_null;
int block_of(const void* p) { return p == nullptr ? 0xff : (int)((static_cast<const uint8_t*>(p) - g_memory[0]) / 0x1000); }
}  // namespace
namespace gsys {
void* AllocSetupMemory(void*, u64 size, s32 alignment) {
    const size_t k = g_calls.size();
    g_calls.push_back({1, (uint32_t)size, (uint32_t)alignment});
    return (g_null >> k) & 1 ? nullptr : g_memory[k & 1];
}
void FreeSetupMemory(void* p) { g_calls.push_back({2, (uint32_t)block_of(p), 0}); }
u32 GetMaterialOptionBool(const MaterialResource*, const MaterialOptionName& name) {
    if (std::strcmp(name.pText, "gsys_geometry_depth_culling") == 0 && name.length == 27) g_calls.push_back({3, 0, 0});
    return 0;
}
}

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad[4] = {}, count[4] = {};
    for (uint32_t c = 0; c < n; c++) {
        g_calls.clear();
        std::memset(g_memory, 0xa5, sizeof g_memory);
        const uint8_t op = get<uint8_t>();
        const int32_t views = get<int32_t>(), shapes = get<int32_t>();
        g_null = get<uint8_t>();
        const uint8_t k0 = get<uint8_t>();
        gsys::SetupUnit unit;
        gsys::SetupShapeItem item;
        gsys::SetupShapeEntry entries[4];
        gsys::ShapeFile files[4];
        gsys::ShapeLodMesh lods[4][5];
        gsys::ShapeIndexBufferInfo subs[4][5];
        for (int k = 0; k < 4; k++) {
            files[k].lodCount = get<uint8_t>(), files[k].flags = get<uint8_t>(), files[k].pLods = lods[k], entries[k].pShape = &files[k];
            for (int l = 0; l < 5; l++) {
                subs[k][l].size = get<uint32_t>();
                lods[k][l].indexFormat = get<uint32_t>(), lods[k][l].submeshCount = get<uint16_t>(), lods[k][l].pIndexBufferInfo = &subs[k][l];
            }
        }
        unit.viewCount = (uint8_t)views, unit.shapeCount = (uint16_t)shapes, unit.pShapeEntries = entries, item.pModel = &unit, item.shapeIndex = k0;
        bool ok = true;
        std::vector<uint8_t> want;
        auto same = [&](const void* p, size_t size) { want.resize(size); rd(want.data(), size); return size == 0 || !std::memcmp(p, want.data(), size); };
        if (op == 0) {
            gsys::AllocShapeItemViewLists(item, nullptr);
            ok &= (reinterpret_cast<uint8_t*>(item.pViewLists) == g_memory[0]) == get<uint8_t>();
            for (int v = 0; v < views; v++) ok &= same(&item.pViewLists[v], 0x12);
        } else if (op == 1) {
            uint8_t* p = reinterpret_cast<uint8_t*>(gsys::AllocModelViewRunBuffer(unit, nullptr));
            ok &= (p == g_memory[0]) == get<uint8_t>();
            want.resize(0x200), rd(want.data(), 0x200);
            ok &= g_calls.size() == 1 && g_calls[0].a <= 0x200 && !std::memcmp(p, want.data(), g_calls[0].a);
        } else if (op == 2) {
            g_null = get<uint8_t>();
            {
                gsys::ShapeOcclusionQuery query;
                query.Init(nullptr, item, views);
                const uint32_t nv = get<uint32_t>(), nl = get<uint32_t>();
                ok &= (uint32_t)query.views.size() == nv && (uint32_t)query.lodIndexBufferSizes.size() == nl;
                ok &= block_of(query.views.mBuffer) == get<uint8_t>();
                ok &= block_of(query.lodIndexBufferSizes.mBuffer) == get<uint8_t>();
                ok &= same(&query.indexFormat, 12);
                for (uint32_t v = 0; v < nv; v++) ok &= same(&query.views.mBuffer[v], 0x1c);
                ok &= same(query.lodIndexBufferSizes.mBuffer, 8 * nl);
            }
        } else {
            gsys::ModelInstanceSet set;
            unit.baseItemCount = get<int32_t>();
            unit.pInstanceSet = get<uint8_t>() ? &set : nullptr;
            set.count = get<uint16_t>();
            gsys::NotifyModelInstancesChanged(unit);
            ok &= unit.drawItemCount == get<int32_t>();
        }
        std::vector<Call> calls(get<uint32_t>());
        rd(calls.data(), 12 * calls.size());
        ok &= calls.size() == g_calls.size() && (calls.empty() || !std::memcmp(calls.data(), g_calls.data(), 12 * calls.size()));
        count[op]++;
        if (!ok && bad[op]++ < 5) std::printf("case %u: op %u differs (%zu / %zu calls)\n", c, op, g_calls.size(), calls.size());
    }
    const char* kNames[4] = {"the view lists", "the run buffer", "the occlusion query", "the draw item count"};
    for (int i = 0; i < 4; i++) std::printf("%s: %u cases, %u differ\n", kNames[i], count[i], bad[i]);
    return bad[0] + bad[1] + bad[2] + bad[3] != 0;
}
