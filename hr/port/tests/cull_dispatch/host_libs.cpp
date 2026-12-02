// The libs/ variant (the only host: the port, hr/port/foliage/cull_dispatch.cpp, has none): compares
// gsys::FoliageCullContext::DispatchUnifiedDrawList, DispatchImpostorMeshes, DispatchDrawLists and
// DispatchGridDrawLists (libs/src/gsys/gsys_Foliage.cpp) with
// the engine's functions (emu.py). The case's region is mapped at the emulator's
// address and used in place (C, the scene, the mesh objects, the stage parameters, the shader table, the blocks, F,
// Z0, X, FB at the engine's layouts; the singletons' accessors return the case's objects). The draw lists' blocks'
// guest virtual tables are replaced by host classes (agl::ShaderStorageBlock) whose slots log as emu.py's stubs where
// the guest slot is a stub and run libs' defaults where it is the image's; the command holder gets a logging backend
// (Barrier, DispatchCompute, DispatchComputeIndirect); the engine functions (the binds, the gather queue, the
// parameter cast from the case's table) write the stubs' lines; the two logs and the final Env word must be identical.
// Build and run: LIBS=1 hr/port/tests/run.sh cull_dispatch [seed]
#include <sys/mman.h>

#include <cinttypes>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "gsys/gsys_Env.h"
#include "gsys/gsys_EnvUniformBlock.h"
#include "gsys/gsys_Foliage.h"

namespace {

constexpr uint64_t kD = 0x10000000, kRS = 0x20000;
constexpr uint64_t kNvnCmd = 0x7777000012340000ull;
constexpr uint64_t kDefFlush = 0x834bc090, kDefAlign = 0x80365940, kDefBarrier = 0x834bc040;
uint8_t* const g_region = reinterpret_cast<uint8_t*>(kD);

uint64_t A(const void* p) { return reinterpret_cast<uint64_t>(p); }
uint64_t q(uint64_t a) { uint64_t v; std::memcpy(&v, reinterpret_cast<const void*>(a), 8); return v; }
uint32_t w(uint64_t a) { uint32_t v; std::memcpy(&v, reinterpret_cast<const void*>(a), 4); return v; }

std::string g_log;
std::vector<uint32_t> g_aligns;
size_t g_nextAlign = 0;
uint64_t g_F = 0, g_Z0 = 0, g_X = 0, g_FB = 0, g_query = 0;
std::map<uint64_t, uint64_t> g_casts;
constexpr uint64_t kCastType = 0x84e41e60;   // (the cast type static the engine passes)

void line(const char* fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    g_log += buf;
    g_log += '\n';
}

// A ring block's host class: bit 0 the flush slot, bit 1 the alignment slot, bit 2 the barrier slot are emu.py's stubs
template <int M> class Block final : public agl::ShaderStorageBlock {
public:
    void FlushForRead(agl::JobHolder& holder, s32 unk) const override {
        if constexpr ((M & 1) != 0) line("flush %" PRIx64 " %" PRIx64 " %x", A(this), A(&holder), uint32_t(unk));
        else agl::ShaderStorageBlock::FlushForRead(holder, unk);
    }
    u32 GetAlignment() const override {
        if constexpr ((M & 2) != 0) {
            line("align %" PRIx64, A(this));
            return g_nextAlign < g_aligns.size() ? g_aligns[g_nextAlign++] : 0xdeadbeef;
        } else {
            return agl::ShaderStorageBlock::GetAlignment();
        }
    }
    void Barrier(agl::JobHolder& holder, const BarrierOption& option) const override {
        if constexpr ((M & 4) != 0) line("bar58 %" PRIx64 " %" PRIx64 " %u %u", A(this), A(&holder), option.unk00, option.flags);
        else agl::ShaderStorageBlock::Barrier(holder, option);
    }
};
template <class T> uint64_t vptr_of() {
    alignas(16) static T obj;
    uint64_t v;
    std::memcpy(&v, &obj, 8);
    return v;
}
uint64_t host_vptr(int m) {
    switch (m) {
    case 0: return vptr_of<Block<0>>();
    case 1: return vptr_of<Block<1>>();
    case 2: return vptr_of<Block<2>>();
    case 3: return vptr_of<Block<3>>();
    case 4: return vptr_of<Block<4>>();
    case 5: return vptr_of<Block<5>>();
    case 6: return vptr_of<Block<6>>();
    default: return vptr_of<Block<7>>();
    }
}
void give_host_class(uint64_t b) {
    const uint64_t vt = q(b);
    const int m = (q(vt + 0x10) != kDefFlush ? 1 : 0) | (q(vt + 0x28) != kDefAlign ? 2 : 0) | (q(vt + 0x58) != kDefBarrier ? 4 : 0);
    const uint64_t host = host_vptr(m);
    std::memcpy(reinterpret_cast<void*>(b), &host, 8);
}
// The four blocks of the ring of a list at \`list\`: their host classes from their guest vtables' slots
void give_host_classes(uint64_t list) {
    const uint64_t base = q(list + 0x20);
    for (int k = 0; k < 4; k++) give_host_class(base + 0x90ull * k);
}

const char* s(const char* x) { return x ? x : "-"; }

class Backend final : public nn::gfx::CommandBufferBackend {
public:
    void Barrier(void* p, u32 bits) override { check(p), line("bar %x", bits); }
    void DispatchComputeIndirect(void* p, u64 address) override { check(p), line("disp %" PRIx64, address); }
    void DispatchCompute(void* p, s32 x, s32 y, s32 z) override { check(p), line("dispatch %d %d %d", x, y, z); }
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

private:
    static void check(void* p) {
        if (A(p) != kNvnCmd) { std::puts("the NVN command buffer is not the case's"); std::exit(2); }
    }
};
Backend g_backend;

}  // namespace

const gsys::FoliageSystem& gsys::GetFoliageSystem() { return *reinterpret_cast<const FoliageSystem*>(g_F); }
const gsys::SceneDepthResources& gsys::GetSceneDepthResources() { return *reinterpret_cast<const SceneDepthResources*>(g_Z0); }
const gsys::FoliageFluidTexture& gsys::GetFoliageFluidTexture() { return *reinterpret_cast<const FoliageFluidTexture*>(g_X); }
const gsys::FoliageDefaultTextures& gsys::GetFoliageDefaultTextures() {
    return *reinterpret_cast<const FoliageDefaultTextures*>(g_FB);
}
void agl::ShaderProgram::Activate(JobHolder& holder) const { line("prog %" PRIx64 " %" PRIx64, A(this), A(&holder)); }
void agl::ShaderProgram::BindTextureSampler(JobHolder& holder, s32 slot, const TextureSampler& sampler) const {
    line("tex %" PRIx64 " %" PRIx64 " %u %" PRIx64, A(this), A(&holder), uint32_t(slot), A(&sampler));
}
void gsys::BindUniformBlockByName(agl::JobHolder& holder, const agl::ShaderProgram& program, const char* pName, s32 slotHint,
                                  const agl::UniformBlock& block, s32 element) {
    line("ubo %" PRIx64 " %" PRIx64 " %s %u %" PRIx64 " %x", A(&holder), A(&program), pName, uint32_t(slotHint), A(&block),
         uint32_t(element));
}
void gsys::BindStorageBlockByName(agl::JobHolder& holder, const agl::ShaderProgram& program, const char* pName,
                                  const agl::ShaderStorageBlock& block, const char* pLabel) {
    line("hdr %" PRIx64 " %" PRIx64 " %s %" PRIx64 " %s", A(&holder), A(&program), pName, A(&block), s(pLabel));
}
void gsys::BindStorageBlockListByName(agl::JobHolder& holder, const agl::ShaderProgram& program, const char* pName,
                                      const StorageBlockList& list, s32 element) {
    if (std::strcmp(pName, "SsboGatherQuery") == 0) {   // (the engine's stack list: its words)
        uint64_t first;
        std::memcpy(&first, reinterpret_cast<const uint8_t*>(&list) + 8, 8);
        return line("list %" PRIx64 " %" PRIx64 " %s [%" PRIx64 " %x %x %" PRIx64 "] %x", A(&holder), A(&program), pName, first,
                    list.currentIndex, list.blockCount, A(list.pBlocks), uint32_t(element));
    }
    line("list %" PRIx64 " %" PRIx64 " %s %" PRIx64 " %x", A(&holder), A(&program), pName, A(&list), uint32_t(element));
}
void gsys::RmViewRecord::WriteEnvBlock(s32 index) {
    line("envw %" PRIx64 " %u", A(this), uint32_t(index));
}

gsys::FoliageGatherQuery* gsys::FoliageGatherQueryQueue::Pop() {
    line("pop %" PRIx64, A(this));
    return reinterpret_cast<FoliageGatherQuery*>(g_query);
}
bool gsys::FoliageGatherQueryQueue::PushBack(FoliageGatherQuery* pQuery) {
    line("push %" PRIx64 " %" PRIx64, A(this), A(pQuery));
    return true;
}
const void* agl::utl::CastParameterObject(const void* pObject, const ParameterTypeId& type) {
    const bool stage = type.pId == &gsys::FoliageStageParamTypeId;
    line("cast %" PRIx64 " %" PRIx64, A(pObject), stage ? kCastType : A(type.pId));
    const auto it = g_casts.find(A(pObject));
    return stage && it != g_casts.end() ? reinterpret_cast<const void*>(it->second) : nullptr;
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    if (mmap(g_region, kRS, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_region)
        return std::perror("mmap"), 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rdf = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n;
    rdf(&n, 4);
    uint32_t bad = 0, dispatches = 0, empty = 0;
    for (uint32_t ci = 0; ci < n; ci++) {
        uint64_t hdr[10];
        uint32_t size;
        rdf(hdr, sizeof hdr), rdf(&size, 4);
        if (size != kRS) return 2;
        rdf(g_region, size);
        uint32_t ncast;
        rdf(&ncast, 4);
        g_casts.clear();
        for (uint32_t k = 0; k < ncast; k++) {
            uint64_t x[2];
            rdf(x, sizeof x);
            g_casts[x[0]] = x[1];
        }
        uint32_t na;
        rdf(&na, 4);
        g_aligns.assign(na, 0);
        rdf(g_aligns.data(), 4ull * na);
        uint32_t nl;
        rdf(&nl, 4);
        std::string engine(nl, '\0');
        rdf(engine.data(), nl);

        const uint64_t which = hdr[0], C = hdr[1], cmd = hdr[2], P = hdr[3], arg3 = hdr[8];
        g_F = hdr[4], g_Z0 = hdr[5], g_X = hdr[6], g_FB = hdr[7], g_query = hdr[9];
        if (q(cmd + 0xd8) != kNvnCmd) return 2;
        const uint64_t scn = q(C + 0x338);
        for (int k = 0; k < 2; k++) give_host_classes(scn + 0x6d0 + 0x40 * k);
        for (int k = 0; k < 6; k++) give_host_class(scn + 0x878 + 0x130 * k + 0x38);
        auto& holder = *reinterpret_cast<agl::JobHolder*>(cmd);
        holder.commandBuffer.SetBackend(&g_backend);
        g_log.clear();
        g_nextAlign = 0;

        auto& context = *reinterpret_cast<gsys::FoliageCullContext*>(C);
        auto& pipeline = *reinterpret_cast<gsys::RmViewRecord*>(P);
        if (which == 0) context.DispatchUnifiedDrawList(holder, (arg3 & 1) != 0);
        else if (which == 2) context.DispatchDrawLists(holder);
        else if (which == 3) context.DispatchGridDrawLists(holder);
        else context.DispatchImpostorMeshes(holder, pipeline, uint32_t(arg3));
        line("env %x", w(q(P + 0x598) + 0xc0));

        for (size_t at = 0; (at = engine.find("disp", at)) != std::string::npos; at++) dispatches++;
        if (engine.find("prog ") == std::string::npos) empty++;
        if (g_log != engine || g_nextAlign != g_aligns.size()) {
            if (bad < 5) {
                size_t k = 0;
                while (k < g_log.size() && k < engine.size() && g_log[k] == engine[k]) k++;
                const size_t ls = g_log.rfind('\n', k ? k - 1 : 0);
                const size_t b0 = ls == std::string::npos ? 0 : ls + 1;
                std::printf("case %u: first difference at line starting\n  libs:   %s\n  engine: %s\n", ci,
                            g_log.substr(b0, g_log.find('\n', b0) - b0).c_str(),
                            engine.substr(b0, engine.find('\n', b0) - b0).c_str());
            }
            bad++;
        }
    }
    std::printf("%u cases (%u dispatches, %u with no dispatch), %u differ\n", n, dispatches, empty, bad);
    return bad != 0;
}
