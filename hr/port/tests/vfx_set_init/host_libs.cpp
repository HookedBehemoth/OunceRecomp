// libs' setup of an effect set (vfx_EmitterSetInit) against the engine's vfx_eset_init and f_8126ff40 run by emu.py (its
// header lists the stubs). libs runs on the case's region in place; the engine objects get the host classes' vtables for
// the call, whose functions log their arguments and give back the engine's logged results. Everything is compared exactly.
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_set_init [seed]
#include <sys/mman.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "nn/vfx/vfx_EmitterCalc.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "port/tests/libs_compare.h"

namespace {
using namespace nn::vfx;
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x6800, VT = 0x21000000;
uint8_t* const D = reinterpret_cast<uint8_t*>(DATA);
FILE* fin;
void rd(void* p, size_t n) {
    if (n && std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
using Event = std::vector<uint32_t>;
std::vector<Event> g_log, g_want;
uint32_t low(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p)); }
uint32_t low(uint64_t v) { return static_cast<uint32_t>(v); }
void words(Event& e, const void* p, size_t n) {
    const size_t at = e.size();
    e.resize(at + n);
    if (n) std::memcpy(&e[at], p, 4 * n);
}
void alloc(Event& e, const LinearAllocator* p) {
    words(e, reinterpret_cast<const uint8_t*>(p) + 8, 7);
    e.push_back(reinterpret_cast<const uint8_t*>(p)[0x24]);
}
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
enum { SET, HEAP, CALLBACK };
Event event(int t, uint32_t slot, const void* self) { return {static_cast<uint32_t>(t) << 12 | slot, low(self)}; }
template <class T>
T field(const void* p, size_t o) { T v; std::memcpy(&v, static_cast<const uint8_t*>(p) + o, sizeof v); return v; }
template <class T>
T* pointer(uint32_t v) { return reinterpret_cast<T*>(static_cast<uintptr_t>(v)); }

struct HostSet : EmitterSet {
    template <class T>
    FindResult find(uint32_t slot, T* ppOut, std::string_view name) {
        Event e = event(SET, slot, this);
        e.push_back(text(name));
        const size_t i = g_log.size();
        const uint32_t v = i < g_want.size() && g_want[i].size() == 5 ? g_want[i][3] : 0;
        e.push_back(v);
        const uint32_t r = log_result(e);
        if (r == 0) *ppOut = reinterpret_cast<T>(static_cast<uintptr_t>(v));
        return static_cast<FindResult>(r);
    }
    FindResult FindFloat(const f32** p, std::string_view n) override { return find(0x18, p, n); }
    FindResult FindFloat3(const nn::util::Float3** p, std::string_view n) override { return find(0x28, p, n); }
    FindResult FindBool(const u8** p, std::string_view n) override { return find(0x48, p, n); }
};
struct HostHeap : GpuHeap {
    void* GetMemoryPool() override { return pointer<void>(log_result(event(HEAP, 0x38, this))); }
    u32 GetMemoryPoolType() override { return log_result(event(HEAP, 0x58, this)); }
};
struct HostCallback : CallbackObject {
    Event start(uint32_t slot, const void* a, const void* b, const void* info, size_t n, size_t padding) {
        Event e = event(CALLBACK, slot, this);
        e.push_back(low(a)), e.push_back(low(b));
        words(e, info, n);
        e[4 + padding] = 0;
        return e;
    }
    bool OnEmitterSetInit(EmitterSet* a, const EmitterSetOwner& b, EmitterSetInitInfo& i) override { return log_result(start(0x18, a, &b, &i, 16, 13)); }
    bool OnEmitterSetValuesInit(EmitterSet* a, const EmitterSetOwner& b, EmitterSetEventInfo& i) override { return log_result(start(0x20, a, &b, &i, 14, 11)); }
    bool OnEmitterSetEmittersInit(EmitterSet* a, const EmitterSetOwner& b, EmitterSetEventInfo& i) override { return log_result(start(0x28, a, &b, &i, 14, 11)); }
    void OnEmitterSetInitEnd(EmitterSet* a, const EmitterSetOwner& b, EmitterSetEventInfo& i) override { g_log.push_back(start(0x30, a, &b, &i, 14, 11)); }
};
template <class T>
uint64_t vptr_of() {
    alignas(16) static T obj;
    return field<uint64_t>(&obj, 0);
}
}  // namespace

namespace nn::vfx {
bool ParticleAttributeBuffer::InitChannels(LinearAllocator& a, const AttributeLayout& layout, std::string_view name) {
    Event e{0x9000, low(this), low(&layout), low(name.data()), static_cast<uint32_t>(name.size())};
    alloc(e, &a);
    return log_result(e);
}
bool ParticleAttributeBuffer::InitRecords(LinearAllocator& a, u8* p, u64 size, const AttributeLayout& layout, s64 stride,
                                          const AttributeBufferInitInfo& info, s32 count, std::string_view name) {
    Event e{0x9001, low(this), low(p), low(size), low(&layout), static_cast<uint32_t>(stride), low(info.pOwner), low(info.pCurveFunctions)};
    words(e, &info.unk10, 4);
    e.push_back(static_cast<uint32_t>(count));
    e.push_back(low(name.data()));
    e.push_back(static_cast<uint32_t>(name.size()));
    alloc(e, &a);
    return log_result(e);
}
void TemporaryBuffer::Init(const nn::gfx::Device* pDevice, void* pPool, u32 type, s64 offset, u64 size, s32 copies, u32 usage,
                           std::string_view name) {
    g_log.push_back({0x9002, low(this), low(pDevice), low(pPool), type, static_cast<uint32_t>(offset), low(size),
                     static_cast<uint32_t>(copies), usage, low(name.data()), low(name.size())});
}
bool Emitter::Init(const EmitterOwner& owner, const EmitterInitInfo& info, std::string_view name) {
    Event e{0x9004, low(this), low(&owner), low(name.data()), static_cast<uint32_t>(name.size())};
    words(e, &info, 26);
    return log_result(e);
}
void Emitter::Finish() { g_log.push_back({0x9005, low(this)}); }
}  // namespace nn::vfx
namespace nn::gfx::detail {
void* MapBufferHandle(void* handle) { return pointer<void>(log_result({0x9003, low(handle)})); }
}  // namespace nn::gfx::detail

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(D, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != D) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t bad = 0, shown = 0, cases[2] = {}, whole = 0;
    const uint64_t host[3] = {vptr_of<HostSet>(), vptr_of<HostHeap>(), vptr_of<HostCallback>()};
    std::vector<uint8_t> after(SIZE);
    for (uint32_t c = 0; c < n; c++) {
        const uint32_t kind = rd32();
        g_want.assign(rd32(), {});
        for (Event& e : g_want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        rd(D, SIZE);
        rd(after.data(), SIZE);
        g_log.clear();
        std::vector<std::pair<uintptr_t, uint64_t>> saved;
        for (uintptr_t o = 0; o < SIZE; o += 8) {
            const uint64_t v = field<uint64_t>(D, o);
            if (v < VT || v >= VT + 0x1800 || v % 0x800) continue;
            saved.emplace_back(o, v);
            std::memcpy(D + o, &host[(v - VT) / 0x800], 8);
        }
        auto& set = *reinterpret_cast<EmitterSet*>(D);
        auto& info = *reinterpret_cast<EmitterSetCalcInfo*>(D + 0x1600);
        if (kind == 0) {
            const bool ok = set.Init(info);
            whole += ok;
            g_log.push_back({0x9006, ok});
        } else set.InitPendingEmitters(info);
        for (auto [o, v] : saved) std::memcpy(D + o, &v, 8);
        cases[kind]++;
        const bool log = g_log == g_want;
        if (log && !std::memcmp(D, after.data(), SIZE)) continue;
        bad++;
        if (shown++ >= 6) continue;
        std::printf("case %u: kind %u differs (%s)\n", c, kind, log ? "memory" : "log");
        for (uintptr_t o = 0, k = 0; o < SIZE && k < 8; o += 4) {
            const uint32_t a = field<uint32_t>(D, o), b = field<uint32_t>(after.data(), o);
            if (a != b) std::printf("  +0x%lx: libs %08x engine %08x\n", o, a, b), k++;
        }
        for (size_t i = 0; !log && i < std::max(g_log.size(), g_want.size()); i++) {
            if (i < g_log.size() && i < g_want.size() && g_log[i] == g_want[i]) continue;
            std::printf("  entry %zu: libs", i);
            if (i < g_log.size()) for (uint32_t v : g_log[i]) std::printf(" %x", v);
            std::printf("\n   engine");
            if (i < g_want.size()) for (uint32_t v : g_want[i]) std::printf(" %x", v);
            std::puts("");
            break;
        }
    }
    std::printf("kinds: %u (set up whole: %u), %u\n", cases[0], whole, cases[1]);
    libs_compare::summary(n, bad, 0);
    return bad != 0;
}
