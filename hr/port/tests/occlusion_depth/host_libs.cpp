// The libs/ variant of host.cpp: compares agl::DepthBufferEx::DrawOcclusionDepth (libs/src/agl/agl_OcclusionDepth.cpp,
// with depth_grid_pass_bind's agl::DepthBufferEx::BindDepthGrid and the blocks' binds) with the engine's
// pass_occlusion_depth 0x802ad740 from emu.py: every call in order with its values (the stubs' forms).
// The data region is used in place (DBX, the holder, the programs, the quad geometry and mesh at the engine's layout).
// The engine functions the pass calls are declared in libs and defined here in the stubs' forms: dta_alloc / dta_free,
// the targets' set-up (f_80264e70 fills the depth view's size, dimension and level from the case, as emu.py's stub),
// draw_viewport_scissor, pass_rt_setup, the draw state (f_802a2bf0's stub pattern, draw_state_blend), the program
// bind, the quad's vertex array bind and draws (the NVN calls the engine inlines, from the case's memory), the
// callback and the render buffer's end (no call in the log). The engine's stack objects (the render buffer, the
// viewport, the two views) are logged by their frame offsets: a libs object takes its role's offset when first passed
// (its own kind), any other object of the kind a distinct value.
// Degenerate: the view block (an agl::UniformBlock, 0x88 bytes) given a storage alignment class reads its +0x88, the
// work block's virtual table word, which the run replaces: such cases are counted apart when they differ.
// Build and run: LIBS=1 hr/port/tests/run.sh occlusion_depth [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

#include "agl/agl_Draw.h"
#include "agl/agl_OcclusionDepth.h"
#include "port/tests/libs_compare.h"

namespace {
constexpr uintptr_t DATA = 0x10000000, DSIZE = 0x80000;
constexpr uint64_t kUboAlignmentGet = 0x8002a580, kUniformBlockBind = 0x8353e5d0, kStorageBlockBind = 0x834bc160;
constexpr uint64_t kFrame = uint64_t(-0x3c0);
constexpr uint64_t kTarget = kFrame + 0xe0, kViewport = kFrame + 0xb8, kDepthView = kFrame + 0x148,
                   kColourView = kFrame + 0x250;
uint8_t* const D = reinterpret_cast<uint8_t*>(DATA);
FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
uint64_t q(uint64_t a) { uint64_t v; std::memcpy(&v, reinterpret_cast<const void*>(a), 8); return v; }
uint32_t w(uint64_t a) { uint32_t v; std::memcpy(&v, reinterpret_cast<const void*>(a), 4); return v; }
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
    uint64_t dbx, holder, cb, x3, prog, mesh, quad, mode, dta, blocks[2], fields;
    uint32_t nextBlock;
};
Case g_c;
uint64_t cmd() { return q(g_c.holder + 0xd8); }

// The stack objects' roles: the first object of a kind its role's offset, any other a distinct value
std::map<uint64_t, uint64_t> g_roles;
uint64_t role(const void* p, uint64_t first) {
    if (auto it = g_roles.find(A(p)); it != g_roles.end()) return it->second;
    for (const auto& [ptr, r] : g_roles)
        if (r == first) return g_roles[A(p)] = first ^ 0x5a5a000000000000ull;
    return g_roles[A(p)] = first;
}
std::vector<uint64_t> tvp(const agl::RenderBuffer& rb, const agl::Viewport& vp) {
    const agl::RenderTargetDepth* pDepth = rb.GetRenderTargetDepth();
    return {fbits(rb.GetVirtualWidth()), fbits(rb.GetVirtualHeight()), fbits(rb.GetPhysicalArea()[2]),
            fbits(rb.GetPhysicalArea()[3]), uint64_t(rb.GetRenderTargetColor(0) != nullptr),
            pDepth ? role(pDepth, kDepthView) : 0, fbits(vp.bounds.x0), fbits(vp.bounds.y0), fbits(vp.bounds.x1),
            fbits(vp.bounds.y1), uint32_t(vp.bounds.mode), fbits(vp.bounds.depthNear), fbits(vp.bounds.depthFar)};
}

class Backend final : public nn::gfx::CommandBufferBackend {
public:
    void BindUniformBuffer(void* p, u32 stage, s32 slot, u64 address, usize size) override {
        log(1, {reinterpret_cast<uint64_t>(p), stage, static_cast<uint32_t>(slot), address, size});
    }
    void BindStorageBuffer(void* p, u32 stage, s32 slot, u64 address, usize size) override {
        log(2, {reinterpret_cast<uint64_t>(p), stage, static_cast<uint32_t>(slot), address, size});
    }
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
// Returns whether the block reads its alignment from +0x88
bool give_host_class(uint64_t object) {
    const uint64_t vt = q(object), align = q(vt + 0x28), bind = q(vt + 0x50);
    const bool uniformAlign = align == kUboAlignmentGet;
    uint64_t host;
    if (bind == kUniformBlockBind && uniformAlign) host = vptr_of<UniformKind>();
    else if (bind == kStorageBlockBind && !uniformAlign) host = vptr_of<StorageKind>();
    else if (uniformAlign) host = vptr_of<VirtualUniformKind>();
    else host = vptr_of<VirtualStorageKind>();
    std::memcpy(reinterpret_cast<void*>(object), &host, 8);
    return !uniformAlign;
}

agl::ShaderProgramVariations g_entryVariations;
agl::ShaderProgram g_entry;
}  // namespace

agl::DynamicTextureAllocator* agl::GetDynamicTextureAllocator() {
    return reinterpret_cast<DynamicTextureAllocator*>(g_c.dta);
}
s32 agl::GetViewportMode() { return s32(g_c.mode); }
const agl::PrimitiveShapeMeshes& agl::GetPrimitiveShapeMeshes() {
    return *reinterpret_cast<const PrimitiveShapeMeshes*>(g_c.mesh);
}
const agl::PrimitiveShapeVertexArrays& agl::GetPrimitiveShapeVertexArrays() {
    return *reinterpret_cast<const PrimitiveShapeVertexArrays*>(g_c.quad);
}
const agl::ShaderProgram* agl::GetSystemShaderProgram(s32 index) {
    if (index != SystemShaderProgram::kOcclusionDepth) { std::puts("unexpected system program"); std::exit(2); }
    return &g_entry;
}
void agl::ShaderProgram::Activate(JobHolder& holder) const { log(17, {A(this), A(&holder)}); }
agl::TextureData* agl::AllocDynamicTexture(DynamicTextureAllocator* pAllocator, JobHolder& holder,
                                           const DynamicTextureDesc& desc, u32 count) {
    std::vector<uint64_t> v{A(pAllocator), A(&holder)};
    uint8_t name[48] = {};
    std::strncpy(reinterpret_cast<char*>(name), desc.pName, 47);
    for (int i = 0; i < 6; i++) { uint64_t x; std::memcpy(&x, name + 8 * i, 8); v.push_back(x); }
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
void agl::RenderTargetDepth::ApplyTextureData(const TextureData* pData, u32 mipLevel, u32 layer) {
    log(11, {role(this, kDepthView), A(pData), mipLevel, layer});
    m_Width = uint16_t(g_c.fields);
    m_Height = uint16_t(g_c.fields >> 16);
    m_ImageDimension = uint16_t(g_c.fields >> 32);
    m_MipLevel = uint8_t(g_c.fields >> 48);
    m_TextureId = -1;
}
void agl::RenderTargetColor::ApplyTextureData(const TextureData* pData, u32 mipLevel, u32 layer) {
    log(12, {role(this, kColourView), A(pData), mipLevel, layer});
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
void agl::RenderBuffer::End(JobHolder&) const {}
void agl::OcclusionDepthCallback::Invoke(const OcclusionDepthCallbackArg& arg) {
    log(18, {A(this), A(arg.pHolder), A(arg.pDepthBuffer), A(arg.pViewElement), uint64_t(arg.hasColorTarget)});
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
void agl::IndexStream::DrawInstanced(JobHolder&, s32 baseVertex, s32 baseInstance, u32 instanceCount) const {
    log(5, {A(&buffer)});
    log(8, {cmd(), primitive, indexType, indexCount, gaddr(A(&buffer)), uint32_t(baseVertex), uint32_t(baseInstance),
            instanceCount});
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(D, DSIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != D) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    g_entry.pVariations = &g_entryVariations;
    Backend backend;
    const uint32_t n = rd32();
    uint32_t differ = 0, degenerate = 0, colour = 0, drawn = 0, instanced = 0;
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
        g_c = {p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7], p[8], {p[9], p[10]}, p[11], 0};
        g_roles.clear();
        g_entryVariations.pDefault = reinterpret_cast<const agl::ShaderProgram*>(g_c.prog);
        const uint64_t dbx = g_c.dbx;
        const bool viewStorage = give_host_class(dbx + 0x2a98);
        give_host_class(dbx + 0x2b20);
        give_host_class(dbx + 0x2bb0 + 0x90 * uint64_t(*reinterpret_cast<const uint8_t*>(dbx + 0x14)));
        auto* holder = reinterpret_cast<agl::JobHolder*>(g_c.holder);
        holder->commandBuffer.SetBackend(&backend);
        g_log.clear();
        reinterpret_cast<agl::DepthBufferEx*>(dbx)->DrawOcclusionDepth(
            *holder, *reinterpret_cast<agl::OcclusionDepthCallback*>(g_c.cb), reinterpret_cast<void*>(g_c.x3));
        for (const Entry& e : want) colour += e.id == 12, drawn += e.id == 7, instanced += e.id == 8;
        if (g_log == want) continue;
        if (viewStorage) {
            degenerate++;
            continue;
        }
        if (differ++ < 5) {
            std::printf("case %u differs: engine %zu calls, libs %zu\n", ci, want.size(), g_log.size());
            for (size_t i = 0; i < std::max(want.size(), g_log.size()); i++) {
                auto pr = [](const std::vector<Entry>& l, size_t i) {
                    if (i >= l.size()) return std::printf(" -");
                    std::printf(" %u:", l[i].id);
                    for (uint64_t v : l[i].v) std::printf(" %llx", static_cast<unsigned long long>(v));
                    return 0;
                };
                std::printf("  [%zu] engine", i), pr(want, i), std::printf(" | libs"), pr(g_log, i), std::printf("\n");
            }
        }
    }
    std::printf("calls: %u colour targets, %u draws, %u instanced draws; degenerate: %u (a storage alignment class on "
                "the view block)\n", colour, drawn, instanced, degenerate);
    libs_compare::summary(n - degenerate, differ, 0);
    return differ ? 1 : 0;
}
