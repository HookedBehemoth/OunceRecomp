// Runs tera::TerrainComponent::FindVariants (libs/src/tera/tera_SceneVariants.cpp, with the stage resource's functions of
// gsys_Env.cpp) on emu.py's cases, in place at the emulator's address: flag, endings, calls and the region after.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_scene_variants [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_Env.h"
#include "tera/tera_SceneSetup.h"

namespace {
constexpr uint64_t kD = 0x10000000, kRSize = 0x4000;
struct Entry { uint32_t id; uint64_t a, r; };
std::vector<Entry> g_log;
size_t g_at;
bool g_bad;
uint64_t at(const void* p) { return reinterpret_cast<uint64_t>(p); }
uint64_t hook(uint32_t id, uint64_t a) {
    if (g_at >= g_log.size()) { g_bad = true; return 0; }
    const Entry& e = g_log[g_at++];
    if (e.id != id || e.a != a) g_bad = true;
    return e.r;
}
}  // namespace
namespace agl::utl {
const void* CastParameterObject(const void* p, const ParameterTypeId&) {
    uint32_t ok;
    std::memcpy(&ok, static_cast<const uint8_t*>(p) + 8, 4);
    return ok ? p : nullptr;
}
}  // namespace agl::utl
namespace gsys {
bool ResourceReleaseFilter::Accepts(const GameBancParamResource* p) const { return hook(2, at(p)) & 1; }
u64 GameBancParam::GetNameHashSeed() const { return hook(3, at(this)); }
u64 CalcMurmurHash64A(const char* p, u64 seed) { return hook(4, at(p) ^ seed); }
}  // namespace gsys

int main(int, char** argv) {
    auto* mem = static_cast<uint8_t*>(mmap(reinterpret_cast<void*>(kD), kRSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0));
    if (mem != reinterpret_cast<uint8_t*>(kD)) return 2;
    tera::TerrainComponent::s_pStage = reinterpret_cast<gsys::StageParamOwner*>(mem + 0x100);
    tera::TerrainComponent::s_pReleaseQueue = reinterpret_cast<gsys::ResourceReleaseQueue*>(mem + 0x1900);
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0;
    rd(&n, 4);
    std::vector<uint8_t> after(kRSize);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t flag, nl;
        char colour[17] = {}, bake[17] = {};
        rd(mem, kRSize), rd(&flag, 4), rd(colour, 16), rd(bake, 16), rd(&nl, 4);
        g_log.resize(nl);
        for (Entry& e : g_log) rd(&e.id, 4), rd(&e.a, 8), rd(&e.r, 8);
        rd(after.data(), kRSize);
        auto& component = *reinterpret_cast<tera::TerrainComponent*>(mem + 0x40);
        g_at = 0, g_bad = false;
        const bool got = component.FindVariants();
        bool ok = !g_bad && g_at == nl && got == ((flag & 1) != 0) && std::strcmp(component.colour_variant, colour) == 0 && std::strcmp(component.bake_variant, bake) == 0;
        if (!ok && bad < 8) std::printf("case %u: flag %d engine %x, '%s' '%s' engine '%s' '%s', calls %zu of %u\n", i, got, flag, component.colour_variant, component.bake_variant, colour, bake, g_at, nl);
        std::memset(mem + 0x88, 0, 16);
        for (uint32_t o = 0; o < kRSize && ok; o++) {
            if (mem[o] == after[o]) continue;
            if (bad < 8) std::printf("case %u: region +%#x: libs %02x engine %02x\n", i, o, mem[o], after[o]);
            ok = false;
        }
        bad += !ok;
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
