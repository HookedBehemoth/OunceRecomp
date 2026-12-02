// libs' nn::vfx::ParticleRenderer::SortParticles (vfx_ParticleSort.cpp, with nn::util::Sort) against the engine's
// vfx_particle_sort_runs 0x81291800 emulated by emu.py: the cases' data region is mapped at the emulator's addresses,
// libs runs on it in place, and the region after the call (the (key, record) run buffer, the out count, everything
// else unchanged) and the call log (the per-particle matrix calls, the sort callback's arguments) are compared.
// Words and logs compare exactly, but for class 1 (kind 2 with random float keys: the engine's fused multiply-adds
// round differently from libs' separate ones): there the run buffer's keys compare within libs_compare's tolerance,
// and two entries whose keys are that close may swap. Class 2 (special keys: NaN, inf, zeros, denormals) is counted
// apart; it is compared exactly too.
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <vector>

#include "../libs_compare.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_System.h"

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x400000;
constexpr uint64_t kStubs = 0x30000000;
constexpr uint32_t kIdMatrix = 0x100, kIdCallback = 0x200;
void* const g_data = reinterpret_cast<void*>(kData);

std::vector<uint8_t> g_log;
std::vector<uint32_t> g_rets;
size_t g_next = 0;
bool g_short = false;

template <class T>
bool rd(FILE* f, T& v) {
    return std::fread(&v, sizeof(v), 1, f) == 1;
}
uint64_t A(const void* p) { return reinterpret_cast<uint64_t>(p); }
uint64_t Q(uint64_t a) {
    uint64_t v;
    std::memcpy(&v, reinterpret_cast<void*>(a), 8);
    return v;
}
void put(const void* p, size_t n) {
    const auto* b = static_cast<const uint8_t*>(p);
    g_log.insert(g_log.end(), b, b + n);
}
void ev(uint32_t id, std::initializer_list<uint64_t> vals, const void* blk = nullptr, uint32_t blen = 0) {
    const uint32_t nv = static_cast<uint32_t>(vals.size());
    put(&id, 4);
    put(&nv, 4);
    for (uint64_t v : vals) put(&v, 8);
    put(&blen, 4);
    if (blen) put(blk, blen);
}

void SortCallback(nn::vfx::SortRunEntry* pEntries, s32* pCount, nn::vfx::ParticleSortArgs* pArgs) {
    uint8_t blk[0x30];
    std::memcpy(blk, pArgs->pAccessor, sizeof(blk));
    std::memset(blk + 4, 0, 4);
    ev(kIdCallback, {A(pEntries), A(pCount), static_cast<uint32_t>(*pCount), A(pArgs->pEmitter),
                     static_cast<uint64_t>(pArgs->pAccessor != nullptr), A(pArgs->pView), A(pArgs->pCamera)},
       blk, sizeof(blk));
}

}  // namespace

// f_81291390 (libs' vfx_ParticleMatrix.cpp, tested by vfx_particle_matrix; not linked here): logs its arguments and
// returns the case's next matrix
nn::util::MatrixColumnMajor4x3f nn::vfx::ParticleRenderer::CalcParticleMatrix(RenderInfo& info, s32 particle) {
    ev(kIdMatrix, {A(this), A(&info), static_cast<uint32_t>(particle)});
    nn::util::MatrixColumnMajor4x3f m{};
    if (g_next + 16 > g_rets.size()) {
        g_short = true;
        return m;
    }
    std::memcpy(&m, &g_rets[g_next], sizeof(m));
    g_next += 16;
    return m;
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) !=
        g_data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t n;
    if (!f || !rd(f, n)) return 2;
    const char* names[3] = {"plain", "float_keys", "special_keys"};
    uint32_t cases[3] = {}, bad[3] = {}, inexact[3] = {}, kinds[8] = {};
    uint64_t prevTop = kData + kDataSize;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t nchunks;
        if (!rd(f, nchunks)) return 2;
        std::memset(g_data, 0, prevTop - kData);
        for (uint32_t c = 0; c < nchunks; c++) {
            uint64_t a;
            uint32_t len;
            if (!rd(f, a) || !rd(f, len) || a < kData || a + len > kData + kDataSize) return 2;
            if (std::fread(reinterpret_cast<void*>(a), 1, len, f) != len) return 2;
        }
        uint64_t p[4];
        uint32_t cls, kind, nret, loglen, outlen;
        uint64_t top;
        if (std::fread(p, 8, 4, f) != 4 || !rd(f, cls) || !rd(f, kind) || !rd(f, nret) || cls > 2) return 2;
        g_rets.resize(nret);
        if (nret && std::fread(g_rets.data(), 4, nret, f) != nret) return 2;
        if (!rd(f, loglen)) return 2;
        std::vector<uint8_t> wantLog(loglen);
        if (loglen && std::fread(wantLog.data(), 1, loglen, f) != loglen) return 2;
        if (!rd(f, top) || !rd(f, outlen) || top != kData + outlen) return 2;
        std::vector<uint8_t> wantOut(outlen);
        if (outlen && std::fread(wantOut.data(), 1, outlen, f) != outlen) return 2;
        prevTop = top;
        g_log.clear();
        g_next = 0;
        g_short = false;

        // the system's callback: the emulator's stub address, patched to the host's logging function for the call
        auto* pInfo = reinterpret_cast<nn::vfx::RenderInfo*>(p[3]);
        const uint64_t slot = A(pInfo->pSystem) + 0x938;
        const uint64_t stubCallback = kStubs + 16 * kIdCallback;
        const bool patched = Q(slot) == stubCallback;
        if (patched) pInfo->pSystem->ParticleSortCallbackRef() = SortCallback;
        reinterpret_cast<nn::vfx::ParticleRenderer*>(p[0])->SortParticles(*reinterpret_cast<nn::vfx::SortRuns*>(p[1]),
                                                                           reinterpret_cast<s32*>(p[2]), *pInfo);
        if (patched) std::memcpy(reinterpret_cast<void*>(slot), &stubCallback, 8);

        // the region: exact but for class 1's run buffer
        const auto* got = reinterpret_cast<const uint8_t*>(kData);
        const uint64_t buf = Q(p[1]);
        int32_t count;
        std::memcpy(&count, reinterpret_cast<void*>(p[1] + 8), 4);
        const uint64_t bufLo = buf - kData, bufHi = bufLo + 8 * static_cast<uint64_t>(count > 0 ? count : 0);
        int r = 0;
        for (uint64_t o = 0; o < outlen && r < 2; o++) {
            if (got[o] == wantOut[o]) continue;
            if (o >= bufLo && o < bufHi) continue;   // compared below
            r = 2;
        }
        if (r < 2 && bufHi > bufLo) {
            // per entry: the key near (a NaN key's sign is the host's default NaN), the record exact; in class 1 two
            // entries with near keys may swap: the record may differ where the key sequence is near
            const auto* g = reinterpret_cast<const uint32_t*>(got + bufLo);
            const auto* w = reinterpret_cast<const uint32_t*>(wantOut.data() + bufLo);
            // class 1's keys are sums of products that may cancel (w is kept within 3..87): their rounding error is
            // relative to the case's scale, the largest key, not to the key itself
            float scale = 0.0f;
            for (int32_t e = 0; e < count; e++) {
                const float k = std::bit_cast<float>(w[2 * e]);
                if (std::isfinite(k) && std::fabs(k) > scale) scale = std::fabs(k);
            }
            auto keyNear = [&](uint32_t a, uint32_t b) {
                if (libs_compare::near(a, b)) return true;
                if (cls != 1) return false;
                const float x = std::bit_cast<float>(a), y = std::bit_cast<float>(b);
                return std::fabs(x - y) <= libs_compare::tolerance * scale;
            };
            for (int32_t e = 0; e < count && r < 2; e++) {
                if (g[2 * e] == w[2 * e] && g[2 * e + 1] == w[2 * e + 1]) continue;
                if (!keyNear(g[2 * e], w[2 * e])) r = 2;
                else if (g[2 * e + 1] != w[2 * e + 1] && cls != 1) r = 2;
                else r = 1;
            }
        }
        if (g_short || g_log != wantLog) r = 2;
        cases[cls]++;
        kinds[kind < 7 ? kind : 7]++;
        if (r == 1) inexact[cls]++;
        if (r == 2) {
            bad[cls]++;
            if (bad[0] + bad[1] + bad[2] <= 10) {
                std::printf("case %u: class %s kind %d count %d differs (log %s)\n", i, names[cls],
                            static_cast<int32_t>(kind), count, g_log == wantLog ? "same" : "differs");
                for (uint64_t o = 0; o < outlen; o++) {
                    if (got[o] != wantOut[o]) {
                        std::printf("  first byte differing at +0x%llx (buffer +0x%llx)\n",
                                    static_cast<unsigned long long>(o),
                                    static_cast<unsigned long long>(o - bufLo));
                        break;
                    }
                }
                if (std::getenv("SORT_DEBUG")) {
                    const auto* g = reinterpret_cast<const uint32_t*>(got + bufLo);
                    const auto* w = reinterpret_cast<const uint32_t*>(wantOut.data() + bufLo);
                    for (int32_t e = 0; e < count; e++)
                        if (g[2 * e] != w[2 * e] || g[2 * e + 1] != w[2 * e + 1])
                            std::printf("  [%d] got %08x %d want %08x %d\n", e, g[2 * e], g[2 * e + 1], w[2 * e],
                                        w[2 * e + 1]);
                }
            }
        }
    }
    std::printf("kinds: 0:%u 1:%u 2:%u 3:%u 4:%u 5:%u 6:%u other:%u\n", kinds[0], kinds[1], kinds[2], kinds[3],
                kinds[4], kinds[5], kinds[6], kinds[7]);
    for (int c = 0; c < 3; c++)
        std::printf("class %s: %u, beyond tolerance %u, not bitwise %u\n", names[c], cases[c], bad[c], inexact[c]);
    libs_compare::summary(cases[0] + cases[1] + cases[2], bad[0] + bad[1] + bad[2], inexact[0] + inexact[1] + inexact[2]);
    return bad[0] + bad[1] + bad[2] ? 1 : 0;
}
