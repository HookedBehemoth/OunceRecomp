// libs' effect simulation (vfx_Random, vfx_Particle, vfx_Emission, vfx_EmissionModule, vfx_EmitterMatrix, util_TinyMt)
// against the engine's functions run by emu.py (its header lists the kinds). libs runs on the case's region in place.
// The objects whose functions the engine calls (modules, renderers, callbacks, the random source) get a host class's
// vtable for the call and are restored before the memory is compared. The stubs' results are taken from the log.
// Words are compared with libs_compare: floats within its tolerance (kind 4's matrices also by their column's
// size, since sums of products cancel), integers exactly. Kind 4, class 1 (random floats): a particle count read by
// floor just at an integer may differ; such a case (the engine's accumulator within 1e-4 of an integer) is counted as
// "knife edge" and not judged. The accumulator's rest after the floor may differ by 1e-6 of the particles owed.
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_emission [seed]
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
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x6000;
constexpr uintptr_t RAND = 0x40, EM = 0x100, MODS_OBJ = 0x3040, RENS_OBJ = 0x3160, CBS_OBJ = 0x3c40, MOD = 0x4400,
                    ESET = 0xd00, VAL = 0x3e00;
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
// the engine's last n words of the event being made
bool replay(std::vector<uint32_t>& out, size_t n) {
    const size_t i = g_log.size();
    out.assign(n, 0);
    if (i >= g_want.size() || g_want[i].size() < n) return false;
    std::copy(g_want[i].end() - n, g_want[i].end(), out.begin());
    return true;
}
void accessor(Event& e, const nn::vfx::ParticleAccessor& a) {
    const size_t at = e.size();
    words(e, &a, 12);
    e[at + 1] = 0;
}
bool init_event(uint32_t k, const void* self, nn::vfx::ParticleAccessor& a, nn::vfx::ParticleInitInfo& info) {
    Event e{k, low(self)};
    accessor(e, a);
    words(e, &info, 9);
    words(e, reinterpret_cast<const uint8_t*>(&info) + 0x28, 38);
    Event r;
    replay(r, 17);
    info.userData = r[0];
    std::memcpy(a.pLifeSlot, &r[1], 8);
    std::memcpy(a.pCpuSlot, &r[3], 0x34);
    e.insert(e.end(), r.begin(), r.end());
    g_log.push_back(e);
    return r[16] & 1;
}
void kill_event(uint32_t k, const void* self, nn::vfx::ParticleAccessor& a, nn::vfx::ParticleKillInfo& info) {
    Event e{k, low(self)};
    accessor(e, a);
    words(e, &info, 8);
    g_log.push_back(e);
}

class LogModule final : public nn::vfx::Module {
public:
    s32 ModifyEmitCount(nn::vfx::EmitBatchInfo& b, s32 count) override {
        Event e{0, low(this)}, r;
        words(e, &b, 11);
        e.push_back(static_cast<uint32_t>(count));
        replay(r, 1);
        e.push_back(r[0]);
        g_log.push_back(e);
        return static_cast<s32>(r[0]);
    }
    void OnEmitBatch(nn::vfx::EmitBatchInfo& b, s32 count) override {
        Event e{1, low(this)};
        words(e, &b, 11);
        e.push_back(static_cast<uint32_t>(count));
        g_log.push_back(e);
    }
    bool OnEmitShape(nn::util::Float3* p, nn::util::Float3* dir, nn::vfx::EmitShapeInfo& s) override {
        Event e{2, low(this)}, r;
        const auto* b = reinterpret_cast<const uint8_t*>(&s);
        words(e, b, 9);
        words(e, b + 0x28, 5);
        words(e, b + 0x40, 32);
        replay(r, 7);
        std::memcpy(p, &r[0], 12);
        std::memcpy(dir, &r[3], 12);
        e.insert(e.end(), r.begin(), r.end());
        g_log.push_back(e);
        return r[6] & 1;
    }
    bool OnParticleInit(nn::vfx::ParticleAccessor& a, nn::vfx::ParticleInitInfo& i) override { return init_event(3, this, a, i); }
    void OnParticleKill(nn::vfx::ParticleAccessor& a, nn::vfx::ParticleKillInfo& i) override { kill_event(4, this, a, i); }
};
class LogRenderer final : public nn::vfx::Renderer {
public:
    bool OnParticleInit(nn::vfx::ParticleAccessor& a, nn::vfx::ParticleInitInfo& i) override { return init_event(5, this, a, i); }
    void OnParticleKill(nn::vfx::ParticleAccessor& a, nn::vfx::ParticleKillInfo& i) override { kill_event(6, this, a, i); }
};
class LogCallback final : public nn::vfx::CallbackObject {
public:
    bool OnParticleInit(nn::vfx::ParticleAccessor& a, nn::vfx::ParticleInitInfo& i) override { return init_event(7, this, a, i); }
    void OnParticleKill(nn::vfx::ParticleAccessor& a, nn::vfx::ParticleKillInfo& i) override { kill_event(8, this, a, i); }
};
template <class T>
uint64_t vptr_of() {
    alignas(16) static T obj;
    uint64_t v;
    std::memcpy(&v, &obj, 8);
    return v;
}
struct Patch { uintptr_t off; uint64_t value, saved; };
float f32_at(const uint8_t* p) { float v; std::memcpy(&v, p, 4); return v; }

// a word of an address (the region's, a stub's, the engine's): as a float it would be within the tolerance of zero
bool is_address(uint32_t w) { return (w >= 0x10000000 && w < 0x10100000) || (w >= 0x20000000 && w < 0x22000000) || (w >= 0x80000000 && w < 0x86000000 && w != 0x80000000); }
// 0 equal, 1 within the tolerance, 2 beyond; scale: the largest float of the group of four words
int near_group(const uint32_t* a, const uint32_t* b, size_t n) {
    float scale = 0;
    for (size_t i = 0; i < n; i++) { float f = std::bit_cast<float>(b[i]); if (std::isfinite(f)) scale = std::max(scale, std::fabs(f)); }
    int r = 0;
    for (size_t i = 0; i < n; i++) {
        if (a[i] == b[i]) continue;
        if (is_address(a[i]) || is_address(b[i])) return 2;
        r = std::max(r, 1);
        if (!libs_compare::near(a[i], b[i]) &&
            !(std::fabs(std::bit_cast<float>(a[i]) - std::bit_cast<float>(b[i])) <= 1e-4f * scale)) return 2;
    }
    return r;
}
}  // namespace

// The floats the code computes: kind 9's shape values, kind 10's two matrices of the set (kind 7: the attributes, +0x2400, in fours of words)
static bool is_float(uint32_t kind, uintptr_t o) {
    if (kind == 9) return o >= 0x4300 && o < 0x431c;
    return kind == 10 && ((o >= 0xf70 && o < 0xfa0) || (o >= 0xfb0 && o < 0xfbc));
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(D, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != D) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t bad = 0, inexact = 0, knife = 0, shown = 0, cases[11] = {}, bads[11] = {};
    const uint64_t vtM = vptr_of<LogModule>(), vtR = vptr_of<LogRenderer>(), vtC = vptr_of<LogCallback>(),
                   vtRand = vptr_of<nn::vfx::Random>();
    std::vector<uint8_t> after(SIZE);
    for (uint32_t c = 0; c < n; c++) {
        const uint32_t kind = rd32(), cls = rd32();
        uint64_t x[6];
        rd(x, sizeof x);
        const uint32_t s0 = rd32(), wantR = rd32();
        uint32_t wantF[4], gotF[4] = {};
        rd(wantF, 16);
        g_want.assign(rd32(), {});
        for (Event& e : g_want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        rd(D, SIZE);
        rd(after.data(), SIZE);
        g_log.clear();
        std::vector<Patch> patches{{RAND, vtRand, 0}};
        if (kind == 3 || kind == 4) {
            for (int i = 0; i < 5; i++) patches.push_back({MODS_OBJ + 0x20u * i, vtM, 0});
            for (int i = 0; i < 4; i++) patches.push_back({RENS_OBJ + 0x20u * i, vtR, 0});
            for (int i = 0; i < 2; i++) patches.push_back({CBS_OBJ + 0x10u * i, vtC, 0});
        }
        if (kind == 6) patches.push_back({MOD + 0x40, vtRand, 0});
        for (Patch& p : patches) std::memcpy(&p.saved, D + p.off, 8), std::memcpy(D + p.off, &p.value, 8);
        // kind 4: the particles owed this frame, about (the accumulator, and the rate times the emissions)
        const float owed = f32_at(D + MOD + 0x60) + f32_at(D + VAL) * f32_at(D + ESET + 0x394) *
                                                        (f32_at(D + MOD + 0x64) + std::bit_cast<float>(s0)) / f32_at(D + MOD + 0x5c);

        uint32_t gotR = wantR;
        const auto f3 = [&](int i) { return reinterpret_cast<nn::util::Float3*>(x[i]); };
        auto* random = reinterpret_cast<nn::vfx::Random*>(x[0]);
        auto* acc = reinterpret_cast<nn::vfx::ParticleAccessor*>(x[1]);
        auto* init = reinterpret_cast<nn::vfx::ParticleInitInfo*>(x[2]);
        switch (kind) {
        case 0: {
            random->Seed(static_cast<uint32_t>(x[1]));
            for (int i = 0; i < 3; i++) {
                if (x[2] == 1) gotR = random->GetU32();
                if (x[2] == 2) gotF[0] = std::bit_cast<uint32_t>(random->GetF32());
                if (x[2] == 3) gotF[0] = std::bit_cast<uint32_t>(random->GetF32Signed());
                if (x[2] == 4) { const auto v = nn::vfx::GetRandomUnitVector(random); std::memcpy(gotF, &v, 12); }
            }
            break;
        }
        case 1: {
            auto& a = *reinterpret_cast<nn::vfx::ParticleAccessor*>(x[0]);
            const auto& ref = *reinterpret_cast<nn::vfx::ParticleAttributeRef*>(x[1]);
            if (x[3] == 0) a.SetFloat(ref, *reinterpret_cast<f32*>(x[2]));
            if (x[3] == 1) a.SetInt(ref, *reinterpret_cast<s32*>(x[2]));
            if (x[3] == 2) a.SetFloat3(ref, *f3(2));
            if (x[3] == 3) a.SetFloat4(ref, *reinterpret_cast<nn::util::Float4*>(x[2]));
            break;
        }
        case 2:
            gotR = static_cast<uint32_t>(reinterpret_cast<nn::vfx::Emitter*>(x[0])->FindDeadRecord(static_cast<s32>(x[1])));
            break;
        case 3:
            gotR = reinterpret_cast<nn::vfx::Emitter*>(x[0])->EmitParticles(static_cast<s32>(x[1]), *reinterpret_cast<nn::vfx::EmitInfo*>(x[2]));
            break;
        case 4:
            reinterpret_cast<nn::vfx::EmissionTimeBasedModule*>(x[0])->nn::vfx::EmissionTimeBasedModule::OnCalc(
                std::bit_cast<float>(s0), *reinterpret_cast<nn::vfx::ModuleCalcInfo*>(x[1]));
            break;
        case 5: {
            auto* m = reinterpret_cast<nn::vfx::EmissionTimeBasedModule*>(x[0]);
            gotR = static_cast<uint32_t>(m->CalcMaxParticleCount(*reinterpret_cast<nn::vfx::MaxParticleArgs*>(x[1])));
            m->Reset();
            break;
        }
        case 6: gotR = reinterpret_cast<nn::vfx::RandomnessModule*>(x[0])->nn::vfx::RandomnessModule::OnParticleInit(*acc, *init); break;
        case 7: gotR = reinterpret_cast<nn::vfx::EmitterMatrixPerParticleModule*>(x[0])->nn::vfx::EmitterMatrixPerParticleModule::OnParticleInit(*acc, *init); break;
        case 8: gotR = reinterpret_cast<nn::vfx::PhysicsModule*>(x[0])->nn::vfx::PhysicsModule::OnParticleInit(*acc, *init); break;
        case 9:
            gotR = reinterpret_cast<nn::vfx::EmitterShapePointModule*>(x[0])->nn::vfx::EmitterShapePointModule::OnEmitShape(
                f3(1), f3(2), *reinterpret_cast<nn::vfx::EmitShapeInfo*>(x[3]));
            break;
        default:
            reinterpret_cast<nn::vfx::EmitterSet*>(x[0])->SetMatrix(*reinterpret_cast<nn::util::MatrixColumnMajor4x3f*>(x[1]));
            break;
        }
        for (Patch& p : patches) std::memcpy(D + p.off, &p.saved, 8);

        int r = gotR == wantR ? 0 : 2;
        const char* what = r ? "result" : "";
        for (int i = 0; i < 4; i++)
            if (gotF[i] != wantF[i]) { r = std::max(r, libs_compare::near(gotF[i], wantF[i]) ? 1 : 2); if (r == 2) what = "floats"; }
        if (g_log.size() != g_want.size()) r = 2, what = "log length";
        for (size_t i = 0; i < g_log.size() && i < g_want.size() && r < 2; i++) {
            if (g_log[i].size() != g_want[i].size()) { r = 2; what = "log entry"; break; }
            if (kind == 4) {   // the matrices, in fours of words, are computed here; the rest exactly
                const Event &g = g_log[i], &w = g_want[i];
                const size_t at = w[0] == 2 ? 16 : w[0] == 3 || w[0] == 5 || w[0] == 7 ? 25 : w.size();
                const size_t end = at < w.size() ? at + 32 : at;
                for (size_t k = 0; k < w.size() && r < 2; k++) {
                    if (k >= at && k < end) {
                        if ((k - at) % 4 == 0) r = std::max(r, near_group(&g[k], &w[k], 4));
                    } else if (g[k] != w[k]) r = 2;
                }
                if (r == 2) what = "batch";
            } else if (g_log[i] != g_want[i]) { r = 2; what = "log"; }
        }
        for (uintptr_t o = 0; o < SIZE && r < 2; o += 4) {
            if (!std::memcmp(D + o, after.data() + o, 4)) continue;
            uint32_t a[4], b[4];
            const uintptr_t g = o & ~uintptr_t(15);
            std::memcpy(a, D + g, 16);
            std::memcpy(b, after.data() + g, 16);
            // the accumulator's rest: rounding relative to the total that was summed up
            const bool rest = kind == 4 && o == MOD + 0x60 &&
                              std::fabs(f32_at(D + o) - f32_at(after.data() + o)) <= 1e-6f * owed;
            const bool address = is_address(a[(o - g) / 4]) || is_address(b[(o - g) / 4]);
            const bool ok = rest || (!address && (kind == 7 ? o >= 0x2400 && o < 0x3000 && near_group(a, b, 4) < 2 : is_float(kind, o) && libs_compare::near(a[(o - g) / 4], b[(o - g) / 4])));
            r = std::max(r, ok ? 1 : 2);
            if (r == 2) { what = "memory"; if (shown < 8) std::printf("  +0x%lx: libs %08x engine %08x\n", o, a[(o - g) / 4], b[(o - g) / 4]); }
        }
        cases[kind]++;
        if (r == 2 && kind == 4 && cls == 1) {
            // the accumulator before its floor: the engine's rest plus a whole number
            const float rest = f32_at(after.data() + MOD + 0x60);
            const float edge = std::fabs(rest - std::round(rest));
            if (edge < 1e-4f) { knife++; continue; }
        }
        if (r == 1) inexact++;
        if (r == 2) {
            bad++, bads[kind]++;
            if (shown++ < 8) std::printf("case %u: kind %u class %u differs (%s; libs %x engine %x)\n", c, kind, cls, what, gotR, wantR);
        }
    }
    std::printf("kinds:");
    for (int k = 0; k < 11; k++) std::printf(" %d:%u/%u", k, bads[k], cases[k]);
    std::printf("\nknife edge: %u\n", knife);
    libs_compare::summary(n, bad, inexact);
    return bad != 0;
}
