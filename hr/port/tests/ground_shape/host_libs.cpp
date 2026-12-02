// tera::Drawable::DrawShape (libs/src/tera/tera_GroundShape.cpp) against the engine's terrain shape drawer (emu.py). The
// case's objects are mapped at the emulation's addresses; the host gives the meshes and blocks its own classes (vtables)
// and the context its own job. Compared: the NVN calls and overridden virtuals in order, and every object afterwards
// (the float blocks within tolerance, the rest exactly). An engine call that binds a texture handle gets it once and
// libs per stage: the handles are compared, not the calls that make them.
// Build and run: LIBS=1 hr/port/tests/run.sh ground_shape [seed]
#include <sys/mman.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <vector>

#include "port/tests/libs_compare.h"
#include "tera/tera_GroundDraw.h"

namespace {
constexpr uint64_t kData = 0x10000000, kDataSize = 0x100000, kCmd = 0x1c003000;
template <class T> T* at(uint64_t a) { return reinterpret_cast<T*>(a); }
template <class T> uint64_t A(T* p) { return reinterpret_cast<uint64_t>(p); }
using Call = std::array<uint64_t, 9>;
std::vector<Call> g_log;
void log(uint64_t tag, std::initializer_list<uint64_t> args) {
    Call c{tag};
    size_t i = 1;
    for (uint64_t v : args) c[i++] = v;
    g_log.push_back(c);
}
uint32_t u(s32 v) { return static_cast<uint32_t>(v); }
[[noreturn]] void unexpected() { std::puts("unexpected call"); std::exit(2); }

class Backend final : public nn::gfx::CommandBufferBackend {
public:
    u64 GetTextureHandle(void*, u32 t, u32 s) override { return t | u64(s) << 32; }
    void BindTexture(void* c, u32 stage, s32 slot, u64 h) override { log(2, {A(c), stage, u(slot), h}); }
    void BindUniformBuffer(void* c, u32 stage, s32 slot, u64 a, usize n) override { log(3, {A(c), stage, u(slot), a, n}); }
    void BindStorageBuffer(void* c, u32 stage, s32 slot, u64 a, usize n) override { log(4, {A(c), stage, u(slot), a, n}); }
    void SetPrimitiveRestart(void* c, bool e, u32 i) override { log(5, {A(c), e, i}); }
    void DrawElementsInstanced(void* c, u32 mode, u32 type, u64 a, s32 n, s32 bv, s32 ni, s32 bi) override {
        log(6, {A(c), mode, type, u(n), a, u(bv), u(bi), u(ni)});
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
};

// The classes whose overridden virtuals the emulation's stubs stand for (a mesh's bit k set: its k-th override)
template <unsigned M> struct Mesh final : tera::GridMesh {
    s32 Draw(agl::JobHolder* job, s32 bi) override {
        if (!(M & 1)) return GridMesh::Draw(job, bi);
        log(7, {A(this), u(bi)});
        return s32(unk_18);
    }
    s32 DrawElements(agl::JobHolder* job, s32 first, s32 n, u32 ni, s32 bv, s32 bi) override {
        if (!(M & 2)) return GridMesh::DrawElements(job, first, n, ni, bv, bi);
        log(8, {A(this), u(first), u(n), ni, u(bv), u(bi)});
        return n + 5;
    }
    void BeginPrimitiveRestart(agl::JobHolder* job) override {
        if (!(M & 4)) return GridMesh::BeginPrimitiveRestart(job);
        log(9, {A(this)});
    }
    void EndPrimitiveRestart(agl::JobHolder* job) override {
        if (!(M & 8)) return GridMesh::EndPrimitiveRestart(job);
        log(10, {A(this)});
    }
    u32 GetCellsX() const override { return M & 16 ? 32 : GridMesh::GetCellsX(); }
};
template <unsigned K> struct Block final : agl::UniformBlock {
    u32 GetAlignment() const override { return K < 2 ? 0x100 : 0x40; }
    void BindStage(nn::gfx::CommandBuffer* c, nvn::ShaderStage stage, s32 slot, u64 a, usize n) const override {
        if (K == 1) log(11, {A(this), A(c->GetNativeCommandBuffer()), uint32_t(stage), u(slot), a, n});
        else if (K == 2) c->SetUnorderedAccessBuffer(slot, agl::ToGfxShaderStage(stage), nn::gfx::GpuAddress(a), n);
        else UniformBlock::BindStage(c, stage, slot, a, n);
    }
};
template <class T> uint64_t vptr_of() {
    static T object{};
    uint64_t v;
    std::memcpy(&v, &object, 8);
    return v;
}
template <unsigned... M> uint64_t mesh_vptr(unsigned k, std::integer_sequence<unsigned, M...>) {
    static const uint64_t table[] = {vptr_of<Mesh<M>>()...};
    return table[k];
}
uint64_t vptr(uint32_t what, uint32_t kind) {
    if (what == 1) return mesh_vptr(kind, std::make_integer_sequence<unsigned, 32>{});
    const uint64_t t[] = {vptr_of<Block<0>>(), vptr_of<Block<1>>(), vptr_of<Block<2>>(), vptr_of<Block<3>>()};
    return t[kind];
}
uint32_t crc(const void* p, size_t n) {
    uint32_t c = ~0u;
    for (size_t i = 0; i < n; i++) {
        c ^= static_cast<const uint8_t*>(p)[i];
        for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xedb88320u : 0);
    }
    return ~c;
}
const tera::DrawGlobals* g_globals;
const tera::TerrainManager* g_manager;
const agl::JobHolder* g_job;

FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
}  // namespace

void agl::DrawState::Apply(JobHolder& holder) const { log(12, {crc(this, sizeof *this), &holder == g_job}); }
namespace tera {
void RestoreDrawState(agl::DrawContext* ctx) { log(13, {A(ctx)}); }
u64 IndexBuffer::GetBufferAddress() const { u64 v; std::memcpy(&v, buffer, 8); return v; }
const DrawGlobals* DrawGlobals::GetInstance() { return g_globals; }
const TerrainManager* TerrainManager::GetInstance() { return g_manager; }
DrawerUnit* DrawerUnit::CastFrom(SceneView* view) { return static_cast<DrawerUnit*>(view); }
GroundStage* GroundStage::CastFrom(void* stage) { return static_cast<GroundStage*>(stage); }
u32 Thread::GetCoreTlsSlot() { return 0; }
u64 Thread::GetTlsValue(u32) { unexpected(); }
s32 Thread::GetCurrentCoreNumber() { unexpected(); }
}  // namespace tera

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    if (mmap(at<void>(kData), kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != at<void>(kData)) return 2;
    Backend backend;
    agl::JobHolder job;
    job.commandBuffer.SetBackend(&backend);
    job.commandBuffer.SetNativeCommandBuffer(at<void>(kCmd));
    g_job = &job;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, inexact = 0, calls = 0, drawn = 0;
    std::vector<uint8_t> want(kDataSize);
    for (uint32_t c = 0; c < n; c++) {
        std::memset(at<void>(kData), 0, kDataSize);
        const uint32_t top = get<uint32_t>();
        auto pages = [&](uint8_t* to) {
            for (uint32_t k = get<uint32_t>(); k; k--) { const uint32_t o = get<uint32_t>(); rd(to + o, 256); }
        };
        pages(at<uint8_t>(kData));
        std::memcpy(want.data(), at<void>(kData), kDataSize);
        const auto drawable = get<uint64_t>(), w1 = get<uint64_t>(), args = get<uint64_t>(), globals = get<uint64_t>(), manager = get<uint64_t>(), def = get<uint64_t>();
        rd(tera::g_ExtraDescriptorIds, 3);
        uint8_t pad[5];
        rd(pad, 5);
        const auto ctx = get<uint64_t>();
        struct Class { uint64_t address; uint32_t what, kind; };
        std::vector<Class> classes(get<uint32_t>());
        rd(classes.data(), classes.size() * sizeof(Class));
        std::vector<Call> log(get<uint32_t>());
        rd(log.data(), log.size() * sizeof(Call));
        pages(want.data());
        // (the host's vtables and job for the run, the engine's after it)
        std::vector<std::pair<uint64_t, uint64_t>> swapped;
        auto swap = [&](uint64_t a, uint64_t v) { swapped.push_back({a, *at<uint64_t>(a)}), *at<uint64_t>(a) = v; };
        for (const Class& k : classes) swap(k.address, vptr(k.what, k.kind));
        swap(ctx + 0x28, A(&job));
        g_globals = at<tera::DrawGlobals>(globals), g_manager = at<tera::TerrainManager>(manager);
        tera::Descriptor::SetDefault(at<tera::Descriptor>(def));
        g_log.clear();
        at<tera::Drawable>(drawable)->DrawShape(uint32_t(w1), *at<tera::DrawArgs>(args));
        for (auto [a, v] : swapped) *at<uint64_t>(a) = v;

        bool ok = g_log == log, exact = true;
        if (!ok && bad < 5) {
            size_t i = 0;
            while (i < log.size() && i < g_log.size() && g_log[i] == log[i]) i++;
            std::printf("case %u: call %zu of %zu / %zu\n", c, i, g_log.size(), log.size());
            for (auto* l : {&g_log, &log})
                if (i < l->size()) { for (uint64_t v : (*l)[i]) std::printf(" %llx", (unsigned long long)v); std::puts(""); }
        }
        // (the words of the blocks' mappings are floats; nothing else the drawer writes is)
        for (uint32_t o = 0; o < top; o += 4) {
            uint32_t g, w;
            std::memcpy(&g, at<uint8_t>(kData) + o, 4), std::memcpy(&w, want.data() + o, 4);
            if (g == w) continue;
            exact = false;
            bool mapped = false;
            for (const Class& k : classes) {
                if (k.what != 0) continue;
                const uint64_t start = *at<uint64_t>(*at<uint64_t>(*at<uint64_t>(k.address + 0x38) + 0x10) + 0x100);
                const uint64_t align = k.kind < 2 ? 0x100 : 0x40, stride = (*at<uint32_t>(k.address + 0x40) + align - 1) & ~(align - 1);
                const uint64_t copies = (*at<uint8_t>(k.address + 0x4a) >> 4) + 1;
                mapped |= kData + o >= start && kData + o < start + stride * *at<uint16_t>(k.address + 0x48) * copies + 0x40;
            }
            if (mapped && libs_compare::near(g, w)) continue;
            if (ok && bad < 5) std::printf("case %u: at %x: %08x / %08x\n", c, o, g, w);
            ok = false;
            break;
        }
        bad += !ok, inexact += ok && !exact, calls += log.size(), drawn += log.size() > 2;
    }
    std::printf("%u cases (%u drawn, %u calls): %u differ, %u within tolerance\n", n, drawn, calls, bad, inexact);
    return bad != 0;
}
