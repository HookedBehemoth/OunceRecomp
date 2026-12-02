// The libs/ variant of host.cpp: compares gsys::FoliageGatherDrawer::IsDrawable and Draw (libs/src/gsys/gsys_Foliage.cpp)
// with emu.py's runs of foliage_gather_gate and mesh_drawer_gather_a: w0 (the gate), the call log and the data
// region's bytes after (the draw context's triangle count written back), bitwise. The data region is mapped at
// emu.py's address and used in place; the engine globals F and C are the case's image chunks' values. The entries'
// guest virtual tables are replaced for the run by host classes (agl::ShaderStorageBlock) whose FlushForRead and,
// when the guest slot is not the default, GetAlignment log as emu.py's stubs (the alignment stub's write of the
// default into its vtable replayed: the guest slot written, the entry's host class switched); the job's command
// buffer gets the logging backend. Both are put back before the region is compared.
// Usage: host <cases.bin> <image.bin>
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gsys/gsys_Foliage.h"
#include <cstdlib>
#include "gsys/gsys_Env.h"

// (the test never writes the environment block)
void gsys::RmViewRecord::WriteEnvBlock(s32) { std::abort(); }

namespace {
constexpr uint64_t kImg = 0x80000000, kData = 0x10000000, kDsize = 0x80000;
constexpr uint64_t kAlignGet = 0x80365940, kStubV10 = 0x30000040, kStubV28 = 0x30000050;
constexpr uint64_t kFGlobal = 0x84e42540, kCGlobal = 0x84e9fcb8;
constexpr uint64_t kBindUniform = 0x801a4dd0, kBindList = 0x801a2d70, kBindStorage = 0x801a6a40;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);

uint64_t A(const void* p) { return reinterpret_cast<uint64_t>(p); }
uint64_t q(uint64_t a) { uint64_t v; std::memcpy(&v, reinterpret_cast<const void*>(a), 8); return v; }
uint32_t w(uint64_t a) { uint32_t v; std::memcpy(&v, reinterpret_cast<const void*>(a), 4); return v; }

struct Entry {
    uint32_t id;
    std::vector<uint64_t> v;
    uint64_t ret;
    bool operator==(const Entry& o) const { return id == o.id && v == o.v; }
};
const std::vector<Entry>* g_want = nullptr;
std::vector<Entry> g_got;
uint64_t push(uint32_t id, std::vector<uint64_t> v) {
    const size_t i = g_got.size();
    g_got.push_back({id, std::move(v), 0});
    return g_want && i < g_want->size() ? (*g_want)[i].ret : 0;
}
uint64_t g_F = 0, g_C = 0;

template <class T> uint64_t vptr_of() {
    alignas(16) static T obj;
    uint64_t v;
    std::memcpy(&v, &obj, 8);
    return v;
}

// An entry whose alignment slot is the default (f_ssb_alignment_get: +0x88)
class EntryDefault final : public agl::ShaderStorageBlock {
public:
    void FlushForRead(agl::JobHolder& holder, s32 unk) const override { push(7, {kStubV10, A(this), A(&holder), uint32_t(unk)}); }
};
// An entry whose alignment slot is emu.py's stub (a random word; at times it makes its vtable's slot the default)
class EntryStub final : public agl::ShaderStorageBlock {
public:
    void FlushForRead(agl::JobHolder& holder, s32 unk) const override { push(7, {kStubV10, A(this), A(&holder), uint32_t(unk)}); }
    u32 GetAlignment() const override {
        const uint64_t r = push(8, {kStubV28, A(this)});
        if (r >> 63) switch_to_default(this);
        return uint32_t(r);
    }
    static void switch_to_default(const EntryStub* self);
};

// (the guest vtables of the entries whose host class is set, to put back)
std::vector<std::pair<uint64_t, uint64_t>> g_vptrs;
void EntryStub::switch_to_default(const EntryStub* self) {
    for (const auto& [object, guest] : g_vptrs)
        if (object == A(self)) std::memcpy(reinterpret_cast<void*>(guest + 0x28), &kAlignGet, 8);
    const uint64_t host = vptr_of<EntryDefault>();
    std::memcpy(const_cast<EntryStub*>(self), &host, 8);
}

class Backend final : public nn::gfx::CommandBufferBackend {
public:
    void SetTiledCacheAction(void* p, u32 action) override { push(1, {A(p), action}); }
    void SetTiledCacheTileSize(void* p, u32 width, u32 height) override { push(2, {A(p), width, height}); }
    void DrawMeshTasksIndirect(void* p, u64 address) override { push(3, {A(p), address}); }
    void BindBlendState(void*, const nn::gfx::BlendTargetState*) override {}
    void BindChannelMaskState(void*, const void*) override {}
    void BindColorState(void*, const void*) override {}
    void SetBlendColor(void*, const f32*) override {}
    void BindDepthStencilState(void*, const void*) override {}
    void SetStencilValueMask(void*, u32, u32) override {}
    void SetStencilMask(void*, u32, u32) override {}
    void SetStencilRef(void*, u32, u32) override {}
    void SetDepthBounds(void*, bool, f32, f32) override {}
    void BindPolygonState(void*, const void*) override {}
    void SetPolygonOffsetClamp(void*, f32, f32, f32) override {}
    void BindMultisampleState(void*, const void*) override {}
    void SetSampleMask(void*, u32) override {}
    void SetDepthClamp(void*, bool) override {}
    void SetRasterizerDiscard(void*, bool) override {}
    void SetConservativeRasterEnable(void*, bool) override {}
    void BindProgram(void*, const void*, u32) override {}
    void BindVertexAttribState(void*, s32, const void*) override {}
    void BindVertexStreamState(void*, s32, const void*) override {}
    void BindVertexBuffer(void*, s32, u64, usize) override {}
    void BindUniformBuffer(void*, u32, s32, u64, usize) override {}
    void BindStorageBuffer(void*, u32, s32, u64, usize) override {}
    u64 GetTextureHandle(void*, u32, u32) override { return 0; }
    void BindTexture(void*, u32, s32, u64) override {}
    void DrawElementsInstanced(void*, u32, u32, u64, s32, s32, s32, s32) override {}
};
Backend g_backend;

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
}  // namespace

const gsys::FoliageSystem& gsys::GetFoliageSystem() { return *reinterpret_cast<const FoliageSystem*>(g_F); }
const gsys::TiledCacheSettings& gsys::GetTiledCacheSettings() { return *reinterpret_cast<const TiledCacheSettings*>(g_C); }
void gsys::BindMeshDrawRecord(agl::JobHolder& holder, const MeshDrawRecord& record) { push(4, {A(&holder), A(&record)}); }
void gsys::BindMeshDrawSettings(agl::JobHolder& holder, const MeshDrawRecord& record, const FoliageMeshDrawSettings* pSettings) {
    push(5, {A(&holder), A(&record), A(pSettings)});
}
void gsys::BindMeshUniformBlock(agl::JobHolder& holder, const MeshDrawRecord& record, s32 name, const agl::UniformBlock& block,
                                s32 element) {
    push(6, {kBindUniform, A(&holder), A(&record), uint32_t(name), A(&block), uint32_t(element)});
}
void gsys::BindMeshStorageBlockList(agl::JobHolder& holder, const MeshDrawRecord& record, s32 name, const StorageBlockList& list,
                                    s32 element) {
    push(6, {kBindList, A(&holder), A(&record), uint32_t(name), A(&list), uint32_t(element)});
}
void gsys::BindMeshStorageBlock(agl::JobHolder& holder, const MeshDrawRecord& record, s32 name, const agl::ShaderStorageBlock& block,
                                s32 element) {
    push(6, {kBindStorage, A(&holder), A(&record), uint32_t(name), A(&block), uint32_t(element)});
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kDsize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_data)
        return std::perror("mmap"), 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n = 0, differ = 0, calls = 0;
    if (!rd(f, n)) return 2;
    uint64_t prev_top = kData + kDsize;
    for (uint32_t c = 0; c < n; c++) {
        std::memset(g_data, 0, prev_top - kData);
        uint32_t which, nc;
        if (!rd(f, which) || !rd(f, nc)) return 2;
        for (uint32_t k = 0; k < nc; k++) {
            uint64_t a;
            uint32_t len;
            if (!rd(f, a) || !rd(f, len)) return 2;
            std::vector<uint8_t> b(len);
            if (std::fread(b.data(), 1, len, f) != len) return 2;
            if (a >= kData && a + len <= kData + kDsize) std::memcpy(g_data + (a - kData), b.data(), len);
            else if (a == kFGlobal && len == 8) std::memcpy(&g_F, b.data(), 8);
            else if (a == kCGlobal && len == 8) std::memcpy(&g_C, b.data(), 8);
            else if (a < kImg) return 2;
        }
        uint64_t top, prm[6], w0;
        uint32_t nl;
        if (!rd(f, top) || std::fread(prm, 8, 6, f) != 6 || !rd(f, w0) || !rd(f, nl)) return 2;
        std::vector<Entry> want(nl);
        for (Entry& e : want) {
            uint32_t nv;
            if (!rd(f, e.id) || !rd(f, nv)) return 2;
            e.v.resize(nv);
            if (nv && std::fread(e.v.data(), 8, nv, f) != nv) return 2;
            if (!rd(f, e.ret)) return 2;
        }
        std::vector<uint8_t> expect(g_data, g_data + (top - kData));
        uint32_t nr;
        if (!rd(f, nr)) return 2;
        for (uint32_t k = 0; k < nr; k++) {
            uint64_t a;
            uint32_t len;
            if (!rd(f, a) || !rd(f, len) || std::fread(expect.data() + (a - kData), 1, len, f) != len) return 2;
        }
        g_want = &want;
        g_got.clear();
        // (the entries' host classes; the job's backend)
        const uint64_t self = prm[0], job = prm[4];
        const uint64_t U = q(self + 0x18), P = q(U + 0x340), ents = q(P + 0x1a8);
        const uint32_t nent = w(P + 0x1a0);
        g_vptrs.clear();
        for (uint32_t k = 0; k < nent; k++) {
            const uint64_t e = ents + 0x90ull * k, vt = q(e);
            g_vptrs.push_back({e, vt});
            const uint64_t host = q(vt + 0x28) == kAlignGet ? vptr_of<EntryDefault>() : vptr_of<EntryStub>();
            std::memcpy(reinterpret_cast<void*>(e), &host, 8);
        }
        auto& holder = *reinterpret_cast<agl::JobHolder*>(job);
        uint64_t backend_word;
        std::memcpy(&backend_word, reinterpret_cast<void*>(job + 0x18), 8);
        holder.commandBuffer.SetBackend(&g_backend);

        const auto& drawer = *reinterpret_cast<const gsys::FoliageGatherDrawer*>(self);
        bool w0_ok = true;
        if (which == 0) w0_ok = uint32_t(drawer.gsys::FoliageGatherDrawer::IsDrawable()) == uint32_t(w0);
        else drawer.gsys::FoliageGatherDrawer::Draw(*reinterpret_cast<const gsys::MeshDrawRecord*>(prm[1]), uint32_t(prm[3]));

        std::memcpy(reinterpret_cast<void*>(job + 0x18), &backend_word, 8);
        for (const auto& [e, vt] : g_vptrs) std::memcpy(reinterpret_cast<void*>(e), &vt, 8);
        calls += nl;
        const bool log_ok = g_got == want;
        const bool mem_ok = std::memcmp(g_data, expect.data(), expect.size()) == 0;
        if ((!log_ok || !mem_ok || !w0_ok) && differ++ < 5) {
            std::printf("case %u (%s):%s", c, which ? "drawer" : "gate", w0_ok ? "" : " w0 differs");
            if (!mem_ok)
                for (size_t k = 0, shown = 0; k < expect.size() && shown < 12; k++)
                    if (g_data[k] != expect[k]) std::printf(" +%llx %02x/%02x", (unsigned long long)(kData + k), g_data[k], expect[k]), shown++;
            if (!log_ok) {
                size_t k = 0;
                while (k < g_got.size() && k < want.size() && g_got[k] == want[k]) k++;
                std::printf(" log %zu/%zu, first differ at %zu", g_got.size(), want.size(), k);
                if (k < want.size()) {
                    std::printf(" want id %u [", want[k].id);
                    for (uint64_t x : want[k].v) std::printf(" %llx", (unsigned long long)x);
                    std::printf(" ]");
                }
                if (k < g_got.size()) {
                    std::printf(" got id %u [", g_got[k].id);
                    for (uint64_t x : g_got[k].v) std::printf(" %llx", (unsigned long long)x);
                    std::printf(" ]");
                }
            }
            std::printf("\n");
        }
        prev_top = top;
    }
    std::printf("calls: %u\nfoliage_gather: %u cases, %u differ\n", calls, n, differ);
    return differ ? 1 : 0;
}
