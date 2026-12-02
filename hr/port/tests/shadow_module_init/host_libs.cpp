// The libs/ test of the shadow module's set-up: gsys::SunShadowModule::Init (gsys_SunShadowInit.cpp) against emu.py's
// runs of shadow_module_init 0x809ccbc0 with depth_shadow_set_init 0x809cdb90. Run in place: the arena at the engine's
// addresses; the parameters' functions are the real ones on both sides (agl_ParameterIO.cpp), the other engine functions
// logging stubs with emu.py's answers. The call log and every arena byte are compared exactly, except the padding of new
// shadow entries, which the engine does not write, and what follows a string in its buffer.
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "gsys/gsys_SunShadow.h"

namespace {
struct Entry {
    uint32_t id = 0;
    uint64_t v[5] = {};
    char text[96] = {};
    bool operator==(const Entry& o) const { return id == o.id && !std::memcmp(v, o.v, sizeof v) && !std::memcmp(text, o.text, sizeof text); }
};
std::vector<Entry> g_log;
uint64_t A(const void* p) { return reinterpret_cast<uint64_t>(p); }
void L(uint32_t id, std::vector<uint64_t> v, const std::string& text = {}) {
    Entry e;
    e.id = id;
    for (size_t i = 0; i < v.size(); i++) e.v[i] = v[i];
    std::memcpy(e.text, text.data(), text.size());
    g_log.push_back(e);
}
constexpr uint64_t kBase = 0x10000000;
uint64_t g_next = kBase;
uint64_t region(uint64_t n) { const uint64_t a = g_next; g_next += (n + 15) & ~15ull; return a; }
const uint64_t kMod = region(0xf08), kPar = region(0x1f40), kArg = region(0x10), kSun = region(3 * 0x15d0);
const uint64_t kRecs = region(3 * 4 * 0x628), kNear = region(96), kMarg = region(96), kProj = region(3 * 0x5d8), kEnt = region(14 * 0x68);
const uint64_t kOldP = region(2 * 0x5d8), kOldE = region(3 * 0x68), kSsao = region(0x7f0), kMask = region(0x600), kPre = region(0x5f8);
uint32_t g_bits, g_sun;
std::vector<uint8_t> g_ssao(0x7f0);
template <class T> bool get(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
}  // namespace

void* operator new(std::size_t n, sead::Heap* h, s32 align) {
    L(1, {n, A(h), (uint32_t)align});
    if (n == g_ssao.size()) std::memcpy(g_ssao.data(), reinterpret_cast<const void*>(kSsao), n);
    return reinterpret_cast<void*>(n == 0x7f0 ? kSsao : n == 0x600 ? kMask : kPre);
}
void* operator new[](std::size_t n, sead::Heap* h, s32 align, const std::nothrow_t&) noexcept {
    L(2, {n, A(h), (uint32_t)align});
    const uint64_t a = n == 0x5b0 ? (g_bits & 2 ? kEnt : 0) : (g_bits & 1 ? kProj : 0);
    return reinterpret_cast<void*>(a);
}

namespace gsys {
void SunShadowModule::InitPassSlots(sead::Heap* h) { L(3, {A(&passSlotCount), A(h)}); }
void SunShadowModule::InitClipPlanes(u32 c, sead::Heap* h) { L(5, {A(&clipPlaneCount), c, A(h)}); }
void SunShadowModule::InitStaticDepthShadow(const StaticDepthShadowArg& a, sead::Heap* h) {
    uint64_t w[3] = {};
    std::memcpy(w, &a, sizeof a);
    L(9, {A(this) + 0x608, A(h), w[0], w[1], w[2]});
}
void SunShadowModule::AllocateSunShadows(u32 n, sead::Heap* h) {
    L(10, {A(&shadowCount), n, A(h)});
    shadowCount = g_sun, pShadows = reinterpret_cast<SunShadow*>(kSun);
}
void SunShadowModule::AllocateCascadeCameras(u32 n, u32 c, sead::Heap* h) { L(11, {A(&cameraStride), n, c, A(h)}); }
void SunShadowModule::AllocateCascadeProjections(u32 n, u32 c, sead::Heap* h) { L(12, {A(&projectionStride), n, c, A(h)}); }
void SunShadow::AllocateCascades(const s32& c, sead::Heap* h) { L(13, {A(this), (uint32_t)c, A(h)}); }
void put(uint64_t a, uint64_t v) { std::memcpy(reinterpret_cast<void*>(a), &v, 8); }
// (emu.py's: the parameters' object in its own list, the name's buffer)
ProjectionShadow::ProjectionShadow() : IParameterIO("", 0) {
    std::memset(static_cast<void*>(this), 0, sizeof *this);
    L(14, {A(this)});
    put(A(this) + 0x8, A(this) + 0x308), put(A(this) + 0x10, A(this) + 0x308), put(A(this) + 0x4b8, A(this) + 0x4c4), put(A(this) + 0x4c0, 0x20);
}
ScreenSpaceOcclusion::ScreenSpaceOcclusion() {
    // (a stub: what emu.py put there stays, over what the members' constructors did)
    std::memcpy(static_cast<void*>(this), g_ssao.data(), g_ssao.size());
    L(15, {A(this)});
}
void ScreenSpaceOcclusion::Init(u32 n, sead::Heap* h) { L(16, {A(this), n, A(h)}); }
void ShadowEntry::Init(u32 n, SunShadowModule& m, sead::Heap* h) { L(17, {A(this), n, A(&m), A(h)}); }
ShadowMask::ShadowMask() { L(18, {A(this)}); }
void ShadowMask::Init(u32 n, u32 s, sead::Heap* h) { L(19, {A(this), n, s, A(h)}); }
ShadowPrePassParams::ShadowPrePassParams() { L(20, {A(this)}); }
void ShadowPrePassParams::Init(u32 n, sead::Heap* h) { L(21, {A(this), n, A(h)}); }
void SunShadowModule::FinishInit() { L(22, {A(this)}); }
const void* ShadowCascadeCallback::GetClass() { return reinterpret_cast<const void*>(0x84c2ef48ull); }
ShadowMemberFunction ShadowCascadeCallback::GetCascadeJobCall() { return {0x80668820ull, 0}; }
}  // namespace gsys

int main(int argc, char** argv) {
    FILE* f = argc > 1 ? std::fopen(argv[1], "rb") : nullptr;
    uint32_t n = 0, size = 0, differ = 0;
    uint64_t base = 0;
    if (!f || !get(f, n) || !get(f, base) || !get(f, size) || base != kBase || g_next - kBase > size) return 2;
    auto* arena = reinterpret_cast<uint8_t*>(kBase);
    if (mmap(arena, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != arena) return 2;
    std::vector<uint8_t> after(size);
    for (uint32_t c = 0; c < n; c++) {
        int32_t views;
        uint32_t nl;
        uint64_t x2, x3;
        if (!get(f, views) || !get(f, g_bits) || !get(f, g_sun) || !get(f, x2) || !get(f, x3) || std::fread(arena, size, 1, f) != 1 || !get(f, nl)) return 2;
        std::vector<Entry> want(nl);
        for (Entry& e : want)
            if (!get(f, e.id) || !get(f, e.v) || !get(f, e.text)) return 2;
        if (std::fread(after.data(), size, 1, f) != 1) return 2;
        g_log.clear();
        reinterpret_cast<gsys::SunShadowModule*>(kMod)->Init((uint32_t)views, reinterpret_cast<const gsys::EnvObjectSet*>(x2),
                                                             reinterpret_cast<const gsys::ProjectionShadowTextures*>(x3), *reinterpret_cast<const gsys::ShadowInitArg*>(kArg));
        for (int k = 0; k < 14; k++) {
            const size_t e = kEnt - kBase + 0x68 * k;
            for (auto [o, l] : {std::pair{0x04, 4}, {0x14, 4}, {0x24, 4}, {0x39, 3}, {0x55, 3}}) std::memcpy(arena + e + o, &after[e + o], l);
        }
        // (what follows a set string in its buffer: the engine copies its stack's)
        for (uint64_t o : {kMod + 0x2c8, kMod + 0x310, kMod + 0xe80, kProj + 0x4a0, kProj + 0x5d8 + 0x4a0, kProj + 2 * 0x5d8 + 0x4a0, kOldP + 0x4a0, kOldP + 0x5d8 + 0x4a0})
            std::memcpy(arena + (o - kBase) + 0x25, &after[o - kBase + 0x25], 0x1f);
        uint32_t at = 0;
        while (at < size && arena[at] == after[at]) at++;
        if (at < size || !(g_log == want)) {
            if (differ++ < 5) {
                size_t k = 0;
                while (k < want.size() && k < g_log.size() && want[k] == g_log[k]) k++;
                std::printf("case %u: log %zu/%zu first %zu (engine %u, libs %u)", c, g_log.size(), want.size(), k, k < want.size() ? want[k].id : 0, k < g_log.size() ? g_log[k].id : 0);
                if (at < size) std::printf(" arena +%#x", at);
                std::printf("\n");
            }
        }
    }
    std::printf("%u cases, %u differ\n", n, differ);
    return differ ? 1 : 0;
}
