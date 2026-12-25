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

namespace {

constexpr u32 ParamCountMax = 0x80;
constexpr u32 ShootLeafSlotCount = 0x120;
constexpr u32 TexSetCount = 0x40;
constexpr s32 TexSetTextureMax = 4;
constexpr u32 MossCount = 0x40;
constexpr s32 MossTextureMax = 4;
constexpr u32 TurfCount = 0x40;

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
            ReleaseStageResource(AsParamResource(m_pHandle), gsys::s_pReleaseQueue);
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
FoliageResHandle<ResShapeParamExtra>* FindShapeParam(const FoliageParamList<ResShapeParamExtra>& shapeParams,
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

FoliagePoint PackPoint(const nn::util::Float2& point) {
    return {nn::util::math::fma(point.x, 2.0f, -1.0f), point.y};
}

template <typename Record>
void PackShapeParam(const ResShapeParamExtra* pShape, Record* pOut) {
    if (pShape != nullptr) {
        pOut->boundingRadius = pShape->BoundingSphereRadius();
        pOut->boundingCenter = pShape->BoundingSphereCenter();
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

// A texture set of at least one texture: its first four textures' ids, weights (the largest 255) and colours (a
// turf's textures are of a class of their own)
template <typename T, typename Texture>
void PackTexSet(const FoliageTexTable& table, FoliageResHandle<T>* pHandle, const agl::utl::ParamObjGroup<Texture>& list, bool readsNames,
                FoliageTexSetRecord* pOut) {
    const u32 total = static_cast<u32>(list.GetCount());
    const u32 count = total > static_cast<u32>(TexSetTextureMax) ? static_cast<u32>(TexSetTextureMax) : total;
    pOut->count = count;

    u32 textures = 0;
    for (u32 i = 0; i < count; i++) {
        const char* pName = list.At(static_cast<s32>(i)).Tex();
        const s32 id = static_cast<s32>(FindTextureId(table, pHandle, pName, readsNames));
        textures |= static_cast<u32>(nn::util::Clamp(id, 0, 0xff)) << ((i & 3) * 8);
    }
    pOut->textures = textures;

    f32 weightSum = 0.0f;
    f32 weightMax = 0.0f;
    for (u32 i = 0; i < count; i++) {
        const f32 weight = list.At(static_cast<s32>(i)).Weight();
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
            const f32 weight = list.At(static_cast<s32>(i)).Weight();
            weights |= PackWeight(weight * (255.0f * weightInverse)) << ((i & 3) * 8);
        }
        pOut->weights = weights;
    }

    for (u32 i = 0; i < count; i++) {
        const nn::util::Float4& color = list.At(static_cast<s32>(i)).ColorScale();
        pOut->colors[i] = {color.w * color.x, color.w * color.y, color.w * color.z, 0.0f};
    }
}

// A flag byte's bit set to a parameter's byte, as the game does (the byte shifted in unmasked)
void SetFlagBit(u8& flags, u32 bit, u8 value) {
    flags = static_cast<u8>((flags & ~(1u << bit)) | static_cast<u32>(value) << bit);
}

// A modulation colour's record when its enable is 1: the colour squared, its alpha, the bias and range, the inverse of
// twice the gradient (at least 0.001), the AlbExtractReverse in the draw record's flags at bit; else only the alpha 0
void PackModColor(u8 enable, const ResModColor* pColor, FoliageModColorRecord* pOut, u8* pFlags, u32 bit) {
    if (enable != 1) {
        pOut->alpha = 0.0f;
        return;
    }
    const nn::util::Float4& color = pColor->Color();
    pOut->color = {color.x * color.x, color.y * color.y, color.z * color.z};
    pOut->alpha = color.w;
    pOut->albExtractBias = pColor->AlbExtractBias();
    SetFlagBit(*pFlags, bit, pColor->AlbExtractReverse());
    pOut->ageRange = pColor->AgeRange();
    const f32 grad = pColor->AgeGrad() + pColor->AgeGrad();
    pOut->ageGradInverse = 1.0f / (0.001f <= grad ? grad : 0.001f);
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
void UpdateDefaultLeaves(VegetationManager& manager, u32 flags, u32 first, const FoliageResList<ResShootLeafUndergrowth>& list,
                         s32 max) {
    using Default = ResShootLeafUndergrowth;
    using Leaf = ResShootLeaf;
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
            const char* pName = values.ShootLeaf();
            FoliageResHandle<Leaf>* pLeaf =
                pName[0] != '\0' ? GetHandle(manager.shootLeaves, manager.shootLeaves.ids.LookupByPath(pName)) : nullptr;
            const ResourceRef<Leaf> leaf(pLeaf);
            FoliageResHandle<ResShapeParamExtra>* pShape = nullptr;
            manager.RegisterShootLeaf(flags & 1, &record, &drawRecord, &pLeaf, &pShape);
            record.defaultLeafNumBone = PackLeafCount(values.NumBone(), max);
            record.defaultLeafNumLeaf = PackLeafCount(values.NumLeaf(), max);
            record.defaultLeafNumFlower = PackLeafCount(values.NumFlower(), max);
            record.defaultLeafScaleMin = PackUnit(values.ScaleMin() * 0.5f);
            record.defaultLeafScaleMax = PackUnit(values.ScaleMax() * 0.5f);
        }
        GetMemberArray<FoliageShootLeafRecord>(manager.shootLeafParam, 1)[slot] = record;
        GetMemberArray<FoliageShootLeafDrawRecord>(manager.shootLeafDrawParam, 1)[slot] = drawRecord;
    }
}

}  // namespace

void PackFoliageTexRecord(const FoliageTexTable& table, FoliageTexRecord* pOut, u32 index) {
    using Tex = ResTexName;
    const ResourceRef<Tex> ref(table.ppHandles[index < table.handleCount ? index : 0u]);
    if (ref.Get() == nullptr) {
        pOut->averageColor = {1.0f, 1.0f, 1.0f};
        std::memset(&pOut->reserved0c, 0, sizeof(FoliageTexRecord) - NN_OFFSETOF(FoliageTexRecord, reserved0c));
        return;
    }
    const Tex& tex = *ref.Get();
    const nn::util::Float4& average = tex.AverageColor();
    pOut->averageColor = {average.x, average.y, average.z};
    pOut->reserved0c = 0.0f;
    for (s32 k = 0; k < 4; k++) pOut->poly2[k] = PackPoint(tex.Poly2().At(k));
    for (s32 k = 0; k < 3; k++) pOut->poly1[k] = PackPoint(tex.Poly1().At(k));
    std::memset(pOut->reserved48, 0, sizeof(pOut->reserved48));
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
    using Branch = ResShootBranch;
    using Leaf = ResShootLeaf;
    // Flag 0: the name of a branch that misses its node tree, leaf or texture is read (and not used)
    const bool readsNames = (flags & 1) != 0;
    for (u32 i = 0; i < nn::util::Min(shootBranches.ids.used, ParamCountMax); i++) {
        FoliageResHandle<Branch>* const pHandle = GetHandle(shootBranches, static_cast<s32>(i));
        const ResourceRef<Branch> ref(pHandle);
        if (ref.Get() == nullptr) continue;
        const Branch& branch = *ref.Get();
        const ResourceRef<ResShapeParamExtra> shape(FindShapeParam(branchShapeParams, shootBranches, i));

        const char* pNodeTree = branch.ResNodeTree();
        if (pNodeTree[0] == '\0' && readsNames) ReadResourceName(pHandle);
        const s32 nodeTree = branchNodeTrees.ids.LookupByPath(pNodeTree);
        const FoliageNames& leafNames = branch.ShootLeafList();
        if (leafNames.GetCount() < 1 && readsNames) ReadResourceName(pHandle);
        const s32 leafId =
            leafNames.GetCount() >= 1 ? nn::util::Max(shootLeaves.ids.LookupByPath(leafNames.At(0)), 0) : 0;
        const ResourceRef<Leaf> leaf(GetHandle(shootLeaves, leafId));

        FoliageShootBranchRecord& record = GetMemberArray<FoliageShootBranchRecord>(shootBranchParam, 0)[i];
        record.nodeTree = static_cast<u16>(nn::util::Max(nodeTree, 0));
        record.shootLeaf = static_cast<u16>(leafId);
        record.boneTexture = static_cast<u8>(FindTextureId(
            shootTextures, pHandle, branch.BoneTexName(), readsNames));

        const auto flag = [](u8 value, u32 bit) { return static_cast<u8>(value << bit); };
        u8 flags = flag(branch.ShootLeaf_CorrectOrient(), 0);
        flags |= flag(branch.EnableImpostor(), 1);
        flags |= flag(branch.IsNotGrounded(), 2);
        flags |= flag(branch.ExtendBounding(), 3);
        if (leaf.Get() != nullptr && leaf.Get()->ExtendShadow() == 1) flags |= 1u << 4;
        flags |= flag(branch.Frost(), 5);
        flags |= flag(branch.IsDekuTree2(), 6);
        flags |= flag(branch.DisableTrunkExtend(), 7);
        record.flags = flags;

        const f32 boneWidthScale = branch.BoneWidthScale();
        record.rootSizeScale = PackUnit(branch.RootSizeScale() * 0.25f);
        record.sizeScale = PackUnit(branch.SizeScale() * 0.25f);
        record.boneLengthScale = PackUnit(branch.BoneLengthScale() * 0.25f);
        record.boneWidthScale = PackUnit(boneWidthScale * 10.0f);
        record.boneBendScale = PackSigned(branch.BoneBendScale());
        record.boneWindScale = PackUnit(branch.BoneWindScale() * 0.25f);
        record.boneThinningLen = PackUnit(branch.BoneThinningLen() * 0.25f);
        record.boneThinningRange =
            PackUnit(branch.BoneThinningRange() * 0.25f);
        record.boneThinningRate = PackUnit(branch.BoneThinningRate());
        record.boneWidthLeafClamp =
            PackUnit(branch.BoneWidthLeafClamp() / boneWidthScale);
        record.boneTransRate = PackTransRate(branch.BoneTransRate());
        PackShapeParam(shape.Get(), &record);

        const u32 behaviour = branch.EnableGrassCut() |
                              branch.DisableDepthShadow() << 1;
        WriteElementWord(behaviourLowTree, i, behaviour);
    }
    FlushCurrentCopy(behaviourLowTree);
}

void VegetationManager::RegisterShootLeaf(u32 flags, FoliageShootLeafRecord* pRecord, FoliageShootLeafDrawRecord* pDraw,
                                          FoliageResHandle<ResShootLeaf>* const* ppLeaf,
                                          FoliageResHandle<ResShapeParamExtra>* const* ppShape) {
    using Leaf = ResShootLeaf;
    FoliageResHandle<Leaf>* const pHandle = *ppLeaf;
    if (pHandle == nullptr || pHandle->pResource == nullptr) {
        if (pHandle != nullptr) ReadResourceName(pHandle);
        pRecord->nodeTree = 0;
        pDraw->boneTexture = 0;
        pDraw->leafTexture = 0;
        pRecord->flower = 0;
        pRecord->rootSizeScale = 0;
        return;
    }
    const Leaf& leaf = *pHandle->pResource;
    // Flag 0: the name of a leaf that misses its node tree or a texture is read (and not used)
    const bool readsNames = (flags & 1) != 0;

    u16 nodeTree = 0;
    const char* pNodeTree = leaf.ResNodeTree();
    if (pNodeTree[0] == '\0') {
        if (readsNames) ReadResourceName(pHandle);
    } else {
        nodeTree = static_cast<u16>(nn::util::Max(leafNodeTrees.ids.LookupByPath(pNodeTree), 0));
    }
    u8 flower = 0xff;
    const char* pFlower = leaf.Flower();
    if (pFlower[0] != '\0') {
        const s32 id = flowers.ids.LookupByPath(pFlower);
        flower = id < 0 ? 0xff : static_cast<u8>(id);
    }
    const u8 leafTexture =
        static_cast<u8>(FindTextureId(shootTextures, pHandle, leaf.LeafTexName(), readsNames));
    const u8 boneTexture =
        static_cast<u8>(FindTextureId(shootTextures, pHandle, leaf.BoneTexName(), readsNames));
    pRecord->nodeTree = nodeTree;
    pDraw->boneTexture = boneTexture;
    pDraw->leafTexture = leafTexture;
    pRecord->flags02 = 0;
    pRecord->flower = flower;
    pRecord->flowerScale = PackUnit(leaf.FlowerScale() * 0.25f);
    pRecord->flowerWind = leaf.FlowerWind();

    pRecord->flags02 = static_cast<u8>((pRecord->flags02 & ~1u) + (leaf.WindType() > 0 ? 1u : 0u));
    SetFlagBit(pRecord->flags02, 6, leaf.EnableImpostor());
    SetFlagBit(pRecord->flags02, 1, leaf.IsNotGrounded());
    SetFlagBit(pRecord->flags02, 7, leaf.IsLeafBlade());
    SetFlagBit(pRecord->flags02, 5, leaf.Frost());
    SetFlagBit(pRecord->flags02, 3, leaf.IgnoreVfocForShadow());
    SetFlagBit(pRecord->flags02, 4, leaf.ExtendBounding());
    SetFlagBit(pRecord->flags03, 0, leaf.IsDekuTree());
    SetFlagBit(pRecord->flags02, 2, leaf.IsDekuTree2());
    SetFlagBit(pRecord->flags03, 1, leaf.IsWheatField());
    SetFlagBit(pRecord->flags03, 2, leaf.LeafDangleNormalize());
    SetFlagBit(pRecord->flags03, 3, leaf.DisableStalk());
    SetFlagBit(pRecord->flags03, 4, leaf.OnWall());
    SetFlagBit(pRecord->flags03, 5, leaf.ExtendDrawDist());
    SetFlagBit(pRecord->flags03, 6, leaf.MaybeUnderwater());
    SetFlagBit(pRecord->flags03, 7, leaf.ExtendShadow());
    SetFlagBit(pRecord->flags09, 0, leaf.JabuJabu());
    SetFlagBit(pRecord->flags09, 1, leaf.FlipUpsideDown());
    SetFlagBit(pRecord->flags09, 2, leaf.LeafWaterPlane());
    SetFlagBit(pRecord->flags09, 3, leaf.ImpostorBend());
    SetFlagBit(pRecord->flags09, 4, leaf.IgnoreCamera());
    SetFlagBit(pRecord->flags09, 5, leaf.GrassCutBoost());
    SetFlagBit(pDraw->flags, 4, leaf.IsDekuTree());
    SetFlagBit(pDraw->flags, 5, leaf.IsDekuTree2());

    pRecord->rootSizeScale = PackUnit(leaf.RootSizeScale() * 0.25f);
    pRecord->minGrowth = PackUnit(leaf.MinGrowth());
    pRecord->maxWither = PackUnit(leaf.MaxWither());
    pRecord->boneLengthScale = PackUnit(leaf.BoneLengthScale());
    pRecord->boneWidthScale = PackUnit(leaf.BoneWidthScale() * 10.0f);
    pRecord->boneWidthLeafClamp =
        PackUnit(leaf.BoneWidthLeafClamp() / leaf.BoneWidthScale());
    pRecord->boneBendScale = PackSigned(leaf.BoneBendScale());
    pRecord->boneWindScale = PackUnit(leaf.BoneWindScale() * 0.25f);
    pRecord->boneLieScale = PackUnit(leaf.BoneLieScale() * 0.5f);
    const nn::util::Float3& rootOffset = leaf.LeafRootOfsV3();
    pRecord->leafRootOffset = rootOffset;
    pDraw->leafRootOffset = rootOffset;
    pRecord->leafSizeScale = PackUnit(leaf.LeafSizeScale() * 0.5f);
    pRecord->leafWidth = PackUnit(leaf.LeafSizeScale() * 0.5f * leaf.LeafAspect());
    pDraw->leafFeature = PackUnit(leaf.LeafFeature());
    pRecord->leafDangleScale = PackSigned(leaf.LeafDangleScale());
    pDraw->leafDangleScale = PackSigned(leaf.LeafDangleScale());
    pRecord->leafWindScale = PackUnit(leaf.LeafWindScale() * 0.25f);
    pRecord->boneThinningLen = PackUnit(leaf.BoneThinningLen() * 0.25f);
    pRecord->boneThinningRange = PackUnit(leaf.BoneThinningRange() * 0.25f);
    pRecord->boneThinningRate = PackUnit(leaf.BoneThinningRate());
    pDraw->boneTransRate = PackTransRate(leaf.BoneTransRate());

    const u8 boneModColorEnable = leaf.BoneModColorEnable();
    PackModColor(boneModColorEnable, boneModColorEnable == 1 ? leaf.BoneModColor() : nullptr,
                 &pDraw->boneModColor, &pDraw->flags, 0);
    const u8 boneWitherColorEnable = leaf.BoneWitherColorEnable();
    PackModColor(boneWitherColorEnable, boneWitherColorEnable == 1 ? leaf.BoneWitherColor() : nullptr,
                 &pDraw->boneWitherColor, &pDraw->flags, 1);
    pRecord->leafAgeRandRange = PackUnit(leaf.LeafAgeRandRange());
    const u8 leafModColorEnable = leaf.LeafModColorEnable();
    PackModColor(leafModColorEnable, leafModColorEnable == 1 ? leaf.LeafModColor() : nullptr,
                 &pDraw->leafModColor, &pDraw->flags, 2);
    const u8 leafWitherColorEnable = leaf.LeafWitherColorEnable();
    PackModColor(leafWitherColorEnable, leafWitherColorEnable == 1 ? leaf.LeafWitherColor() : nullptr,
                 &pDraw->leafWitherColor, &pDraw->flags, 3);

    FoliageResHandle<ResShapeParamExtra>* const pShape = *ppShape;
    PackShapeParam(pShape != nullptr ? pShape->pResource : nullptr, pRecord);
    pRecord->impostorShadowOfs = PackUnit(leaf.ImpostorShadowOfs());
    pRecord->impostorWindDetail = PackUnit(leaf.ImpostorWindDetail());
    pRecord->grassCutEffectEmitRate = PackUnit(leaf.GrassCutEffectEmitRate());
}

void VegetationManager::UpdateShootLeafParams(u32 flags) {
    using Leaf = ResShootLeaf;
    using Shape = ResShapeParamExtra;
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

        const u32 grassCut = leaf.EnableGrassCut();
        const u32 noDepthShadow = leaf.DisableDepthShadow();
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
    using Flower = ResFlower;
    using Tex = ResTexName;
    const bool readsNames = (flags & 1) != 0;
    for (u32 i = 0; i < nn::util::Min(flowers.ids.used, ParamCountMax); i++) {
        FoliageResHandle<Flower>* const pHandle = GetHandle(flowers, static_cast<s32>(i));
        const ResourceRef<Flower> ref(pHandle);
        if (ref.Get() == nullptr) continue;
        const Flower& flower = *ref.Get();
        const u32 texture = FindTextureId(flowerTextures, pHandle,
                                          flower.FlowerTexName(), readsNames);
        const f32 width = flower.FlowerWidth();
        const f32 height = flower.FlowerHeight();
        const s32 shapeType = flower.ShapeType();
        const f32 rootOffsetY = flower.RootOfsY();
        const f32 rootOffsetX = flower.RootOfsX();
        const u8 isWheatField = flower.IsWheatField();

        // (the texture by its id, the first past the table; the game reads its points without a test for none)
        FoliagePoint points[4];
        {
            const ResourceRef<Tex> tex(
                flowerTextures.ppHandles[texture < flowerTextures.handleCount ? texture : 0u]);
            const Tex& texArray = *tex.Get();
            for (s32 k = 0; k < 4; k++) points[k] = PackPoint(texArray.Poly2().At(k));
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
    using TexSet = ResForest;
    const bool readsNames = (flags & 1) != 0;
    // (the game's local, not set up: what a set does not write stays the set before's; zero before the first, as
    // the other packers' locals)
    FoliageTexSetRecord record{};
    for (u32 i = 0; i < TexSetCount; i++) {
        FoliageResHandle<TexSet>* const pHandle = i < static_cast<u32>(texSets.itemCount) ? texSets.ppItems[i] : nullptr;
        const ResourceRef<TexSet> ref(pHandle);
        const auto* pList =
            ref.Get() != nullptr ? &ref.Get()->TexList() : nullptr;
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

void VegetationManager::UpdateStoneParams(u32 flags) {
    using Stone = ResStone;
    const bool readsNames = (flags & 1) != 0;
    // (the game's register for the metalness, not set up: a stone without its parameters keeps the stone before's; zero
    // before the first)
    f32 metalness = 0.0f;
    for (u32 i = 0; i < static_cast<u32>(stones.itemCount); i++) {
        FoliageResHandle<Stone>* const pHandle = stones.ppItems[i];
        const ResourceRef<Stone> ref(pHandle);
        // (the record's words +0x08 and +0x0c are left as they were)
        FoliageStoneRecord& record = GetMemberArray<FoliageStoneRecord>(stoneParam, 0)[i];
        if (ref.Get() != nullptr) {
            const Stone& stone = *ref.Get();
            record.texture = FindTextureId(stoneTextures, pHandle, stone.StoneTexName(), readsNames);
            record.vtxTransRange = stone.VtxTransRange();
            record.heightRate = stone.HeightRate();
            record.heightRateRange = stone.HeightRateRange();
            record.widthRate = stone.WidthRate();
            record.widthRateRange = stone.WidthRateRange();
            record.colorScale = stone.ColorScale();
            record.colorDiffPlus = stone.ColorDiffPlus();
            record.colorDiffMinus = stone.ColorDiffMinus();
            record.rghScale = stone.RghScale();
            const nn::util::Float4& adjust = stone.ColorAdjust();
            record.colorAdjust = {adjust.x, adjust.y, adjust.z};
            metalness = stone.Metalness();
        } else {
            record.texture = 0;
            record.vtxTransRange = 0.0f;
            record.heightRate = 1.0f;
            record.heightRateRange = 0.0f;
            record.widthRate = 1.0f;
            record.widthRateRange = 0.0f;
            record.colorScale = 1.0f;
            record.colorDiffPlus = 0.0f;
            record.colorDiffMinus = 0.0f;
            record.rghScale = 1.0f;
            record.colorAdjust = {1.0f, 1.0f, 1.0f};
        }
        record.metalness = metalness;
    }
    FlushCurrentCopy(stoneParam);
}

void VegetationManager::UpdateMossParams(u32 flags) {
    using Moss = ResMoss;
    const bool readsNames = (flags & 1) != 0;
    for (u32 i = 0; i < MossCount; i++) {
        FoliageResHandle<Moss>* const pHandle = i < static_cast<u32>(mosses.itemCount) ? mosses.ppItems[i] : nullptr;
        const ResourceRef<Moss> ref(pHandle);
        u32 mossFlags = 0;
        u32 count = 0;
        u32 textures = 0;
        if (ref.Get() != nullptr) {
            const Moss& moss = *ref.Get();
            const FoliageNames& names = moss.MossTexNameList();
            // (the bytes shifted in unmasked, as the game does)
            mossFlags = static_cast<u32>(moss.DisableWind()) |
                        static_cast<u32>(moss.DisableGatherContact()) << 1 |
                        static_cast<u32>(moss.DisableDuplicate()) << 2;
            const u32 total = static_cast<u32>(names.GetCount());
            count = nn::util::Min(total, static_cast<u32>(MossTextureMax));
            for (u32 k = 0; k < count; k++) {
                textures |= FindTextureId(mossTextures, pHandle, names.At(static_cast<s32>(k)), readsNames) << ((k & 3) * 8);
            }
        }
        FoliageMossRecord& record = GetMemberArray<FoliageMossRecord>(mossParam, 0)[i];
        record.flags = static_cast<FoliageMossFlag>(mossFlags);
        record.count = count;
        record.textures = textures;
    }
    PackTexRecords(mossTextures, GetMemberArray<FoliageTexRecord>(mossParam, 1));
    FlushCurrentCopy(mossParam);
}

void VegetationManager::UpdateTurfParams(u32 flags) {
    using Turf = ResTurf;
    const bool readsNames = (flags & 1) != 0;
    // (the game's local, not set up, as the texture sets' packer's)
    FoliageTexSetRecord record{};
    for (u32 i = 0; i < TurfCount; i++) {
        FoliageResHandle<Turf>* const pHandle = i < static_cast<u32>(turfs.itemCount) ? turfs.ppItems[i] : nullptr;
        const ResourceRef<Turf> ref(pHandle);
        const auto* pList = ref.Get() != nullptr ? &ref.Get()->TexList() : nullptr;
        if (pList != nullptr && pList->GetCount() != 0) {
            PackTexSet(turfTextures, pHandle, *pList, readsNames, &record);
        } else {
            record.count = 1;
            record.textures = 0;
            record.weights = 0xff;
            record.colors[0] = {1.0f, 1.0f, 1.0f, 0.0f};
        }
        GetMemberArray<FoliageTexSetRecord>(turfParam, 0)[i] = record;
    }
    FlushCurrentCopy(turfParam);
}

void VegetationManager::FillLeafSlots() {
    using Branch = ResShootBranch;
    using Leaf = ResShootLeaf;
    for (s32 i = 0; i < leafSlots.count; i++) {
        FoliageLeafSlot& slot = leafSlots.pSlots[i];
        slot.soundType = 0;
        slot.noDrop = 0;
        slot.hasLeaf = 0;
        const ResourceRef<Leaf> leaf(GetHandle(shootLeaves, i));
        if (leaf.Get() == nullptr) continue;
        slot.soundType = leaf.Get()->SoundType();
        slot.hasLeaf = 1;
        slot.noDrop = leaf.Get()->NoDrop();
    }
    for (s32 i = 0; i < branchSlots.count; i++) {
        FoliageLeafSlot& slot = branchSlots.pSlots[i];
        slot.soundType = 0;
        slot.noDrop = 0;
        slot.hasLeaf = 0;
        // The slot of the branch's first leaf by its name (an empty list: the slot stays clear); a branch without its
        // parameters takes the leaf slot of its own index, as the game does
        const ResourceRef<Branch> branch(GetHandle(shootBranches, i));
        s32 leaf = i;
        if (branch.Get() != nullptr) {
            const FoliageNames& leafNames = branch.Get()->ShootLeafList();
            if (leafNames.GetCount() == 0) continue;
            leaf = shootLeaves.ids.LookupByPath(leafNames.At(0));
        }
        if (leaf >= 0 && leaf < leafSlots.count) {
            const FoliageLeafSlot& leafSlot = leafSlots.pSlots[leaf];
            slot.soundType = leafSlot.soundType;
            slot.noDrop = leafSlot.noDrop;
            slot.hasLeaf = leafSlot.hasLeaf;
        }
    }
}

void VegetationManager::PackShootParams(u32 flags) {
    using Leaf = ResShootLeaf;
    using Flower = ResFlower;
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
                FindTextureId(shootTextures, pHandle, leaf.LeafTexName(), true);
            kind.grassCutEffectEmitRate = leaf.GrassCutEffectEmitRate();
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
                                         flower.FlowerTexName(), true);
            kind.shapeType = flower.ShapeType();
            kind.width = flower.FlowerWidth();
            kind.height = flower.FlowerHeight();
        }
    }
}

}  // namespace gsys
