// The other depth of field's passes (gsys_DofPasses.cpp, agl_ShaderVariation.cpp) on the cases of emu.py, in place: the
// calls in order and every byte, exact. The uniforms' floats by tolerance; the kernel within 1e-5 (it sums sines that can
// cancel). What the engine leaves unset of a uniform is passed over.
// Build and run: LIBS=1 hr/port/tests/run.sh dof_passes [seed]
#include "port/tests/arena.h"

#include "agl/agl_OcclusionDepth.h"
#define private public
#include "gsys/gsys_PostStage.h"
#undef private

using namespace arena;

namespace {
const Case* g_case;
uint64_t w(s32 v) { return static_cast<uint32_t>(v); }
template <class T> T& global(uint64_t o) { return at<T>(kData + o); }
}  // namespace

namespace agl {
void RenderTargetColor::ApplyTextureData(const TextureData* p, u32 mip, u32 layer) { next(1, {u(p), mip, layer}); }
void RenderBuffer::Begin(JobHolder&, u32 unk) const {
    uint64_t mask = 0;
    for (int i = 0; i < 8; i++) mask |= uint64_t(GetRenderTargetColor(i) != nullptr) << i;
    const f32* a = GetPhysicalArea();
    next(2, {fb(GetVirtualWidth()), fb(GetVirtualHeight()), fb(a[0]), fb(a[1]), fb(a[2]), fb(a[3]), mask, unk});
}
void RenderBuffer::End(JobHolder& h) const { next(17, {u(&h)}); }
void RenderBuffer::Barrier(JobHolder& h, u64 bits) const { next(19, {u(&h), bits}); }
void ApplyViewportScissor(const Viewport& v, JobHolder& h, const RenderBuffer&) {
    const auto& b = v.bounds;
    next(3, {fb(b.x0), fb(b.y0), fb(b.x1), fb(b.y1), w(b.mode), fb(b.depthNear), fb(b.depthFar), u(&h)});
}
s32 GetViewportMode() { return global<s32>(0x58); }
DrawState::DrawState() {
    auto* p = reinterpret_cast<uint8_t*>(this);
    for (int i = 0; i < 0x74; i++) p[i] = static_cast<uint8_t>(i * 37 + 11);
}
void DrawState::Apply(JobHolder& h) const {
    const auto* e = next(4, {u(&h)});
    for (int i = 0; i < 29; i++)
        if (e[1 + i] != reinterpret_cast<const uint32_t*>(this)[i]) fail("draw state");
}
void ShaderProgram::Activate(JobHolder& h) const { next(5, {u(this), u(&h)}); }
void ShaderProgramState::Update(const ShaderProgram& p) { next(7, {u(this), u(&p)}); }
void BindTexture(JobHolder& h, s32 location, const s32* d, const s16* mask) { next(9, {u(&h), w(location), u(d), u(mask)}); }
const ShaderProgram* GetSystemShaderProgram(s32 i) { return at<const ShaderProgram*>(global<uint64_t>(0x40) + 8 * static_cast<uint64_t>(i)); }
const PrimitiveShapeVertexArrays& GetPrimitiveShapeVertexArrays() { return *global<const PrimitiveShapeVertexArrays*>(0x48); }
const PrimitiveShapeMeshes& GetPrimitiveShapeMeshes() { return *global<const PrimitiveShapeMeshes*>(0x50); }
void VertexArray::BindAttributes(JobHolder& h) const { next(14, {u(this), u(&h)}); }
void VertexArray::BindBuffers(JobHolder& h) const { next(15, {u(this), u(&h)}); }
void IndexMesh::Draw(JobHolder& h, u32 n, u32 instances) const { next(16, {u(this), u(&h), n, instances}); }
bool UniformBlock::Bind(nn::gfx::CommandBuffer* c, u32 location, s32 element) const { next(13, {u(this), u(c) - 8, location, w(element)}); return true; }
const UniformBlock* AllocFrameUniformBlock(const void* p, u64 size) {
    const uint64_t* e = next(12, {size});
    const auto* got = static_cast<const uint32_t*>(p);
    if (g_why.empty())
        for (uint64_t i = 0; i < size / 4; i++) {
            const bool kernel = size == 0x660 && i < 400;
            if (size == 0x30 && (g_case->kind == 1 || g_case->kind == 2) && i >= 2) break;
            if (kernel && i / 4 >= g_case->a[7] * g_case->a[7] || (kernel && g_case->a[7] < 2)) continue;
            const auto x = static_cast<uint32_t>(e[2 + i]);
            const bool ok = kernel ? std::fabs(bf(x) - bf(got[i])) <= 1e-5f : x == got[i] || libs_compare::near(x, got[i]);
            if (!ok) {
                if (std::getenv("ARENA_DEBUG")) std::printf("uniform word %lu: engine %g libs %g\n", (unsigned long)i, bf(x), bf(got[i]));
                fail("uniform");
            }
        }
    return reinterpret_cast<const UniformBlock*>(e[1]);
}
}  // namespace agl

namespace gsys {
void ShadowTextureSampler::ApplyTextureData(const ShadowViewSource& s) { next(6, {u(this), u(&s)}); }
bool ShadowTextureSampler::Update() { next(8, {u(this)}); return true; }
void ShadowTextureBarrier(const void*, agl::JobHolder* h, u64 bits) { next(18, {u(h), bits}); }
}  // namespace gsys

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        g_case = &k;
        auto& dof = at<gsys::DofOther>(k.a[0]);
        auto& holder = at<agl::JobHolder>(k.a[1]);
        const auto view = static_cast<u32>(k.a[2]);
        auto pair = [&](int i) -> gsys::DofTexturePair& { return at<gsys::DofTexturePair>(k.a[i]); };
        auto texture = [&](int i) { return reinterpret_cast<agl::TextureData*>(k.a[i]); };
        switch (k.kind) {
        case 0: dof.DrawCocMap(holder, view, at<agl::RenderBuffer>(k.a[3]), pair(4), pair(5), pair(6), bf(k.a[7]), bf(k.a[8])); break;
        case 1: dof.DrawTileReduce(holder, view, texture(3), texture(4)); break;
        case 2: dof.DrawTileBlur(holder, view, texture(3), texture(4), bf(k.a[5]), bf(k.a[6])); break;
        case 3: dof.DrawBlur(holder, view, pair(3), pair(4), pair(5), texture(6), static_cast<s32>(k.a[7]), at<s32>(kData + 0x60) != 0); break;
        default: dof.DrawComposite(holder, view, at<agl::RenderBuffer>(k.a[3]), pair(4), pair(5), bf(k.a[6]), bf(k.a[7]));
        }
        // (run compares floats by tolerance: here every word must be the engine's)
        if (std::memcmp(g_want.data(), reinterpret_cast<const void*>(kData), g_want.size()) != 0) {
            fail("word");
            if (std::getenv("ARENA_DEBUG"))
                for (size_t i = 0; i < g_want.size(); i++)
                    if (g_want[i] != at<uint8_t>(kData + i)) { std::printf("kind %u first byte %#zx (engine %#x)\n", k.kind, i, g_want[i]); break; }
        }
    });
}
