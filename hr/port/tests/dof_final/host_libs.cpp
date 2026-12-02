// The depth of field's first version (gsys_DofFinal.cpp) on the cases of emu.py, in place: the calls in order and every
// word, exact; the uniforms' floats by tolerance. The second target's place in the buffer keeps a pointer into the stack:
// marked on both sides. RenderTargetColor::ApplyTextureData is here what the engine's does. 1200 cases,
// seeds 1..3. Planted bugs: 58, all caught (36 of them on the test of the earlier steps).
// Build and run: LIBS=1 hr/port/tests/run.sh dof_final [seed]
#include "port/tests/arena.h"

#define private public
#define protected public
#include "agl/agl_OcclusionDepth.h"
#include "gsys/gsys_PostStage.h"
#undef private
#undef protected

using namespace arena;

namespace {
gsys::TextureViewManager* g_manager;
gsys::DofDraw* g_draw;
uint64_t w(s32 v) { return static_cast<uint32_t>(v); }
// (a target of the stack: 1)
uint64_t target(const void* p) { return p == nullptr ? 0 : u(p) >= kData && u(p) < kData + (1 << 24) ? u(p) : 1; }
uint64_t command(const agl::JobHolder& h) { return at<uint64_t>(u(&h) + 0xd8); }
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

void RenderTargetColor::ApplyTextureData(const TextureData* p, u32 mip, u32 layer) {
    // what the engine's does, up to the virtual call it ends with
    auto& to = *reinterpret_cast<gsys::ShadowViewSource*>(u(this) + 8);
    const auto& from = *reinterpret_cast<const gsys::ShadowViewSource*>(p);
    auto copy = [&](auto& x, const auto& y) { std::memcpy(&x, &y, sizeof x); };
    auto& a = to.depthView;
    const auto& b = from.depthView;
    copy(a.word00, b.word00); copy(a.word08, b.word08); copy(a.word10, b.word10); copy(a.word18, b.word18);
    copy(a.word20, b.word20); copy(a.word28, b.word28); copy(a.word30, b.word30); copy(a.word38, b.word38); copy(a.info, b.info);
    auto& c = to.viewDescriptor;
    const auto& d = from.viewDescriptor;
    if (to.viewId != -1) {
        g_manager->ReleaseView(to.viewId);
        c.word00 = c.word10 = c.word18 = 0;
        std::memset(to.viewExtra, 0, sizeof to.viewExtra);
    }
    to.viewId = from.viewId;
    copy(c.word00, d.word00); copy(c.word08, d.word08); copy(c.word10, d.word10); copy(c.word18, d.word18);
    std::memcpy(to.viewExtra, from.viewExtra, sizeof to.viewExtra);
    if (to.viewId != -1) to.viewId = g_manager->ReferenceView(to.viewId, c, to.viewExtra);
    to.viewFlags = from.viewFlags;
    to.viewFlagsBA = from.viewFlagsBA;
    m_ViewUpdate |= 4;
    if (layer != m_Layer) { m_ViewUpdate |= 2; m_Layer = static_cast<u16>(layer); }
    SetMipLevel(mip);
    next(19, {target(this)});
}
void RenderBuffer::Begin(JobHolder& h, u32 unk) const {
    const f32* a = GetPhysicalArea();
    uint64_t rest = GetRenderTargetDepth() != nullptr ? 1u << 8 : 0;
    for (int i = 2; i < 8; i++) rest |= uint64_t(GetRenderTargetColor(i) != nullptr) << i;
    next(20, {u(this), u(&h), fb(GetVirtualWidth()), fb(GetVirtualHeight()), fb(a[0]), fb(a[1]), fb(a[2]), fb(a[3]), unk, target(GetRenderTargetColor(0)),
              target(GetRenderTargetColor(1)), g_draw->pass < 3 && GetRenderTargetColor(1) != nullptr ? GetRenderTargetColor(1)->GetMipLevel() | uint64_t(GetRenderTargetColor(1)->m_ViewUpdate) << 8 : 0, rest});
}
void RenderBuffer::End(JobHolder& h) const { next(17, {u(this), u(&h)}); }
void ApplyViewportScissor(const Viewport& v, JobHolder& h, const RenderBuffer& b) {
    const auto& r = v.bounds;
    next(21, {fb(r.x0), fb(r.y0), fb(r.x1), fb(r.y1), w(r.mode), fb(r.depthNear), fb(r.depthFar), u(&h), u(&b)});
}
s32 GetViewportMode() { return at<s32>(kData + 0x58); }
u32 GetGraphicsDepthMode() { return at<u32>(kData + 0x5c); }
const ShaderProgram* GetSystemShaderProgram(s32 i) { return at<const ShaderProgram*>(at<uint64_t>(kData + 0x50) + 8 * static_cast<uint64_t>(i)); }
DrawState::DrawState() {
    auto* p = reinterpret_cast<uint8_t*>(this);
    for (int i = 0; i < 0x74; i++) p[i] = static_cast<uint8_t>(i * 37 + 11);
}
static void checkState(uint32_t tag, JobHolder& h, const DrawState& s) {
    const auto* e = next(tag, {u(&h)});
    for (int i = 0; i < 29; i++)
        if (e[1 + i] != reinterpret_cast<const uint32_t*>(&s)[i]) fail("draw state");
}
void DrawState::Apply(JobHolder& h) const { checkState(24, h, *this); }
void DrawState::ApplyDepth(JobHolder& h) const { checkState(28, h, *this); }
void DrawState::ApplyBlend(JobHolder& h) const { checkState(29, h, *this); }
void DrawState::ApplyColorMask(JobHolder& h) const { checkState(30, h, *this); }
void ShaderProgram::Activate(JobHolder& h) const { next(5, {u(this), u(&h)}); }
void ShaderProgramState::Update(const ShaderProgram& p) { next(7, {u(this), u(&p)}); }
void ShaderProgram::SetUniformVec4(JobHolder& h, s32 slot, const f32 v[4]) const {
    const auto count = at<u32>(u(this) + 0x38);
    const auto location = at<s32>(at<uint64_t>(u(this) + 0x40) + 16 * static_cast<uint64_t>(static_cast<u32>(slot) < count ? slot : 0));
    if (location != -1) next(25, {command(h), w(location), fb(v[0]), fb(v[1]), fb(v[2]), fb(v[3])}, 0x3c);
}
void BindTexture(JobHolder& h, s32 location, const s32* d, const s16* mask) { next(9, {u(&h), w(location), u(d), u(mask)}); }
}  // namespace agl
void nn::gfx::CommandBuffer::Barrier(u32 bits) { next(23, {at<uint64_t>(u(this) - 8 + 0xd8), bits}); }

namespace gsys {
u32 GetGraphicsSystemFlags() { return at<u32>(u(g_manager) + 0x9cc); }
bool ShadowTextureSampler::Update() {
    next(8, {u(this), fb(minLod), fb(maxLod), fb(lodBias), minFilter, magFilter, mipFilter, wrapU});
    return true;
}
void checkDraw(const uint64_t* e, const DofDraw& d) {
    if (e[0] != target(&d)) fail("draw");
    for (int i = 0; i < 12; i++)
        if (e[1 + i] != reinterpret_cast<const uint32_t*>(&d)[i]) fail("draw");
    if (e[13] != d.flagA || e[14] != d.flagB || e[15] != d.flagC) fail("draw");
}
void DofStage::DrawMesh(agl::JobHolder& h, const DofDraw& d) { checkDraw(next(22, {u(this), u(&h)}) + 2, d); }
void DofStage::DrawLevel(agl::JobHolder& h, const DofDraw& d) { next(31, {u(&h), u(&d)}); }
void DofStage::SetUpsampleUniform(agl::JobHolder& h, const DofDraw& d, const agl::ShaderProgram& p) {
    const uint64_t* e = next(32, {u(&h)});
    checkDraw(e + 1, d);
    if (e[17] != u(&p)) fail("program");
}
TextureViewManager& GetTextureViewManager() { return *g_manager; }
s32 TextureViewManager::RegisterView(const ShadowViewDescriptor& d, const void* extra, const void* arg, const char*, u32 flags) {
    return static_cast<s32>(next(12, {d.word00, d.word08, d.word10, d.word18, target(extra), u(arg), flags})[7]);
}
void DofStage::SetVignettingUniform(agl::JobHolder& h, const DofDraw& d, const agl::ShaderProgram& p) { next(27, {u(&h), u(&d), u(&p)}); }
void DrawTexture(agl::JobHolder& h, ShadowTextureSampler& t, const TextureDrawArg& a) { next(26, {u(&h), u(&t), a.type, a.unk04, a.unk08}); }
void ShadowTextureBarrier(const void* t, agl::JobHolder* h, u64 bits) { next(18, {u(t), u(h), bits}); }
}  // namespace gsys

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        g_manager = reinterpret_cast<gsys::TextureViewManager*>(at<uint64_t>(kData + 0x48));
        g_draw = &at<gsys::DofDraw>(k.a[2]);
        at<gsys::DofStage>(k.a[0]).DrawFinal(at<agl::JobHolder>(k.a[1]), at<gsys::DofDraw>(k.a[2]));
        auto& second = at<uint64_t>(u(&g_draw->pParam->buffer) + 0x28);
        second = target(reinterpret_cast<const void*>(second));
        if (std::memcmp(g_want.data(), reinterpret_cast<const void*>(kData), g_want.size()) != 0) {
            fail("word");
            if (std::getenv("ARENA_DEBUG"))
                for (size_t i = 0; i < g_want.size(); i++)
                    if (g_want[i] != at<uint8_t>(kData + i)) { std::printf("first byte %#zx (param %#llx) engine %#x libs %#x\n", i, (unsigned long long)(kData + i - at<uint64_t>(k.a[2] + 8)), g_want[i], at<uint8_t>(kData + i)); break; }
        }
    });
}
