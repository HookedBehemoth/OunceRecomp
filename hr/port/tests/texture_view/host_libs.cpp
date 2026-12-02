// Compares gsys::TextureViewManager::RegisterView (libs/src/gsys/gsys_TextureView.cpp) with the engine's desc_register_view
// from emu.py, in place.
// Coverage 184 / 186 (unreached: no counter pool). Fourteen planted bugs noticed. Limit: taking a handle 0x800656b0,
// the builder's set-up 0x80065880, the registration 0x80064920 and the NVN calls are stand-ins.
// Build and run: LIBS=1 hr/port/tests/run.sh texture_view [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_SunShadow.h"

using namespace arena;

namespace {
uint64_t g_count;
const gsys::TextureViewBuilder* g_builder;
}  // namespace

namespace nn::os {
void LockMutex(MutexType* p) { next(1, {u(p)}); }
void UnlockMutex(MutexType* p) { next(2, {u(p)}); }
}  // namespace nn::os
namespace agl::detail {
void InvalidateMappedRange(MemoryPool* p, s64 offset, s64 size) {
    next(10, {u(p), static_cast<uint64_t>(offset), static_cast<uint64_t>(size)});
}
}  // namespace agl::detail
namespace gsys {
TextureViewHandle* TextureViewManager::TakeHandle(const s32& id) {
    return reinterpret_cast<TextureViewHandle*>(next(3, {u(this), static_cast<uint32_t>(id)})[2]);
}
s32 TextureViewManager::RegisterTexture(TextureViewObject* p, const void* pArg, const char* pName, u32 flags) {
    return static_cast<s32>(next(9, {u(this), u(p), u(pArg), u(pName), flags})[5]);
}
void SetUpTextureBuilder(const void* p, TextureViewBuilder* pBuilder) { g_builder = pBuilder, next(4, {u(p)}); }
void SetTextureBuilderStorage(TextureViewBuilder* pBuilder, const void* pPool, u64 offset) {
    if (pBuilder != g_builder) fail("the builder");
    next(5, {u(pPool), offset});
}
u64 GetTextureBuilderStorageSize(const TextureViewBuilder* pBuilder) {
    if (pBuilder != g_builder) fail("the builder");
    next(6, {});
    return 0x100;
}
void InitializeTexture(TextureViewObject* p, const TextureViewBuilder* pBuilder) {
    if (pBuilder != g_builder) fail("the builder");
    const uint64_t* w = next(7, {u(p)});
    if (std::memcmp(w + 1, p, 0x80) != 0) fail("the texture's bytes");
}
void FinalizeTexture(TextureViewObject* p) { next(8, {u(p)}); }
s32& GetTextureCount() { return at<s32>(g_count); }
}  // namespace gsys

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        g_count = k.a[6];
        const s32 id = at<gsys::TextureViewManager>(k.a[0]).RegisterView(at<gsys::ShadowViewDescriptor>(k.a[1]), reinterpret_cast<const void*>(k.a[2]),
                                                                        reinterpret_cast<const void*>(k.a[3]), reinterpret_cast<const char*>(k.a[4]), 0);
        if (static_cast<uint32_t>(id) != static_cast<uint32_t>(k.result)) fail("the id");
    });
}
