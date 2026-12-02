// libs' emitter setup (vfx_EmitterInit, vfx_LinearAllocator) against the engine's vfx_emitter_init run by emu.py (its
// header lists the stubs). libs runs on the case's region in place; the engine objects get the host classes' vtables for
// the call, whose functions log their arguments and give back the engine's logged results. The log and every integer and
// address of the region are compared exactly; only the emitter's local matrix is compared within libs_compare's
// tolerance, or the rotation within the rounding error derived for its angles and scale (counted).
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_emitter_init [seed]
#include <sys/mman.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "nn/vfx/vfx_EmitterInit.h"
#include "port/tests/libs_compare.h"

namespace {
using namespace nn::vfx;
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x8000, VT = 0x21000000;
constexpr uintptr_t GPU = 0x5000, LOCAL = 0xa80;
uint8_t* const D = reinterpret_cast<uint8_t*>(DATA);
FILE* fin;
void rd(void* p, size_t n) {
    if (n && std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
using Event = std::vector<uint32_t>;
std::vector<Event> g_log, g_want;
uint64_t g_align;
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
enum { EMITTER, MODULE, RENDERER, MODRES, RENRES, RANDOM, HEAP, CALLBACK };
Event event(int t, uint32_t slot, const void* self) { return {static_cast<uint32_t>(t) << 12 | slot, low(self)}; }
template <class T>
T field(const void* p, size_t o) { T v; std::memcpy(&v, static_cast<const uint8_t*>(p) + o, sizeof v); return v; }
template <class T>
T* pointer(uint32_t v) { return reinterpret_cast<T*>(static_cast<uintptr_t>(v)); }

struct HostEmitter : Emitter {
    template <class T>
    void find(uint32_t slot, T* ppOut, std::string_view name) {
        Event e = event(EMITTER, slot, this);
        e.push_back(text(name));
        if (const uint32_t v = log_result(e)) *ppOut = reinterpret_cast<T>(static_cast<uintptr_t>(v));
    }
    FindResult FindFloat3(const nn::util::Float3** p, std::string_view n) override { find(0x28, p, n); return FindResult::Found; }
    FindResult FindInt(const s32** p, std::string_view n) override { find(0x40, p, n); return FindResult::Found; }
    FindResult FindBool(const u8** p, std::string_view n) override { find(0x48, p, n); return FindResult::Found; }
    FindResult FindWritableFloat(f32** p, std::string_view n) override { find(0x1a0, p, n); return FindResult::Found; }
};
#define EVENT(T, slot, name) bool name() const override { return log_result(event(T, slot, this)) != 0; }
struct HostModule : Module {
    s32 GetPriority() const override { return field<s32>(this, 0x20); }
    ModuleResource* GetResource() const override { return field<ModuleResource*>(this, 0x30); }
    EVENT(MODULE, 0x3c8, HasInitEvent) EVENT(MODULE, 0x3d0, HasStartEvent) EVENT(MODULE, 0x3d8, HasAttributeBindEvent)
    EVENT(MODULE, 0x3e0, HasUnk3Event) EVENT(MODULE, 0x3e8, HasCalcBeginEvent) EVENT(MODULE, 0x3f0, HasCalcEvent)
    EVENT(MODULE, 0x3f8, HasPostCalcEvent) EVENT(MODULE, 0x400, HasUnk7Event) EVENT(MODULE, 0x408, HasFinishEvent)
    EVENT(MODULE, 0x410, HasParticleInitEvent) EVENT(MODULE, 0x418, HasParticlePreCalcEvent)
    EVENT(MODULE, 0x420, HasParticleCalcEvent) EVENT(MODULE, 0x428, HasParticleKillEvent)
    EVENT(MODULE, 0x430, HasGpuWriteEvent) EVENT(MODULE, 0x438, HasComputeEvent) EVENT(MODULE, 0x448, HasStateEvent)
    EVENT(MODULE, 0x450, HasUnk16Event) EVENT(MODULE, 0x458, HasEmitCountEvent) EVENT(MODULE, 0x460, HasEmitBatchEvent)
    EVENT(MODULE, 0x468, HasEmitShapeEvent) EVENT(MODULE, 0x440, HasRestartEvent)
    EVENT(MODULE, 0x398, IsEmissionReplaced)
    bool OnInit(ModuleInitInfo& i) override { Event e = event(MODULE, 0x310, this); words(e, &i, 14); return log_result(e); }
    bool OnStart(ModuleStartInfo& i) override {
        Event e = event(MODULE, 0x318, this);
        words(e, &i, 12);
        e.push_back(i.isEmissionReplaced);
        return log_result(e);
    }
    void OnAttributeBind(AttributeBindInfo& i) override { Event e = event(MODULE, 0x320, this); words(e, &i, 12); g_log.push_back(e); }
    s32 ListEntries(EmitterListEntry* p) override { Event e = event(MODULE, 0x288, this); e.push_back(low(p)); return log_result(e); }
};
struct HostRenderer : Renderer {
    s32 GetPriority() const override { return field<s32>(this, 0x20); }
    RendererModuleResource* GetModuleResource() const override { return field<RendererModuleResource*>(this, 0x30); }
    EVENT(RENDERER, 0x458, HasInitEvent) EVENT(RENDERER, 0x460, HasStartEvent) EVENT(RENDERER, 0x468, HasAttributeBindEvent)
    EVENT(RENDERER, 0x470, HasUnk3Event) EVENT(RENDERER, 0x478, HasCalcBeginEvent) EVENT(RENDERER, 0x480, HasCalcEvent)
    EVENT(RENDERER, 0x488, HasPostCalcEvent) EVENT(RENDERER, 0x490, HasUnk7Event) EVENT(RENDERER, 0x498, HasFinishEvent)
    EVENT(RENDERER, 0x4a0, HasParticleInitEvent) EVENT(RENDERER, 0x4a8, HasParticleCalcEvent)
    EVENT(RENDERER, 0x4b0, HasParticleKillEvent) EVENT(RENDERER, 0x4b8, HasGpuWriteEvent) EVENT(RENDERER, 0x4c0, HasComputeEvent)
    EVENT(RENDERER, 0x448, HasCopyEvent) EVENT(RENDERER, 0x450, HasGpuWriteSecondEvent) EVENT(RENDERER, 0x4c8, HasRestartEvent)
    bool OnInit(RendererInitInfo& i) override { Event e = event(RENDERER, 0x338, this); words(e, &i, 12); return log_result(e); }
    bool OnStart(RendererStartInfo& i) override {
        Event e = event(RENDERER, 0x340, this);
        words(e, &i, 12);
        alloc(e, i.pGpuAllocator);
        words(e, &i.pGpuMemory, 8);
        return log_result(e);
    }
    bool OnSecondStart(RendererSecondStartInfo& i) override { Event e = event(RENDERER, 0x4d0, this); words(e, &i, 14); return log_result(e); }
    void OnAttributeBind(AttributeBindInfo& i) override { Event e = event(RENDERER, 0x348, this); words(e, &i, 12); g_log.push_back(e); }
    s32 ListEntries(EmitterListEntry* p) override { Event e = event(RENDERER, 0x288, this); e.push_back(low(p)); return log_result(e); }
};
struct HostModuleResource : ModuleResource {
    Module* CreateModule(ModuleCreateInfo& i) override {
        Event e = event(MODRES, 0x2e8, this);
        words(e, &i, 12);
        alloc(e, i.pAllocator);
        return pointer<Module>(log_result(e));
    }
};
struct HostRendererResource : RendererModuleResource {
    Renderer* CreateRenderer(RendererCreateInfo& i) override {
        Event e = event(RENRES, 0x2d0, this);
        words(e, &i, 14);
        alloc(e, i.pAllocator);
        return pointer<Renderer>(log_result(e));
    }
    AlignedSize GetGpuMemorySize() override {
        Event e = event(RENRES, 0x298, this);
        const size_t at = g_log.size();
        const uint32_t a = at < g_want.size() && g_want[at].size() == 4 ? g_want[at][2] : 1;
        e.push_back(a);
        return {log_result(e), a};
    }
};
struct HostRandom : Random {
    f32 GetF32Signed() override { return std::bit_cast<float>(log_result(event(RANDOM, 0x28, this))); }
};
struct HostHeap : GpuHeap {
    s64 Allocate(u64 s, u64 a) override {
        Event e = event(HEAP, 0x10, this);
        e.push_back(low(s)), e.push_back(low(a));
        return static_cast<s32>(log_result(e));
    }
    void* GetMemoryPool() override { return pointer<void>(log_result(event(HEAP, 0x38, this))); }
    u32 GetMemoryPoolType() override { return log_result(event(HEAP, 0x58, this)); }
};
struct HostCallback : CallbackObject {
    Event start(uint32_t slot, const void* a, const void* b, const void* info, size_t n) {
        Event e = event(CALLBACK, slot, this);
        e.push_back(low(a)), e.push_back(low(b));
        words(e, info, n);
        return e;
    }
    bool OnEmitterInit(Emitter* a, const EmitterOwner& b, EmitterEventInfo& i) override { return log_result(start(0x40, a, &b, &i, 12)); }
    bool OnEmitterModulesInit(Emitter* a, const EmitterOwner& b, EmitterEventInfo& i) override { return log_result(start(0x48, a, &b, &i, 12)); }
    bool OnEmitterStart(Emitter* a, const EmitterOwner& b, EmitterEventInfo& i) override { return log_result(start(0x50, a, &b, &i, 12)); }
    void OnEmitterAttributeBind(Emitter* a, const EmitterOwner& b, EmitterEventInfo& i) override { g_log.push_back(start(0x58, a, &b, &i, 12)); }
    bool OnModuleCreate(Module* a, ModuleResource* b, ModuleCreateInfo& i) override { return log_result(start(0x68, a, b, &i, 12)); }
    bool OnModuleInit(Module* a, ModuleResource* b, ModuleInitInfo& i) override { return log_result(start(0x70, a, b, &i, 14)); }
    bool OnModuleStart(Module* a, ModuleResource* b, ModuleStartInfo& i) override {
        Event e = start(0x78, a, b, &i, 12);
        e.push_back(i.isEmissionReplaced);
        return log_result(e);
    }
    void OnModuleAttributeBind(Module* a, ModuleResource* b, AttributeBindInfo& i) override { g_log.push_back(start(0x80, a, b, &i, 12)); }
    bool OnRendererCreate(Renderer* a, RendererModuleResource* b, RendererCreateInfo& i) override { return log_result(start(0x90, a, b, &i, 14)); }
    bool OnRendererInit(Renderer* a, RendererModuleResource* b, RendererInitInfo& i) override { return log_result(start(0x98, a, b, &i, 12)); }
    bool OnRendererStart(Renderer* a, RendererModuleResource* b, RendererStartInfo& i) override { return log_result(start(0xa0, a, b, &i, 12)); }
    void OnRendererAttributeBind(Renderer* a, RendererModuleResource* b, AttributeBindInfo& i) override { g_log.push_back(start(0xa8, a, b, &i, 12)); }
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
                     static_cast<uint32_t>(copies), usage, text(name)});
}
u64 GetGpuBufferAlignment(const nn::gfx::Device*, u32 usage) { return usage == 0x50 ? g_align : 0x1000; }
}  // namespace nn::vfx
namespace nn::gfx::detail {
void* MapBufferHandle(void* handle) {
    g_log.push_back({0x9003, low(handle)});
    return D + GPU;
}
}  // namespace nn::gfx::detail

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(D, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != D) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t bad = 0, inexact = 0, shown = 0, derived = 0, whole = 0;
    const uint64_t host[8] = {vptr_of<HostEmitter>(), vptr_of<HostModule>(), vptr_of<HostRenderer>(), vptr_of<HostModuleResource>(),
                              vptr_of<HostRendererResource>(), vptr_of<HostRandom>(), vptr_of<HostHeap>(), vptr_of<HostCallback>()};
    std::vector<uint8_t> after(SIZE);
    for (uint32_t c = 0; c < n; c++) {
        const uint32_t want = rd32();
        g_align = rd32();
        g_want.assign(rd32(), {});
        for (Event& e : g_want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        rd(D, SIZE);
        rd(after.data(), SIZE);
        g_log.clear();
        std::vector<std::pair<uintptr_t, uint64_t>> saved;
        for (uintptr_t o = 0; o < SIZE; o += 8) {
            const uint64_t v = field<uint64_t>(D, o);
            if (v < VT || v >= VT + 0x4000 || v % 0x800) continue;
            saved.emplace_back(o, v);
            std::memcpy(D + o, &host[(v - VT) / 0x800], 8);
        }
        const bool got = reinterpret_cast<Emitter*>(D)->Init(
            *reinterpret_cast<EmitterOwner*>(D + 0x1d00), *reinterpret_cast<EmitterInitInfo*>(D + 0x2300),
            std::string_view(reinterpret_cast<const char*>(0x55), 0x66));
        for (auto [o, v] : saved) std::memcpy(D + o, &v, 8);

        int r = got == (want != 0) ? 0 : 2;
        const char* what = r ? "result" : "";
        whole += want;
        for (size_t i = 0; i < std::max(g_log.size(), g_want.size()) && r < 2; i++) {
            static const Event none;
            const Event &g = i < g_log.size() ? g_log[i] : none, &w = i < g_want.size() ? g_want[i] : none;
            if (g == w) continue;
            r = 2, what = "log";
            if (shown < 6) {
                std::printf("  entry %zu of %zu / %zu: libs", i, g_log.size(), g_want.size());
                for (uint32_t v : g) std::printf(" %x", v);
                std::printf("\n   engine");
                for (uint32_t v : w) std::printf(" %x", v);
                std::puts("");
            }
        }
        int lines = 0;
        for (uintptr_t o = 0; o < SIZE; o += 4) {
            const uint32_t a = field<uint32_t>(D, o), b = field<uint32_t>(after.data(), o);
            if (a == b) continue;
            bool near = o >= LOCAL && o < LOCAL + 0x40 && libs_compare::near(a, b);
            // (the rotation's columns: reducing an angle takes the rounding of one product, 2^-24 of the angle, and an
            // element moves by at most its angles; 16 roundings for the polynomials and products; times the scale)
            if (!near && o >= LOCAL && o < LOCAL + 0x30 && (o & 0xc) != 0xc) {
                const auto& emitter = *reinterpret_cast<const Emitter*>(D);
                const auto rotate = emitter.CalcRotate();
                const auto& scale = emitter.GetScale();
                const float scales[3] = {scale.x, scale.y, scale.z};
                const double error = ((std::fabs(rotate.x) + std::fabs(rotate.y) + std::fabs(rotate.z)) * 0.017453292 + 16) *
                                     0x1p-24 * std::fabs(scales[(o - LOCAL) / 16]);
                const double d = std::fabs(double(std::bit_cast<float>(a)) - std::bit_cast<float>(b));
                if (error <= 1e-3 * std::fabs(scales[(o - LOCAL) / 16]) && d <= error) near = true, derived++;
            }
            r = std::max(r, near ? 1 : 2);
            if (!near) {
                if (!*what) what = "memory";
                if (shown < 6 && lines++ < 8) std::printf("  +0x%lx: libs %08x engine %08x\n", o, a, b);
            }
        }
        if (r == 1) inexact++;
        if (r == 2) {
            bad++;
            if (shown++ < 6) std::printf("case %u: differs (%s)\n", c, what);
        }
    }
    std::printf("within the derived rounding error: %u words\n", derived);
    std::printf("set up whole: %u\n", whole);
    libs_compare::summary(n, bad, inexact);
    return bad != 0;
}
