// gsys::ScreenSpaceShadow (libs/src/gsys/gsys_ScreenSpaceShadow.cpp) against emu.py: the block's data, the block's copy
// and address, the light's words and the flushes; the size block. A tolerance for the computed floats. The memory is the
// case's arena; the object, the block and its pool are this program's. An entry whose sum all but cancels (the light's
// screen words) is compared against the size of its terms.
// Build and run: LIBS=1 hr/port/tests/run.sh screen_space_shadow [seed]
#include <sys/mman.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>

#include "../libs_compare.h"
#include "gsys/gsys_ScreenSpaceShadow.h"

namespace {
FILE* fin;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); } }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
constexpr uint64_t kBase = 0x10000000, kPool = kBase + 0x800, kData = kBase + 0x2000;
template <class T> T at(uint64_t a) { T v; std::memcpy(&v, reinterpret_cast<void*>(a), sizeof v); return v; }
std::vector<std::array<uint64_t, 3>> got;
agl::detail::MemoryPool* g_pool;
uint32_t word(const std::vector<uint32_t>& m, uint32_t o) { return m[o / 4]; }
float flt(uint32_t w) { float f; std::memcpy(&f, &w, 4); return f; }
}  // namespace

void agl::detail::FlushMappedRange(MemoryPool* pPool, s64 offset, s64 size) {
    got.push_back({pPool == g_pool ? kPool : 0, (uint64_t)offset, (uint64_t)size});
}

int main(int argc, char** argv) {
    if (argc < 2 || !(fin = std::fopen(argv[1], "rb"))) return 2;
    const auto n = get<uint32_t>();
    const auto base = get<uint64_t>();
    const auto size = get<uint32_t>();
    void* mem = reinterpret_cast<void*>(base);
    if (mmap(mem, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != mem) return 2;
    std::vector<uint32_t> after(size / 4), libs(size / 4);
    uint32_t bad = 0, inexact = 0;
    for (uint32_t c = 0; c < n; c++) {
        const auto op = get<uint32_t>(), width = get<uint32_t>(), height = get<uint32_t>(), flags = get<uint32_t>();
        rd(mem, size);
        std::vector<std::array<uint64_t, 3>> want(get<uint32_t>());
        for (auto& e : want) rd(&e, 24);
        const auto wantSize = get<std::array<uint32_t, 9>>();
        rd(after.data(), size);
        got.clear();

        agl::detail::MemoryPool pool;
        g_pool = &pool;
        pool.InitializeMapped(reinterpret_cast<void*>(kData), flags);
        agl::GPUMemBlockBase block;
        block.SetUp(nullptr, &pool, 0);
        const agl::UniformBlockLayout layout = {reinterpret_cast<agl::UniformBlockMember*>(at<uint64_t>(at<uint64_t>(base + 0x290)))};
        gsys::ScreenSpaceShadow s;
        s.contextBlock.SetLayout(&layout);
        s.contextBlock.SetSize(at<uint32_t>(base + 0x2c0));
        s.contextBlock.SetElementCount(at<uint16_t>(base + 0x2c8));
        s.contextBlock.SetCopies(at<uint8_t>(base + 0x2ca));
        s.contextBlock.SetMemoryPoolOffset(at<uint64_t>(base + 0x2a0));
        s.contextBlock.SetMemoryPool(at<uint64_t>(base + 0x2b0) ? &pool : nullptr);
        s.contextBlock.SetMemBlock(&block);
        std::memcpy(static_cast<void*>(&s.lightScreen), reinterpret_cast<void*>(base + 0x308), 0x2c);
        int r = 0;
        auto check = [&](uint32_t l, uint32_t e, float slack = 0) {
            if (l == e) return;
            const bool ok = libs_compare::near(l, e) || std::fabs(flt(l) - flt(e)) <= slack;
            if (!ok && r != 2 && bad < 5) std::printf("case %u op %u: libs %08x engine %08x\n", c, op, l, e);
            r = ok ? std::max(r, 1) : 2;
        };
        if (op == 0) {
            const auto direction = at<nn::util::Float3>(base + 0x700);
            // (aligned storage: the frustum is only read)
            s.UpdateView(direction, *reinterpret_cast<const sead::Frustum*>(base + 0x400));
            std::memcpy(libs.data(), mem, size);
            for (uint32_t o = kData - base; o < size; o += 4) {
                if (libs[o / 4] == after[o / 4]) continue;
                // (the context block's floats; its step count and every word outside it are exact)
                const uint64_t context = reinterpret_cast<uint64_t>(s.contextBlock.GetCpuAddress()) + s.contextBlock.GetLayout()->pMembers[0].offset;
                const uint64_t field = base + o - context;
                if (field < sizeof(gsys::ScreenSpaceShadowContext) && field != NN_OFFSETOF(gsys::ScreenSpaceShadowContext, stepCount))
                    check(libs[o / 4], after[o / 4], 2e-6f);
                else
                    r = 2;
            }
            const bool on = s.flags & 1;
            if (on && (reinterpret_cast<uint64_t>(s.contextBlock.GetCpuAddress()) != (uint64_t(word(after, 0x29c)) << 32 | word(after, 0x298)) ||
                       s.contextBlock.GetCopies() != (word(after, 0x2c8) >> 16 & 0xff))) r = 2, std::printf("case %u: the block\n", c);
            uint32_t own[11];
            std::memcpy(own, &s.lightScreen, sizeof own);
            // (w = a sum of three terms: near 0 its error grows through the division)
            float w = 0, terms = 0;
            for (int k = 0; k < 3; k++) {
                float v = 0;
                for (int j = 0; j < 3; j++) v += at<float>(base + 0x400 + 0xa8 + 16 * k + 4 * j) * (&direction.x)[j];
                const float p = at<float>(base + 0x400 + 0x178 + 4 * k);
                w += p * v, terms += std::fabs(p) * 2;
            }
            // (and a numerator near 0 has its rounding times the scale, up to the engine's 250000; the depth has no limit)
            const float scale = std::fabs(w) > 2e-6f ? 0.5f / std::fabs(w) : 250000.0f;
            const float conditioning = std::fabs(w) > 0 ? terms / std::fabs(w) : 0;
            for (int i = 0; i < 4; i++) check(own[i], word(after, 0x308 + 4 * i), 3e-6f * conditioning * (1 + std::fabs(flt(own[i]))) + (i < 2 ? 1e-6f * scale : i == 2 && w != 0 ? 1e-6f * 0.5f / std::fabs(w) : 0));
            for (int i = 4; i < 11; i++) if (own[i] != word(after, 0x308 + 4 * i) && i > 4) r = 2;
            if (got != want) r = 2, std::printf("case %u: flushes %zu / %zu\n", c, got.size(), want.size());
        } else {
            const gsys::ScreenSpaceShadowSize block30 = s.GetSizeBlock(width, height);
            uint32_t words[9];
            std::memcpy(words, &block30, sizeof words);
            for (int i = 0; i < 9; i++) if (i >= 2) check(words[i], wantSize[i]); else if (words[i] != wantSize[i]) r = 2;   // (the width and height)
        }
        bad += r == 2, inexact += r == 1;
    }
    libs_compare::summary(n, bad, inexact);
    return bad != 0;
}
