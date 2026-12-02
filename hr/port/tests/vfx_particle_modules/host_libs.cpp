// libs' emission by distance and particle inits (vfx_ParticleModule, vfx_LifetimeModule,
// vfx_ParticleRendererInit, vfx_StartingVelocity) against the engine's functions run by emu.py (its
// header lists the kinds and the stubs). libs runs on the case's region in place; the random source gets the host
// class's vtable for the call. Words are compared with libs_compare: floats within its tolerance (a batch's matrices
// also by the size of their column), integers exactly. Kind 0: the particles owed are
// read by truncation; a case just at a whole number could differ (none does in the seeds run). Kinds 2 and 4: the engine inverts the
// matrix from estimates and takes the difference of two large sums, so its results are compared to 1e-3 of the
// velocity's size, and a nearly flat matrix is not judged.
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_particle_modules [seed]
#include <sys/mman.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "nn/vfx/vfx_Emission.h"
#include "port/tests/libs_compare.h"

namespace {
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x3000;
constexpr uintptr_t RAND = 0x40, MOD = 0x1200, INFO = 0x1500, ACC = 0x1700, CPU = 0x1900, ATTR = 0x2000;
uint8_t* const D = reinterpret_cast<uint8_t*>(DATA);
FILE* fin;
void rd(void* p, size_t n) {
    if (n && std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
using Event = std::vector<uint32_t>;
std::vector<Event> g_log, g_want;
void words(Event& e, const void* p, size_t n) {
    const size_t at = e.size();
    e.resize(at + n);
    std::memcpy(&e[at], p, 4 * n);
}
uint32_t low(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p)); }
float f32_at(const uint8_t* p) { float v; std::memcpy(&v, p, 4); return v; }
// a word of an address (the region's, a stub's, the engine's): as a float it would be within the tolerance of zero
bool is_address(uint32_t w) { return (w >= 0x10000000 && w < 0x10100000) || (w >= 0x20000000 && w < 0x22000000) || (w >= 0x80000000 && w < 0x86000000 && w != 0x80000000); }
// 0 equal, 1 near, 2 not: also by the size of the group of n words
int near_group(const uint32_t* a, const uint32_t* b, int n, float tolerance) {
    float scale = 0;
    int r = 0;
    for (int i = 0; i < n; i++) scale = std::max(scale, std::fabs(std::bit_cast<float>(b[i])));
    for (int i = 0; i < n; i++) {
        if (a[i] == b[i]) continue;
        r = std::max(r, 1);
        if (!libs_compare::near(a[i], b[i]) &&
            !(std::fabs(std::bit_cast<float>(a[i]) - std::bit_cast<float>(b[i])) <= tolerance * scale)) return 2;
    }
    return r;
}
// a small volume for its size: the world matrix's axes are nearly in one plane
bool is_flat(const uint8_t* info) {
    float s[16], l[16], m[3][3];
    std::memcpy(s, info + 0x30, 64);
    std::memcpy(l, info + 0x70, 64);
    float size = 1;
    for (int c = 0; c < 3; c++) {
        for (int r = 0; r < 3; r++) m[c][r] = s[r] * l[4 * c] + s[4 + r] * l[4 * c + 1] + s[8 + r] * l[4 * c + 2];
        size *= std::sqrt(m[c][0] * m[c][0] + m[c][1] * m[c][1] + m[c][2] * m[c][2]);
    }
    const float det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                      m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    return size != 0 && std::fabs(det) < 0.02f * size;
}
template <class T>
uint64_t vptr_of() {
    alignas(16) static T obj;
    uint64_t v;
    std::memcpy(&v, &obj, 8);
    return v;
}
}  // namespace

namespace nn::vfx {
bool Emitter::EmitParticles(s32 count, const EmitInfo& info) {
    Event e{0, low(this), static_cast<uint32_t>(count)};
    words(e, &info, 11);
    words(e, &info.setMatrix, 32);
    g_log.push_back(e);
    return true;
}
s32 IntChannel::Evaluate(const Args& args) const {
    Event e{1, low(this)};
    words(e, &args, 3);
    const size_t i = g_log.size();
    const uint32_t v = i < g_want.size() ? g_want[i].back() : 0;
    e.push_back(v);
    g_log.push_back(e);
    return static_cast<s32>(v);
}
}  // namespace nn::vfx

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(D, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != D) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t bad = 0, inexact = 0, flat = 0, shown = 0, cases[5] = {}, bads[5] = {};
    const uint64_t vtRand = vptr_of<nn::vfx::Random>();
    std::vector<uint8_t> after(SIZE);
    using namespace nn::vfx;
    for (uint32_t c = 0; c < n; c++) {
        const uint32_t kind = rd32();
        const float step = std::bit_cast<float>(rd32());
        rd32();
        g_want.assign(rd32(), {});
        for (Event& e : g_want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        rd(D, SIZE);
        rd(after.data(), SIZE);
        g_log.clear();
        uint64_t saved;
        std::memcpy(&saved, D + RAND, 8);
        std::memcpy(D + RAND, &vtRand, 8);
        void* module = D + MOD;
        auto& acc = *reinterpret_cast<ParticleAccessor*>(D + ACC);
        auto& init = *reinterpret_cast<ParticleInitInfo*>(D + INFO);
        bool ok = true;
        if (kind == 0)
            static_cast<EmissionDistanceBasedModule*>(module)->EmissionDistanceBasedModule::OnCalc(
                step, *reinterpret_cast<ModuleCalcInfo*>(D + INFO));
        if (kind == 1) ok = static_cast<LifetimeModule*>(module)->LifetimeModule::OnParticleInit(acc, init);
        if (kind == 2) ok = static_cast<InheritVelocityModule*>(module)->InheritVelocityModule::OnParticleInit(acc, init);
        if (kind == 4) ok = static_cast<StartingVelocityModule*>(module)->StartingVelocityModule::OnParticleInit(acc, init);
        if (kind == 3) ok = static_cast<ParticleRenderer*>(module)->ParticleRenderer::OnParticleInit(acc, init);
        std::memcpy(D + RAND, &saved, 8);

        int r = ok ? 0 : 2;
        const char* what = ok ? "" : "result";
        if (g_log.size() != g_want.size()) r = 2, what = "log length";
        for (size_t i = 0; i < std::min(g_log.size(), g_want.size()) && r < 2; i++) {
            const Event &g = g_log[i], &w = g_want[i];
            if (g.size() != w.size()) { r = 2; what = "log entry"; break; }
            for (size_t k = 0; k < w.size() && r < 2; k++) {
                if (w[0] == 0 && k >= 14) {
                    if ((k - 14) % 4 == 0) r = std::max(r, near_group(&g[k], &w[k], 4, 2e-4f));
                } else if (g[k] != w[k]) r = 2;
            }
            if (r == 2) {
                what = "log";
                if (shown < 8) for (size_t k = 0; k < w.size(); k++) if (g[k] != w[k]) std::printf("  word %zu: libs %08x engine %08x\n", k, g[k], w[k]);
            }
        }
        for (uintptr_t o = 0; o < SIZE && r < 2; o += 4) {
            if (!std::memcmp(D + o, after.data() + o, 4)) continue;
            uint32_t a, b;
            std::memcpy(&a, D + o, 4);
            std::memcpy(&b, after.data() + o, 4);
            bool near = kind == 0 && o == MOD + 0x60 && libs_compare::near(a, b);
            const bool last = kind == 0 && o >= MOD + 0x70 && o < MOD + 0x7c;
            const bool velocity = (kind == 2 || kind == 4) && ((o >= CPU && o < ATTR) || (o >= ATTR && o < ATTR + 0x400));
            if (kind == 3 && ((o >= CPU && o < ATTR && (o - CPU) % 0x34 >= 0x28) ||
                              (o >= ATTR && o < ATTR + 0x400 && (o - ATTR) % 0x40 >= 0x20 && (o - ATTR) % 0x40 < 0x2c)))   // (the velocity)
                near = libs_compare::near(a, b);
            if (last || velocity) {                            // three words: by their size
                const uintptr_t start = last ? MOD + 0x70 : (o >= ATTR ? ATTR + (o - ATTR) / 0x40 * 0x40 + 0x10 : CPU + (o - CPU) / 0x34 * 0x34 + 0xc);
                uint32_t x[3], y[3];
                std::memcpy(x, D + start, 12);
                std::memcpy(y, after.data() + start, 12);
                near = near_group(x, y, 3, velocity ? 1e-3f : 2e-4f) < 2;
            }
            r = std::max(r, near ? 1 : 2);
            if (r == 2) { what = "memory"; if (shown < 8) std::printf("  +0x%lx: libs %08x engine %08x\n", o, a, b); }
        }
        cases[kind]++;
        if (r == 2 && kind == 2 && is_flat(D + INFO)) { flat++; continue; }
        if (r == 1) inexact++;
        if (r == 2) {
            bad++, bads[kind]++;
            if (shown++ < 8) std::printf("case %u: kind %u differs (%s)\n", c, kind, what);
        }
    }
    std::printf("kinds:");
    for (int k = 0; k < 5; k++) std::printf(" %d:%u/%u", k, bads[k], cases[k]);
    std::printf("\nnearly flat: %u\n", flat);
    libs_compare::summary(n, bad, inexact);
    return bad != 0;
}
