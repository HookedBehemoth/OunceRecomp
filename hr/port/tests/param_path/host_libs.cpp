// gsys::ResolveParamPath (libs/src/gsys/gsys_ResourcePath.cpp) against the engine's f_803fbc80 (emu.py): the path in buffers
// of several sizes, and the physics path's call. Exact. 17 of 17 planted bugs fail. Not tested: texts
// of 0x400000 characters.
// Build and run: LIBS=1 hr/port/tests/run.sh param_path [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "gsys/gsys_ModelActorInfo.h"

namespace {
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
std::string str() { std::string s(get<uint16_t>(), 0); rd(s.data(), s.size()); return s; }
std::string g_log;
bool g_physics;
}  // namespace
namespace gsys {
bool ResolvePhysicsPath(sead::BufferedSafeString& out, const char* pReference, s32 unk) {
    const uint16_t n = (uint16_t)std::strlen(pReference);
    g_log.append((const char*)&n, 2).append(pReference).append((const char*)&unk, 4);
    if (g_physics) out.copy("physics");
    return g_physics;
}
}  // namespace gsys

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0;
    for (uint32_t c = 0; c < n; c++) {
        const int size = get<uint16_t>();
        g_physics = get<uint8_t>();
        const std::string ref = str(), wantLog = str(), want = str();
        std::vector<char> buffer(0x100);
        sead::BufferedSafeString out(buffer.data(), size);
        out.copy("old");
        g_log.clear();
        gsys::ResolveParamPath(out, ref.c_str());
        const bool ok = want == out.cstr() && g_log == wantLog;
        if (!ok) std::printf("case %u differs: '%s' size %d: '%s' want '%s'\n", c, ref.c_str(), size, out.cstr(), want.c_str());
        bad += !ok;
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
