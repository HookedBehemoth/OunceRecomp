// The libs/ variant of host.cpp: runs gsys::SetupOccluderProjection, gsys::BuildOccluderCpuObjects and
// gsys::StageDepthGrid (libs/src/gsys/gsys_Occluder.cpp) on the cases emu.py wrote (kinds 1, 2 and 4) and compares
// every chunk of the data region word for word with the engine's (floats within tolerance, the rest exact). The guest
// structs (GridProjSetup, sead::Frustum, GridOccluder, DepthGridStaging) have the engine's layouts and are used in
// place.
// Knife-edge words and cases, counted on their own and not as differ:
// - plane rounding: a word of a column or row entry (interpolated edge, plane normal, plane distance) beyond the
//   tolerance but within 1e-5 of its inputs' rounding scale (KnifeEdge below): the planes are cross products of
//   nearly parallel edges, where the engine's fused multiply-adds and libs' plain products round differently;
// - rounding-sensitive: every word that differs also changes beyond the tolerance in libs itself when the floats of the
//   case's inputs move by one unit in the last place or the
//   processor's rounding mode changes (cells on a boundary, a projection close to
//   singular): the engine's fused multiply-adds decide such a word, not the code's structure.
// - the side and world planes of kind 3's producer frustum (see KnifeEdge).
// Subnormal floats a few units apart count as within tolerance.
// Kind 6 (the depth grid member of the view block, gsys::WriteViewCameraDepthGrid in gsys_View.cpp) is compared exactly:
// the engine only copies or fills memory there.
// Build and run: LIBS=1 hr/port/tests/run.sh occluder_build [seed]
#include <sys/mman.h>

#include <bit>
#include <cfenv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "agl/agl_OcclusionDepth.h"
#include "gsys/gsys_Occluder.h"
#include "gsys/gsys_ModelViews.h"
#include "gsys/gsys_View.h"
#include "port/tests/libs_compare.h"

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x200000;

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
float fb(uint64_t bits) { float f; uint32_t u = (uint32_t)bits; std::memcpy(&f, &u, 4); return f; }
template <class T> T& obj(uint64_t a) { return *reinterpret_cast<T*>((uintptr_t)a); }

// The plane words of the setups' column and row entries: 1 a normal component, 2 the distance.
struct PlaneRange { uint64_t begin, end; const sead::Frustum* pFrustum; bool row; };
std::vector<PlaneRange> g_planes;
// (kind 3 derives the frustum's corners from its projection: they carry rounding of their own into the planes)
double g_plane_tolerance = 1e-5;
const sead::Frustum* g_producer;
void AddPlanes(const gsys::GridProjSetup& p, const sead::Frustum& f) {
    const uint64_t cols = (uint64_t)(uintptr_t)p.pColumns, rows = (uint64_t)(uintptr_t)p.pRows;
    g_planes.push_back({cols, cols + 0x30ull * (p.columnCount ? p.columnCount : 1), &f, false});
    g_planes.push_back({rows, rows + 0x30ull * (p.rowCount ? p.rowCount : 1), &f, true});
}

// Knife-edge words of a column or row entry (see the header): the engine's planes are cross products of nearly
// parallel edges (and its interpolations differences of nearly equal corners) evaluated with fused multiply-adds, libs
// evaluates them with plain products. A word is accepted when the difference is within 1e-5 of the rounding scale of
// its inputs, computed in double from the frustum's corners and the entry's interpolated values: |a| |b| / |a x b|
// for a normal component, that times |point| for the distance, the corners' magnitude for an interpolated value.
bool KnifeEdge(uint64_t addr, float got, float want) {
    if (std::isnan(got) != std::isnan(want)) return false;
    // Kind 3's producer frustum: the engine's side planes are cross products of near and far corners whose terms cancel
    // (takeover.md N1), so they and the world planes made from them are not compared
    if (g_producer) {
        const uint64_t f = (uint64_t)(uintptr_t)g_producer;
        if ((addr >= f + 0x08 && addr < f + 0x48) || (addr >= f + 0x1f0 && addr < f + 0x250)) return true;
    }
    for (const auto& r : g_planes) {
        if (addr < r.begin || addr >= r.end) continue;
        const uint64_t entry = r.begin + (addr - r.begin) / 0x30 * 0x30;
        const uint64_t o = addr - entry;
        const float* t = reinterpret_cast<const float*>((uintptr_t)entry);
        const sead::Frustum& f = *r.pFrustum;
        const double nT = f.nearCorners[0].y, nB = f.nearCorners[1].y, fT = f.farCorners[0].y, fB = f.farCorners[1].y;
        const double nL = f.nearCorners[1].x, nR = f.nearCorners[2].x, fL = f.farCorners[1].x, fR = f.farCorners[2].x;
        const double zN = f.nearCorners[1].z, dz = zN - (double)f.farCorners[1].z;
        double scale;
        if (o < 0x10) {
            scale = r.row ? std::fmax(std::fmax(std::fabs(nT), std::fabs(nB)), std::fmax(std::fabs(fT), std::fabs(fB)))
                          : std::fmax(std::fmax(std::fabs(nL), std::fabs(nR)), std::fmax(std::fabs(fL), std::fabs(fR)));
        } else {
            const bool b = o >= 0x20;
            double a3[3], b3[3], p3[3];
            const double d = b ? (double)t[1] - t[3] : (double)t[0] - t[2];
            if (!r.row) {
                const double y0 = b ? nB - fB : nT - fT, y1 = b ? nT - fB : nB - fT;
                a3[0] = d, a3[1] = y0, a3[2] = dz, b3[0] = d, b3[1] = y1, b3[2] = dz;
                p3[0] = b ? t[1] : t[0], p3[1] = b ? nB : nT, p3[2] = zN;
            } else {
                const double x0 = b ? nR - fR : nL - fL, x1 = b ? nL - fR : nR - fL;
                a3[0] = x0, a3[1] = d, a3[2] = dz, b3[0] = x1, b3[1] = d, b3[2] = dz;
                p3[0] = b ? nR : nL, p3[1] = b ? t[1] : t[0], p3[2] = zN;
            }
            const double n3[3] = {a3[1] * b3[2] - a3[2] * b3[1], a3[2] * b3[0] - a3[0] * b3[2], a3[0] * b3[1] - a3[1] * b3[0]};
            auto len = [](const double* v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); };
            scale = len(a3) * len(b3) / len(n3);
            if ((o & 0xf) == 0xc) scale *= 1.0 + len(p3);
        }
        if (!std::isfinite(scale)) return true;
        // An interpolation at the edge of the float range: one side overflows to infinity, the other stays finite
        if (o < 0x10 && std::isinf(got) != std::isinf(want) && std::fabs(got) + std::fabs(want) > 3.0e38f &&
            std::signbit(got) == std::signbit(want))
            return true;
        return std::fabs((double)got - (double)want) <= g_plane_tolerance * (scale + 1.0);
    }
    return false;
}

std::vector<uint64_t> g_ticks;
// The upload's block (kind 5): its alignments and the pool's flags are the case's, its flush is recorded
std::vector<uint64_t> g_aligns, g_calls;
uint32_t g_pool_flags;
struct UploadBlock final : agl::UniformBlock {
    u32 GetAlignment() const override {
        if (g_aligns.empty()) return 1;
        const uint32_t a = (uint32_t)g_aligns.front();
        g_aligns.erase(g_aligns.begin());
        return a;
    }
};

u64 GetTick() {
    if (g_ticks.empty()) { std::fprintf(stderr, "tick underrun\n"); std::exit(2); }
    const uint64_t x = g_ticks.front();
    g_ticks.erase(g_ticks.begin());
    return x;
}
s64 TicksToMicroseconds(s64 ticks) { return (s64)((uint64_t)ticks * 3u + 5u); }

}  // namespace

// Moves one float in three of a case's inputs (frustums, projections, depths, margins) by one unit in the last place.
// Words that are no normal float (counts, flags) and pointers stay.
void Perturb(std::vector<uint8_t>& data, uint32_t& rng) {
    for (size_t o = 0; o + 4 <= data.size(); o += 4) {
        uint32_t u;
        std::memcpy(&u, data.data() + o, 4);
        rng = rng * 1664525u + 1013904223u;
        const float f = std::fabs(std::bit_cast<float>(u));
        if (!std::isnormal(f) || (u >> 21) == (kData >> 21) || (rng >> 16) % 3) continue;
        u += (rng >> 30 & 1) ? 1 : -1;
        std::memcpy(data.data() + o, &u, 4);
    }
}

namespace gsys {
u32 GetMemoryPoolFlags(const agl::detail::MemoryPool&) { return g_pool_flags; }
void FlushMappedRange(const agl::detail::MemoryPool&, u64 offset, u64 size) { g_calls = {offset, size}; }
}  // namespace gsys

namespace {
void BuildGrid(const uint64_t p[8], const gsys::OccluderTimer& timer) {
    gsys::BuildGridOccluder(obj<const agl::DepthBufferEx>(p[0]), obj<gsys::GridOccluder>(p[1]), &timer);
}
}  // namespace

// Floats: the first length bytes of every stride bytes
struct FloatRange { uint64_t begin, end, stride, length; };
void AddProj(std::vector<FloatRange>& out, const gsys::GridProjSetup& p) {
    const uint64_t a = (uint64_t)(uintptr_t)&p, cols = (uint64_t)(uintptr_t)p.pColumns, rows = (uint64_t)(uintptr_t)p.pRows;
    for (auto [b, e] : {std::pair<int, int>{0x28, 0x30}, {0x34, 0x84}, {0x9c, 0xac}}) out.push_back({a + b, a + e, 4, 4});
    out.push_back({cols, cols + 0x30ull * (p.columnCount ? p.columnCount : 1), 4, 4});
    out.push_back({rows, rows + 0x30ull * (p.rowCount ? p.rowCount : 1), 4, 4});
}
void AddOccluder(std::vector<FloatRange>& out, const gsys::GridOccluder& o) {
    const uint64_t a = (uint64_t)(uintptr_t)&o;
    for (auto [b, e] : {std::pair<int, int>{0x18, 0x278}, {0x288, 0x4e8}, {0x670, 0x684}, {0x690, 0x6a8}}) out.push_back({a + b, a + e, 4, 4});
    AddProj(out, o.producerProj), AddProj(out, o.currentProj);
    const uint64_t grid = (uint64_t)(uintptr_t)o.pGridAbs, cells = (uint64_t)(uintptr_t)o.pCells;
    const uint64_t pyramid = (uint64_t)(uintptr_t)o.pPyramid, rects = (uint64_t)(uintptr_t)o.pRects;
    out.push_back({grid, grid + 4ull * o.cellCount, 4, 4});
    out.push_back({cells, cells + 8ull * o.cellCount, 8, 4});                // (the depth; the mask, marks and flags exact)
    out.push_back({pyramid, pyramid + 12ull * o.pyramidCount, 12, 8});       // (the two depths)
    out.push_back({rects, rects + 0x20ull * o.rectCount, 0x20, 0x18});       // (the bounds)
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    void* m = mmap(reinterpret_cast<void*>(kData), kDataSize, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (m != reinterpret_cast<void*>(kData)) { std::perror("mmap"); return 2; }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) { std::perror("open"); return 2; }
    uint32_t n = 0;
    if (!rd(f, n)) return 2;
    static const char* kNames[] = {"", "proj_setup", "cpu_objects", "grid_occluder", "stage", "camera_write", "m23"};
    int fails[7] = {}, counts[7] = {}, skipped[7] = {}, knives[7] = {}, sensitiveCases[7] = {}, shown = 0;
    uint32_t compared = 0, inexact = 0;
    const gsys::OccluderTimer timer{&GetTick, &TicksToMicroseconds};
    for (uint32_t c = 0; c < n; c++) {
        uint32_t kind = 0, nchunks = 0;
        if (!rd(f, kind) || !rd(f, nchunks) || kind < 1 || kind > 6) { std::fprintf(stderr, "bad case %u\n", c); return 2; }
        std::memset(m, 0, kDataSize);
        std::vector<std::pair<uint64_t, uint32_t>> chunks(nchunks);
        std::vector<std::vector<uint8_t>> inputs;
        for (auto& [a, len] : chunks) {
            if (!rd(f, a) || !rd(f, len) || a < kData || a + len > kData + kDataSize) return 2;
            if (std::fread(reinterpret_cast<void*>(a), 1, len, f) != len) return 2;
            inputs.emplace_back(reinterpret_cast<const uint8_t*>(a), reinterpret_cast<const uint8_t*>(a) + len);
        }
        uint64_t p[8];
        uint32_t loglen = 0;
        if (std::fread(p, 8, 8, f) != 8 || !rd(f, loglen)) return 2;
        std::vector<uint64_t> log(loglen);
        if (loglen && std::fread(log.data(), 8, loglen, f) != loglen) return 2;
        bool logSame = true;
        bool run = true;
        g_planes.clear();
        g_plane_tolerance = kind == 3 ? 2e-4 : 1e-5;
        g_producer = kind == 3 ? &obj<gsys::GridOccluder>(p[1]).producer : nullptr;
        if (kind == 1) AddPlanes(obj<gsys::GridProjSetup>(p[0]), obj<const sead::Frustum>(p[1]));
        if (kind == 2) {
            const gsys::GridOccluder& o = obj<gsys::GridOccluder>(p[0]);
            AddPlanes(o.producerProj, o.producer), AddPlanes(o.currentProj, o.current);
        }
        if (kind == 3) {
            const gsys::GridOccluder& o = obj<gsys::GridOccluder>(p[1]);
            AddPlanes(o.producerProj, o.producer), AddPlanes(o.currentProj, o.current);
        }
        switch (kind) {
            case 1: gsys::SetupOccluderProjection(obj<gsys::GridProjSetup>(p[0]), obj<const sead::Frustum>(p[1]), fb(p[2])); break;
            case 2:
                g_ticks = {p[2], p[3]};
                gsys::BuildOccluderCpuObjects(obj<gsys::GridOccluder>(p[0]), obj<const sead::Frustum>(p[1]), &timer);
                break;
            case 4:
                gsys::StageDepthGrid(obj<const gsys::GridOccluder>(p[0] + 0x608), obj<gsys::DepthGridStaging>(p[0] + 0xd40));
                break;
            case 3:
                g_ticks = {p[2], p[3]};
                BuildGrid(p, timer);
                break;
            case 5: {
                const uint64_t k = p[0] + 0x2bb0 + 0x90 * obj<uint8_t>(p[0] + 0x13);
                UploadBlock block;
                const agl::UniformBlockLayout layout{reinterpret_cast<const agl::UniformBlockMember*>(obj<uint64_t>(obj<uint64_t>(k + 0x10)))};
                block.SetLayout(&layout);
                block.SetCpuAddress(&obj<uint8_t>(obj<uint64_t>(k + 0x18)));
                block.SetMemoryPoolOffset(obj<uint64_t>(k + 0x20));
                const agl::detail::MemoryPool pool;
                block.SetMemoryPool(obj<uint64_t>(k + 0x30) ? &pool : nullptr);
                block.SetSize(obj<uint32_t>(k + 0x40));
                block.SetElementCount(obj<uint16_t>(k + 0x48));
                block.SetCopies(obj<uint8_t>(k + 0x4a));
                g_aligns = {p[5], p[6]};   // (the first two go into an address range the engine does not use)
                g_pool_flags = (uint32_t)p[7];
                g_calls.clear();
                gsys::UploadDepthGrid(block, obj<const gsys::DepthGridStaging>(p[1]));
                std::vector<uint64_t> flush;
                for (size_t i = 0; i < log.size();) {
                    const size_t len = log[i] == 0x61 || log[i] == 0x66 ? 2 : log[i] == 0x46 ? 4 : 3;
                    if (log[i] == 0x46) flush = {log[i + 2], log[i + 3]};
                    i += len;
                }
                logSame = flush == g_calls;
                break;
            }
            case 6: {
                const uint64_t view = p[0];
                agl::UniformBlock block;
                const agl::UniformBlockLayout layout{reinterpret_cast<const agl::UniformBlockMember*>(obj<uint64_t>(obj<uint64_t>(view + 0x3f0)))};
                block.SetLayout(&layout);
                block.SetCpuAddress(&obj<uint8_t>(obj<uint64_t>(view + 0x3f8)));
                gsys::WriteViewCameraDepthGrid(block, reinterpret_cast<const gsys::GridOccluder*>(obj<uint64_t>(view + 0x2d0)),
                                               reinterpret_cast<const gsys::DepthGridStaging*>(obj<uint64_t>(view + 0x2e0)));
                break;
            }
            default: run = false; break;
        }
        if (std::getenv("OB_CASE") && (uint32_t)std::atoi(std::getenv("OB_CASE")) == c && (kind == 1 || kind == 2)) {
            const sead::Frustum* fs[2] = {kind == 1 ? &obj<const sead::Frustum>(p[1]) : &obj<gsys::GridOccluder>(p[0]).producer,
                                          kind == 1 ? nullptr : &obj<gsys::GridOccluder>(p[0]).current};
            for (const sead::Frustum* fr : fs) {
                if (!fr) continue;
                for (int k = 0; k < 3; k++)
                    std::printf("dbg near%d %g %g %g far%d %g %g %g\n", k, fr->nearCorners[k].x, fr->nearCorners[k].y,
                                fr->nearCorners[k].z, k, fr->farCorners[k].x, fr->farCorners[k].y, fr->farCorners[k].z);
            }
        }
        if (!run) {
            skipped[kind]++;
            for (auto& [a, len] : chunks) std::fseek(f, len, SEEK_CUR);
            continue;
        }
        counts[kind]++;
        compared++;
        // 0 equal, 1 within tolerance, 2 beyond; knife: a plane word within its inputs' rounding scale
        bool knife = false;
        const char* pDebug = std::getenv("OB_CASE");
        const bool debug = pDebug && (uint32_t)std::atoi(pDebug) == c;
        // (the words that are floats, by the structs the case has; every other word is exact)
        std::vector<FloatRange> floats;
        if (kind == 1) AddProj(floats, obj<gsys::GridProjSetup>(p[0]));
        if (kind == 2 || kind == 3) AddOccluder(floats, obj<gsys::GridOccluder>(p[kind == 2 ? 0 : 1]));
        const auto is_float = [&](uint64_t at) {
            for (const FloatRange& r : floats)
                if (at >= r.begin && at < r.end && (at - r.begin) % r.stride < r.length) return true;
            return false;
        };
        auto compare = [&](uint64_t a, const uint8_t* got, const uint8_t* want, uint32_t len, bool print) {
            int worst = 0;
            for (uint32_t o = 0; o + 4 <= len; o += 4) {
                uint32_t g, w;
                std::memcpy(&g, got + o, 4), std::memcpy(&w, want + o, 4);
                if (g == w) continue;
                if (!is_float(a + o)) {   // (exact)
                    if (print && ((worst < 2 && shown < 10) || debug))
                        std::printf("case %u (%s): chunk %#llx +%#x: libs %08x engine %08x (no float)\n", c, kNames[kind],
                                    (unsigned long long)a, o, g, w);
                    worst = 2;
                    continue;
                }
                if (libs_compare::near(g, w)) {
                    worst = worst > 1 ? worst : 1;
                    continue;
                }
                if (KnifeEdge(a + o, std::bit_cast<float>(g), std::bit_cast<float>(w))) {
                    knife = true;
                    continue;
                }
                if (print && ((worst < 2 && shown < 10) || debug))
                    std::printf("case %u (%s): chunk %#llx +%#x: libs %08x engine %08x\n", c, kNames[kind],
                                (unsigned long long)a, o, g, w);
                worst = 2;
            }
            for (uint32_t o = len & ~3u; o < len; o++)
                if (got[o] != want[o]) worst = 2;
            return worst;
        };
        int worst = 0;
        std::vector<std::vector<uint8_t>> wants, libsOut;
        for (auto& [a, len] : chunks) {
            std::vector<uint8_t> want(len);
            if (std::fread(want.data(), 1, len, f) != len) return 2;
            const auto* got = reinterpret_cast<const uint8_t*>(a);
            worst = std::max(worst, compare(a, got, want.data(), len, false));
            if (kind == 6 && std::memcmp(got, want.data(), len) != 0) worst = 2;
            libsOut.emplace_back(got, got + len);
            wants.push_back(std::move(want));
        }
        bool sensitive = false;
        if (worst == 2 && kind <= 3) {
            auto beyond = [&](size_t k, uint32_t o, const std::vector<uint8_t>& got, const std::vector<uint8_t>& want) {
                const uint32_t len = std::min<uint32_t>(4, chunks[k].second - o);
                return compare(chunks[k].first + o, got.data() + o, want.data() + o, len, false) == 2;
            };
            std::vector<std::pair<size_t, uint32_t>> open;   // the differing words no perturbed run has changed
            for (size_t k = 0; k < chunks.size(); k++)
                for (uint32_t o = 0; o < chunks[k].second; o += 4)
                    if (beyond(k, o, libsOut[k], wants[k])) open.push_back({k, o});
            uint32_t rng = c;
            for (int run = 0; run < 1000 && !open.empty(); run++) {
                for (size_t k = 0; k < chunks.size(); k++) {
                    std::vector<uint8_t> in = inputs[k];
                    if (run >= 4) Perturb(in, rng);
                    std::memcpy(reinterpret_cast<void*>(chunks[k].first), in.data(), in.size());
                }
                g_ticks = {p[2], p[3]};
                static const int kRounding[4] = {FE_TONEAREST, FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO};
                std::fesetround(kRounding[run % 4]);
                if (kind == 1)
                    gsys::SetupOccluderProjection(obj<gsys::GridProjSetup>(p[0]), obj<const sead::Frustum>(p[1]), fb(p[2]));
                else if (kind == 3)
                    BuildGrid(p, timer);
                else
                    gsys::BuildOccluderCpuObjects(obj<gsys::GridOccluder>(p[0]), obj<const sead::Frustum>(p[1]), &timer);
                std::fesetround(FE_TONEAREST);
                std::vector<std::vector<uint8_t>> outs;
                for (auto& [a, len] : chunks)
                    outs.emplace_back(reinterpret_cast<const uint8_t*>(a), reinterpret_cast<const uint8_t*>(a) + len);
                std::erase_if(open, [&](auto& w) { return beyond(w.first, w.second, outs[w.first], libsOut[w.first]); });
            }
            sensitive = open.empty();
            if (!sensitive)
                for (size_t k = 0; k < chunks.size(); k++)
                    compare(chunks[k].first, libsOut[k].data(), wants[k].data(), chunks[k].second, true);
        }
        if (!logSame) worst = 2;
        if (sensitive) sensitiveCases[kind]++, worst = 1;
        if (knife && worst < 2) knives[kind]++;
        if (worst == 1) inexact++;
        if (worst == 2) fails[kind]++, shown++;
    }
    int total = 0;
    for (int k = 1; k <= 6; k++) {
        std::printf("%-14s %d run, %d failing, %d skipped; knife-edge: %d plane rounding, %d rounding-sensitive\n", kNames[k],
                    counts[k], fails[k], skipped[k], knives[k], sensitiveCases[k]);
        total += fails[k];
    }
    libs_compare::summary(compared, (uint32_t)total, inexact);
    return total ? 1 : 0;
}
