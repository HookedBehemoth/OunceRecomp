// Compares LocalShadowManager::BeginFrame and ReadLightVisibility (libs/src/gsys/gsys_LocalShadowFrame.cpp) with the
// engine's ubo_view_copy_flip 0x80364ac0 and render_light_visibility_readback 0x80354060 from emu.py, in place.
// Every word is compared exactly: the only math is one division. Only a visibility that is not a number may differ, in
// its sign bit (0 divided by 0; the two processors give it another sign).
// Stand-ins: making the depth memory again, the views' block writes (WriteSceneView has its own test), the cast of a
// parameter object, the storage block's BeginCpuRead, the mutex and the GPU memory calls. All are logged.
// Coverage 412 / 417 (the rest: block classes with another mix of functions). 121 of 123 planted bugs noticed; the
// other 2 change no result (a limit at exactly 0 or 1).
// Build and run: LIBS=1 hr/port/tests/run.sh local_shadow_frame [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_LocalShadowScene.h"
#include "gsys/gsys_RenderPipeline.h"

using namespace arena;

enum Tag : uint32_t { T_REMAKE = 1, T_VIEW, T_LOCK, T_UNLOCK, T_READ, T_INVALIDATE = 101 };

namespace agl::utl {
const void* CastParameterObject(const void* pObject, const ParameterTypeId&) { return at<const void*>(u(pObject) + 8); }
}  // namespace agl::utl
namespace agl::detail {
void InvalidateMappedRange(MemoryPool* pPool, s64 offset, s64 size) { next(T_INVALIDATE, {u(pPool), static_cast<uint64_t>(offset), static_cast<uint64_t>(size)}); }
}  // namespace agl::detail
namespace nn::gfx {
void CommandBuffer::Barrier(u32) { std::abort(); }   // never called
}  // namespace nn::gfx
namespace nn::os {
void LockMutex(MutexType* p) { next(T_LOCK, {u(p)}); }
void UnlockMutex(MutexType* p) { next(T_UNLOCK, {u(p)}); }
}  // namespace nn::os
namespace gsys {
void LocalShadowManager::RemakeMemory(LocalShadowMap& map, LocalShadowMemory& memory, u32 size) { next(T_REMAKE, {u(this), u(&map), u(&memory), size}); }
void RmViewRecord::WriteSceneView(s32 copy) { next(T_VIEW, {u(this), static_cast<uint32_t>(copy)}); }
}  // namespace gsys

struct Storage final : agl::ShaderStorageBlock {
    void BeginCpuRead(u32 size) const override { next(T_READ, {u(this), size}); }
};
struct QuietStorage final : agl::ShaderStorageBlock {};

// a light's visibility that is not a number in both (0 cells and a sum of 0: the two processors give it another sign)
static bool no_number(const Case& k, uint32_t off) {
    if (k.kind != 1) return false;
    const auto& manager = at<gsys::LocalShadowManager>(k.a[0]);
    for (int i = 0; i < manager.activeLightCount; i++)
        if (u(&manager.ppActiveLights[i]->pLight->visibility) == kData + off) return std::isnan(wanted(off)) && std::isnan(at<float>(kData + off));
    return false;
}

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        auto& manager = at<gsys::LocalShadowManager>(k.a[0]);
        if (k.kind == 0) {
            manager.BeginFrame(at<gsys::RenderPipeline>(k.a[1]), &at<gsys::LocalShadowSunState>(k.a[2]));
            return;
        }
        static const Storage logged;
        static const QuietStorage quiet;
        for (int i = 0; i < manager.activeLightCount; i++) {
            auto* pBlock = &manager.ppActiveLights[i]->pLight->GetVisibilityBlock();
            const uint64_t slot40 = at<uint64_t>(at<uint64_t>(u(pBlock)) + 0x40);   // the engine's BeginCpuRead, or the emulator's stub
            put_vtable(u(pBlock), slot40 < 0x40000000 ? static_cast<const void*>(&logged) : &quiet);
        }
        manager.ReadLightVisibility();
    }, no_number);
}
