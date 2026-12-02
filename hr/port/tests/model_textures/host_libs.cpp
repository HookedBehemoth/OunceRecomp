// gsys::UpdateMaterialTextures, PreUpdateModelUnit and UpdateUnitFromScene (libs/src/gsys/gsys_ModelTextures.cpp) against
// model_unit_material_textures_update, model_unit_pre_update and f_80519cd0 (emu.py). Exact.
// 6 of 6 planted bugs in UpdateUnitFromScene fail.
// Build and run: LIBS=1 hr/port/tests/run.sh model_textures [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_ModelUnit.h"

namespace {
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
const char* const kNames[] = {"a", "b", "abc", "ab", "", "zz"};
struct Text { uint16_t n; char s[14]; };
struct Samplers { uint8_t pad[8]; int32_t places[0x20]; };
struct Param { int32_t material, param; float value[4]; };
struct Unit final : gsys::SetupUnit {
    std::vector<Param> params;
    void SetMaterialParamFloat4(s32 material, s32 param, const f32 (&v)[4]) override { params.push_back({material, param, {v[0], v[1], v[2], v[3]}}); }
};
}  // namespace
namespace gsys {
// (SetupUnit's defaults, not reached)
ModelInstanceSet* CreateModelInstancing(SetupUnit&, const ModelInstancing&, SetupAllocContext*) { std::abort(); }
SetupShapeItem* CreateModelShapeItem(SetupUnit&, s32, void*) { std::abort(); }
SubmeshRun* AllocModelViewRunBuffer(SetupUnit&, void*) { std::abort(); }
}  // namespace gsys

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, textured = 0;
    static Text texts[6];
    for (int i = 0; i < 6; i++) texts[i].n = (uint16_t)std::strlen(kNames[i]), std::strcpy(texts[i].s, kNames[i]);
    static Samplers samplers[9];
    for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) samplers[3 * a + b].places[0x1e] = a == 0 ? -1 : a == 1 ? 0 : 5, samplers[3 * a + b].places[0x1f] = b == 0 ? -1 : b == 1 ? 0 : 5;
    for (uint32_t c = 0; c < n; c++) {
        const int nm = get<uint8_t>(), ns = get<uint8_t>();
        Unit unit;
        unit.ring = get<uint16_t>(), unit.hasTextures = get<uint8_t>();
        const bool byPtr = get<uint8_t>();
        const int np = get<uint8_t>(), nl = get<uint8_t>();
        const bool hasPool = get<uint8_t>();
        unit.shapeCount = (uint16_t)ns, unit.materialCount = (uint16_t)nm;
        gsys::Material materials[4];
        const gsys::Material* ptrs[4];
        gsys::MaterialShading shadings[4];
        gsys::MaterialResource resources[4];
        gsys::MaterialRenderInfos infos[4];
        gsys::MaterialTextures textures[4];
        const Text* values[4][4];
        uint16_t counts[4][4], offsets[4][4];
        for (int m = 0; m < nm; m++) {
            ptrs[m] = &materials[m], materials[m].pShading = &shadings[m], materials[m].pTextures = &textures[m];
            shadings[m].pParams = &resources[m], resources[m].pRenderInfos = &infos[m];
            resources[m].sceneParam = get<int16_t>();
            resources[m].textureListInfo = get<int16_t>(), resources[m].textureInfoA = get<int16_t>(), resources[m].textureInfoB = get<int16_t>();
            resources[m].textureMember = get<int8_t>(), textures[m].flags = get<uint8_t>();
            for (int i = 0; i < 4; i++) counts[m][i] = get<uint8_t>(), values[m][i] = &texts[get<uint8_t>()], offsets[m][i] = (uint16_t)(8 * i);
            infos[m].pValues = reinterpret_cast<const uint8_t*>(values[m]), infos[m].pValueCounts = counts[m], infos[m].pValueOffsets = offsets[m];
        }
        unit.pMaterials = materials, unit.ppMaterials = byPtr ? ptrs : nullptr;
        gsys::SceneTexture pool[5], members[5][3], list[4];
        gsys::SceneTexture* memberPtrs[5][3];
        gsys::SceneTexture* listPtrs[4];
        char names[9][16];
        for (int i = 0; i < np; i++) {
            std::memset(names[i], 0, 16), std::strcpy(names[i], kNames[get<uint8_t>()]), names[i][15] = 1;
            pool[i].pName = names[i], pool[i].nameSize = 16, pool[i].memberCount = get<uint8_t>(), pool[i].poolIndex = get<uint8_t>(), pool[i].ppMembers = memberPtrs[i];
            for (int j = 0; j < pool[i].memberCount; j++) memberPtrs[i][j] = &members[i][j], members[i][j].poolIndex = get<uint8_t>();
        }
        for (int i = 0; i < nl; i++) std::memset(names[5 + i], 0, 16), std::strcpy(names[5 + i], kNames[get<uint8_t>()]), list[i].pName = names[5 + i], list[i].nameSize = 16, listPtrs[i] = &list[i];
        gsys::SceneTexturePool poolObject;
        poolObject.count = np, poolObject.pTextures = pool;
        gsys::SceneTextures scene;
        scene.pPool = hasPool ? &poolObject : nullptr, scene.listCount = nl, scene.ppList = listPtrs;
        gsys::SetupShapeEntry entries[5];
        gsys::ShapeFile files[5];
        gsys::ShapeResource shapes[5];
        gsys::ProgramObject objects[5][23];
        gsys::SetupShapeItem* itemPtrs[5] = {};
        alignas(16) uint8_t itemMem[5][sizeof(gsys::SetupShapeItem)] = {};
        gsys::ShapeCopyRecord records[5];
        for (int k = 0; k < ns; k++) {
            files[k].materialIndex = get<uint16_t>(), shapes[k].slots[0].owner = get<uint8_t>();
            entries[k].pShape = &files[k], files[k].pResource = &shapes[k], records[k].copyMask = 0x55;
            auto* item = reinterpret_cast<gsys::SetupShapeItem*>(itemMem[k]);
            if (get<uint8_t>()) itemPtrs[k] = item;
            item->materialIndex = get<uint16_t>(), item->textureListIndex = itemPtrs[k] ? 0x77 : 0;
            for (int p = 0; p < 23; p++) {
                const bool use = get<uint8_t>();
                const int a = get<int8_t>(), b = get<int8_t>();
                const auto ix = [](int v) { return v == -1 ? 0 : v == 0 ? 1 : 2; };
                objects[k][p].pSamplers = reinterpret_cast<const gsys::ProgramSamplers*>(&samplers[3 * ix(a) + ix(b)]);
                shapes[k].slots[p].pProgram = use ? reinterpret_cast<const nn::g3d::ResShaderProgram*>(1) : nullptr, shapes[k].slots[p].pProgramObject = &objects[k][p];
            }
        }
        unit.pShapeEntries = entries, unit.ppItems = itemPtrs, unit.pCopyRecords = records;
        for (auto& t : textures) t.pTextureA = t.pTextureB = &unit;
        const int kind = get<uint8_t>();
        scene.unk3b0 = get<uint32_t>(), scene.unk3c00 = get<uint32_t>(), unit.state = get<uint16_t>(), unit.unk0b0 = 0x1234;
        if (kind == 1) gsys::PreUpdateModelUnit(unit, scene);
        else if (kind == 2) gsys::UpdateUnitFromScene(unit, scene);
        else gsys::UpdateMaterialTextures(unit, scene);
        bool ok = get<uint16_t>() == unit.ring;
        ok &= get<uint8_t>() == unit.hasTextures;
        const auto tx = [&](const void* p) -> int { for (int i = 0; i < 5; i++) if (p == pool[i].object) return i; return p ? 0xfe : 0xff; };
        for (int m = 0; m < nm; m++) {
            const int fl = get<uint8_t>(), a = get<uint8_t>(), b = get<uint8_t>();
            ok &= fl == textures[m].flags && a == tx(textures[m].pTextureA) && b == tx(textures[m].pTextureB), textured += a != 0xff || b != 0xff;
        }
        for (int k = 0; k < ns; k++) {
            const int mask = get<uint8_t>(), index = get<uint8_t>();
            ok &= mask == records[k].copyMask && index == reinterpret_cast<gsys::SetupShapeItem*>(itemMem[k])->textureListIndex;
        }
        ok &= get<uint16_t>() == unit.state;
        ok &= get<uint32_t>() == unit.unk0b0;
        std::vector<Param> want(get<uint8_t>());
        rd(want.data(), want.size() * sizeof(Param));
        ok &= want.size() == unit.params.size() && (want.empty() || !std::memcmp(want.data(), unit.params.data(), want.size() * sizeof(Param)));
        if (!ok) std::printf("case %u differs (materials %d, shapes %d, pool %d)\n", c, nm, ns, np);
        bad += !ok;
    }
    std::printf("%u textured\n%u cases, %u differ\n", textured, n, bad);
    return bad != 0;
}
