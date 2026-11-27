// The host side of tests/program_locations: reads emu.py's cases, loads the same archives (with the synthetic kind
// words patched in), runs Sharcb::location on each case's program, variation, name and word state and compares the word
// bitwise with the engine's. Prints the fixed cases' words.
// Usage: host <cases.bin>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "sharcb.h"

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto get = [&](void* p, size_t n) { if (std::fread(p, 1, n, f) != n) throw std::runtime_error("short read"); };
    auto u32 = [&] { uint32_t v; get(&v, 4); return v; };
    auto str = [&] { std::string s(u32(), '\0'); get(s.data(), s.size()); return s; };
    std::vector<std::unique_ptr<hr::Sharcb>> arch;
    for (uint32_t i = 0, na = u32(); i < na; i++) {
        const std::string path = str();
        std::ifstream in(path, std::ios::binary);
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
        for (uint32_t k = 0, np = u32(); k < np; k++) {
            const uint32_t at = u32(), kinds = u32();
            std::memcpy(bytes.data() + at, &kinds, 4);
        }
        auto s = std::make_unique<hr::Sharcb>();
        std::string err;
        if (bytes.empty() || !s->parse(std::move(bytes), err)) {
            std::printf("%s: %s\n", path.c_str(), err.c_str());
            return 2;
        }
        arch.push_back(std::move(s));
    }
    const uint32_t n = u32();
    uint32_t differ = 0, found = 0, changed = 0;
    for (uint32_t ci = 0; ci < n; ci++) {
        const uint32_t a = u32(), pi = u32(), v = u32(), flags = u32(), in = u32(), want = u32();
        const std::string name = str();
        const hr::Sharcb::ProgramEntry& p = arch.at(a)->programs().at(pi);
        const uint32_t got = arch[a]->location(p, v, flags & 1, name, in);
        changed += got != in;
        found += (got & 0xff) != 0xff || (got >> 8 & 0xff) != 0xff || (got >> 16 & 0xff) != 0xff;
        if (flags & 2)
            std::printf("fixed: %s variation %u %s %s: engine %08x port %08x\n", p.name.c_str(), v,
                        flags & 1 ? "storage" : "uniform", name.c_str(), want, got);
        if (got != want && differ++ < 20)
            std::printf("case %u differs: archive %u %s (kinds %x) variation %u %s \"%s\" word %08x: engine %08x port %08x\n",
                        ci, a, p.name.c_str(), p.kinds, v, flags & 1 ? "storage" : "uniform", name.c_str(), in, want, got);
    }
    std::fclose(f);
    std::printf("words: %u changed by the resolve, %u with a location byte\n", changed, found);
    std::printf("program_locations: %u cases, %u differ\n", n, differ);
    return differ ? 1 : 0;
}
