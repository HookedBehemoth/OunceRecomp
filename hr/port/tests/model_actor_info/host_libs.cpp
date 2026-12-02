// gsys::SetModelActorInfo (libs/src/gsys/gsys_ModelActorInfo.cpp) against the engine's model_unit_actor_info_flags
// (emu.py): the info's name, radius, half diagonal and flags, and the look-up. Exact, but for the half diagonal (a
// relative 1e-5: the engine fuses its products).
// Build and run: LIBS=1 hr/port/tests/run.sh model_actor_info [seed]
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "gsys/gsys_ModelActorInfo.h"

namespace {
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
gsys::ActorInfoRecord g_record;
bool g_found;
int g_calls;
const char* g_name;
}  // namespace
namespace gsys {
const ActorInfoRecord* FindActorInfo(const char* pName) { g_calls++, g_name = pName; return g_found ? &g_record : nullptr; }
}

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, inexact = 0;
    for (uint32_t c = 0; c < n; c++) {
        const bool named = get<uint8_t>(), known = get<uint8_t>();
        g_found = get<uint8_t>();
        const bool sw = get<uint8_t>(), val = get<uint8_t>();
        gsys::ModelInfo info;
        info.flags = get<uint32_t>(), info.displayRadius = 7.0f, info.halfDiagonal = 8.0f;
        uint8_t bytes[0x80];
        rd(bytes, sizeof bytes);
        gsys::ActorInfoSwitches switches;
        std::memcpy(static_cast<void*>(&switches), bytes, sizeof switches);
        gsys::ActorInfoValues values;
        values.displayRadius = get<float>();
        rd(values.boxMax, 12), rd(values.boxMin, 12);
        static const char kName[] = "Enemy_Actor", kEmpty[] = "";
        g_record = {}, g_record.pSwitches = sw ? &switches : nullptr, g_record.pValues = val ? &values : nullptr;
        std::strcpy(g_record.name, "Rec");
        info.pActorName = named ? kName : kEmpty;
        gsys::PassUnit unit;
        unit.pInfo = &info, unit.pActorInfo = known ? &g_record : nullptr;
        g_calls = 0, g_name = nullptr;
        gsys::SetModelActorInfo(unit);
        const uint8_t name = get<uint8_t>(), calls = get<uint8_t>();
        const float radius = get<float>(), half = get<float>();
        const uint32_t flags = get<uint32_t>();
        inexact += info.halfDiagonal != half;
        const bool ok = info.pActorName == (name == 0 ? kName : name == 1 ? kEmpty : g_record.name) && g_calls == calls &&
                        (calls == 0 || g_name == kName) && info.displayRadius == radius &&
                        std::fabs(info.halfDiagonal - half) <= 1e-5f * half && info.flags == flags;
        if (!ok && bad++ < 10) std::printf("case %u: flags %x/%x radius %g/%g half %g/%g\n", c, info.flags, flags, info.displayRadius, radius, info.halfDiagonal, half);
    }
    std::printf("%u cases, %u differ\nbitwise: %u half diagonals not equal\n", n, bad, inexact);
    return bad != 0;
}
