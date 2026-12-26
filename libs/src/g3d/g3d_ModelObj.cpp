#include "nn/g3d/g3d_ModelObj.h"

#include <algorithm>
#include <cstring>
#include <new>

#include "gsys/gsys_ShapeCull.h"
#include "nn/util/util_BitArray.h"
#include "nn/util/util_BitUtil.h"
#include "nn/util/util_Matrix.h"

namespace nn::g3d {

namespace {

constexpr usize ShapeMemoryAlignment = 0x10;
constexpr usize MaterialMemoryAlignment = 8;

usize CalculateBitArraySize(u32 bitCount) {
    return nn::util::DivideUp(usize(bitCount), nn::util::BitArray::BitsPerWord) * sizeof(u32);
}

SkeletonObj::InitializeArgument MakeSkeletonArgument(const ModelObj::InitializeArgument& arg) {
    SkeletonObj::InitializeArgument skeleton;
    skeleton.pRes = arg.pRes->pSkeleton;
    skeleton.copyCount = arg.skeletonCopyCount;
    skeleton.CalculateMemorySize();
    return skeleton;
}

bool IsBillboard(const ResModel& res, const ResShape& shape) {
    return res.pSkeleton->pBones[shape.boneIndex].GetBillboardMode() != BillboardMode_None;
}

/// A shape on a bone that faces the camera has a block per view
ShapeObj::InitializeArgument MakeShapeArgument(const ModelObj::InitializeArgument& arg, u32 index) {
    ShapeObj::InitializeArgument shape;
    shape.pRes = &arg.pRes->pShapeArray[index];
    shape.copyCount = arg.shapeCopyCount;
    shape.viewCount = arg.viewCount;
    shape.viewDependent = IsBillboard(*arg.pRes, *shape.pRes);
    shape.bounding = arg.bounding;
    shape.userAreaSize = arg.userAreaSize;
    shape.CalculateMemorySize();
    return shape;
}

MaterialObj::InitializeArgument MakeMaterialArgument(const ModelObj::InitializeArgument& arg, u32 index) {
    MaterialObj::InitializeArgument material;
    material.pRes = &arg.pRes->pMaterialArray[index];
    material.copyCount = arg.materialCopyCount;
    material.CalculateMemorySize();
    return material;
}

/// Sets the bit; true when that changed it
bool SetVisible(u32* pBits, u32 index, bool visible) {
    nn::util::BitArray bits(pBits, index + 1);
    const bool changed = bits.Test(index) != visible;
    if (visible) {
        bits.Set(index);
    } else {
        bits.Reset(index);
    }
    return changed;
}

}  // namespace

void ModelObj::InitializeArgument::SetLodCountMaxFromShapes() {
    lodCountMax = 1;
    for (u32 i = 0; i < pRes->shapeCount; ++i) {
        if (lodCountMax <= pRes->pShapeArray[i].meshCount) lodCountMax = pRes->pShapeArray[i].meshCount;
    }
}

void ModelObj::InitializeArgument::CalculateMemorySize() {
    usize skeletonSize = 0;
    if (pSkeleton == nullptr) {
        skeletonSize = nn::util::AlignUp(MakeSkeletonArgument(*this).layout.size, 0x10);
    }
    usize shapeSize = 0;
    for (u32 i = 0; i < pRes->shapeCount; ++i) {
        shapeSize += nn::util::AlignUp(MakeShapeArgument(*this, i).layout.size, ShapeMemoryAlignment);
    }
    usize materialSize = 0;
    for (u32 i = 0; i < pRes->materialCount; ++i) {
        materialSize += nn::util::AlignUp(MakeMaterialArgument(*this, i).layout.size, MaterialMemoryAlignment);
    }

    skeletonMemory.SetSize(skeletonSize, 0x10);
    shapeMemory.SetSize(shapeSize, ShapeMemoryAlignment);
    materialMemory.SetSize(materialSize, MaterialMemoryAlignment);
    skeletonObj.SetSize(sizeof(SkeletonObj), 8);
    shapeObjs.SetSize(sizeof(ShapeObj) * pRes->shapeCount, 8);
    materialObjs.SetSize(sizeof(MaterialObj) * pRes->materialCount, 8);
    boneVisibility.SetSize(CalculateBitArraySize(pRes->pSkeleton->boneCount), 8);
    materialVisibility.SetSize(CalculateBitArraySize(pRes->materialCount), 8);
    boundingSphere.SetSize(bounding ? sizeof(gsys::ShapeSphere) : 0, 0x10);
    materialPointerArray.SetSize(materialPointers ? sizeof(MaterialObj*) * pRes->materialCount : 0, 8);

    layout.Reset();
    layout.Append(skeletonMemory);
    layout.Append(shapeMemory);
    layout.Append(materialMemory);
    layout.Append(skeletonObj);
    layout.Append(shapeObjs);
    layout.Append(materialObjs);
    layout.Append(boneVisibility);
    layout.Append(materialVisibility);
    layout.Append(boundingSphere);
    layout.Append(materialPointerArray);
}

bool ModelObj::Initialize(const InitializeArgument& arg, void* pMemory, usize memorySize) {
    if (!arg.layout.Fits(memorySize)) return false;

    m_pRes = arg.pRes;
    m_pBoneVisibility = arg.boneVisibility.Get<u32>(pMemory);
    m_pMaterialVisibility = arg.materialVisibility.Get<u32>(pMemory);
    m_ViewCount = static_cast<u8>(arg.viewCount);
    m_BlockBufferValid = 0;
    m_ShapeCount = arg.pRes->shapeCount;
    m_MaterialCount = arg.pRes->materialCount;
    m_pShapeArray = arg.shapeObjs.Get<ShapeObj>(pMemory);
    m_pMaterialArray = arg.materialObjs.Get<MaterialObj>(pMemory);
    m_ppMaterialArray = arg.materialPointerArray.Get<MaterialObj*>(pMemory);
    m_pBounding = arg.boundingSphere.Get<gsys::ShapeSphere>(pMemory);
    m_pUserArea = nullptr;
    m_pMemory = pMemory;
    m_pMemoryPool = nullptr;
    m_MemoryPoolOffset = 0;
    m_LodCountMax = arg.lodCountMax;

    if (arg.pSkeleton != nullptr) {
        m_pSkeleton = arg.pSkeleton;
    } else {
        const SkeletonObj::InitializeArgument skeleton = MakeSkeletonArgument(arg);
        m_pSkeleton = new (arg.skeletonObj.Get<SkeletonObj>(pMemory)) SkeletonObj;
        m_pSkeleton->Initialize(skeleton, arg.skeletonMemory.Get<void>(pMemory), skeleton.layout.size);
    }
    InitializeShapes(arg, pMemory);
    InitializeMaterials(arg, pMemory);
    ClearBoneVisibility();
    ClearMaterialVisibility();
    if (m_pBounding != nullptr) new (m_pBounding) gsys::ShapeSphere;
    return true;
}

usize ModelObj::CalculateBlockBufferSize(const nn::gfx::Device* pDevice) const {
    usize size = 0;
    if (m_pSkeleton != nullptr && !m_pSkeleton->HasBlocks()) size = m_pSkeleton->CalculateBlockBufferSize(pDevice);
    for (u32 i = 0; i < m_ShapeCount; ++i) {
        const ShapeObj& shape = m_pShapeArray[i];
        if (shape.HasBlocks()) continue;
        size = nn::util::AlignUp(size, shape.GetBlockBufferAlignment(pDevice)) + shape.CalculateBlockBufferSize(pDevice);
    }
    for (u32 i = 0; i < m_MaterialCount; ++i) {
        const MaterialObj& material = m_pMaterialArray[i];
        if (material.HasBlocks()) continue;
        size = nn::util::AlignUp(size, material.GetBlockBufferAlignment(pDevice)) + material.CalculateBlockBufferSize(pDevice);
    }
    return size;
}

usize ModelObj::GetBlockBufferAlignment(const nn::gfx::Device* pDevice) const {
    usize alignment = 1;
    if (m_pSkeleton != nullptr && !m_pSkeleton->HasBlocks()) {
        alignment = std::max(m_pSkeleton->GetBlockBufferAlignment(pDevice), usize(1));
    }
    for (u32 i = 0; i < m_ShapeCount; ++i) {
        const ShapeObj& shape = m_pShapeArray[i];
        if (!shape.HasBlocks()) alignment = std::max(alignment, shape.GetBlockBufferAlignment(pDevice));
    }
    for (u32 i = 0; i < m_MaterialCount; ++i) {
        const MaterialObj& material = m_pMaterialArray[i];
        if (!material.HasBlocks()) alignment = std::max(alignment, material.GetBlockBufferAlignment(pDevice));
    }
    return alignment;
}

bool ModelObj::SetupBlockBuffer(const nn::gfx::Device* pDevice, nn::gfx::MemoryPool* pPool, s64 offset, usize memorySize) {
    if (CalculateBlockBufferSize(pDevice) > memorySize) return false;
    m_pMemoryPool = pPool;
    m_MemoryPoolOffset = static_cast<u64>(offset);
    bool made = true;
    usize end = 0;   // (from the offset)
    if (m_pSkeleton != nullptr && !m_pSkeleton->HasBlocks()) {
        end = m_pSkeleton->CalculateBlockBufferSize(pDevice);
        made = m_pSkeleton->SetupBlockBuffer(pDevice, pPool, offset, end);
    }
    for (u32 i = 0; i < m_ShapeCount; ++i) {
        ShapeObj& shape = m_pShapeArray[i];
        if (shape.HasBlocks()) continue;
        const usize place = nn::util::AlignUp(end, shape.GetBlockBufferAlignment(pDevice));
        const usize size = shape.CalculateBlockBufferSize(pDevice);
        made = shape.SetupBlockBuffer(pDevice, pPool, static_cast<s64>(place) + offset, size) && made;
        end = place + size;
    }
    for (u32 i = 0; i < m_MaterialCount; ++i) {
        MaterialObj& material = m_pMaterialArray[i];
        if (material.HasBlocks()) continue;
        const usize place = nn::util::AlignUp(end, material.GetBlockBufferAlignment(pDevice));
        const usize size = material.CalculateBlockBufferSize(pDevice);
        made = material.SetupBlockBuffer(pDevice, pPool, static_cast<s64>(place) + offset, size) && made;
        end = place + size;
    }
    if (!made) return false;
    m_BlockBufferValid = 1;
    return true;
}

void ModelObj::InitializeShapes(const InitializeArgument& arg, void* pMemory) {
    u8* pShapeMemory = arg.shapeMemory.Get<u8>(pMemory);
    m_ViewDependent = 0;
    for (u32 i = 0; i < m_ShapeCount; ++i) {
        const ShapeObj::InitializeArgument shape = MakeShapeArgument(arg, i);
        if (shape.viewDependent) m_ViewDependent = 1;
        const usize size = nn::util::AlignUp(shape.layout.size, ShapeMemoryAlignment);
        ShapeObj* pShape = new (&m_pShapeArray[i]) ShapeObj;
        pShape->Initialize(shape, pShapeMemory, size);
        pShapeMemory += size;
    }
}

void ModelObj::InitializeMaterials(const InitializeArgument& arg, void* pMemory) {
    u8* pMaterialMemory = arg.materialMemory.Get<u8>(pMemory);
    for (u32 i = 0; i < m_MaterialCount; ++i) {
        const MaterialObj::InitializeArgument material = MakeMaterialArgument(arg, i);
        const usize size = nn::util::AlignUp(material.layout.size, MaterialMemoryAlignment);
        MaterialObj* pMaterial = new (&m_pMaterialArray[i]) MaterialObj;
        pMaterial->Initialize(material, pMaterialMemory, size);
        if (m_ppMaterialArray != nullptr) m_ppMaterialArray[i] = pMaterial;
        pMaterialMemory += size;
    }
}

void ModelObj::ClearBoneVisibility() {
    const u32 count = m_pSkeleton->GetBoneCount();
    for (u32 i = 0; i < count; ++i) {
        const bool changed = SetVisible(m_pBoneVisibility, i, m_pSkeleton->GetBone(i).IsVisible());
        if (changed && m_pBoneVisibilityCallback != nullptr) m_pBoneVisibilityCallback(this, static_cast<s32>(i));
    }
}

void ModelObj::SetBoneVisible(u32 bone, bool visible) {
    const bool changed = SetVisible(m_pBoneVisibility, bone, visible);
    if (changed && m_pBoneVisibilityCallback != nullptr) m_pBoneVisibilityCallback(this, static_cast<s32>(bone));
}

void ModelObj::SetMaterialVisible(u32 material, bool visible) {
    const bool changed = SetVisible(m_pMaterialVisibility, material, visible);
    if (changed && m_pMaterialVisibilityCallback != nullptr) m_pMaterialVisibilityCallback(this, static_cast<s32>(material));
}

bool ModelObj::HasWorldMatrix(const ShapeObj& shape) const {
    return shape.GetResource()->vertexSkinCount == 0 || (m_Flags & Flag_SkinnedShapeWorld) != 0;
}

void ModelObj::CalculateShape(u32 copy) const {
    for (u32 i = 0; i < m_ShapeCount; ++i) {
        ShapeObj& shape = m_pShapeArray[i];
        if (HasWorldMatrix(shape) && !shape.IsPerView()) {
            shape.CalculateShape(0, m_pSkeleton->GetWorldMatrix(shape.GetResource()->boneIndex), copy);
        }
        if ((shape.GetFlags() & ShapeObj::Flag_WeightsMask) == ShapeObj::Flag_WeightsMask) shape.CalculateBlendShape(copy);
    }
}

void ModelObj::CalculateView(u32 view, const nn::util::MatrixColumnMajor4x3f& camera, u32 copy) const {
    if (m_ViewDependent != 1) return;
    // The billboard matrix of the last bone it was made for: the shapes of one bone follow each other
    s32 billboardBone = -1;
    nn::util::MatrixColumnMajor4x3f billboard;
    for (u32 i = 0; i < m_ShapeCount; ++i) {
        ShapeObj& shape = m_pShapeArray[i];
        if (!HasWorldMatrix(shape) || !shape.IsPerView()) continue;
        const u32 bone = shape.GetResource()->boneIndex;
        const nn::util::MatrixColumnMajor4x3f& world = m_pSkeleton->GetWorldMatrix(static_cast<s32>(bone));
        const ResBone& resource = m_pSkeleton->GetBone(bone);
        if (resource.GetBillboardMode() == BillboardMode_None) {
            shape.CalculateShape(view, world, copy);
            continue;
        }
        const bool isRoot = resource.parentIndex == ResBone::InvalidIndex;
        const s32 source = isRoot ? static_cast<s32>(bone) : resource.parentIndex;
        if (billboardBone != source) {
            m_pSkeleton->CalculateBillboardMtx(&billboard, camera, source, isRoot);
            billboardBone = source;
        }
        shape.CalculateShape(view, isRoot ? billboard : nn::util::MatrixMultiply(billboard, world), copy);
    }
}

s32 ModelObj::FindMaterialIndex(const char* pName) const {
    const usize length = std::strlen(pName);
    const s32 index = m_pRes->pMaterialDic ? m_pRes->pMaterialDic->FindIndex(pName, static_cast<u32>(length)) : nn::util::ResDic::Npos;
    if (m_ppMaterialArray == nullptr) return index;
    if (index >= 0 && m_ppMaterialArray[index] == &m_pMaterialArray[index]) return index;
    for (u32 i = 0; i < m_MaterialCount; ++i) {
        const MaterialObj* pMaterial = m_ppMaterialArray[i];
        const bool isOwn = pMaterial >= m_pMaterialArray && pMaterial < m_pMaterialArray + m_MaterialCount;
        if (!isOwn && std::strncmp(pName, pMaterial->GetResource()->GetName(), length) == 0) return static_cast<s32>(i);
    }
    return nn::util::ResDic::Npos;
}

void ModelObj::ClearMaterialVisibility() {
    const u32 count = m_MaterialCount;
    for (u32 i = 0; i < count; ++i) {
        const bool changed = SetVisible(m_pMaterialVisibility, i, GetMaterial(static_cast<s32>(i))->GetResource()->IsVisible());
        if (changed && m_pMaterialVisibilityCallback != nullptr) m_pMaterialVisibilityCallback(this, static_cast<s32>(i));
    }
}

}  // namespace nn::g3d
