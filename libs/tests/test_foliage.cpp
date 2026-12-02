#include <cstring>

#include "gsys/gsys_Foliage.h"
#include "nn/util/util_Hash.h"
#include "nn/util/util_Memory.h"
#include "test_harness.h"

namespace {

void TestMurmurAndParamPathStem() {
    NN_TEST_CHECK(nn::util::CalculateMurmur3Hash32("Grass_A", 0u) != 0u);
    NN_TEST_CHECK(nn::util::CalculateMurmur3Hash32("Grass_A", 0u) == nn::util::CalculateMurmur3Hash32("Grass_A", 0u));
    NN_TEST_CHECK(nn::util::CalculateMurmur3Hash32("Grass_A", 0u) != nn::util::CalculateMurmur3Hash32("Grass_B", 0u));

    char stem[64] = {};
    gsys::ExtractFoliageParamPathStem("Work/Foliage/Tree_Oak.bgyml.zs", stem, sizeof(stem));
    NN_TEST_CHECK(std::strcmp(stem, "Tree_Oak") == 0);

    // Single extension
    gsys::ExtractFoliageParamPathStem("dir/Bush.bgyml", stem, sizeof(stem));
    NN_TEST_CHECK(std::strcmp(stem, "Bush") == 0);

    // Third dot is preserved (only last two dots are stripped)
    gsys::ExtractFoliageParamPathStem("a.b.c.d", stem, sizeof(stem));
    NN_TEST_CHECK(std::strcmp(stem, "a.b") == 0);

    // Param ID map insert / set / lookup-by-path
    gsys::FoliageParamIdSlot slots[16] = {};
    gsys::FoliageParamIdMap map{slots, 16u, 0u};
    map.Clear();
    const u32 kOak = nn::util::CalculateMurmur3Hash32("Tree_Oak", 0u);
    const u32 kBush = nn::util::CalculateMurmur3Hash32("Bush", 0u);
    map.Insert(kOak);
    map.Set(kOak, 42u);
    map.Insert(kBush);
    map.Set(kBush, 7u);

    NN_TEST_CHECK(map.used == 2u);
    NN_TEST_CHECK(map.LookupByPath("Work/Foliage/Tree_Oak.bgyml.zs") == 42);
    NN_TEST_CHECK(map.LookupByPath("Bush.bgyml") == 7);
    NN_TEST_CHECK(map.LookupByPath("Missing.bgyml") == -1);
    NN_TEST_CHECK(map.LookupByPath("") == -1);
}

void TestGatherListReset() {
    u32 words[12];
    for (u32 i = 0; i < 12; ++i) words[i] = 100u + i;
    gsys::GatherBlockMember members[12];
    for (u32 i = 0; i < 12; ++i) members[i].offset = i * 4u;

    gsys::GatherBlock ring[2] = {
        {reinterpret_cast<u8*>(words), members, 12u},
        {reinterpret_cast<u8*>(words), members, 12u},
    };
    gsys::FoliageGatherList list{ring, 2u, 0u, 0u};

    NN_TEST_CHECK(gsys::FlipFoliageGatherList(list) == 1u);
    NN_TEST_CHECK(gsys::FlipFoliageGatherList(list) == 0u);

    // flag == 0 keeps members 1, 4, 5 untouched
    gsys::ResetFoliageGatherListCounts(list);
    NN_TEST_CHECK(words[0] == 0u && words[2] == 0u && words[3] == 0u && words[11] == 0u);
    NN_TEST_CHECK(words[1] == 101u && words[4] == 104u && words[5] == 105u);

    // flag == 1 also resets members 1 and 4
    list.flag = 1u;
    gsys::ResetFoliageGatherListCounts(list);
    NN_TEST_CHECK(words[1] == 0u && words[4] == 0u && words[5] == 105u);
}

void TestMeshPlacementVariationsAndBlockHelpers() {
    gsys::FoliageProgramOption turfOpts[4] = {{1}, {2}, {4}, {8}};
    gsys::FoliageProgramOption leafOpts[5] = {{1}, {2}, {8}, {16}, {32}};

    gsys::FoliageShaderProgram turfVars[16] = {};
    gsys::FoliageShaderProgram leafVars[64] = {};
    for (u32 i = 0; i < 16; ++i) turfVars[i].id = 100u + i;
    for (u32 i = 0; i < 64; ++i) leafVars[i].id = 200u + i;

    gsys::FoliageShaderProgram turfDefault{1000u, nullptr};
    gsys::FoliageShaderProgram leafDefault{2000u, nullptr};
    gsys::FoliageProgramVariationSet turfSet{&turfDefault, 16u, turfVars, 4u, turfOpts};
    gsys::FoliageProgramVariationSet leafSet{&leafDefault, 64u, leafVars, 5u, leafOpts};

    gsys::FoliageShaderProgram turfProg{1u, &turfSet};
    gsys::FoliageShaderProgram leafProg{2u, &leafSet};
    const gsys::FoliageShaderProgram* progs[4] = {&turfProg, &turfProg, &turfProg, &leafProg};
    gsys::FoliageProgramTable table{4u, progs};

    gsys::FoliageScene scn{};
    scn.state = gsys::FoliageSceneState::kReady;
    scn.grids[0].loaded = 1u;  // Undergrowth4
    scn.grids[3].loaded = 1u;  // Turf
    scn.units[0][0] = {1u, 10u};  // LowTree dynamic
    scn.units[1][1] = {1u, 5u};   // Ornament file

    gsys::FoliageSystem sys{};
    sys.pPrograms = &table;
    gsys::FoliageCullContext ctx{};
    ctx.flags = gsys::FoliageCullFlag::kTurfVfocOn | gsys::FoliageCullFlag::kLeafVfocOn;
    ctx.pScene = &scn;

    gsys::MeshPlacementChoice out[gsys::MaxMeshPlacementChoices] = {};
    const s32 count = gsys::ChooseFoliageMeshPlacements(sys, ctx, out, gsys::MaxMeshPlacementChoices);
    // Step 0: Turf, Undergrowth4, LowTree (3)
    // Step 1: Turf, Undergrowth4, Ornament, LowTree (4) -> total 7
    NN_TEST_CHECK(count == 7);
    NN_TEST_CHECK(out[0].group == gsys::MeshPlacementGroup::Turf && out[0].step == 0u && out[0].bindOcclusion);
    NN_TEST_CHECK(out[3].group == gsys::MeshPlacementGroup::Turf && out[3].step == 1u && !out[3].bindOcclusion);
    NN_TEST_CHECK(out[5].group == gsys::MeshPlacementGroup::Ornament && out[5].step == 1u && out[5].bindOcclusion);

    // DrawListsOff suppresses all dispatches
    sys.flags = gsys::FoliageSystemFlag::kDrawListsOff;
    NN_TEST_CHECK(gsys::ChooseFoliageMeshPlacements(sys, ctx, out, gsys::MaxMeshPlacementChoices) == 0);

    // Block barrier bits & copy address
    NN_TEST_CHECK(gsys::CalcFoliageBlockBarrierBits(0u) == 0u);
    NN_TEST_CHECK(gsys::CalcFoliageBlockBarrierBits(1u) == 0x21u);
    NN_TEST_CHECK(gsys::CalcFoliageBlockBarrierBits(2u) == 0x28u);
    NN_TEST_CHECK(gsys::CalcFoliageBlockBarrierBits(3u) == 0x29u);
    NN_TEST_CHECK(gsys::CalcFoliageBlockCopyAddress(0x10000u, 0x30u, 4u, 0x12u, 0x40u) == 0x10100u);

    // Task block layout & placement file path
    const gsys::FoliageTaskBlockLayout layout = gsys::CalcFoliageTaskBlockLayout(16u, 8, 32, true);
    NN_TEST_CHECK(layout.members[0].offset == 0u && layout.members[0].type == 2u);
    NN_TEST_CHECK(layout.members[6].type == 0x14u);
    NN_TEST_CHECK((layout.size & 0x3fu) == 0u && layout.size > layout.members[9].offset);

    char path[256] = {};
    gsys::FormatFoliageUnitPlacementPath(0u, "Scene/Field", "MainField", path, sizeof(path));
    NN_TEST_CHECK(std::strcmp(path, "Foliage/Placement/Scene/Field/MainField.LowTree.flnt") == 0);
    gsys::FormatFoliageUnitPlacementPath(1u, "Scene/Field", "MainField", path, sizeof(path));
    NN_TEST_CHECK(std::strcmp(path, "Foliage/Placement/Scene/Field/MainField.Ornament.flnt") == 0);

    // ParseFoliagePlacementHeader + FillFoliageTaskBlock (v2 with 1 kind, 2 instances)
    u8 file[0x20 + 0x100 + 2 * 0x40 + 2 * 4 + 4 + 4] = {};
    const u32 hdrWords[6] = {1u, 2u, 2u, 0u, 4u, 1u};  // k=1, n=2, ver=2, pad, bBytes=4, sWords=1
    nn::util::CopyMemory(file, hdrWords, sizeof(hdrWords));
    std::strcpy(reinterpret_cast<char*>(file + 0x20 + 1), "Tree_Oak.bgyml");
    file[0x20 + 0x100] = 0xabu;                               // record 0 first byte
    const u32 m7Words[2] = {11u, 22u};
    const u32 m8Word = 33u;
    const u32 m9Word = 44u;
    nn::util::CopyMemory(file + 0x20 + 0x100 + 2 * 0x40, m7Words, sizeof(m7Words));
    nn::util::CopyMemory(file + 0x20 + 0x100 + 2 * 0x40 + 8, &m8Word, 4u);
    nn::util::CopyMemory(file + 0x20 + 0x100 + 2 * 0x40 + 12, &m9Word, 4u);

    gsys::FoliagePlacementHeader ph{};
    NN_TEST_CHECK(gsys::ParseFoliagePlacementHeader(file, sizeof(file), ph));
    NN_TEST_CHECK(ph.kindCount == 1u && ph.instanceCount == 2u && ph.version == 2u && ph.bBytes == 4u && ph.sWords == 1u);

    gsys::FoliageParamIdSlot idSlots[8] = {};
    gsys::FoliageParamIdMap idMap{idSlots, 8u, 0u};
    idMap.Clear();
    const u32 kOak = nn::util::CalculateMurmur3Hash32("Tree_Oak", 0u);
    idMap.Insert(kOak);
    idMap.Set(kOak, 9u);

    const gsys::FoliageTaskBlockLayout fillLayout = gsys::CalcFoliageTaskBlockLayout(ph.instanceCount, 1, 4, true);
    u8 outBlock[0x1000] = {};
    NN_TEST_CHECK(fillLayout.size <= sizeof(outBlock));
    gsys::FillFoliageTaskBlock(file, ph, fillLayout, true, idMap, outBlock);

    u32 gotN = 0, gotV2 = 0, gotId = 0, gotM7 = 0, gotM8 = 0, gotM9 = 0;
    nn::util::CopyMemory(&gotN, outBlock + fillLayout.members[0].offset, 4u);
    nn::util::CopyMemory(&gotV2, outBlock + fillLayout.members[1].offset, 4u);
    nn::util::CopyMemory(&gotId, outBlock + fillLayout.members[5].offset, 4u);
    nn::util::CopyMemory(&gotM7, outBlock + fillLayout.members[7].offset + 4u, 4u);
    nn::util::CopyMemory(&gotM8, outBlock + fillLayout.members[8].offset, 4u);
    nn::util::CopyMemory(&gotM9, outBlock + fillLayout.members[9].offset, 4u);
    NN_TEST_CHECK(gotN == 2u && gotV2 == 1u && gotId == 9u);
    NN_TEST_CHECK(outBlock[fillLayout.members[6].offset] == 0xabu);
    NN_TEST_CHECK(gotM7 == 22u && gotM8 == 33u && gotM9 == 44u);
}

}  // namespace

int main() {
    TestMurmurAndParamPathStem();
    TestGatherListReset();
    TestMeshPlacementVariationsAndBlockHelpers();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
