// The libs/ variant of host.cpp: compares libs' effect draw-list and gate code with the engine's from emu.py (the
// kinds in emu.py's header): nn::vfx::System::HasGroupEmitters / BuildDrawList / SortDrawList /
// InvokePassDrawCallbacks and the callback walkers (libs/src/vfx/vfx_System.cpp), gsys::CheckVfxRendererDraw and
// gsys::ApplyVfxBlendOverride (gsys_VfxCallback.cpp, through the gsys callback object's slots), and
// gsys::VfxManager::DrawByMethod / DrawSceneMethod / DrawMethodDispatch with gsys::BindVfxSystem (gsys_VfxDraw.cpp):
// the result, the hook log (each declared function and each stubbed vfunc writes the entry emu.py's stub wrote: the
// same values and blocks, the same return taken from the case's script) and the data region after the call.
// The data region is mapped at emu.py's address and used in place. Host vptrs by engine vtable: the gsys callback
// object (0x84b3ffb8) is a host class over libs' gsys functions as hr wires them (the eset cull f_82bf1020, the pass
// switch f_8003bf90 and the bind f_80105170 log as emu.py's stubs; +0x110 is gsys::CheckVfxRendererDraw, +0x140
// gsys::ApplyVfxBlendOverride on the camera block's gfx context's command buffer and the gsys blend states), a
// foreign object logs per slot; the renderers' resources log their type (+0x330). Function words: the per-DrawPass
// callbacks, the draw key function and the manager's bind function point at logging host functions (gsys's
// f_80664580: libs' gsys::BindVfxSystem); the command buffers' +0x10 words (the host backend's place) at the logging backend (the NVN calls of
// emu.py's proc stubs). Every replaced word is restored before the data region is compared.
// Declared functions defined here as emu.py's stubs: gsys::GetVfxCoreNumber (the TLS read and its fallback),
// GetVfxSystemTick, BindVfxSystemShaderResources (sysbind_system), nn::vfx::ViewParam::Build / Finish, SortDrawEntries
// (the engine's std::sort: the introsort call f_812afcc0 with its depth); EmplaceDrawEntry is the engine's emplace
// (from the image in emu.py) with the capacity the cases give.
// Floats within libs_compare's tolerance: the list keys (kind 1: libs sums in source order, the engine pairs the lanes)
// and the camera block's eye in the logged blocks (fused in the engine). Degenerate (counted apart): a per-DrawPass
// callback whose pass bit the engine reads from a neighbouring word (a DrawPass outside -63..63), and a view block
// width / height of 2^31 or more (the engine's fcvtzs saturates, x86's conversion does not).
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_draw_list [seed]
#include <sys/mman.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <utility>
#include <vector>

#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_System.h"
#include "port/tests/libs_compare.h"

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x200000, kStubs = 0x30000000;
constexpr uint64_t kGsysVtable = 0x84b3ffb8, kSystemBind = 0x80664580;
constexpr uint32_t kIdKey = 0x200, kIdBindOther = 0x504, kIdType = 0x66;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
template <class T> T* P(uint64_t a) { return reinterpret_cast<T*>(a); }
uint64_t A(const void* p) { return reinterpret_cast<uint64_t>(p); }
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
void setq(uint64_t a, uint64_t v) { std::memcpy(reinterpret_cast<void*>(a), &v, 8); }
uint64_t stub(uint32_t k) { return kStubs + 16 * k; }
uint64_t fb(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}

[[noreturn]] void unexpected(const char* what) {
    std::printf("unexpected call %s\n", what);
    std::exit(2);
}

// ---- the case's log and return script ----
std::vector<uint8_t> g_log;
std::vector<uint64_t> g_rets;
size_t g_next;
bool g_short;
uint64_t g_gsys;   // the gsys object (kind 5)

uint64_t ret() {
    if (g_next >= g_rets.size()) {
        g_short = true;
        return 0;
    }
    return g_rets[g_next++];
}
void put(const void* p, size_t n) {
    const uint8_t* b = static_cast<const uint8_t*>(p);
    g_log.insert(g_log.end(), b, b + n);
}
void ev(uint32_t id, std::initializer_list<uint64_t> vals, const void* blk = nullptr, uint32_t n = 0) {
    const uint32_t k = (uint32_t)vals.size();
    put(&id, 4);
    put(&k, 4);
    for (uint64_t v : vals) put(&v, 8);
    put(&n, 4);
    if (n) put(blk, n);
}
// CB+0xac is never stored by the engine (by_method 0x8027bfe0 sp+0xbc, scene_method 0x8027c330 sp+0xcc): masked
std::vector<uint8_t> cb_block(const nn::vfx::CameraBlock& cb) {
    std::vector<uint8_t> b(0xf8);
    std::memcpy(b.data(), &cb, 0xf8);
    std::memset(b.data() + 0xac, 0, 4);
    return b;
}
// the callbacks' 0x8c block: +0x74 never stored (0x812adae0 / 0x812ae1e0): masked
std::vector<uint8_t> args_block(const nn::vfx::CallbackDrawArgs& a) {
    std::vector<uint8_t> b(0x8c);
    std::memcpy(b.data(), &a, 0x8c);
    std::memset(b.data() + 0x74, 0, 4);
    return b;
}

// ---- the NVN calls: emu.py's proc stubs (the native command buffer first) ----
class Backend final : public nn::gfx::CommandBufferBackend {
public:
    void BindBlendState(void* p, const nn::gfx::BlendTargetState* s) override { nvn(0x710, p, s); }
    void BindChannelMaskState(void* p, const void* s) override { nvn(0x711, p, s); }
    void BindColorState(void* p, const void* s) override { nvn(0x712, p, s); }
    void SetBlendColor(void* p, const f32* rgba) override { nvn(0x713, p, rgba); }
    void SetGeometryMode(void* p, u8 mode) override {
        ev(0x505, {A(p), mode});
        ret();
    }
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
    void DrawElementsInstanced(void*, u32, u32, u64, s32, s32, s32, s32) override {
        unexpected("DrawElementsInstanced");
    }

private:
    static void nvn(uint32_t id, void* p, const void* s) {
        ev(id, {A(p), A(s)});
        ret();
    }
};
Backend g_backend;

// ---- the stubbed vfuncs ----

// A foreign callback object: emu.py's stub at every slot (log id = slot / 8)
class ForeignCallback final : public nn::vfx::CallbackObject {
public:
    bool OnEmitterSetCheck(nn::vfx::EmitterSet* e, nn::vfx::EmitterSetInfo& i) override {
        ev(0xf8 / 8, {A(this), A(e), A(&i)});
        return ret() & 1;
    }
    bool OnEmitterCheck(nn::vfx::Emitter* e, nn::vfx::EmitterInfo& i) override {
        ev(0x100 / 8, {A(this), A(e), A(&i)});
        return ret() & 1;
    }
    void OnRendererPrepare(nn::vfx::Renderer* r, nn::vfx::RenderInfo& i) override {
        ev(0x108 / 8, {A(this), A(r), A(&i)});
        ret();
    }
    bool OnRendererCheck(nn::vfx::Renderer* r, nn::vfx::RenderInfo& i) override {
        ev(0x110 / 8, {A(this), A(r), A(&i)});
        return ret() & 1;
    }
    bool OnRendererCheckCommand(nn::gfx::CommandBuffer* c, nn::vfx::Renderer* r, nn::vfx::RenderInfo& i) override {
        ev(0x118 / 8, {A(this), A(c), A(r), A(&i)});
        return ret() & 1;
    }
    void OnProgramBind(nn::gfx::CommandBuffer*, nn::vfx::Renderer*, const nn::gfx::Shader*,
                       nn::vfx::RenderInfo&) override {
        unexpected("OnProgramBind");
    }
    void OnProgramBindArgs(nn::gfx::CommandBuffer*, nn::vfx::Renderer*, const nn::gfx::Shader*,
                           nn::vfx::CallbackDrawArgs&) override {
        unexpected("OnProgramBindArgs");
    }
    void OnRendererBind(nn::gfx::CommandBuffer* c, nn::vfx::Renderer* r, nn::vfx::RenderInfo& i) override {
        ev(0x130 / 8, {A(this), A(c), A(r), A(&i)});
        ret();
    }
    void OnRendererBindPass(nn::gfx::CommandBuffer* c, nn::vfx::Renderer* r, s32 pass, u64 mask,
                            nn::vfx::CallbackDrawArgs& a) override {
        const auto b = args_block(a);
        ev(0x138 / 8, {A(this), A(c), A(r), (uint32_t)pass, mask}, b.data(), 0x8c);
        ret();
    }
    void OnPassBind(nn::gfx::CommandBuffer* c, nn::vfx::Renderer* r, s32 pass, u64 bit,
                    nn::vfx::CallbackDrawArgs& a) override {
        const auto b = args_block(a);
        ev(0x140 / 8, {A(this), A(c), A(r), (uint32_t)pass, bit}, b.data(), 0x8c);
        ret();
    }
    void OnRendererPost(nn::gfx::CommandBuffer* c, nn::vfx::Renderer* r, nn::vfx::RenderInfo& i) override {
        ev(0x148 / 8, {A(this), A(c), A(r), A(&i)});
        ret();
    }
    void OnEmitterSetBegin(nn::gfx::CommandBuffer* c, nn::vfx::EmitterSet* e, nn::vfx::EmitterSetInfo& i) override {
        ev(0x190 / 8, {A(this), A(c), A(e), A(&i)});
        ret();
    }
    void OnEmitterSetEnd(nn::gfx::CommandBuffer* c, nn::vfx::EmitterSet* e, nn::vfx::EmitterSetInfo& i) override {
        ev(0x198 / 8, {A(this), A(c), A(e), A(&i)});
        ret();
    }
    void OnEmitterBegin(nn::gfx::CommandBuffer* c, nn::vfx::Emitter* e, nn::vfx::EmitterInfo& i) override {
        ev(0x1a0 / 8, {A(this), A(c), A(e), A(&i)});
        ret();
    }
    void OnEmitterEnd(nn::gfx::CommandBuffer* c, nn::vfx::Emitter* e, nn::vfx::EmitterInfo& i) override {
        ev(0x1a8 / 8, {A(this), A(c), A(e), A(&i)});
        ret();
    }
};

// The gsys callback object, its slots as hr wires them: the engine's eset cull, pass switch and bind are emu.py's
// stubs; +0x110 / +0x140 are libs' gsys functions; the rest are the engine's constant returns / no-ops (libs' defaults)
class GsysCallback final : public nn::vfx::CallbackObject {
public:
    bool OnEmitterSetCheck(nn::vfx::EmitterSet* e, nn::vfx::EmitterSetInfo& i) override {
        ev(0x101f, {A(this), A(e), A(&i)});
        return ret() & 1;
    }
    void OnRendererPrepare(nn::vfx::Renderer* r, nn::vfx::RenderInfo& i) override {
        ev(0x1021, {A(this), A(r), A(&i)});
        ret();
    }
    bool OnRendererCheck(nn::vfx::Renderer* r, nn::vfx::RenderInfo& i) override {
        return gsys::CheckVfxRendererDraw(r, i);
    }
    void OnRendererBind(nn::gfx::CommandBuffer* c, nn::vfx::Renderer* r, nn::vfx::RenderInfo& i) override {
        ev(0x1026, {A(this), A(c), A(r), A(&i)});
        ret();
    }
    void OnPassBind(nn::gfx::CommandBuffer*, nn::vfx::Renderer* r, s32, u64 bit,
                    nn::vfx::CallbackDrawArgs& args) override {
        // vfx_gsys_blend_override reads the camera block's gfx context (+0xb0, its command buffer at +0x08) and the
        // gsys object's blend states itself: the same objects here
        auto* gfx = static_cast<gsys::VfxGfxContext*>(args.pCamera->pGfxContext);
        const nn::gfx::BlendState* states[5] = {};
        for (int s = 0; s < 5; ++s)
            if (gsys::VfxBlendStateOffsets[s]) states[s] = P<const nn::gfx::BlendState>(g_gsys + gsys::VfxBlendStateOffsets[s]);
        gsys::ApplyVfxBlendOverride(r, bit, args, &gfx->commandBuffer, states);
    }
};

// The renderers' resource: its type (+0x330, emu.py's stub)
class StubResource final : public nn::vfx::RendererResource {
public:
    u32 GetResourceType() const override {
        ev(kIdType, {A(this)});
        return (u32)ret();
    }
};

// ---- the function words ----
f32 DrawKey(nn::vfx::EmitterSet* e, const nn::vfx::DrawKeyArgs& args) {
    ev(kIdKey, {A(e)}, &args, 24);
    const uint32_t bits = (uint32_t)ret();
    f32 f;
    std::memcpy(&f, &bits, 4);
    return f;
}
void BindOther(nn::vfx::System* sys, nn::vfx::CameraBlock& cb) {
    const auto b = cb_block(cb);
    ev(kIdBindOther, {A(sys)}, b.data(), 0xf8);
    ret();
}
template <int E> void PassDraw(nn::gfx::CommandBuffer* pCmd, nn::vfx::PassDrawArgs& args) {
    ev(0x400 + E, {A(pCmd), A(&args)});
    ret();
}
template <int... E> constexpr auto PassDrawTable(std::integer_sequence<int, E...>) {
    return std::array<nn::vfx::PassDrawFunction, sizeof...(E)>{&PassDraw<E>...};
}
const auto kPassDraws = PassDrawTable(std::make_integer_sequence<int, 0x40>{});

template <class T> uint64_t vptr_of() {
    alignas(16) static T obj;
    uint64_t v;
    std::memcpy(&v, &obj, 8);
    return v;
}

/// The replaced words of one case, restored before the data region is compared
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
    std::vector<uint64_t> vals;
    std::vector<uint8_t> blk;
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
        e.vals.resize(n);
        std::memcpy(e.vals.data(), b.data() + o, 8 * n);
        o += 8 * n;
        r32(bl);
        e.blk.assign(b.begin() + o, b.begin() + o + bl);
        o += bl;
        out.push_back(std::move(e));
    }
    return out;
}
uint32_t word(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
/// 0 equal, 1 within tolerance, 2 beyond: the camera block's eye (+0x70..+0x7b) of the bind blocks by tolerance
int compare_logs(const std::vector<Event>& got, const std::vector<Event>& want, size_t* where) {
    int r = 0;
    for (size_t i = 0; i < got.size() || i < want.size(); ++i) {
        *where = i;
        if (i >= got.size() || i >= want.size()) return 2;
        const Event &g = got[i], &w = want[i];
        if (g.id != w.id || g.vals != w.vals || g.blk.size() != w.blk.size()) return 2;
        if (g.blk == w.blk) continue;
        if (g.id != 0x503 && g.id != kIdBindOther) return 2;
        for (size_t o = 0; o < g.blk.size(); ++o) {
            if (g.blk[o] == w.blk[o]) continue;
            const size_t a = o & ~size_t(3);
            if (a < 0x70 || a >= 0x7c) return 2;
            if (!libs_compare::near(word(&g.blk[a]), word(&w.blk[a]))) return 2;
            r = 1;
        }
    }
    return r;
}

/// kind 4: the engine's pass bit (f_812ac580: the word (pass / 64, toward zero) from the entry's mask, lsr by the
/// remainder mod 64) against libs' TestBit64 (bit pass mod 64 of the mask): true when some present entry disagrees
bool PassBitKnifeEdge(uint64_t sys, int32_t pass) {
    const int32_t q = pass < 0 ? pass + 0x3f : pass;
    for (int e = 0; e < 0x40; ++e) {
        const uint64_t mask = sys + 0x88 + 16 * e;
        if (!Q(mask - 8)) continue;
        const uint64_t engine = (Q(mask + (int64_t)(q >> 6) * 8) >> ((uint32_t)(pass - (q & ~0x3f)) & 63)) & 1;
        const uint64_t libs = (Q(mask) >> ((uint32_t)pass & 63)) & 1;
        if (engine != libs) return true;
    }
    return false;
}

}  // namespace

// ---- the declared functions, as emu.py's stubs ----

s32 gsys::GetVfxCoreNumber() {
    ev(0x500, {});                                     // os_get_tls_value: the core + 1, 0 when unset
    const uint64_t t = ret();
    if (t != 0) return (s32)((uint32_t)t - 1);
    ev(0x501, {});                                     // the fallback
    return (s32)ret();
}
u64 gsys::GetVfxSystemTick() {
    ev(0x502, {});
    return ret();
}
void gsys::BindVfxSystemShaderResources(nn::vfx::CameraBlock& cb) {
    const auto b = cb_block(cb);
    ev(0x503, {}, b.data(), 0xf8);
    ret();
}
void nn::vfx::ViewParam::Build(s32 width, s32 height, const nn::util::MatrixColumnMajor4x3f& viewMatrix,
                               const nn::util::MatrixColumnMajor4x4f& projectionMatrix, f32 nearValue, f32 farValue) {
    std::vector<uint8_t> b(0x80 + 8 + 0x208);
    std::memcpy(b.data(), &viewMatrix, 0x40);
    std::memcpy(b.data() + 0x40, &projectionMatrix, 0x40);
    std::memcpy(b.data() + 0x80, &nearValue, 4);
    std::memcpy(b.data() + 0x84, &farValue, 4);
    std::memcpy(b.data() + 0x88, this, 0x208);
    ev(0x506, {(uint32_t)width, (uint32_t)height}, b.data(), (uint32_t)b.size());
    ret();
}
void nn::vfx::ViewParam::Finish(f32 scaleValue, f32 fovYValue) {
    ev(0x507, {fb(scaleValue), fb(fovYValue)}, this, 0x208);
    ret();
}
// the engine's emplace_back f_812b9c10 (runs from the image in emu.py): the cases' vectors never grow
void nn::vfx::EmplaceDrawEntry(DrawEntryVector& vec, const DrawEntry& entry) {
    if (vec.pEnd >= vec.pCapacity) unexpected("EmplaceDrawEntry growth");
    *vec.pEnd = entry;
    ++vec.pEnd;
}
// the engine's std::sort: the introsort call f_812afcc0 (begin, end, comp, depth 2 log2 n, leftmost)
void nn::vfx::SortDrawEntries(DrawEntry* pBegin, DrawEntry* pEnd) {
    const uint64_t n = (uint64_t)(pEnd - pBegin);
    const uint64_t depth = 2 * (63 - (uint64_t)__builtin_clzll(n));
    ev(0x300, {A(pBegin), A(pEnd), depth, 1});
    ret();
}
// The buffer binds of the particle resource (not reached)
void* nn::gfx::detail::MapBufferHandle(void*) { unexpected("MapBufferHandle"); }
void nn::gfx::detail::FlushBufferHandle(void*, isize, usize) { unexpected("FlushBufferHandle"); }

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) !=
        g_data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t nk, n;
    if (!f || !rd(f, nk) || !rd(f, n)) return 2;
    const char* names[8] = {"has_emitters", "list_build", "list_sort", "gsys_check", "pass_draw", "walkers",
                            "by_method", "scene_method"};
    const uint64_t vtGsys = vptr_of<GsysCallback>(), vtForeign = vptr_of<ForeignCallback>(),
                   vtResource = vptr_of<StubResource>();
    uint32_t bad[8] = {}, inexact[8] = {}, knife[8] = {}, knifeSame[8] = {};
    Patches patches;
    for (uint32_t kind = 0; kind < nk; kind++) {
        for (uint32_t i = 0; i < n; i++) {
            uint32_t k, nchunks;
            if (!rd(f, k) || !rd(f, nchunks) || k != kind) return 2;
            std::memset(g_data, 0, kDataSize);
            for (uint32_t c = 0; c < nchunks; c++) {
                uint64_t a;
                uint32_t len;
                if (!rd(f, a) || !rd(f, len) || a < kData || a + len > kData + kDataSize) return 2;
                if (std::fread(reinterpret_cast<void*>(a), 1, len, f) != len) return 2;
            }
            uint64_t p[10];
            uint32_t nret, loglen, memlen;
            uint64_t want_res;
            if (std::fread(p, 8, 10, f) != 10 || !rd(f, nret)) return 2;
            g_rets.resize(nret);
            if (nret && std::fread(g_rets.data(), 8, nret, f) != nret) return 2;
            if (!rd(f, want_res) || !rd(f, loglen)) return 2;
            std::vector<uint8_t> want_log(loglen);
            if (loglen && std::fread(want_log.data(), 1, loglen, f) != loglen) return 2;
            if (!rd(f, memlen)) return 2;
            std::vector<uint8_t> want_mem(memlen);
            if (memlen && std::fread(want_mem.data(), 1, memlen, f) != memlen) return 2;
            g_log.clear();
            g_next = 0;
            g_short = false;
            g_gsys = 0;

            uint64_t res = 0;
            bool edge = false;
            switch (kind) {
            case 0:
                res = P<nn::vfx::System>(p[0])->HasGroupEmitters((s32)p[1], p[2]);
                break;
            case 1: {
                const uint64_t sys = p[0];
                if (Q(sys + 0x930) == stub(kIdKey)) patches.set(sys + 0x930, A(reinterpret_cast<void*>(&DrawKey)));
                P<nn::vfx::System>(sys)->BuildDrawList((s32)p[1], p[2], p[3], *P<nn::vfx::DrawContext>(p[4]),
                                                       (s32)p[5]);
                break;
            }
            case 2:
                P<nn::vfx::System>(p[0])->SortDrawList((s32)p[1]);
                break;
            case 3: {
                const uint64_t r = p[1];
                if (Q(r + 0x190)) patches.set(Q(r + 0x190), vtResource);
                res = gsys::CheckVfxRendererDraw(P<nn::vfx::Renderer>(r), *P<nn::vfx::RenderInfo>(p[2]));
                break;
            }
            case 4: {
                const uint64_t sys = p[0];
                for (int e = 0; e < 0x40; ++e) {
                    const uint64_t fn = Q(sys + 0x80 + 16 * e);
                    if (fn >= stub(0x400) && fn < stub(0x440))
                        patches.set(sys + 0x80 + 16 * e, A(reinterpret_cast<void*>(kPassDraws[(fn - stub(0x400)) / 16])));
                }
                const int32_t pass = P<nn::vfx::PassDrawArgs>(p[2])->rendererPass;
                edge = PassBitKnifeEdge(sys, pass);
                P<nn::vfx::System>(sys)->InvokePassDrawCallbacks(P<nn::gfx::CommandBuffer>(p[1]),
                                                                 *P<nn::vfx::PassDrawArgs>(p[2]));
                break;
            }
            case 5: {
                static const uint32_t kLists[12] = {0xc58, 0xc70, 0xc88, 0xca0, 0xcb8, 0xce8,
                                                    0xd00, 0xdd8, 0xdf0, 0xe08, 0xe20, 0x9a0};
                auto* sys = P<nn::vfx::System>(p[1]);
                const uint64_t list = p[1] + kLists[p[0]];
                for (int32_t j = 0; j < S32(list + 8); ++j) {
                    const uint64_t obj = Q(Q(list) + 8 * j);
                    patches.set(obj, Q(obj) == kGsysVtable ? vtGsys : vtForeign);
                }
                const uint64_t r = p[2];
                if (Q(r + 0x190)) patches.set(Q(r + 0x190), vtResource);
                auto& ri = *P<nn::vfx::RenderInfo>(p[3]);
                if (ri.pCamera && ri.pCamera->pGfxContext)
                    patches.set(A(ri.pCamera->pGfxContext) + 0x18, A(&g_backend));   // the gfx context's command buffer
                g_gsys = p[7];
                auto* cmd = P<nn::gfx::CommandBuffer>(p[4]);
                auto* rr = P<nn::vfx::Renderer>(r);
                void* obj = P<void>(p[5]);
                void* info = P<void>(p[6]);
                switch (p[0]) {
                case 0: res = sys->InvokeEmitterSetCheck((nn::vfx::EmitterSet*)obj, *(nn::vfx::EmitterSetInfo*)info); break;
                case 1: res = sys->InvokeEmitterCheck((nn::vfx::Emitter*)obj, *(nn::vfx::EmitterInfo*)info); break;
                case 2: sys->InvokeRendererPrepare(rr, ri); break;
                case 3: res = sys->InvokeRendererCheck(rr, ri); break;
                case 4: res = sys->InvokeRendererCheckCommand(cmd, rr, ri); break;
                case 5: sys->InvokeRendererBind(cmd, rr, ri); break;
                case 6: sys->InvokeRendererPost(cmd, rr, ri); break;
                case 7: sys->InvokeEmitterSetBegin(cmd, (nn::vfx::EmitterSet*)obj, *(nn::vfx::EmitterSetInfo*)info); break;
                case 8: sys->InvokeEmitterSetEnd(cmd, (nn::vfx::EmitterSet*)obj, *(nn::vfx::EmitterSetInfo*)info); break;
                case 9: sys->InvokeEmitterBegin(cmd, (nn::vfx::Emitter*)obj, *(nn::vfx::EmitterInfo*)info); break;
                case 10: sys->InvokeEmitterEnd(cmd, (nn::vfx::Emitter*)obj, *(nn::vfx::EmitterInfo*)info); break;
                case 11: sys->InvokePassBind(cmd, rr, ri); break;
                }
                break;
            }
            case 6:
            case 7: {
                const uint64_t mgr = kind == 6 ? p[8] : p[7];
                if (mgr) {
                    const uint64_t fn = Q(mgr + 0x1380);
                    if (fn == kSystemBind) patches.set(mgr + 0x1380, A(reinterpret_cast<void*>(&gsys::BindVfxSystem)));
                    else if (fn == stub(kIdBindOther)) patches.set(mgr + 0x1380, A(reinterpret_cast<void*>(&BindOther)));
                }
                patches.set(p[1] + 0x18, A(&g_backend));                       // the gfx context's command buffer
                if (kind == 6) {
                    P<gsys::VfxManager>(mgr)->DrawByMethod(*P<gsys::VfxFogSet>(p[0]), P<gsys::VfxGfxContext>(p[1]),
                                                           (u32)p[2], (u32)p[3], *P<gsys::VfxDrawView>(p[4]),
                                                           *P<gsys::VfxViewSet>(p[5]), (u32)p[6], (u32)p[7]);
                } else {
                    auto* ctx = P<gsys::VfxPassContext>(p[5]);
                    if (ctx && ctx->pGfx) patches.set(A(ctx->pGfx) + 0x18, A(&g_backend));
                    gsys::VfxManager::DrawSceneMethod(*P<gsys::VfxDrawView>(p[0]), P<gsys::VfxGfxContext>(p[1]),
                                                      *P<gsys::VfxViewSet>(p[2]), (u32)p[3], (u32)p[4], ctx,
                                                      (gsys::VfxViewKind)(s32)p[6], P<gsys::VfxManager>(mgr),
                                                      P<gsys::VfxManager>(mgr));
                }
                break;
            }
            }
            patches.restore();

            // the result, the script, the log (the bind blocks' eye by tolerance), the data region (kind 1's keys by
            // tolerance)
            bool ok = res == want_res && !g_short && g_next == g_rets.size();
            const auto got = parse(g_log), exp = parse(want_log);
            size_t where = 0;
            const int lc = compare_logs(got, exp, &where);
            bool near = lc == 1;
            if (lc == 2) ok = false;
            if (kind >= 6 && lc == 2 && where < exp.size() && exp[where].id == 0x506 &&
                (exp[where].vals[0] == 0x7fffffff || exp[where].vals[1] == 0x7fffffff))
                edge = true;                                               // the engine's saturated conversion
            std::vector<uint8_t> key_word(memlen, 0);
            if (kind == 1) {
                const auto* v = P<nn::vfx::System>(p[0])->DrawListsRef()[(s32)p[5]].pEntries;
                for (const nn::vfx::DrawEntry* e = v->pBegin; e < v->pEnd; ++e) {
                    const uint64_t off = A(&e->key) - kData;
                    if (off + 4 <= memlen) key_word[off] = 1;
                }
            }
            size_t mem_at = memlen;
            for (uint32_t off = 0; off < memlen;) {
                if (key_word[off]) {
                    const uint32_t a = word(want_mem.data() + off), b = word(g_data + off);
                    if (a != b) {
                        if (libs_compare::near(b, a)) near = true;
                        else if (mem_at == memlen) mem_at = off, ok = false;
                    }
                    off += 4;
                    continue;
                }
                if (want_mem[off] != g_data[off] && mem_at == memlen) {
                    mem_at = off;
                    ok = false;
                }
                ++off;
            }
            if (edge) {
                ++knife[kind];
                if (ok) ++knifeSame[kind];
                continue;
            }
            if (!ok && bad[kind] < 4) {
                std::printf("case %s %u: result libs %llu engine %llu, returns %zu / %u%s, log %s at event %zu (libs %zu, "
                            "engine %zu)", names[kind], i, (unsigned long long)res, (unsigned long long)want_res, g_next,
                            nret, g_short ? " (short)" : "", lc == 2 ? "differs" : "matches", where, got.size(),
                            exp.size());
                if (mem_at < memlen)
                    std::printf(", data +0x%zx engine %02x libs %02x", mem_at, want_mem[mem_at], g_data[mem_at]);
                std::printf("\n");
                if (lc == 2) {
                    for (const auto* side : {&got, &exp}) {
                        std::printf("case   %s:", side == &got ? "libs  " : "engine");
                        if (where < side->size()) {
                            std::printf(" id %x", (*side)[where].id);
                            for (uint64_t v : (*side)[where].vals) std::printf(" %llx", (unsigned long long)v);
                            std::printf(" (blob %zu)", (*side)[where].blk.size());
                        }
                        std::printf("\n");
                    }
                }
            }
            bad[kind] += !ok;
            inexact[kind] += ok && near;
        }
    }
    uint32_t total = 0;
    for (uint32_t kind = 0; kind < nk; kind++) {
        std::printf("%-13s %u cases, %u differ (within tolerance, not bitwise: %u)\n", names[kind], n - knife[kind],
                    bad[kind], inexact[kind]);
        total += bad[kind];
    }
    std::printf("degenerate: pass_draw %u (a DrawPass outside -63..63 for which the engine's pass bit, read from a "
                "neighbouring word, is not libs' bit pass mod 64), by_method / scene_method %u (the engine's view block "
                "size saturated at 2^31 - 1, x86's conversion does not saturate); %u of them equal anyway\n",
                knife[4], knife[6] + knife[7], knifeSame[4] + knifeSame[6] + knifeSame[7]);
    return total ? 1 : 0;
}
