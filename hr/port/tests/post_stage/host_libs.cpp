// gsys::DofStage::Draw and BloomStage::Draw (libs/src/gsys/gsys_PostStage.cpp) on the arenas of emu.py, in place: the
// calls with their arguments (all exact).
// Build and run: LIBS=1 hr/port/tests/run.sh post_stage [seed]
#include <sys/mman.h>

#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_PostStage.h"

namespace {
using Entry = std::array<uint64_t, 12>;
std::vector<Entry> got, want;
FILE* fin;
uint32_t g_flags;
const void* g_draw;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); } }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
uint64_t A(const void* p) { return reinterpret_cast<uint64_t>(p); }
uint64_t F(float f) { return std::bit_cast<uint32_t>(f); }
constexpr uint64_t kBase = 0x10000000;
constexpr uint64_t kDof = kBase + 0x0, kStage = kBase + 0x30e0, kView = kBase + 0x3ac0, kBuffer = kBase + 0x3ff0, kTexture = kBase + 0x4040, kHolder = kBase + 0x9150;   // emu.py's regions
void bloom(uint64_t id, const void* b, const void* h, uint32_t view, uint32_t unk, const gsys::BloomDrawArg& a) {
    got.push_back({id, A(b), A(h), view, unk, A(a.pBuffer), a.unk08, a.unk10, A(a.pTexture), a.isOtherFormat, A(a.pBufferInfo), A(a.pLightShaft)});
}
}  // namespace

void nn::gfx::CommandBuffer::Barrier(u32 bits) {
    got.push_back({6, *reinterpret_cast<const uint64_t*>(kHolder + 0xd8), bits});
}
namespace gsys {
u32 GetGraphicsSystemFlags() { return g_flags; }
void DofStage::InitDraw(DofDraw* pDraw, u32 view, const DofViewParam& param, void* pContext, const PostRenderBuffer& buffer,
                        const void* pTexture, bool a, bool b, bool c, f32 n, f32 f) {
    g_draw = pDraw;
    got.push_back({1, view, A(&param), A(pContext), A(&buffer), A(pTexture), a, b, c, F(n), F(f)});
}
void DofStage::DrawFinal(agl::JobHolder& holder, const DofDraw& draw) { got.push_back({2, A(this), A(&holder), &draw != g_draw}); }
void DofStage::DrawOther(void* p, agl::JobHolder& holder, u32 view, const PostRenderBuffer& buffer, bool c, f32 n, f32 f) {
    got.push_back({3, A(p), A(&holder), view, A(&buffer), c, F(n), F(f)});
}
void Bloom::DrawDetect(agl::JobHolder& holder, u32 view, const BloomDrawArg& arg, u32 unk) { bloom(4, this, &holder, view, unk, arg); }
void Bloom::DrawOther(agl::JobHolder& holder, u32 view, const BloomDrawArg& arg) { bloom(5, this, &holder, view, 0, arg); }
}  // namespace gsys

int main(int argc, char** argv) {
    if (argc < 2 || !(fin = std::fopen(argv[1], "rb"))) return 2;
    const auto n = get<uint32_t>();
    const auto base = get<uint64_t>();
    const auto size = get<uint32_t>();
    void* mem = reinterpret_cast<void*>(base);
    if (mmap(mem, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != mem) return 2;
    uint32_t bad = 0;
    std::vector<uint8_t> before(size);
    for (uint32_t c = 0; c < n; c++) {
        const auto isBloom = get<uint32_t>();
        g_flags = get<uint32_t>();
        const auto view = get<uint32_t>();
        const auto flag = get<std::array<uint32_t, 3>>();
        const auto z = get<std::array<float, 2>>();
        const void* tex = get<uint32_t>() ? reinterpret_cast<const void*>(kTexture) : nullptr;
        rd(mem, size);
        std::memcpy(before.data(), mem, size);
        want.resize(get<uint32_t>());
        rd(want.data(), want.size() * sizeof(Entry));
        got.clear();
        auto& holder = *reinterpret_cast<agl::JobHolder*>(kHolder);
        if (isBloom)
            reinterpret_cast<gsys::BloomStage*>(kStage)->Draw(holder, *reinterpret_cast<const gsys::BloomView*>(kView), static_cast<const gsys::PostTexture*>(tex));
        else
            reinterpret_cast<gsys::DofStage*>(kDof)->Draw(holder, view, *reinterpret_cast<const gsys::PostRenderBuffer*>(kBuffer), tex, flag[0], flag[1], flag[2], z[0], z[1]);
        if (got == want && !std::memcmp(mem, before.data(), size)) continue;
        if (bad++ < 5) {
            std::printf("case %u bloom %u calls %zu %zu\n", c, isBloom, got.size(), want.size());
            for (size_t i = 0; i < got.size() && i < want.size(); i++)
                for (int k = 0; k < 12; k++)
                    if (got[i][k] != want[i][k]) std::printf("  call %zu word %d: %lx engine %lx\n", i, k, got[i][k], want[i][k]);
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
