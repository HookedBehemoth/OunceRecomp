// The depth of field's first version but for its passes (gsys_DofFinal.cpp) on the cases of emu.py, in place: the calls in
// order and every word, exact.
// Build and run: LIBS=1 hr/port/tests/run.sh dof_final [seed]
#include "port/tests/arena.h"

#include "agl/agl_OcclusionDepth.h"
#define private public
#include "gsys/gsys_PostStage.h"
#undef private

using namespace arena;

namespace {
gsys::TextureViewManager* g_manager;
}  // namespace

void nn::os::LockMutex(nn::os::MutexType* m) { next(10, {u(m)}); }
void nn::os::UnlockMutex(nn::os::MutexType* m) { next(11, {u(m)}); }

namespace agl {
DynamicTextureAllocator* GetDynamicTextureAllocator() { return nullptr; }
TextureData* AllocDynamicTexture(DynamicTextureAllocator*, JobHolder& holder, const DynamicTextureDesc& d, u32 count) {
    uint64_t name[3] = {};
    std::strncpy(reinterpret_cast<char*>(name), d.pName, 24);
    return reinterpret_cast<TextureData*>(next(1, {u(&holder), name[0], name[1], name[2], d.format, d.type, d.width, d.height, d.depth, d.mipLevels, d.unk20[0],
                                                  d.unk20[1], d.unk30, count})[14]);
}
void FreeDynamicTexture(DynamicTextureAllocator*, TextureData* p) { next(2, {u(p)}); }
}  // namespace agl

namespace gsys {
TextureViewManager& GetTextureViewManager() { return *g_manager; }
s32 TextureViewManager::RegisterView(const ShadowViewDescriptor& d, const void* extra, const void* arg, const char*, u32 flags) {
    return static_cast<s32>(next(12, {d.word00, d.word08, d.word10, d.word18, u(extra), u(arg), flags})[7]);
}
void DofStage::DrawDepthMipmap(agl::JobHolder&, DofDraw&) { next(3, {}); }
void DofStage::DrawBlurMipmap(agl::JobHolder&, DofDraw&) {}
void DofStage::DrawBlur(agl::JobHolder&, DofDraw&) {}
void DofStage::DrawVignetting(agl::JobHolder&, DofDraw&) { next(4, {}); }
}  // namespace gsys

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        g_manager = reinterpret_cast<gsys::TextureViewManager*>(at<uint64_t>(kData + 0x48));
        at<gsys::DofStage>(k.a[0]).DrawFinal(at<agl::JobHolder>(k.a[1]), at<gsys::DofDraw>(k.a[2]));
        if (std::memcmp(g_want.data(), reinterpret_cast<const void*>(kData), g_want.size()) != 0) {
            fail("word");
            if (std::getenv("ARENA_DEBUG"))
                for (size_t i = 0; i < g_want.size(); i++)
                    if (g_want[i] != at<uint8_t>(kData + i)) { std::printf("first byte %#zx\n", i); break; }
        }
    });
}
