// libs' setup of an emitter owner (vfx_EmitterOwner) against the engine's 0x81267bc0 run by emu.py (its header lists the
// stubs). libs runs on the case's region in place; the engine objects get the host classes' vtables for the call, whose
// functions log their arguments and give back the engine's logged results. Everything is compared exactly.
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_emitter_owner [seed]
#include <sys/mman.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "port/tests/libs_compare.h"

namespace {
using namespace nn::vfx;
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x2c00, VT = 0x21000000;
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
enum { OWNER, HEAP, FACTORY, MODULE, RENDERER };
Event event(int t, uint32_t slot, const void* self) { return {static_cast<uint32_t>(t) << 12 | slot, low(self)}; }
template <class T>
T field(const void* p, size_t o) { T v; std::memcpy(&v, static_cast<const uint8_t*>(p) + o, sizeof v); return v; }
template <class T>
T* pointer(uint32_t v) { return reinterpret_cast<T*>(static_cast<uintptr_t>(v)); }

uint64_t hash64(std::string_view name) {
    uint64_t h = name.size();
    for (unsigned char c : name) h = h * 0x100000001b3 ^ c;
    return h;
}
uint32_t table(const void* p, size_t i) { return field<uint32_t>(p, 0x10 + 4 * i); }

struct HostOwner : EmitterOwner {
    template <class T>
    FindResult find(uint32_t slot, T* ppOut, std::string_view name) {
        Event e = event(OWNER, slot, this);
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
    FindResult FindInt(const s32** p, std::string_view n) override { return find(0x40, p, n); }
    FindResult FindBool(const u8** p, std::string_view n) override { return find(0x48, p, n); }
};
struct HostHeap : GpuHeap {
    s64 Allocate(u64 size, u64 alignment) override {
        Event e = event(HEAP, 0x10, this);
        e.push_back(low(size)), e.push_back(low(alignment));
        return static_cast<int32_t>(log_result(e));
    }
    void* GetMemoryPool() override { return pointer<void>(log_result(event(HEAP, 0x38, this))); }
    u32 GetMemoryPoolType() override { return log_result(event(HEAP, 0x58, this)); }
};
struct HostFactory : ModuleFactory {
    bool IsModule(const char* p) override { return *p == 'M'; }
    bool IsRenderer(const char* p) override { return *p == 'R'; }
    ModuleResource* CreateModule(InitContext* a, const char* p, EmitterOwner* o, SystemGpuInfo* s, std::string_view n) override {
        Event e = event(FACTORY, 0x18, this);
        for (uint32_t v : {low(a), low(p), low(o), low(s), low(n.data()), low(n.size())}) e.push_back(v);
        return pointer<ModuleResource>(log_result(e));
    }
    RendererModuleResource* CreateRenderer(InitContext* a, const char* p, SystemGpuInfo* s, std::string_view n) override {
        Event e = event(FACTORY, 0x28, this);
        for (uint32_t v : {low(a), low(p), low(s), low(n.data()), low(n.size())}) e.push_back(v);
        return pointer<RendererModuleResource>(log_result(e));
    }
};
struct HostModule : ModuleResource {
    Event args(uint32_t slot, const MaxParticleArgs& a) const {
        Event e = event(MODULE, slot, this);
        words(e, &a, 3);
        e.push_back(a.isRateIgnored);
        return e;
    }
    bool Init(const char* p, ModuleResourceInitInfo& i) override {
        Event e = event(MODULE, 0x2b8, this);
        e.push_back(text(p));
        words(e, &i, 14);
        return log_result(e);
    }
    const ModuleDesc* GetDesc() const override { return field<const ModuleDesc*>(this, 8); }
    AlignedSize GetModuleSize() override { return {table(this, 0), table(this, 1)}; }
    s32 GetListEntryCount() override { return static_cast<s32>(table(this, 2)); }
    bool HasParticleCountChange() const override { return table(this, 3); }
    bool HasMaxParticleCount() const override { return table(this, 4); }
    bool IsRateIgnored() const override { return log_result(event(MODULE, 0x318, this)); }
    s32 CalcMaxParticleCount(const MaxParticleArgs& a) const override { return static_cast<s32>(log_result(args(0x320, a))); }
    s32 ChangeMaxParticleCount(const MaxParticleArgs& a, s32 count) const override {
        Event e = args(0x328, a);
        e.push_back(static_cast<uint32_t>(count));
        return static_cast<s32>(log_result(e));
    }
};
struct HostRenderer : RendererModuleResource {
    bool Init(const char* p, RendererResourceInitInfo& i) override {
        Event e = event(RENDERER, 0x2a0, this);
        e.push_back(text(p));
        words(e, &i, 10);
        return log_result(e);
    }
    AlignedSize GetRendererSize() override { return {table(this, 0), table(this, 1)}; }
    AlignedSize GetGpuMemorySize() override { return {table(this, 5), table(this, 6)}; }
    s32 GetModuleCount() override { return static_cast<s32>(table(this, 3)); }
    s32 GetListEntryCount() override { return static_cast<s32>(table(this, 2)); }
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
void TemporaryBuffer::Release() { g_log.push_back({0x9004, low(this)}); }
const nn::gfx::Shader* FindComputeShader(const EmitterSetOwner& owner, u64 key) {
    return pointer<nn::gfx::Shader>(log_result({0x9005, low(&owner), low(key), low(key >> 32)}));
}
s32 GetComputeGroupSize(const nn::gfx::Shader* p) { return static_cast<s32>(log_result({0x9006, low(p)})); }
s8 FindComputeSlot(const nn::gfx::Shader* p, s32 kind, std::string_view name) {
    return static_cast<s8>(log_result({0x9007, low(p), static_cast<uint32_t>(kind), text(name)}));
}
u64 CalcNameHash(std::string_view name) { return hash64(name); }
AlignedSize CalcRecordMemorySize(const AttributeLayout& layout, const IndexSpan& indices) {
    return {static_cast<u64>(layout.count) * 24 + static_cast<u64>(indices.count) * 8 + (low(indices.pIndices) & 0xff), 0x20};
}
s32 GetMaxInt(const AttributeChannelDesc& desc) { return field<s32>(&desc, 8); }
u64 GetGpuBufferAlignment(const nn::gfx::Device*, u32 usage) { return usage == 0x10 ? 0x100 : 0x40; }
s64 CalcGpuBufferSize(const nn::gfx::Device*, s64 size, s32 copies, u32 usage) {
    const s64 a = usage == 0x10 ? 0x100 : 0x40;
    return ((size + a - 1) & -a) * copies;
}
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
    uint32_t bad = 0, shown = 0, whole = 0;
    const uint64_t host[5] = {vptr_of<HostOwner>(), vptr_of<HostHeap>(), vptr_of<HostFactory>(), vptr_of<HostModule>(), vptr_of<HostRenderer>()};
    std::vector<uint8_t> after(SIZE);
    for (uint32_t c = 0; c < n; c++) {
        g_want.assign(rd32(), {});
        for (Event& e : g_want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        rd(D, SIZE);
        rd(after.data(), SIZE);
        g_log.clear();
        std::vector<std::pair<uintptr_t, uint64_t>> saved;
        for (uintptr_t o = 0; o < SIZE; o += 8) {
            const uint64_t v = field<uint64_t>(D, o);
            if (v < VT || v >= VT + 0x2800 || v % 0x800) continue;
            saved.emplace_back(o, v);
            std::memcpy(D + o, &host[(v - VT) / 0x800], 8);
        }
        const bool ok = reinterpret_cast<HostOwner*>(D)->Init(*reinterpret_cast<EmitterOwnerState*>(D + 0x400),
            *reinterpret_cast<EmitterOwnerInitInfo*>(D + 0x500), {reinterpret_cast<const char*>(D + 0x1bc0), 9});
        whole += ok;
        g_log.push_back({0x9008, ok});
        for (auto [o, v] : saved) std::memcpy(D + o, &v, 8);
        const bool log = g_log == g_want;
        if (log && !std::memcmp(D, after.data(), SIZE)) continue;
        bad++;
        if (shown++ >= 6) continue;
        std::printf("case %u: differs (%s)\n", c, log ? "memory" : "log");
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
    std::printf("set up whole: %u\n", whole);
    libs_compare::summary(n, bad, 0);
    return bad != 0;
}
