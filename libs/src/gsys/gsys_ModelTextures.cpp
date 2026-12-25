#include <cstring>

#include "gsys/gsys_ModelUnit.h"

namespace gsys {

namespace {

constexpr s32 SamplerA = 0x1e;
constexpr s32 SamplerB = 0x1f;
constexpr u8 NoTexture = 0xff;

/// The indices of a material's textures in the scene's pool and list
struct TextureIndices {
    u8 a = NoTexture;
    u8 b = NoTexture;
    u8 list = 0;
};

/// The text of a material's render info; null without one
const char* GetInfoText(const MaterialResource& material, s16 info) {
    const MaterialRenderInfos& infos = *material.pRenderInfos;
    if (info == -1 || infos.pValueCounts[info] == 0) return nullptr;
    const u8* pValue = infos.pValues + infos.pValueOffsets[info];
    return (*reinterpret_cast<const nn::util::ResString* const*>(pValue))->text;
}

bool IsNamed(const SceneTexture& texture, const char* pName) {
    texture.pName[texture.nameSize - 1] = '\0';
    return std::strcmp(texture.pName, pName) == 0;
}

/// A pool texture by name: the index the material uses for it, through the set's member when it has one
u8 FindPoolTexture(const SceneTexturePool& pool, const char* pName, s8 member) {
    s32 index = 0;
    while (index < pool.count && !IsNamed(pool.pTextures[index], pName)) ++index;
    if (index == pool.count) return 0;
    u8 result = static_cast<u8>(index);
    if (member == -1) return result;
    const SceneTexture* pTexture = &pool.pTextures[result < pool.count ? result : 0];
    if (member > pTexture->memberCount) return result;
    if (member != 0) pTexture = pTexture->ppMembers[member - 1];
    return pTexture->poolIndex;
}

TextureIndices FindTextures(const SceneTextures& scene, const MaterialResource& material) {
    TextureIndices indices;
    if (scene.pPool) {
        const char* pA = GetInfoText(material, material.textureInfoA);
        if (pA) indices.a = FindPoolTexture(*scene.pPool, pA, material.textureMember);
        const char* pB = GetInfoText(material, material.textureInfoB);
        if (pB) indices.b = FindPoolTexture(*scene.pPool, pB, material.textureMember);
    }
    if (const char* pList = GetInfoText(material, material.textureListInfo)) {
        for (s32 i = 0; i < scene.listCount; ++i) {
            if (!IsNamed(*scene.ppList[i], pList)) continue;
            indices.list = static_cast<u8>(i);
            break;
        }
    }
    return indices;
}

/// The pool's texture, when a shape of the material reads the sampler
const void* GetTexture(const SetupUnit& unit, s32 material, const SceneTextures& scene, u8 index, s32 sampler) {
    if (scene.pPool == nullptr || index == NoTexture) return nullptr;
    bool isRead = false;
    for (s32 k = 0; k < unit.GetShapeItemCount(); ++k) {
        if (unit.GetShapeMaterialIndex(k) == material) isRead |= HasSampler(*unit.pShapeEntries[k].GetResource()->pUserPtr, sampler);
    }
    if (!isRead) return nullptr;
    return scene.pPool->pTextures[index < scene.pPool->count ? index : 0].object;
}

void SetFlag(u8& flags, u8 flag, bool on) { flags = static_cast<u8>(on ? flags | flag : flags & ~flag); }

}  // namespace

bool HasSampler(const ShapeResource& shape, s32 index) {
    if (shape.slots[0].owner != 0) return false;
    for (const ShapeProgramSlot& slot : shape.slots) {
        if (slot.pProgram == nullptr) continue;
        const ProgramObject* pObject = static_cast<const ProgramObject*>(slot.pProgramObject);
        if (pObject->pSamplers->places[index] != -1) return true;
    }
    return false;
}

void UpdateMaterialTextures(SetupUnit& unit, const SceneTextures& scene) {
    bool any = false;
    const s32 materialCount = unit.GetMaterialCount();
    for (s32 m = 0; m < materialCount; ++m) {
        const Material& material = *unit.GetMaterial(static_cast<u16>(m));
        MaterialTextures& textures = *material.pTextures;
        const u8 flagsBefore = textures.flags;
        const TextureIndices indices = FindTextures(scene, *material.pShading->pParams);

        textures.pTextureA = GetTexture(unit, m, scene, indices.a, SamplerA);
        SetFlag(textures.flags, MaterialTextures::HasA, textures.pTextureA != nullptr);
        textures.pTextureB = GetTexture(unit, m, scene, indices.b, SamplerB);
        SetFlag(textures.flags, MaterialTextures::HasB, textures.pTextureB != nullptr);
        any |= textures.pTextureA != nullptr || textures.pTextureB != nullptr;

        for (s32 k = 0; k < unit.GetShapeItemCount(); ++k) {
            SetupShapeItem* pItem = unit.ppItems[k];
            if (pItem == nullptr || pItem->materialIndex != m) continue;
            if (flagsBefore != 0 || textures.flags != 0) {
                unit.MarkRingCopies();
                unit.pCopyRecords[k].copyMask = static_cast<u8>(unit.GetAllCopiesMask());
            }
            pItem->textureListIndex = indices.list;
        }
    }
    SetFlag(unit.hasTextures, 1u << 0, any);
}

void UpdateUnitFromScene(SetupUnit& unit, const SceneTextures& scene) {
    const f32 value[4] = {static_cast<f32>(scene.unk3b0), 0.0f, 0.0f, 1.0f};
    const s32 materialCount = unit.GetMaterialCount();
    for (s32 m = 0; m < materialCount; ++m) {
        const s16 param = unit.GetMaterial(static_cast<u16>(m))->pShading->pParams->sceneParam;
        if (param != NoMaterialParam) unit.SetMaterialParamFloat4(m, param, value);
    }
    UpdateMaterialTextures(unit, scene);
    unit.sceneChangeHash = scene.sceneChangeHash;
    unit.state |= SetupUnitState::SceneUpdated;
}

void PreUpdateModelUnit(SetupUnit& unit, const SceneTextures& scene) {
    if (unit.hasTextures & 1u) UpdateMaterialTextures(unit, scene);
}

}  // namespace gsys
