// gsys::GetMaterialOptionBool and GetMaterialOptionString (libs/src/gsys/gsys_MaterialOptions.cpp, with
// sead::StringUtil::tryParseS32) against the engine's material_option_bool and material_option_string (emu.py). Exact.
// Build and run: LIBS=1 hr/port/tests/run.sh material_options [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

#include "gsys/gsys_ModelOptions.h"

namespace {
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
using nn::util::ResDic;
using nn::util::ResString;
struct Str { uint16_t length; char text[46]; };
std::deque<Str> g_strings;
std::deque<std::vector<uint64_t>> g_dics;
const ResString* text() {
    Str& s = g_strings.emplace_back();
    s = {};
    s.length = get<uint8_t>();
    rd(s.text, s.length);
    return reinterpret_cast<const ResString*>(&s);
}
ResDic* new_dic(int entries) {
    return reinterpret_cast<ResDic*>(g_dics.emplace_back(2 + 2 * (size_t)entries).data());
}
const ResDic* dic() {
    const int n = get<int32_t>();
    ResDic* d = new_dic(n + 1);
    d->count = n;
    for (int i = 0; i <= n; i++) {
        d->entries[i].refBit = get<int32_t>(), d->entries[i].children[0] = get<uint16_t>(), d->entries[i].children[1] = get<uint16_t>();
        d->entries[i].pKey = text();
    }
    return d;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, ones = 0, found = 0;
    for (uint32_t c = 0; c < n; c++) {
        g_strings.clear(), g_dics.clear();
        char key[64] = {};
        const uint8_t keyLength = get<uint8_t>();
        rd(key, keyLength);
        gsys::MaterialResource mat;
        gsys::MaterialRenderInfos infos;
        gsys::MaterialShadingData data;
        gsys::ShadingInfo info;
        const uint8_t own = get<uint8_t>();
        const uint32_t switches = get<uint32_t>();
        data.switchCount = get<uint16_t>(), data.firstIndex = get<uint16_t>();
        const bool table = get<uint8_t>();
        uint16_t idx[12];
        rd(idx, sizeof idx);
        const ResDic* ownDic = dic();
        const ResString* texts[8];
        for (auto& t : texts) t = text();
        mat.pRenderInfos = &infos, infos.pShadingData = own ? &data : nullptr, data.pInfo = own >= 2 ? &info : nullptr;
        info.pOptionDic = own == 3 ? ownDic : nullptr, data.pSwitches = &switches, data.ppTexts = texts, data.pIndices = table ? idx : nullptr;
        gsys::MaterialShadingModel models[2];
        const gsys::MaterialShadingModel* modelPtrs[2] = {&models[0], &models[1]};
        gsys::ShadingModelFile files[2];
        gsys::ShadingOption options[2][6];
        mat.shadingModelCount = get<uint8_t>(), mat.ppShadingModels = modelPtrs;
        for (uint32_t m = 0; m < mat.shadingModelCount; m++) {
            const bool has = get<uint8_t>();
            const ResDic* d = dic();
            files[m].pOptionDic = has ? d : nullptr, files[m].pOptions = options[m], models[m].pFile = &files[m];
            for (auto& o : options[m]) {
                const bool chosen = get<uint8_t>();
                o.defaultChoice = get<uint16_t>();
                ResDic* choices = new_dic(4);
                for (int i = 1; i <= 3; i++) choices->entries[i].pKey = text();
                o.pChoices = chosen ? choices : nullptr;
            }
        }
        const gsys::MaterialOptionName name = {key, keyLength};
        const uint32_t b = gsys::GetMaterialOptionBool(&mat, name);
        const char* s = gsys::GetMaterialOptionString(&mat, name);
        const uint32_t wantBool = get<uint32_t>();
        const bool has = get<uint8_t>();
        char want[256] = {};
        rd(want, get<uint8_t>());
        ones += wantBool, found += has;
        if (b != wantBool || (s != nullptr) != has || (s && std::strcmp(s, want) != 0)) {
            if (bad++ < 10) std::printf("case %u: bool %u/%u text %s/%s\n", c, b, wantBool, s ? s : "(null)", has ? want : "(null)");
        }
    }
    std::printf("%u cases, %u differ\n%u true, %u with a text\n", n, bad, ones, found);
    return bad != 0;
}
