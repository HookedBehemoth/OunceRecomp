// The libs/ variant of host.cpp: compares agl::DispatchViewFrustumCluster (libs/src/agl/agl_ViewFrustumCluster.cpp,
// with agl::UniformBlock / ShaderStorageBlock's binds and nn::gfx::CommandBuffer) with the engine's
// view_frustum_cluster_dispatch 0x80295f30 from emu.py: every call in order (the NVN uniform / storage binds, the
// dispatches, the barriers, the program binds, the objects' virtual bind and barrier), values exact.
// The data region is used in place (the cluster object, the blocks, the programs at the engine's layout). The blocks'
// virtual tables are the engine's (emu.py's three classes: agl::UniformBlock's slots, ShaderStorageBlock's, one with a
// virtual bind); each block gets the host class of its class for the run. The system program table's entry
// (GetSystemShaderProgram) is a host object whose variations hold emu.py's program; ShaderProgram::Activate (the
// engine's shader_program_bind, not ported) logs. Degenerate: a header block of the storage class (the engine's is a
// uniform block) reads the next block's virtual table word as its alignment; the run replaces that word.
// Build and run: LIBS=1 hr/port/tests/run.sh view_frustum_cluster [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "agl/agl_Draw.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_ViewFrustumCluster.h"
#include "port/tests/libs_compare.h"

namespace {
constexpr uintptr_t DATA = 0x10000000, DSIZE = 0x80000;
constexpr uint64_t kUboAlignmentGet = 0x8002a580, kUniformBlockBind = 0x8353e5d0, kStorageBlockBind = 0x834bc160;
uint8_t* const D = reinterpret_cast<uint8_t*>(DATA);
FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
uint64_t q(uint64_t a) { uint64_t v; std::memcpy(&v, reinterpret_cast<const void*>(a), 8); return v; }

struct Entry {
    uint32_t id;
    std::vector<uint64_t> v;
    bool operator==(const Entry&) const = default;
};
std::vector<Entry> g_log;
void log(uint32_t id, std::vector<uint64_t> v) { g_log.push_back({id, std::move(v)}); }
uint64_t g_ctx = 0;

class Backend final : public nn::gfx::CommandBufferBackend {
public:
    void BindUniformBuffer(void* p, u32 stage, s32 slot, u64 address, usize size) override {
        log(1, {reinterpret_cast<uint64_t>(p), stage, static_cast<uint32_t>(slot), address, size});
    }
    void BindStorageBuffer(void* p, u32 stage, s32 slot, u64 address, usize size) override {
        log(2, {reinterpret_cast<uint64_t>(p), stage, static_cast<uint32_t>(slot), address, size});
    }
    void DispatchCompute(void* p, s32 x, s32 y, s32 z) override {
        log(3, {reinterpret_cast<uint64_t>(p), static_cast<uint32_t>(x), static_cast<uint32_t>(y), static_cast<uint32_t>(z)});
    }
    void Barrier(void* p, u32 bits) override { log(4, {reinterpret_cast<uint64_t>(p), bits}); }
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

// The blocks' classes: each logs the virtual barrier (+0x58) as emu.py's stub does
class TestBlock : public agl::ShaderStorageBlock {
public:
    void Barrier(agl::JobHolder&, const BarrierOption& option) const override {
        log(6, {reinterpret_cast<uint64_t>(this), g_ctx, static_cast<uint64_t>(option.flags) << 32 | option.unk00});
    }
};
class UniformKind final : public TestBlock {
public:
    u32 GetAlignment() const override { return agl::kUniformBlockAlignment; }
    void BindStage(nn::gfx::CommandBuffer* pCmd, nvn::ShaderStage stage, s32 slot, u64 address, usize size) const override {
        agl::UniformBlock::BindStage(pCmd, stage, slot, address, size);
    }
};
class StorageKind final : public TestBlock {};
class VirtualBindKind final : public TestBlock {
public:
    u32 GetAlignment() const override { return agl::kUniformBlockAlignment; }
    void BindStage(nn::gfx::CommandBuffer* pCmd, nvn::ShaderStage stage, s32 slot, u64 address, usize size) const override {
        log(7, {reinterpret_cast<uint64_t>(this), reinterpret_cast<uint64_t>(pCmd->GetNativeCommandBuffer()),
                static_cast<uint32_t>(stage), static_cast<uint32_t>(slot), address, size});
    }
};
template <class T> uint64_t vptr_of() {
    alignas(16) static T obj;
    uint64_t v;
    std::memcpy(&v, &obj, 8);
    return v;
}
// Returns whether the object was given the storage class
bool give_host_class(uint64_t object) {
    if (!object) return false;
    const uint64_t vt = q(object), align = q(vt + 0x28), bind = q(vt + 0x50);
    uint64_t host;
    if (bind == kUniformBlockBind && align == kUboAlignmentGet) host = vptr_of<UniformKind>();
    else if (bind == kStorageBlockBind && align != kUboAlignmentGet) host = vptr_of<StorageKind>();
    else if (align == kUboAlignmentGet) host = vptr_of<VirtualBindKind>();
    else { std::puts("unexpected block class"); std::exit(2); }
    std::memcpy(reinterpret_cast<void*>(object), &host, 8);
    return host == vptr_of<StorageKind>();
}

agl::ShaderProgramVariations g_entryVariations;
agl::ShaderProgram g_entry;
}  // namespace

const agl::ShaderProgram* agl::GetSystemShaderProgram(s32 index) {
    if (index != SystemShaderProgram::kViewFrustumCluster) { std::puts("unexpected system program"); std::exit(2); }
    return &g_entry;
}
void agl::ShaderProgram::Activate(JobHolder&) const { log(5, {reinterpret_cast<uint64_t>(this)}); }

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(D, DSIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != D) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    g_entry.pVariations = &g_entryVariations;
    Backend backend;
    const uint32_t n = rd32();
    uint32_t differ = 0, calls = 0, degenerate = 0;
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
        uint64_t p[4];
        rd(p, sizeof p);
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
        const uint64_t a0 = p[0];
        g_ctx = p[1];
        g_entryVariations.pDefault = reinterpret_cast<const agl::ShaderProgram*>(p[2]);
        give_host_class(q(a0 + 0x420));
        give_host_class(q(a0 + 0x428));
        // (the header block is an agl::UniformBlock (0x88 bytes); given the storage class, its alignment +0x88 is the
        // index block's virtual table word, which the run replaces: such cases are counted apart when they differ)
        const bool headerStorage = give_host_class(a0 + 0x430);
        give_host_class(a0 + 0x4b8);
        give_host_class(a0 + 0x548);
        if (const uint64_t h = p[3]) give_host_class(h + 0x2bb0 + 0x90 * uint64_t(*reinterpret_cast<const uint8_t*>(h + 0x13)));
        auto* holder = reinterpret_cast<agl::JobHolder*>(g_ctx);
        holder->commandBuffer.SetBackend(&backend);
        g_log.clear();
        agl::DispatchViewFrustumCluster(*reinterpret_cast<agl::ViewFrustumCluster*>(a0), *holder);
        calls += uint32_t(want.size());
        if (g_log == want) continue;
        if (headerStorage) {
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
    std::printf("calls: %u engine calls; degenerate: %u (a storage class on the header block)\n", calls, degenerate);
    libs_compare::summary(n - degenerate, differ, 0);
    return differ ? 1 : 0;
}
