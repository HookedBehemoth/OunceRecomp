// libs' per-frame code of one effect emitter (vfx_EmitterCalc, vfx_ParticleCalc) against the engine's functions run by
// emu.py (its header lists the kinds and the stubs). libs runs on the case's region in place. The modules, renderers and
// callbacks get a host class's vtable for the call and are restored before the memory is compared. The stubs' results
// and side effects are taken from the log. The log is compared exactly, memory with
// libs_compare: floats within its tolerance (the local
// matrix also by the size of its column, since sums of products cancel), integers exactly.
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_emitter_calc [seed]
#include <sys/mman.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "nn/os/os_Tick.h"
#include "nn/vfx/vfx_EmitterCalc.h"
#include "port/tests/libs_compare.h"

namespace {
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x6000;
constexpr uintptr_t EM = 0x100, MOBJ = 0x3040, ROBJ = 0x3160, COBJ = 0x3e40, INFO = 0x4200;
uint8_t* const D = reinterpret_cast<uint8_t*>(DATA);
FILE* fin;
void rd(void* p, size_t n) {
    if (n && std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
using Event = std::vector<uint32_t>;
std::vector<Event> g_log, g_want;
int64_t g_tick = 0;
void words(Event& e, const void* p, size_t n) {
    const size_t at = e.size();
    e.resize(at + n);
    std::memcpy(&e[at], p, 4 * n);
}
uint32_t low(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p)); }
std::vector<uint32_t> replay(Event& e, size_t n) {
    const size_t i = g_log.size();
    std::vector<uint32_t> out(n, 0);
    if (i < g_want.size() && g_want[i].size() >= n) std::copy(g_want[i].end() - n, g_want[i].end(), out.begin());
    e.insert(e.end(), out.begin(), out.end());
    return out;
}
void done(const Event& e) { g_log.push_back(e); }
void accessor(Event& e, const nn::vfx::ParticleAccessor& a) {
    const size_t at = e.size();
    words(e, &a, 12);
    e[at + 1] = 0;
}
Event start(uint32_t k, const void* self, float step) { return {k, low(self), std::bit_cast<uint32_t>(step)}; }
void info_event(uint32_t k, const void* self, float step, const void* info, size_t n) {
    Event e = start(k, self, step);
    words(e, info, n);
    done(e);
}
bool finish_event(uint32_t k, const void* self, const void* info, size_t n) {
    Event e{k, low(self)};
    words(e, info, n);
    const bool r = replay(e, 1)[0] & 1;
    done(e);
    return r;
}
template <class Info>
void particle_event(uint32_t k, const void* self, float step, nn::vfx::ParticleAccessor& a, Info& info) {
    Event e = start(k, self, step);
    accessor(e, a);
    words(e, &info, sizeof(Info) / 4);
    const auto r = replay(e, 14);
    std::memcpy(a.pCpuSlot, r.data(), 0x34);
    info.userData = r[13];
    done(e);
}
void kill_event(uint32_t k, const void* self, nn::vfx::ParticleAccessor& a, nn::vfx::ParticleKillInfo& info) {
    Event e{k, low(self)};
    accessor(e, a);
    words(e, &info, 8);
    done(e);
}

using namespace nn::vfx;
class LogModule final : public Module {
public:
    void OnCalcBegin(f32 s, ModuleCalcBeginInfo& i) override { info_event(0, this, s, &i, 11); }
    void OnCalc(f32 s, ModuleCalcInfo& i) override {
        Event e = start(1, this, s);
        words(e, &i, 11);
        words(e, reinterpret_cast<const uint8_t*>(&i) + 0x30, 6);
        const uint32_t r = replay(e, 1)[0];
        if (r == 1) D[EM + 0x25] = 1;
        if (r == 2) D[EM + 0x83] = 0;
        done(e);
    }
    void OnPostCalc(f32 s, ModulePostCalcInfo& i) override { info_event(2, this, s, &i, 13); }
    bool OnFinishCheck(ModuleFinishInfo& i) override { return finish_event(3, this, &i, 13); }
    void OnParticlePreCalc(f32 s, ParticleAccessor& a, ParticlePreCalcInfo& i) override { particle_event(4, this, s, a, i); }
    void OnParticleCalc(f32 s, ParticleAccessor& a, ParticleCalcInfo& i) override { particle_event(5, this, s, a, i); }
    void OnParticleKill(ParticleAccessor& a, ParticleKillInfo& i) override { kill_event(6, this, a, i); }
    void OnRestart(ModuleRestartInfo& i) override {
        Event e{7, low(this)};
        words(e, &i, 11);
        words(e, reinterpret_cast<const uint8_t*>(&i) + 0x30, 6);
        done(e);
    }
    EmitterState OnStateCheck(f32 s, EmitterStateInfo& i) override {
        Event e = start(8, this, s);
        e.push_back(low(&i));
        const auto r = replay(e, 1)[0];
        done(e);
        return static_cast<EmitterState>(r);
    }
};
class LogRenderer final : public Renderer {
public:
    void OnCalcBegin(f32 s, RendererCalcInfo& i) override { info_event(10, this, s, &i, 9); }
    void OnCalc(f32 s, RendererCalcInfo& i) override { info_event(11, this, s, &i, 9); }
    void OnCalcSecond(f32 s, RendererCalcInfo& i) override { info_event(12, this, s, &i, 9); }
    void OnPostCalc(f32 s, RendererPostCalcInfo& i) override { info_event(13, this, s, &i, 11); }
    void OnPostCalcSecond(f32 s, RendererPostCalcInfo& i) override { info_event(14, this, s, &i, 11); }
    bool OnFinishCheck(RendererPostCalcInfo& i) override { return finish_event(15, this, &i, 11); }
    void OnParticleCalc(f32 s, ParticleAccessor& a, ParticleCalcInfo& i) override { particle_event(16, this, s, a, i); }
    void OnParticleKill(ParticleAccessor& a, ParticleKillInfo& i) override { kill_event(17, this, a, i); }
    void OnRestart(RendererCalcInfo& i) override {
        Event e{18, low(this)};
        words(e, &i, 9);
        done(e);
    }
    u64 GetCalcMethodMask() override { return value(19); }
    bool HasMaskA0() override { return value(20) & 1; }
    bool HasMaskA8() override { return value(21) & 1; }

private:
    uint32_t value(uint32_t k) {
        Event e{k, low(this)};
        const uint32_t r = replay(e, 1)[0];
        done(e);
        return r;
    }
};
class LogCallback final : public CallbackObject {
public:
    void OnParticleKill(ParticleAccessor& a, ParticleKillInfo& i) override { kill_event(30, this, a, i); }
    void OnEmitterCalcBegin(Emitter* e, EmitterCalcInfo& i) override { done({31, low(this), low(e), low(&i)}); }
    void OnEmitterCalcEnd(Emitter* e, EmitterCalcInfo& i) override { done({32, low(this), low(e), low(&i)}); }
};
template <class T>
uint64_t vptr_of() {
    alignas(16) static T obj;
    uint64_t v;
    std::memcpy(&v, &obj, 8);
    return v;
}
// a word of an address (the region's, a stub's, the engine's): as a float it would be within the tolerance of zero
bool is_address(uint32_t w) { return (w >= 0x10000000 && w < 0x10100000) || (w >= 0x20000000 && w < 0x22000000) || (w >= 0x80000000 && w < 0x86000000 && w != 0x80000000); }
struct Patch { uintptr_t off; uint64_t value, saved; };
bool near_column(const uint32_t* a, const uint32_t* b, int i) {
    float scale = 0;
    for (int k = 0; k < 4; k++) scale = std::max(scale, std::fabs(std::bit_cast<float>(b[k])));
    return std::fabs(std::bit_cast<float>(a[i]) - std::bit_cast<float>(b[i])) <= 1e-4f * scale;
}
}  // namespace

namespace nn::os {
Tick GetSystemTick() { return g_tick += 1000; }
s64 ConvertToTimeSpan(Tick tick) { return tick * 3; }
}  // namespace nn::os
namespace nn::vfx {
void ParticleAttributeBuffer::UpdateAnimations(const AttributeUpdateArgs& a) {
    done({40, low(this), low(a.pOwner), 0, static_cast<uint32_t>(a.unk08)});
}
}  // namespace nn::vfx

// The floats the code computes: the local matrix (+0xa80), the CPU particles' vectors (0x34 to a particle) and the
// attributes' (0x80 to two)
static bool is_float(uint32_t kind, uintptr_t o) {
    if (o >= EM + 0xa80 && o < EM + 0xac0) return kind == 0;
    if (kind > 1) return false;
    if (o >= 0x2000 && o < 0x2340) return (o - 0x2000) % 0x34 < 0x18 || (o - 0x2000) % 0x34 >= 0x28;
    const uintptr_t r = (o - 0x2400) % 0x80;
    return o >= 0x2400 && o < 0x2c00 && (r < 0xc || (r >= 0x58 && r < 0x64));
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(D, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != D) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    libs_compare::absolute = 1e-8f;   // the moves of still particles are 1e-5 long
    const uint32_t n = rd32();
    uint32_t bad = 0, inexact = 0, shown = 0, cases[6] = {}, bads[6] = {};
    const uint64_t vtM = vptr_of<LogModule>(), vtR = vptr_of<LogRenderer>(), vtC = vptr_of<LogCallback>();
    std::vector<uint8_t> after(SIZE);
    for (uint32_t c = 0; c < n; c++) {
        const uint32_t kind = rd32();
        const float step = std::bit_cast<float>(rd32());
        const uint32_t wantR = rd32();
        g_want.assign(rd32(), {});
        for (Event& e : g_want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        rd(D, SIZE);
        rd(after.data(), SIZE);
        g_log.clear();
        g_tick = 0;
        std::vector<Patch> patches;
        for (int i = 0; i < 5; i++) patches.push_back({MOBJ + 0x20u * i, vtM, 0});
        for (int i = 0; i < 4; i++) patches.push_back({ROBJ + 0x20u * i, vtR, 0});
        for (int i = 0; i < 2; i++) patches.push_back({COBJ + 0x10u * i, vtC, 0});
        for (Patch& p : patches) std::memcpy(&p.saved, D + p.off, 8), std::memcpy(D + p.off, &p.value, 8);

        auto* emitter = reinterpret_cast<Emitter*>(DATA + EM);
        auto& info = *reinterpret_cast<EmitterCalcInfo*>(DATA + INFO);
        uint32_t gotR = 0;
        if (kind == 0) emitter->Calc(step, info);
        if (kind == 1) emitter->CalcCpuParticles(step, info);
        if (kind == 2) emitter->Restart(info);
        if (kind == 3) emitter->KillAllParticles(info);
        if (kind == 4 && step < 1) emitter->Stop();
        if (kind == 4 && step >= 1) emitter->Finish();
        if (kind == 5) gotR = emitter->CheckModuleState(step, reinterpret_cast<EmitterStateInfo&>(info));
        for (Patch& p : patches) std::memcpy(D + p.off, &p.saved, 8);

        int r = gotR == wantR ? 0 : 2;
        const char* what = r ? "result" : "";
        if (g_log.size() != g_want.size()) r = 2, what = "log length";
        for (size_t i = 0; i < std::min(g_log.size(), g_want.size()); i++) {
            const int l = g_log[i] == g_want[i] ? 0 : 2;
            if (l > r) r = l, what = "log";
            if (l == 2 && shown < 8) { std::printf("  event %zu kind %u, engine %u\n", i, g_log[i][0], g_want[i][0]); break; }
        }
        for (uintptr_t o = 0; o < SIZE && r < 2; o += 4) {
            if (!std::memcmp(D + o, after.data() + o, 4)) continue;
            uint32_t a[4], b[4];
            const uintptr_t g = o & ~uintptr_t(15);
            std::memcpy(a, D + g, 16);
            std::memcpy(b, after.data() + g, 16);
            const int i = static_cast<int>((o - g) / 4);
            const bool local = kind == 0 && o >= EM + 0xa80 && o < EM + 0xac0;
            r = std::max(r, (is_float(kind, o) && libs_compare::near(a[i], b[i])) || (local && near_column(a, b, i)) ? 1 : 2);
            if (r == 2) { what = "memory"; if (shown < 8) std::printf("  +0x%lx: libs %08x engine %08x\n", o, a[i], b[i]); }
        }
        cases[kind]++;
        if (r == 1) inexact++;
        if (r == 2) {
            bad++, bads[kind]++;
            if (shown++ < 8) std::printf("case %u: kind %u differs (%s; libs %x engine %x)\n", c, kind, what, gotR, wantR);
        }
    }
    std::printf("kinds:");
    for (int k = 0; k < 6; k++) std::printf(" %d:%u/%u", k, bads[k], cases[k]);
    std::printf("\n");
    libs_compare::summary(n, bad, inexact);
    return bad != 0;
}
