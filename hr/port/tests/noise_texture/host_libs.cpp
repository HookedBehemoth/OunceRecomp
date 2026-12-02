// The noise textures (gsys_NoiseTexture.cpp) on the cases of emu.py, in place: the calls in order and every word, exact.
// Two things are the engine's only: the vtable pointers, and the padding after a word the engine stores by itself (both
// are taken over before the comparison).
// Build and run: LIBS=1 hr/port/tests/run.sh noise_texture [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_NoiseTexture.h"
#include "nn/util/util_Hash.h"

using namespace arena;

namespace {
// The engine's bytes
void engines(uint64_t a, size_t n) { std::memcpy(reinterpret_cast<void*>(a), &g_want[a - kData], n); }
void texture_pad(uint64_t a) {
    for (uint64_t o : {0x0c, 0x2c, 0x6c, 0x7c}) engines(a + o, 4);
    engines(a + 0xbb, 5);
}
void noise_pad(uint64_t a, uint32_t size) {
    engines(a, 8);
    texture_pad(a + 0x38);
    engines(a + 0x204, 4), engines(a + 0x21c, 4);
    engines(a + 0x220, 8), engines(a + 0x248, 8);
    for (uint64_t p = 0x270; p < size; p += 0x20) engines(a + p, 8);
}
uint32_t crc(const char* s) { return agl::utl::CalcParameterNameHash(s); }
uint64_t g_program;
}  // namespace

namespace gsys {
void ShadowTextureSampler::Construct() {
    next(1, {u(this)});
    std::memset(static_cast<void*>(this), 0, sizeof *this);
    viewId = -1;
}
void ShadowTextureSampler::ApplyTextureData(const ShadowViewSource& t) { next(5, {u(this), u(&t)}); }
void InitTextureInfo(ShadowViewSource& t, u32 dim, s32 format, u16 w, u16 h, u16 d, u32 mips, u8 a, u8 b, u8 c) {
    next(2, {u(&t), dim, static_cast<u32>(format), w, h, d, mips, a, b, c});
    std::memcpy(&t.depthView.info.memorySize, &g_want[u(&t) + 0x50 - kData], 16);
}
void CreateTexture(ShadowViewSource& t, const agl::GPUMemAddress& m, u32 flags) {
    next(4, {u(&t), static_cast<u64>(m.offset), m.poolSerial, u(m.pPool), u(m.pBlock), flags});
}
void CausticsNoiseTexture::Create(s32 w, s32 h, s32 d, sead::Heap* heap, bool mips) {
    next(13, {u(this), u32(w), u32(h), u32(d), u(heap), mips});
}
void GradientNoiseTexture::Create(s32 w, s32 h, s32 d, sead::Heap* heap, bool mips) {
    next(14, {u(this), u32(w), u32(h), u32(d), u(heap), mips});
}
void NoiseTexture::DrawSlices(agl::JobHolder& holder, const agl::ShaderProgram& p) const { next(12, {u(this), u(&holder), u(&p)}); }
}  // namespace gsys
namespace agl {
GPUMemAddress NewGPUMemBlock(const GPUMemBlockDesc& d) {
    GPUMemAddress m;
    const auto* w = next(3, {d.size, u(d.pHeap), u64(d.kind) << 32 | d.alignment, d.unk18, crc(d.pName), d.unk28});
    m.offset = static_cast<s64>(w[6]), m.poolSerial = static_cast<u32>(w[7]);
    m.pPool = reinterpret_cast<detail::MemoryPool*>(w[8]), m.pBlock = reinterpret_cast<GPUMemBlockBase*>(w[9]);
    return m;
}
const ShaderProgram* GetSystemShaderProgram(s32 index) { return index == 223 ? reinterpret_cast<const ShaderProgram*>(g_program) : nullptr; }
void ShaderProgram::Activate(JobHolder& holder) const { next(8, {u(this), u(&holder)}); }
u32 ShaderProgram::FindUniformBlockLocation(const char* n) const { return static_cast<u32>(next(9, {u(this), crc(n)})[2]); }
const UniformBlock* AllocFrameUniformBlock(const void* p, u64 size) {
    return reinterpret_cast<const UniformBlock*>(next(10, {*static_cast<const u32*>(p), size})[2]);
}
bool UniformBlock::Bind(nn::gfx::CommandBuffer* c, u32 loc, s32 element) const { next(11, {u(this), u(c) - 8, loc, static_cast<u32>(element)}); return true; }
}  // namespace agl
void* operator new(std::size_t size, sead::Heap* heap, s32 align) { return reinterpret_cast<void*>(next(6, {size, u(heap), static_cast<u32>(align)})[3]); }
void* operator new[](std::size_t size, sead::Heap* heap, s32 align, const std::nothrow_t&) noexcept {
    return reinterpret_cast<void*>(next(7, {size, u(heap), static_cast<u32>(align)})[3]);
}

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        const uint64_t a = k.a[0];
        switch (k.kind) {
            case 0: new (reinterpret_cast<void*>(a)) gsys::CellularNoiseTexture(); noise_pad(a, 0x290); break;
            case 1: new (reinterpret_cast<void*>(a)) gsys::CausticsNoiseTexture(); noise_pad(a, 0x330); break;
            case 2: new (reinterpret_cast<void*>(a)) gsys::GradientNoiseTexture(); noise_pad(a, 0x2d0); break;
            case 3:
                at<gsys::CellularNoiseTexture>(a).CellularNoiseTexture::Create(static_cast<s32>(k.a[1]), static_cast<s32>(k.a[2]), static_cast<s32>(k.a[3]), reinterpret_cast<sead::Heap*>(k.a[4]), k.a[5] != 0);
                engines(a + 0x204, 4);
                break;
            case 4:
                g_program = k.a[2];
                at<gsys::CellularNoiseTexture>(a).Draw(at<agl::JobHolder>(k.a[1]));
                break;
            case 5:
                at<gsys::NoiseTextureEntry>(k.a[1]).CreateCompressed(reinterpret_cast<sead::Heap*>(k.a[2]));
                engines(k.a[1] + 0x1cc, 4);
                break;
            case 6: {
                auto& set = at<gsys::NoiseTextureSet>(a);
                set.Create(reinterpret_cast<sead::Heap*>(k.a[1]));
                engines(a + 0x0c, 4);
                for (int i = 0; i < 3; i++) {
                    texture_pad(u(set.entries.mBuffer) + 0x1e0 * i + 8);
                    engines(u(set.entries.mBuffer) + 0x1e0 * i + 0x1cc, 4);
                }
                for (const auto& e : g_log)
                    if (e.tag == 6) noise_pad(e.w[3], static_cast<uint32_t>(e.w[0]));
                break;
            }
            case 7: at<gsys::ShadowTextureSampler>(a).SetSwizzle(static_cast<s32>(k.a[1])); break;
        }
        // (run compares floats by tolerance: here every word must be the engine's)
        if (std::memcmp(g_want.data(), reinterpret_cast<const void*>(kData), g_want.size()) != 0) fail("word");
    });
}
