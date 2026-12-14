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
nn::gfx::NvnMemoryPoolFlags gsys::GetMemoryPoolFlags(const agl::detail::MemoryPool& pool) { return static_cast<nn::gfx::NvnMemoryPoolFlags>(pool.GetNvnFlags()); }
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

void TestVariationsAndUnits() {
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
}

}  // namespace

int main() {
    TestMurmurAndParamPathStem();
    TestGatherListReset();
    TestVariationsAndUnits();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
