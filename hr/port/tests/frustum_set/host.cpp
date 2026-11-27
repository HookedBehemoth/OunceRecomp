// Runs hr/port/view/frustum.cpp's frustum_set (sead_persp_proj_inline_b 0x8035a8c0, with frustum_ortho_corners
// f_8035bf10) and hr/port/math/tanf.cpp's math_tanf on the cases emu.py wrote and compares them with the engine's:
// F (0x270 bytes) and P (0xf0 bytes) after the call, floats NaN-class equal (host NaN payloads and the default NaN sign
// are not A64's), the byte words (P+8, P+0x8c, F+0x268) bitwise; the hook calls in order with their arguments; the
// tanf results NaN-class equal. The data region is mapped at emu.py's address, so P, its vtable and the object
// runtime_type returns have the engine's addresses. Cases whose tanf reached f_857528c0 (the large-argument
// reduction, a hook) are counted and skipped. Then frustum_from_projection and f_8035bf10 (w2 0..3) alone.
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Ihr hr/port/tests/frustum_set/host.cpp
//        hr/port/view/frustum.cpp hr/port/math/tanf.cpp -o <scratch>/frustum_set
// Run: <scratch>/frustum_set <cases.bin>
#include <sys/mman.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/a64.h"
#include "port/math/tanf.h"
#include "port/view/frustum.h"

using namespace hr::port;
using namespace hr::port::view;

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x10000;
constexpr uint64_t P_AT = kData, VT_AT = kData + 0x100, F_AT = kData + 0x200, CAM_AT = kData + 0x480;

struct Entry {
    uint32_t id;
    uint64_t a[4];
    bool operator==(const Entry& o) const {
        return id == o.id && a[0] == o.a[0] && a[1] == o.a[1] && a[2] == o.a[2] && a[3] == o.a[3];
    }
};

std::vector<Entry> g_log;
uint64_t g_rt;
uint8_t g_off[8], g_mat[64], g_rot[64];
uint32_t g_f[4];
bool g_large;

void log(uint32_t id, uint64_t a0, uint64_t a1 = 0, uint64_t a2 = 0, uint64_t a3 = 0) {
    g_log.push_back(Entry{id, {a0, a1, a2, a3}});
}
uint64_t addr(const void* p) { return reinterpret_cast<uint64_t>(p); }
float bits_f(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }

struct Hooks final : FrustumSetHooks {
    uint64_t runtime_type(uint64_t, SeadProjection& p) override { log(0, addr(&p)); return g_rt; }
    void derived_update(uint64_t object, SeadProjection&) override { log(1, object); }
    void get_offset(uint64_t, SeadProjection& p, float out[2]) override { log(2, addr(&p)); std::memcpy(out, g_off, 8); }
    void update_matrix(uint64_t, SeadProjection& p) override {
        log(3, addr(&p), addr(p.matrix));
        std::memcpy(p.matrix, g_mat, 64);
    }
    void rotate_matrix(uint64_t, SeadProjection& p, int32_t rotation) override {
        log(4, addr(&p), addr(p.device_matrix), addr(p.matrix), (uint32_t)rotation);
        std::memcpy(p.device_matrix, g_rot, 64);
    }
    float get_near(uint64_t, SeadProjection& p) override { log(5, addr(&p)); return bits_f(g_f[0]); }
    float get_far(uint64_t, SeadProjection& p) override { log(6, addr(&p)); return bits_f(g_f[1]); }
    float get_fovy(uint64_t, SeadProjection& p) override { log(7, addr(&p)); return bits_f(g_f[2]); }
    float get_aspect(uint64_t, SeadProjection& p) override { log(8, addr(&p)); return bits_f(g_f[3]); }
};

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
bool rdn(FILE* f, void* p, size_t n) { return std::fread(p, 1, n, f) == n; }

bool same_word(uint32_t a, uint32_t b) {
    const bool na = (a & 0x7f800000u) == 0x7f800000u && (a & 0x7fffffu);
    const bool nb = (b & 0x7f800000u) == 0x7f800000u && (b & 0x7fffffu);
    return a == b || (na && nb);
}

/// The words of a region compared NaN-class equal, the listed byte words bitwise; prints the first difference
bool compare(const char* what, const uint8_t* eng, const uint8_t* port, size_t n, std::initializer_list<size_t> raw,
             long c) {
    for (size_t o = 0; o < n; o += 4) {
        uint32_t a, b;
        std::memcpy(&a, eng + o, 4), std::memcpy(&b, port + o, 4);
        bool r = false;
        for (size_t x : raw) r |= x == o;
        if (r ? a != b : !same_word(a, b)) {
            std::printf("case %ld: %s+0x%zx engine %08x port %08x\n", c, what, o, a, b);
            return false;
        }
    }
    return true;
}

}  // namespace

namespace hr::port::math {
int32_t math_rem_pio2_large(const double*, double* y, int32_t, int32_t, int32_t) {
    g_large = true;
    *y = 0;
    return 0;
}
}  // namespace hr::port::math

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    void* m = mmap(reinterpret_cast<void*>(kData), kDataSize, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (m != reinterpret_cast<void*>(kData)) { std::perror("mmap"); return 1; }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 1;
    uint32_t n, nt;
    uint64_t K[22], S[9];
    if (!rd(f, n) || !rd(f, nt) || !rdn(f, K, sizeof K) || !rdn(f, S, sizeof S)) return 1;
    FrustumSetConstants k;
    uint64_t* kk[22] = {&k.type_no_update_a, &k.type_no_update_b, &k.type_update, &k.offset_fields, &k.offset_ortho,
                        &k.offset_matrix, &k.matrix_ortho, &k.matrix_perspective, &k.matrix_explicit, &k.rotate_default,
                        &k.near_a, &k.near_b, &k.near_matrix, &k.far_a, &k.far_b, &k.far_matrix, &k.fovy_a,
                        &k.fovy_zero, &k.fovy_matrix, &k.aspect_a, &k.aspect_ortho, &k.aspect_matrix};
    for (int i = 0; i < 22; ++i) *kk[i] = K[i];
    Hooks h;
    long bad = 0, skipped = 0;
    for (long c = 0; c < (long)n; ++c) {
        uint8_t p[0xf0], vt[13 * 8], cam[0x30], fr[0x270], pe[0xf0], fe[0x270];
        uint64_t nlog;
        uint32_t large;
        int32_t gm;
        if (!rdn(f, p, sizeof p) || !rdn(f, vt, sizeof vt) || !rdn(f, cam, sizeof cam) || !rdn(f, fr, sizeof fr) ||
            !rd(f, g_rt) || !rd(f, nlog) || !rd(f, large) || !rdn(f, g_off, 8) || !rdn(f, g_mat, 64) ||
            !rdn(f, g_rot, 64) || !rdn(f, g_f, 16) || !rd(f, gm) || !rdn(f, pe, sizeof pe) || !rdn(f, fe, sizeof fe))
            return std::printf("short file at case %ld\n", c), 1;
        std::vector<Entry> elog(nlog);
        for (auto& e : elog) {
            if (!rd(f, e.id) || !rdn(f, e.a, 32)) return 1;
        }
        std::memset(m, 0, kDataSize);
        std::memcpy(reinterpret_cast<void*>(P_AT), p, sizeof p);
        std::memcpy(reinterpret_cast<void*>(VT_AT), vt, sizeof vt);
        std::memcpy(reinterpret_cast<void*>(CAM_AT), cam, sizeof cam);
        std::memcpy(reinterpret_cast<void*>(F_AT), fr, sizeof fr);
        k.depth_mode = gm;
        g_log.clear();
        g_large = false;
        auto& P = *reinterpret_cast<SeadProjection*>(P_AT);
        auto& F = *reinterpret_cast<Frustum*>(F_AT);
        frustum_set(F, *reinterpret_cast<const float(*)[3][4]>(CAM_AT), P, k, h);
        if (large || g_large) {
            if (!(large && g_large)) std::printf("case %ld: large reduction engine %u port %d\n", c, large, g_large), ++bad;
            ++skipped;
            continue;
        }
        bool ok = compare("P", pe, reinterpret_cast<const uint8_t*>(P_AT), 0xf0, {0, 4, 8, 0x8c}, c) &&
                  compare("F", fe, reinterpret_cast<const uint8_t*>(F_AT), 0x270, {0, 4, 0x268, 0x26c}, c);
        if (ok && !(g_log == elog)) {
            std::printf("case %ld: hook log differs (engine %zu calls, port %zu)\n", c, elog.size(), g_log.size());
            for (size_t i = 0; i < std::max(elog.size(), g_log.size()); ++i) {
                const Entry z{99, {}};
                const Entry& a = i < elog.size() ? elog[i] : z;
                const Entry& b = i < g_log.size() ? g_log[i] : z;
                std::printf("  %u %lx %lx %lx %lx | %u %lx %lx %lx %lx\n", a.id, (unsigned long)a.a[0],
                            (unsigned long)a.a[1], (unsigned long)a.a[2], (unsigned long)a.a[3], b.id,
                            (unsigned long)b.a[0], (unsigned long)b.a[1], (unsigned long)b.a[2], (unsigned long)b.a[3]);
            }
            ok = false;
        }
        if (!ok && ++bad > 20) {
            std::printf("stopped after 20 differing cases (the tanf section not run)\n");
            return 1;
        }
    }
    long tbad = 0;
    for (uint32_t i = 0; i < nt; ++i) {
        uint32_t v, r;
        if (!rd(f, v) || !rd(f, r)) return std::printf("short tanf section\n"), 1;
        const uint32_t q = f32_bits(math::math_tanf(bits_f(v)));
        if (!same_word(r, q) && tbad++ < 10) std::printf("tanf %08x: engine %08x port %08x\n", v, r, q);
    }
    uint32_t np;
    if (!rd(f, np)) return std::printf("short projection section\n"), 1;
    long pbad = 0, pskipped = 0;
    for (long c = 0; c < (long)np; ++c) {
        uint32_t mode, sc[4], large;
        uint8_t mb[64], ob[8], fr[0x270], fe[0x270];
        if (!rd(f, mode) || !rdn(f, sc, 16) || !rdn(f, mb, 64) || !rdn(f, ob, 8) || !rdn(f, fr, sizeof fr) ||
            !rd(f, large) || !rdn(f, fe, sizeof fe))
            return std::printf("short projection case %ld\n", c), 1;
        std::memset(m, 0, kDataSize);
        std::memcpy(reinterpret_cast<void*>(F_AT), fr, sizeof fr);
        auto& F = *reinterpret_cast<Frustum*>(F_AT);
        alignas(16) float mm[4][4];
        float oo[2];
        std::memcpy(mm, mb, 64), std::memcpy(oo, ob, 8);
        g_large = false;
        frustum_from_projection(F, bits_f(sc[0]), bits_f(sc[1]), bits_f(sc[2]), bits_f(sc[3]),
                                mode & 1 ? F.projection : mm, mode & 2 ? F.offset : oo);
        if (large || g_large) {
            if (!(large && g_large)) std::printf("projection case %ld: large reduction engine %u port %d\n", c, large, g_large), ++pbad;
            ++pskipped;
            continue;
        }
        if (!compare("projection F", fe, reinterpret_cast<const uint8_t*>(F_AT), 0x270, {0x268}, c) && ++pbad > 20) break;
    }
    uint32_t no;
    if (!rd(f, no)) return std::printf("short ortho section\n"), 1;
    long obad = 0;
    for (long c = 0; c < (long)no; ++c) {
        uint32_t w2;
        uint8_t mb[64], fr[0x270], fe[0x270];
        if (!rd(f, w2) || !rdn(f, mb, 64) || !rdn(f, fr, sizeof fr) || !rdn(f, fe, sizeof fe))
            return std::printf("short ortho case %ld\n", c), 1;
        std::memset(m, 0, kDataSize);
        std::memcpy(reinterpret_cast<void*>(F_AT), fr, sizeof fr);
        alignas(16) float mm[4][4];
        std::memcpy(mm, mb, 64);
        frustum_ortho_corners(*reinterpret_cast<Frustum*>(F_AT), mm, w2);
        if (!compare("ortho F", fe, reinterpret_cast<const uint8_t*>(F_AT), 0x270, {0x268}, c) && ++obad > 20) break;
    }
    std::printf("%u frustum cases, %ld differ, %ld skipped (large tanf reduction); %u tanf cases, %ld differ; "
                "%u frustum_from_projection cases, %ld differ, %ld skipped; %u f_8035bf10 cases, %ld differ\n", n,
                bad, skipped, nt, tbad, np, pbad, pskipped, no, obad);
    return bad || tbad || pbad || obad;
}
