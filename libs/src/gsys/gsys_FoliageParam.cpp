// The packing of the foliage parameter resources into the GPU blocks (vegetation_shootbranch_params,
// vegetation_undergrowth_leaf_params, vegetation_default4leaf_params, vegetation_default8leaf_params; the flower and
// texture set packers f_80caf250, vegetation_tex_param_block_pack are not connected)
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

const agl::utl::ParameterTypeId FoliageResModColor::TypeId{};
const agl::utl::ParameterTypeId FoliageResShapeParamEx::TypeId{};
const agl::utl::ParameterTypeId FoliageResShootBranch::TypeId{&s_pFoliageShootBranchType, engine::pParamTypeVtable};
const agl::utl::ParameterTypeId FoliageResShootLeaf::TypeId{&s_pFoliageShootLeafType, engine::pParamTypeVtable};
const agl::utl::ParameterTypeId FoliageResDefaultLeaf::TypeId{&s_pFoliageDefaultLeafType, engine::pParamTypeVtable};
const agl::utl::ParameterTypeId FoliageResFlower::TypeId{&s_pFoliageFlowerType, engine::pParamTypeVtable};
const agl::utl::ParameterTypeId FoliageResTexture::TypeId{};
const agl::utl::ParameterTypeId FoliageResTexSet::TypeId{};
const agl::utl::ParameterTypeId FoliageResTexArray::TypeId{};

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
    return {point.x * 2.0f - 1.0f, point.y};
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
        WriteBehaviour(behaviourOrnament, i, grassCut | noDepthShadow << 1);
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
