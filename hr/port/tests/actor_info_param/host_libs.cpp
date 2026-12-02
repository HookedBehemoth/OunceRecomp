// gsys::FindActorParamIndex, FindActorInfoValues, FillActorInfoRecordFromParam (libs/src/gsys/gsys_ActorInfoParam.cpp) against
// the engine's (emu.py): the index, the row, the record and the calls in order. Exact.
// Build and run: LIBS=1 hr/port/tests/run.sh actor_info_param [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "gsys/gsys_ModelActorInfo.h"

namespace {
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
std::string str() { std::string s(get<uint16_t>(), 0); rd(s.data(), s.size()); return s; }
gsys::TaggedFiles g_tagged;
gsys::TaggedFileList& g_files = g_tagged.files;
const char* const kTags[] = {"IsFarActor", "UsePreActorRenderer"};
gsys::ActorInfoRows g_rows;
std::string g_log;
void put(const void* p, size_t n) { g_log.append((const char*)p, n); }
void text(const char* s) { const uint16_t n = (uint16_t)std::strlen(s); put(&n, 2), put(s, n); }
bool g_res, g_res2, g_enabled;
int g_held;
uint8_t g_bits[4];
struct Resolver final : gsys::ParamPathResolver {
    void Resolve(sead::BufferedSafeString& o, const char* p) override { o.format("v/%.80s", p); }
    bool IsEnabled() override { return g_enabled; }
} g_resolver;
gsys::ActorParamResource g_resources[2];
std::map<const void*, bool> g_cast;
}  // namespace
namespace agl::utl {
const void* CastParameterObject(const void* p, const ParameterTypeId&) { return g_cast[p] ? p : nullptr; }
}
namespace gsys {
const TaggedFiles& GetTaggedFiles() { return g_tagged; }
ParamPathResolver& GetParamPathResolver() { return g_resolver; }
bool ResolvePhysicsPath(sead::BufferedSafeString&, const char*, s32) { return false; }
const ActorInfoRows& GetActorInfoRows() { return g_rows; }
ActorParamResource* AcquireActorParam(const char* p) { g_log += '\1', text(p); return g_res ? (g_held++, &g_resources[0]) : nullptr; }
ActorParamResource* AcquireSystemSetting(const char* p) { g_log += '\2', text(p); return g_res2 ? (g_held++, &g_resources[1]) : nullptr; }
void ReleaseActorParam(ActorParamResource* r) { if (!r) std::abort(); g_held--; }
}  // namespace gsys

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, found = 0, rowsFound = 0, filled = 0;
    for (uint32_t c = 0; c < n; c++) {
        bool ok = true;
        auto check = [&](bool v, const char* what) {
            if (!v && ok) std::printf("case %u differs: %s\n", c, what);
            ok = ok && v;
        };
        // files
        const std::string actor = str();
        const bool asList = get<uint8_t>();
        g_files = {};
        g_files.paths.type = get<uint8_t>();
        const int nf = get<uint16_t>();
        std::vector<uint8_t> data(get<uint16_t>() + 16);
        g_files.paths.nodeOffset = get<uint32_t>();
        rd(data.data(), data.size() - 16);
        g_files.paths.pFile = data.data();
        std::vector<std::string> texts((size_t)nf * 3);
        std::vector<gsys::TaggedFile> files((size_t)nf);
        std::vector<const gsys::TaggedFile*> list;
        if (asList) {
            for (auto& t : texts) t = str();
            for (int i = 0; i < nf; i++) { for (int k = 0; k < 3; k++) files[(size_t)i].pTexts[k] = texts[(size_t)(3 * i + k)].c_str(); list.push_back(&files[(size_t)i]); }
            static const gsys::TaggedFile* none[1];
            g_files.ppFiles = nf ? list.data() : none, g_files.fileCount = (uint32_t)nf;
        }
        const int32_t wantIndex = get<int32_t>(), index = gsys::FindActorParamIndex(actor.c_str());
        if (wantIndex != index) std::printf("case %u: file %d / %d of %d (list %d type %x)\n", c, wantIndex, index, nf, asList, g_files.paths.type);
        check(wantIndex == index, "file"), found += wantIndex >= 0;
        // rows
        const int nr = get<uint8_t>();
        std::vector<std::string> names((size_t)nr);
        std::vector<gsys::ActorInfoValues> rows((size_t)nr);
        std::vector<const gsys::ActorInfoValues*> ptrs;
        for (int i = 0; i < nr; i++) names[(size_t)i] = str(), rows[(size_t)i].pRowName = names[(size_t)i].c_str(), ptrs.push_back(&rows[(size_t)i]);
        g_rows.count = (uint32_t)nr, g_rows.ppRows = ptrs.data();
        const std::string key = str();
        const int32_t wantRow = get<int32_t>();
        const gsys::ActorInfoValues* r = gsys::FindActorInfoValues(key.c_str());
        check((r ? (int32_t)(r - rows.data()) : -1) == wantRow, "row"), rowsFound += wantRow >= 0;
        // record
        g_res = get<uint8_t>(), g_res2 = get<uint8_t>(), g_enabled = get<uint8_t>(), rd(g_bits, 4), g_held = 0;
        g_tagged.tags.ppNames = kTags, g_tagged.tags.count = 2, g_tagged.pBits = g_bits;
        const bool hasParam = get<uint8_t>(), hasSetting = get<uint8_t>();
        gsys::ActorParam params[3];
        gsys::ActorSystemSetting settings[3];
        gsys::ParamNameMap more[3];
        gsys::ParamNameNode nodes[3][2][5];
        std::string values[3][2][5], settingTexts[3];
        agl::utl::ParameterNodeLink links[6];
        for (int kind = 0; kind < 2; kind++) {
            const int depth = get<uint8_t>();
            for (int d = 0; d < depth; d++) {
                agl::utl::ParameterObjHeader& h = kind ? (agl::utl::ParameterObjHeader&)settings[d] : params[d];
                const void* next = kind ? (const void*)&settings[d + 1 < 3 ? d + 1 : 0] : &params[d + 1 < 3 ? d + 1 : 0];
                const bool hasParent = get<uint8_t>(), hasLink = get<uint8_t>();
                agl::utl::ParameterNodeLink& l = links[3 * kind + d];
                l.generation = get<uint8_t>(), l.pObject = get<uint8_t>() ? next : nullptr;
                h.hasParent = hasParent, h.pParentLink = hasLink ? &l : nullptr, h.linkGeneration = 0;
                g_cast[&h] = get<uint8_t>();
                if (kind == 0) {
                    params[d].ownComponents = get<uint8_t>();
                    const int nm = get<uint8_t>();
                    for (int m = 0; m < nm; m++) {
                        gsys::ParamNameMap& map = m ? more[d] : params[d].components;
                        map = {};
                        if (m) params[d].components.pNext = &map;
                        const int cnt = get<uint8_t>();
                        const auto link = [&](uint8_t i) { return i == 255 ? nullptr : &nodes[d][m][i]; };
                        for (int i = 0; i < cnt; i++) {
                            auto& x = nodes[d][m][i];
                            x.hash = get<uint64_t>(), x.pLess = link(get<uint8_t>()), x.pGreater = link(get<uint8_t>());
                            values[d][m][i] = str(), x.pValue = values[d][m][i].c_str();
                        }
                        map.pRoot = cnt ? &nodes[d][m][0] : nullptr;
                    }
                } else {
                    auto& s = settings[d];
                    s.unk40 = get<int32_t>(), s.unk44 = get<int32_t>(), s.ownUnk40 = get<uint8_t>(), s.ownUnk38 = get<uint8_t>(), s.ownUnk44 = get<uint8_t>();
                    settingTexts[d] = str(), s.pUnk38 = settingTexts[d].c_str();
                }
            }
        }
        g_resources[0].pParam = hasParam ? &params[0] : nullptr, g_resources[1].pParam = hasSetting ? &settings[0] : nullptr;
        gsys::ActorInfoRecord rec;
        const std::string name = str();
        std::memcpy(rec.name, name.c_str(), name.size() + 1);
        rec.unkBc = get<uint32_t>(), rec.paramIndex = get<int32_t>();
        const std::string old = str();
        std::memset(rec.fileName, 0xcd, sizeof rec.fileName), std::memcpy(rec.fileName, old.c_str(), old.size() + 1);
        std::memset(&rec.unk94, 0xcd, 9);
        rec.pUnkA0 = rec.pUnkA8 = "k";
        g_log.clear();
        gsys::FillActorInfoRecordFromParam(rec);
        const int nl = get<uint16_t>(), released = get<uint16_t>();
        std::string want((size_t)nl, 0);
        rd(want.data(), want.size());
        check(want == g_log, "calls"), check(g_held == 0 && released == 1 * g_res, "references");
        check(str() == rec.fileName, "file name");
        uint8_t w[9];
        rd(w, 9);
        check(!std::memcmp(w, &rec.unk94, 9), "values"), check(get<uint32_t>() == rec.unkBc, "bc");
        check(str() == rec.pUnkA0, "a0"), check(str() == rec.pUnkA8, "a8");
        filled += g_res && hasParam, bad += !ok;
    }
    std::printf("%u files, %u rows, %u records\n%u cases, %u differ\n", found, rowsFound, filled, n, bad);
    return bad != 0;
}
