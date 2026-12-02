// The depth of field's two versions (gsys_DofStage.cpp, gsys_SunShadowTarget.cpp) on the cases of emu.py, in place: the
// calls in order and every word, exact.
// Build and run: LIBS=1 hr/port/tests/run.sh dof_stage [seed]
#include "port/tests/arena.h"

#include "agl/agl_OcclusionDepth.h"
#include "gsys/gsys_Foliage.h"
#define private public
#include "gsys/gsys_PostStage.h"
#undef private

using namespace arena;

namespace {

uint64_t w(s32 v) { return static_cast<uint32_t>(v); }
const Case* g_case;
gsys::TextureViewManager* g_manager;
const gsys::TiledCacheSettings* g_tiled;
uint64_t t(const gsys::DofTexturePair& p, int i) { return u(p.textures[i]); }
uint64_t command() { return at<uint64_t>(g_case->a[1] + 0xd8); }
}  // namespace

void nn::gfx::CommandBuffer::SetTiledCacheAction(u32 action) { next(8, {command(), action}); }
void nn::gfx::CommandBuffer::SetTiledCacheTileSize(u32 width, u32 height) { next(9, {command(), width, height}); }
void nn::os::LockMutex(nn::os::MutexType* m) { next(10, {u(m)}); }
void nn::os::UnlockMutex(nn::os::MutexType* m) { next(11, {u(m)}); }

namespace agl {
DynamicTextureAllocator* GetDynamicTextureAllocator() { return nullptr; }
TextureData* AllocDynamicTexture(DynamicTextureAllocator*, JobHolder& holder, const DynamicTextureDesc& d, u32 count) {
    uint64_t name[2] = {};
    std::strncpy(reinterpret_cast<char*>(name), d.pName, 16);
    return reinterpret_cast<TextureData*>(next(1, {u(&holder), name[0], name[1], d.format, d.type, d.width, d.height, d.depth, d.mipLevels, d.unk20[0],
                                                  d.unk20[1], d.unk20[2], d.unk20[3], d.unk30, count})[15]);
}
void FreeDynamicTexture(DynamicTextureAllocator*, TextureData* p) { next(2, {u(p)}); }
}  // namespace agl

namespace gsys {
TextureViewManager& GetTextureViewManager() { return *g_manager; }
const TiledCacheSettings& GetTiledCacheSettings() { return *g_tiled; }
s32 TextureViewManager::RegisterView(const ShadowViewDescriptor& d, const void* extra, const void* arg, const char*, u32 flags) {
    return static_cast<s32>(next(12, {d.word00, d.word08, d.word10, d.word18, u(extra), u(arg), flags})[7]);
}
void DofOther::DrawCocMap(agl::JobHolder& h, u32 view, const agl::RenderBuffer& b, DofTexturePair& n, DofTexturePair& f, DofTexturePair& m, f32 x, f32 y) {
    next(3, {u(this), u(&h), view, u(&b), t(n, 0), t(n, 1), w(n.current), t(f, 0), t(f, 1), w(f.current), t(m, 0), t(m, 1), w(m.current), fb(x), fb(y)});
    m.current = static_cast<s32>(g_log[g_pos - 1].w.size() ? at<uint32_t>(kData + 0x44) : 0);
}
void DofOther::DrawTileReduce(agl::JobHolder& h, u32 view, agl::TextureData* x, agl::TextureData* y) { next(4, {u(this), u(&h), view, u(x), u(y)}); }
void DofOther::DrawTileBlur(agl::JobHolder& h, u32 view, agl::TextureData* x, agl::TextureData* y, f32 dx, f32 dy) {
    next(5, {u(this), u(&h), view, u(x), u(y), fb(dx), fb(dy)});
}
void DofOther::DrawBlur(agl::JobHolder& h, u32 view, DofTexturePair& n, DofTexturePair& f, DofTexturePair& m, agl::TextureData* tiles, s32 size, bool far) {
    next(6, {u(this), u(&h), view, t(n, 0), t(n, 1), w(n.current), t(f, 0), t(f, 1), w(f.current), t(m, 0), t(m, 1), w(m.current), u(tiles), w(size), far});
}
void DofOther::DrawComposite(agl::JobHolder& h, u32 view, const agl::RenderBuffer& b, const DofTexturePair& n, const DofTexturePair& f, f32 x, f32 y) {
    next(7, {u(this), u(&h), view, u(&b), t(n, 0), t(n, 1), w(n.current), t(f, 0), t(f, 1), w(f.current), fb(x), fb(y)});
}
}  // namespace gsys

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        g_case = &k;
        g_manager = reinterpret_cast<gsys::TextureViewManager*>(at<uint64_t>(kData + 0x48));
        g_tiled = reinterpret_cast<const gsys::TiledCacheSettings*>(at<uint64_t>(kData + 0x50));
        auto& buffer = at<const agl::RenderBuffer>(k.kind == 0 ? k.a[4] : k.a[3]);
        if (k.kind == 0) {
            gsys::DofStage::InitDraw(&at<gsys::DofDraw>(k.a[0]), static_cast<u32>(k.a[1]), at<gsys::DofViewParam>(k.a[2]), reinterpret_cast<gsys::DofContext*>(k.a[3]),
                                     buffer, at<const gsys::ShadowViewSource>(k.a[5]), k.a[6] != 0, k.a[7] != 0, at<uint8_t>(kData + 0x40) != 0, bf(k.a[8]), bf(k.a[9]));
        } else {
            at<gsys::DofOther>(k.a[0]).Draw(at<agl::JobHolder>(k.a[1]), static_cast<u32>(k.a[2]), buffer, (k.a[4] & 1) != 0, bf(k.a[5]), bf(k.a[6]));
        }
        // (run compares floats by tolerance: here every word must be the engine's)
        if (std::memcmp(g_want.data(), reinterpret_cast<const void*>(kData), g_want.size()) != 0) {
            fail("word");
            if (std::getenv("ARENA_DEBUG"))
                for (size_t i = 0; i < g_want.size(); i++)
                    if (g_want[i] != at<uint8_t>(kData + i)) { std::printf("kind %u first byte %#zx\n", k.kind, i); break; }
        }
    });
}
