// The libs/ variant of host.cpp: runs tera::CellSplit, tera::HeightSampleBounded and tera::HeightSample
// (libs/src/tera/tera_Height.cpp) on emu.py's cases and compares the result words with the engine's (libs_compare:
// floats within tolerance, integers exact); tera::DrawView::Select and
// tera::SceneViewSetup (tera_View.cpp) on the whole data region and the calls they make, in order. The data region is mapped at emu.py's address and mirrored 4 GiB above, where the
// samplers' wrapped texel offsets read.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_height_view [seed]
#include <sys/mman.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/tests/libs_compare.h"
#include "tera/tera_GridMesh.h"
#include "tera/tera_Height.h"

namespace {
constexpr uint64_t kData = 0x10000000, kDataSize = 0x40000, kHigh = kData + 0x100000000ull;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);
uint8_t* const g_high = reinterpret_cast<uint8_t*>(kHigh);
template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
float fb(uint64_t bits) { float f; uint32_t u = (uint32_t)bits; std::memcpy(&f, &u, 4); return f; }

// Degenerate inputs the random cases make, counted apart (not behaviour):
// - a cell coordinate that is NaN or past the s32 range: the engine's saturating conversion gives -1 / INT_MAX, libs'
//   conversion another integer; every consumer clamps the cell into the texture, to the same texel;
// - a height that overflows: the engine's fused multiply-adds keep a finite result near FLT_MAX where libs' separate
//   multiply and add round to infinity.
bool degenerate_axis(float c, float n) { return c != c || n != n || !(std::fabs(c) < 2147483648.0f) || !(std::fabs(n) < 1073741824.0f); }
/// A height result is (hi - lo) x t + lo over the view's range: where it cancels to near zero, the engine's fused
/// multiply-add and libs' rounded product differ by the rounding of the operands, not of the result. Within 1e-6 of
/// the range's magnitude the two are the same height.
bool near_height(uint32_t libs, uint32_t engine, const tera::ViewParams* view) {
    const float l = fb(libs), e = fb(engine);
    const float scale = std::fmax(std::fabs(view->height_lo), std::fabs(view->height_hi));
    return std::isfinite(l) && std::isfinite(e) && std::fabs(l - e) <= 1e-6f * scale;
}
// - a terrain the view select cannot take: a root size, world scale or height that is not finite or not positive, a
//   root or node level past the 30 bits of the tile count, a probe of more texels than an s32 holds; a setup whose
//   world size is NaN.
bool degenerate_select(const tera::DrawView& v, const tera::Scene& s, const std::vector<std::pair<uint64_t, uint64_t>>& script) {
    const float w = s.root_size * s.world_scale;
    if (!(std::isfinite(w) && w > 0 && s.root_size >= 1.0f && s.root_size < 1e9f)) return true;
    if (s.max_level > 30 || !std::isfinite(v.level_distance_scale)) return true;
    for (const auto& [tag, word] : script)
        if (tag == 3 && !std::isfinite(fb(word))) return true;
    for (int32_t i = 0; i < s.descriptors.size(); i++)
        if (s.descriptors[i]->id == 0) {
            const float q = v.probe_distance / (w / std::exp2(std::round(std::log2(s.root_size))) / s.descriptors[i]->texels);
            return !(std::fabs(q) < 2e9f);
        }
    return false;
}
bool degenerate_overflow(uint32_t libs, uint32_t engine) {
    const float l = fb(libs), e = fb(engine);
    return std::isinf(l) && !std::isinf(e) && std::fabs(e) > 1e36f;
}

enum : uint64_t { T_LOCK = 1, T_UNLOCK, T_QUERY, T_RES, T_SEL, T_CAST, T_SETSIZE, T_RANGES, T_UPDATE };
std::vector<std::pair<uint64_t, uint64_t>> g_script;
std::vector<bool> g_taken;
std::vector<uint64_t> g_log;
uint64_t pop(uint64_t tag) {
    for (size_t i = 0; i < g_script.size(); i++)
        if (g_script[i].first == tag && !g_taken[i]) return g_taken[i] = true, g_script[i].second;
    return 0;
}
void log(uint64_t tag, std::initializer_list<uint64_t> words) {
    g_log.push_back(tag), g_log.push_back(words.size());
    g_log.insert(g_log.end(), words.begin(), words.end());
}
uint64_t ad(const void* p) { return reinterpret_cast<uint64_t>(p); }
uint32_t bf(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
}  // namespace

// ---- the engine functions (the same as emu.py's stubs) ----
namespace tera {
void ViewSetSize(DrawView* view, const Scene* scene, f32 size) {
    log(T_SETSIZE, {ad(view), ad(scene), bf(size)});
    uint64_t b[9];
    for (auto& w : b) w = pop(T_SETSIZE);
    std::memcpy(static_cast<void*>(&view->params), b, 0x44);
}
void ViewRangesUpdate(DrawView* view, u32 arg) { log(T_UPDATE, {ad(view), arg}); }
LodRanges* GroundStage::GetStageRanges(void* stage) { log(T_RANGES, {ad(stage)}); return reinterpret_cast<LodRanges*>(pop(T_RANGES)); }
GroundStage* GroundStage::CastFrom(void* stage) { log(T_CAST, {ad(stage)}); return reinterpret_cast<GroundStage*>(pop(T_CAST)); }
void Mutex::Lock() { log(T_LOCK, {ad(this)}); }
void Mutex::Unlock() { log(T_UNLOCK, {ad(this)}); }
GroundResult QueryGroundHeight(f32* height, const nn::util::Float2& p, Scene* scene, u32 level, u32 imageLevel, bool a, bool b) {
    log(T_QUERY, {bf(*height), bf(p.x), bf(p.y), ad(scene), level, imageLevel, a, b});
    *height = fb(pop(T_QUERY));
    return GroundResult::kNone;
}
void StageHeader::Select(Scene* scene, ViewContext* c, u32 index, u32 parity) {
    log(T_SEL, {ad(this), ad(scene), ad(c->view), bf(c->eye[0]), bf(c->eye[1]), bf(c->eye[2]), c->resolution, c->record_base, index, parity});
}
}  // namespace tera

namespace {
struct Mesh final : tera::GridMesh {
    u32 GetCellsX() const override { log(T_RES, {ad(this)}); return (u32)pop(T_RES); }
};
}  // namespace

/// Whether the log's 32-bit word k (two to a value) is a float: the size, the query's height and point, the eye
static bool is_log_float(const std::vector<uint64_t>& log, size_t k) {
    if (k & 1) return false;
    for (size_t at = 0; at + 1 < log.size(); at += 2 + log[at + 1]) {
        if (k / 2 < at + 2 || k / 2 >= at + 2 + log[at + 1]) continue;
        const size_t arg = k / 2 - at - 2;
        return (log[at] == T_SETSIZE && arg == 2) || (log[at] == T_QUERY && arg < 3) || (log[at] == T_SEL && arg >= 3 && arg < 6);
    }
    return false;
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    for (uint8_t* m : {g_data, g_high})
        if (mmap(m, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != m) {
            std::perror("mmap");
            return 2;
        }
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t ns[5];
    if (!f || std::fread(ns, 4, 5, f) != 5) return 2;
    const char* names[5] = {"cell_split", "height_sample_bounded", "height_sample", "view_select", "scene_view_setup"};
    uint32_t bad[5] = {}, inexact = 0, total = 0, degenerate = 0;
    for (int kind = 0; kind < 5; kind++) {
        for (uint32_t i = 0; i < ns[kind]; i++) {
            uint32_t k, nchunks;
            if (!rd(f, k) || !rd(f, nchunks) || k != (uint32_t)kind) return 3;
            std::memset(g_data, 0, kDataSize);
            for (uint32_t c = 0; c < nchunks; c++) {
                uint64_t a;
                uint32_t len;
                if (!rd(f, a) || !rd(f, len) || a < kData || a + len > kData + kDataSize) return 3;
                if (std::fread(reinterpret_cast<void*>(a), 1, len, f) != len) return 3;
            }
            std::memcpy(g_high, g_data, kDataSize);
            uint64_t p[16];
            uint32_t nscript, nlog, outlen;
            if (std::fread(p, 8, 16, f) != 16 || !rd(f, nscript)) return 3;
            g_script.resize(nscript);
            for (auto& e : g_script)
                if (!rd(f, e.first) || !rd(f, e.second)) return 3;
            g_taken.assign(nscript, false);
            if (!rd(f, nlog)) return 3;
            std::vector<uint64_t> want_log(nlog);
            if (nlog && std::fread(want_log.data(), 8, nlog, f) != nlog) return 3;
            if (!rd(f, outlen)) return 3;
            std::vector<uint8_t> want(outlen);
            if (outlen && std::fread(want.data(), 1, outlen, f) != outlen) return 3;
            total++;
            g_log.clear();
            if (kind >= 3) {
                bool odd;
                if (kind == 3) {
                    auto* view = reinterpret_cast<tera::DrawView*>(p[0]);
                    auto* scene = reinterpret_cast<tera::Scene*>(p[1]);
                    odd = view->level_base != 0 && degenerate_select(*view, *scene, g_script);
                    // (the first mesh: the host's class for the call)
                    static const Mesh mesh{};
                    const uint64_t vtable = *reinterpret_cast<uint64_t*>(view->meshes[0]);
                    std::memcpy(static_cast<void*>(view->meshes[0]), &mesh, 8);
                    view->Select(scene, reinterpret_cast<const float*>(p[2]));
                    std::memcpy(static_cast<void*>(view->meshes[0]), &vtable, 8);
                } else {
                    auto* scene = reinterpret_cast<tera::Scene*>(p[0]);
                    odd = std::isnan(scene->root_size * scene->world_scale);
                    tera::SceneViewSetup(scene, (uint32_t)p[1]);
                }
                std::vector<uint32_t> got(want.size() / 4), w(want.size() / 4), gl, wl;
                std::memcpy(got.data(), g_data, got.size() * 4);
                std::memcpy(w.data(), want.data(), w.size() * 4);
                auto words = [](const std::vector<uint64_t>& v, std::vector<uint32_t>& o) {
                    for (uint64_t x : v) o.push_back((uint32_t)x), o.push_back((uint32_t)(x >> 32));
                };
                words(g_log, gl), words(want_log, wl);
                // (the ranges' base, scaled: the views' own and their stages')
                std::vector<uint64_t> bases;
                for (const auto& e : g_script)
                    if (e.first == T_RANGES && e.second) bases.push_back(ad(&reinterpret_cast<tera::LodRanges*>(e.second)->base));
                if (kind == 4) {
                    auto* scene = reinterpret_cast<tera::Scene*>(p[0]);
                    for (int32_t v = 0; v < (int32_t)scene->views.size(); v++) bases.push_back(ad(&scene->views[v].view->ranges.base));
                }
                auto is_base = [&](size_t k) { return std::find(bases.begin(), bases.end(), kData + 4 * k) != bases.end(); };
                const int cmp = std::max(libs_compare::compare(got, w, is_base), libs_compare::compare(gl, wl, [&](size_t k) { return is_log_float(want_log, k); }));
                if (cmp == 2 && odd) { degenerate++; continue; }
                if (cmp == 1) inexact++;
                if (cmp == 2 && bad[kind]++ < 6) {
                    std::printf("case %s %u:", names[kind], i);
                    for (size_t j = 0; j < got.size(); j++)
                        if (got[j] != w[j]) { std::printf(" [%zx] %08x / %08x", 4 * j, got[j], w[j]); break; }
                    for (size_t j = 0; j < std::max(gl.size(), wl.size()); j++)
                        if (j >= gl.size() || j >= wl.size() || (gl[j] != wl[j] && !(is_log_float(want_log, j) && libs_compare::near(gl[j], wl[j])))) { std::printf(" log [%zu] of %zu / %zu", j, gl.size(), wl.size()); break; }
                    std::printf("\n");
                }
                continue;
            }
            std::vector<uint32_t> got;
            if (kind == 0) {
                tera::Cell c;
                tera::CellSplit(&c, (p[1] & 1) != 0, fb(p[2]), fb(p[3]), fb(p[4]), fb(p[5]));
                got.resize(4);
                std::memcpy(got.data(), &c, 16);
            } else {
                const float r = kind == 1 ? tera::HeightSampleBounded(reinterpret_cast<tera::HeightSamplerBounded*>(p[0]),
                                                                     fb(p[1]), fb(p[2]))
                                          : tera::HeightSample(reinterpret_cast<tera::ViewParams*>(p[0]),
                                                               reinterpret_cast<tera::HeightSampler*>(p[1]), fb(p[2]),
                                                               fb(p[3]));
                got.resize(1);
                std::memcpy(got.data(), &r, 4);
            }
            std::vector<uint32_t> w(want.size() / 4);
            std::memcpy(w.data(), want.data(), w.size() * 4);
            int cmp = libs_compare::compare(got, w, [&](size_t k) { return kind != 0 || k >= 2; });   // (the cell: its two fractions)
            if (cmp == 2 && kind != 0 && got.size() == 1 && w.size() == 1) {
                const tera::ViewParams* view = kind == 1 ? reinterpret_cast<tera::HeightSamplerBounded*>(p[0])->view
                                                         : reinterpret_cast<tera::ViewParams*>(p[0]);
                if (near_height(got[0], w[0], view)) cmp = 1;
            }
            bool odd = false;
            if (kind == 0) odd = degenerate_axis(fb(p[2]), fb(p[4])) || degenerate_axis(fb(p[3]), fb(p[5]));
            if (kind != 0 && !got.empty() && !w.empty()) odd = degenerate_overflow(got[0], w[0]);
            if (cmp == 2 && odd) {
                degenerate++;
                continue;
            }
            if (cmp == 1) inexact++;
            if (cmp == 2 && bad[kind]++ < 6) {
                std::printf("%s %u:", names[kind], i);
                for (size_t j = 0; j < got.size() && j < w.size(); j++) std::printf(" libs %08x engine %08x", got[j], w[j]);
                std::printf("\n");
            }
        }
    }
    for (int kind = 0; kind < 5; kind++) std::printf("%s: %u cases, %u differ\n", names[kind], ns[kind], bad[kind]);
    std::printf("bitwise: %u of %u not bitwise equal (within tolerance)\n", inexact, total);
    std::printf("degenerate: %u (a NaN or out-of-range cell coordinate, an overflowing height, a terrain that is none)\n", degenerate);
    return bad[0] + bad[1] + bad[2] + bad[3] + bad[4] ? 1 : 0;
}
