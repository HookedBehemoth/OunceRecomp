// gsys::RmViewRecord::WriteSceneView (kind 1), WriteCameras (kind 2), WriteSetup (kind 3) and WriteViewPool (kind 4)
// (gsys_ViewBlocksWrite.cpp, gsys_View.cpp) on the cases of emu.py, in place: the calls in order and every word, exact,
// but the words the camera members are computed into. The engine fuses some of those multiply-adds. Each such word is computed once more here in
// double with the bound of what single precision may be off (u = 2^-24 an operation, propagated): both the engine's word
// and libs' must be within it. A bound that is not finite (a division by a value that may be 0) sets the word apart.
// 300 cases, seeds 1..3: 0 differ. 2996 of 3108 instructions; the rest: blocks without memory, and alignment getters that
// cannot be there. 27 planted bugs: 26 caught, one changes nothing (the first camera not copied to itself).
// Build and run: LIBS=1 hr/port/tests/run.sh view_cameras [seed]
#include "port/tests/arena.h"

#include <algorithm>
#include <cmath>

#include "gsys/gsys_EnvUniformBlock.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_View.h"
#include "gsys/gsys_ViewCreate.h"

using namespace arena;

namespace {
const Case* g_case;
uint32_t g_apart, g_rounded;

/// A value and how far off a single-precision one may be
struct V {
    double v = 0, e = 0;
    V(double x = 0, double err = 0) : v(x), e(err) {}
};
V rounded(double v, double e) { return {v, e + std::ldexp(std::fabs(v) + e, -24)}; }
V operator+(V a, V b) { return rounded(a.v + b.v, a.e + b.e); }
V operator-(V a) { return {-a.v, a.e}; }
V operator-(V a, V b) { return a + -b; }
V operator*(V a, V b) { return rounded(a.v * b.v, std::fabs(a.v) * b.e + std::fabs(b.v) * a.e + a.e * b.e); }
V operator/(V a, V b) {
    if (b.e > 0 && std::fabs(b.v) <= b.e) return {0, INFINITY};
    const double r = a.v / b.v;
    return rounded(r, b.e == 0 && a.e == 0 ? 0 : (a.e + std::fabs(r) * b.e) / (std::fabs(b.v) - b.e));
}
std::map<uint32_t, V> g_bounds;   // by arena offset
struct Out {
    uint64_t base;
    void operator()(uint32_t at, V v) const { g_bounds[static_cast<uint32_t>(base - kData) + at] = v; }
};

void bound_camera(const agl::ViewCamera& c, bool cut, const nn::util::MatrixRowMajor4x3f& view,
                  const nn::util::MatrixRowMajor4x4f& projection, const sead::Frustum& depth) {
    const uint64_t copy = u(c.viewBlock.GetCpuAddress());
    const auto* members = c.viewBlock.GetLayout()->pMembers;
    const auto& v = view.m;
    for (const int member : {0, 4}) {
        if (member == 4 && !cut) continue;
        const Out m0{copy + members[member].offset};
        for (int r = 0; r < 4; r++)
            for (int k = 0; k < 4; k++) {
                const auto& p = projection.m;
                V s = V(v[0][k]) * p[r][0] + V(v[1][k]) * p[r][1] + V(v[2][k]) * p[r][2];
                m0(0x30 + 16 * r + 4 * k, k == 3 ? s + p[r][3] : s);
            }
        auto cof = [&](int a, int b, int d, int e) { return V(v[a / 4][a % 4]) * v[b / 4][b % 4] - V(v[d / 4][d % 4]) * v[e / 4][e % 4]; };
        // (words of the 3x4 view numbered by row)
        V adj[3][3] = {{cof(5, 10, 6, 9), cof(2, 9, 1, 10), cof(1, 6, 2, 5)},
                       {cof(6, 8, 4, 10), cof(0, 10, 2, 8), cof(2, 4, 0, 6)},
                       {cof(4, 9, 5, 8), cof(1, 8, 0, 9), cof(0, 5, 1, 4)}};
        V det = V(v[0][0]) * adj[0][0] + V(v[0][1]) * adj[1][0] + V(v[0][2]) * adj[2][0];
        if (det.v == 0) continue;   // (identity, exact)
        const V inv = V(1) / det;
        for (int r = 0; r < 3; r++) {
            V t;
            for (int k = 0; k < 3; k++) {
                const V x = adj[r][k] * inv;
                m0(0xb0 + 16 * r + 4 * k, x);
                t = t - x * v[k][3];
            }
            m0(0xb0 + 16 * r + 12, t);
        }
    }
    {
        const auto& f = depth;
        const V n = f.nearZ, fa = f.farZ, aspect = f.aspect, tan = f.tanHalfFovy, range = V((float)(f.farZ - f.nearZ));
        const Out m1{copy + members[1].offset};
        const V tx = aspect * tan, ratio = n / fa, inv = range.v != 0 ? V(1) / range : V(1);
        m1(0x8, ratio), m1(0xc, V(1) - ratio), m1(0x10, inv), m1(0x14, n * inv), m1(0x24, V(1) / (V(1) - ratio));
        m1(0x2c, V(1) / tx), m1(0x30, tx);
    }
    const auto& f = c.frustum;
    const auto& p = f.projection.m;
    const V n = f.nearZ, fa = f.farZ, aspect = f.aspect, tan = f.tanHalfFovy, range = V((float)(f.farZ - f.nearZ));
    const Out m22{copy + members[22].offset};
    auto inverse = [](V x) { return x.v > 0 ? V(1) / x : V(1); };
    const V inv = inverse(range), invFar = inverse(fa), tx = tan * aspect, rest = V(1) - n * invFar;
    m22(0xc, rest), m22(0x1c, n * inv), m22(0x20, range * invFar), m22(0x24, range * inverse(n)), m22(0x2c, V(1) / rest);
    m22(0x1e0, tx * -2), m22(0x1e8, tx + V(0.5) * p[0][2] * tx * -2), m22(0x1ec, tan + tan * -0.5 * p[1][2] * 2), m22(0x1f4, V(1) / tx);
    m22(0x20c, inv * ((f.flags & sead::Frustum::Flag_ProjectionSign) != 0 ? -n : fa));
}

/// Kind 4: the frustum member's two parts that the engine copies from its stack without having set them
bool undefined(const Case& k, uint32_t off) {
    if (k.kind != 4) return false;
    const auto& view = at<gsys::RmViewRecord>(k.a[0]);
    const agl::ViewCamera& camera = view.pCameras[k.a[1] < view.cameraCount ? k.a[1] : 0];
    if ((k.a[5] & 1) == 0 && (camera.flags46a & 1) == 0) return false;
    const uint64_t member = u(camera.viewBlock.GetCpuAddress()) + camera.viewBlock.GetLayout()->pMembers[22].offset;
    const uint64_t at = kData + off - member;
    return (at >= 0x218 && at < 0x220) || (at >= 0x224 && at < 0x240);
}

bool within(uint32_t off) {
    const auto it = g_bounds.find(off);
    if (it == g_bounds.end()) return false;
    if (!std::isfinite(it->second.e) || std::isnan(it->second.v)) return g_apart++, true;
    if (!std::isfinite(it->second.v)) return false;
    auto ok = [&](float x) { return std::fabs(x - it->second.v) <= it->second.e * (1 + 1e-6); };
    return ok(bf(g_want_word)) && ok(at<float>(kData + off)) ? g_rounded++, true : false;
}
}  // namespace

namespace gsys {
const void* GetPrimitiveTexture(s32 i) { return at<const void*>(g_case->a[2] + 8 + 8 * static_cast<uint64_t>(i)); }
u32 GetGraphicsDepthMode() { return static_cast<u32>(g_case->a[g_case->kind == 4 ? 7 : 2]); }
const u32* GetViewSetupColors() { return &at<u32>(g_case->a[7]); }
}  // namespace gsys

int main(int argc, char** argv) {
    const int r = run(
        argc, argv,
        [](const Case& k) {
            g_case = &k, g_bounds.clear();
            auto& view = at<gsys::RmViewRecord>(k.a[0]);
            for (u32 i = 0; i < view.cameraCount; i++) block(&view.pCameras[i].viewBlock);
            if (k.kind == 1) {
                for (auto& e : view.envBlocks) block(&e.block);
                view.WriteSceneView(static_cast<s32>(k.a[1]));
            } else if (k.kind == 2) {
                const bool cut = (k.a[1] & 1) != 0;
                for (u32 i = 0; i < view.cameraCount; i++)
                    if (view.pCameras[i].flags46a & 1) bound_camera(view.pCameras[i], cut, view.pCameras[i].viewMatrix, view.pCameras[i].frustum.projection, view.pCameras[i].frustum);
                view.WriteCameras(cut, gsys::GetGraphicsDepthMode() != 0);
            } else if (k.kind == 4) {
                const auto& matrix = at<nn::util::MatrixRowMajor4x3f>(k.a[2]);
                const auto& projection = at<nn::util::MatrixRowMajor4x4f>(k.a[3]);
                const auto& frustum = at<sead::Frustum>(k.a[4]);
                const bool always = k.a[5] & 1, cut = k.a[6] & 1;
                const auto& camera = view.pCameras[k.a[1] < view.cameraCount ? k.a[1] : 0];
                if (always || (camera.flags46a & 1)) bound_camera(camera, cut, matrix, projection, frustum);
                view.WriteViewPool(static_cast<u32>(k.a[1]), matrix, projection, frustum, always, cut);
            } else {
                view.WriteSetup((s32)k.a[1], (s32)k.a[2], (s32)k.a[3], (s32)k.a[4], at<nn::util::MatrixRowMajor4x3f>(k.a[5]), at<nn::util::Float2>(k.a[6]));
            }
        },
        [](const Case& k, uint32_t off) { return undefined(k, off) || within(off); });
    std::printf("words within the rounding bound: %u, words set apart: %u\n", g_rounded, g_apart);
    return r;
}
