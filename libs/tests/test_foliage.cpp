#include <cstring>

#include "gsys/gsys_Env.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_ModelViews.h"
#include "nn/util/util_Hash.h"
#include "nn/util/util_Memory.h"
#include "test_harness.h"
#include <cstdlib>

// (nothing here writes the environment block)
void gsys::RmViewRecord::WriteEnvBlock(s32) { std::abort(); }

void agl::ShaderProgramState::Update(const ShaderProgram&) {}
void agl::ShaderProgram::Activate(JobHolder&) const {}
void agl::ShaderProgram::BindTextureSampler(JobHolder&, s32, const TextureSampler&) const {}
// (the SDK's and NVN's calls the UboCtx update makes)
void nn::os::LockMutex(MutexType*) {}
void nn::os::UnlockMutex(MutexType*) {}
u32 gsys::GetMemoryPoolFlags(const agl::detail::MemoryPool& pool) { return pool.GetNvnFlags(); }
void gsys::FlushMappedRange(const agl::detail::MemoryPool&, u64, u64) {}
s32 gsys::NamedFlagObject::GetReadyCount() const { return 0; }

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
    gsys::FoliageParamIdMap map{slots, 0u, 16u};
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
    agl::UniformBlockMember members[12];
    for (u32 i = 0; i < 12; ++i) members[i].offset = i * 4u;
    const agl::UniformBlockLayout layout{members};

    agl::ShaderStorageBlock ring[2];
    for (agl::ShaderStorageBlock& block : ring) {
        block.SetLayout(&layout);
        block.SetCpuAddress(words);
    }
    gsys::FoliageGatherList list;
    list.blocks.bufferCount = 2u;
    list.blocks.blockCount = 2u;
    list.blocks.pBlocks = ring;

    NN_TEST_CHECK(list.SwapBuffer() == 1u);
    NN_TEST_CHECK(list.SwapBuffer() == 0u);

    // kind 0 keeps members 1, 4, 5 untouched
    list.ClearCounters();
    NN_TEST_CHECK(words[0] == 0u && words[2] == 0u && words[3] == 0u && words[11] == 0u);
    NN_TEST_CHECK(words[1] == 101u && words[4] == 104u && words[5] == 105u);

    // kind 1 also clears members 1 and 4
    list.kind = 1u;
    list.ClearCounters();
    NN_TEST_CHECK(words[1] == 0u && words[4] == 0u && words[5] == 105u);
}

void TestVariationsAndPlacementFiles() {
    agl::ShaderProgramOption options[3];
    options[0].stride = 1;
    options[1].stride = 2;
    options[2].stride = 6;
    agl::ShaderProgram programs[11];
    agl::ShaderProgram defaultProgram;
    agl::ShaderProgramVariations variations;
    variations.pDefault = &defaultProgram;
    variations.count = 11;
    variations.pPrograms = programs;
    variations.optionCount = 3;
    variations.pOptions = options;
    NN_TEST_CHECK(variations.GetOptionStride(2) == 6u && variations.GetOptionStride(5) == 1u);
    NN_TEST_CHECK(variations.GetVariation(0) == &defaultProgram);
    NN_TEST_CHECK(variations.GetVariation(3) == &programs[2]);
    NN_TEST_CHECK(variations.GetVariation(40) == &programs[0]);

    gsys::FoliageScene scene;
    scene.units[0][0].flags = 1;
    scene.units[0][0].unitCount = 10;
    scene.units[1][1].flags = 1;
    NN_TEST_CHECK(scene.HasUnits(0) && !scene.HasUnits(1));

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
    gsys::FoliageParamIdMap idMap{idSlots, 0u, 8u};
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
    TestVariationsAndPlacementFiles();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
