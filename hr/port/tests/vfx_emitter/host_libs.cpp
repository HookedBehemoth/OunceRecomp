// The libs/ variant of host.cpp: compares nn::vfx::EmitterSet::Draw (libs/src/vfx/vfx_System.cpp) and everything below
// it in libs (Emitter::Draw, the renderers' module fan-outs, Renderer::SetupDraw / AfterDraw, ParticleRenderer::Draw /
// DrawQuadInstanced, VolumeRenderer::Draw, MeshPrimitive::DrawInstanced, the System's callback walkers and
// InvokePassDrawCallbacks, nn::gfx::CommandBuffer::Draw / DrawIndexed) with the engine's vfx_draw 0x81270d60 from
// emu.py run with its 'libs' argument (the walkers, vfx_pass_draw_callbacks and the two gfx draws from the image): the
// event log (the NVN draws, the stubbed vfuncs with the info blocks they get, the data region's hash and the method
// info after the call) byte for byte. The data region is mapped at emu.py's address and used in place; each stub takes
// its result from the case's script in call order, like emu.py's stubs.
// Engine objects with vtables get a host vptr for the run, chosen by the engine vtable: the renderers (Vfx2 particle
// 0x84895c20: libs' ParticleRenderer; volume 0x84b3f0a0: libs' VolumeRenderer; base 0x84880738, gsys 0x84b3c820,
// light 0x84b3d148, gsys 0x84b3e778, whose +0x2b8 is a bare ret: libs' Renderer; the stripes and the gsys mesh
// renderer: a logging one), the sub-modules, the renderers' resources and the system lists' callback objects (all
// emu.py's stubs: logging ones), the static mesh 0x848989f8 (libs' MeshPrimitive), the other primitive (logging); the
// per-DrawPass callback words point at logging host functions and the command buffer's +0x00 word at the logging
// backend. The engine's particle sort (stubbed in emu.py) is ParticleRenderer::SortParticles here, logging the same.
// Every replaced word is restored before the data region's hash.
// Degenerate inputs (counted apart, with the reason): a variation outside 0..31 whose neighbour word's bit differs
// from libs' (the engine's renderer +0x300 reads the bit array's word v / 32 at r+0x24: r+0x20 or +0x28 / +0x2c; libs
// tests bit v mod 32 of the word), and a renderer DrawPass of 64 or more (the engine's mask tests read the next word:
// the render info's view pointer, the next per-DrawPass callback's function word).
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_emitter [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <utility>
#include <vector>

#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_System.h"

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x100000;
// emu.py's engine vtables and stub addresses
constexpr uint64_t kVtBase = 0x84880738, kVtParticle = 0x84895c20, kVtGsysA = 0x84b3c820, kVtLight = 0x84b3d148,
                   kVtGsysB = 0x84b3e778, kVtVolume = 0x84b3f0a0, kVtMesh = 0x848989f8;
constexpr uint64_t kPassDraw0 = 0x30000700, kPassDraw1 = 0x30000708;
constexpr uint32_t kCallbackLists[12] = {0xc58, 0xc70, 0xc88, 0xca0, 0xcb8, 0xce8, 0xd00, 0xdd8, 0xdf0, 0xe08, 0xe20,
                                         0x9a0};

enum Ev : uint32_t {
    E_ESET_CHECK = 1, E_ESET_BEGIN, E_ESET_END, E_EM_CHECK, E_EM_BEGIN, E_EM_END, E_R_PREPARE, E_R_CHECK, E_R_CHECK_CMD,
    E_R_BIND, E_R_POST, E_PASS_BIND, E_PASS_DRAW, E_SORT, E_ARRAYS, E_ELEMENTS, E_R_DRAW, E_M340, E_M348, E_M350, E_M360,
    E_M368, E_M370, E_M378, E_RES_READY, E_RES_BIND, E_PRIM_DRAW, E_FINAL, E_R_BIND_PASS
};

std::vector<uint32_t> g_script;
size_t g_pos;
std::vector<uint8_t> g_log;
uint64_t g_prims[3];
bool g_passOutside;   // a DrawPass of 64 or more reached the draw (a prepare callback's rewrite)

uint32_t nxt() { return g_script[g_pos++ % g_script.size()]; }
bool rbool(uint32_t v) { return v % 5 != 0; }
uint64_t A(const void* p) { return (uint64_t)(uintptr_t)p; }
uint64_t Q(uint64_t a) {
    uint64_t v;
    std::memcpy(&v, reinterpret_cast<const void*>(a), 8);
    return v;
}
int32_t S32(uint64_t a) {
    int32_t v;
    std::memcpy(&v, reinterpret_cast<const void*>(a), 4);
    return v;
}
uint32_t U32(uint64_t a) { return (uint32_t)S32(a); }
void setq(uint64_t a, uint64_t v) { std::memcpy(reinterpret_cast<void*>(a), &v, 8); }
uint64_t w(int64_t v) { return (uint32_t)v; }

void put(const void* p, size_t n) {
    const uint8_t* b = static_cast<const uint8_t*>(p);
    g_log.insert(g_log.end(), b, b + n);
}
std::vector<uint8_t> blob(const void* p, size_t n, std::initializer_list<std::pair<size_t, size_t>> zero = {}) {
    std::vector<uint8_t> b(static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + n);
    for (auto [o, k] : zero) std::memset(b.data() + o, 0, k);
    return b;
}
// The masked words are never stored by the engine (stack residue): ri+0xc4 (vfx_emitter_draw 0x81261320, sp+0xc4),
// ei+0x64 / +0x7c (vfx_draw 0x81270d40, x29-0x1c / x29-0x4), emi+0x8c / +0xa4 (0x81270d40, sp+0x8c / sp+0xa4), the
// callbacks' block +0x74 (0x812adae0 / 0x812ae1e0), the primitive draw info +0x14 (0x81291e00).
std::vector<uint8_t> ri_blob(const void* ri) { return blob(ri, 0xd0, {{0xc4, 4}}); }
std::vector<uint8_t> ei_blob(const void* ei) { return blob(ei, 0x80, {{0x64, 4}, {0x7c, 4}}); }
std::vector<uint8_t> emi_blob(const void* e) { return blob(e, 0xb0, {{0x8c, 4}, {0xa4, 4}}); }
std::vector<uint8_t> args_blob(const void* a) { return blob(a, 0x8c, {{0x74, 4}}); }

void ev(uint32_t id, std::initializer_list<uint64_t> args, const std::vector<uint8_t>& b = {}) {
    const uint32_t n = (uint32_t)args.size();
    put(&id, 4);
    put(&n, 4);
    for (uint64_t a : args) put(&a, 8);
    const uint32_t bl = (uint32_t)b.size();
    put(&bl, 4);
    if (bl) put(b.data(), bl);
}

/// emu.py's dhash
uint64_t dhash(const uint8_t* p, size_t n) {
    uint64_t h = 0;
    for (size_t i = 0; i * 8 < n; ++i) {
        uint64_t x = 0;
        std::memcpy(&x, p + 8 * i, n - 8 * i < 8 ? n - 8 * i : 8);
        h += (x ^ (i * 0x9e3779b97f4a7c15ull)) * 0xff51afd7ed558ccdull;
    }
    return h;
}

[[noreturn]] void unexpected(const char* what) {
    std::printf("unexpected call %s\n", what);
    std::exit(2);
}

// The NVN draws as emu.py logs them in their proc slots (NVN argument order); nothing else is reached
class Backend final : public nn::gfx::CommandBufferBackend {
public:
    void DrawArraysInstanced(void* p, u32 prim, s32 first, s32 count, s32 instances, s32 baseInstance) override {
        ev(E_ARRAYS, {A(p), prim, w(first), w(count), w(baseInstance), w(instances)});
    }
    void DrawElementsInstanced(void* p, u32 prim, u32 type, u64 address, s32 count, s32 baseVertex, s32 instances,
                               s32 baseInstance) override {
        ev(E_ELEMENTS, {A(p), prim, type, w(count), address, w(baseVertex), w(baseInstance), w(instances)});
    }
    void BindBlendState(void*, const nn::gfx::BlendTargetState*) override { unexpected("BindBlendState"); }
    void BindChannelMaskState(void*, const void*) override { unexpected("BindChannelMaskState"); }
    void BindColorState(void*, const void*) override { unexpected("BindColorState"); }
    void SetBlendColor(void*, const f32*) override { unexpected("SetBlendColor"); }
    void BindDepthStencilState(void*, const void*) override { unexpected("BindDepthStencilState"); }
    void SetStencilValueMask(void*, u32, u32) override { unexpected("SetStencilValueMask"); }
    void SetStencilMask(void*, u32, u32) override { unexpected("SetStencilMask"); }
    void SetStencilRef(void*, u32, u32) override { unexpected("SetStencilRef"); }
    void SetDepthBounds(void*, bool, f32, f32) override { unexpected("SetDepthBounds"); }
    void BindPolygonState(void*, const void*) override { unexpected("BindPolygonState"); }
    void SetPolygonOffsetClamp(void*, f32, f32, f32) override { unexpected("SetPolygonOffsetClamp"); }
    void BindMultisampleState(void*, const void*) override { unexpected("BindMultisampleState"); }
    void SetSampleMask(void*, u32) override { unexpected("SetSampleMask"); }
    void SetDepthClamp(void*, bool) override { unexpected("SetDepthClamp"); }
    void SetRasterizerDiscard(void*, bool) override { unexpected("SetRasterizerDiscard"); }
    void SetConservativeRasterEnable(void*, bool) override { unexpected("SetConservativeRasterEnable"); }
    void BindProgram(void*, const void*, u32) override { unexpected("BindProgram"); }
    void BindVertexAttribState(void*, s32, const void*) override { unexpected("BindVertexAttribState"); }
    void BindVertexStreamState(void*, s32, const void*) override { unexpected("BindVertexStreamState"); }
    void BindVertexBuffer(void*, s32, u64, usize) override { unexpected("BindVertexBuffer"); }
    void BindUniformBuffer(void*, u32, s32, u64, usize) override { unexpected("BindUniformBuffer"); }
    void BindStorageBuffer(void*, u32, s32, u64, usize) override { unexpected("BindStorageBuffer"); }
    u64 GetTextureHandle(void*, u32, u32) override { unexpected("GetTextureHandle"); }
    void BindTexture(void*, u32, s32, u64) override { unexpected("BindTexture"); }
};

// emu.py's stubs for the sub-modules' +0x340..+0x378
class StubModule final : public nn::vfx::Module {
public:
    void OnPrepare(nn::vfx::Renderer* r, nn::vfx::RenderInfo& info) override {
        ev(E_M340, {A(this), A(r)}, ri_blob(&info));
    }
    bool OnCheck(nn::vfx::Renderer* r, nn::vfx::RenderInfo& info) override {
        ev(E_M348, {A(this), A(r)}, ri_blob(&info));
        return rbool(nxt());
    }
    bool OnCheckCommand(nn::gfx::CommandBuffer* pCmd, nn::vfx::Renderer* r, nn::vfx::RenderInfo& info) override {
        ev(E_M350, {A(this), A(pCmd), A(r)}, ri_blob(&info));
        return rbool(nxt());
    }
    void OnProgramBind(nn::gfx::CommandBuffer*, nn::vfx::Renderer*, const nn::gfx::Shader*,
                       nn::vfx::RenderInfo&) override {
        unexpected("Module::OnProgramBind");
    }
    void OnDrawSetup(nn::gfx::CommandBuffer* pCmd, nn::vfx::Renderer* r, nn::vfx::RenderInfo& info) override {
        ev(E_M360, {A(this), A(pCmd), A(r)}, ri_blob(&info));
    }
    void OnAfterDraw(nn::gfx::CommandBuffer* pCmd, nn::vfx::Renderer* r, nn::vfx::RenderInfo& info) override {
        ev(E_M368, {A(this), A(pCmd), A(r)}, ri_blob(&info));
    }
    nn::vfx::Primitive* GetPrimitiveOverride(nn::vfx::RenderInfo& info) override {
        ev(E_M370, {A(this)}, ri_blob(&info));
        const uint32_t v = nxt() % 4;
        return (v == 1 || v == 2) ? reinterpret_cast<nn::vfx::Primitive*>(g_prims[v]) : nullptr;
    }
    s32 ModifyInstanceCount(s32 count, nn::vfx::RenderInfo& info) override {
        ev(E_M378, {A(this), w(count)}, ri_blob(&info));
        return (s32)(nxt() % 9) - 1;
    }
};

// emu.py's stubs for the resource's +0x320 (ready) and +0x358 (the bind: writes the render info's bind cache words)
class StubResource final : public nn::vfx::RendererResource {
public:
    bool IsReady() const override {
        ev(E_RES_READY, {A(this)});
        return rbool(nxt());
    }
    void Bind(nn::gfx::CommandBuffer* pCmd, nn::vfx::Renderer* r, nn::vfx::RenderInfo& info) override {
        ev(E_RES_BIND, {A(this), A(pCmd), A(r)}, ri_blob(&info));
        const uint64_t a = nxt(), b = nxt();
        info.cache.viewHash = a | (b << 32);
        info.cache.viewSlot0 = nxt();
    }
};

// emu.py's stub for the other primitive's +0x80
class StubPrimitive final : public nn::vfx::Primitive {
public:
    void BindVertexBuffer(nn::gfx::CommandBuffer*, s32, nn::vfx::PrimitiveDrawInfo&) const override {
        unexpected("Primitive::BindVertexBuffer");
    }
    void DrawInstanced(nn::gfx::CommandBuffer* pCmd, s32 instances, s32 baseInstance,
                       nn::vfx::PrimitiveDrawInfo& info) const override {
        ev(E_PRIM_DRAW, {A(this), A(pCmd), w(instances), w(baseInstance)}, blob(&info, 0x2c, {{0x14, 4}}));
    }
};

// emu.py's stubs for the callback objects' slots +0xf8..+0x1a8
class StubCallback final : public nn::vfx::CallbackObject {
public:
    bool OnEmitterSetCheck(nn::vfx::EmitterSet* e, nn::vfx::EmitterSetInfo& info) override {
        ev(E_ESET_CHECK, {A(this), A(e)}, ei_blob(&info));
        return rbool(nxt());
    }
    bool OnEmitterCheck(nn::vfx::Emitter* e, nn::vfx::EmitterInfo& info) override {
        ev(E_EM_CHECK, {A(this), A(e)}, emi_blob(&info));
        return rbool(nxt());
    }
    void OnRendererPrepare(nn::vfx::Renderer* r, nn::vfx::RenderInfo& info) override {
        const uint32_t v = nxt();
        ev(E_R_PREPARE, {A(this), A(r)}, ri_blob(&info));
        if (v % 4 == 0) {
            info.rendererPass = (s32)((v >> 8) % 70) - 3;
            if (info.rendererPass >= 64) g_passOutside = true;
        }
    }
    bool OnRendererCheck(nn::vfx::Renderer* r, nn::vfx::RenderInfo& info) override {
        ev(E_R_CHECK, {A(this), A(r)}, ri_blob(&info));
        return rbool(nxt());
    }
    bool OnRendererCheckCommand(nn::gfx::CommandBuffer* pCmd, nn::vfx::Renderer* r, nn::vfx::RenderInfo& info) override {
        ev(E_R_CHECK_CMD, {A(this), A(pCmd), A(r)}, ri_blob(&info));
        return rbool(nxt());
    }
    void OnProgramBind(nn::gfx::CommandBuffer*, nn::vfx::Renderer*, const nn::gfx::Shader*,
                       nn::vfx::RenderInfo&) override {
        unexpected("CallbackObject::OnProgramBind");
    }
    void OnProgramBindArgs(nn::gfx::CommandBuffer*, nn::vfx::Renderer*, const nn::gfx::Shader*,
                           nn::vfx::CallbackDrawArgs&) override {
        unexpected("CallbackObject::OnProgramBindArgs");
    }
    void OnRendererBind(nn::gfx::CommandBuffer* pCmd, nn::vfx::Renderer* r, nn::vfx::RenderInfo& info) override {
        ev(E_R_BIND, {A(this), A(pCmd), A(r)}, ri_blob(&info));
    }
    void OnRendererBindPass(nn::gfx::CommandBuffer* pCmd, nn::vfx::Renderer* r, s32 pass, u64 bits,
                            nn::vfx::CallbackDrawArgs& args) override {
        ev(E_R_BIND_PASS, {A(this), A(pCmd), A(r), w(pass), bits}, args_blob(&args));
    }
    void OnPassBind(nn::gfx::CommandBuffer* pCmd, nn::vfx::Renderer* r, s32 pass, u64 bits,
                    nn::vfx::CallbackDrawArgs& args) override {
        ev(E_PASS_BIND, {A(this), A(pCmd), A(r), w(pass), bits}, args_blob(&args));
    }
    void OnRendererPost(nn::gfx::CommandBuffer* pCmd, nn::vfx::Renderer* r, nn::vfx::RenderInfo& info) override {
        ev(E_R_POST, {A(this), A(pCmd), A(r)}, ri_blob(&info));
    }
    bool OnComputeCheck(nn::gfx::CommandBuffer*, nn::vfx::Emitter*, nn::vfx::ComputeInfo&) override {
        unexpected("CallbackObject::OnComputeCheck");
    }
    void OnComputeBind(nn::gfx::CommandBuffer*, nn::vfx::Emitter*, nn::vfx::ComputeInfo&) override {
        unexpected("CallbackObject::OnComputeBind");
    }
    void OnComputePost(nn::gfx::CommandBuffer*, nn::vfx::Emitter*, nn::vfx::ComputeInfo&) override {
        unexpected("CallbackObject::OnComputePost");
    }
    void OnEmitterSetBegin(nn::gfx::CommandBuffer* pCmd, nn::vfx::EmitterSet* e, nn::vfx::EmitterSetInfo& info) override {
        ev(E_ESET_BEGIN, {A(this), A(pCmd), A(e)}, ei_blob(&info));
    }
    void OnEmitterSetEnd(nn::gfx::CommandBuffer* pCmd, nn::vfx::EmitterSet* e, nn::vfx::EmitterSetInfo& info) override {
        ev(E_ESET_END, {A(this), A(pCmd), A(e)}, ei_blob(&info));
    }
    void OnEmitterBegin(nn::gfx::CommandBuffer* pCmd, nn::vfx::Emitter* e, nn::vfx::EmitterInfo& info) override {
        ev(E_EM_BEGIN, {A(this), A(pCmd), A(e)}, emi_blob(&info));
    }
    void OnEmitterEnd(nn::gfx::CommandBuffer* pCmd, nn::vfx::Emitter* e, nn::vfx::EmitterInfo& info) override {
        ev(E_EM_END, {A(this), A(pCmd), A(e)}, emi_blob(&info));
    }
    void OnComputeBegin(nn::gfx::CommandBuffer*, nn::vfx::Emitter*, nn::vfx::ComputeInfo&) override {
        unexpected("CallbackObject::OnComputeBegin");
    }
    void OnComputeEnd(nn::gfx::CommandBuffer*, nn::vfx::Emitter*, nn::vfx::ComputeInfo&) override {
        unexpected("CallbackObject::OnComputeEnd");
    }
};

// The renderer types: libs' ParticleRenderer and VolumeRenderer, libs' Renderer for the types whose +0x2b8 is a bare
// ret, and emu.py's stub (the stripes' and the gsys mesh renderer's +0x2b8) for the rest
class HostParticleRenderer final : public nn::vfx::ParticleRenderer {};
class HostVolumeRenderer final : public nn::vfx::VolumeRenderer {};
class HostBaseRenderer final : public nn::vfx::Renderer {};
class StubRenderer final : public nn::vfx::Renderer {
public:
    void Draw(nn::gfx::CommandBuffer* pCmd, nn::vfx::RenderInfo& info) override {
        ev(E_R_DRAW, {A(this), A(pCmd)}, ri_blob(&info));
    }
};

// emu.py's per-DrawPass callback stubs (the function's index first)
void PassDraw(uint64_t k, nn::gfx::CommandBuffer* pCmd, nn::vfx::PassDrawArgs& args) {
    ev(E_PASS_DRAW, {k, A(pCmd)}, blob(&args, 0x30));
}
void PassDraw0(nn::gfx::CommandBuffer* pCmd, nn::vfx::PassDrawArgs& args) { PassDraw(0, pCmd, args); }
void PassDraw1(nn::gfx::CommandBuffer* pCmd, nn::vfx::PassDrawArgs& args) { PassDraw(1, pCmd, args); }

template <class T> uint64_t vptr_of() {
    alignas(16) static T obj;
    uint64_t v;
    std::memcpy(&v, &obj, 8);
    return v;
}

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }

/// The replaced words of one case, restored after the run
struct Patches {
    std::vector<std::pair<uint64_t, uint64_t>> saved;
    void set(uint64_t a, uint64_t v) {
        for (const auto& s : saved)
            if (s.first == a) return;
        saved.push_back({a, Q(a)});
        setq(a, v);
    }
    void restore() {
        for (auto it = saved.rbegin(); it != saved.rend(); ++it) setq(it->first, it->second);
        saved.clear();
    }
};

struct Event {
    uint32_t id;
    std::vector<uint64_t> args;
    std::vector<uint8_t> blob;
};
std::vector<Event> parse(const std::vector<uint8_t>& b) {
    std::vector<Event> out;
    size_t o = 0;
    auto r32 = [&](uint32_t& v) { std::memcpy(&v, b.data() + o, 4); o += 4; };
    while (o + 8 <= b.size()) {
        Event e;
        uint32_t n, bl;
        r32(e.id);
        r32(n);
        e.args.resize(n);
        std::memcpy(e.args.data(), b.data() + o, 8 * n);
        o += 8 * n;
        r32(bl);
        e.blob.assign(b.begin() + o, b.begin() + o + bl);
        o += bl;
        out.push_back(std::move(e));
    }
    return out;
}
void show(const char* who, size_t i, const std::vector<Event>& v) {
    std::printf("case   %s %zu:", who, i);
    if (i < v.size()) {
        std::printf(" id %u", v[i].id);
        for (uint64_t a : v[i].args) std::printf(" %llx", (unsigned long long)a);
        if (!v[i].blob.empty()) std::printf(" (blob %zu bytes)", v[i].blob.size());
    }
    std::printf("\n");
}

/// The engine's renderer +0x300 (f_82bea440: word (v < 0 ? v + 31 : v) >> 5 of the bit array at r+0x24) against
/// libs' Renderer::HasVariation (bit v mod 32 of that word): true when they disagree
bool VariationKnifeEdge(uint64_t r, int32_t v) {
    const int32_t q = v < 0 ? v + 0x1f : v;
    const uint32_t engine = (U32(r + 0x24 + (int64_t)(q >> 5) * 4) >> ((uint32_t)v & 31)) & 1;
    const uint32_t libs = (U32(r + 0x24) >> ((uint32_t)v & 31)) & 1;
    return engine != libs;
}

}  // namespace

// The engine's particle sort f_81291800 (r, runs, &count, ri) as emu.py's stub: the count and the entries' indices
void nn::vfx::ParticleRenderer::SortParticles(SortRuns& runs, s32* pOutCount, RenderInfo& info, SortCaller) {
    std::vector<uint8_t> b = blob(&runs, 0x12), c = ri_blob(&info);
    b.insert(b.end(), c.begin(), c.end());
    ev(E_SORT, {A(this)}, b);
    const int32_t n = (int32_t)(nxt() % 6);
    for (int32_t i = 0; i < n; ++i) {
        const uint32_t e[2] = {0x11111111u, nxt() % 50};
        std::memcpy(runs.pBuffer + 8 * i, e, 8);
    }
    *pOutCount = n;
}

// The buffer binds below the particle resource's bind (not reached: the resources are emu.py's stubs)
void* nn::gfx::detail::MapBufferHandle(void*) { unexpected("MapBufferHandle"); }
void nn::gfx::detail::FlushBufferHandle(void*, isize, usize) { unexpected("FlushBufferHandle"); }

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    void* m = mmap(reinterpret_cast<void*>(kData), kDataSize, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (m != reinterpret_cast<void*>(kData)) { std::perror("mmap"); return 2; }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n;
    if (!rd(f, n)) return 2;
    Backend backend;
    const uint64_t vtModule = vptr_of<StubModule>(), vtResource = vptr_of<StubResource>(),
                   vtCallback = vptr_of<StubCallback>(), vtMesh = vptr_of<nn::vfx::MeshPrimitive>(),
                   vtPrim = vptr_of<StubPrimitive>(), vtParticle = vptr_of<HostParticleRenderer>(),
                   vtVolume = vptr_of<HostVolumeRenderer>(), vtBase = vptr_of<HostBaseRenderer>(),
                   vtStub = vptr_of<StubRenderer>();
    uint64_t used = kDataSize;
    uint32_t bad = 0, knife = 0, knifeSame = 0;
    std::vector<uint8_t> want;
    Patches patches;
    for (uint32_t c = 0; c < n; ++c) {
        std::memset(m, 0, used);
        used = 0;
        uint32_t chunks;
        if (!rd(f, chunks)) return 2;
        for (uint32_t i = 0; i < chunks; ++i) {
            uint64_t a;
            uint32_t len;
            if (!rd(f, a) || !rd(f, len) || a < kData || a + len > kData + kDataSize) return 2;
            if (std::fread(reinterpret_cast<void*>(a), 1, len, f) != len) return 2;
            if (a + len - kData > used) used = a + len - kData;
        }
        uint64_t p[8];
        for (uint64_t& v : p)
            if (!rd(f, v)) return 2;
        uint32_t sl;
        if (!rd(f, sl)) return 2;
        g_script.resize(sl);
        if (std::fread(g_script.data(), 4, sl, f) != sl) return 2;
        uint32_t ll;
        if (!rd(f, ll)) return 2;
        want.resize(ll);
        if (std::fread(want.data(), 1, ll, f) != ll) return 2;
        g_pos = 0;
        g_log.clear();
        g_prims[0] = 0;
        g_prims[1] = p[6];
        g_prims[2] = p[7];
        g_passOutside = false;

        // the host vptrs: the system lists' callback objects and per-DrawPass functions, the emitters' renderers with
        // their modules and resources, the primitives, the command buffer's backend
        const uint64_t mi = p[4], sys = Q(mi + 0x30);
        const int32_t variation = S32(mi + 0x40);
        bool knifeEdge = false;
        for (uint32_t lo : kCallbackLists) {
            const uint64_t items = Q(sys + lo);
            for (int32_t i = 0; i < S32(sys + lo + 8); ++i) patches.set(Q(items + 8 * i), vtCallback);
        }
        for (int e = 0; e < 0x40; ++e) {
            const uint64_t fn = Q(sys + 0x80 + 16 * e);
            if (fn == kPassDraw0) patches.set(sys + 0x80 + 16 * e, A(reinterpret_cast<void*>(&PassDraw0)));
            if (fn == kPassDraw1) patches.set(sys + 0x80 + 16 * e, A(reinterpret_cast<void*>(&PassDraw1)));
        }
        const uint64_t emitters = Q(p[0] + 0xf0);
        for (int32_t i = 0; i < S32(p[0] + 0x20); ++i) {
            const uint64_t em = Q(emitters + 8 * i);
            if (!em) break;
            const uint64_t renderers = Q(em + 0x50);
            for (int32_t k = 0; k < S32(em + 0x58); ++k) {
                const uint64_t r = Q(renderers + 8 * k);
                const uint64_t vt = Q(r);
                patches.set(r, vt == kVtParticle ? vtParticle
                               : vt == kVtVolume ? vtVolume
                               : (vt == kVtBase || vt == kVtGsysA || vt == kVtLight || vt == kVtGsysB) ? vtBase
                                                                                                       : vtStub);
                for (int j = 0; j < 8; ++j) patches.set(Q(Q(r + 0x30) + 8 * j), vtModule);
                if (Q(r + 0x190)) patches.set(Q(r + 0x190), vtResource);
                if (S32(r + 0x10) >= 64) knifeEdge = true;
                if (VariationKnifeEdge(r, variation)) knifeEdge = true;
            }
        }
        for (int i = 1; i <= 2; ++i) patches.set(g_prims[i], Q(g_prims[i]) == kVtMesh ? vtMesh : vtPrim);
        patches.set(p[1] + 0x10, A(&backend));

        reinterpret_cast<nn::vfx::EmitterSet*>(p[0])->Draw(reinterpret_cast<nn::gfx::CommandBuffer*>(p[1]),
                                                           (s32)p[2], p[3], *reinterpret_cast<nn::vfx::MethodInfo*>(mi),
                                                           (s32)p[5]);
        patches.restore();
        ev(E_FINAL, {dhash(static_cast<const uint8_t*>(m), used)}, blob(reinterpret_cast<void*>(mi), 0x98));
        knifeEdge = knifeEdge || g_passOutside;
        if (knifeEdge) {
            ++knife;
            if (g_log == want) ++knifeSame;
            continue;
        }
        if (g_log != want) {
            if (bad < 8) {
                const auto got = parse(g_log), exp = parse(want);
                size_t i = 0;
                while (i < got.size() && i < exp.size() && got[i].id == exp[i].id && got[i].args == exp[i].args &&
                       got[i].blob == exp[i].blob)
                    ++i;
                std::printf("case %u: event %zu differs (libs %zu events, engine %zu)\n", c, i, got.size(), exp.size());
                show("libs  ", i, got);
                show("engine", i, exp);
                if (i < got.size() && i < exp.size() && got[i].blob != exp[i].blob) {
                    size_t k = 0;
                    while (k < got[i].blob.size() && k < exp[i].blob.size() && got[i].blob[k] == exp[i].blob[k]) ++k;
                    std::printf("case   blob differs at byte %zx\n", k);
                }
            }
            ++bad;
        }
    }
    std::printf("degenerate (a variation outside 0..31 whose neighbour bit differs from libs', or a DrawPass >= 64: the "
                "engine's bit tests read the neighbouring word): %u, of them %u equal anyway\n",
                knife, knifeSame);
    std::printf("%u cases, %u differ\n", n - knife, bad);
    return bad != 0;
}
