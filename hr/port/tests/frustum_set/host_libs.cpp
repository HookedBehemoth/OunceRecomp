// Compares sead::Frustum (libs/src/sead/sead_Frustum.cpp, with sead_Projection.cpp and nn::util's tangent and inverses)
// with the engine's results from emu.py: Set (sead_persp_proj_inline_b 0x8035a8c0), nn::util::Tan (math_tanf 0x8575c7f0),
// SetFromProjection (frustum_from_projection 0x80360a60) and ComputeOrthoCorners (f_8035bf10). Compared: F from +8 on
// and P from +8 on (the two flag bytes, the dirty bytes and the integers exactly, the floats with libs_compare's
// tolerance), and the projection's virtual calls in order. The engine's runtime type query and its derived update call
// are one virtual in libs (UpdateAttributesForDirectProjection): the query is not compared, the update is.
// Set apart, only when a case fails:
//   special: an input or the engine's result holds an infinity, a NaN, a denormal, or a size above 1e12 or under 1e-12;
//   rounding: with the inputs nudged by 4e-7 (relative, 16 patterns) every failing word moves by at least a 32nd of its
//   difference, or its flag byte flips: rounding alone decides it (near-singular matrices, planes of cancelling cross
//   products, a depth scale at the 1.5 threshold);
//   planes: every failing word is a side or world plane's, a corner's or the world box's, within the error its products
//   can have: the rounding (2^-21 relative) of the terms of the corners' positions and of the cross products, over the
//   cross product's length;
//   singular: the determinant is so small that one side takes it as 0 and keeps the old inverse (|det| under 1e-5 of the
//   product of the matrix's row lengths).
// Build and run: LIBS=1 hr/port/tests/run.sh frustum_set [seed]
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "nn/util/util_Arithmetic.h"
#include "port/tests/libs_compare.h"
#include "sead/sead_Frustum.h"
#include "sead/sead_Projection.h"

namespace {

FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, 1, n, fin) != n) std::puts("short read"), std::exit(2);
}
uint32_t word(const void* p, size_t off) {
    uint32_t w;
    std::memcpy(&w, static_cast<const uint8_t*>(p) + off, 4);
    return w;
}
float num(const void* p, size_t off) { return std::bit_cast<float>(word(p, off)); }

// emu.py's function words, in its order
enum { kTypeNoA, kTypeNoB, kTypeUpdate, kOffsetFields, kOffsetOrtho, kOffsetMatrix, kMatrixOrtho, kMatrixPersp,
       kMatrixDirect, kRotate, kNearA, kNearB, kNearMatrix, kFarA, kFarB, kFarMatrix, kFovyA, kFovyZero, kFovyMatrix,
       kAspectA, kAspectOrtho, kAspectMatrix, kFnCount };
uint64_t K[kFnCount];
constexpr uint64_t kP = 0x10000000;

struct Call {
    uint32_t id;
    uint64_t a[4];
    bool operator==(const Call& o) const { return id == o.id && std::memcmp(a, o.a, sizeof a) == 0; }
};

struct Case {
    uint8_t p[0xf0];
    uint64_t vt[13];
    uint8_t cam[0x30];
    uint8_t f[0x270];
    uint64_t runtimeType;
    uint32_t large;
    uint8_t offset[8], matrix[64], device[64];
    float f4[4];   // near, far, fovy, aspect of the stubs
    int32_t mode;
};

/// The case's projection: each virtual is the engine's one the case's table names (taken from the class of libs that
/// has it) or a stub that logs and gives the case's value
class CaseProjection final : public sead::Projection {
public:
    const Case* pCase = nullptr;
    mutable std::vector<Call> calls;

    void Load(const Case& c, const uint8_t* bytes) {
        pCase = &c;
        std::memcpy(reinterpret_cast<uint8_t*>(static_cast<sead::Projection*>(this)) + 8, bytes + 8, 0x90);
        std::memcpy(params, bytes + 0x98, sizeof params);
    }
    void Store(uint8_t* bytes) const {
        std::memcpy(bytes + 8, reinterpret_cast<const uint8_t*>(static_cast<const sead::Projection*>(this)) + 8, 0x90);
        std::memcpy(bytes + 0x98, params, sizeof params);
    }

    f32 GetNear() const override {
        const uint64_t fn = pCase->vt[4];
        if (fn == K[kNearA] || fn == K[kNearB]) return As<sead::PerspectiveProjection>().GetNear();
        if (fn == K[kNearMatrix]) return As<sead::DirectProjection>().GetNear();
        return Log(5), pCase->f4[0];
    }
    f32 GetFar() const override {
        const uint64_t fn = pCase->vt[5];
        if (fn == K[kFarA] || fn == K[kFarB]) return As<sead::PerspectiveProjection>().GetFar();
        if (fn == K[kFarMatrix]) return As<sead::DirectProjection>().GetFar();
        return Log(6), pCase->f4[1];
    }
    f32 GetFovy() const override {
        const uint64_t fn = pCase->vt[6];
        if (fn == K[kFovyA]) return As<sead::PerspectiveProjection>().GetFovy();
        if (fn == K[kFovyZero]) return As<sead::OrthoProjection>().GetFovy();
        if (fn == K[kFovyMatrix]) return As<sead::DirectProjection>().GetFovy();
        return Log(7), pCase->f4[2];
    }
    f32 GetAspect() const override {
        const uint64_t fn = pCase->vt[7];
        if (fn == K[kAspectA]) return As<sead::PerspectiveProjection>().GetAspect();
        if (fn == K[kAspectOrtho]) return As<sead::OrthoProjection>().GetAspect();
        if (fn == K[kAspectMatrix]) return As<sead::DirectProjection>().GetAspect();
        return Log(8), pCase->f4[3];
    }
    nn::util::Float2 GetOffset() const override {
        const uint64_t fn = pCase->vt[8];
        if (fn == K[kOffsetFields]) return As<sead::PerspectiveProjection>().GetOffset();
        if (fn == K[kOffsetOrtho]) return As<sead::OrthoProjection>().GetOffset();
        if (fn == K[kOffsetMatrix]) return As<sead::DirectProjection>().GetOffset();
        Log(2);
        nn::util::Float2 v;
        std::memcpy(&v, pCase->offset, 8);
        return v;
    }
    void UpdateAttributesForDirectProjection(s32) override {
        const uint64_t fn = pCase->vt[0];
        if (fn == K[kTypeNoA] || fn == K[kTypeNoB]) return;
        const uint64_t object = fn == K[kTypeUpdate] ? kP : pCase->runtimeType;
        if (object != 0) calls.push_back({1, {object, 0, 0, 0}});
    }
    void DoUpdateMatrix(nn::util::MatrixRowMajor4x4f* pOut, s32 mode) const override {
        const uint64_t fn = pCase->vt[11];
        if (fn == K[kMatrixPersp]) return As<sead::PerspectiveProjection>().DoUpdateMatrix(pOut, mode);
        if (fn == K[kMatrixOrtho]) return As<sead::OrthoProjection>().DoUpdateMatrix(pOut, mode);
        if (fn == K[kMatrixDirect]) return As<sead::DirectProjection>().DoUpdateMatrix(pOut, mode);
        calls.push_back({3, {kP, kP + 0xc, 0, 0}});
        std::memcpy(pOut, pCase->matrix, 64);
    }
    void DoUpdateDeviceMatrix(nn::util::MatrixRowMajor4x4f* pOut, const nn::util::MatrixRowMajor4x4f& mtx,
                              s32 rotation) const override {
        if (pCase->vt[12] == K[kRotate]) return sead::Projection::DoUpdateDeviceMatrix(pOut, mtx, rotation);
        calls.push_back({4, {kP, kP + 0x4c, kP + 0xc, static_cast<uint32_t>(rotation)}});
        std::memcpy(pOut, pCase->device, 64);
    }

private:
    void Log(uint32_t id) const { calls.push_back({id, {kP, 0, 0, 0}}); }
    /// This object's fields as one of libs' classes
    template <class T>
    T As() const {
        T t;
        std::memcpy(reinterpret_cast<uint8_t*>(&t) + 8, reinterpret_cast<const uint8_t*>(static_cast<const sead::Projection*>(this)) + 8, 0x90);
        std::memcpy(reinterpret_cast<uint8_t*>(&t) + 0x98, params, sizeof(T) - 0x98 < sizeof params ? sizeof(T) - 0x98 : sizeof params);
        return t;
    }
    uint8_t params[0x58] = {};
};

/// A result: the frustum's bytes, then (Set only) the projection's
using Bytes = std::vector<uint8_t>;

bool special(float x) { return x != 0.0f && (!std::isnormal(x) || std::fabs(x) > 1e12f || std::fabs(x) < 1e-12f); }
bool any_special(const void* p, size_t from, size_t to) {
    for (size_t o = from; o < to; o += 4)
        if (special(num(p, o))) return true;
    return false;
}

/// |det| over the product of the row lengths (1: orthogonal rows; 0: singular)
double row_volume(const float* m, int n, int stride) {
    double a[4][4], det = 1.0, norms = 1.0;
    for (int r = 0; r < n; r++) {
        double s = 0.0;
        for (int c = 0; c < n; c++) a[r][c] = m[r * stride + c], s += a[r][c] * a[r][c];
        norms *= std::sqrt(s);
    }
    for (int c = 0; c < n; c++) {
        int p = c;
        for (int r = c + 1; r < n; r++)
            if (std::fabs(a[r][c]) > std::fabs(a[p][c])) p = r;
        if (a[p][c] == 0.0) return 0.0;
        for (int k = 0; k < n; k++) std::swap(a[c][k], a[p][k]);
        det *= a[c][c];
        for (int r = c + 1; r < n; r++)
            for (int k = n - 1; k >= c; k--) a[r][k] -= a[r][c] / a[c][c] * a[c][k];
    }
    return norms > 0.0 ? std::fabs(det) / norms : 0.0;
}

// F's integer bytes: the two flag bytes; P's: the dirty and depth bytes and the rotation
bool exact_word(size_t off) { return off == 0x268 || off == 0x270 + 0x08 || off == 0x270 + 0x8c; }

/// The words beyond tolerance
std::vector<size_t> beyond(const Bytes& got, const Bytes& want, bool& inexact) {
    std::vector<size_t> out;
    for (size_t o = 8; o < got.size(); o += 4) {
        if (o == 0x26c || o == 0x270 || o == 0x274) continue;   // (the pad and P's vtable word)
        const uint32_t a = word(got.data(), o), b = word(want.data(), o);
        if (a == b) continue;
        if (o == 0x268 ? (a & 0xffff) == (b & 0xffff) : (!exact_word(o) && libs_compare::near(a, b))) {
            inexact |= o != 0x268;
            continue;
        }
        out.push_back(o);
    }
    return out;
}

/// The error each plane word can have, from the engine's corners (in double): the side planes (0..3, through the corners
/// listed), then the world planes (4..9); per plane the normal's and d's. Infinity where the cross product vanishes.
struct PlaneError { double normal, d; };
/// Also: the error of a corner's position (terms that cancel in its unprojection) and of the world box's
struct Errors {
    PlaneError planes[10];
    double corner = 0.0, box = 0.0;
};
void plane_errors(const uint8_t* F, const float* inverse, Errors& errors) {
    PlaneError* const out = errors.planes;
    constexpr double kEps = 1.0 / (1 << 21);
    double corner[8][3], size[8], largest = 0.0;
    for (int i = 0; i < 8; i++) {
        size[i] = 0.0;
        for (int j = 0; j < 3; j++) corner[i][j] = num(F, 0x48 + 12 * i + 4 * j), size[i] += corner[i][j] * corner[i][j];
        size[i] = std::sqrt(size[i]);
        if (inverse) {   // (the corners are unprojected: their size is their terms')
            const double x = i % 4 == 0 || i % 4 == 1 ? -1.0 : 1.0, y = i % 4 == 0 || i % 4 == 3 ? -1.0 : 1.0;
            const double z = std::fabs(inverse[12] * x + inverse[13] * y + inverse[15]);
            const double w = std::fmax(1e-30, std::fmin(z, std::fabs(inverse[12] * x + inverse[13] * y + inverse[14] + inverse[15])));
            double terms = 0.0;
            for (int j = 0; j < 12; j++) terms = std::fmax(terms, std::fabs(double(inverse[j])));
            size[i] = std::fmax(size[i], 4.0 * terms / w);
        }
        largest = std::fmax(largest, size[i]);
    }
    double norm = 0.0, translation = 0.0;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) norm += double(num(F, 0xd8 + 16 * i + 4 * j)) * num(F, 0xd8 + 16 * i + 4 * j);
        translation += double(num(F, 0xd8 + 16 * i + 12)) * num(F, 0xd8 + 16 * i + 12);
    }
    norm = std::sqrt(norm), translation = std::sqrt(translation);
    errors.corner = inverse ? kEps * largest : 0.0;
    errors.box = kEps * (norm * largest + translation);
    constexpr int kPoints[4][3] = {{0, 1, 4}, {2, 3, 6}, {1, 2, 5}, {3, 0, 7}};
    for (int p = 0; p < 4; p++) {
        const int* k = kPoints[p];
        double a[3], b[3], la = 0.0, lb = 0.0, lc = 0.0;
        for (int j = 0; j < 3; j++) a[j] = corner[k[0]][j] - corner[k[2]][j], b[j] = corner[k[1]][j] - corner[k[2]][j];
        for (int j = 0; j < 3; j++) {
            const double c = a[(j + 1) % 3] * b[(j + 2) % 3] - a[(j + 2) % 3] * b[(j + 1) % 3];
            la += a[j] * a[j], lb += b[j] * b[j], lc += c * c;
        }
        la = std::sqrt(la), lb = std::sqrt(lb), lc = std::sqrt(lc);
        const double scale = std::fmax(size[k[0]], std::fmax(size[k[1]], size[k[2]]));
        const double e = lc > 0.0 ? kEps * (la * lb + scale * (la + lb)) / lc : INFINITY;
        out[p] = {e, e * (size[k[0]] + scale) + kEps * scale};
    }
    constexpr int kView[6] = {0, 1, -1, -1, 2, 3};
    for (int p = 0; p < 6; p++) {
        double v[3] = {0.0, 0.0, 1.0}, e = kEps, lw = 0.0;
        if (kView[p] >= 0) {
            for (int j = 0; j < 3; j++) v[j] = num(F, 0x8 + 16 * kView[p] + 4 * j);
            e += out[kView[p]].normal;
        }
        for (int i = 0; i < 3; i++) {
            double w = 0.0;
            for (int j = 0; j < 3; j++) w += num(F, 0xd8 + 16 * i + 4 * j) * v[j];
            lw += w * w;
        }
        lw = std::sqrt(lw);
        e = lw > 0.0 ? (e + kEps) * norm / lw : INFINITY;
        out[4 + p] = {e, (e + kEps) * (norm * largest + translation)};
    }
}
/// The word is a plane's, a corner's or the world box's and within the error above
bool within_plane_error(const Errors& errors, size_t off, const uint8_t* got, const uint8_t* want) {
    const PlaneError* const e = errors.planes;
    const double difference = std::fabs(double(num(got, off)) - num(want, off));
    if (off >= 0x48 && off < 0xa8) return difference <= errors.corner;
    if (off >= 0x250 && off < 0x268) return difference <= errors.box;
    if (off >= 0x1d8 && off < 0x1e0) return difference <= 2.0 * errors.corner;   // (the near plane's height)
    int p;
    if (off >= 0x8 && off < 0x48) p = static_cast<int>(off - 0x8) / 16;
    else if (off >= 0x1f0 && off < 0x250) p = 4 + static_cast<int>(off - 0x1f0) / 16;
    else return false;
    const bool d = (p < 4 ? off - 0x8 : off - 0x1f0) % 16 == 12;
    return difference <= (d ? e[p].d : e[p].normal);
}

uint32_t g_planes = 0;
uint32_t g_bad = 0, g_inexact = 0, g_special = 0, g_rounding = 0, g_singular = 0;

void nudge(void* p, size_t from, size_t to, int pattern) {
    for (size_t o = from; o < to; o += 4) {
        const bool up = ((o / 4) * 2654435761u >> (8 + pattern)) & 1;
        float x = num(p, o) * (1.0f + (up ? 4e-7f : -4e-7f));
        std::memcpy(static_cast<uint8_t*>(p) + o, &x, 4);
    }
}

/// Judges one case; `run(pattern)` gives libs' result with the inputs nudged by that pattern
template <class Run>
void judge(const char* what, uint32_t c, const Bytes& got, const Bytes& want, bool callsDiffer, bool specialInput,
           bool singular, const float* inverse, Run&& run) {
    bool inexact = false;
    const std::vector<size_t> bad = beyond(got, want, inexact);
    if (bad.empty() && !callsDiffer) {
        g_inexact += inexact;
        return;
    }
    if (!callsDiffer) {
        bool sp = specialInput;
        for (size_t o = 8; o + 4 <= want.size() && !sp; o += 4) sp = o != 0x268 && o != 0x270 && o != 0x274 && !exact_word(o) && o != 0x26c && o != 0x27c && special(num(want.data(), o)) && word(got.data(), o) != word(want.data(), o);
        if (sp) { g_special++; return; }
        if (singular) { g_singular++; return; }
        std::vector<bool> moved(bad.size());
        Errors errors;
        plane_errors(want.data(), inverse, errors);
        bool planes = true;
        for (size_t i = 0; i < bad.size(); i++) {
            moved[i] = within_plane_error(errors, bad[i], got.data(), want.data());
            planes = planes && moved[i];
        }
        if (planes) { g_planes++; return; }
        for (int k = 0; k < 16; k++) {
            const Bytes b = run(k);
            for (size_t i = 0; i < bad.size(); i++) {
                const size_t o = bad[i];
                if (exact_word(o)) { moved[i] = moved[i] || word(b.data(), o) != word(got.data(), o); continue; }
                const float d = std::fabs(num(got.data(), o) - num(want.data(), o));
                moved[i] = moved[i] || std::fabs(num(b.data(), o) - num(got.data(), o)) >= d / 32;
            }
        }
        bool all = true;
        for (const bool m : moved) all = all && m;
        if (all) { g_rounding++; return; }
    }
    if (g_bad++ < 8) {
        std::printf("%s case %u:%s", what, c, callsDiffer ? " calls" : "");
        for (size_t i = 0; i < bad.size() && i < 6; i++)
            std::printf(" +%zx %g/%g", bad[i], num(got.data(), bad[i]), num(want.data(), bad[i]));
        std::puts("");
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    uint32_t n, nt;
    uint64_t stubs[9];
    rd(&n, 4), rd(&nt, 4), rd(K, sizeof K), rd(stubs, sizeof stubs);

    for (uint32_t c = 0; c < n; c++) {
        Case k;
        uint64_t logCount;
        Bytes want(0x270 + 0xf0);
        rd(k.p, 0xf0), rd(k.vt, sizeof k.vt), rd(k.cam, 0x30), rd(k.f, 0x270), rd(&k.runtimeType, 8), rd(&logCount, 8);
        rd(&k.large, 4), rd(k.offset, 8), rd(k.matrix, 64), rd(k.device, 64), rd(k.f4, 16), rd(&k.mode, 4);
        rd(want.data() + 0x270, 0xf0), rd(want.data(), 0x270);
        std::vector<Call> calls;
        for (uint64_t i = 0; i < logCount; i++) {
            Call e;
            rd(&e.id, 4), rd(e.a, 32);
            if (e.id != 0) calls.push_back(e);
        }
        std::vector<Call> gotCalls;
        auto run = [&](const Case& kc) {
            sead::Frustum f;
            std::memcpy(static_cast<void*>(&f), kc.f, sizeof f);
            nn::util::MatrixRowMajor4x3f cam;
            std::memcpy(&cam, kc.cam, sizeof cam);
            CaseProjection p;
            p.Load(kc, kc.p);
            f.Set(cam, p, kc.mode);
            gotCalls = p.calls;
            Bytes out(0x270 + 0xf0);
            std::memcpy(out.data(), &f, 0x270);
            std::memcpy(out.data() + 0x270, kc.p, 0xf0);
            p.Store(out.data() + 0x270);
            return out;
        };
        const Bytes got = run(k);
        const bool callsDiffer = gotCalls != calls;
        const bool sp = any_special(k.p, 0xc, 0x8c) || any_special(k.p, 0x90, 0xf0) || any_special(k.cam, 0, 0x30) ||
                        any_special(k.offset, 0, 8) || any_special(k.matrix, 0, 64) || any_special(k.device, 0, 64) ||
                        any_special(k.f4, 0, 16) || k.large != 0;
        float cam[12], proj[16];
        std::memcpy(cam, k.cam, sizeof cam), std::memcpy(proj, want.data() + 0x148, sizeof proj);
        const bool singular = row_volume(cam, 3, 4) < 1e-5 || row_volume(proj, 4, 4) < 1e-5;
        float inv[16];
        std::memcpy(inv, want.data() + 0x188, sizeof inv);
        judge("set", c, got, want, callsDiffer, sp, singular, want[0x268] & 1 ? nullptr : inv, [&](int pattern) {
            Case kc = k;
            nudge(kc.p, 0xc, 0x8c, pattern), nudge(kc.p, 0x90, 0xf0, pattern), nudge(kc.cam, 0, 0x30, pattern);
            nudge(kc.offset, 0, 8, pattern), nudge(kc.matrix, 0, 64, pattern), nudge(kc.f4, 0, 16, pattern);
            return run(kc);
        });
    }

    uint32_t tanBad = 0, tanSpecial = 0;
    for (uint32_t i = 0; i < nt; i++) {
        uint32_t v, r;
        rd(&v, 4), rd(&r, 4);
        const float x = std::bit_cast<float>(v), want = std::bit_cast<float>(r), got = nn::util::Tan(x);
        if (std::isnan(want) && std::isnan(got)) continue;
        if (std::fabs(got - want) <= 1e-6f * std::fabs(want) || got == want) continue;
        if (!std::isnormal(x)) { tanSpecial++; continue; }
        if (tanBad++ < 8) std::printf("tan(%g) %g engine %g\n", x, got, want);
    }

    uint32_t np;
    rd(&np, 4);
    for (uint32_t c = 0; c < np; c++) {
        uint32_t mode, large;
        float sc[4];
        uint8_t mb[64], ob[8], fr[0x270];
        Bytes want(0x270);
        rd(&mode, 4), rd(sc, 16), rd(mb, 64), rd(ob, 8), rd(fr, 0x270), rd(&large, 4), rd(want.data(), 0x270);
        auto run = [&](int pattern) {
            float s[4];
            uint8_t m2[64], o2[8];
            sead::Frustum f;
            std::memcpy(s, sc, 16), std::memcpy(m2, mb, 64), std::memcpy(o2, ob, 8), std::memcpy(static_cast<void*>(&f), fr, 0x270);
            if (pattern >= 0) {
                nudge(s, 0, 16, pattern), nudge(m2, 0, 64, pattern), nudge(o2, 0, 8, pattern), nudge(&f.inverseView, 0, 0x30, pattern);
                if (mode & 1) std::memcpy(&f.projection, m2, 64);
                if (mode & 2) std::memcpy(&f.offset, o2, 8);
            }
            nn::util::MatrixRowMajor4x4f m;
            nn::util::Float2 o;
            std::memcpy(&m, m2, 64), std::memcpy(&o, o2, 8);
            f.SetFromProjection(s[0], s[1], s[2], s[3], mode & 1 ? f.projection : m, mode & 2 ? f.offset : o);
            Bytes out(0x270);
            std::memcpy(out.data(), &f, 0x270);
            return out;
        };
        float m[16], inv[16];
        std::memcpy(m, mb, 64), std::memcpy(inv, want.data() + 0x188, 64);
        judge("from projection", c, run(-1), want, false,
              any_special(sc, 0, 16) || any_special(mb, 0, 64) || any_special(ob, 0, 8) || any_special(fr, 0xd8, 0x108) || large,
              row_volume(m, 4, 4) < 1e-5, want[0x268] & 1 ? nullptr : inv, run);
    }

    uint32_t no;
    rd(&no, 4);
    for (uint32_t c = 0; c < no; c++) {
        uint32_t depthMode;
        uint8_t mb[64], fr[0x270];
        Bytes want(0x270);
        rd(&depthMode, 4), rd(mb, 64), rd(fr, 0x270), rd(want.data(), 0x270);
        auto run = [&](int pattern) {
            sead::Frustum f;
            nn::util::MatrixRowMajor4x4f m;
            std::memcpy(static_cast<void*>(&f), fr, 0x270), std::memcpy(&m, mb, 64);
            if (pattern >= 0) nudge(&m, 0, 64, pattern);
            f.ComputeOrthoCorners(m, depthMode);
            Bytes out(0x270);
            std::memcpy(out.data(), &f, 0x270);
            return out;
        };
        float inv[16];
        std::memcpy(inv, mb, 64);
        judge("ortho corners", c, run(-1), want, false, any_special(mb, 0, 64), false, inv, run);
    }
    std::printf("set apart: special %u, planes %u, rounding %u, singular %u; tan: %u denormal inputs\n", g_special, g_planes, g_rounding, g_singular, tanSpecial);
    const uint32_t apart = g_special + g_planes + g_rounding + g_singular + tanSpecial;
    libs_compare::summary(n + nt + np + no - apart, g_bad + tanBad, g_inexact);
    return g_bad + tanBad != 0;
}
