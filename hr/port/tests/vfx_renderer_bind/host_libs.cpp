// The libs/ variant of host.cpp: compares nn::vfx::BindParticleResource (libs/src/vfx/vfx_Renderer.cpp) and
// everything below it in libs (BindRendererProgram with the renderer's ProgramBind modules and System::InvokeProgramBind,
// BindViewBlock / TemporaryBuffer::UploadBlock, BindRenderState, BindSystemTextures, the eset / emitter buffer binds,
// BindResourceTextures, Renderer::FindPrimitiveOverride, MeshPrimitive::BindVertexBuffer, nn::gfx::CommandBuffer) with
// the engine's vfx_particle_renderer_draw 0x812902e0 from emu.py: the event log (every NVN call with its arguments, the
// vfuncs of the objects libs does not implement with the blocks they get, the data region's hash and the render info
// after the call) byte for byte. The data region is mapped at emu.py's address and used in place; each stub takes
// its result and its mutation from the case's script in call order, like emu.py's stubs.
// Engine objects with vtables get a host vptr for the run, chosen by the engine vtable: the sub-modules (their
// +0x358 / +0x370 are emu.py's stubs) a logging nn::vfx::Module; the program-bind list's callback objects: the gsys
// object (vtable 0x84b3ffb8, whose +0x120 / +0x128 are the engine's empty defaults) libs' default CallbackObject, any
// other a logging one; the static mesh (vtable 0x848989f8, +0x78 f_812aaa90) libs' MeshPrimitive, any other
// primitive a logging one. The systems' texture bind callbacks (+0x950 / +0x958, emu.py's stubs) point at logging host
// functions and the command buffer's +0x10 word (the host backend's place) at the logging backend. Every replaced word is restored before the
// data region's hash. The resource and renderer vtables are not read by libs (BindParticleResource and the module
// fan-outs are direct calls) and stay as they are.
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_renderer_bind [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <utility>
#include <vector>

#include "nn/gfx/gfx_Buffer.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_System.h"

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x100000;
// emu.py's engine vtables and stub addresses
constexpr uint64_t kGsysVtable = 0x84b3ffb8, kMeshVtable = 0x848989f8;
constexpr uint64_t kTexCbA = 0x30002000, kTexCbB = 0x30002008;

enum Ev : uint32_t {
    E_PROGRAM = 1, E_UBO, E_SSBO, E_BLEND, E_CHANNEL, E_COLOR, E_BLEND_COLOR, E_DS, E_SVMASK, E_SMASK, E_SREF, E_DBOUNDS,
    E_POLY, E_OFFSET, E_MS, E_SAMPLE, E_DCLAMP, E_DISCARD, E_CONSERV, E_HANDLE, E_TEXTURE, E_ATTRIB, E_STREAM, E_VBUF,
    E_MAP, E_FLUSH, E_M358, E_CB120, E_CB128, E_TEXCB, E_PRIM78, E_M370, E_FINAL
};

std::vector<uint32_t> g_script;
size_t g_pos;
std::vector<uint8_t> g_log;
std::vector<uint64_t> g_muts;
uint64_t g_prims[3], g_sys[2], g_ri, g_map;

uint32_t nxt() { return g_script[g_pos++ % g_script.size()]; }
uint64_t A(const void* p) { return (uint64_t)(uintptr_t)p; }
uint64_t Q(uint64_t a) {
    uint64_t v;
    std::memcpy(&v, reinterpret_cast<const void*>(a), 8);
    return v;
}
void setq(uint64_t a, uint64_t v) { std::memcpy(reinterpret_cast<void*>(a), &v, 8); }
uint64_t fb(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}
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
// ri+0xc4 is never stored by the engine (vfx_emitter_draw 0x81261320 sp+0xc4: stack residue), so masked
std::vector<uint8_t> ri_blob(const void* ri) { return blob(ri, 0xd0, {{0xc4, 4}}); }
void ev(uint32_t id, std::initializer_list<uint64_t> args, const std::vector<uint8_t>& b = {}) {
    const uint32_t n = (uint32_t)args.size();
    put(&id, 4);
    put(&n, 4);
    for (uint64_t a : args) put(&a, 8);
    const uint32_t bl = (uint32_t)b.size();
    put(&bl, 4);
    if (bl) put(b.data(), bl);
}

/// emu.py's mutate(): 1 in 3 rewrites a mutable qword or swaps [ri+0x38] between the two systems
void mutate() {
    static const uint64_t kVals[8] = {~0ull, 0, 1, 2, 0xffffffffull, 0x1ffffffffull, 0xffffffff00000000ull,
                                      0x200000003ull};
    const uint32_t v = nxt();
    if (v % 3) return;
    const size_t k = (v >> 2) % (g_muts.size() + 1);
    if (k == g_muts.size()) {
        setq(g_ri + 0x38, Q(g_ri + 0x38) == g_sys[0] ? g_sys[1] : g_sys[0]);
        return;
    }
    const uint32_t u = nxt();
    uint64_t val;
    if (u & 0x100) {
        val = kVals[u % 8];
    } else {
        const uint64_t lo = nxt();
        val = lo | ((uint64_t)nxt() << 32);
    }
    setq(g_muts[k], val);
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

class Backend final : public nn::gfx::CommandBufferBackend {
public:
    void BindProgram(void* p, const void* program, u32 bits) override { ev(E_PROGRAM, {A(p), A(program), bits}); }
    void BindUniformBuffer(void* p, u32 stage, s32 slot, u64 address, usize size) override {
        ev(E_UBO, {A(p), stage, w(slot), address, size});
    }
    void BindStorageBuffer(void* p, u32 stage, s32 slot, u64 address, usize size) override {
        ev(E_SSBO, {A(p), stage, w(slot), address, size});
    }
    void BindBlendState(void* p, const nn::gfx::BlendTargetState* s) override { ev(E_BLEND, {A(p), A(s)}); }
    void BindChannelMaskState(void* p, const void* s) override { ev(E_CHANNEL, {A(p), A(s)}); }
    void BindColorState(void* p, const void* s) override { ev(E_COLOR, {A(p), A(s)}); }
    void SetBlendColor(void* p, const f32* rgba) override { ev(E_BLEND_COLOR, {A(p), A(rgba)}, blob(rgba, 16)); }
    void BindDepthStencilState(void* p, const void* s) override { ev(E_DS, {A(p), A(s)}); }
    void SetStencilValueMask(void* p, u32 faces, u32 m) override { ev(E_SVMASK, {A(p), faces, m}); }
    void SetStencilMask(void* p, u32 faces, u32 m) override { ev(E_SMASK, {A(p), faces, m}); }
    void SetStencilRef(void* p, u32 faces, u32 r) override { ev(E_SREF, {A(p), faces, r}); }
    void SetDepthBounds(void* p, bool on, f32 n, f32 f) override { ev(E_DBOUNDS, {A(p), (uint64_t)on, fb(n), fb(f)}); }
    void BindPolygonState(void* p, const void* s) override { ev(E_POLY, {A(p), A(s)}); }
    void SetPolygonOffsetClamp(void* p, f32 factor, f32 units, f32 clamp) override {
        ev(E_OFFSET, {A(p), fb(factor), fb(units), fb(clamp)});
    }
    void BindMultisampleState(void* p, const void* s) override { ev(E_MS, {A(p), A(s)}); }
    void SetSampleMask(void* p, u32 m) override { ev(E_SAMPLE, {A(p), m}); }
    void SetDepthClamp(void* p, bool on) override { ev(E_DCLAMP, {A(p), (uint64_t)on}); }
    void SetRasterizerDiscard(void* p, bool on) override { ev(E_DISCARD, {A(p), (uint64_t)on}); }
    void SetConservativeRasterEnable(void* p, bool on) override { ev(E_CONSERV, {A(p), (uint64_t)on}); }
    // the command buffer's device word [cmd+8] holds the NVN device (nvnDeviceGetTextureHandle's first argument)
    u64 GetTextureHandle(void* pDevice, u32 texture, u32 sampler) override {
        ev(E_HANDLE, {Q(A(pDevice)), texture, sampler});
        const uint64_t lo = nxt();
        const uint64_t h = lo | ((uint64_t)nxt() << 32);
        mutate();
        return h;
    }
    void BindTexture(void* p, u32 stage, s32 slot, u64 handle) override { ev(E_TEXTURE, {A(p), stage, w(slot), handle}); }
    void BindVertexAttribState(void* p, s32 n, const void* s) override { ev(E_ATTRIB, {A(p), w(n), A(s)}); }
    void BindVertexStreamState(void* p, s32 n, const void* s) override { ev(E_STREAM, {A(p), w(n), A(s)}); }
    void BindVertexBuffer(void* p, s32 index, u64 address, usize size) override {
        ev(E_VBUF, {A(p), w(index), address, size});
    }
    void DrawElementsInstanced(void*, u32, u32, u64, s32, s32, s32, s32) override { unexpected("DrawElementsInstanced"); }

private:
    [[noreturn]] static void unexpected(const char* what) {
        std::printf("unexpected backend call %s\n", what);
        std::exit(2);
    }
};

// emu.py's stubs for the sub-modules' +0x358 (OnProgramBind) and +0x370 (GetPrimitiveOverride)
class StubModule final : public nn::vfx::Module {
public:
    void OnProgramBind(nn::gfx::CommandBuffer* pCmd, nn::vfx::Renderer* r, const nn::gfx::Shader* pShader,
                       nn::vfx::RenderInfo& info) override {
        ev(E_M358, {A(this), A(pCmd), A(r), A(pShader)}, ri_blob(&info));
        mutate();
    }
    nn::vfx::Primitive* GetPrimitiveOverride(nn::vfx::RenderInfo& info) override {
        ev(E_M370, {A(this)}, ri_blob(&info));
        const uint32_t v = nxt() % 4;
        mutate();
        return (v == 1 || v == 2) ? reinterpret_cast<nn::vfx::Primitive*>(g_prims[v]) : nullptr;
    }
};

// emu.py's stubs for a foreign callback object's +0x120 / +0x128
class StubCallback final : public nn::vfx::CallbackObject {
public:
    void OnProgramBind(nn::gfx::CommandBuffer* pCmd, nn::vfx::Renderer* r, const nn::gfx::Shader* pShader,
                       nn::vfx::RenderInfo& info) override {
        ev(E_CB120, {A(this), A(pCmd), A(r), A(pShader)}, ri_blob(&info));
        mutate();
    }
    void OnProgramBindArgs(nn::gfx::CommandBuffer* pCmd, nn::vfx::Renderer* r, const nn::gfx::Shader* pShader,
                           nn::vfx::CallbackDrawArgs& args) override {
        // args+0x74 never stored by the engine (vfx_callback_program_bind 0x812ad9e0): masked as in emu.py
        ev(E_CB128, {A(this), A(pCmd), A(r), A(pShader)}, blob(&args, 0x8c, {{0x74, 4}}));
        mutate();
    }
};

// The gsys callback object: its +0x120 / +0x128 are the engine's empty defaults, libs' CallbackObject's
class DefaultCallback final : public nn::vfx::CallbackObject {};

// emu.py's stub for a non-mesh primitive's +0x78 (the draw info x3 points at: +0x14 never stored, masked)
class StubPrimitive final : public nn::vfx::Primitive {
public:
    void BindVertexBuffer(nn::gfx::CommandBuffer* pCmd, s32 index, nn::vfx::PrimitiveDrawInfo& info) const override {
        ev(E_PRIM78, {A(this), A(pCmd), w(index)}, blob(&info, 0x2c, {{0x14, 4}}));
        mutate();
    }
    void DrawInstanced(nn::gfx::CommandBuffer*, s32, s32, nn::vfx::PrimitiveDrawInfo&) const override {
        std::puts("unexpected DrawInstanced");
        std::exit(2);
    }
};

void TextureBind(uint64_t fn, nn::gfx::CommandBuffer* pCmd, nn::gfx::ShaderStage stage, s32 slot,
                 nn::gfx::DescriptorSlot texture, nn::gfx::DescriptorSlot sampler, nn::vfx::TextureBindArgs& args) {
    uint64_t t, s;
    std::memcpy(&t, &texture, 8);
    std::memcpy(&s, &sampler, 8);
    ev(E_TEXCB, {fn, A(pCmd), (uint32_t)stage, w(slot), t, s}, blob(&args, 0x14));
    mutate();
}
void TextureBindA(nn::gfx::CommandBuffer* pCmd, nn::gfx::ShaderStage stage, s32 slot, nn::gfx::DescriptorSlot texture,
                  nn::gfx::DescriptorSlot sampler, nn::vfx::TextureBindArgs& args) {
    TextureBind(kTexCbA, pCmd, stage, slot, texture, sampler, args);
}
void TextureBindB(nn::gfx::CommandBuffer* pCmd, nn::gfx::ShaderStage stage, s32 slot, nn::gfx::DescriptorSlot texture,
                  nn::gfx::DescriptorSlot sampler, nn::vfx::TextureBindArgs& args) {
    TextureBind(kTexCbB, pCmd, stage, slot, texture, sampler, args);
}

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
            if (s.first == a) return;   // shared objects (the gsys object in both lists) once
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

}  // namespace

void* nn::gfx::detail::MapBufferHandle(void* pHandle) {
    ev(E_MAP, {A(pHandle)});
    return reinterpret_cast<void*>(g_map);
}

void nn::gfx::detail::FlushBufferHandle(void* pHandle, isize offset, usize size) {
    ev(E_FLUSH, {A(pHandle), (uint64_t)offset, size});
}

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
    const uint64_t vtModule = vptr_of<StubModule>(), vtCallback = vptr_of<StubCallback>(),
                   vtDefault = vptr_of<DefaultCallback>(), vtMesh = vptr_of<nn::vfx::MeshPrimitive>(),
                   vtPrim = vptr_of<StubPrimitive>();
    uint64_t used = kDataSize;
    uint32_t bad = 0;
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
        uint64_t p[9];
        for (uint64_t& v : p)
            if (!rd(f, v)) return 2;
        uint32_t nm;
        if (!rd(f, nm)) return 2;
        g_muts.resize(nm);
        if (std::fread(g_muts.data(), 8, nm, f) != nm) return 2;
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
        g_prims[1] = p[4];
        g_prims[2] = p[5];
        g_sys[0] = p[6];
        g_sys[1] = p[7];
        g_ri = p[3];
        g_map = p[8];

        // the host vptrs: the renderer's modules, both systems' program-bind objects and texture callbacks, the
        // primitives, the command buffer's backend
        const uint64_t r = p[2];
        for (int i = 0; i < 4; ++i) patches.set(Q(Q(r + 0x30) + 8 * i), vtModule);
        for (int s = 0; s < 2; ++s) {
            const uint64_t sys = g_sys[s];
            for (int i = 0; i < 3; ++i) {
                const uint64_t obj = Q(Q(sys + 0xcd0) + 8 * i);
                patches.set(obj, Q(obj) == kGsysVtable ? vtDefault : vtCallback);
            }
            if (Q(sys + 0x950) == kTexCbA) patches.set(sys + 0x950, A(reinterpret_cast<void*>(&TextureBindA)));
            if (Q(sys + 0x958) == kTexCbB) patches.set(sys + 0x958, A(reinterpret_cast<void*>(&TextureBindB)));
        }
        for (int i = 1; i <= 2; ++i) patches.set(g_prims[i], Q(g_prims[i]) == kMeshVtable ? vtMesh : vtPrim);
        patches.set(p[1] + 0x10, A(&backend));

        nn::vfx::BindParticleResource(reinterpret_cast<const nn::vfx::ParticleResource*>(p[0]),
                                      reinterpret_cast<nn::gfx::CommandBuffer*>(p[1]),
                                      reinterpret_cast<nn::vfx::Renderer*>(p[2]),
                                      *reinterpret_cast<nn::vfx::RenderInfo*>(p[3]));
        patches.restore();
        ev(E_FINAL, {dhash(static_cast<const uint8_t*>(m), used)}, ri_blob(reinterpret_cast<void*>(p[3])));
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
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
