// The libs/ variant of host.cpp: compares gsys::CameraAlphaRenderer::Draw (f_80291fc0), DrawDepthItems (f_80292ef0),
// DrawColorItems (f_8043f6a0) and CameraAlphaItem::Draw (f_8043f950) (libs/src/gsys/gsys_CameraAlphaRenderer.cpp) with
// the engine's from emu.py: every call in order with its values (the stubs' forms). The data region is used in place
// (the renderer, its views and items, the holder, the programs, the primitive shapes at the engine's layout); the
// blocks get host classes by their engine virtual tables (as tests/view_frustum_cluster's). The engine functions
// called are declared in libs and defined here in the stubs' forms (dta_alloc / dta_free, the views' set-up with the
// size fields from the block, draw_viewport_scissor, pass_rt_setup, the draw state, the program binds, the render
// buffer's end / push / bind, the vertex arrays' and meshes' NVN calls, the globals). The function's stack objects
// (the render buffer, the viewport, the two views, the texture) are logged by their frame offsets by role.
// Build and run: LIBS=1 hr/port/tests/run.sh camera_alpha [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

#include "gsys/gsys_CameraAlpha.h"
#include "port/tests/libs_compare.h"

namespace {
constexpr uintptr_t DATA = 0x10000000, DSIZE = 0x80000;
constexpr uint64_t kUboAlignmentGet = 0x8002a580, kUniformBlockBind = 0x8353e5d0, kStorageBlockBind = 0x834bc160;
// f_80291fc0's objects from the entry sp
constexpr uint64_t kTarget = uint64_t(-0xf0), kViewport = uint64_t(-0x3a0), kColourView = uint64_t(-0x1f8),
                   kDepthView = uint64_t(-0x300), kTexture = uint64_t(-0x498);
constexpr uint64_t kTargetNameEmpty = 0x83f04f8c, kTargetNameEmptyWord = 0x83d76dae;   // "" ([g_84c9dad0]), "Empty"
uint8_t* const D = reinterpret_cast<uint8_t*>(DATA);
FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
uint64_t q(uint64_t a) { uint64_t v; std::memcpy(&v, reinterpret_cast<const void*>(a), 8); return v; }
uint32_t w(uint64_t a) { uint32_t v; std::memcpy(&v, reinterpret_cast<const void*>(a), 4); return v; }
uint16_t h(uint64_t a) { uint16_t v; std::memcpy(&v, reinterpret_cast<const void*>(a), 2); return v; }
uint64_t A(const void* p) { return reinterpret_cast<uint64_t>(p); }
uint64_t gaddr(uint64_t x) { return (x * 0x9E3779B97F4A7C15ull) ^ (x >> 7) ^ 0x5bd1e995ull; }
uint32_t fbits(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }

struct Entry {
    uint32_t id;
    std::vector<uint64_t> v;
    bool operator==(const Entry&) const = default;
};
std::vector<Entry> g_log;
void log(uint32_t id, std::vector<uint64_t> v) { g_log.push_back({id, std::move(v)}); }

struct Case {
    uint64_t kind, x, holder, view, a, tex, va, ps, mode, dta, flags, blocks[2];
    uint32_t nextBlock;
};
Case g_c;
uint64_t cmd() { return q(g_c.holder + 0xd8); }

std::map<uint64_t, uint64_t> g_roles;
uint64_t role(const void* p, uint64_t first) {
    if (auto it = g_roles.find(A(p)); it != g_roles.end()) return it->second;
    for (const auto& [ptr, r] : g_roles)
        if (r == first) return g_roles[A(p)] = first ^ 0x5a5a000000000000ull;
    return g_roles[A(p)] = first;
}
std::vector<uint64_t> tvp(const agl::RenderBuffer& rb, const agl::Viewport& vp) {
    const agl::RenderTargetColor* pColor = rb.GetRenderTargetColor(0);
    const agl::RenderTargetDepth* pDepth = rb.GetRenderTargetDepth();
    return {fbits(rb.GetVirtualWidth()), fbits(rb.GetVirtualHeight()), fbits(rb.GetPhysicalArea()[2]),
            fbits(rb.GetPhysicalArea()[3]), pColor ? role(pColor, kColourView) : 0, pDepth ? role(pDepth, kDepthView) : 0,
            fbits(vp.bounds.x0), fbits(vp.bounds.y0), fbits(vp.bounds.x1), fbits(vp.bounds.y1), uint32_t(vp.bounds.mode),
            fbits(vp.bounds.depthNear), fbits(vp.bounds.depthFar)};
}

class Backend final : public nn::gfx::CommandBufferBackend {
public:
    void BindUniformBuffer(void* p, u32 stage, s32 slot, u64 address, usize size) override {
        log(1, {reinterpret_cast<uint64_t>(p), stage, static_cast<uint32_t>(slot), address, size});
    }
    void BindStorageBuffer(void* p, u32 stage, s32 slot, u64 address, usize size) override {
        log(2, {reinterpret_cast<uint64_t>(p), stage, static_cast<uint32_t>(slot), address, size});
    }
    void DispatchCompute(void* p, s32 x, s32 y, s32 z) override {
        log(18, {reinterpret_cast<uint64_t>(p), static_cast<uint32_t>(x), static_cast<uint32_t>(y), static_cast<uint32_t>(z)});
    }
    void Barrier(void* p, u32 bits) override { log(20, {reinterpret_cast<uint64_t>(p), bits}); }
    void BindBlendState(void*, const nn::gfx::BlendTargetState*) override { unexpected(); }
    void BindChannelMaskState(void*, const void*) override { unexpected(); }
    void BindColorState(void*, const void*) override { unexpected(); }
    void SetBlendColor(void*, const f32*) override { unexpected(); }
    void BindDepthStencilState(void*, const void*) override { unexpected(); }
    void SetStencilValueMask(void*, u32, u32) override { unexpected(); }
    void SetStencilMask(void*, u32, u32) override { unexpected(); }
    void SetStencilRef(void*, u32, u32) override { unexpected(); }
    void SetDepthBounds(void*, bool, f32, f32) override { unexpected(); }
    void BindPolygonState(void*, const void*) override { unexpected(); }
    void SetPolygonOffsetClamp(void*, f32, f32, f32) override { unexpected(); }
    void BindMultisampleState(void*, const void*) override { unexpected(); }
    void SetSampleMask(void*, u32) override { unexpected(); }
    void SetDepthClamp(void*, bool) override { unexpected(); }
    void SetRasterizerDiscard(void*, bool) override { unexpected(); }
    void SetConservativeRasterEnable(void*, bool) override { unexpected(); }
    void BindProgram(void*, const void*, u32) override { unexpected(); }
    void BindVertexAttribState(void*, s32, const void*) override { unexpected(); }
    void BindVertexStreamState(void*, s32, const void*) override { unexpected(); }
    void BindVertexBuffer(void*, s32, u64, usize) override { unexpected(); }
    u64 GetTextureHandle(void*, u32, u32) override { unexpected(); return 0; }
    void BindTexture(void*, u32, s32, u64) override { unexpected(); }
    void DrawElementsInstanced(void*, u32, u32, u64, s32, s32, s32, s32) override { unexpected(); }

private:
    static void unexpected() { std::puts("unexpected backend call"); std::exit(2); }
};

class UniformKind final : public agl::ShaderStorageBlock {
public:
    u32 GetAlignment() const override { return agl::kUniformBlockAlignment; }
    void BindStage(nn::gfx::CommandBuffer* pCmd, nvn::ShaderStage stage, s32 slot, u64 address, usize size) const override {
        agl::UniformBlock::BindStage(pCmd, stage, slot, address, size);
    }
};
class StorageKind final : public agl::ShaderStorageBlock {};
void virtual_bind(const void* self, nn::gfx::CommandBuffer* pCmd, nvn::ShaderStage stage, s32 slot, u64 address, usize size) {
    log(9, {A(self), A(pCmd->GetNativeCommandBuffer()), uint32_t(stage), uint32_t(slot), address, size});
}
class VirtualUniformKind final : public agl::ShaderStorageBlock {
public:
    u32 GetAlignment() const override { return agl::kUniformBlockAlignment; }
    void BindStage(nn::gfx::CommandBuffer* pCmd, nvn::ShaderStage stage, s32 slot, u64 address, usize size) const override {
        virtual_bind(this, pCmd, stage, slot, address, size);
    }
};
class VirtualStorageKind final : public agl::ShaderStorageBlock {
public:
    void BindStage(nn::gfx::CommandBuffer* pCmd, nvn::ShaderStage stage, s32 slot, u64 address, usize size) const override {
        virtual_bind(this, pCmd, stage, slot, address, size);
    }
};

template <class T> uint64_t vptr_of() {
    alignas(16) static T obj;
    uint64_t v;
    std::memcpy(&v, &obj, 8);
    return v;
}
void give_block_class(uint64_t object) {
    const uint64_t vt = q(object), align = q(vt + 0x28), bind = q(vt + 0x50);
    const bool uniformAlign = align == kUboAlignmentGet;
    uint64_t host;
    if (bind == kUniformBlockBind && uniformAlign) host = vptr_of<UniformKind>();
    else if (bind == kStorageBlockBind && !uniformAlign) host = vptr_of<StorageKind>();
    else if (uniformAlign) host = vptr_of<VirtualUniformKind>();
    else host = vptr_of<VirtualStorageKind>();
    std::memcpy(reinterpret_cast<void*>(object), &host, 8);
}
}  // namespace

// The engine's functions and globals, in the stubs' forms
agl::DynamicTextureAllocator* agl::GetDynamicTextureAllocator() {
    return reinterpret_cast<DynamicTextureAllocator*>(g_c.dta);
}
s32 agl::GetViewportMode() { return s32(g_c.mode); }
u32 gsys::GetGraphicsBarrierFlags() { return uint32_t(g_c.flags); }
const agl::PrimitiveShapeMeshes& agl::GetPrimitiveShapeMeshes() {
    return *reinterpret_cast<const PrimitiveShapeMeshes*>(g_c.ps);
}
const agl::PrimitiveShapeVertexArrays& agl::GetPrimitiveShapeVertexArrays() {
    return *reinterpret_cast<const PrimitiveShapeVertexArrays*>(g_c.va);
}
void agl::ShaderProgram::Activate(JobHolder& holder) const { log(17, {A(this), A(&holder)}); }
void agl::ShaderProgram::BindTextureSampler(JobHolder& holder, s32 slot, const TextureSampler& sampler) const {
    const uint64_t t = A(&sampler) >= DATA && A(&sampler) < DATA + DSIZE ? A(&sampler) : role(&sampler, kTexture);
    log(24, {A(this), A(&holder), uint32_t(slot), t, q(A(&sampler))});
}
void agl::TextureSampler::ApplyTextureData(const TextureData& data) { std::memcpy(m_Reserved00, &data, 8); }
agl::TextureData* agl::AllocDynamicTexture(DynamicTextureAllocator* pAllocator, JobHolder& holder,
                                           const DynamicTextureDesc& desc, u32 count) {
    uint8_t name[16] = {};
    std::strncpy(reinterpret_cast<char*>(name), desc.pName, 15);
    uint64_t n0, n1;
    std::memcpy(&n0, name, 8), std::memcpy(&n1, name + 8, 8);
    std::vector<uint64_t> v{A(pAllocator), A(&holder), n0, n1};
    for (uint32_t x : {desc.format, desc.type, desc.width, desc.height, desc.depth, desc.mipLevels}) v.push_back(x);
    v.push_back(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(desc.pExtra)));
    v.push_back(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(desc.pExtra) >> 32));
    v.push_back(desc.unk28), v.push_back(desc.samples);
    v.push_back(desc.unk30);
    v.push_back(count);
    log(10, v);
    return reinterpret_cast<TextureData*>(g_c.blocks[g_c.nextBlock++ & 1]);
}
void agl::FreeDynamicTexture(DynamicTextureAllocator* pAllocator, TextureData* pData) { log(19, {A(pAllocator), A(pData)}); }
void agl::RenderTargetColor::ApplyTextureData(const TextureData* pData, u32, u32) {
    log(11, {role(this, kColourView)});
    m_Width = h(A(pData) + 0x40);
    m_Height = h(A(pData) + 0x42);
    m_ImageDimension = h(A(pData) + 0x4a);
    m_MipLevel = 0;
}
void agl::RenderTargetDepth::ApplyTextureData(const TextureData* pData, u32, u32) {
    log(12, {role(this, kDepthView)});
    m_Width = h(A(pData) + 0x40);
    m_Height = h(A(pData) + 0x42);
    m_ImageDimension = h(A(pData) + 0x4a);
    m_MipLevel = 0;
}
void agl::ApplyViewportScissor(const Viewport& viewport, JobHolder& holder, const RenderBuffer& renderBuffer) {
    std::vector<uint64_t> v{role(&viewport, kViewport), A(&holder), role(&renderBuffer, kTarget)};
    for (uint64_t x : tvp(renderBuffer, viewport)) v.push_back(x);
    log(13, v);
}
void agl::SetupRenderBuffer(const RenderBuffer& renderBuffer, JobHolder& holder, const Viewport& viewport, u32 arg3,
                            u32 clearFlags, const RenderBufferClearValues& clearValues) {
    std::vector<uint64_t> v{role(&renderBuffer, kTarget), A(&holder), role(&viewport, kViewport), arg3, clearFlags};
    uint32_t words[34];
    std::memcpy(words, &clearValues, sizeof words);
    for (uint32_t x : words) v.push_back(x);
    for (uint64_t x : tvp(renderBuffer, viewport)) v.push_back(x);
    log(14, v);
}
void agl::RenderBuffer::End(JobHolder& holder) const { log(21, {role(this, kTarget), A(&holder)}); }
void agl::RenderBuffer::Bind(JobHolder& holder, u32 arg2, u32 arg3) const {
    log(23, {role(this, kTarget), A(&holder), arg2, arg3});
}
void agl::PushRenderBuffer(JobHolder& holder, const RenderBuffer& renderBuffer, const char* pName) {
    log(22, {A(&holder), role(&renderBuffer, kTarget), pName[0] ? kTargetNameEmptyWord : kTargetNameEmpty});
}
agl::DrawState::DrawState() {
    auto* b = reinterpret_cast<uint8_t*>(this);
    for (int i = 0; i < 0x70; i++) b[i] = uint8_t(i * 37 + 11);
    log(15, {});
}
void agl::DrawState::Apply(JobHolder& holder) const {
    std::vector<uint64_t> v{A(&holder)};
    for (int i = 0; i < 14; i++) { uint64_t x; std::memcpy(&x, reinterpret_cast<const uint8_t*>(this) + 8 * i, 8); v.push_back(x); }
    log(16, v);
}
void agl::VertexArray::Bind(JobHolder&) const {
    const uint64_t va = A(this);
    log(3, {cmd(), 0x10, va + 0x11c});
    log(4, {cmd(), 0x10, va + 0x160});
    const int32_t n = int32_t(w(va + 0x108));
    for (int32_t i = 0; i < n; i++) {
        const uint64_t b = q(q(va + 0x110) + 8 * uint64_t(i));
        if (!b) continue;
        log(5, {b + 8});
        log(6, {cmd(), uint32_t(i), gaddr(b + 8), w(b + 0x120)});
    }
}
void agl::IndexStream::Draw(JobHolder&) const {
    log(5, {A(&buffer)});
    log(7, {cmd(), primitive, indexType, indexCount, gaddr(A(&buffer))});
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(D, DSIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != D) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    Backend backend;
    const uint32_t n = rd32();
    uint32_t differ = 0, passes = 0, draws = 0, dispatches = 0, kinds[3] = {};
    for (uint32_t ci = 0; ci < n; ci++) {
        std::memset(D, 0, DSIZE);
        const uint32_t chunks = rd32();
        for (uint32_t i = 0; i < chunks; i++) {
            uint64_t a;
            rd(&a, 8);
            const uint32_t len = rd32();
            if (a < DATA || a + len > DATA + DSIZE) { std::puts("chunk outside the data region"); return 2; }
            rd(reinterpret_cast<void*>(a), len);
        }
        std::vector<uint64_t> p(rd32());
        rd(p.data(), 8 * p.size());
        std::vector<uint8_t> lb(rd32());
        if (!lb.empty()) rd(lb.data(), lb.size());
        std::vector<Entry> want;
        for (size_t o = 0; o < lb.size();) {
            Entry e;
            uint32_t k = 0;
            std::memcpy(&e.id, &lb[o], 4), std::memcpy(&k, &lb[o + 4], 4), o += 8;
            e.v.resize(k);
            std::memcpy(e.v.data(), &lb[o], 8 * k), o += 8 * k;
            want.push_back(std::move(e));
        }
        g_c = {p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7], p[8], p[9], p[10], {p[11], p[12]}, 0};
        g_roles.clear();
        kinds[g_c.kind % 3]++;
        const uint64_t X = g_c.x;
        const uint32_t view = uint32_t(g_c.view), views = w(X + 0x30);
        give_block_class(q(X + 0x38) + 0xa0ull * (view < views ? view : 0) + 0x10);
        give_block_class(X + 0x90);
        for (uint64_t list : {X + 0x58, X + 0x68})
            for (int32_t i = 0; i < int32_t(w(list)); i++) give_block_class(q(q(list + 8) + 8ull * uint64_t(i)) + 0x10);
        auto* holder = reinterpret_cast<agl::JobHolder*>(g_c.holder);
        holder->commandBuffer.SetBackend(&backend);
        auto* pRenderer = reinterpret_cast<gsys::CameraAlphaRenderer*>(X);
        g_log.clear();
        if (g_c.kind == 0) pRenderer->Draw(*holder, view);
        else if (g_c.kind == 1) pRenderer->DrawDepthItems(*holder, view, (g_c.a & 1) != 0);
        else pRenderer->DrawColorItems(*holder, view, reinterpret_cast<const agl::TextureSampler*>(g_c.tex), (g_c.a & 1) != 0);
        for (const Entry& e : want) passes += e.id == 14, draws += e.id == 7, dispatches += e.id == 18;
        if (g_log == want) continue;
        if (differ++ < 5) {
            std::printf("case %u (kind %llu) differs: engine %zu calls, libs %zu\n", ci,
                        static_cast<unsigned long long>(g_c.kind), want.size(), g_log.size());
            for (size_t i = 0; i < std::max(want.size(), g_log.size()); i++) {
                auto pr = [](const std::vector<Entry>& l, size_t i) {
                    if (i >= l.size()) return std::printf(" -");
                    std::printf(" %u:", l[i].id);
                    for (uint64_t x : l[i].v) std::printf(" %llx", static_cast<unsigned long long>(x));
                    return 0;
                };
                std::printf("  [%zu] engine", i), pr(want, i), std::printf(" | libs"), pr(g_log, i), std::printf("\n");
            }
        }
    }
    std::printf("calls: %u passes, %u draws, %u dispatches; %u f_80291fc0, %u f_80292ef0, %u f_8043f6a0\n", passes, draws,
                dispatches, kinds[0], kinds[1], kinds[2]);
    libs_compare::summary(n, differ, 0);
    return differ ? 1 : 0;
}
