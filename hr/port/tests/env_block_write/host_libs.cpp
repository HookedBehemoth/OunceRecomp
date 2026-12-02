// Tests gsys::RmViewRecord::WriteEnvBlock (libs/src/gsys/gsys_EnvBlockWrite.cpp) against ubo_env_block_write 0x808a3050,
// in place at the emulator's address: the calls in order and the whole region after. The block's floats (members 0 to 6,
// 8) may differ by the rounding of the engine's fused multiply-adds; everything else is exact.
// Stubs: the objects' casts (virtual; a case's objects answer with any object), the user data's callback, the memory
// pool's flush. Not tested: a block class with another alignment than the uniform block's.
// Build and run: LIBS=1 hr/port/tests/run.sh env_block_write [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_EnvBlock.h"
#include "gsys/gsys_EnvUniformBlock.h"
#include "gsys/gsys_RenderPipelineSetup.h"
#include "gsys/gsys_VfxDraw.h"
#include "port/tests/libs_compare.h"

namespace {
constexpr uint64_t kD = 0x10000000, kRSize = 0x10000, kStub = 0x30000000;
constexpr uint32_t kSets = 0x1000, kEnvs = 0x1500, kLayout = 0x1800, kMem = 0x2000, kUser = 0xc400, kVfx = 0xc800, kVts = 0xe800;
constexpr uint32_t kMemberSizes[] = {0x10, 0x2c, 0x60, 0xc0, 0xc, 0xc, 0xc, 0, 0x20, 0};
struct Entry { uint32_t id; uint64_t a[3]; };
std::vector<Entry> g_log;
size_t g_at;
bool g_bad;
int16_t g_types[4];
uint64_t at(const void* p) { return reinterpret_cast<uint64_t>(p); }
template <class T> T& word(uint64_t a) { return *reinterpret_cast<T*>(a); }
const Entry* hook(uint32_t id, uint64_t a, uint64_t b = 0, uint64_t c = 0) {
    if (g_bad || g_at >= g_log.size()) { g_bad = true; return nullptr; }
    const Entry& e = g_log[g_at++];
    if (e.id != id || e.a[0] != a || e.a[1] != b || e.a[2] != c) {
        g_bad = true;
        std::printf("  call %zu: %u %llx %llx %llx, engine %u %llx %llx %llx\n", g_at, id, (unsigned long long)a, (unsigned long long)b, (unsigned long long)c,
                    e.id, (unsigned long long)e.a[0], (unsigned long long)e.a[1], (unsigned long long)e.a[2]);
    }
    return &e;
}
// The engine's two real casts (a directional light's and a hemisphere light's) answer only their own type.
gsys::EnvObject* cast(const gsys::EnvObject* p, uint64_t real) {
    const uint64_t vt = word<uint64_t>(at(p));
    if (vt == kD + kVts + 0x300) return word<uint64_t>(vt + 0x58) == real ? const_cast<gsys::EnvObject*>(p) : nullptr;
    return word<gsys::EnvObject*>(at(p) + 8);
}
struct Callback final : sead::IDelegate1<gsys::EnvUserDataArg&> {
    void invoke(gsys::EnvUserDataArg& a) override {
        if (at(a.pObjects) != kD + kSets || at(a.pView) != kD) g_bad = true;
        hook(1, at(this), a.viewIndex | uint64_t(a.blockIndex) << 32, at(a.pUserData));
        word<uint32_t>(kD + kUser) = a.viewIndex + 77;
    }
    sead::IDelegate1<gsys::EnvUserDataArg&>* clone(sead::Heap*) const override { return nullptr; }
    bool isNoDummy() const override { return true; }
};
}  // namespace
namespace gsys {
EnvObject* EnvObject::AsDirectionalLight() { return cast(this, 0x8354af60); }
EnvObject* EnvObject::AsAmbientLight() { return cast(this, 0); }
EnvObject* EnvObject::AsHemisphereLight() { return cast(this, 0x8354add0); }
EnvObject* EnvObject::AsFog() { return cast(this, 0); }
s16 EnvObject::GetDirectionalLightType() { return g_types[0]; }
s16 EnvObject::GetAmbientLightType() { return g_types[1]; }
s16 EnvObject::GetHemisphereLightType() { return g_types[2]; }
s16 EnvObject::GetFogType() { return g_types[3]; }
VfxManager* GetPipelineVfxManager() { return reinterpret_cast<VfxManager*>(kD + kVfx); }
}  // namespace gsys
nn::gfx::ShaderStage agl::ToGfxShaderStage(nvn::ShaderStage) { std::abort(); }
void nn::gfx::CommandBuffer::SetConstantBuffer(s32, nn::gfx::ShaderStage, const nn::gfx::GpuAddress&, usize) { std::abort(); }
namespace agl::detail {
void FlushMappedRange(MemoryPool* pPool, s64 offset, s64 size) { hook(3, at(pPool), uint64_t(offset), uint64_t(size)); }
}  // namespace agl::detail

int main(int, char** argv) {
    auto* mem = static_cast<uint8_t*>(mmap(reinterpret_cast<void*>(kD), kRSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0));
    if (at(mem) != kD) return 2;
    static agl::UniformBlock block;
    static Callback callback;
    static sead::DummyDelegate1<gsys::EnvUserDataArg&> none;
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0, inexact = 0;
    rd(&n, 4);
    std::vector<uint8_t> after(kRSize);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t index, nl;
        rd(&index, 4), rd(g_types, 8), rd(mem, kRSize), rd(&nl, 4);
        g_log.resize(nl);
        for (Entry& e : g_log) rd(&e.id, 4), rd(e.a, 24);
        rd(after.data(), kRSize);
        uint64_t saved[3][2];
        for (uint32_t k = 0; k < 3; k++) {
            const uint64_t e = kD + kEnvs + 0xc8 * k;
            saved[k][0] = word<uint64_t>(e), saved[k][1] = word<uint64_t>(e + 0xa0);
            std::memcpy(reinterpret_cast<void*>(e), &block, 8);
            std::memcpy(reinterpret_cast<void*>(e + 0xa0), saved[k][1] == kD + kVts + 0x140 ? static_cast<void*>(&callback) : static_cast<void*>(&none), 8);
        }
        g_at = 0, g_bad = false;
        reinterpret_cast<gsys::RmViewRecord*>(mem)->WriteEnvBlock(int32_t(index));
        for (uint32_t k = 0; k < 3; k++) {
            const uint64_t e = kD + kEnvs + 0xc8 * k;
            word<uint64_t>(e) = saved[k][0], word<uint64_t>(e + 0xa0) = saved[k][1];
        }
        bool ok = !g_bad && g_at == nl, close = false;
        if (!ok && bad < 8) std::printf("case %u: calls %zu of %u\n", i, g_at, nl);
        std::vector<uint8_t> isFloat(kRSize);
        for (uint32_t k = 0; k < 10; k++)
            for (uint32_t o = 0; o < kMemberSizes[k]; o++)
                for (uint32_t e = 0; e < 3; e++) isFloat[kMem + 0x400 * e + word<uint32_t>(kD + kLayout + 12 * k + 4) + o] = 1;
        for (uint32_t o = 0; o < kRSize && ok; o += 4) {
            const uint32_t a = word<uint32_t>(kD + o), b = word<uint32_t>(at(after.data()) + o);
            if (a == b) continue;
            if (isFloat[o] && libs_compare::near(a, b)) { close = true; continue; }
            if (bad < 8) std::printf("case %u: region +%#x: libs %08x engine %08x\n", i, o, a, b);
            ok = false;
        }
        bad += !ok, inexact += ok && close;
    }
    libs_compare::summary(n, bad, inexact);
    return bad != 0;
}
