// Compares gsys::SceneShadingAnalyzer::Update (libs/src/gsys/gsys_SceneShadingAnalyzer.cpp) with the engine's
// exposure_light_readback from emu.py, in place.
// -fno-devirtualize (tests_libs.tsv): the blocks are members, so the compiler would call their functions past the table.
// Coverage 973 / 973. Twenty-three planted bugs noticed.
// Build and run: LIBS=1 hr/port/tests/run.sh scene_shading_analyzer [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_SceneShadingAnalyzer.h"

using namespace arena;

enum Tag : uint32_t { T_INVALIDATE = 1, T_READ };

namespace {
struct StorageBlock final : agl::ShaderStorageBlock {
    u32 GetAlignment() const override { return g_align; }
};
struct ReadBlock final : agl::ShaderStorageBlock {
    u32 GetAlignment() const override { return g_align; }
    void BeginCpuRead(u32 size) const override { next(T_READ, {u(this), size}); }
};
void fix(const void* pBlock) {
    static const StorageBlock plain;
    static const ReadBlock read;
    // (a logging slot is one of emu.py's stubs, not the image's function)
    const bool logs = at<uint64_t>(at<uint64_t>(u(pBlock)) + 0x40) < 0x40000000;
    put_vtable(u(pBlock), logs ? static_cast<const void*>(&read) : &plain);
}
}  // namespace

namespace agl::utl {
const void* CastParameterObject(const void* pObject, const ParameterTypeId&) { return at<const void*>(u(pObject) + 8); }
}  // namespace agl::utl
namespace agl::detail {
void InvalidateMappedRange(MemoryPool* pPool, s64 offset, s64 size) {
    next(T_INVALIDATE, {u(pPool), static_cast<uint64_t>(offset), static_cast<uint64_t>(size)});
}
}  // namespace agl::detail

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        auto& analyzer = at<gsys::SceneShadingAnalyzer>(k.a[0]);
        fix(&analyzer.sumsA);
        fix(&analyzer.tint);
        fix(&analyzer.sumsB);
        fix(&analyzer.sumsC);
        block(&analyzer.light);
        analyzer.Update(static_cast<u32>(k.a[1]), at<gsys::EnvPlayer>(at<uint64_t>(kData + 8)));
        for (const auto* p : {&analyzer.averageA, &analyzer.averageB, &analyzer.averageC})
            floats(p->pValues, p->capacity), floats(p->sum), floats(p->mean);
        floats(analyzer.tint.GetMemberAddress(0), sizeof(gsys::SceneTintBlock) / 4);
        floats(analyzer.light.GetMemberAddress(0), sizeof(gsys::SceneLightBlock) / 4);
    });
}
