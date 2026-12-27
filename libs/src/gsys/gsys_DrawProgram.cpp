#include <algorithm>
#include <array>
#include <bit>
#include <new>
#include <string_view>

#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_StageSlots.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_MaterialBind.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/util/util_Hash.h"

// Where a program binds what gsys names: its blocks, its pass's textures, the material's textures
namespace gsys {

namespace {

using nn::g3d::ResShaderProgram;

constexpr s32 TableAlignment = 8;
constexpr s32 BinaryProgram = 2;   // of nn::gfx::ResShaderVariation::pPrograms

constexpr std::string_view UniformNames[] = {
    "gsys_context",     "gsys_scene_material", "gsys_environment", "gsys_material", "gsys_shader_option", "gsys_skeleton", "gsys_skeleton_ex",
    "gsys_shape",       "gsys_shape_ex",       "gsys_user0",       "gsys_user1",    "gsys_user2",         "gsys_user3",
};
constexpr std::string_view StorageNames[] = {
    "gsys_shader_debug_log", "gsys_user0", "gsys_user1", "gsys_user2",        "gsys_user3",          "gsys_user4",
    "gsys_user5",            "gsys_user6", "gsys_user7", "gsys_env_obj_data", "gsys_view_proj_data", "gsys_meshlets",
};
constexpr std::string_view TextureNames[TextureLocations::Count + 2] = {
    "gsys_depth_shadow",
    "gsys_depth_shadow_cascade",
    "gsys_depth_shadow_half",
    "gsys_depth_shadow_quarter",
    "gsys_static_depth_shadow",
    "gsys_shadow_prepass",
    "gsys_light_prepass",
    "gsys_projection0",
    "gsys_projection1",
    "gsys_gbuffer_albedo",
    "gsys_gbuffer_normal",
    "gsys_gbuffer_emission",
    "gsys_gbuffer_material_id",
    "gsys_gbuffer_shadow",
    "gsys_dynamic_reflection",
    "gsys_local_reflection",
    "gsys_ssao",
    "gsys_sssss",
    "gsys_color_buffer",
    "gsys_depth_buffer",
    "gsys_normalized_linear_depth",
    "gsys_half_normalized_linear_depth",
    "gsys_cube_map",
    "gsys_normal_modify",
    "gsys_user0",
    "gsys_user1",
    "gsys_user2",
    "gsys_user3",
    "gsys_user4",
    "gsys_user5",
    "gsys_lightmap_diffuse",
    "gsys_lightmap_specular",
};

/// The slots most programs have their blocks at, in the names' order
constexpr s32 SharedUniformSlots[] = {1, 10, 6, 8, 9, 2, 7, 4, 5, 11, 12, 13, 3};
constexpr s32 SharedStorageSlots[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
static_assert(std::size(SharedUniformSlots) == std::size(UniformNames) && std::size(SharedStorageSlots) == std::size(StorageNames));

/// A table's words, its number first
template <typename Table>
using Words = std::array<u32, sizeof(Table) / sizeof(u32)>;

u32 Hash(const u32* pWords, usize count) { return nn::util::CalculateCrc32(pWords, count * sizeof(u32)); }

/// A table of the locations of names: the number is their hash
template <typename Table, usize Count>
Table MakeTable(const std::string_view (&names)[Count], auto&& find) {
    Words<Table> words;
    static_assert(Count + 1 == std::tuple_size_v<Words<Table>>);
    for (usize i = 0; i < Count; ++i) words[i + 1] = find(names[i].data(), static_cast<u32>(names[i].size()));
    words[0] = Hash(&words[1], Count);
    return std::bit_cast<Table>(words);
}

TextureLocations MakeTextureTable(const ResShaderProgram& program) {
    Words<TextureLocations> words;
    constexpr usize First = NN_OFFSETOF(TextureLocations, locations) / sizeof(u32);
    static_assert(First + std::size(TextureNames) == std::tuple_size_v<Words<TextureLocations>>);
    u32 mask = 0;
    for (usize i = 0; i < std::size(TextureNames); ++i) {
        const u32 location = program.FindSamplerLocation(TextureNames[i].data(), static_cast<u32>(TextureNames[i].size()));
        words[First + i] = location;
        if (location != agl::LocationWord::kNone) mask |= 1u << i;
    }
    words[0] = Hash(&words[First], std::size(TextureNames));
    words[1] = mask;
    return std::bit_cast<TextureLocations>(words);
}

ProgramLimits MakeLimits() {
    ProgramLimits limits;
    static_assert(sizeof(limits.values) == sizeof(s_VfxManagerConfig.values));
    std::ranges::copy(s_VfxManagerConfig.values, limits.values);
    limits.table = nn::util::CalculateCrc32(limits.values, sizeof(limits.values));
    return limits;
}

/// One of the program's tables: another program's, or its own
template <typename Table>
struct TableSlot {
    const Table*& pTable;
    DrawProgramFlag& flags;
    const DrawProgramFlag owns;
    const Table made;
    bool isShared = false;

    void Share(const Table* pOther) {
        if (isShared || !(made == *pOther)) return;
        if (NN_UTIL_HAS_ANY(flags, owns)) {
            if (pTable != nullptr) engine::heap_delete(const_cast<Table*>(pTable), sizeof(Table));
            flags = flags & ~owns;
        }
        pTable = pOther;
        isShared = true;
    }

    void Store(sead::Heap* pHeap) {
        if (isShared) return;
        if (!NN_UTIL_HAS_ANY(flags, owns)) {
            pTable = new (agl::detail::AllocHeapMemory(pHeap, sizeof(Table), TableAlignment)) Table;
            flags = flags | owns;
        }
        *const_cast<Table*>(pTable) = made;
    }
};

/// Every slot of the locations is the shared one (and there is one)
template <typename Table, usize Count>
bool IsAtSharedSlots(const Table& table, const s32 (&slots)[Count]) {
    const auto words = std::bit_cast<Words<Table>>(table);
    bool isAny = false;
    bool isOther = false;
    for (usize i = 0; i < Count; ++i) {
        agl::ForEachStage(words[i + 1], [&](agl::ShaderStage, s32 slot) {
            isAny = true;
            isOther |= slot != slots[i];
        });
    }
    return isAny && !isOther;
}

}  // namespace

void DrawProgram::SetupLocations(const ResShaderProgram& program, const DrawProgram* const* ppOthers, s32 otherCount,
                                 const SetupAllocContext& context) {
    using enum DrawProgramFlag;
    const auto setFlag = [this](DrawProgramFlag flag, bool isSet) { flags = isSet ? flags | flag : flags & ~flag; };
    const nn::gfx::ResShaderProgram& code = *program.pVariation->pPrograms[BinaryProgram];
    const auto hasCode = [&code](nn::gfx::ShaderStage stage) {
        const nn::gfx::ResShaderCode* pCode = code.pCodes[stage];
        return pCode != nullptr && pCode->pControl != nullptr && pCode->pCode != nullptr;
    };
    setFlag(VertexCode, hasCode(nn::gfx::ShaderStage_Vertex));
    setFlag(PixelCode, hasCode(nn::gfx::ShaderStage_Pixel));
    setFlag(GeometryCode, hasCode(nn::gfx::ShaderStage_Geometry));

    static const ProgramLimits s_Limits = MakeLimits();
    TableSlot<UniformLocations> uniforms{pUniforms, flags, OwnsUniforms, MakeTable<UniformLocations>(UniformNames, [&](const char* pName, u32 length) {
                                             return program.FindUniformBlockLocation(pName, length);
                                         })};
    TableSlot<StorageLocations> storages{pStorages, flags, OwnsStorages, MakeTable<StorageLocations>(StorageNames, [&](const char* pName, u32 length) {
                                             return program.FindStorageBlockLocation(pName, length);
                                         })};
    TableSlot<TextureLocations> textures{pTextures, flags, OwnsTextures, MakeTextureTable(program)};
    TableSlot<ProgramLimits> limits{pLimits, flags, OwnsLimits, s_Limits};
    for (s32 i = 0; i < otherCount && !(uniforms.isShared && storages.isShared && textures.isShared && limits.isShared); ++i) {
        const DrawProgram& other = *ppOthers[i];
        uniforms.Share(other.pUniforms);
        storages.Share(other.pStorages);
        textures.Share(other.pTextures);
        limits.Share(other.pLimits);
    }
    uniforms.Store(context.pAllocator);
    storages.Store(context.pAllocator);
    textures.Store(context.pAllocator);
    limits.Store(context.pAllocator);

    setFlag(SharedUniforms, IsAtSharedSlots(uniforms.made, SharedUniformSlots));
    setFlag(SharedStorages, IsAtSharedSlots(storages.made, SharedStorageSlots));
}

void DrawProgram::SetProgram(const ResShaderProgram& program) {
    const nn::gfx::Shader* pShader = program.GetShader();
    if (pShader == nullptr) {
        pProgram = nullptr;
        stages = {};
    } else if (pProgram == nullptr) {
        pProgram = pShader->GetProgram();
        stages = static_cast<nn::gfx::ProgramStageBit>(pShader->GetStageBits());
    }
}

void ProgramTextures::Setup(const MaterialRenderInfos* pMaterialFile, const nn::g3d::ResShadingModelData* pModel,
                            const ResShaderProgram* pProgram) {
    const MaterialShadingData* pShading = pMaterialFile->pShadingData;
    if (pShading == nullptr) return;
    pMaterial = pMaterialFile;
    const nn::util::ResDic* pModelSamplers = pModel->pSamplerDic;
    const nn::util::ResDic* pNamed = pShading->pInfo->pSamplerDic;
    if (pModelSamplers == nullptr || pNamed == nullptr) return;
    for (s32 i = 0; i < pModel->samplerCount; ++i) {
        const nn::util::ResString& name = *pModelSamplers->entries[i + 1].pKey;
        const s32 found = pNamed->FindIndex(name.text, name.length);
        if (found == nn::util::ResDic::Npos) continue;
        u32 named = static_cast<u32>(found);
        if (pShading->pSamplerIndices != nullptr) {
            named = pShading->pSamplerIndices[pShading->firstSampler + named];
            if (named == MaterialShadingData::NoSampler) continue;
        }
        const nn::util::ResString& materialName = *pShading->ppSamplerNames[named];
        const s32 sampler = pMaterial->pSamplerDic != nullptr ? pMaterial->pSamplerDic->FindIndex(materialName.text, materialName.length)
                                                              : nn::util::ResDic::Npos;
        const u32 location = pProgram->FindSamplerLocation(name.text, name.length);
        if (location == agl::LocationWord::kNone) continue;
        if (std::any_of(entries, entries + count, [&](const Entry& entry) { return entry.index == sampler && entry.location == location; })) continue;
        Entry& entry = entries[count++];
        entry.location = location;
        entry.pName = name.text;
        entry.index = static_cast<u8>(sampler);
    }
}

bool ProgramTextures::IsSame(const ProgramTextures& other) const {
    return std::equal(entries, entries + count, other.entries, other.entries + other.count, [&](const Entry& a, const Entry& b) {
        return &pMaterial->pSamplerInfos[a.index] == &other.pMaterial->pSamplerInfos[b.index] && a.location == b.location;
    });
}

}  // namespace gsys
