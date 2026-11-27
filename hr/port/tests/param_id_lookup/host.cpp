// Compares hr/port/foliage/param_id_lookup.cpp's murmur3_32, param_path_stem, param_id_map_init / _insert / _set /
// _find and vegetation_param_id_lookup with the engine's results from emu.py. Build (repository root):
//   g++ -std=c++20 -O2 -Ihr hr/port/tests/param_id_lookup/host.cpp hr/port/foliage/param_id_lookup.cpp -o host
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "port/foliage/param_id_lookup.h"

using namespace hr::port::foliage;

static FILE* f;
template <class T> static T rd() {
    T v{};
    if (std::fread(&v, sizeof v, 1, f) != 1) throw 1;
    return v;
}
static std::string rds(size_t n) {
    std::string s(n, '\0');
    if (n && std::fread(s.data(), 1, n, f) != n) throw 1;
    return s;
}

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    uint32_t bad = 0, hits = 0, lookups = 0;
    const uint32_t n = rd<uint32_t>();
    try {
        for (uint32_t c = 0; c < n; c++) {
            // hash
            const uint16_t hl = rd<uint16_t>();
            const uint32_t seed = rd<uint32_t>();
            const std::string s = rds(hl);
            const uint32_t hw = rd<uint32_t>();
            if (murmur3_32(s.c_str(), seed) != hw && bad++ < 10) std::printf("hash %u: len %u\n", c, hl);
            // stem
            const std::string p = rds(rd<uint16_t>());
            const std::string sw = rds(rd<uint16_t>());
            if (param_path_stem(p.c_str()) != sw && bad++ < 10)
                std::printf("stem %u: '%s' got '%s' want '%s'\n", c, p.c_str(), param_path_stem(p.c_str()).c_str(), sw.c_str());
            // map
            const uint16_t nset = rd<uint16_t>();
            std::vector<uint32_t> keys(nset);
            std::vector<int32_t> vals(nset);
            for (uint16_t j = 0; j < nset; j++) keys[j] = rd<uint32_t>(), vals[j] = rd<int32_t>();
            const uint32_t used = rd<uint32_t>();
            std::vector<std::array<uint32_t, 2>> want(2 * nset);
            for (auto& e : want) e[0] = rd<uint32_t>(), e[1] = rd<uint32_t>();
            ParamIdMap m;
            param_id_map_init(m, nset);
            for (uint32_t k : keys) param_id_map_insert(m, k);
            for (uint16_t j = 0; j < nset; j++) param_id_map_set(m, keys[j], (uint32_t)vals[j]);
            bool same = m.used == used;
            for (size_t i = 0; i < want.size(); i++)
                same = same && m.slots[i][0] == want[i][0] && (want[i][0] == 0 || m.slots[i][1] == want[i][1]);
            if (!same && bad++ < 10) std::printf("map %u: n %u used %u / %u\n", c, nset, m.used, used);
            // lookups on the engine's map
            ParamIdMap em;
            em.slots = want;
            em.used = used;
            for (int q = 0; q < 6; q++) {
                const std::string name = rds(rd<uint16_t>());
                const int32_t r = rd<int32_t>();
                lookups++;
                hits += r >= 0;
                const int32_t g = vegetation_param_id_lookup(em, name.c_str());
                if (g != r && bad++ < 10) std::printf("lookup %u: '%s' got %d want %d\n", c, name.c_str(), g, r);
            }
        }
    } catch (int) {
        std::printf("short file\n");
        return 2;
    }
    std::printf("%u cases, %u lookups (%u found), %u differ\n", n, lookups, hits, bad);
    return bad != 0;
}
