// libs' module setup functions (vfx_ModuleSetup) against the engine's run by emu.py (its header lists the stubs). libs
// runs on the case's region in place; the module and the emitter get the host classes' vtables for the
// call, whose functions log their arguments and give back the engine's logged results. Everything is compared exactly.
// One word is special: an emission module without a rate of its own points at a constant 1 (the engine's, or libs').
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_module_setup [seed]
#include <sys/mman.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterCalc.h"
#include "nn/vfx/vfx_ModuleResource.h"
#include "port/tests/libs_compare.h"

namespace {
using namespace nn::vfx;
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x1400, MOD = 0, RES = 0x100, EM = 0x200, CTX = 0xe80, INFO = 0x1300;
constexpr int KINDS = 16;
uint8_t* const D = reinterpret_cast<uint8_t*>(DATA);
FILE* fin;
void rd(void* p, size_t n) {
    if (n && std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
using Event = std::vector<uint32_t>;
std::vector<Event> g_log, g_want;
uint32_t low(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p)); }
uint32_t text(std::string_view name) {
    uint32_t h = static_cast<uint32_t>(name.size());
    for (unsigned char c : name) h = h * 31 + c;
    return h;
}
uint32_t log_result(Event e) {
    const size_t i = g_log.size();
    const uint32_t v = i < g_want.size() && !g_want[i].empty() ? g_want[i].back() : 0;
    e.push_back(v);
    g_log.push_back(e);
    return v;
}
template <class T>
void find(uint32_t id, const void* self, T* ppOut, std::string_view name) {
    const uint32_t v = log_result({id, low(self), text(name)});
    *ppOut = reinterpret_cast<T>(static_cast<uintptr_t>(v ? v : DATA));
}
void find_id(uint32_t slot, const void* self, void* pOut, int n, uint64_t id) {
    const uint32_t v = log_result({slot, low(self), low(pOut) - static_cast<uint32_t>(DATA), static_cast<uint32_t>(id), static_cast<uint32_t>(id >> 32)});
    for (int i = 0; i < n; i++) std::memcpy(static_cast<uint8_t*>(pOut) + 4 * i, &v, 4);
}
template <class T>
struct Host : T {
    ModuleResource* GetResource() const override { return reinterpret_cast<ModuleResource*>(D + RES); }
    void FindFloat(const f32** p, std::string_view n) override { find(0x18, this, p, n); }
    void FindFloat3(const nn::util::Float3** p, std::string_view n) override { find(0x28, this, p, n); }
    void FindInt(const s32** p, std::string_view n) override { find(0x40, this, p, n); }
    void FindBool(const u8** p, std::string_view n) override { find(0x48, this, p, n); }
    void FindWritableFloat(f32** p, std::string_view n) override { find(0x1a0, this, p, n); }
    void CalcMaxFloat(f32* p, u64 id) override { find_id(0x248, this, p, 1, id); }
    void FindIntRange(IntRange* p, u64 id) override { find_id(0xe8, this, p, 6, id); }
    void FindIntChannel(IntChannelRef* p, u64 id) override { find_id(0x270, this, p, 4, id); }
};
struct HostEmitter : Emitter {
    FindResult FindBool(const u8** p, std::string_view n) override { find(0x1048, this, p, n); return FindResult::Found; }
};
template <class T>
uint64_t vptr_of() {
    alignas(16) static T obj;
    uint64_t v;
    std::memcpy(&v, &obj, 8);
    return v;
}
// the events the engine's functions say these modules have
bool check_events() {
    Host<EmissionTimeBasedModule> t;
    Host<EmissionDistanceBasedModule> d;
    Host<LifetimeModule> l;
    Host<StartingVelocityModule> v;
    Host<InheritVelocityModule> i;
    Host<RandomnessModule> r;
    const auto mask = [](std::initializer_list<int> bits) { u64 m = 0; for (int b : bits) m |= u64(1) << b; return m; };
    return t.CollectEvents() == mask({0, 1, 5, 16, 36}) && d.CollectEvents() == mask({0, 1, 5, 16, 36}) &&
           l.CollectEvents() == mask({1, 9}) && v.CollectEvents() == mask({1, 2, 9}) &&
           i.CollectEvents() == mask({1, 2, 4, 9, 36}) && r.CollectEvents() == mask({1, 2, 9});
}
}  // namespace

namespace nn::vfx {
s32 IntChannel::Evaluate(const Args&) const { return 0; }
}  // namespace nn::vfx

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(D, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != D) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t bad = 0, shown = 0, cases[KINDS] = {};
    const uint64_t time = vptr_of<Host<EmissionTimeBasedModule>>(), dist = vptr_of<Host<EmissionDistanceBasedModule>>(),
                   life = vptr_of<Host<LifetimeModule>>(), vel = vptr_of<Host<StartingVelocityModule>>(),
                   inherit = vptr_of<Host<InheritVelocityModule>>(), rnd = vptr_of<Host<RandomnessModule>>();
    const uint64_t module[KINDS] = {time, time, dist, dist, life, vel, vel, inherit, inherit, inherit, rnd, rnd, rnd, dist, dist, dist};
    const uint64_t emitter = vptr_of<HostEmitter>(), source = vptr_of<Random>();
    if (!check_events()) { std::puts("the modules' events differ"); bad++; }
    std::vector<uint8_t> before(SIZE), after(SIZE);
    for (uint32_t c = 0; c < n; c++) {
        const uint32_t kind = rd32();
        g_want.assign(rd32(), {});
        for (Event& e : g_want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        rd(D, SIZE);
        rd(after.data(), SIZE);
        std::memcpy(before.data(), D, SIZE);
        g_log.clear();
        std::memcpy(D + MOD, &module[kind], 8);
        std::memcpy(D + EM, &emitter, 8);
        std::memcpy(D + CTX + 8, &source, 8);
        Module* m = reinterpret_cast<Module*>(D + MOD);
        auto& init = *reinterpret_cast<ModuleInitInfo*>(D + INFO);
        auto& start = *reinterpret_cast<ModuleStartInfo*>(D + INFO);
        auto& bind = *reinterpret_cast<AttributeBindInfo*>(D + INFO);
        int result = -1;
        if (kind == 0 || kind == 2) result = m->OnInit(init);
        else if (kind == 1 || kind == 3 || kind == 4 || kind == 5 || kind == 7 || kind == 11) result = m->OnStart(start);
        else if (kind == 6 || kind == 8 || kind == 12) m->OnAttributeBind(bind);
        else if (kind == 9) m->OnCalcBegin(1.0f, *reinterpret_cast<ModuleCalcBeginInfo*>(D + INFO));
        else if (kind == 10) result = m->OnCreate(*m->GetResource(), *reinterpret_cast<ModuleCreateInfo*>(D + INFO));
        else if (kind == 13) static_cast<EmissionDistanceBasedModule*>(m)->Reset();
        else if (kind == 15) result = static_cast<int>(reinterpret_cast<Random*>(D + CTX + 8)->GetU32Below(*reinterpret_cast<uint32_t*>(D + 0x1340)));
        else result = static_cast<EmissionDistanceBasedModule*>(m)->GetMaxParticleCount();
        if (kind != 6 && kind != 8 && kind != 9 && kind != 12 && kind != 13) g_log.push_back({0x9000, static_cast<uint32_t>(result)});
        for (uintptr_t o : {MOD, EM, CTX + 8}) std::memcpy(D + o, &before[o], 8);
        uint64_t rate, engine_rate;
        std::memcpy(&rate, D + MOD + 0x30, 8);
        std::memcpy(&engine_rate, after.data() + MOD + 0x30, 8);
        if (kind == 1 && engine_rate == 0x83e600e0 && (rate < DATA || rate >= DATA + SIZE) && *reinterpret_cast<const float*>(rate) == 1.0f)
            std::memcpy(D + MOD + 0x30, &engine_rate, 8);
        cases[kind]++;
        const bool log = g_log == g_want;
        if (log && !std::memcmp(D, after.data(), SIZE)) continue;
        bad++;
        if (shown++ >= 8) continue;
        std::printf("case %u: kind %u differs (%s)\n", c, kind, log ? "memory" : "log");
        for (uintptr_t o = 0, k = 0; o < SIZE && k < 8; o += 4)
            if (std::memcmp(D + o, after.data() + o, 4)) {
                uint32_t a, b;
                std::memcpy(&a, D + o, 4), std::memcpy(&b, after.data() + o, 4);
                std::printf("  +0x%lx: libs %08x engine %08x\n", o, a, b), k++;
            }
        for (size_t i = 0; !log && i < std::max(g_log.size(), g_want.size()); i++) {
            std::printf("  libs");
            if (i < g_log.size()) for (uint32_t v : g_log[i]) std::printf(" %x", v);
            std::printf(" / engine");
            if (i < g_want.size()) for (uint32_t v : g_want[i]) std::printf(" %x", v);
            std::puts("");
        }
    }
    std::printf("kinds:");
    for (uint32_t v : cases) std::printf(" %u", v);
    std::puts("");
    libs_compare::summary(n, bad, 0);
    return bad != 0;
}
