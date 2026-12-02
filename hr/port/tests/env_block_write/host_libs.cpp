// Tests gsys::RmViewRecord::WriteEnvBlock (libs/src/gsys/gsys_EnvBlockWrite.cpp) against ubo_env_block_write 0x808a3050,
// in place at the emulator's address: the calls in order and the whole region after. Exact but for what follows the
// engine's fused multiply-adds, all in the fogs (member 3). Those may be off by u = 2^-24 times (M: the largest start,
// end and unk158 of the case's enabled fogs, at least 1):
//   unk24: 5 M (the product's rounding, up to M; the two sums', up to 2 M each); start and end alike, not written;
//   scale, 1 / (end - start): |scale| (20 M |scale| + 8) (10 M of the length, 2 + 2 more roundings; twice that for the
//   second order);
//   offset, -start * scale: 5 M |scale| + 2 M x the scale's bound + 2 |offset|;
//   direction (its vector is exact): 9 |value| (the length's squares and sums 5 over two, two roots, two quotients, two
//   products).
// Stubs: the objects' casts (virtual; a case's objects answer with any object), the user data's callback, the memory
// pool's flush. Not tested: a block class with another alignment than the uniform block's.
// Build and run: LIBS=1 hr/port/tests/run.sh env_block_write [seed]
#include <sys/mman.h>

#include <algorithm>
#include <cmath>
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
struct Entry { uint32_t id; uint64_t a[3]; };
std::vector<Entry> g_log;
float g_largest;   // of the fogs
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
EnvObject* EnvObject::AsFog() {
    EnvObject* pFog = cast(this, 0);
    if (pFog != nullptr && word<uint8_t>(at(pFog) + 0x60) == 1) {
        for (const uint64_t o : {0x118, 0x138, 0x158}) g_largest = std::max(g_largest, std::fabs(word<float>(at(pFog) + o)));
    }
    return pFog;
}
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
        g_at = 0, g_bad = false, g_largest = 1.0f;
        reinterpret_cast<gsys::RmViewRecord*>(mem)->WriteEnvBlock(int32_t(index));
        for (uint32_t k = 0; k < 3; k++) {
            const uint64_t e = kD + kEnvs + 0xc8 * k;
            word<uint64_t>(e) = saved[k][0], word<uint64_t>(e + 0xa0) = saved[k][1];
        }
        bool ok = !g_bad && g_at == nl, close = false;
        if (!ok && bad < 8) std::printf("case %u: calls %zu of %u\n", i, g_at, nl);
        // the bound of a word of the fogs (nothing else has one)
        const auto isNear = [&](uint32_t o) {
            const uint32_t fogs = kMem + word<uint32_t>(kD + kLayout + 12 * 3 + 4);
            for (uint32_t e = 0; e < 3; e++) {
                const uint32_t start = fogs + 0x400 * e;
                if (o < start || o >= start + 0xc0) continue;
                const uint32_t field = (o - start) % 0x30, fog = o - field;
                const auto want = [&](uint32_t f) { return word<float>(at(after.data()) + fog + f); };
                const float scale = std::fabs(want(0x20)), M = g_largest;
                const float scaleBound = scale * (20 * M * scale + 8);
                float bound = 0;
                if (field >= 0x10 && field < 0x1c) bound = 9 * std::fabs(want(field));
                if (field == 0x1c) bound = 5 * M * scale + 2 * M * scaleBound + 2 * std::fabs(want(0x1c));
                if (field == 0x20) bound = scaleBound;
                if (field == 0x24) bound = 5 * M;
                return std::fabs(word<float>(kD + o) - want(field)) <= bound * 0x1p-24f;
            }
            return false;
        };
        for (uint32_t o = 0; o < kRSize && ok; o += 4) {
            const uint32_t a = word<uint32_t>(kD + o), b = word<uint32_t>(at(after.data()) + o);
            if (a == b) continue;
            if (isNear(o)) { close = true; continue; }
            if (bad < 8) std::printf("case %u: region +%#x: libs %08x engine %08x\n", i, o, a, b);
            ok = false;
        }
        bad += !ok, inexact += ok && close;
    }
    libs_compare::summary(n, bad, inexact);
    return bad != 0;
}
