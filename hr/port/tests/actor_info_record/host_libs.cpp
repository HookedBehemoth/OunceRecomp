// gsys::FillActorInfoRecord, CalcActorInfoBounds (libs/src/gsys/gsys_ActorInfoRecord.cpp) against actor_info_fill and
// f_80972f70 (emu.py). Exact.
// Build and run: LIBS=1 hr/port/tests/run.sh actor_info_record [seed]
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
std::string str() { std::string s(get<uint8_t>(), 0); rd(s.data(), s.size()); return s; }
std::string g_log, g_path;
int32_t g_index;
const gsys::ActorInfoValues* g_row;
bool g_fail;
int g_allocs, g_params;
alignas(16) uint8_t g_mem[0x3000];
}  // namespace
namespace gsys {
s32 FindActorParamIndex(const char* p) { g_path = p; return g_index; }
const ActorInfoValues* FindActorInfoValues(const char*) { return g_row; }
void FillActorInfoRecordFromParam(ActorInfoRecord&) { g_params++; }
void* AllocActorInfoMemory(u64 size, s32 al) {
    const uint32_t a[2] = {(uint32_t)size, (uint32_t)al};
    g_log += 'A', g_log.append((const char*)a, 8);
    return ++g_allocs == 2 && g_fail ? nullptr : g_mem + (g_allocs == 2 ? 0x100 : 0);
}
}  // namespace gsys

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, blocks = 0;
    for (uint32_t c = 0; c < n; c++) {
        bool ok = true;
        auto check = [&](bool v, const char* what) {
            if (!v && ok) std::printf("case %u differs: %s\n", c, what);
            ok = ok && v;
        };
        const int mode = get<uint8_t>(), row = get<uint8_t>();
        g_index = get<int32_t>();
        gsys::ActorInfoValues v;
        v.unk84 = get<uint32_t>(), v.unk90 = get<int32_t>(), rd(v.unk98, 12), v.unkb4 = get<float>();
        gsys::ActorInfoRecord r;
        r.unkBc = get<uint32_t>();
        rd(&v.unke0, 7);
        uint8_t arr[4][16];
        agl::utl::BymlIter* iters[4] = {&v.unk10, &v.unk20, &v.unk30, &v.unk40};
        for (int i = 0; i < 4; i++) rd(arr[i], 16), iters[i]->pFile = arr[i], iters[i]->nodeOffset = get<uint8_t>(), iters[i]->type = get<uint8_t>();
        const std::string name = str(), path = str(), n0 = str(), n1 = str(), n2 = str();
        std::memcpy(r.name, name.c_str(), name.size() + 1);
        std::memset(r.fileName, 0xcd, sizeof r.fileName);
        v.pPath = path.c_str(), v.pUnk50 = n0.c_str(), v.pUnk60 = n1.c_str(), v.pUnk68 = n2.c_str();
        g_row = row ? &v : nullptr, g_params = 0;
        gsys::FillActorInfoRecord(r, mode);
        check(g_path == str(), "path"), check(g_params == get<uint8_t>(), "from param");
        if (row && !(mode & 1)) {
            check(str() == r.fileName, "file name");
            uint8_t w[25];
            rd(w, 25);
            check(!std::memcmp(w, &r.unk94, 9), "hash"), check(!std::memcmp(w + 9, r.unkB0, 12), "b0"), check(!std::memcmp(w + 21, &r.unkBc, 4), "bc");
        }
        if (!(mode & 1)) check(str() == r.pUnkA0, "a0"), check(str() == r.pUnkA8, "a8");
        check(get<uint32_t>() == r.unkC0, "c0"), check(get<int32_t>() == r.paramIndex, "index");

        const bool done = get<uint8_t>(), hasName = get<uint8_t>();
        g_fail = get<uint8_t>();
        const bool own = get<uint8_t>();
        r.pUnkA0 = hasName ? "k" : "", r.pValues = own ? &v : nullptr;
        gsys::ActorInfoBounds b;
        b.flags = (done ? 0x100u : 0u) | 0x41u;
        g_log.clear(), g_allocs = 0;
        std::memset(g_mem, 0, sizeof g_mem);
        gsys::CalcActorInfoBounds(b, r);
        check(get<uint8_t>() == (b.pRecord == &r), "record"), check(get<uint8_t>() == ((uint8_t*)b.pBlock == g_mem), "block"), check(get<uint32_t>() == b.flags, "flags");
        check(str() == g_log, "allocations");
        uint8_t w[0x38 + 1 + 0x10 + 0xc8];
        rd(w, sizeof w);
        check(!std::memcmp(w, g_mem, 0x38), "block values"), check(w[0x38] == (*(uint8_t**)(g_mem + 0x38) == g_mem + 0x100), "entries");
        check(!std::memcmp(w + 0x39, g_mem + 0x40, 0x10), "block end"), check(!std::memcmp(w + 0x49, g_mem + 0x100, 0xc8), "entry values");
        blocks += w[0x38], bad += !ok;
    }
    std::printf("%u with entries\n%u cases, %u differ\n", blocks, n, bad);
    return bad != 0;
}
