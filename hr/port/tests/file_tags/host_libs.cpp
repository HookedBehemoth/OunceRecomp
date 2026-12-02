// gsys::TaggedFiles::HasTag (libs/src/gsys/gsys_FileTags.cpp, agl_Parameter.cpp's BymlArray) against the engine's f_83bc2a30
// (emu.py): the answer. Exact. Tag lists as pointers and in BYML files: arrays, dictionaries, hash arrays, either byte order.
// 11 of 11 planted bugs fail. Not tested: 0x10000 tags.
// Build and run: LIBS=1 hr/port/tests/run.sh file_tags [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "gsys/gsys_ModelActorInfo.h"

namespace {
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
std::string str() { std::string s(get<uint16_t>(), 0); rd(s.data(), s.size()); return s; }
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, yes = 0;
    for (uint32_t c = 0; c < n; c++) {
        const bool asList = get<uint8_t>();
        gsys::TaggedFiles files;
        files.tags.names.type = get<uint8_t>(), files.tags.names.nodeOffset = get<uint32_t>();
        std::vector<std::string> tags(get<uint16_t>());
        const int32_t index = get<int32_t>();
        const std::string tag = str();
        std::vector<const char*> names;
        for (auto& t : tags) t = str(), names.push_back(t.c_str());
        names.push_back(nullptr);
        const std::string data = str();
        files.tags.names.pFile = reinterpret_cast<const uint8_t*>(data.data());
        if (asList) files.tags.ppNames = names.data(), files.tags.count = (uint32_t)tags.size();
        uint8_t bits[0x400];
        rd(bits, sizeof bits);
        files.pBits = bits;
        const bool want = get<uint8_t>(), got = files.HasTag(index, tag.c_str());
        if (want != got) std::printf("case %u differs: type %x, list %d, %zu tags, file %d\n", c, files.tags.names.type, asList, tags.size(), index), bad++;
        yes += want;
    }
    std::printf("%u with the tag\n%u cases, %u differ\n", yes, n, bad);
    return bad != 0;
}
