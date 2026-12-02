// Compares gsys::SmoothViewFocus (libs/src/gsys/gsys_View.cpp) with the engine's view_focus_smooth 0x8035d270 from
// emu.py: the focus views (floats within libs_compare's tolerance, the rest exactly) and the inverse calls' matrix
// source (the owner's camera, its attachment). The focus set is the case's bytes in place (engine layout); the owner
// is a gsys::ViewCameraHolder with a sead::DirectCamera of the transform object's matrix and the attachment's view.
// Set apart (not counted): cases whose comparison fails with a special float (an infinity, NaN, a denormal or a value
// past 1e18) among the inputs used (the step, the smoothing, the view's four distances, the view matrix), or with a
// singular or near-singular view matrix (|det| under 1e-4 of the product of its rows' lengths: the engine leaves its
// stack's residue as the inverse, libs zero), or whose engine results overflow (an infinity, NaN or a value past 1e18).
// Rounding (counted apart): the focus and direct points, when libs' and the engine's are both within the rounding error
// derived for that view (rounding.h) and that error is under 1% of the point's terms.
// Build and run: LIBS=1 hr/port/tests/run.sh view_focus_smooth [seed]
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_View.h"
#include "port/tests/libs_compare.h"
#include "port/tests/rounding.h"

namespace {

alignas(16) uint8_t g_d[0x28], g_views[0x78], g_owner[0x1f8], g_trans[0x38], g_att[0x40], g_default[0x38];

template <class T> T rd(FILE* f) { T v; if (std::fread(&v, sizeof v, 1, f) != 1) std::exit(2); return v; }
void rdn(FILE* f, void* p, size_t n) { if (std::fread(p, 1, n, f) != n) std::exit(2); }

bool special(float x) { return !std::isfinite(x) || std::fabs(x) > 1e18f || (x != 0.0f && !std::isnormal(x)); }

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    const uint32_t n = rd<uint32_t>(f);
    rdn(f, g_default + 8, 48);
    uint32_t bad = 0, shown = 0, inexact = 0, apart = 0, rounded = 0;
    for (uint32_t c = 0; c < n; c++) {
        const uint32_t view = rd<uint32_t>(f), step_bits = rd<uint32_t>(f);
        const uint8_t owner = rd<uint8_t>(f), trans = rd<uint8_t>(f), att = rd<uint8_t>(f);
        rdn(f, g_d, sizeof g_d); rdn(f, g_views, sizeof g_views); rdn(f, g_owner, sizeof g_owner);
        rdn(f, g_trans, sizeof g_trans); rdn(f, g_att, sizeof g_att);
        std::vector<uint64_t> want_src(rd<uint32_t>(f));
        for (auto& s : want_src) { s = rd<uint64_t>(f); uint8_t m[48]; rdn(f, m, 48); }
        uint8_t want[0x78];
        rdn(f, want, sizeof want);

        auto& set = *reinterpret_cast<gsys::FocusSet*>(g_d);
        set.pViews = reinterpret_cast<gsys::FocusView*>(g_views);
        sead::DirectCamera camera;
        nn::util::MatrixRowMajor4x3f m{};
        std::memcpy(&m, g_trans + 8, 48);
        camera.setByMatrix(m);
        camera.updateViewMatrix();
        gsys::ViewCameraAttachment attachment;
        std::memcpy(&attachment.view, g_att + 0x10, 48);
        gsys::ViewCameraHolder holder;
        std::memcpy(&holder.flags, g_owner + 0x8a, 2);
        holder.pCamera = trans ? &camera : nullptr;
        holder.pAttachment = att ? &attachment : nullptr;
        float step;
        std::memcpy(&step, &step_bits, 4);

        // (the matrix the engine inverts: its log's source; the inputs used)
        const float* used = want_src.empty() ? nullptr
                          : want_src[0] == 0 ? reinterpret_cast<const float*>(g_trans + 8)
                          : want_src[0] == 1 ? reinterpret_cast<const float*>(g_att + 0x10)
                                             : reinterpret_cast<const float*>(g_default + 8);
        bool apart_case = false;
        if (owner && trans) {
            const uint32_t vi = view < set.viewCount ? view : 0;
            float in[6];
            std::memcpy(in, g_views + 0x28 * vi, 16), in[4] = step, in[5] = set.smoothing;
            for (float x : in) apart_case |= special(x);
            if (used) {
                double norms = 1;
                for (int r = 0; r < 3; r++) {
                    double s = 0;
                    for (int k = 0; k < 4; k++) apart_case |= special(used[4 * r + k]);
                    for (int k = 0; k < 3; k++) s += double(used[4 * r + k]) * used[4 * r + k];
                    norms *= std::sqrt(s);
                }
                const auto e = [&](int r, int k) { return double(used[4 * r + k]); };
                const double det = e(0, 0) * (e(1, 1) * e(2, 2) - e(1, 2) * e(2, 1)) - e(0, 1) * (e(1, 0) * e(2, 2) - e(1, 2) * e(2, 0)) +
                                   e(0, 2) * (e(1, 0) * e(2, 1) - e(1, 1) * e(2, 0));
                if (!(std::fabs(det) >= 1e-4 * norms)) apart_case = true;
            }
        }

        gsys::SmoothViewFocus(set, view, owner ? &holder : nullptr, step);

        // (the source libs inverts, as the engine's log names it)
        std::vector<uint64_t> got_src;
        if (owner && trans) {
            const bool useAttachment = !(set.flags & 2) && (holder.flags & 0x21) && (holder.flags & 2) && att;
            got_src.push_back(useAttachment ? 1 : 0);
        }
        std::vector<uint32_t> got(0x78 / 4), exp(0x78 / 4);
        std::memcpy(got.data(), g_views, 0x78), std::memcpy(exp.data(), want, 0x78);
        int cmp = libs_compare::compare_floats(got, exp);
        if (got_src != want_src) cmp = 2;
        // (overflow: an infinity, NaN or a value past 1e18 in the engine's results from finite inputs)
        if (owner && trans) {
            const uint32_t vi = view < set.viewCount ? view : 0;
            for (int i = 0; i < 10; i++) {
                float x;
                std::memcpy(&x, want + 0x28 * vi + 4 * i, 4);
                if (!std::isfinite(x) || std::fabs(x) > 1e18f) apart_case = true;
            }
        }
        // (the rounding: each float that differs is a point, within the derived bound on both sides)
        if (cmp == 2 && !apart_case && got_src == want_src && used) {
            nn::util::MatrixRowMajor4x3f viewMatrix;
            std::memcpy(&viewMatrix, used, sizeof viewMatrix);
            rounding::Rounded inv[3][4];
            rounding::Inverse(inv, viewMatrix);
            const uint32_t vi = view < set.viewCount ? view : 0;
            const auto& v = reinterpret_cast<const gsys::FocusView*>(g_views)[vi];
            bool within = true;
            for (int i = 0; i < 0x78 / 4; i++) {
                if (libs_compare::near(got[i], exp[i])) continue;
                const int k = i - 10 * (int)vi - 4;
                if (k < 0 || k >= 6) { within = false; break; }
                const int r = k % 3;
                const rounding::Rounded p = inv[r][3] - inv[r][2] * rounding::Rounded(k < 3 ? v.focus : v.direct);
                double scale = 0;
                for (int q = 0; q < 3; q++) scale = std::fmax(scale, std::fabs(inv[q][3].value) + std::fabs(inv[q][2].value * (k < 3 ? v.focus : v.direct)));
                within = within && p.error <= 1e-2 * scale && p.Holds(std::bit_cast<float>(got[i])) && p.Holds(std::bit_cast<float>(exp[i]));
            }
            if (within) { rounded++; continue; }
        }
        if (cmp == 2 && apart_case) { apart++; continue; }
        if (cmp == 1) inexact++;
        if (cmp == 2) {
            bad++;
            if (shown++ < 10) {
                std::printf("case %u:%s\n", c, got_src != want_src ? " inverse source" : "");
                for (int i = 0; i < 0x78 / 4; i++)
                    if (got[i] != exp[i]) std::printf("  +0x%02x libs %08x engine %08x\n", 4 * i, got[i], exp[i]);
            }
        }
    }
    libs_compare::summary(n, bad, inexact);
    std::printf("within the derived rounding bound: %u\n", rounded);
    std::printf("set apart: %u (special input, singular or near-singular view)\n", apart);
    return bad != 0;
}
