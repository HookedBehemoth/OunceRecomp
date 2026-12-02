// The libs/ test of the sun shadow pass and the view pass call: gsys::CallViewPass (gsys_RenderPipeline.cpp, with
// DrawPassByKey), gsys::SunShadowModule::DrawPass and CallCascadeJobs (gsys_SunShadowPass.cpp) against emu.py's
// pass_job_caller 0x806688c0, pass_sun_shadow 0x80668fc0 and sun_shadow_cascade_job_call 0x80668820. Run in place:
// the arena at the engine's addresses (the same fill and patches), the engine functions the code calls defined here
// as emu.py's stubs (each logs into the arena's OUT region the same bytes), then every arena byte below the stack
// compared with the engine's. Set apart: the host's command buffer backend word in the holder (+0x18, restored), the
// inline draw key's bytes +0xac..+0xaf and +0xdc..+0xdf (zeroed in both logs: the viewport's padding and the call
// key's last word, which the engine leaves as stack residue).
// Build and run: LIBS=1 hr/port/tests/run.sh sun_shadow_pass [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_PassKeyDraw.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SunShadow.h"
#include "port/tests/libs_backend.h"

namespace {

constexpr uint64_t kA0 = 0x10000000;
enum Region { rA, rP, rF, rEF, rENT, rOBJ, rOBJVT, rSLOT, rV, rVP, rQ, rKR, rJOBS, rJP, rH, rSAMP, rOBS, rARG, rOUT, rStack, rCount };
uint64_t base[rCount];
uint32_t size[rCount];
uint64_t g_noObserver = 0, g_tlsSlot = 0;

template <class T> T rd(uint64_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
template <class T> void wr(uint64_t a, T v) { std::memcpy(reinterpret_cast<void*>(a), &v, sizeof v); }

/// A logged call (emu.py's log): OUT+0 the count, the entry at OUT+0x40 + 0x120 n
uint64_t log(uint32_t id, std::initializer_list<uint64_t> args, const void* pExtra = nullptr, size_t extra = 0) {
    const uint64_t out = base[rOUT];
    const uint32_t n = rd<uint32_t>(out);
    if (n >= 24) std::abort();
    const uint64_t e = out + 0x40 + 0x120 * n;
    wr<uint32_t>(e, id), wr<uint32_t>(e + 4, 0);
    uint64_t a[6] = {};
    size_t i = 0;
    for (uint64_t v : args) a[i++] = v;
    std::memcpy(reinterpret_cast<void*>(e + 8), a, sizeof a);
    if (extra) std::memcpy(reinterpret_cast<void*>(e + 0x38), pExtra, extra);
    wr<uint32_t>(out, n + 1);
    return e;
}

struct Backend final : libs_compare::NullBackend {
    void CallCommandLists(void* pCmd, s32 count, const u64* pHandles) override {
        log(1, {reinterpret_cast<uint64_t>(pCmd), (uint64_t)(uint32_t)count}, pHandles, 8 * (size_t)count);
    }
};

void fill(uint8_t* p, size_t n, uint64_t seed) {
    for (size_t i = 0; i * 8 < n; i++) {
        uint64_t z = seed + (i + 1) * 0x9e3779b97f4a7c15ull;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        z ^= z >> 31;
        std::memcpy(p + 8 * i, &z, n - 8 * i < 8 ? n - 8 * i : 8);
    }
}

struct Patch { uint32_t off; std::vector<uint8_t> data; };
struct Change { uint32_t off; uint8_t v; };
struct Case { uint32_t kind, index; uint64_t seed; std::vector<Patch> patches; std::vector<Change> changes; };

bool run(const Case& c, std::vector<uint8_t>& expect, uint32_t& at) {
    uint8_t* arena = reinterpret_cast<uint8_t*>(kA0);
    const uint32_t total = (uint32_t)(base[rStack] + size[rStack] - kA0);
    fill(arena, total, c.seed);
    for (const Patch& p : c.patches) std::memcpy(arena + p.off, p.data.data(), p.data.size());
    const uint32_t lo = (uint32_t)(base[rStack] - kA0);
    expect.assign(arena, arena + lo);
    for (const Change& ch : c.changes) expect[ch.off] = ch.v;

    Backend backend;
    auto& holder = *reinterpret_cast<agl::JobHolder*>(base[rH]);
    holder.commandBuffer.SetBackend(&backend);
    auto& view = *reinterpret_cast<gsys::RmViewRecord*>(base[rV]);
    auto& module = *reinterpret_cast<gsys::SunShadowModule*>(base[rA]);
    if (c.kind == 0)
        wr<uint32_t>(base[rOUT] + 0x28, gsys::CallViewPass(view, holder, static_cast<s32>(c.index)));
    else if (c.kind == 1)
        module.DrawPass(&holder, view);
    else
        module.CallCascadeJobs(reinterpret_cast<gsys::ShadowCascadeArg*>(base[rARG]));
    const uint32_t backendWord = (uint32_t)(base[rH] + 0x18 - kA0);
    std::memcpy(arena + backendWord, expect.data() + backendWord, 8);
    for (at = 0; at < lo; at++)
        if (arena[at] != expect[at]) return false;
    return true;
}

}  // namespace

// ---- the engine functions the code calls: emu.py's stubs ---------------------------------------------------------

namespace gsys {
bool PassDrawObserver::IsEnabled() {
    const uint64_t vtable = rd<uint64_t>(reinterpret_cast<uint64_t>(this));
    if (rd<uint64_t>(vtable + 0x10) == g_noObserver) return false;
    log(2, {reinterpret_cast<uint64_t>(this)});
    return (rd<uint64_t>(base[rOUT] + 8) & 1) != 0;
}
void PassDrawObserver::Notify(const PassDrawEvent& event) {
    log(3, {reinterpret_cast<uint64_t>(this)}, &event, sizeof event);
}
void DrawPassInline(RenderQueue* pQueue, agl::JobHolder* pHolder, const PassCallKey* pKey, RmViewRecord* pPass,
                    const u64* pRange, s32 arg5, u32* pOut, PassInlineArg* inlineArg) {
    uint8_t key[0xe0];
    std::memcpy(key, static_cast<const void*>(pKey), sizeof key);
    std::memset(key + 0xac, 0, 4);
    std::memset(key + 0xdc, 0, 4);
    const uint64_t e = log(4, {reinterpret_cast<uint64_t>(pQueue), reinterpret_cast<uint64_t>(pHolder),
                               reinterpret_cast<uint64_t>(pPass), *pRange, (uint64_t)(uint32_t)arg5,
                               reinterpret_cast<uint64_t>(pOut)},
                           key, sizeof key);
    wr<uint64_t>(e + 0x118, reinterpret_cast<uint64_t>(inlineArg));
}
void WritePassSystemTextureTable(RmViewRecord* pView, u32 mode) { log(5, {reinterpret_cast<uint64_t>(pView), mode}); }
void AllocateSunShadowTarget(SunShadowTarget* pTarget, const void* pArg, s32 cascadeCount, u32 allocArg) {
    log(6, {reinterpret_cast<uint64_t>(pTarget), reinterpret_cast<uint64_t>(pArg), (uint64_t)(uint32_t)cascadeCount,
            allocArg});
}
void SunShadow::DrawCascades(agl::JobHolder* pHolder) {
    log(7, {reinterpret_cast<uint64_t>(this), reinterpret_cast<uint64_t>(pHolder)});
}
s32 ShadowEntryObject::GetKind() const {
    log(8, {reinterpret_cast<uint64_t>(this)});
    return rd<s32>(reinterpret_cast<uint64_t>(this) + 0x1a0);
}
s32 ShadowEntryObject::GetBoundKind() { return rd<s16>(base[rOUT] + 0x10); }
nn::os::TlsSlot GetCoreIndexSlot() { return nn::os::TlsSlot{static_cast<u32>(g_tlsSlot)}; }
}  // namespace gsys

namespace nn::os {
u64 GetTlsValue(TlsSlot slot) {
    if (slot.innerValue != g_tlsSlot) std::abort();
    return rd<uint64_t>(base[rOUT] + 0x18);
}
s32 GetCurrentCoreNumber() { return rd<s32>(base[rOUT] + 0x20); }
void YieldThread() { std::abort(); }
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
    rdf(&g_noObserver, 8), rdf(&g_tlsSlot, 8);
    const size_t total = (base[rStack] + size[rStack] - kA0 + 0xfff) & ~(size_t)0xfff;
    if (base[0] != kA0 ||
        mmap(reinterpret_cast<void*>(kA0), total, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != reinterpret_cast<void*>(kA0)) {
        std::perror("mmap");
        return 2;
    }
    uint32_t bad = 0, kinds[3] = {}, bads[3] = {};
    std::vector<uint8_t> expect;
    for (uint32_t ci = 0; ci < n; ci++) {
        Case c;
        rdf(&c.kind, 4), rdf(&c.index, 4), rdf(&c.seed, 8);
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
        kinds[c.kind % 3]++;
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
            bads[c.kind % 3]++;
        }
    }
    std::printf("%u cases (%u pass calls, %u passes, %u cascade job calls), %u differ (%u, %u, %u)\n", n, kinds[0],
                kinds[1], kinds[2], bad, bads[0], bads[1], bads[2]);
    return bad != 0;
}
