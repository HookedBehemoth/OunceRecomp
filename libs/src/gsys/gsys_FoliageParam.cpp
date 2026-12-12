// The packing of the foliage parameter resources into the GPU blocks (vegetation_shootbranch_params,
// vegetation_undergrowth_leaf_params, vegetation_default4leaf_params, vegetation_default8leaf_params,
// vegetation_shoot_param_register, vegetation_tex_record_pack,
// vegetation_tex_param_block_pack, f_80caf250)
#include "gsys/gsys_FoliageParam.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_WorldMgr.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"

#include "nn/os/os_Atomic.h"
#include "nn/util/util_Hash.h"


namespace gsys {

const agl::utl::ParameterTypeId FoliageResModColor::TypeId{&FoliageResModColor::TypeId};
const agl::utl::ParameterTypeId FoliageResShapeParamEx::TypeId{&FoliageResShapeParamEx::TypeId};
const agl::utl::ParameterTypeId FoliageResShootBranch::TypeId{&FoliageResShootBranch::TypeId};
const agl::utl::ParameterTypeId FoliageResShootLeaf::TypeId{&FoliageResShootLeaf::TypeId};
const agl::utl::ParameterTypeId FoliageResDefaultLeaf::TypeId{&FoliageResDefaultLeaf::TypeId};
const agl::utl::ParameterTypeId FoliageResFlower::TypeId{&FoliageResFlower::TypeId};
const agl::utl::ParameterTypeId FoliageResTexture::TypeId{&FoliageResTexture::TypeId};
const agl::utl::ParameterTypeId FoliageResTexSet::TypeId{&FoliageResTexSet::TypeId};
const agl::utl::ParameterTypeId FoliageResTexArray::TypeId{&FoliageResTexArray::TypeId};

namespace {

constexpr u32 ParamCountMax = 0x80;
constexpr u32 ShootLeafSlotCount = 0x120;
constexpr u32 TexSetCount = 0x40;
constexpr s32 TexSetTextureMax = 4;

// A parameter's value, its own or inherited
template <typename T, typename V>
const V& Get(const T& object, V T::*pValue, u8 T::*pOwn) {
    return agl::utl::GetInheritedValue(&object, pValue, pOwn, T::TypeId);
}

// The handle is the engine's referenced parameter resource, as the stage's is (its name at +0x38, the resource at
// +0x150, the count at +0x164): released the same way, its name read the same way
template <typename T>
GameBancParamResource* AsParamResource(FoliageResHandle<T>* pHandle) {
    static_assert(NN_OFFSETOF(FoliageResHandle<T>, pResource) == NN_OFFSETOF(GameBancParamResource, pParam));
    static_assert(NN_OFFSETOF(FoliageResHandle<T>, refCount) == NN_OFFSETOF(GameBancParamResource, refCount));
    return reinterpret_cast<GameBancParamResource*>(pHandle);
}

// A handle kept alive while its resource is read; the last reference queues the resource's release
template <typename T>
class ResourceRef {
public:
    explicit ResourceRef(FoliageResHandle<T>* pHandle) : m_pHandle(pHandle) {
        if (m_pHandle != nullptr) nn::os::AtomicRef<u32>(m_pHandle->refCount).fetch_add(1);
    }
    ~ResourceRef() {
        if (m_pHandle != nullptr) {
            ReleaseStageResource(AsParamResource(m_pHandle), static_cast<ResourceReleaseQueue*>(hr_pReleaseQueue));
        }
    }
    ResourceRef(const ResourceRef&) = delete;
    ResourceRef& operator=(const ResourceRef&) = delete;

    const T* Get() const { return m_pHandle != nullptr ? m_pHandle->pResource : nullptr; }

private:
    FoliageResHandle<T>* m_pHandle;
};

template <typename T>
FoliageResHandle<T>* GetHandle(const FoliageParamList<T>& list, s32 index) {
    return index >= 0 && index < list.handleCount ? list.ppHandles[index] : nullptr;
}

// The shape parameters a branch or leaf refers to by hash
template <typename T>
FoliageResHandle<FoliageResShapeParamEx>* FindShapeParam(const FoliageParamList<FoliageResShapeParamEx>& shapeParams,
                                                         const FoliageParamList<T>& list, u32 index) {
    const u32 hash = list.pShapeParamHashes[index < list.shapeParamHashCount ? index : 0u];
    return GetHandle(shapeParams, shapeParams.ids.Find(hash));
}

template <typename T>
T* GetMemberArray(const agl::UniformBlock& block, s32 member) {
    return reinterpret_cast<T*>(GetMemberData(block, member));
}

void WriteBehaviour(const agl::ShaderStorageBlock& block, u32 index, u32 value) {
    GetMemberArray<u32>(block, 0)[index * GetMemberStride(block, 0)] = value;
}

// A value from 0 to 1 as a byte
u8 PackUnit(f32 value) {
    return static_cast<u8>(nn::util::math::floor(nn::util::Clamp(value, 0.0f, 1.0f) * 255.0f));
}

// A value from -1 to 1 as a byte
u8 PackSigned(f32 value) {
    return PackUnit(value * 0.5f + 0.5f);
}

f32 PackTransRate(f32 value) {
    return nn::util::Clamp(value, 0.0f, 0.7f);
}

FoliagePoint PackPoint(const FoliagePoint& point) {
    return {point.x * 2.0f - 1.0f, point.y};
}

// The modulation colour, when it is on
void PackModColor(const FoliageResShootLeaf& leaf, u8 FoliageResShootLeaf::*pEnable,
                  u8 FoliageResShootLeaf::*pOwnEnable, const FoliageResModColor* FoliageResShootLeaf::*pColor,
                  u8 FoliageResShootLeaf::*pOwnColor, u32 flagBit, FoliageModColorRecord* pOut, u8* pFlags) {
    using Color = FoliageResModColor;
    if (Get(leaf, pEnable, pOwnEnable) != 1) {
        pOut->alpha = 0.0f;
        return;
    }
    const Color& modColor = *Get(leaf, pColor, pOwnColor);
    const nn::util::Float4& color = Get(modColor, &Color::color, &Color::ownColor);
    pOut->color.x = color.x * color.x;
    pOut->color.y = color.y * color.y;
    pOut->color.z = color.z * color.z;
    pOut->alpha = color.w;
    pOut->albExtractBias = Get(modColor, &Color::albExtractBias, &Color::ownAlbExtractBias);
    *pFlags |= Get(modColor, &Color::albExtractReverse, &Color::ownAlbExtractReverse) << flagBit;
    pOut->ageRange = Get(modColor, &Color::ageRange, &Color::ownAgeRange);
    const f32 ageGrad = Get(modColor, &Color::ageGrad, &Color::ownAgeGrad) * 2.0f;
    pOut->ageGradInverse = 1.0f / nn::util::Max(ageGrad, 0.001f);
}

template <typename Record>
void PackShapeParam(const FoliageResShapeParamEx* pShape, Record* pOut) {
    using Shape = FoliageResShapeParamEx;
    if (pShape != nullptr) {
        pOut->boundingRadius = Get(*pShape, &Shape::boundingSphereRadius, &Shape::ownBoundingSphereRadius);
        pOut->boundingCenter = Get(*pShape, &Shape::boundingSphereCenter, &Shape::ownBoundingSphereCenter);
    } else {
        pOut->boundingRadius = 1.0f;
        pOut->boundingCenter = {0.0f, 1.0f, 0.0f};
    }
}

void PackTexRecords(const FoliageTexTable& table, FoliageTexRecord* pOut) {
    for (u32 i = 0; i < nn::util::Min(table.handleCount, ParamCountMax); i++) PackFoliageTexRecord(table, i, &pOut[i]);
}

void PackShootLeaf(const VegetationManager& manager, const FoliageResShootLeaf& leaf,
                   const FoliageResShapeParamEx* pShape, FoliageShootLeafRecord* pOut,
                   FoliageShootLeafDrawRecord* pDraw) {
    using Leaf = FoliageResShootLeaf;
    const s32 nodeTree = manager.leafNodeTrees.ids.LookupByPath(Get(leaf, &Leaf::resNodeTree, &Leaf::ownResNodeTree));
    pOut->nodeTree = static_cast<u16>(nn::util::Max(nodeTree, 0));
    const s32 flower = manager.flowers.ids.LookupByPath(Get(leaf, &Leaf::flower, &Leaf::ownFlower));
    pOut->flower = static_cast<u8>(flower < 0 ? 0xff : flower);
    pDraw->boneTexture =
        static_cast<u8>(manager.shootTextures.FindId(Get(leaf, &Leaf::boneTexName, &Leaf::ownBoneTexName)));
    pDraw->leafTexture =
        static_cast<u8>(manager.shootTextures.FindId(Get(leaf, &Leaf::leafTexName, &Leaf::ownLeafTexName)));

    const auto flag = [&](u8 Leaf::*pValue, u8 Leaf::*pOwn, u32 bit) {
        return static_cast<u8>(Get(leaf, pValue, pOwn) << bit);
    };
    pOut->flags02 = Get(leaf, &Leaf::windType, &Leaf::ownWindType) > 0 ? 1 : 0;
    pOut->flags02 |= flag(&Leaf::isNotGrounded, &Leaf::ownIsNotGrounded, 1);
    pOut->flags02 |= flag(&Leaf::isDekuTree2, &Leaf::ownIsDekuTree2, 2);
    pOut->flags02 |= flag(&Leaf::ignoreVfocForShadow, &Leaf::ownIgnoreVfocForShadow, 3);
    pOut->flags02 |= flag(&Leaf::extendBounding, &Leaf::ownExtendBounding, 4);
    pOut->flags02 |= flag(&Leaf::frost, &Leaf::ownFrost, 5);
    pOut->flags02 |= flag(&Leaf::enableImpostor, &Leaf::ownEnableImpostor, 6);
    pOut->flags02 |= flag(&Leaf::isLeafBlade, &Leaf::ownIsLeafBlade, 7);
    pOut->flags03 = flag(&Leaf::isDekuTree, &Leaf::ownIsDekuTree, 0);
    pOut->flags03 |= flag(&Leaf::isWheatField, &Leaf::ownIsWheatField, 1);
    pOut->flags03 |= flag(&Leaf::leafDangleNormalize, &Leaf::ownLeafDangleNormalize, 2);
    pOut->flags03 |= flag(&Leaf::disableStalk, &Leaf::ownDisableStalk, 3);
    pOut->flags03 |= flag(&Leaf::onWall, &Leaf::ownOnWall, 4);
    pOut->flags03 |= flag(&Leaf::extendDrawDist, &Leaf::ownExtendDrawDist, 5);
    pOut->flags03 |= flag(&Leaf::maybeUnderwater, &Leaf::ownMaybeUnderwater, 6);
    pOut->flags03 |= flag(&Leaf::extendShadow, &Leaf::ownExtendShadow, 7);
    pOut->flags09 = flag(&Leaf::jabuJabu, &Leaf::ownJabuJabu, 0);
    pOut->flags09 |= flag(&Leaf::flipUpsideDown, &Leaf::ownFlipUpsideDown, 1);
    pOut->flags09 |= flag(&Leaf::leafWaterPlane, &Leaf::ownLeafWaterPlane, 2);
    pOut->flags09 |= flag(&Leaf::impostorBend, &Leaf::ownImpostorBend, 3);
    pOut->flags09 |= flag(&Leaf::ignoreCamera, &Leaf::ownIgnoreCamera, 4);
    pOut->flags09 |= flag(&Leaf::grassCutBoost, &Leaf::ownGrassCutBoost, 5);
    pDraw->flags = flag(&Leaf::isDekuTree, &Leaf::ownIsDekuTree, 4);
    pDraw->flags |= flag(&Leaf::isDekuTree2, &Leaf::ownIsDekuTree2, 5);

    const f32 boneWidthScale = Get(leaf, &Leaf::boneWidthScale, &Leaf::ownBoneWidthScale);
    pOut->rootSizeScale = PackUnit(Get(leaf, &Leaf::rootSizeScale, &Leaf::ownRootSizeScale) * 0.25f);
    pOut->boneLengthScale = PackUnit(Get(leaf, &Leaf::boneLengthScale, &Leaf::ownBoneLengthScale));
    pOut->boneWidthScale = PackUnit(boneWidthScale * 10.0f);
    pOut->boneWidthLeafClamp =
        PackUnit(Get(leaf, &Leaf::boneWidthLeafClamp, &Leaf::ownBoneWidthLeafClamp) / boneWidthScale);
    pOut->boneBendScale = PackSigned(Get(leaf, &Leaf::boneBendScale, &Leaf::ownBoneBendScale));
    pOut->boneWindScale = PackUnit(Get(leaf, &Leaf::boneWindScale, &Leaf::ownBoneWindScale) * 0.25f);
    pOut->boneLieScale = PackUnit(Get(leaf, &Leaf::boneLieScale, &Leaf::ownBoneLieScale) * 0.5f);
    pOut->boneThinningLen = PackUnit(Get(leaf, &Leaf::boneThinningLen, &Leaf::ownBoneThinningLen) * 0.25f);
    pOut->boneThinningRange = PackUnit(Get(leaf, &Leaf::boneThinningRange, &Leaf::ownBoneThinningRange) * 0.25f);
    pOut->boneThinningRate = PackUnit(Get(leaf, &Leaf::boneThinningRate, &Leaf::ownBoneThinningRate));
    pOut->minGrowth = PackUnit(Get(leaf, &Leaf::minGrowth, &Leaf::ownMinGrowth));
    pOut->maxWither = PackUnit(Get(leaf, &Leaf::maxWither, &Leaf::ownMaxWither));

    const f32 leafSize = Get(leaf, &Leaf::leafSizeScale, &Leaf::ownLeafSizeScale) * 0.5f;
    const f32 leafDangle = Get(leaf, &Leaf::leafDangleScale, &Leaf::ownLeafDangleScale);
    pOut->leafRootOffset = Get(leaf, &Leaf::leafRootOfsV3, &Leaf::ownLeafRootOfsV3);
    pOut->leafSizeScale = PackUnit(leafSize);
    pOut->leafWidth = PackUnit(leafSize * Get(leaf, &Leaf::leafAspect, &Leaf::ownLeafAspect));
    pOut->leafDangleScale = PackSigned(leafDangle);
    pOut->leafWindScale = PackUnit(Get(leaf, &Leaf::leafWindScale, &Leaf::ownLeafWindScale) * 0.25f);
    pOut->leafAgeRandRange = PackUnit(Get(leaf, &Leaf::leafAgeRandRange, &Leaf::ownLeafAgeRandRange));
    pOut->flowerScale = PackUnit(Get(leaf, &Leaf::flowerScale, &Leaf::ownFlowerScale) * 0.25f);
    pOut->flowerWind = Get(leaf, &Leaf::flowerWind, &Leaf::ownFlowerWind);
    pOut->impostorShadowOfs = PackUnit(Get(leaf, &Leaf::impostorShadowOfs, &Leaf::ownImpostorShadowOfs));
    pOut->impostorWindDetail = PackUnit(Get(leaf, &Leaf::impostorWindDetail, &Leaf::ownImpostorWindDetail));
    pOut->grassCutEffectEmitRate =
        PackUnit(Get(leaf, &Leaf::grassCutEffectEmitRate, &Leaf::ownGrassCutEffectEmitRate));
    PackShapeParam(pShape, pOut);

    pDraw->leafFeature = PackUnit(Get(leaf, &Leaf::leafFeature, &Leaf::ownLeafFeature));
    pDraw->leafDangleScale = PackSigned(leafDangle);
    pDraw->leafRootOffset = pOut->leafRootOffset;
    pDraw->boneTransRate = PackTransRate(Get(leaf, &Leaf::boneTransRate, &Leaf::ownBoneTransRate));
    PackModColor(leaf, &Leaf::boneModColorEnable, &Leaf::ownBoneModColorEnable, &Leaf::boneModColor,
                 &Leaf::ownBoneModColor, 0, &pDraw->boneModColor, &pDraw->flags);
    PackModColor(leaf, &Leaf::boneWitherColorEnable, &Leaf::ownBoneWitherColorEnable, &Leaf::boneWitherColor,
                 &Leaf::ownBoneWitherColor, 1, &pDraw->boneWitherColor, &pDraw->flags);
    PackModColor(leaf, &Leaf::leafModColorEnable, &Leaf::ownLeafModColorEnable, &Leaf::leafModColor,
                 &Leaf::ownLeafModColor, 2, &pDraw->leafModColor, &pDraw->flags);
    PackModColor(leaf, &Leaf::leafWitherColorEnable, &Leaf::ownLeafWitherColorEnable, &Leaf::leafWitherColor,
                 &Leaf::ownLeafWitherColor, 3, &pDraw->leafWitherColor, &pDraw->flags);
}

void PackTexSet(const FoliageTexTable& table, const FoliageTexSetList& list, FoliageTexSetRecord* pOut) {
    using Texture = FoliageResTexture;
    const s32 count = nn::util::Min(list.GetCount(), TexSetTextureMax);
    pOut->count = static_cast<u32>(count);

    pOut->textures = 0;
    f32 weightMax = 0.0f;
    f32 weightSum = 0.0f;
    for (s32 i = 0; i < count; i++) {
        const Texture& texture = list.At(i);
        const s32 id = nn::util::Clamp(table.FindId(Get(texture, &Texture::tex, &Texture::ownTex)), 0, 0xff);
        pOut->textures |= static_cast<u32>(id) << (i * 8);
        const f32 weight = Get(texture, &Texture::weight, &Texture::ownWeight);
        weightSum += weight;
        weightMax = nn::util::Max(weightMax, weight);
    }

    if (weightSum <= 0.0f) {
        pOut->weights = 0xffffffffu;
        pOut->weightSum = static_cast<f32>(count) * 255.0f;
    } else {
        pOut->weights = 0;
        pOut->weightSum = weightSum * 255.0f / weightMax;
        const f32 weightScale = 1.0f / weightMax * 255.0f;
        for (s32 i = 0; i < count; i++) {
            const f32 weight = Get(list.At(i), &Texture::weight, &Texture::ownWeight) * weightScale;
            pOut->weights |= static_cast<u32>(nn::util::Clamp(weight, 0.0f, 255.0f)) << (i * 8);
        }
    }

    for (s32 i = 0; i < count; i++) {
        const nn::util::Float4& color = Get(list.At(i), &Texture::colorScale, &Texture::ownColorScale);
        pOut->colors[i] = {color.w * color.x, color.w * color.y, color.w * color.z, 0.0f};
    }
}

u8 PackLeafValue(s32 value, s32 max) { return static_cast<u8>(nn::util::Min(value, max)); }

// What a leaf's packing does not write stays as the last one left it.
void ClearDefaultLeaf(FoliageShootLeafRecord* pOut, FoliageShootLeafDrawRecord* pDraw) {
    const u16 nodeTree = pOut->nodeTree;
    const u8 flower = pOut->flower;
    const nn::util::Float3 leafRootOffset = pOut->leafRootOffset;
    const f32 flowerWind = pOut->flowerWind;
    const f32 boundingRadius = pOut->boundingRadius;
    const nn::util::Float3 boundingCenter = pOut->boundingCenter;
    *pOut = {};
    pOut->nodeTree = nodeTree;
    pOut->flower = flower;
    pOut->leafRootOffset = leafRootOffset;
    pOut->flowerWind = flowerWind;
    pOut->boundingRadius = boundingRadius;
    pOut->boundingCenter = boundingCenter;
    pDraw->flags = 0;
    pDraw->leafFeature = 0;
    pDraw->leafDangleScale = 0;
}

// Leaves of the default kinds: a shoot leaf found by its name, with a few values of their own
void UpdateDefaultLeaves(VegetationManager& manager, u32 first, u32 count,
                         FoliageResHandle<FoliageResDefaultLeaf>* const* ppLeaves, s32 max) {
    using Default = FoliageResDefaultLeaf;
    FoliageShootLeafRecord record{};
    FoliageShootLeafDrawRecord drawRecord{};
    for (u32 i = 0; i < count; i++) {
        const u32 slot = first + i;
        if (slot >= ShootLeafSlotCount) return;
        const ResourceRef<Default> ref(ppLeaves[i]);
        ClearDefaultLeaf(&record, &drawRecord);
        if (ref.Get() == nullptr) {
            record.nodeTree = 0;
        } else {
            const Default& values = *ref.Get();
            const s32 id =
                manager.shootLeaves.ids.LookupByPath(Get(values, &Default::shootLeafName, &Default::ownShootLeafName));
            const ResourceRef<FoliageResShootLeaf> leaf(GetHandle(manager.shootLeaves, id));
            if (leaf.Get() != nullptr) {
                PackShootLeaf(manager, *leaf.Get(), nullptr, &record, &drawRecord);
            } else {
                record.nodeTree = 0;
                record.flower = 0;
                drawRecord.boneTexture = 0;
                drawRecord.leafTexture = 0;
            }
            record.unk1c = PackLeafValue(Get(values, &Default::unk40, &Default::ownUnk40), max);
            record.unk1d = PackLeafValue(Get(values, &Default::unk48, &Default::ownUnk48), max);
            record.unk1b = PackLeafValue(Get(values, &Default::unk44, &Default::ownUnk44), max);
            record.unk1e = PackUnit(Get(values, &Default::unk50, &Default::ownUnk50) * 0.5f);
            record.unk1f = PackUnit(Get(values, &Default::unk4c, &Default::ownUnk4c) * 0.5f);
        }
        GetMemberArray<FoliageShootLeafRecord>(manager.shootLeafParam, 1)[slot] = record;
        GetMemberArray<FoliageShootLeafDrawRecord>(manager.shootLeafDrawParam, 1)[slot] = drawRecord;
    }
}

}  // namespace

const void* FoliageParamArray::GetElement(s32 index) const {
    if (pParent != nullptr) {
        const s32 parentCount = pParent->GetCount();
        if (index < parentCount) return pParent->GetElement(index);
        index -= parentCount;
    }
    return GetOwnElement(index);
}

const FoliageResTexture& FoliageTexSetList::At(s32 index) const {
    if (pParent != nullptr) {
        const s32 parentCount = pParent->GetCount();
        if (index < parentCount) return pParent->At(index);
        index -= parentCount;
    }
    return *ppTextures[index];
}

const FoliageParamIdSlot* FoliageTexTable::Find(const char* pName) const {
    if (pName[0] == '\0') return nullptr;
    char stem[0x100];
    ExtractFoliageParamPathStem(pName, stem, sizeof(stem));
    return ids.FindSlot(nn::util::CalculateMurmur3Hash32(stem, 0u));
}

s32 FoliageTexTable::FindId(const char* pName) const {
    const FoliageParamIdSlot* pSlot = Find(pName);
    return pSlot != nullptr ? static_cast<s32>(pSlot->value) : 0;
}

void PackFoliageTexRecord(const FoliageTexTable& table, u32 index, FoliageTexRecord* pOut) {
    using Tex = FoliageResTexArray;
    const ResourceRef<Tex> ref(table.ppHandles[index < table.handleCount ? index : 0u]);
    *pOut = FoliageTexRecord{};
    if (ref.Get() == nullptr) {
        pOut->unk00 = {1.0f, 1.0f, 1.0f};
        return;
    }
    const Tex& tex = *ref.Get();
    pOut->unk00 = Get(tex, &Tex::unk88, &Tex::ownUnk88);
    const FoliagePointArray& points60 = Get(tex, &Tex::unk60, &Tex::ownUnk60);
    for (s32 i = 0; i < 4; i++) pOut->unk10[i] = PackPoint(points60.At(i));
    const FoliagePointArray& points38 = Get(tex, &Tex::unk38, &Tex::ownUnk38);
    for (s32 i = 0; i < 3; i++) pOut->unk30[i] = PackPoint(points38.At(i));
}

void VegetationManager::UpdateShootBranchParams(u32 flags) {
    using Branch = FoliageResShootBranch;
    using Leaf = FoliageResShootLeaf;
    // Flag 0: the name of a branch that misses its node tree, leaf or texture is read (and not used)
    const bool readsNames = (flags & 1) != 0;
    const auto readName = [](FoliageResHandle<Branch>* pHandle) {
        ResourceNameBuffer name;
        GetResourceName(*AsParamResource(pHandle), name);
    };
    for (u32 i = 0; i < nn::util::Min(shootBranches.ids.used, ParamCountMax); i++) {
        FoliageResHandle<Branch>* const pHandle = GetHandle(shootBranches, static_cast<s32>(i));
        const ResourceRef<Branch> ref(pHandle);
        if (ref.Get() == nullptr) continue;
        const Branch& branch = *ref.Get();
        const ResourceRef<FoliageResShapeParamEx> shape(FindShapeParam(branchShapeParams, shootBranches, i));

        const char* pNodeTree = Get(branch, &Branch::resNodeTree, &Branch::ownResNodeTree);
        if (pNodeTree[0] == '\0' && readsNames) readName(pHandle);
        const s32 nodeTree = branchNodeTrees.ids.LookupByPath(pNodeTree);
        const FoliageNameArray& leafNames = Get(branch, &Branch::shootLeafList, &Branch::ownShootLeafList);
        if (leafNames.GetCount() < 1 && readsNames) readName(pHandle);
        const s32 leafId =
            leafNames.GetCount() >= 1 ? nn::util::Max(shootLeaves.ids.LookupByPath(leafNames.At(0)), 0) : 0;
        const ResourceRef<Leaf> leaf(GetHandle(shootLeaves, leafId));

        FoliageShootBranchRecord& record = GetMemberArray<FoliageShootBranchRecord>(shootBranchParam, 0)[i];
        record.nodeTree = static_cast<u16>(nn::util::Max(nodeTree, 0));
        record.shootLeaf = static_cast<u16>(leafId);
        const FoliageParamIdSlot* pBoneTexture;
        {
            const ResourceRef<Branch> texRef(pHandle);
            pBoneTexture = shootTextures.Find(Get(branch, &Branch::boneTexName, &Branch::ownBoneTexName));
            // (the game also formats a message naming the missing texture into a local string, which it drops)
            if (pBoneTexture == nullptr && readsNames) readName(pHandle);
        }
        record.boneTexture = static_cast<u8>(pBoneTexture != nullptr ? pBoneTexture->value : 0);

        const auto flag = [&](u8 Branch::*pValue, u8 Branch::*pOwn, u32 bit) {
            return static_cast<u8>(Get(branch, pValue, pOwn) << bit);
        };
        u8 flags = flag(&Branch::shootLeafCorrectOrient, &Branch::ownShootLeafCorrectOrient, 0);
        flags |= flag(&Branch::enableImpostor, &Branch::ownEnableImpostor, 1);
        flags |= flag(&Branch::isNotGrounded, &Branch::ownIsNotGrounded, 2);
        flags |= flag(&Branch::extendBounding, &Branch::ownExtendBounding, 3);
        if (leaf.Get() != nullptr && Get(*leaf.Get(), &Leaf::extendShadow, &Leaf::ownExtendShadow) == 1) flags |= 1u << 4;
        flags |= flag(&Branch::frost, &Branch::ownFrost, 5);
        flags |= flag(&Branch::isDekuTree2, &Branch::ownIsDekuTree2, 6);
        flags |= flag(&Branch::disableTrunkExtend, &Branch::ownDisableTrunkExtend, 7);
        record.flags = flags;

        const f32 boneWidthScale = Get(branch, &Branch::boneWidthScale, &Branch::ownBoneWidthScale);
        record.rootSizeScale = PackUnit(Get(branch, &Branch::rootSizeScale, &Branch::ownRootSizeScale) * 0.25f);
        record.sizeScale = PackUnit(Get(branch, &Branch::sizeScale, &Branch::ownSizeScale) * 0.25f);
        record.boneLengthScale = PackUnit(Get(branch, &Branch::boneLengthScale, &Branch::ownBoneLengthScale) * 0.25f);
        record.boneWidthScale = PackUnit(boneWidthScale * 10.0f);
        record.boneBendScale = PackSigned(Get(branch, &Branch::boneBendScale, &Branch::ownBoneBendScale));
        record.boneWindScale = PackUnit(Get(branch, &Branch::boneWindScale, &Branch::ownBoneWindScale) * 0.25f);
        record.boneThinningLen = PackUnit(Get(branch, &Branch::boneThinningLen, &Branch::ownBoneThinningLen) * 0.25f);
        record.boneThinningRange =
            PackUnit(Get(branch, &Branch::boneThinningRange, &Branch::ownBoneThinningRange) * 0.25f);
        record.boneThinningRate = PackUnit(Get(branch, &Branch::boneThinningRate, &Branch::ownBoneThinningRate));
        record.boneWidthLeafClamp =
            PackUnit(Get(branch, &Branch::boneWidthLeafClamp, &Branch::ownBoneWidthLeafClamp) / boneWidthScale);
        record.boneTransRate = PackTransRate(Get(branch, &Branch::boneTransRate, &Branch::ownBoneTransRate));
        PackShapeParam(shape.Get(), &record);

        const u32 behaviour = Get(branch, &Branch::enableGrassCut, &Branch::ownEnableGrassCut) |
                              Get(branch, &Branch::disableDepthShadow, &Branch::ownDisableDepthShadow) << 1;
        WriteBehaviour(behaviourLowTree, i, behaviour);
    }
    FlushCurrentCopy(behaviourLowTree);
}

void VegetationManager::UpdateShootLeafParams() {
    using Leaf = FoliageResShootLeaf;
    shootLeafFirst = 0;
    shootLeafCount = shootLeaves.ids.used;
    FoliageShootLeafRecord record{};
    FoliageShootLeafDrawRecord drawRecord{};
    for (u32 i = 0; i < shootLeaves.ids.used; i++) {
        const u32 slot = shootLeafFirst + i;
        if (slot >= ShootLeafSlotCount) break;
        const ResourceRef<Leaf> ref(GetHandle(shootLeaves, static_cast<s32>(i)));
        if (ref.Get() == nullptr) continue;
        const Leaf& leaf = *ref.Get();
        const ResourceRef<FoliageResShapeParamEx> shape(FindShapeParam(leafShapeParams, shootLeaves, i));
        PackShootLeaf(*this, leaf, shape.Get(), &record, &drawRecord);
        GetMemberArray<FoliageShootLeafRecord>(shootLeafParam, 1)[slot] = record;
        GetMemberArray<FoliageShootLeafDrawRecord>(shootLeafDrawParam, 1)[slot] = drawRecord;

        const u32 behaviour = Get(leaf, &Leaf::enableGrassCut, &Leaf::ownEnableGrassCut) |
                              Get(leaf, &Leaf::disableDepthShadow, &Leaf::ownDisableDepthShadow) << 1;
        WriteBehaviour(behaviourOrnament, i, behaviour);
    }
    PackTexRecords(shootTextures, GetMemberArray<FoliageTexRecord>(shootTexParam, 0));
    FlushCurrentCopy(behaviourOrnament);
}

void VegetationManager::UpdateDefault4LeafParams() {
    shootLeafEnd = shootLeafCount + default4Leaves.itemCount;
    UpdateDefaultLeaves(*this, shootLeafCount, default4Leaves.itemCount, default4Leaves.ppItems, 4);
}

void VegetationManager::UpdateDefault8LeafParams() {
    UpdateDefaultLeaves(*this, shootLeafEnd, default8Leaves.itemCount, default8Leaves.ppItems, 8);
}

void VegetationManager::UpdateFlowerParams() {
    using Flower = FoliageResFlower;
    using Tex = FoliageResTexArray;
    for (u32 i = 0; i < nn::util::Min(flowers.ids.used, ParamCountMax); i++) {
        const ResourceRef<Flower> ref(GetHandle(flowers, static_cast<s32>(i)));
        if (ref.Get() == nullptr) continue;
        const Flower& flower = *ref.Get();
        FoliageFlowerRecord& record = GetMemberArray<FoliageFlowerRecord>(flowerParam, 0)[i];
        record.texture =
            static_cast<u32>(flowerTextures.FindId(Get(flower, &Flower::flowerTexName, &Flower::ownFlowerTexName)));
        record.width = Get(flower, &Flower::flowerWidth, &Flower::ownFlowerWidth);
        record.height = Get(flower, &Flower::flowerHeight, &Flower::ownFlowerHeight);
        record.shapeType = Get(flower, &Flower::shapeType, &Flower::ownShapeType);
        record.rootOffsetY = Get(flower, &Flower::rootOfsY, &Flower::ownRootOfsY);
        record.rootOffsetX = Get(flower, &Flower::rootOfsX, &Flower::ownRootOfsX);
        record.isWheatField = Get(flower, &Flower::isWheatField, &Flower::ownIsWheatField);

        const ResourceRef<Tex> tex(
            flowerTextures.ppHandles[record.texture < flowerTextures.handleCount ? record.texture : 0u]);
        const FoliagePointArray& points = Get(*tex.Get(), &Tex::unk60, &Tex::ownUnk60);
        for (s32 k = 0; k < 4; k++) record.points[k] = PackPoint(points.At(k));
    }
    PackTexRecords(flowerTextures, GetMemberArray<FoliageTexRecord>(flowerParam, 1));
    FlushCurrentCopy(flowerParam);
}

void VegetationManager::UpdateTexSetParams() {
    using TexSet = FoliageResTexSet;
    FoliageTexSetRecord record{};
    for (u32 i = 0; i < TexSetCount; i++) {
        const ResourceRef<TexSet> ref(i < static_cast<u32>(texSets.itemCount) ? texSets.ppItems[i] : nullptr);
        const FoliageTexSetList* pList =
            ref.Get() != nullptr ? &Get(*ref.Get(), &TexSet::texList, &TexSet::ownTexList) : nullptr;
        if (pList != nullptr && pList->GetCount() != 0) {
            PackTexSet(setTextures, *pList, &record);
        } else {
            record.count = 1;
            record.textures = 0;
            record.weights = 0xff;
            record.colors[0] = {1.0f, 1.0f, 1.0f, 0.0f};
        }
        GetMemberArray<FoliageTexSetRecord>(texSetParam, 0)[i] = record;
    }
    PackTexRecords(setTextures, GetMemberArray<FoliageTexRecord>(texSetParam, 1));
    FlushCurrentCopy(texSetParam);
}

}  // namespace gsys
