// libs' code for one effect set's frame (vfx_EmitterSetCalc, vfx_EmitterState, vfx_EmitterGpuData) against the engine's
// functions run by emu.py (its header lists the kinds and the stubs). libs runs on the case's region in place. The
// modules, renderers and callbacks get a host class's vtable for the call and are restored before the memory is
// compared. The stubs' results and side effects are taken from the log. The log is compared exactly, memory with
// libs_compare: floats
// within its tolerance (the matrices in the uniform block also by the size of their column, since sums of products
// cancel), integers exactly.
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_set_calc [seed]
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
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x8000;
constexpr uintptr_t EM = 0, ESET = 0x3000, SYS = 0x3400, MOBJ = 0x4440, ROBJ = 0x4560, COBJ = 0x5140, VAL = 0x5200, INFO = 0x5400,
                    MAPPED = 0x6400;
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
uint32_t bits(float f) { return std::bit_cast<uint32_t>(f); }
template <class T>
const uint8_t* bytes(const T& v) { return reinterpret_cast<const uint8_t*>(&v); }

using namespace nn::vfx;
void info_event(uint32_t k, const void* self, const void* info, size_t n) {
    Event e{k, low(self)};
    words(e, info, n);
    done(e);
}
EmitterState state_event(Event e, const void* info, size_t n) {
    words(e, info, n);
    const uint32_t r = replay(e, 1)[0];
    done(e);
    return static_cast<EmitterState>(r);
}
class LogModule final : public Module {
public:
    EmitterState OnStateCheck(f32 s, EmitterStateInfo& i) override { return state_event({0, low(this), bits(s)}, &i, 9); }
    void OnGpuWrite(GpuWriteInfo& i) override { info_event(1, this, &i, 9); }
};
class LogRenderer final : public Renderer {
public:
    void OnCopy(s32 copy) override { done({10, low(this), static_cast<uint32_t>(copy)}); }
    void OnGpuWrite(GpuWriteInfo& i) override { info_event(11, this, &i, 9); }
    void OnGpuWriteSecond(GpuWriteInfo& i) override { info_event(12, this, &i, 9); }
};
class LogCallback final : public CallbackObject {
public:
    void OnEmitterSetCalcBegin(EmitterSet* s, EmitterSetCalcInfo& i) override { set_event(30, s, i); }
    void OnEmitterSetCalcEnd(EmitterSet* s, EmitterSetCalcInfo& i) override { set_event(31, s, i); }
    EmitterState OnEmitterSetState(f32 s, EmitterSet* p, StateCallbackInfo& i) override {
        return state_event({32, low(this), bits(s), low(p)}, &i, 6);
    }
    EmitterState OnEmitterState(f32 s, Emitter* p, StateCallbackInfo& i) override {
        return state_event({33, low(this), bits(s), low(p)}, &i, 7);
    }
    void OnEmitterGpuWrite(Emitter* p, EmitterGpuWriteInfo& i) override {
        Event e{34, low(this), low(p)};
        words(e, &i, 7);
        done(e);
    }

private:
    void set_event(uint32_t k, EmitterSet* s, EmitterSetCalcInfo& i) {
        Event e{k, low(this), low(s)};
        words(e, bytes(i) + 8, 10);
        done(e);
    }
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
    return std::fabs(std::bit_cast<float>(a[i]) - std::bit_cast<float>(b[i])) <= 2e-4f * scale;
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
void Emitter::Calc(f32 step, EmitterCalcInfo& info) {
    Event e{41, low(this), bits(step)};
    words(e, &info, 13);
    words(e, bytes(info) + 0x38, 3);
    e.push_back(info.isCatchUp);
    const auto r = replay(e, 3);
    const uint64_t mask = r[2];
    std::memcpy(reinterpret_cast<uint8_t*>(this) + 0xd0, &r[1], 4);
    std::memcpy(reinterpret_cast<uint8_t*>(this) + 0x28, &mask, 8);
    reinterpret_cast<uint8_t*>(this)[0x25] = static_cast<uint8_t>(r[0]);
    done(e);
}
void Emitter::KillAllParticles(const EmitterCalcInfo& info) { info_event(42, this, &info, 13); }
bool EmitterSet::Init(EmitterSetCalcInfo&) {
    Event e{43, low(this), 0};
    const uint32_t r = replay(e, 1)[0];
    done(e);
    return r & 1;
}
void EmitterSet::InitPendingEmitters(EmitterSetCalcInfo&) {
    Event e{44, low(this)};
    const uint32_t r = replay(e, 1)[0];
    std::memcpy(reinterpret_cast<uint8_t*>(this) + 0x1c, &r, 4);
    done(e);
}
}  // namespace nn::vfx
// The floats the code computes: the mapped blocks' matrices (0x200 to a block)
static bool is_float(uint32_t kind, uintptr_t o) {
    const uintptr_t r = (o - MAPPED - 0xa00) % 0x200;
    return (kind == 5 || kind == 6) && o >= MAPPED + 0xa00 && o < MAPPED + 0x1000 && (r < 0x40 || (r >= 0xc0 && r < 0x140));
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(D, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != D) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t bad = 0, inexact = 0, shown = 0, cases[8] = {}, bads[8] = {};
    const uint64_t vtM = vptr_of<LogModule>(), vtR = vptr_of<LogRenderer>(), vtC = vptr_of<LogCallback>();
    std::vector<uint8_t> after(SIZE);
    for (uint32_t c = 0; c < n; c++) {
        const uint32_t kind = rd32();
        const float step = std::bit_cast<float>(rd32());
        uint32_t a[3];
        rd(a, 12);
        g_want.assign(rd32(), {});
        for (Event& e : g_want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        rd(D, SIZE);
        rd(after.data(), SIZE);
        g_log.clear();
        g_tick = 0;
        std::vector<Patch> patches;
        for (int i = 0; i < 4; i++) patches.push_back({MOBJ + 0x20u * i, vtM, 0});
        for (int i = 0; i < 3; i++) patches.push_back({ROBJ + 0x20u * i, vtR, 0});
        for (int i = 0; i < 2; i++) patches.push_back({COBJ + 0x10u * i, vtC, 0});
        for (Patch& p : patches) std::memcpy(&p.saved, D + p.off, 8), std::memcpy(D + p.off, &p.value, 8);

        auto* set = reinterpret_cast<EmitterSet*>(DATA + ESET);
        auto* system = reinterpret_cast<System*>(DATA + SYS);
        auto& info = *reinterpret_cast<EmitterSetCalcInfo*>(DATA + INFO);
        const auto core = static_cast<int32_t>(a[0]);
        if (kind == 0) system->CalcEmitterSet(step, set, a[1], core);
        if (kind == 1) set->Calc(step, info, core);
        if (kind == 2) set->CalcStep(step, info, core, a[2] != 0);
        if (kind == 3) set->Finish(a[2] != 0);
        if (kind == 4) set->Fade(a[2] != 0);
        if (kind == 5) set->WriteGpuData(core, reinterpret_cast<SetGpuWriteInfo&>(info));
        if (kind == 6) reinterpret_cast<Emitter*>(DATA + EM)->WriteGpuData(reinterpret_cast<EmitterGpuWriteInfo&>(info));
        if (kind == 7) system->SetWind(*reinterpret_cast<nn::util::Float4*>(DATA + VAL));
        for (Patch& p : patches) std::memcpy(D + p.off, &p.saved, 8);

        int r = 0;
        const char* what = "";
        if (g_log.size() != g_want.size()) r = 2, what = "log length";
        for (size_t i = 0; i < std::min(g_log.size(), g_want.size()); i++) {
            const int l = g_log[i] == g_want[i] ? 0 : 2;
            if (l > r) r = l, what = "log";
            if (l == 2) {
                if (shown < 8) std::printf("  event %zu kind %u, engine %u\n", i, g_log[i][0], g_want[i][0]);
                break;
            }
        }
        for (uintptr_t o = 0; o < SIZE && r < 2; o += 4) {
            if (!std::memcmp(D + o, after.data() + o, 4)) continue;
            uint32_t x[4], y[4];
            const uintptr_t g = o & ~uintptr_t(15);
            std::memcpy(x, D + g, 16);
            std::memcpy(y, after.data() + g, 16);
            const int i = static_cast<int>((o - g) / 4);
            const bool block = o >= MAPPED + 0xa00 && o < MAPPED + 0x1000;
            r = std::max(r, (is_float(kind, o) && libs_compare::near(x[i], y[i])) || (block && is_float(kind, o) && near_column(x, y, i)) ? 1 : 2);
            if (r == 2) { what = "memory"; if (shown < 8) std::printf("  +0x%lx: libs %08x engine %08x\n", o, x[i], y[i]); }
        }
        cases[kind]++;
        if (r == 1) inexact++;
        if (r == 2) {
            bad++, bads[kind]++;
            if (shown++ < 8) std::printf("case %u: kind %u differs (%s)\n", c, kind, what);
        }
    }
    std::printf("kinds:");
    for (int k = 0; k < 8; k++) std::printf(" %d:%u/%u", k, bads[k], cases[k]);
    std::printf("\n");
    libs_compare::summary(n, bad, inexact);
    return bad != 0;
}
