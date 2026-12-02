// gsys::ActorInfoTable::Find (libs/src/gsys/gsys_ActorInfoTable.cpp) against the engine's f_81127000 (emu.py): the records found
// or made, the calls, the hash slots, the records' numbers and names. Exact.
// Build and run: LIBS=1 hr/port/tests/run.sh actor_info_find [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "gsys/gsys_ModelActorInfo.h"

namespace {
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
gsys::ActorInfoTable g_table;
struct Fill { uint8_t a0; uint32_t bc; uint8_t values; } g_fill[6];
gsys::ActorInfoValues g_values[4];
std::string g_calls;
int g_held;
void call(int k, int64_t v) { g_calls += (char)k, g_calls += (char)v; if (g_held != 1) std::abort(); }
}  // namespace
namespace nn::os {
void LockMutex(MutexType*) { g_held++; }
void UnlockMutex(MutexType*) { g_held--; }
}
namespace gsys {
ActorInfoTable& GetActorInfoTable() { return g_table; }
void FillActorInfoRecord(ActorInfoRecord& r, s32) {
    const int64_t i = &r - g_table.pRecords;
    call(1, i);
    const Fill& x = g_fill[i % 6];
    r.pUnkA0 = x.a0 ? "1" : "", r.unkBc = x.bc, r.pValues = x.values ? &g_values[x.values] : nullptr;
}
struct Hook final : ActorInfoHook { void OnRecord(ActorInfoRecord& r) override { call(2, &r - g_table.pRecords); } } g_hook;
void CalcActorInfoBounds(ActorInfoBounds& b, ActorInfoRecord&) { call(3, &b - g_table.pBounds); }
}  // namespace gsys

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    g_values[2].pUnk58 = "1", g_values[3].pUnk78 = "1";
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, found = 0, made = 0;
    for (uint32_t c = 0; c < n; c++) {
        bool ok = true;
        auto check = [&](bool v, const char* what) {
            if (!v && ok) std::printf("case %u differs: %s\n", c, what);
            ok = ok && v;
        };
        uint32_t hashes[16], wantHashes[16];
        int16_t indices[16], wantIndices[16];
        static gsys::ActorInfoRecord records[8];
        static gsys::ActorInfoBounds bounds[8];
        for (auto& r : records) std::memset((void*)&r, 0xcd, sizeof r);
        g_table = {}, g_table.pHook = &gsys::g_hook;
        g_table.slotCount = get<uint32_t>(), g_table.recordCount = get<uint32_t>(), g_table.boundsCount = get<uint32_t>(), g_table.nextRecord = get<uint32_t>();
        const uint8_t done = get<uint8_t>();
        const int m = get<uint8_t>();
        rd(hashes, 64), rd(indices, 32);
        for (auto& x : g_fill) x.a0 = get<uint8_t>(), x.bc = get<uint32_t>(), x.values = get<uint8_t>();
        for (int i = 0; i < 8; i++) bounds[i].flags = (done >> i & 1) << 8;
        g_table.pHashes = hashes, g_table.pIndices = indices, g_table.pRecords = records, g_table.pBounds = bounds;
        for (int i = 0; i < m; i++) {
            std::string name(get<uint8_t>(), 0);
            rd(name.data(), name.size());
            g_calls.clear();
            const gsys::ActorInfoRecord* r = gsys::FindActorInfo(name.c_str());
            check((r ? (int32_t)(r - records) : -1) == get<int32_t>(), "record");
            std::string calls(2 * get<uint8_t>(), 0);
            rd(calls.data(), calls.size());
            check(calls == g_calls && g_held == 0, "calls");
            found += r != nullptr, made += !calls.empty();
        }
        rd(wantHashes, 64), rd(wantIndices, 32);
        check(!std::memcmp(hashes, wantHashes, 64), "hashes"), check(!std::memcmp(indices, wantIndices, 32), "indices");
        check(g_table.slotsUsed == get<int32_t>(), "slots used"), check(g_table.nextRecord == get<uint32_t>(), "next record");
        for (int i = 0; i < 6; i++) {
            uint8_t b[0x45];
            rd(b, sizeof b);
            check(!std::memcmp(b, reinterpret_cast<const uint8_t*>(&records[i]) + 0x10, sizeof b), "record name");
        }
        bad += !ok;
    }
    std::printf("found %u, made %u\n%u cases, %u differ\n", found, made, n, bad);
    return bad != 0;
}
