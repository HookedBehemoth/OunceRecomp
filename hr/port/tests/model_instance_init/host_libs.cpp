// gsys::InitModelInstances (libs/src/gsys/gsys_ModelInstanceInit.cpp) with agl::UniformBlock's and QueryBlock's
// allocation (libs/src/agl/agl_UniformBlockAlloc.cpp), and SetupUnit::OnViewParamChanged, against the engine's
// instance_array_init and f_80517430 (emu.py): the heap requests, the flushes, the buffers, the block, the instances, their
// records and spheres or queries, the uniform memory. Floats by tolerance, everything else exact.
// Build and run: LIBS=1 hr/port/tests/run.sh model_instance_init [seed]
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "agl/agl_DrawContext.h"
#include "gsys/gsys_ModelItems.h"

namespace {
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
struct Call {
    uint32_t kind; uint64_t a, b; uint32_t c;
    bool operator==(const Call&) const = default;
};
std::vector<Call> g_calls;
alignas(16) uint8_t g_mem[0x6000], g_data[0x40000], g_small[0x8000];
size_t g_memAt, g_smallAt, g_dataAt;
alignas(16) uint8_t g_heapPool[sizeof(agl::detail::MemoryPoolHeap)];
agl::detail::MemoryPool g_pool;
agl::UniformBlock g_shape;
gsys::SceneList g_scene;
uint32_t g_poolFlags;
int g_heap;
bool close(float a, float b) { return std::fabs(a - b) <= 1e-3f + 1e-5f * std::fabs(b) || std::memcmp(&a, &b, 4) == 0; }
int32_t memAt(const void* p) { return p ? (int32_t)(static_cast<const uint8_t*>(p) - g_mem) : -1; }
}  // namespace

namespace agl {
bool AllocGPUMemBlock(GPUMemBlockBase& block, const GPUMemBlockDesc& d, s32 copies) {
    g_calls.push_back({3, d.size, (uint64_t)d.alignment << 32 | d.kind,
                       (uint32_t)copies | (!std::strcmp(d.pName, "agl::UniformBlock") ? 0x100u : !std::strcmp(d.pName, "agl::cull::OcclusionQuery") ? 0x200u : 0u)});
    if (d.pHeap != &g_heap || d.unk18 || d.unk28) std::abort();
    block.SetUp(g_data + g_dataAt, &g_pool, 0);
    g_dataAt += (d.size * (size_t)copies + 0xff) & ~(size_t)0xff;
    return true;
}
namespace detail {
void InitializeBuffer(void*, BufferOwner, const MemoryPool&, u64 offset, u32 size) { g_calls.push_back({5, offset, size, 0}); }
void FinalizeBuffer(void*, BufferOwner) { std::abort(); }
u64 GetBufferAddress(const void*) { return 0x123400; }
void* AllocHeapMemory(void*, u64 size, s32 alignment) {
    g_calls.push_back({2, size, (uint64_t)alignment, 0});
    void* p = g_small + g_smallAt;
    g_smallAt += (size + 0x1f) & ~(size_t)0xf;
    return std::memset(p, 0xcd, size);
}
void* GetThreadHeap() { std::abort(); }
}  // namespace detail
}  // namespace agl
namespace gsys {
u32 GetMemoryPoolFlags(const agl::detail::MemoryPool&) { return g_poolFlags; }
void FlushMappedRange(const agl::detail::MemoryPool&, u64 offset, u64 size) { g_calls.push_back({4, offset, size, 0}); }
void InvalidateMappedRange(const agl::detail::MemoryPool&, u64, u64) {}
void InitModelInstanceHeap(ModelInstanceHeap&, void*, s64 size, s32 alignment) { g_calls.push_back({1, (uint64_t)size, (uint64_t)alignment, 0}); }
void* AllocFromModelInstanceHeap(ModelInstanceHeap&, u64 size, s32) {
    void* p = g_mem + g_memAt;
    g_memAt += (size + 7) & ~(u64)7;
    return p;
}
const agl::UniformBlock& GetShapeBlock() { return g_shape; }
SceneList& GetSceneList() { return g_scene; }
// (SetupUnit's defaults, not reached)
ModelInstanceSet* CreateModelInstancing(SetupUnit&, const ModelInstancing&, SetupAllocContext*) { std::abort(); }
SetupShapeItem* CreateModelShapeItem(SetupUnit&, s32, void*) { std::abort(); }
SubmeshRun* AllocModelViewRunBuffer(SetupUnit&, void*) { std::abort(); }
}  // namespace gsys

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    auto* pHeapPool = reinterpret_cast<agl::detail::MemoryPoolHeap*>(g_heapPool);
    const void* base = g_data;
    std::memcpy(g_heapPool + 0x18, &base, 8);
    std::memcpy(reinterpret_cast<uint8_t*>(&g_pool) + 0x100, &base, 8);
    const uint32_t poolSerial = 77;
    std::memcpy(reinterpret_cast<uint8_t*>(&g_pool) + 0x10c, &poolSerial, 4);
    std::memcpy(reinterpret_cast<uint8_t*>(&g_pool) + 0x110, &pHeapPool, 8);
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, notices = 0, queries = 0, instances = 0;
    for (uint32_t c = 0; c < n; c++) {
        bool ok = true;
        auto check = [&](bool v, const char* what, int i = -1) {
            if (!v && ok) std::printf("case %u differs: %s %d\n", c, what, i);
            ok = ok && v;
        };
        if (get<uint8_t>() == 1) {
            gsys::SetupUnit unit;
            gsys::ShapeCopyRecord recs[4];
            unit.ring = get<uint16_t>(), unit.shapeCount = get<uint8_t>();
            const int32_t view = get<int32_t>();
            for (auto& r : recs) r.copyMask = get<uint8_t>();
            unit.pCopyRecords = recs;
            unit.OnViewParamChanged(3, 5, view);
            check(unit.ring == get<uint16_t>(), "ring");
            for (auto& r : recs) check(r.copyMask == get<uint8_t>(), "record");
            notices++;
            bad += !ok;
            continue;
        }
        const int count = get<uint8_t>(), views = get<uint8_t>(), copies = get<uint8_t>(), own = get<uint8_t>(), std430 = get<uint8_t>();
        g_poolFlags = get<uint8_t>(), g_scene.instanceSerial = get<uint32_t>();
        const uint32_t size = get<uint32_t>();
        agl::UniformBlockMember members[15];
        for (auto& m : members) m.type = get<uint8_t>();
        for (auto& m : members) m.offset = get<uint32_t>();
        agl::UniformBlockLayout layout;
        layout.pMembers = members;
        g_shape.SetLayout(&layout), g_shape.SetSize(size), g_shape.SetLayoutFlags(std430 ? agl::UniformBlock::LayoutFlag_Std430 : 0);
        gsys::ModelInstance inst[4];
        for (auto& i : inst) {
            rd(i.matrix.m, 48), rd(&i.scale, 12);
            i.flags = get<uint16_t>(), i.ring = get<uint16_t>();
            std::swap(i.flags, i.ring);
        }
        g_calls.clear(), g_memAt = g_smallAt = g_dataAt = 0;
        std::memset(g_mem, 0xcd, sizeof g_mem), std::memset(g_data, 0xee, sizeof g_data);
        gsys::ModelInstanceParams params;
        params.viewCount = views, params.copyCount = (u32)copies, params.ownQueries = (u8)own;
        gsys::SetupAllocContext ctx;
        ctx.pGpuHeap = &g_heap;
        gsys::InitModelInstances(inst, count, params, &ctx);

        std::vector<Call> want(get<uint32_t>());
        for (auto& x : want) x.kind = get<uint32_t>(), x.a = get<uint64_t>(), x.b = get<uint64_t>(), x.c = get<uint32_t>();
        check(want == g_calls, "calls");
        if (want != g_calls) for (size_t i = 0; i < want.size() || i < g_calls.size(); i++) {
            const Call e = i < want.size() ? want[i] : Call{}, l = i < g_calls.size() ? g_calls[i] : Call{};
            if (!(e == l)) { std::printf("  call %zu engine %u %llx %llx %x libs %u %llx %llx %x\n", i, e.kind, (unsigned long long)e.a, (unsigned long long)e.b, e.c, l.kind, (unsigned long long)l.a, (unsigned long long)l.b, l.c); break; }
        }
        check(g_scene.instanceSerial == get<uint32_t>(), "serial");
        uint8_t b[64];
        rd(b, 6);
        check(!std::memcmp(b, g_mem + 8, 6), "block +8");
        const uint64_t cpu = get<uint64_t>();
        uint64_t have;
        std::memcpy(&have, g_mem + 0x18, 8);
        check(cpu ? have - (uint64_t)(uintptr_t)g_data == cpu - 0x120000 : !have, "block cpu address");
        rd(b, 12), check(!std::memcmp(b, g_mem + 0x20, 12), "block range");
        rd(b, 12), check(!std::memcmp(b, g_mem + 0x40, 12), "block size, counts");
        rd(b, 8), check(!std::memcmp(b, g_mem + 0x80, 8), "block address");
        for (int i = 0; i < count; i++) {
            const gsys::ModelInstance& I = inst[i];
            rd(b, 0x3c), check(!std::memcmp(b, I.matrix.m, 0x3c), "instance matrix, scale", i);
            check(get<uint64_t>() == I.outdated, "outdated", i);
            check(get<uint16_t>() == I.index, "index", i), check(get<uint16_t>() == I.flags, "flags", i), check(get<uint16_t>() == I.ring, "ring", i);
            check((const void*)I.pUniformBlock == g_mem, "block", i);
            check(get<int32_t>() == memAt(I.pViewRecords), "records", i);
            check(get<int32_t>() == memAt(I.pWorldSphere), "world sphere", i);
            check(get<int32_t>() == memAt(I.pConditionalBlock), "sphere", i);
            for (int v = 0; v < views; v++) {
                check(get<int32_t>() == memAt(I.pViewRecords[v].pLodSource), "record lod", i);
                const uint8_t* r = reinterpret_cast<const uint8_t*>(&I.pViewRecords[v]);
                rd(b, 0xf), check(!std::memcmp(b, r + 8, 0xf), "record", i);
                rd(b, 0x28), check(!std::memcmp(b, r + 0x18, 0x28), "record queries", i);
            }
            const float* sphere = I.GetComputedSphere();
            if (own == 1) {
                const uint8_t* o = reinterpret_cast<const uint8_t*>(I.pConditionalBlock);
                rd(b, 7), check(!std::memcmp(b, o + 8, 7), "query size", i);
                rd(b, 4), check(!std::memcmp(b, o + 0x10, 4), "query state", i);
                rd(b, 4), check(!std::memcmp(b, o + 0x18, 4), "query flag count", i);
                rd(b, 3), check(!std::memcmp(b, I.pConditionalBlock->pSlotFlags, 3), "query flags", i);
                rd(b, 12), check(!std::memcmp(b, o + 0x30, 12), "query range", i);
                queries++;
            }
            for (int k = 0; k < 4; k++) check(close(sphere[k], get<float>()), "sphere value", i);
            instances++;
        }
        const uint32_t dataSize = get<uint32_t>();
        std::vector<uint8_t> data(dataSize);
        rd(data.data(), dataSize);
        check(dataSize == g_dataAt, "data size");
        for (uint32_t i = 0; i + 4 <= dataSize && ok; i += 4) {
            float a, e;
            std::memcpy(&a, g_data + i, 4), std::memcpy(&e, data.data() + i, 4);
            // (floats: the world matrix, the offset and the translation of an element)
            const uint32_t stride = (size + 0xff) & ~0xffu, at = i % stride;
            const bool isFloat = i < stride * (uint32_t)(copies * count) && (at - members[0].offset < 0x30 || at - members[5].offset < 12 || at - members[7].offset < 12);
            check(isFloat ? close(a, e) : std::memcmp(&a, &e, 4) == 0, "data", (int)i);
        }
        bad += !ok;
    }
    std::printf("notices %u, instances %u, own queries %u\n%u cases, %u differ\n", notices, instances, queries, n, bad);
    return bad != 0;
}
