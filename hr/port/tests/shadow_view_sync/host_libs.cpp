// Compares gsys::SunShadowTarget::SyncSampledView (libs/src/gsys/gsys_ShadowTextureSampler.cpp) with the engine's f_80494020
// from emu.py, in place; the words are integers and compared exactly.
// Build and run: LIBS=1 hr/port/tests/run.sh shadow_view_sync [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_SunShadow.h"

using namespace arena;

namespace nn::os {
void LockMutex(MutexType* pMutex) { next(1, {u(pMutex)}); }
void UnlockMutex(MutexType* pMutex) { next(2, {u(pMutex)}); }
}  // namespace nn::os
namespace gsys {
s32 TextureViewManager::RegisterView(const ShadowViewDescriptor& d, const void* pExtra, const void* pArg, const char* pName, u32 flags) {
    if (std::strcmp(pName, "countup") != 0) fail("the name");
    return static_cast<s32>(next(3, {u(this), u(pExtra), u(pArg), flags, d.word00, d.word08, d.word10, d.word18})[8]);
}
TextureViewManager& GetTextureViewManager() { return *at<TextureViewManager*>(kData + 0x18); }
const ShadowViewSource& GetSampledViewSource() { return *at<const ShadowViewSource*>(kData + 0x10); }
}  // namespace gsys

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) { at<gsys::SunShadowTarget>(k.a[0]).SyncSampledView(); });
}
