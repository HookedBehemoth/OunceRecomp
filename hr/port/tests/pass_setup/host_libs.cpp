// The libs/ variant of host.cpp: gsys::RenderPipeline::InitPass (kind 0) and CreateViewPasses (kind 1)
// (libs/src/gsys/gsys_RenderPipeline.cpp) run in place on emu.py's arena (the pipeline, the view element, the shadow
// module, the options, the pass config, the queue sets, the probe set and the job list at the engine's addresses and
// offsets). The listener's object is swapped for a host one for the run; the declared engine functions (the vfx
// emitter query, the reflection format, the device rotation) log as the engine stubs do. The keys' words the libs
// write as host objects are mapped to the engine's: the empty delegate's class, the name strings. Set apart: the
// key's bytes no path writes (+0xac..+0xaf, +0xba, +0xbb: the engine's stack residue). The arena below the stack is
// compared bitwise with the engine's.
// Build and run: LIBS=1 hr/port/tests/run.sh pass_setup [seed]
#include <dlfcn.h>
#include <sys/mman.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_RenderPipeline.h"

namespace {

enum Reg {
    rL, rE, rShadows, rSSettings, rSettings, rDeferred, rPSettings, rViews, rConfig, rEntries, rFormats, rChannels,
    rShading, rRecords, rReflection, rTone, rProbes, rPEntries, rPKeys, rPList, rJobs, rPointers, rOut, rListener,
    rStack, rCount
};
uint64_t base[rCount];
uint32_t size[rCount];
constexpr uint64_t kA0 = 0x10000000;
constexpr uint64_t kEngineDummyDelegate = 0x84c2a0c8;   // the empty delegate's vtable + 0x10
constexpr uint64_t kEngineViewportVtable = 0x84baa218;  // agl::Viewport's vtable + 0x10
const uint32_t kFormatTable[5] = {0x23, 0x1e, 0x1a, 0x2c, 0};
struct Name { const char* text; uint64_t engine; };
const Name kNames[] = {
    {"Model(StaticDepthShadow/ZOnly)", 0x83cd6c0d}, {"Model(ZPrePass)", 0x83d95531},
    {"Model(ZPrePass/Selectable)", 0x83da1b0a}, {"Model(ZPrePass/Blend)", 0x83ccae37},
    {"Model(GBuffer/Opa+AlphaMask)", 0x83dd5689}, {"Model(GBuffer/XluSeal)", 0x83dd56a6},
    {"Model(GBuffer/Opa+AlphaMask/Blend)", 0x83dae54d}, {"Model(GBuffer/XluToOpa)", 0x83e1743d},
    {"Model(GBuffer/Xlu)", 0x83d214a7}, {"Model(PreDeferredShading)", 0x83d61954},
    {"Model(PreDeferredShading(Xlu))", 0x83d47992}, {"Model(DeferredShading)", 0x83cfc8ce},
    {"Model(Reflection/Opa+AlphaMask)", 0x83cf0783}, {"Model(Reflection/XluZPrePass/Opa+AlphaMask)", 0x83de2c9a},
    {"Model(Reflection/Xlu)", 0x83d14c21}, {"Model(Reflection/XluZPrePass/Xlu)", 0x83def7fc},
    {"Model(DepthSilhouette/ZOnly)", 0x83dfcafd}, {"Model(AfterDepthSilhouette/Opa+AlphaMask)", 0x83d7b9f1},
    {"Model(Opa+AlphaMask)", 0x83cfc8e5}, {"Model(XluDepthFill)", 0x83e324fe}, {"Model(XluSeal)", 0x83def81e},
    {"Model(OpaWater)", 0x83ccadfc}, {"Model(XluWater)", 0x83ce3b0b}, {"Model(Xlu)", 0x83d2149c},
    {"Model(OpaIndirect)", 0x83d6e7f6}, {"Model(XluIndirect)", 0x83def82d}, {"Model(XluIndirectPtcl)", 0x83d14c37},
    {"Model(ReducedBuffer/Xlu)", 0x83cf07a3}, {"Model(ReducedBufferQuat/Xlu)", 0x83e3ee64},
    {"Model(AfterToneMapping)", 0x83dd561e}, {"Model(Outline/ZOnly)", 0x83d085a6},
    {"Model(Outline/Opa+AlphaMask)", 0x83d95514}, {"Model(DepthShadow/ZOnly)", 0x83e1754a},
};
int32_t g_rotation;
uint32_t g_nanWords;
uint64_t g_dummyDelegate;

template <class T> T rd(uint64_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
template <class T> void wr(uint64_t a, T v) { std::memcpy(reinterpret_cast<void*>(a), &v, sizeof v); }

void fill(uint8_t* p, size_t n, uint64_t seed) {
    for (size_t i = 0; i * 8 < n; i++) {
        uint64_t z = seed + (uint64_t)(i + 1) * 0x9e3779b97f4a7c15ull;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        z ^= z >> 31;
        std::memcpy(p + 8 * i, &z, n - 8 * i < 8 ? n - 8 * i : 8);
    }
}

struct Listener final : gsys::RenderPipelineListener {
    void OnViewEvent(u32 event, gsys::RenderPipeline& pipeline, gsys::RmViewRecord& view) override {
        const uint64_t o = base[rOut];
        wr<uint32_t>(o + 0x38, rd<uint32_t>(o + 0x38) + 1);
        wr<uint32_t>(o + 0x3c, event);
        wr<uint64_t>(o + 0x40, reinterpret_cast<uint64_t>(&pipeline));
        wr<uint64_t>(o + 0x48, reinterpret_cast<uint64_t>(&view));
    }
};

/// The engine's word for a key's name pointer (a host string of the libs: its engine address)
uint64_t engine_name(uint64_t p) {
    Dl_info info;
    if (p == 0 || dladdr(reinterpret_cast<const void*>(p), &info) == 0) return p;
    for (const Name& n : kNames)
        if (std::strcmp(reinterpret_cast<const char*>(p), n.text) == 0) return n.engine;
    return p;
}

struct Patch { uint32_t off; std::vector<uint8_t> data; };
struct Change { uint32_t off; uint8_t v; };
struct Case { uint32_t kind, index; uint64_t seed; uint32_t a0; std::vector<Patch> patches; std::vector<Change> changes; };

bool run(const Case& c, std::vector<uint8_t>& expect, uint32_t& at) {
    uint8_t* arena = reinterpret_cast<uint8_t*>(kA0);
    const uint32_t total = (uint32_t)(base[rStack] + size[rStack] - kA0);
    fill(arena, total, c.seed);
    for (const Patch& p : c.patches) std::memcpy(arena + p.off, p.data.data(), p.data.size());
    const uint32_t lo = (uint32_t)(base[rStack] - kA0);
    expect.assign(arena, arena + lo);
    for (const Change& ch : c.changes) expect[ch.off] = ch.v;

    auto& pipeline = *reinterpret_cast<gsys::RenderPipeline*>(base[rL]);
    auto& view = *reinterpret_cast<gsys::RmViewRecord*>(base[rE]);
    g_rotation = static_cast<int32_t>(c.a0);
    Listener listener;
    gsys::RenderPipelineListener* const pEngineListener = pipeline.pListener;
    if (pEngineListener) pipeline.pListener = &listener;
    if (c.kind == 0)
        pipeline.InitPass(view, static_cast<s32>(c.index), kEngineViewportVtable);
    else
        pipeline.CreateViewPasses(view, kEngineViewportVtable);
    pipeline.pListener = pEngineListener;

    // the keys' host words as the engine's; the residue bytes set apart
    for (s32 i = 0; i < gsys::RenderPassCount; i++) {
        const uint64_t K = base[rE] + 0x3828 + 0xd0 * i + 8;
        if (rd<uint64_t>(K + 0x50) == g_dummyDelegate) wr<uint64_t>(K + 0x50, kEngineDummyDelegate);
        wr<uint64_t>(K + 0x70, engine_name(rd<uint64_t>(K + 0x70)));
        for (uint32_t b : {0xacu, 0xadu, 0xaeu, 0xafu, 0xbau, 0xbbu}) {
            const uint32_t off = (uint32_t)(K + b - kA0);
            arena[off] = expect[off];
        }
        // a scissor or viewport word NaN where the engine's is another NaN (the hosts' default NaN: inf · 0)
        for (uint32_t w : {0x78u, 0x7cu, 0x80u, 0x84u, 0x90u, 0x94u, 0x98u, 0x9cu}) {
            const uint32_t off = (uint32_t)(K + w - kA0);
            uint32_t libs, engine;
            std::memcpy(&libs, arena + off, 4), std::memcpy(&engine, expect.data() + off, 4);
            if (libs != engine && std::isnan(std::bit_cast<float>(libs)) && std::isnan(std::bit_cast<float>(engine))) {
                std::memcpy(arena + off, &engine, 4);
                g_nanWords++;
            }
        }
    }
    for (at = 0; at < lo; at++)
        if (arena[at] != expect[at]) return false;
    return true;
}

}  // namespace

namespace gsys {
s32 GetDeviceRotation() { return g_rotation; }
bool HasVfxEmitterGroup(const RmViewRecord& view, u32 group) {
    const uint64_t o = base[rOut];
    const uint32_t ret = rd<uint32_t>(o + 0x20);
    wr<uint32_t>(o + 0x24, rd<uint32_t>(o + 0x24) + 1);
    wr<uint32_t>(o + 0x28, group);
    wr<uint64_t>(o + 0x30, reinterpret_cast<uint64_t>(&view));
    return ret & 1;
}
u32 GetReflectionTargetFormat(const ReflectionTarget& target) { return kFormatTable[target.formatIndex]; }
// (the draw queue build's and the delegates' engine functions: not reached)
void RenderPipeline::SetupQueues() { std::abort(); }
void RenderPipelineListener::NotifyViewJob(u32, RenderPipeline&, RmViewRecord&, u32) { std::abort(); }
void RenderPipelineListener::NotifyFrameJob(u32, RenderPipeline&, s32) { std::abort(); }
void RenderPipeline::UpdateViews(RenderViewUpdateArg&) { std::abort(); }
void RenderPipelineManager::WaitForPipelines() { std::abort(); }
s32 CalcShapeItemPartCount(const ShapeListItem&, s32) { std::abort(); }
void GetShapeItemEntrySphere(const ShapeListItem&, f32*) { std::abort(); }
u32 TestShapeItemLod(const ShapeListItem&, ShapeViewLocals&) { std::abort(); }
u32 GetShapeItemSlotPassWord(const ShapeListItem&, s32) { std::abort(); }
}  // namespace gsys
namespace nn::os {
void YieldThread() { std::abort(); }
u64 GetTlsValue(TlsSlot) { std::abort(); }
s32 GetCurrentCoreNumber() { std::abort(); }
}  // namespace nn::os

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rdf = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, nreg;
    rdf(&n, 4), rdf(&nreg, 4);
    if (nreg != rCount) return 2;
    for (int r = 0; r < rCount; r++) rdf(&base[r], 8), rdf(&size[r], 4);
    const size_t total = (base[rStack] + size[rStack] - kA0 + 0xfff) & ~(size_t)0xfff;
    if (base[0] != kA0 ||
        mmap(reinterpret_cast<void*>(kA0), total, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != reinterpret_cast<void*>(kA0)) {
        std::perror("mmap");
        return 2;
    }
    {
        sead::AnyDelegate1<const gsys::PassShapeDraw&> empty;
        std::memcpy(&g_dummyDelegate, static_cast<const void*>(&empty), 8);
    }
    uint32_t bad = 0, kinds[2] = {}, bads[2] = {};
    std::vector<uint8_t> expect;
    for (uint32_t ci = 0; ci < n; ci++) {
        Case c;
        rdf(&c.kind, 4), rdf(&c.index, 4), rdf(&c.seed, 8), rdf(&c.a0, 4);
        uint32_t np;
        rdf(&np, 4);
        c.patches.resize(np);
        for (Patch& p : c.patches) {
            uint32_t len;
            rdf(&p.off, 4), rdf(&len, 4);
            p.data.resize(len);
            rdf(p.data.data(), len);
        }
        uint32_t nc;
        rdf(&nc, 4);
        c.changes.resize(nc);
        for (Change& ch : c.changes) rdf(&ch.off, 4), rdf(&ch.v, 1);
        kinds[c.kind & 1]++;
        uint32_t at = 0;
        if (!run(c, expect, at)) {
            if (bad < 10) {
                int r = 0;
                while (r + 1 < rCount && base[r + 1] <= kA0 + at) r++;
                std::printf("case %u kind %u index %#x: arena +%#x (region %d +%#llx): libs %02x engine %02x\n", ci,
                            c.kind, c.index, at, r, (unsigned long long)(kA0 + at - base[r]),
                            reinterpret_cast<uint8_t*>(kA0)[at], expect[at]);
            }
            bad++;
            bads[c.kind & 1]++;
        }
    }
    std::printf("%u cases (%u desc_init, %u view_passes), %u differ (%u, %u); %u key words another NaN\n", n, kinds[0],
                kinds[1], bad, bads[0], bads[1], g_nanWords);
    return bad != 0;
}
