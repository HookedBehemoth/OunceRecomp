// gsys::SetupModelInstance (libs/src/gsys/gsys_ModelOptions.cpp: the whole model_instance_setup, with every step it
// calls in gsys_ModelSetup.cpp and gsys_ModelUnit.cpp) and gsys::CreateModelInfo against the engine's functions
// (emu.py): the unit, its info and records, the material set, the LOD blocks, the view caches, the items, and the
// parameter, fade and view parameter calls in order. Exact, but for the LOD tables' floats (a relative 1e-4). The
// engine's render info r_nbake_cast_ao is read without its count's test; libs tests it (the cases have a value).
// Build and run: LIBS=1 hr/port/tests/run.sh model_instance_setup [seed]
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "gsys/gsys_ModelItems.h"
#include "gsys/gsys_ModelOptions.h"
#include "../libs_compare.h"

namespace {
constexpr int kM = 4, kV = 3, kS = 5;
const char* const kBools[] = {"o_water_volume", "o_water_volume_surface", "o_indirect_after_opa", "o_far_material",
                              "o_enable_softedge_blend_official", "o_enable_vertex_deformation",
                              "o_enable_vertex_deformation_dir_offset_shadow_only", "o_enable_bake_texture",
                              "o_inner_material", "o_inner_material_probe"};
const char* const kStrs[] = {"o_material_attribute", "o_vertex_deformation_type", "o_special_material_behave", "o_water_type"};
const char* const kInfos[] = {"r_cube_map_force", "r_indirect_water_copy_full", "r_indirect_xlu_copy_full",
                              "r_polygon_offset_force", "r_nbake_cast_ao", "r_other"};
const char* const kParams[] = {"p_force_indoor", "p_force_outdoor", "p_bake_develop", "p_shadow_alpha"};
const char* const kStrings[] = {"0", "1", "2", "3", "4", "5", "7", "x", "", "10", "22"};
const char* const kTexts[] = {"1", "0", "true", "false", "10", ""};
const char* const kShadings[] = {"Model", "TerrainGround", "Land_TempleOfTime_Inside_A_01"};
const char* const kModels[] = {"Land_TempleOfTime_Inside_A_01", "Land_Gerudo_FortressRoom_A_01", "Obj_Gerudo_SwitchShutter_A_05",
                               "Land_ShadowTemple_Room_A_14", "Obj_Other"};
const char* const kShapes[] = {"Wall__Mt_CmnTex_Map_GerudoFortressRoom_Interior_BrickRockWall_A_01",
                               "Wall__Mt_CmnTex_Map_GerudoFortressRoom_Interior_BrickPlasterWall_A_01",
                               "block_100__Mt_Rock_ShadowTemple_Wall_A_Blend_Moss", "block_11__Mt_Rock_ShadowTemple_Wall_A",
                               "polySurface747__Mt_Wood_ShadowTemple_Trim_A_Moss", "Other__Mt_Other"};
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }

struct Call { uint8_t kind; int64_t a, b, c; };
std::vector<Call> g_got, g_want;
void read_calls() {
    g_want.resize(get<uint32_t>());
    for (Call& w : g_want) w.kind = get<uint8_t>(), w.a = get<int64_t>(), w.b = get<int64_t>(), w.c = get<int64_t>();
}
bool same_calls() {
    if (g_got.size() != g_want.size()) return false;
    for (size_t i = 0; i < g_got.size(); i++)
        if (g_got[i].kind != g_want[i].kind || g_got[i].a != g_want[i].a || g_got[i].b != g_want[i].b || g_got[i].c != g_want[i].c) return false;
    return true;
}
void note(uint8_t kind, int64_t a = 0, int64_t b = 0, int64_t c = 0) { g_got.push_back({kind, a, b, c}); }

gsys::MaterialResource g_res[kM];
uint8_t g_bools[kM][10], g_strs[kM][4];
int8_t g_index[kM][4];
const gsys::ModelManager* g_manager;
uint64_t value_of(uint64_t v) {   // (a manager's address: its offset)
    const uint64_t base = reinterpret_cast<uint64_t>(g_manager);
    return v >= base && v < base + sizeof(gsys::ModelManager) ? v - base : v;
}
template <size_t N> int name_index(const char* const (&names)[N], const std::string& s) {
    for (size_t i = 0; i < N; i++)
        if (s == names[i]) return (int)i;
    std::printf("unknown name %s\n", s.c_str());
    std::exit(3);
}

struct HostPass final : gsys::PassUnit {
    s32 mats = 0;
    bool skip = false;
    float box[6];
    s32 GetMaterialCount() const override { return mats; }
    bool SkipsInstanceSetup() const override { return skip; }
    void GetBounds(f32 out[6]) const override { std::memcpy(out, box, sizeof box); }
    s32 FindMaterialParam(s32 m, const char* pName) const override { return g_index[m][name_index(kParams, pName)]; }
    void SetMaterialParamBool(s32 m, s32 p, bool v) override { note(1, m, p, v); }
    void SetMaterialParamFloat(s32 m, s32 p, f32 v) override { note(2, m, p, std::bit_cast<uint32_t>(v)); }
};
struct HostSetup final : gsys::SetupUnit {
    void OnViewParamChanged(s32 slot, u64 value, s32 view) override { note(3, slot, (int64_t)value_of(value), view); }
};
struct HostSource final : gsys::ProbePointManager {
    u64 value = 0;
    s32 AllocPoint() override { return 0; }
    void SetPoint(s32, const f32*) override {}
    void FreePoint(s32) override {}
    u64 GetViewParam() const override { return value; }
};
alignas(16) uint8_t g_memory[2][0x100];
bool g_null;
}  // namespace

namespace gsys {
void SetModelActorInfo(PassUnit&) { note(6); }
u32 GetMaterialOptionBool(const MaterialResource* p, const MaterialOptionName& n) {
    return g_bools[p - g_res][name_index(kBools, std::string(n.pText, n.length))];
}
const char* GetMaterialOptionString(const MaterialResource* p, const MaterialOptionName& n) {
    const uint8_t t = g_strs[p - g_res][name_index(kStrs, std::string(n.pText, n.length))];
    return t < 16 ? kStrings[t] : nullptr;
}
void SetModelMaterialFade(PassUnit&, s32 m, u32 flag, f32 v) { note(4, m, flag, std::bit_cast<uint32_t>(v)); }
void* AllocSetupMemory(void*, u64 size, s32 alignment) {
    const bool null = g_null && size != 0x98;
    note(8, (int64_t)size, alignment, !null);
    if (null) return nullptr;
    void* p = g_memory[size == 0x98];
    std::memset(p, 0xa5, size);
    return p;
}
}  // namespace gsys

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, bad_info = 0, inexact = 0, occluders = 0;
    for (uint32_t c = 0; c < n; c++) {
        HostPass pass;
        HostSetup unit;
        gsys::ModelUnit mu;
        pass.mats = get<int32_t>();
        const int32_t views = get<int32_t>(), shapes = get<int32_t>();
        unit.queryFlags = pass.queryFlags = get<uint16_t>(), unit.state = get<uint16_t>(), unit.lodCount = get<uint8_t>();
        pass.visibleCount = get<uint16_t>(), unit.unitFlags = get<uint16_t>();
        const bool ptrs = get<uint8_t>();
        pass.skip = get<uint8_t>();
        HostSource source;
        source.value = get<uint64_t>();
        unit.pFileName = kModels[get<uint8_t>()];
        gsys::ModelInfo info;
        rd(static_cast<void*>(&info), sizeof info);
        gsys::ModelInfoRecord records[kM];
        rd(static_cast<void*>(records), sizeof records);
        info.pRecords = records;
        gsys::ModelUnitParams params;
        params.pInfo = &info;
        gsys::ModelManager manager;
        g_manager = &manager;
        manager.lodFar = get<float>(), manager.lodRadiusScale = get<float>(), manager.lodRamp = get<float>(), manager.lodAreaScale = get<float>();
        manager.lodRampLimit = get<float>(), manager.lodOffset = get<float>(), manager.lodScale = get<float>(), manager.lodOffsetByEnv = get<uint8_t>();
        manager.farExtent = get<float>(), manager.occluderTriangles = get<uint32_t>(), manager.bakeDevelop = get<uint8_t>();
        gsys::ModelSetupEnv env;
        gsys::ShadowQuality q;
        env.flagsE20 = get<uint32_t>(), env.flagsE30 = get<uint32_t>(), env.pShadowQuality = &q, env.pProbePoints = &source;
        q.unk20 = get<uint8_t>(), q.flags = get<uint32_t>(), q.flags8a = get<uint8_t>();
        for (int k = 0; k < 4; k++) q.minExtent[k] = get<float>(), q.minRatio[k] = get<float>();
        rd(pass.box, sizeof pass.box);
        gsys::PassMaterialSet set;
        gsys::MaterialSetEntry entries[kM];
        gsys::MaterialViewEntry viewEntries[kM * kV];
        static gsys::ModelLodBlock blocks[kV], wantBlocks[kV];
        rd(reinterpret_cast<uint8_t*>(&set) + 0x18, 0x20);
        rd(entries, sizeof entries), rd(viewEntries, sizeof viewEntries), rd(static_cast<void*>(blocks), sizeof blocks);
        uint8_t caches[kV][0x78] = {};
        set.pViewCaches = reinterpret_cast<gsys::ShapeViewCache*>(caches[0]), set.pMaterials = entries, set.pViews = viewEntries;
        // the materials
        gsys::Material materials[kM];
        const gsys::Material* matPtrs[kM];
        gsys::MaterialShading shading[kM];
        gsys::MaterialRenderInfos infos[kM];
        gsys::ShadingInfo owners[kM];
        gsys::MaterialShadingData ownerPtrs[kM];
        using Dic = nn::util::ResDic;
        std::vector<uint64_t> dics[kM];
        struct Str { uint16_t length; char text[30]; };
        Str strings[kM][8], keyStrings[8];
        const Str* values[kM][8];
        uint16_t counts[kM][8], offsets[kM][8];
        for (int i = 0; i < 6; i++) keyStrings[i].length = (uint16_t)std::strlen(kInfos[i]), std::strcpy(keyStrings[i].text, kInfos[i]);
        keyStrings[6].length = 0;
        for (int m = 0; m < kM; m++) {
            gsys::MaterialResource& r = g_res[m];
            r = {};
            r.pShadingName = kShadings[get<uint8_t>()];
            r.unk15b = get<uint8_t>(), r.flags15d = get<uint8_t>(), r.flags160 = get<uint8_t>(), r.flags161 = get<uint8_t>(),
            r.flags208 = get<uint8_t>(), r.flags209 = get<uint8_t>();
            rd(g_bools[m], 10), rd(g_strs[m], 4), rd(g_index[m], 4);
            const uint8_t kind = get<uint8_t>(), nk = get<uint8_t>();
            uint8_t key[8];
            for (int i = 0; i < nk; i++) {
                key[i] = get<uint8_t>();
                const uint8_t t = get<uint8_t>();
                strings[m][i].length = (uint16_t)std::strlen(kTexts[t]), std::strcpy(strings[m][i].text, kTexts[t]);
                counts[m][i] = get<uint8_t>(), offsets[m][i] = (uint16_t)(8 * (nk - 1 - i)), values[m][nk - 1 - i] = &strings[m][i];
            }
            dics[m].assign((sizeof(Dic) + 0x10 * (nk + 1)) / 8 + 1, 0);
            Dic* dic = reinterpret_cast<Dic*>(dics[m].data());
            for (int i = 0; i <= nk; i++) {
                dic->entries[i].refBit = get<int32_t>(), dic->entries[i].children[0] = get<uint16_t>(), dic->entries[i].children[1] = get<uint16_t>();
                get<uint8_t>();
                dic->entries[i].pKey = reinterpret_cast<const nn::util::ResString*>(&keyStrings[i == 0 ? 6 : key[i - 1]]);
            }
            owners[m].pRenderInfoDic = kind == 3 ? nullptr : dic;
            ownerPtrs[m].pInfo = kind == 2 ? nullptr : &owners[m];
            infos[m].pShadingData = kind == 0 ? nullptr : &ownerPtrs[m];
            infos[m].pValues = reinterpret_cast<const uint8_t*>(values[m]), infos[m].pValueCounts = counts[m], infos[m].pValueOffsets = offsets[m];
            r.pRenderInfos = &infos[m];
            shading[m].pParams = &r;
            matPtrs[m] = &materials[ptrs ? kM - 1 - m : m];
            materials[ptrs ? kM - 1 - m : m].pShading = &shading[m];
        }
        // the shapes: each in the two views of its item
        gsys::ShapeFile files[kS];
        gsys::ShapeResource res[kS];
        gsys::ShapeLodMesh lods[kS];
        gsys::ShapeVertexFile vertex[kS];
        gsys::SetupShapeEntry shapeEntries[kS];
        gsys::ShapeRecord shapeRecords[kS];
        gsys::SetupShapeItem items[kS];
        gsys::SetupShapeItem* itemPtrs[kS];
        gsys::PassShape passItems[kS];
        gsys::PassShape* passPtrs[kS];
        float spheres[kS][5];
        for (int k = 0; k < kS; k++) {
            const bool present = get<uint8_t>();
            const uint16_t mat = get<uint16_t>();
            files[k].skinned = get<uint8_t>(), files[k].lodCount = get<uint8_t>(), res[k].pName = kShapes[get<uint8_t>()];
            lods[k].submeshCount = get<uint16_t>(), lods[k].indexCount = get<uint32_t>(), vertex[k].skinCount = get<uint8_t>();
            items[k].pathFlags = get<uint32_t>(), passItems[k].flags = get<uint16_t>();
            rd(spheres[k], 20);
            items[k].viewParamMask = get<uint16_t>(), items[k].viewParamMaskAny = get<uint16_t>();
            files[k].pVertex = &vertex[k], files[k].pLods = &lods[k], files[k].pResource = &res[k], res[k].pFile = &files[k];
            shapeEntries[k].pShape = &files[k], shapeRecords[k].pWorldSphere = spheres[k];
            items[k].pModel = &unit, items[k].shapeIndex = (uint16_t)k, items[k].materialIndex = mat, items[k].pShape = &res[k];
            passItems[k].pUnit = &pass, passItems[k].record = (uint16_t)k, passItems[k].material = mat, passItems[k].pMaterialResource = &g_res[mat];
            itemPtrs[k] = present ? &items[k] : nullptr, passPtrs[k] = present ? &passItems[k] : nullptr;
        }
        gsys::ModelFile file;
        unit.pFile = &file;
        unit.pMaterialSet = pass.pMaterialSet = &set;
        unit.pLodBlocks = blocks, unit.pParams = &params, unit.viewCount = (uint8_t)views, unit.shapeCount = pass.shapeCount = (uint16_t)shapes;
        unit.pShapeEntries = shapeEntries, unit.pMaterials = pass.pMaterials = materials, unit.ppMaterials = pass.ppMaterials = ptrs ? matPtrs : nullptr;
        unit.ppItems = itemPtrs, pass.ppShapes = passPtrs, pass.pShapeRecords = shapeRecords, pass.pInfo = &info;

        // (the unit's parameters: one per material, p_shadow_alpha, its value the by-name setter's mark)
        gsys::MaterialParamRecord alphaRecord;
        alphaRecord.pName = "p_shadow_alpha";
        gsys::MaterialParamTable alphaTable;
        alphaTable.pRecords = &alphaRecord, alphaTable.count = 1;
        const gsys::MaterialParamTable* pAlphaTable = &alphaTable;
        int32_t alphaOffset = -1;
        float alpha[kM];
        for (int m = 0; m < kM; m++) {
            alpha[m] = 7.0f;
            shading[m].ppTable = &pAlphaTable, shading[m].pBlockOffsets = &alphaOffset;
            const_cast<gsys::Material*>(matPtrs[m])->pValues = reinterpret_cast<uint8_t*>(&alpha[m]);
        }
        mu.pMaterials = materials, mu.ppMaterials = ptrs ? const_cast<gsys::Material* const*>(matPtrs) : nullptr;

        g_got.clear();
        gsys::SetupModelInstance(manager, env, {pass, unit, mu});
        read_calls();
        const bool alphaSet = std::erase_if(g_want, [](const Call& w) { return w.kind == 5; }) != 0;

        const char* what = "";
        bool ok = true;
        auto check = [&](bool b, const char* w) { if (!b && ok) ok = false, what = w; };
        check(same_calls(), "calls");
        for (int m = 0; m < kM; m++) check(alpha[m] == (alphaSet && m < pass.mats ? 0.0f : 7.0f), "p_shadow_alpha");
        const uint16_t wantQuery = get<uint16_t>();
        check(unit.queryFlags == wantQuery, "query flags");
        check(unit.state == get<uint16_t>(), "state");
        const bool link = get<uint64_t>() != 0;
        check((pass.pSetupLink == reinterpret_cast<const uint8_t*>(&manager) + 8) == link, "link");
        check(std::bit_cast<uint32_t>(unit.unk2dc) == get<uint32_t>(), "+0x2dc");
        check(unit.unitFlags == get<uint16_t>(), "unit flags");
        uint32_t wantInfo[0x78 / 4], gotInfo[0x78 / 4];
        rd(wantInfo, sizeof wantInfo);
        std::memcpy(gotInfo, reinterpret_cast<uint8_t*>(&info) + 0x20, sizeof gotInfo);
        for (int i = 0; i < 0x78 / 4; i++) {
            const bool lod = i == (0x34 - 0x20) / 4;
            if (gotInfo[i] != wantInfo[i]) lod ? inexact++ : 0;
            check(gotInfo[i] == wantInfo[i] || (lod && libs_compare::near(gotInfo[i], wantInfo[i])), "info");
        }
        gsys::ModelInfoRecord wantRecords[kM];
        rd(static_cast<void*>(wantRecords), sizeof wantRecords);
        check(std::memcmp(records, wantRecords, sizeof records) == 0, "records");
        gsys::PassMaterialSet wantSet;
        gsys::MaterialSetEntry wantEntries[kM];
        gsys::MaterialViewEntry wantViews[kM * kV];
        rd(reinterpret_cast<uint8_t*>(&wantSet) + 0x18, 0x20), rd(wantEntries, sizeof wantEntries), rd(wantViews, sizeof wantViews);
        check(std::memcmp(reinterpret_cast<uint8_t*>(&set) + 0x18, reinterpret_cast<uint8_t*>(&wantSet) + 0x18, 0x20) == 0, "set");
        if (!ok && bad < 12) {
            std::printf("case: %s: set queuesUsed %x/%x flags %x/%x summary %x/%x any %x/%x cull %x/%x casc %x/%x info %x/%x mats %d skip %d\n", what, set.queuesUsed, wantSet.queuesUsed, set.flags, wantSet.flags, set.summary, wantSet.summary, set.passFlagsAny, wantSet.passFlagsAny, set.cullBits, wantSet.cullBits, set.cascadeMaskAny, wantSet.cascadeMaskAny, gotInfo[26], wantInfo[26], pass.mats, pass.skip);
            for (int m = 0; m < kM; m++) std::printf("case:   mat %d shading %s state %x/%x flags %x/%x pass %x/%x pf %x/%x casc %x/%x\n", m, g_res[m].pShadingName, entries[m].state, wantEntries[m].state, entries[m].flags, wantEntries[m].flags, entries[m].passBits, wantEntries[m].passBits, entries[m].passFlags, wantEntries[m].passFlags, entries[m].cascadeMask, wantEntries[m].cascadeMask);
        }
        check(std::memcmp(entries, wantEntries, sizeof entries) == 0, "materials");
        check(std::memcmp(viewEntries, wantViews, sizeof wantViews) == 0, "view entries");
        for (int v = 0; v < kV; v++) {
            rd(static_cast<void*>(&wantBlocks[v]), sizeof wantBlocks[v]);
            for (u64& p : blocks[v].viewParams) {
                const u64 o = value_of(p);
                if (o != p) p = 0xabc00000 + o;
            }
            uint32_t a[0x40], b[0x40];
            std::memcpy(a, static_cast<void*>(&blocks[v]), 0x100), std::memcpy(b, static_cast<void*>(&wantBlocks[v]), 0x100);
            for (int i = 0; i < 0x40; i++) check(a[i] == b[i] || (i < 3 && libs_compare::near(a[i], b[i])), "LOD block");
            check(caches[v][0x74] == get<uint8_t>(), "view caches");
        }
        for (int k = 0; k < kS; k++) {
            check(items[k].viewParamMask == get<uint16_t>() && items[k].viewParamMaskAny == get<uint16_t>(), "item masks");
            check(passItems[k].flags == get<uint16_t>(), "item kind");
            const uint32_t wantPath = get<uint32_t>();
            check(items[k].pathFlags == wantPath, "item path flags");
            occluders += (wantPath & 0xc1) == 0xc1;
        }
        if (!ok && bad++ < 10) std::printf("case %u: the setup differs: %s\n", c, what);

        // the info's creation
        pass.mats = get<int32_t>();
        read_calls();
        g_null = !g_want.empty() && g_want.back().c == 0;
        g_got.clear();
        gsys::ModelInfo* created = gsys::CreateModelInfo(pass, params, nullptr);
        const uint32_t count = get<uint32_t>();
        const bool has = get<uint8_t>();
        uint8_t body[0x78], mine[0x78];
        rd(body, sizeof body);
        std::memcpy(mine, reinterpret_cast<uint8_t*>(created) + 0x20, sizeof mine);
        std::memset(body + 0x18, 0, 4), std::memset(mine + 0x18, 0, 4);          // (+0x38: not set by the engine)
        std::memset(body + 0x1d, 0, 3), std::memset(mine + 0x1d, 0, 3);          // (+0x3d: padding)
        bool ok2 = same_calls() && created->recordCount == count && (created->pRecords != nullptr) == has && params.pInfo == created &&
                   std::memcmp(body, mine, sizeof body) == 0;
        if (has)
            for (uint32_t k = 0; k < count; k++) {
                gsys::ModelInfoRecord r;
                rd(static_cast<void*>(&r), sizeof r);
                ok2 &= created->pRecords && r.unk00 == created->pRecords[k].unk00 && r.unk04 == created->pRecords[k].unk04 && r.flags == created->pRecords[k].flags;
            }
        if (!ok2 && bad_info++ < 10) std::printf("case %u: the info's creation differs\n", c);
    }
    std::printf("the setup: %u cases, %u differ\nthe info: %u cases, %u differ\n", n, bad, n, bad_info);
    std::printf("bitwise: %u LOD distances not equal; occluder items %u\n", inexact, occluders);
    return bad + bad_info != 0;
}
