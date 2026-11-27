// Runs hr/port/water/surface_sim_update.cpp's water_surface_sim_update on the cases emu.py wrote: replays the
// engine's call log through the hooks (each hook checks its tag and arguments against the next entry and returns the
// engine's result), then compares the crc32 of the whole data region (mapped at the address emu.py used) and that the
// log was used up. The image's string literals are mapped at their addresses.
// Build (repository root):
//   g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Ihr hr/port/tests/water_surface_sim_update/host.cpp
//       hr/port/water/surface_sim_update.cpp -o <scratch>/wssu_host
// Run: <scratch>/wssu_host <cases.bin>
#include <sys/mman.h>

#include <bit>
#include <utility>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "port/water/surface_sim_update.h"
#include "port/water/water_volume_list.h"

using namespace hr::port::water;

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x80000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);

enum Tag : uint64_t { T_CAST = 1, T_CAM, T_INT, T_HMAP, T_FILTER, T_SEED, T_HASH, T_ALIGN, T_COPY, T_FLAGS, T_FLUSH };

struct Entry { uint64_t tag; std::vector<uint64_t> w; };
std::vector<Entry> g_log;
size_t g_pos;
bool g_bad;
const char* g_why;

/// The next entry when it has the tag and its first words are `args`; else the case is marked bad
const uint64_t* next(uint64_t tag, std::initializer_list<uint64_t> args) {
    static const uint64_t zero[64] = {};
    if (g_pos >= g_log.size() || g_log[g_pos].tag != tag) {
        if (!g_bad) g_why = "call order";
        g_bad = true;
        return zero;
    }
    const Entry& e = g_log[g_pos++];
    size_t i = 0;
    for (uint64_t a : args) {
        if (i >= e.w.size() || e.w[i] != a) {
            if (!g_bad) g_why = "call arguments";
            g_bad = true;
        }
        ++i;
    }
    return e.w.data();
}

inline uint64_t u(const void* p) { return reinterpret_cast<uint64_t>(p); }

uint32_t crc32(const uint8_t* p, size_t n) {
    static uint32_t t[256];
    if (!t[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < n; i++) c = t[(c ^ p[i]) & 0xff] ^ (c >> 8);
    return c ^ 0xffffffffu;
}

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }

}  // namespace

namespace hr::port::water {
const void* sim_param_cast(const void* object, SimParamType type) {
    return reinterpret_cast<const void*>(next(T_CAST, {u(object), (uint64_t)type})[2]);
}
const NamedCamera* camera_find_by_name(const void* manager, const char* name) {
    return reinterpret_cast<const NamedCamera*>(next(T_CAM, {u(manager), u(name)})[2]);
}
int32_t int_param_value_call(uint64_t fn, const IntParam* p) { return (int32_t)next(T_INT, {u(p), fn})[2]; }
void sim_height_map_params(float* out0, float* out1, const EnvNode* env, uint64_t x3, float height) {
    const uint64_t* w = next(T_HMAP, {u(env), x3, std::bit_cast<uint32_t>(height)});
    uint32_t b[8];
    for (int i = 0; i < 8; i++) b[i] = (uint32_t)w[3 + i];
    std::memcpy(out0, b, 16);
    std::memcpy(out1, b + 4, 16);
}
bool sim_release_accepts(const void* filter, const StageHandle* handle) {
    const uint64_t* w = next(T_FILTER, {u(filter), u(handle)});
    if (w[3]) const_cast<StageHandle*>(handle)->refcount = (int32_t)w[4];   // the emulated filter changed the count
    return w[2] & 1;
}
uint64_t sim_handle_hash_seed(const StageNode* node) { return next(T_SEED, {u(node)})[1]; }
uint64_t sim_hash_murmur64a_cstr(const char* string, uint64_t seed) { return next(T_HASH, {u(string), seed})[2]; }
uint32_t sim_block_alignment(uint64_t fn, SimUniformBlock* block) {
    return (uint32_t)next(T_ALIGN, {u(block), fn})[2];
}
void libc_memcpy_to_guest(uint64_t dst, const void* src, uint64_t n) {
    const uint64_t* w = next(T_COPY, {dst, n});
    uint32_t b[32];
    std::memcpy(b, src, 0x80);
    for (int i = 0; i < 32; i++)
        if (w[2 + i] != b[i]) g_bad = true, g_why = "cUBO bytes";
}
uint32_t nvn_memory_pool_get_flags(uint64_t pool) { return (uint32_t)next(T_FLAGS, {pool})[1]; }
void nvn_memory_pool_flush_mapped_range(uint64_t pool, uint64_t offset, uint64_t size) {
    next(T_FLUSH, {pool, offset, size});
}
}  // namespace hr::port::water

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_data)
        return std::perror("mmap"), 2;
    // the image's string literals at their addresses (the port compares the pointers, then the bytes)
    const std::pair<uint64_t, const char*> lits[] = {{kNameMain, "Main"}, {kNameHyruleFieldAdult, "HyruleField_Adult"},
        {kNameHyruleFieldChild, "HyruleField_Child"}, {kNameKakarikoVillage, "KakarikoVillage"}, {kNameDungeon, "Dungeon"}};
    for (const auto& [a, str] : lits) {
        void* page = reinterpret_cast<void*>(a & ~uint64_t{0xfff});
        if (mmap(page, 0x2000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != page)
            return std::perror("mmap literal"), 2;
        std::memcpy(reinterpret_cast<void*>(a), str, std::strlen(str) + 1);
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n = 0, bad = 0;
    rd(f, n);
    for (uint32_t c = 0; c < n; c++) {
        std::memset(g_data, 0, kDataSize);
        uint32_t chunks = 0;
        if (!rd(f, chunks)) return 2;
        for (uint32_t k = 0; k < chunks; k++) {
            uint64_t a; uint32_t len;
            rd(f, a), rd(f, len);
            if (len && std::fread(reinterpret_cast<void*>(a), len, 1, f) != 1) return 2;
        }
        uint64_t p[3], o[7];
        SimCubo cubo;
        if (std::fread(p, sizeof p, 1, f) != 1 || std::fread(o, sizeof o, 1, f) != 1 ||
            std::fread(&cubo, sizeof cubo, 1, f) != 1)
            return 2;
        uint32_t entries = 0;
        rd(f, entries);
        g_log.assign(entries, {});
        for (auto& e : g_log) {
            uint64_t k;
            rd(f, e.tag), rd(f, k);
            e.w.resize(k);
            if (k && std::fread(e.w.data(), 8 * k, 1, f) != 1) return 2;
        }
        uint32_t crc;
        if (!rd(f, crc)) return 2;
        g_pos = 0;
        g_bad = false;
        g_why = "";
        const WaterSimGlobals g{reinterpret_cast<WaterHeightSource* const*>(&o[0]),
                                reinterpret_cast<const SimObject878* const*>(&o[1]),
                                reinterpret_cast<const SimObject740* const*>(&o[2]),
                                reinterpret_cast<const void* const*>(&o[3]),
                                reinterpret_cast<const StageHolder* const*>(&o[4]),
                                reinterpret_cast<const SimObject090* const*>(&o[5]),
                                reinterpret_cast<ReleaseQueue* const*>(&o[6])};
        water_surface_sim_update(reinterpret_cast<WaterSurfaceSim*>(p[0]), reinterpret_cast<const SimFrame*>(p[1]),
                                 reinterpret_cast<const SimView*>(p[2]), g, cubo);
        if (!g_bad && g_pos != g_log.size()) g_bad = true, g_why = "calls missing";
        if (!g_bad && crc32(g_data, kDataSize) != crc) g_bad = true, g_why = "memory";
        if (const char* d = std::getenv("WSSU_DUMP"); d && (uint32_t)std::atoi(d) == c) {   // debugging (emu.py's)
            std::vector<uint8_t> mem(kDataSize);
            FILE* mf = std::fopen((std::string(argv[1]) + ".mem").c_str(), "rb");
            if (mf && std::fread(mem.data(), kDataSize, 1, mf) == 1)
                for (uint64_t i = 0; i < kDataSize; i++)
                    if (mem[i] != g_data[i]) std::printf("  %#lx: engine %02x port %02x\n", kData + i, mem[i], g_data[i]);
        }
        if (g_bad && bad++ < 10) std::printf("case %u differs: %s (entry %zu of %zu)\n", c, g_why, g_pos, g_log.size());
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
