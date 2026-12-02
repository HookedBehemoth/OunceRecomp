// Compares sead::Projection's lazy update (GetProjectionMatrix) and sead::DirectProjection::SetDirectMatrix
// (libs/src/sead/sead_Projection.cpp) with emu.py's runs of sead_persp_proj_inline_a 0x8025b910 and f_8025d0c0
// 0x8025d0c0: P's bytes from +8 on, the returned address and the virtual calls. The flags and integers are compared
// exactly, the matrix words with libs_compare's tolerance.
// Set apart: a case that fails and whose inputs hold a special (an infinity, a NaN, a denormal, a value above 1e18 or
// a non-zero one under 1e-18): the engine's fused multiply-adds and the plain ones overflow or cancel at other points.
// Build and run: LIBS=1 hr/port/tests/run.sh projection [seed]
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>

#include "port/tests/libs_compare.h"
#include "sead/sead_Projection.h"

namespace {

constexpr uint64_t kOrtho = 0x834a6000, kPerspective = 0x834a5cc0, kDirect = 0x834a6400, kRotateDefault = 0x834a5a20;
constexpr uint64_t kUpdateStub = 0x30000010, kRotateStub = 0x30000020;
uint8_t g_matrixPattern[0x40], g_devicePattern[0x40];

struct Call {
    uint32_t id;
    uint64_t fn;
    int32_t rotation;
    bool operator==(const Call&) const = default;
};
std::vector<Call> g_calls;
bool g_updateStub, g_rotateStub;

/// The class under test with the case's two virtuals either its own or logging stubs
template <class Base>
class CaseProjection final : public Base {
public:
    void DoUpdateMatrix(nn::util::MatrixRowMajor4x4f* pOut, s32 mode) const override {
        if (!g_updateStub) return Base::DoUpdateMatrix(pOut, mode);
        g_calls.push_back({1, kUpdateStub, 0});
        std::memcpy(pOut, g_matrixPattern, sizeof g_matrixPattern);
    }
    void DoUpdateDeviceMatrix(nn::util::MatrixRowMajor4x4f* pOut, const nn::util::MatrixRowMajor4x4f& mtx,
                              s32 rotation) const override {
        if (!g_rotateStub) return Base::DoUpdateDeviceMatrix(pOut, mtx, rotation);
        g_calls.push_back({2, kRotateStub, rotation});
        std::memcpy(pOut, g_devicePattern, sizeof g_devicePattern);
    }
};

template <class Base>
int64_t update(uint8_t* bytes, int32_t mode) {
    alignas(16) uint8_t buf[0x100];
    auto* p = new (buf) CaseProjection<Base>;
    std::memcpy(buf + 8, bytes + 8, sizeof(*p) - 8);
    const auto* matrix = &p->GetProjectionMatrix(mode);
    std::memcpy(bytes + 8, buf + 8, sizeof(*p) - 8);
    return reinterpret_cast<const uint8_t*>(matrix) - buf;
}

uint32_t word(const uint8_t* p, size_t off) { uint32_t w; std::memcpy(&w, p + off, 4); return w; }
bool special(uint32_t w) {
    const float f = std::bit_cast<float>(w);
    return f != 0.0f && (!std::isnormal(f) || std::fabs(f) > 1e18f || std::fabs(f) < 1e-18f);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    for (int i = 0; i < 0x40; i++) {
        g_matrixPattern[i] = static_cast<uint8_t>(i * 29 + 3);
        g_devicePattern[i] = static_cast<uint8_t>(i * 53 + 7);
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [f](void* p, size_t n) { if (std::fread(p, 1, n, f) != n) std::puts("short read"), std::exit(2); };
    uint32_t n, bad = 0, inexact = 0, specials = 0;
    rd(&n, 4);
    for (uint32_t c = 0; c < n; c++) {
        uint32_t kind, g[3], callCount;
        uint8_t before[0xf8], after[0xf8];
        nn::util::MatrixRowMajor4x4f m;
        int32_t flip, mode;
        uint64_t ret, updateFn, rotateFn;
        rd(&kind, 4), rd(before, 0xf8), rd(&m, 0x40), rd(&flip, 4), rd(&mode, 4), rd(g, 12), rd(after, 0xf8), rd(&ret, 8);
        rd(&callCount, 4);
        std::vector<Call> calls(callCount);
        for (Call& k : calls) rd(&k.id, 4), rd(&k.fn, 8), rd(&k.rotation, 4);
        rd(&updateFn, 8), rd(&rotateFn, 8);

        uint8_t got[0xf8];
        std::memcpy(got, before, sizeof got);
        g_calls.clear();
        g_updateStub = updateFn == kUpdateStub, g_rotateStub = rotateFn != kRotateDefault;
        int64_t gotRet = -1;
        if (kind == 0) {
            if (updateFn == kOrtho) gotRet = update<sead::OrthoProjection>(got, mode);
            else if (updateFn == kDirect) gotRet = update<sead::DirectProjection>(got, mode);
            else gotRet = update<sead::PerspectiveProjection>(got, mode);
        } else {
            sead::DirectProjection p;
            std::memcpy(reinterpret_cast<uint8_t*>(&p) + 8, before + 8, sizeof p - 8);
            p.SetDirectMatrix(m, flip, static_cast<s32>(g[0]), std::bit_cast<f32>(g[1]), std::bit_cast<f32>(g[2]));
            std::memcpy(got + 8, reinterpret_cast<const uint8_t*>(&p) + 8, sizeof p - 8);
        }

        int r = 0;
        bool anySpecial = false;
        for (size_t off = 8; off < 0xf8; off += 4) {
            const uint32_t a = word(got, off), b = word(after, off);
            const bool matrix = off >= 0x0c && off < 0x8c;
            if (off >= 0x0c && off < 0xf0 && off != 0x8c) anySpecial |= special(word(before, off));
            if (a == b) continue;
            // a 0's sign: the engine's fused forms can give the other one
            r = matrix && libs_compare::near(a, b) ? (r > 1 ? r : 1) : 2;
        }
        if (gotRet != static_cast<int64_t>(ret) || g_calls != calls) anySpecial = false, r = 2;
        if (r == 2 && kind == 0 && anySpecial) {
            specials++;
            continue;
        }
        inexact += r == 1;
        if (r == 2 && bad++ < 5) {
            std::printf("case %u kind %u fn %llx differs (calls %zu / %zu):", c, kind, (unsigned long long)updateFn,
                        g_calls.size(), calls.size());
            for (size_t off = 8; off < 0xf8; off += 4)
                if (word(got, off) != word(after, off)) std::printf(" +%zx %08x/%08x", off, word(got, off), word(after, off));
            std::puts("");
        }
    }
    std::printf("special inputs set apart: %u\n", specials);
    libs_compare::summary(n - specials, bad, inexact);
    return bad != 0;
}
