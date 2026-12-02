// libs' setup of a particle renderer (vfx_ParticleResource, gfx_StateInfo) against the engine's 0x8128e0c0 run by emu.py.
// The engine runs, besides its setup: the modules and the variations' names (0x81290e30, 0x8087fec0), the arrays (0x8128f580,
// 0x8128f780), the shader slots' names (0x801a28b0, 0x801a2530), the name tables (0x808814e0, 0x8128f940), the values
// (0x8128faf0), the channel ids (0x8128fcf0), the vertex state's size (0x80441ee0) and the default infos.
// Stubs, which log what they get and answer at random: the value finds, the allocator (it fails at times), the module
// factory, the modules' Init, the mesh's functions, the fallback for textures, a shader / texture / mesh by its key, a
// shader's slot, the buffer alignment, and the four states' setup (the driver's: their infos are logged whole).
// Stubs that answer from their input: the name and the owner of the resource, cityhash64 (a short hash), strings.
// libs runs on the case's region in place; the engine objects get the host classes' vtables for the call. Everything is
// compared exactly: the logs, the returned flag and the region.
// Not tested: a texture's name of less than 13 characters and a table without a name that it must have (the engine stops).
// The memory handed out starts as zeros, so a field that must be set to 0 is not checked there.
#include <sys/mman.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_Resource.h"
#include "port/tests/libs_compare.h"

namespace {
using namespace nn::vfx;
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x5000, VT = 0x21000000, RESOURCE_NAME = 0xc00;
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
enum { RESOURCE, ALLOC, FACTORY, MODULE, PRIMITIVE };
Event event(int t, uint32_t slot, const void* self) { return {static_cast<uint32_t>(t) << 12 | slot, low(self)}; }
template <class T>
T field(const void* p, size_t o) { T v; std::memcpy(&v, static_cast<const uint8_t*>(p) + o, sizeof v); return v; }
template <class T>
T* pointer(uint32_t v) { return reinterpret_cast<T*>(static_cast<uintptr_t>(v)); }

struct HostResource : ParticleResource {
    template <class T>
    FindResult find(uint32_t slot, T* ppOut, std::string_view name) {
        Event e = event(RESOURCE, slot, this);
        e.push_back(text(name));
        const size_t i = g_log.size();
        const uint32_t v = i < g_want.size() && g_want[i].size() == 5 ? g_want[i][3] : 0;
        e.push_back(v);
        const uint32_t r = log_result(e);
        if (r == 0) *ppOut = reinterpret_cast<T>(static_cast<uintptr_t>(v));
        return static_cast<FindResult>(r);
    }
    FindResult FindFloat3(const nn::util::Float3** p, std::string_view n) override { return find(0x28, p, n); }
    FindResult FindInt(const s32** p, std::string_view n) override { return find(0x40, p, n); }
    FindResult FindBool(const u8** p, std::string_view n) override { return find(0x48, p, n); }
    std::string_view GetName() const override { return {reinterpret_cast<const char*>(D + RESOURCE_NAME)}; }
    EmitterOwner* GetOwner() const override { return reinterpret_cast<EmitterOwner*>(D + 0x400); }
    // Drawing: not called here
    void Bind(nn::gfx::CommandBuffer*, Renderer*, RenderInfo&) override {}
};
struct HostAllocator : Allocator {
    void* Allocate(u64 size, u64 alignment) override {
        Event e = event(ALLOC, 0x18, this);
        e.push_back(low(size)), e.push_back(low(alignment));
        return pointer<void>(log_result(e));
    }
    bool IsFreeNeeded() override { return log_result(event(ALLOC, 0x60, this)); }
};
struct HostFactory : ModuleFactory {
    bool IsDrawModule(const char* p) override { return *p == 'M'; }
    DrawModuleResource* CreateDrawModule(InitContext* a, const char* p, SystemGpuInfo* s, std::string_view n) override {
        Event e = event(FACTORY, 0x38, this);
        for (uint32_t v : {low(a), low(p), low(s), text(n)}) e.push_back(v);
        return pointer<DrawModuleResource>(log_result(e));
    }
};
struct HostModule : DrawModuleResource {
    bool Init(const char* p, const DrawModuleInitInfo& i) override {
        Event e = event(MODULE, 0x290, this);
        e.push_back(low(p));
        words(e, &i, 10);
        return log_result(e);
    }
};
struct HostPrimitive : Primitive {
    void BindVertexBuffer(nn::gfx::CommandBuffer*, s32, PrimitiveDrawInfo&) const override {}
    void DrawInstanced(nn::gfx::CommandBuffer*, s32, s32, PrimitiveDrawInfo&) const override {}
    s32 GetVertexBufferInfoCount() const override { return static_cast<s32>(log_result(event(PRIMITIVE, 0x18, this))); }
    s32 GetVertexAttributeCount(const nn::gfx::Shader* p) const override {
        Event e = event(PRIMITIVE, 0x20, this);
        e.push_back(low(p));
        return static_cast<s32>(log_result(e));
    }
    void GetVertexInput(nn::gfx::VertexAttributeStateInfo* a, s32 n, nn::gfx::VertexBufferStateInfo* b, s32 m,
                        const nn::gfx::Shader* p) const override {
        Event e = event(PRIMITIVE, 0x70, this);
        for (uint32_t v : {low(a), static_cast<uint32_t>(n), low(b), static_cast<uint32_t>(m), low(p)}) e.push_back(v);
        const size_t i = g_log.size(), size = 7 + 10 * n + 4 * m;
        if (i < g_want.size() && g_want[i].size() == size) {
            std::memcpy(static_cast<void*>(a), &g_want[i][7], 0x28 * n);
            std::memcpy(static_cast<void*>(b), &g_want[i][7 + 10 * n], 0x10 * m);
        }
        words(e, a, 10 * n);
        words(e, b, 4 * m);
        g_log.push_back(e);
    }
};
template <class T>
uint64_t vptr_of() {
    alignas(16) static T obj;
    return field<uint64_t>(&obj, 0);
}
void fallback(const TextureResource** ppOut, u64 id, u64 user) {
    *ppOut = pointer<TextureResource>(log_result({0x9008, low(id), low(id >> 32), low(user)}));
}
Event state(uint32_t kind, const void* p, const void* device) { return {kind, low(p), low(device)}; }
}  // namespace

namespace nn::vfx {
void ParticleResource::Bind(nn::gfx::CommandBuffer*, Renderer*, RenderInfo&) {}
const nn::gfx::Shader* FindDrawShader(const EmitterOwner& o, u64 key) {
    return pointer<nn::gfx::Shader>(log_result({0x9001, low(&o), low(key), low(key >> 32)}));
}
const TextureResource* FindTexture(const EmitterOwner& o, u64 id) {
    return pointer<TextureResource>(log_result({0x9002, low(&o), low(id), low(id >> 32)}));
}
Primitive* FindPrimitive(const EmitterOwner& o, u64 id) {
    return pointer<Primitive>(log_result({0x9003, low(&o), low(id), low(id >> 32)}));
}
s8 FindShaderSlot(const nn::gfx::Shader* p, nn::gfx::ShaderStage stage, s32 kind, std::string_view name) {
    return static_cast<s8>(log_result({0x9000, low(p), static_cast<uint32_t>(stage), static_cast<uint32_t>(kind), text(name)}));
}
u64 GetGpuBufferAlignment(const nn::gfx::Device* p, u32 usage) { return log_result({0x9004, low(p), usage}); }
u64 CalcNameHash(std::string_view name) {
    uint64_t h = name.size();
    for (unsigned char c : name) h = h * 0x100000001b3 ^ c;
    return h;
}
}  // namespace nn::vfx
namespace nn::gfx {
void InitializeState(DepthStencilState* p, const Device* d, const DepthStencilStateInfo& info) {
    Event e = state(0x9005, p, d);
    words(e, &info, 8);
    g_log.push_back(e);
}
void InitializeState(RasterizerState* p, const Device* d, const RasterizerStateInfo& info) {
    Event e = state(0x9006, p, d);
    words(e, &info, 8);
    g_log.push_back(e);
}
void InitializeState(BlendState* p, const Device* d, const BlendStateInfo& info) {
    Event e = state(0x9007, p, d);
    words(e, &info, 6);
    words(e, info.pTargets, 8);
    g_log.push_back(e);
}
void InitializeState(VertexState* p, const Device* d, const VertexStateInfo& info, const Shader* pShader) {
    Event e = state(0x9009, p, d);
    words(e, &info, 6);
    e.push_back(low(pShader));
    g_log.push_back(e);
}
}  // namespace nn::gfx

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(D, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != D) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t bad = 0, shown = 0, whole = 0;
    const uint64_t host[5] = {vptr_of<HostResource>(), vptr_of<HostAllocator>(), vptr_of<HostFactory>(), vptr_of<HostModule>(),
                              vptr_of<HostPrimitive>()};
    std::vector<uint8_t> after(SIZE);
    for (uint32_t c = 0; c < n; c++) {
        g_want.assign(rd32(), {});
        for (Event& e : g_want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        rd(D, SIZE);
        rd(after.data(), SIZE);
        g_log.clear();
        std::vector<std::pair<uintptr_t, uint64_t>> saved;
        for (uintptr_t o = 0; o < 0x1000; o += 8) {
            const uint64_t v = field<uint64_t>(D, o);
            if (v < VT || v >= VT + 0x2800 || v % 0x800) continue;
            saved.emplace_back(o, v);
            std::memcpy(D + o, &host[(v - VT) / 0x800], 8);
        }
        auto& pFallback = reinterpret_cast<InitContext*>(D + 0x300)->pTextureFallback;
        const auto engineFallback = pFallback;
        if (pFallback) pFallback = fallback;
        const bool ok = reinterpret_cast<HostResource*>(D)->Init(*reinterpret_cast<RendererData*>(D + 0x200),
                                                                 *reinterpret_cast<RendererResourceInitInfo*>(D + 0x2c0));
        whole += ok;
        g_log.push_back({0x900a, ok});
        pFallback = engineFallback;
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
