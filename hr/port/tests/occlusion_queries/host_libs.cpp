// The libs/ variant of host.cpp: compares agl::OcclusionQueryContext::DrawQueries (f_80684a40) and
// agl::OcclusionQuerySet::Draw (f_80684b20) with the query objects' default virtuals (libs/src/agl/agl_OcclusionQuery.cpp)
// with the engine's from emu.py: every call in order with its values (the stubs' forms), then the written bytes.
// The data region is used in place (the context, the query set, its objects and views, the holder, program set 134,
// the primitive shapes' meshes and vertex arrays at the engine's layout). Each object gets a host class by its engine
// virtual table: a block by its alignment / bind slots (as tests/view_frustum_cluster's), a query by which of its
// +0x28 .. +0x40 slots are the defaults (a non-default one logs the stub's form and returns its value). The engine
// functions called are declared in libs and defined here in the stubs' forms: f_802a2bf0's pattern and
// draw_state_blend, shader_program_bind, the vertex arrays' binds (the NVN calls the engine inlines, and f_809f0a20),
// the meshes' draws (DrawElements, f_809f0900), nvnBufferGetAddress.
// Build and run: LIBS=1 hr/port/tests/run.sh occlusion_queries [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "agl/agl_OcclusionQuery.h"
#include "port/tests/libs_compare.h"

namespace {
constexpr uintptr_t DATA = 0x10000000, DSIZE = 0x80000;
constexpr uint64_t kUboAlignmentGet = 0x8002a580, kUniformBlockBind = 0x8353e5d0, kStorageBlockBind = 0x834bc160;
constexpr uint64_t kDefaults[4] = {0x8356b630, 0x80684990, 0x80684790, 0x8356b640};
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

uint64_t g_holder, g_mesh, g_quad;
uint64_t cmd() { return q(g_holder + 0xd8); }

class Backend final : public nn::gfx::CommandBufferBackend {
public:
    void BindUniformBuffer(void* p, u32 stage, s32 slot, u64 address, usize size) override {
        log(1, {reinterpret_cast<uint64_t>(p), stage, static_cast<uint32_t>(slot), address, size});
    }
    void BindStorageBuffer(void* p, u32 stage, s32 slot, u64 address, usize size) override {
        log(2, {reinterpret_cast<uint64_t>(p), stage, static_cast<uint32_t>(slot), address, size});
    }
    void SetPointSize(void* p, f32 size) override { log(21, {A(p), fbits(size)}); }
    void ResetCounter(void* p) override { log(22, {A(p), 1}); }
    void ReportCounter(void* p, u64 address) override { log(23, {A(p), 1, address}); }
    void Barrier(void* p, u32 bits) override { log(24, {A(p), bits}); }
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

// A query whose engine slots +0x28 .. +0x40 are not all the defaults: bit k of M set, slot k logs the stub's form
template <unsigned M>
class QueryKind final : public agl::OcclusionQuery {
public:
    bool Test(const void* pViewArg) const override {
        if (!(M & 1)) return agl::OcclusionQuery::Test(pViewArg);
        log(25, {A(this), A(pViewArg)});
        return q(A(this) + 0x40) & 1;
    }
    const agl::ShaderProgram* GetProgram() const override {
        if (!(M & 2)) return agl::OcclusionQuery::GetProgram();
        log(26, {A(this)});
        return reinterpret_cast<const agl::ShaderProgram*>(q(A(this) + 0x48));
    }
    void Bind(agl::JobHolder& holder, const agl::UniformBlock& viewBlock) const override {
        if (!(M & 4)) return agl::OcclusionQuery::Bind(holder, viewBlock);
        log(27, {A(this), A(&holder), A(&viewBlock)});
    }
    void Draw(agl::JobHolder& holder, const agl::UniformBlock& objectsBlock, s32 index) const override {
        if (!(M & 8)) return agl::OcclusionQuery::Draw(holder, objectsBlock, index);
        log(28, {A(this), A(&holder), A(&objectsBlock), uint32_t(index)});
    }
};

template <class T> uint64_t vptr_of() {
    alignas(16) static T obj;
    uint64_t v;
    std::memcpy(&v, &obj, 8);
    return v;
}
template <unsigned... M> uint64_t query_vptr(unsigned m, std::integer_sequence<unsigned, M...>) {
    static const uint64_t table[] = {vptr_of<QueryKind<M>>()...};
    return table[m];
}
void give_query_class(uint64_t object) {
    const uint64_t vt = q(object);
    unsigned m = 0;
    for (unsigned k = 0; k < 4; k++)
        if (q(vt + 0x28 + 8 * k) != kDefaults[k]) m |= 1u << k;
    const uint64_t host = query_vptr(m, std::make_integer_sequence<unsigned, 16>{});
    std::memcpy(reinterpret_cast<void*>(object), &host, 8);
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

agl::ShaderProgram g_entry;
}  // namespace

const agl::ShaderProgram* agl::GetSystemShaderProgram(s32 index) {
    if (index != SystemShaderProgram::kOcclusionQuery) { std::puts("unexpected system program"); std::exit(2); }
    return &g_entry;
}
const agl::PrimitiveShapeMeshes& agl::GetPrimitiveShapeMeshes() {
    return *reinterpret_cast<const PrimitiveShapeMeshes*>(g_mesh);
}
const agl::PrimitiveShapeVertexArrays& agl::GetPrimitiveShapeVertexArrays() {
    return *reinterpret_cast<const PrimitiveShapeVertexArrays*>(g_quad);
}
void agl::ShaderProgram::Activate(JobHolder& holder) const { log(17, {A(this), A(&holder)}); }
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
void agl::VertexArray::BindAttributes(JobHolder&) const {
    log(3, {cmd(), 0x10, A(this) + 0x11c});
    log(4, {cmd(), 0x10, A(this) + 0x160});
}
void agl::VertexArray::BindBuffers(JobHolder& holder) const { log(29, {A(this), A(&holder)}); }
void agl::VertexArray::Bind(JobHolder& holder) const {
    BindAttributes(holder);
    const uint64_t va = A(this);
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
void agl::IndexStream::DrawInstances(JobHolder& holder, u32 firstInstance, u32 instanceCount) const {
    log(30, {A(this), A(&holder), firstInstance, instanceCount});
}
u64 nvn::Buffer::GetAddress() const {
    log(5, {A(this)});
    return gaddr(A(this));
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(D, DSIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != D) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    Backend backend;
    const uint32_t n = rd32();
    uint32_t differ = 0, kinds[2] = {}, draws = 0, specials = 0, reports = 0, binds = 0;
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
        // params {kind, Q or S, holder, view element or v, x3, S, the program set, M, G}
        const uint32_t kind = uint32_t(p[0]);
        kinds[kind & 1]++;
        g_holder = p[2], g_mesh = p[7], g_quad = p[8];
        g_entry.pVariations = reinterpret_cast<const agl::ShaderProgramVariations*>(p[6]);
        const uint64_t S = p[5];
        auto* pSet = reinterpret_cast<agl::OcclusionQuerySet*>(S);
        give_block_class(S + 0x18);
        const uint32_t v = kind == 0 ? *reinterpret_cast<const uint8_t*>(p[3] + 8) : uint32_t(p[3]);
        const uint32_t views = w(S + 0xa0);
        give_block_class(q(S + 0xa8) + 0xa0ull * (v < views ? v : 0) + 0x18);
        for (int32_t i = 0; i < int32_t(w(S + 8)); i++) give_query_class(q(q(S + 0x10) + 8ull * uint64_t(i)));
        auto* holder = reinterpret_cast<agl::JobHolder*>(g_holder);
        holder->commandBuffer.SetBackend(&backend);
        g_log.clear();
        if (kind == 0) {
            reinterpret_cast<agl::OcclusionQueryContext*>(p[1])->DrawQueries(
                *holder, *reinterpret_cast<const agl::OcclusionDepthView*>(p[3]), (p[4] & 1) != 0);
        } else {
            const bool drawn = pSet->Draw(*holder, uint32_t(p[3]), (p[4] & 1) != 0);
            log(98, {uint64_t(drawn)});
        }
        for (const Entry& e : want) {
            draws += e.id == 7, specials += e.id == 30, reports += e.id == 23, binds += e.id == 1 || e.id == 2 || e.id == 9;
            if (e.id != 99) continue;
            const uint64_t a = e.v[0], len = e.v[1];
            std::vector<uint64_t> vv{a, len};
            std::vector<uint8_t> b((len + 7) & ~7ull, 0);
            std::memcpy(b.data(), reinterpret_cast<const void*>(a), len);
            for (size_t o = 0; o < b.size(); o += 8) { uint64_t x; std::memcpy(&x, &b[o], 8); vv.push_back(x); }
            log(99, vv);
        }
        if (g_log == want) continue;
        if (differ++ < 5) {
            std::printf("case %u (kind %u) differs: engine %zu calls, libs %zu\n", ci, kind, want.size(), g_log.size());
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
    std::printf("calls: %u draws, %u special binds, %u reports, %u block binds; %u f_80684a40, %u f_80684b20\n", draws,
                specials, reports, binds, kinds[0], kinds[1]);
    libs_compare::summary(n, differ, 0);
    return differ ? 1 : 0;
}
