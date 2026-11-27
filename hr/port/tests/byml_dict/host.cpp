// Compares hr/port/param/byml_dict.cpp's byml_try_get_int with the engine's 0x805ce4c0 results from emu.py, and
// checks byml_dict_float_or_one against the same search (value for a 0xd2 entry, else 1.0). Build (repository root):
//   g++ -std=c++20 -O2 -ffp-contract=off -Ihr hr/port/tests/byml_dict/host.cpp hr/port/param/byml_dict.cpp -o host
#include <cstdio>
#include <cstring>
#include <vector>

#include "port/param/byml_dict.h"

using namespace hr::port::param;

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n = 0;
    if (std::fread(&n, 4, 1, f) != 1) return 2;
    constexpr size_t kFile = 0x4000;
    std::vector<uint8_t> file(0x10000);
    uint32_t bad = 0, found = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t node; uint8_t type; char key[65] = {}; uint8_t ret; uint32_t out;
        std::memset(file.data(), 0, file.size());
        if (std::fread(file.data(), kFile, 1, f) != 1 || std::fread(&node, 4, 1, f) != 1 ||
            std::fread(&type, 1, 1, f) != 1 || std::fread(key, 64, 1, f) != 1 || std::fread(&ret, 1, 1, f) != 1 ||
            std::fread(&out, 4, 1, f) != 1)
            return 2;
        BymlIter it{file.data(), node, type};
        int32_t v = 0x5a5a5a5a;
        const bool r = byml_try_get_int(it, &v, key);
        if (r != (ret != 0) || (uint32_t)v != out) {
            if (bad < 10) std::printf("case %u: port %d %08x engine %d %08x\n", i, r, (uint32_t)v, ret, out);
            bad++;
        }
        found += r;
        uint32_t e = 0, val = 0;
        const bool hit = byml_dict_find(it, key, e, val);
        const uint32_t want = hit && (e >> 24) == 0xd2 ? val : 0x3f800000u;
        if (byml_dict_float_or_one(it, key) != want) bad++;
    }
    std::printf("%u cases, %u found, %u differ\n", n, found, bad);
    return bad != 0;
}
