// The packing of the foliage parameter resources into the GPU blocks (vegetation_shootbranch_params,
// vegetation_undergrowth_leaf_params, vegetation_default4leaf_params, vegetation_default8leaf_params,
// vegetation_flower_params, vegetation_tex_param_block_pack)
#include "gsys/gsys_FoliageParam.h"

#include <cstring>
#include "engine/engine_Calls.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_WorldMgr.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"

#include "nn/os/os_Atomic.h"
#include "nn/util/util_Hash.h"


namespace gsys {

const agl::utl::ParameterTypeId FoliageResModColor::TypeId{&s_pFoliageModColorType, engine::pParamTypeVtable};
const agl::utl::ParameterTypeId FoliageResShapeParamEx::TypeId{&s_pFoliageShapeParamType, engine::pParamTypeVtable};
const agl::utl::ParameterTypeId FoliageResShootBranch::TypeId{&s_pFoliageShootBranchType, engine::pParamTypeVtable};
const agl::utl::ParameterTypeId FoliageResShootLeaf::TypeId{&s_pFoliageShootLeafType, engine::pParamTypeVtable};
const agl::utl::ParameterTypeId FoliageResDefaultLeaf::TypeId{&s_pFoliageDefaultLeafType, engine::pParamTypeVtable};
const agl::utl::ParameterTypeId FoliageResFlower::TypeId{&s_pFoliageFlowerType, engine::pParamTypeVtable};
const agl::utl::ParameterTypeId FoliageResTexture::TypeId{&s_pFoliageTextureType, engine::pParamTypeVtable};
const agl::utl::ParameterTypeId FoliageResTexSet::TypeId{&s_pFoliageTexSetType, engine::pParamTypeVtable};
const agl::utl::ParameterTypeId FoliageResTexArray::TypeId{&s_pFoliageTexArrayType, engine::pParamTypeVtable};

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
        if (m_pHandle != nullptr) nn::os::AtomicRef<u32>(m_pHandle->refCount).fetch_add(1, nn::os::MemoryOrder_Relaxed);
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

// The resource's name read into a local string (the game reads it for a parameter that misses a part, and drops it)
template <typename T>
void ReadResourceName(FoliageResHandle<T>* pHandle) {
    ResourceNameBuffer name;
    GetResourceName(*AsParamResource(pHandle), name);
}

// The id of the texture a parameter names, 0 for none: the parameter's handle referenced around the lookup, its name
// read for a texture not found when names are read (the game also formats a message naming the texture into a local
// string, which it drops)
template <typename T>
u32 FindTextureId(const FoliageTexTable& table, FoliageResHandle<T>* pHandle, const char* pName, bool readsNames) {
    const ResourceRef<T> ref(pHandle);
    const FoliageParamIdSlot* pSlot = table.Find(pName);
    if (pSlot == nullptr && readsNames) ReadResourceName(pHandle);
    return pSlot != nullptr ? pSlot->value : 0u;
}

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

// A word of member 0's element index (at the member's stride)
void WriteElementWord(const agl::UniformBlock& block, u32 index, u32 value) {
    GetMemberArray<u32>(block, 0)[index * GetMemberStride(block, 0)] = value;
}

// A value from 0 to 1 as a byte, clamped as the game does (a NaN gives 0)
u8 PackUnit(f32 value) {
    const f32 scaled = 0.0f <= value ? (value <= 1.0f ? value : 1.0f) * 255.0f : 0.0f;
    const s32 floored = static_cast<s32>(nn::util::math::floor(scaled));
    return static_cast<u8>(nn::util::Min(nn::util::Max(floored, 0), 0xff));
}

// A value from -1 to 1 as a byte
u8 PackSigned(f32 value) {
    return PackUnit(value * 0.5f + 0.5f);
}

f32 PackTransRate(f32 value) {
    return nn::util::Clamp(value, 0.0f, 0.7f);
}

FoliagePoint PackPoint(const FoliagePoint& point) {
    return {nn::util::math::fma(point.x, 2.0f, -1.0f), point.y};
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
    for (u32 i = 0; i < nn::util::Min(table.handleCount, ParamCountMax); i++) PackFoliageTexRecord(table, &pOut[i], i);
}

// A weight from 0 to 255 as a byte, clamped as the game does (a NaN passes the clamp and converts to 0)
u32 PackWeight(f32 weight) {
    const f32 high = weight > 255.0f ? 255.0f : weight;
    const f32 clamped = weight < 0.0f ? 0.0f : high;
    return clamped == clamped ? static_cast<u32>(clamped) : 0u;
}

// A texture set of at least one texture: its first four textures' ids, weights (the largest 255) and colours
void PackTexSet(const FoliageTexTable& table, FoliageResHandle<FoliageResTexSet>* pHandle, const FoliageTexSetList& list,
                bool readsNames, FoliageTexSetRecord* pOut) {
    using Texture = FoliageResTexture;
    const u32 total = static_cast<u32>(list.GetCount());
    const u32 count = total > static_cast<u32>(TexSetTextureMax) ? static_cast<u32>(TexSetTextureMax) : total;
    pOut->count = count;

    u32 textures = 0;
    for (u32 i = 0; i < count; i++) {
        const char* pName = Get(list.At(static_cast<s32>(i)), &Texture::tex, &Texture::ownTex);
        const s32 id = static_cast<s32>(FindTextureId(table, pHandle, pName, readsNames));
        textures |= static_cast<u32>(nn::util::Clamp(id, 0, 0xff)) << ((i & 3) * 8);
    }
    pOut->textures = textures;

    f32 weightSum = 0.0f;
    f32 weightMax = 0.0f;
    for (u32 i = 0; i < count; i++) {
        const f32 weight = Get(list.At(static_cast<s32>(i)), &Texture::weight, &Texture::ownWeight);
        weightSum = weight + weightSum;
        weightMax = weightMax > weight ? weightMax : weight;
    }
    if (weightSum <= 0.0f) {
        pOut->weights = 0xffffffffu;
        pOut->weightSum = static_cast<f32>(count) * 255.0f;
    } else {
        pOut->weightSum = weightSum * 255.0f / weightMax;
        const f32 weightInverse = 1.0f / weightMax;
        u32 weights = 0;
        for (u32 i = 0; i < count; i++) {
            const f32 weight = Get(list.At(static_cast<s32>(i)), &Texture::weight, &Texture::ownWeight);
            weights |= PackWeight(weight * (255.0f * weightInverse)) << ((i & 3) * 8);
        }
        pOut->weights = weights;
    }

    for (u32 i = 0; i < count; i++) {
        const nn::util::Float4& color = Get(list.At(static_cast<s32>(i)), &Texture::colorScale, &Texture::ownColorScale);
        pOut->colors[i] = {color.w * color.x, color.w * color.y, color.w * color.z, 0.0f};
    }
}

// The bytes of a leaf's records the game clears before each register: its locals keep the rest from the leaf before
// (the register leaves them)
constexpr usize RecordClearA = 0x2, RecordClearACount = 0x9;     // +0x2..+0xa
constexpr usize RecordClearB = 0xc, RecordClearBCount = 0x14;    // +0xc..+0x1f
constexpr usize DrawClearA = 0x0, DrawClearB = 0x6;              // a byte, a halfword

void ClearRegisterRecords(FoliageShootLeafRecord* pRecord, FoliageShootLeafDrawRecord* pDraw) {
    auto* pRecordBytes = reinterpret_cast<u8*>(pRecord);
    std::memset(pRecordBytes + RecordClearA, 0, RecordClearACount);
    std::memset(pRecordBytes + RecordClearB, 0, RecordClearBCount);
    auto* pDrawBytes = reinterpret_cast<u8*>(pDraw);
    pDrawBytes[DrawClearA] = 0;
    std::memset(pDrawBytes + DrawClearB, 0, 2);
}

// A default leaf's count values, at most max (a signed compare: no floor)
u8 PackLeafCount(s32 value, s32 max) { return static_cast<u8>(value > max - 1 ? max : value); }

// The leaves of a default list (four or eight leaves): each one's shoot leaf, found by its name, registered, then a
// few values of its own; slots from first
void UpdateDefaultLeaves(VegetationManager& manager, u32 flags, u32 first, const FoliageResList<FoliageResDefaultLeaf>& list,
                         s32 max) {
    using Default = FoliageResDefaultLeaf;
    using Leaf = FoliageResShootLeaf;
    constexpr usize RecordNullA = 0x0, RecordNullB = 0x4;   // (a halfword and a byte the null case clears as well)
    // (the game's locals, not set up: what is not written stays the leaf before's; zero before the first, as the
    // game's stack held in the twin runs)
    FoliageShootLeafRecord record{};
    FoliageShootLeafDrawRecord drawRecord{};
    for (u32 i = 0; i < static_cast<u32>(list.itemCount); i++) {
        const u32 slot = first + i;
        if (slot >= ShootLeafSlotCount) return;
        const ResourceRef<Default> ref(list.ppItems[i]);
        ClearRegisterRecords(&record, &drawRecord);
        if (ref.Get() == nullptr) {
            auto* pRecordBytes = reinterpret_cast<u8*>(&record);
            std::memset(pRecordBytes + RecordNullA, 0, 2);
            pRecordBytes[RecordNullB] = 0;
        } else {
            const Default& values = *ref.Get();
            const char* pName = Get(values, &Default::shootLeafName, &Default::ownShootLeafName);
            FoliageResHandle<Leaf>* pLeaf =
                pName[0] != '\0' ? GetHandle(manager.shootLeaves, manager.shootLeaves.ids.LookupByPath(pName)) : nullptr;
            const ResourceRef<Leaf> leaf(pLeaf);
            FoliageResHandle<FoliageResShapeParamEx>* pShape = nullptr;
            manager.RegisterShootLeaf(flags & 1, &record, &drawRecord, &pLeaf, &pShape);
            record.unk1c = PackLeafCount(Get(values, &Default::unk40, &Default::ownUnk40), max);
            record.unk1d = PackLeafCount(Get(values, &Default::unk48, &Default::ownUnk48), max);
            record.unk1b = PackLeafCount(Get(values, &Default::unk44, &Default::ownUnk44), max);
            record.unk1e = PackUnit(Get(values, &Default::unk50, &Default::ownUnk50) * 0.5f);
            record.unk1f = PackUnit(Get(values, &Default::unk4c, &Default::ownUnk4c) * 0.5f);
        }
        GetMemberArray<FoliageShootLeafRecord>(manager.shootLeafParam, 1)[slot] = record;
        GetMemberArray<FoliageShootLeafDrawRecord>(manager.shootLeafDrawParam, 1)[slot] = drawRecord;
    }
}

}  // namespace

void PackFoliageTexRecord(const FoliageTexTable& table, FoliageTexRecord* pOut, u32 index) {
    using Tex = FoliageResTexArray;
    const ResourceRef<Tex> ref(table.ppHandles[index < table.handleCount ? index : 0u]);
    if (ref.Get() == nullptr) {
        pOut->unk00 = {1.0f, 1.0f, 1.0f};
        std::memset(&pOut->unk0c, 0, sizeof(FoliageTexRecord) - NN_OFFSETOF(FoliageTexRecord, unk0c));
        return;
    }
    const Tex& tex = *ref.Get();
    pOut->unk00 = Get(tex, &Tex::unk88, &Tex::ownUnk88);
    pOut->unk0c = 0.0f;
    for (s32 k = 0; k < 4; k++) pOut->unk10[k] = PackPoint(Get(tex, &Tex::unk60, &Tex::ownUnk60).At(k));
    for (s32 k = 0; k < 3; k++) pOut->unk30[k] = PackPoint(Get(tex, &Tex::unk38, &Tex::ownUnk38).At(k));
    std::memset(pOut->unk48, 0, sizeof(pOut->unk48));
}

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

void VegetationManager::UpdateShootBranchParams(u32 flags) {
    using Branch = FoliageResShootBranch;
    using Leaf = FoliageResShootLeaf;
    // Flag 0: the name of a branch that misses its node tree, leaf or texture is read (and not used)
    const bool readsNames = (flags & 1) != 0;
    for (u32 i = 0; i < nn::util::Min(shootBranches.ids.used, ParamCountMax); i++) {
        FoliageResHandle<Branch>* const pHandle = GetHandle(shootBranches, static_cast<s32>(i));
        const ResourceRef<Branch> ref(pHandle);
        if (ref.Get() == nullptr) continue;
        const Branch& branch = *ref.Get();
        const ResourceRef<FoliageResShapeParamEx> shape(FindShapeParam(branchShapeParams, shootBranches, i));

        const char* pNodeTree = Get(branch, &Branch::resNodeTree, &Branch::ownResNodeTree);
        if (pNodeTree[0] == '\0' && readsNames) ReadResourceName(pHandle);
        const s32 nodeTree = branchNodeTrees.ids.LookupByPath(pNodeTree);
        const FoliageNameArray& leafNames = Get(branch, &Branch::shootLeafList, &Branch::ownShootLeafList);
        if (leafNames.GetCount() < 1 && readsNames) ReadResourceName(pHandle);
        const s32 leafId =
            leafNames.GetCount() >= 1 ? nn::util::Max(shootLeaves.ids.LookupByPath(leafNames.At(0)), 0) : 0;
        const ResourceRef<Leaf> leaf(GetHandle(shootLeaves, leafId));

        FoliageShootBranchRecord& record = GetMemberArray<FoliageShootBranchRecord>(shootBranchParam, 0)[i];
        record.nodeTree = static_cast<u16>(nn::util::Max(nodeTree, 0));
        record.shootLeaf = static_cast<u16>(leafId);
        record.boneTexture = static_cast<u8>(FindTextureId(
            shootTextures, pHandle, Get(branch, &Branch::boneTexName, &Branch::ownBoneTexName), readsNames));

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
        WriteElementWord(behaviourLowTree, i, behaviour);
    }
    FlushCurrentCopy(behaviourLowTree);
}

void VegetationManager::UpdateShootLeafParams(u32 flags) {
    using Leaf = FoliageResShootLeaf;
    using Shape = FoliageResShapeParamEx;
    shootLeafFirst = 0;
    shootLeafCount = shootLeaves.ids.used;
    // (the game's locals, not set up: what is not written stays the leaf before's; zero before the first, as the
    // game's stack held in the twin runs)
    FoliageShootLeafRecord record{};
    FoliageShootLeafDrawRecord drawRecord{};
    for (u32 i = 0; i < shootLeaves.ids.used; i++) {
        const u32 slot = shootLeafFirst + i;
        if (slot >= ShootLeafSlotCount) break;
        FoliageResHandle<Leaf>* pLeaf = GetHandle(shootLeaves, static_cast<s32>(i));
        const ResourceRef<Leaf> ref(pLeaf);
        if (ref.Get() == nullptr) continue;
        const Leaf& leaf = *ref.Get();
        FoliageResHandle<Shape>* pShape = FindShapeParam(leafShapeParams, shootLeaves, i);
        const ResourceRef<Shape> shape(pShape);
        ClearRegisterRecords(&record, &drawRecord);
        RegisterShootLeaf(flags & 1, &record, &drawRecord, &pLeaf, &pShape);
        GetMemberArray<FoliageShootLeafRecord>(shootLeafParam, 1)[slot] = record;
        GetMemberArray<FoliageShootLeafDrawRecord>(shootLeafDrawParam, 1)[slot] = drawRecord;

        const u32 grassCut = Get(leaf, &Leaf::enableGrassCut, &Leaf::ownEnableGrassCut);
        const u32 noDepthShadow = Get(leaf, &Leaf::disableDepthShadow, &Leaf::ownDisableDepthShadow);
        WriteElementWord(behaviourOrnament, i, grassCut | noDepthShadow << 1);
    }
    // (the records are packed in the draw record's local, as the game does)
    auto* pTexRecord = reinterpret_cast<FoliageTexRecord*>(&drawRecord);
    for (u32 i = 0; i < nn::util::Min(shootTextures.handleCount, ParamCountMax); i++) {
        PackFoliageTexRecord(shootTextures, pTexRecord, i);
        GetMemberArray<FoliageTexRecord>(shootTexParam, 0)[i] = *pTexRecord;
    }
    FlushCurrentCopy(behaviourOrnament);
}

void VegetationManager::UpdateDefault4LeafParams(u32 flags) {
    shootLeafEnd = shootLeafCount + default4Leaves.itemCount;
    UpdateDefaultLeaves(*this, flags, shootLeafCount, default4Leaves, 4);
}

void VegetationManager::UpdateDefault8LeafParams(u32 flags) {
    UpdateDefaultLeaves(*this, flags, shootLeafEnd, default8Leaves, 8);
}

void VegetationManager::UpdateFlowerParams(u32 flags) {
    using Flower = FoliageResFlower;
    using Tex = FoliageResTexArray;
    const bool readsNames = (flags & 1) != 0;
    for (u32 i = 0; i < nn::util::Min(flowers.ids.used, ParamCountMax); i++) {
        FoliageResHandle<Flower>* const pHandle = GetHandle(flowers, static_cast<s32>(i));
        const ResourceRef<Flower> ref(pHandle);
        if (ref.Get() == nullptr) continue;
        const Flower& flower = *ref.Get();
        const u32 texture = FindTextureId(flowerTextures, pHandle,
                                          Get(flower, &Flower::flowerTexName, &Flower::ownFlowerTexName), readsNames);
        const f32 width = Get(flower, &Flower::flowerWidth, &Flower::ownFlowerWidth);
        const f32 height = Get(flower, &Flower::flowerHeight, &Flower::ownFlowerHeight);
        const s32 shapeType = Get(flower, &Flower::shapeType, &Flower::ownShapeType);
        const f32 rootOffsetY = Get(flower, &Flower::rootOfsY, &Flower::ownRootOfsY);
        const f32 rootOffsetX = Get(flower, &Flower::rootOfsX, &Flower::ownRootOfsX);
        const u8 isWheatField = Get(flower, &Flower::isWheatField, &Flower::ownIsWheatField);

        // (the texture by its id, the first past the table; the game reads its points without a test for none)
        FoliagePoint points[4];
        {
            const ResourceRef<Tex> tex(
                flowerTextures.ppHandles[texture < flowerTextures.handleCount ? texture : 0u]);
            const Tex& texArray = *tex.Get();
            for (s32 k = 0; k < 4; k++) points[k] = PackPoint(Get(texArray, &Tex::unk60, &Tex::ownUnk60).At(k));
        }

        FoliageFlowerRecord& record = GetMemberArray<FoliageFlowerRecord>(flowerParam, 0)[i];
        record.texture = texture;
        record.width = width;
        record.height = height;
        record.shapeType = shapeType;
        record.rootOffsetY = rootOffsetY;
        record.rootOffsetX = rootOffsetX;
        record.isWheatField = isWheatField;
        for (s32 k = 0; k < 4; k++) record.points[k] = points[k];
    }
    PackTexRecords(flowerTextures, GetMemberArray<FoliageTexRecord>(flowerParam, 1));
    FlushCurrentCopy(flowerParam);
}

void VegetationManager::UpdateTexSetParams(u32 flags) {
    using TexSet = FoliageResTexSet;
    const bool readsNames = (flags & 1) != 0;
    // (the game's local, not set up: what a set does not write stays the set before's; zero before the first, as
    // the other packers' locals)
    FoliageTexSetRecord record{};
    for (u32 i = 0; i < TexSetCount; i++) {
        FoliageResHandle<TexSet>* const pHandle = i < static_cast<u32>(texSets.itemCount) ? texSets.ppItems[i] : nullptr;
        const ResourceRef<TexSet> ref(pHandle);
        const FoliageTexSetList* pList =
            ref.Get() != nullptr ? &Get(*ref.Get(), &TexSet::texList, &TexSet::ownTexList) : nullptr;
        if (pList != nullptr && pList->GetCount() != 0) {
            PackTexSet(setTextures, pHandle, *pList, readsNames, &record);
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

void VegetationManager::PackShootParams(u32 flags) {
    using Leaf = FoliageResShootLeaf;
    using Flower = FoliageResFlower;
    UpdateShootBranchParams(flags);
    UpdateShootLeafParams(flags);
    UpdateDefault4LeafParams(flags);
    UpdateDefault8LeafParams(flags);
    // The leaf slots' ranges, the first three elements of both leaf blocks' member 0: the first slot, the count of
    // the leaf parameters, the slot after the default four-leaf ones
    WriteElementWord(shootLeafParam, 0, shootLeafFirst);
    WriteElementWord(shootLeafDrawParam, 0, shootLeafFirst);
    WriteElementWord(shootLeafParam, 1, shootLeafCount);
    WriteElementWord(shootLeafDrawParam, 1, shootLeafCount);
    WriteElementWord(shootLeafParam, 2, shootLeafEnd);
    WriteElementWord(shootLeafDrawParam, 2, shootLeafEnd);
    FlushCurrentCopy(shootLeafParam);
    FlushCurrentCopy(shootLeafDrawParam);
    FlushCurrentCopy(shootTexParam);
    UpdateFlowerParams(flags);
    UpdateStoneParams(flags);
    UpdateMossParams(flags);
    UpdateTurfParams(flags);
    UpdateTexSetParams(flags);

    // The cut plants' kinds: a shoot leaf's and a flower's textures and values (the names of those whose texture is
    // missing read whatever the flags)
    if (static_cast<s32>(unitKindCount) > 0) {
        for (u32 i = 0; i < unitKindCount; i++) {
            FoliageResHandle<Leaf>* const pHandle = GetHandle(shootLeaves, static_cast<s32>(i));
            const ResourceRef<Leaf> ref(pHandle);
            FoliageUnitKind& kind = pUnitKinds[i < unitKindCount ? i : 0u];
            if (ref.Get() == nullptr) {
                kind.leafTexture = 0;
                kind.grassCutEffectEmitRate = 0.0f;
                continue;
            }
            const Leaf& leaf = *ref.Get();
            kind.leafTexture =
                FindTextureId(shootTextures, pHandle, Get(leaf, &Leaf::leafTexName, &Leaf::ownLeafTexName), true);
            kind.grassCutEffectEmitRate = Get(leaf, &Leaf::grassCutEffectEmitRate, &Leaf::ownGrassCutEffectEmitRate);
        }
    }
    if (static_cast<s32>(shootKindCount) > 0) {
        for (u32 i = 0; i < shootKindCount; i++) {
            FoliageResHandle<Flower>* const pHandle = GetHandle(flowers, static_cast<s32>(i));
            const ResourceRef<Flower> ref(pHandle);
            FoliageShootKind& kind = pShootKinds[i < shootKindCount ? i : 0u];
            if (ref.Get() == nullptr) {
                kind.texture = 0;
                kind.shapeType = 0;
                kind.width = 1.0f;
                kind.height = 1.0f;
                continue;
            }
            const Flower& flower = *ref.Get();
            kind.texture = FindTextureId(flowerTextures, pHandle,
                                         Get(flower, &Flower::flowerTexName, &Flower::ownFlowerTexName), true);
            kind.shapeType = Get(flower, &Flower::shapeType, &Flower::ownShapeType);
            kind.width = Get(flower, &Flower::flowerWidth, &Flower::ownFlowerWidth);
            kind.height = Get(flower, &Flower::flowerHeight, &Flower::ownFlowerHeight);
        }
    }
}

}  // namespace gsys
