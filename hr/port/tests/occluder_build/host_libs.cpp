// The libs/ variant of host.cpp: runs gsys::SetupOccluderProjection, gsys::BuildOccluderCpuObjects and
// gsys::StageDepthGrid (libs/src/gsys/gsys_Occluder.cpp) on the cases emu.py wrote (kinds 1, 2 and 4) and compares
// every chunk of the data region word for word with the engine's (floats within tolerance, the rest exact). The guest
// structs (GridProjSetup, sead::Frustum, GridOccluder, DepthGridStaging) have the engine's layouts and are used in
// place.
// Knife-edge words and cases, counted on their own and not as differ:
// - plane rounding: a word of a column or row entry (interpolated edge, plane normal, plane distance) beyond the
//   tolerance but within 1e-5 of its inputs' rounding scale (KnifeEdge below): the planes are cross products of
//   nearly parallel edges, where the engine's fused multiply-adds and libs' plain products round differently;
// - fma-sensitive: a case where the engine's own code evaluated without fused multiply-adds (the port, compiled in
//   here unfused) differs from the engine too, and libs matches that reference (cells on a boundary, a projection
//   close to singular).
// Subnormal floats a few units apart count as within tolerance.
// Not compared: kind 3 (cull_grid_occluder), whose engine side runs with emu.py's stubs of the matrix inverse and of
// frustum_from_projection (copies), where the libs code runs nn::util::MatrixInverse and sead::Frustum::
// SetFromProjection; kinds 5 and 6 (the depth grid's and the camera's view block writes), which are not in
// gsys_Occluder. They are read and counted as skipped.
// Build and run: LIBS=1 hr/port/tests/run.sh occluder_build [seed]
#include <sys/mman.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_Occluder.h"
#include "port/a64.h"
#include "port/cull/occluder_build.h"
#include "port/math/logf.h"
#include "port/tests/libs_compare.h"

// The engine's code without fused multiply-adds: hr/port/cull/occluder_build.cpp (bit-exact with the engine) compiled
// here with every std::fma evaluated as a product and a sum. A case libs fails is fma-sensitive when this reference
// differs from the engine as well and libs matches the reference: the engine's result there depends on the rounding
// of its fused operations (a cell boundary, a cancellation), not on the code's structure.
namespace unfused_std {
using namespace ::std;
inline float fma(float a, float b, float c) { return a * b + c; }
}  // namespace unfused_std
#define std unfused_std
#include "port/cull/occluder_build.cpp"
#undef std

namespace hr::port::cull::grid {
uint64_t os_get_system_tick();
int64_t os_ticks_to_microseconds(int64_t ticks);
}  // namespace hr::port::cull::grid

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x200000;

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
float fb(uint64_t bits) { float f; uint32_t u = (uint32_t)bits; std::memcpy(&f, &u, 4); return f; }
template <class T> T& obj(uint64_t a) { return *reinterpret_cast<T*>((uintptr_t)a); }

// The plane words of the setups' column and row entries: 1 a normal component, 2 the distance.
struct PlaneRange { uint64_t begin, end; const sead::Frustum* pFrustum; bool row; };
std::vector<PlaneRange> g_planes;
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
        return std::fabs((double)got - (double)want) <= 1e-5 * scale + 1e-5;
    }
    return false;
}

// Two subnormal floats (or zero) of the same sign a few units apart: libs_compare reads a non-zero subnormal as an
// integer; the depths and plane values here reach the subnormal range on the tiny-coordinate frustums.
bool NearSubnormal(uint32_t a, uint32_t b) {
    if (((a | b) & 0x7f800000u) != 0 || ((a ^ b) & 0x80000000u) != 0) return false;
    const uint32_t x = a & 0x7fffffu, y = b & 0x7fffffu;
    return (x > y ? x - y : y - x) <= 4;
}

std::vector<uint64_t> g_ticks;
u64 GetTick() {
    if (g_ticks.empty()) { std::fprintf(stderr, "tick underrun\n"); std::exit(2); }
    const uint64_t x = g_ticks.front();
    g_ticks.erase(g_ticks.begin());
    return x;
}
s64 TicksToMicroseconds(s64 ticks) { return (s64)((uint64_t)ticks * 3u + 5u); }

}  // namespace

// cull_grid_occluder's hooks: kind 3 is not run against the reference
bool hr::port::cull::grid::mtx34_inverse(float[3][4], const float[3][4]) { std::abort(); }
void hr::port::cull::grid::frustum_from_projection(float, float, float, float, Frustum&, const void*, const void*) {
    std::abort();
}
uint64_t hr::port::cull::grid::os_get_system_tick() { return GetTick(); }
int64_t hr::port::cull::grid::os_ticks_to_microseconds(int64_t ticks) { return TicksToMicroseconds(ticks); }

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
    int fails[7] = {}, counts[7] = {}, skipped[7] = {}, knives[7] = {}, fmaCases[7] = {}, shown = 0;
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
        if (loglen) std::fseek(f, 8 * (long)loglen, SEEK_CUR);
        bool run = true;
        g_planes.clear();
        if (kind == 1) AddPlanes(obj<gsys::GridProjSetup>(p[0]), obj<const sead::Frustum>(p[1]));
        if (kind == 2) {
            const gsys::GridOccluder& o = obj<gsys::GridOccluder>(p[0]);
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
        auto compare = [&](uint64_t a, const uint8_t* got, const uint8_t* want, uint32_t len, bool print) {
            int worst = 0;
            for (uint32_t o = 0; o + 4 <= len; o += 4) {
                uint32_t g, w;
                std::memcpy(&g, got + o, 4), std::memcpy(&w, want + o, 4);
                if (g == w) continue;
                if (libs_compare::near(g, w) || NearSubnormal(g, w)) {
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
            libsOut.emplace_back(got, got + len);
            wants.push_back(std::move(want));
        }
        bool fmaSensitive = false;
        if (worst == 2 && (kind == 1 || kind == 2)) {
            namespace grid = hr::port::cull::grid;
            for (size_t k = 0; k < chunks.size(); k++)
                std::memcpy(reinterpret_cast<void*>(chunks[k].first), inputs[k].data(), chunks[k].second);
            g_ticks = {p[2], p[3]};
            if (kind == 1)
                grid::cull_occluder_proj_setup(obj<grid::ProjSetup>(p[0]), obj<const grid::Frustum>(p[1]), fb(p[2]));
            else
                grid::cull_cpu_objects(obj<grid::GridOccluder>(p[0]), obj<const grid::Frustum>(p[1]));
            int refVsEngine = 0, libsVsRef = 0;
            for (size_t k = 0; k < chunks.size(); k++) {
                const auto* ref = reinterpret_cast<const uint8_t*>(chunks[k].first);
                refVsEngine = std::max(refVsEngine, compare(chunks[k].first, ref, wants[k].data(), chunks[k].second, false));
                libsVsRef = std::max(libsVsRef, compare(chunks[k].first, libsOut[k].data(), ref, chunks[k].second, false));
            }
            fmaSensitive = refVsEngine == 2 && libsVsRef < 2;
            if (debug) std::printf("reference: vs engine %d, libs vs reference %d\n", refVsEngine, libsVsRef);
            if (!fmaSensitive)
                for (size_t k = 0; k < chunks.size(); k++)
                    compare(chunks[k].first, libsOut[k].data(), wants[k].data(), chunks[k].second, true);
        }
        if (fmaSensitive) fmaCases[kind]++, worst = 1;
        if (knife && worst < 2) knives[kind]++;
        if (worst == 1) inexact++;
        if (worst == 2) fails[kind]++, shown++;
    }
    int total = 0;
    for (int k = 1; k <= 6; k++) {
        std::printf("%-14s %d run, %d failing, %d skipped; knife-edge: %d plane rounding, %d fma-sensitive\n", kNames[k],
                    counts[k], fails[k], skipped[k], knives[k], fmaCases[k]);
        total += fails[k];
    }
    libs_compare::summary(compared, (uint32_t)total, inexact);
    return total ? 1 : 0;
}
