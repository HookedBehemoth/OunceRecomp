// gsys::LocalDepthShadowComponent (libs/src/gsys/gsys_LocalShadowComponent.cpp) on the arenas of emu.py, in place: the
// calls in order, the result and every word of the arena (a tolerance only for the direction's unit vector).
// Build and run: LIBS=1 hr/port/tests/run.sh local_shadow_component [seed]
#include <sys/mman.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../libs_compare.h"
#include "gsys/gsys_LocalShadowComponent.h"

namespace {
using Entry = std::array<uint64_t, 6>;
std::vector<Entry> got;
int32_t newLight, lightAfter;
FILE* fin;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); } }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
uint64_t A(const void* p) { return reinterpret_cast<uint64_t>(p); }
constexpr uint64_t kManager = 0x10001000, kComponent = 0x10000000, kDirection = 0x10009000;
}  // namespace

const void* agl::utl::CastParameterObject(const void* pObject, const ParameterTypeId& type) {
    got.push_back({1, A(pObject), type.pId == &gsys::LocalDepthShadowParamTypeId ? 1u : type.pId == &gsys::LocalShadowBiasParamTypeId ? 2u : 3u});
    return reinterpret_cast<const void* const*>(pObject)[1];
}
namespace gsys {
void LocalShadowParamHandle::Resolve() { got.push_back({2, A(this)}); }
void LocalShadowParamResource::OnReleased() { got.push_back({9, A(this)}); }
void LocalDepthShadowComponent::ReportMissingParam() const { got.push_back({5, A(name)}); }
void LocalDepthShadowComponent::OnLightCreated() { got.push_back({4, A(this)}); lightIndex = lightAfter; }
LocalShadowManager& LocalDepthShadowComponent::GetManager(s32 index) {
    return *reinterpret_cast<LocalShadowManager*>(kManager + (index != 0 ? 0x1000 : 0));
}
s32 LocalShadowManager::CreateLight(const void* arg, u32 arg2, s32 type, const void* arg4) {
    got.push_back({3, A(this), A(arg), arg2, static_cast<u32>(type), A(arg4)});
    return newLight;
}
}  // namespace gsys

// SetDirection's floats: the direction's three words of each of the four shadows
static bool is_direction(uint32_t o) { return o >= 0x3a98 && o < 0x3a98 + 4 * 0x880 && (o - 0x3a98) % 0x880 < 12; }

int main(int argc, char** argv) {
    if (argc < 2 || !(fin = std::fopen(argv[1], "rb"))) return 2;
    const auto n = get<uint32_t>();
    const auto base = get<uint64_t>();
    const auto size = get<uint32_t>();
    void* mem = reinterpret_cast<void*>(base);
    if (mmap(mem, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != mem) return 2;
    std::vector<uint32_t> after(size / 4), libs(size / 4);
    uint32_t bad = 0, inexact = 0, configured = 0;
    for (uint32_t c = 0; c < n; c++) {
        const auto op = get<uint32_t>();
        const auto d = get<std::array<float, 3>>();
        newLight = get<int32_t>(), lightAfter = get<int32_t>();
        rd(mem, size);
        const auto result = get<uint32_t>();
        std::vector<Entry> want(get<uint32_t>());
        for (auto& e : want) { e[0] = get<uint32_t>(); rd(&e[1], 40); }
        rd(after.data(), size);
        got.clear();
        auto& component = *reinterpret_cast<gsys::LocalDepthShadowComponent*>(kComponent);
        uint32_t r0 = 0;
        if (op == 0) r0 = component.Setup(*reinterpret_cast<gsys::LocalDepthShadowSetupArg*>(base + 0x40));
        else if (op == 1) component.SetDirection(*reinterpret_cast<nn::util::Float3*>(kDirection));
        else component.SetBoxPad(d[0], d[1], d[2]);
        std::memcpy(libs.data(), mem, size);
        configured += got.size() > 30;
        int r = got != want || r0 != result ? 2 : 0;
        for (uint32_t i = 0; i < libs.size() && r != 2; i++)
            if (libs[i] != after[i]) r = op == 1 && is_direction(4 * i) && libs_compare::near(libs[i], after[i]) ? 1 : 2;
        bad += r == 2, inexact += r == 1;
        if (r == 2 && bad < 5) {
            std::printf("case %u op %u%s\n", c, op, got != want ? " calls" : "");
            for (size_t i = 0; i < got.size() || i < want.size(); i++)
                if (i >= got.size() || i >= want.size() || got[i] != want[i]) {
                    if (i < got.size()) std::printf("  call %zu libs %lu %lx %lx\n", i, got[i][0], got[i][1], got[i][2]);
                    if (i < want.size()) std::printf("  call %zu engine %lu %lx %lx\n", i, want[i][0], want[i][1], want[i][2]);
                    break;
                }
            for (uint32_t i = 0, k = 0; i < libs.size() && k < 8; i++)
                if (libs[i] != after[i]) k++, std::printf("  +%04x libs %08x engine %08x\n", 4 * i, libs[i], after[i]);
        }
    }
    libs_compare::summary(n, bad, inexact);
    std::printf("set-ups with more than 30 calls: %u\n", configured);
    return bad != 0;
}
