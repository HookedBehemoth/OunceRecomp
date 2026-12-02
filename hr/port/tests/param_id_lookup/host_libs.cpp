// gsys::FoliageParamIdMap, ExtractFoliageParamPathStem (libs/src/gsys/gsys_Foliage.cpp) and
// nn::util::CalculateMurmur3Hash32 against the engine's murmur3_32, f_80cb2320, id maps and lookups (emu.py).
// Build and run: LIBS=1 hr/port/tests/run.sh param_id_lookup [seed]
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "gsys/gsys_Foliage.h"
#include "nn/util/util_Hash.h"
#include <cstdlib>
#include "gsys/gsys_Env.h"

// (the test never writes the environment block)
void gsys::RmViewRecord::WriteEnvBlock(s32) { std::abort(); }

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
            if (nn::util::CalculateMurmur3Hash32(s.data(), s.size(), seed) != hw && bad++ < 10) std::printf("hash %u: len %u\n", c, hl);
            // stem
            const std::string p = rds(rd<uint16_t>());
            const std::string sw = rds(rd<uint16_t>());
            char stem[0x100];
            gsys::ExtractFoliageParamPathStem(p.c_str(), stem, sizeof stem);
            if (sw != stem && bad++ < 10) std::printf("stem %u: '%s' got '%s' want '%s'\n", c, p.c_str(), stem, sw.c_str());
            // map
            const uint16_t nset = rd<uint16_t>();
            std::vector<uint32_t> keys(nset);
            std::vector<int32_t> vals(nset);
            for (uint16_t j = 0; j < nset; j++) keys[j] = rd<uint32_t>(), vals[j] = rd<int32_t>();
            const uint32_t used = rd<uint32_t>();
            std::vector<gsys::FoliageParamIdSlot> want(2 * nset), got(2 * nset);
            for (auto& e : want) e.key = rd<uint32_t>(), e.value = rd<uint32_t>();
            gsys::FoliageParamIdMap m{got.data(), 0, 2u * nset};
            m.Clear();
            for (uint32_t k : keys) m.Insert(k);
            for (uint16_t j = 0; j < nset; j++) m.Set(keys[j], (uint32_t)vals[j]);
            bool same = m.used == used;
            for (size_t i = 0; i < want.size(); i++)
                same = same && got[i].key == want[i].key && (want[i].key == 0 || got[i].value == want[i].value);
            if (!same && bad++ < 10) std::printf("map %u: n %u used %u / %u\n", c, nset, m.used, used);
            // lookups on the engine's map
            const gsys::FoliageParamIdMap em{want.data(), used, 2u * nset};
            for (int q = 0; q < 6; q++) {
                const std::string name = rds(rd<uint16_t>());
                const int32_t r = rd<int32_t>();
                lookups++;
                hits += r >= 0;
                const int32_t g = em.LookupByPath(name.c_str());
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
