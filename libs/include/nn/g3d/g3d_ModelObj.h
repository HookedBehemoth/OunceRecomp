#pragma once

#include "engine/engine_Boundary.h"
#include "nn/g3d/g3d_MaterialObj.h"
#include "nn/g3d/g3d_MemoryBlock.h"
#include "nn/g3d/g3d_ShapeObj.h"
#include "nn/g3d/g3d_SkeletonObj.h"
#include "nn/types.h"

namespace nn::g3d {

/// The model resource (bfres FMDL).
struct ResModel {
    u8 reserved00[0x18] = {};                    // +0x00
    const ResSkeleton* pSkeleton = nullptr;      // +0x18
    u8 reserved20[0x08] = {};                    // +0x20
    const ResShape* pShapeArray = nullptr;       // +0x28
    u8 reserved30[0x08] = {};                    // +0x30
    const ResMaterial* pMaterialArray = nullptr; // +0x38
    const nn::util::ResDic* pMaterialDic = nullptr;   // +0x40 in this binary (f_814fd300); the 9.2 SDK header has reserved1 here and the dictionary at +0x48
    u8 reserved48[0x18] = {};                    // +0x48
    void* pUserPtr = nullptr;                    // +0x60
    u8 reserved68[0x02] = {};                    // +0x68
    u16 shapeCount = 0;                          // +0x6a
    u16 materialCount = 0;                       // +0x6c
    u8 reserved6e[0x0a] = {};                    // +0x6e
};
static_assert(sizeof(ResModel) == 0x78);
static_assert(NN_OFFSETOF(ResModel, pSkeleton) == 0x18);
static_assert(NN_OFFSETOF(ResModel, pShapeArray) == 0x28);
static_assert(NN_OFFSETOF(ResModel, pMaterialArray) == 0x38);
static_assert(NN_OFFSETOF(ResModel, pUserPtr) == 0x60);
static_assert(NN_OFFSETOF(ResModel, shapeCount) == 0x6a);
static_assert(NN_OFFSETOF(ResModel, materialCount) == 0x6c);

/// A drawn model: its skeleton, shapes and materials, all in one piece of memory.
class ModelObj {
public:
    using VisibilityCallback = void (*)(ModelObj* pModel, s32 index);

    /// What Initialize makes, and where in the memory
    struct InitializeArgument {
        const ResModel* pRes = nullptr;          // +0x00
        SkeletonObj* pSkeleton = nullptr;        // +0x08: another model's; null: its own
        s32 skeletonCopyCount = 1;               // +0x10
        s32 shapeCopyCount = 1;                  // +0x14
        s32 materialCopyCount = 1;               // +0x18
        s32 viewCount = 1;                       // +0x1c
        s32 lodCountMax = 1;                     // +0x20
        u8 pad24[4] = {};                        // +0x24
        usize userAreaSize = 0;                  // +0x28: of each shape block
        bool bounding = true;                    // +0x30
        bool materialPointers = false;           // +0x31: an array of the materials' addresses
        u8 pad32[6] = {};                        // +0x32
        MemoryLayout layout;                     // +0x38
        MemoryBlock skeletonMemory{0x10};        // +0x48
        MemoryBlock shapeMemory{0x10};           // +0x68
        MemoryBlock materialMemory;              // +0x88
        MemoryBlock skeletonObj;                 // +0xa8
        MemoryBlock shapeObjs;                   // +0xc8
        MemoryBlock materialObjs;                // +0xe8
        MemoryBlock boneVisibility;              // +0x108
        MemoryBlock materialVisibility;          // +0x128
        MemoryBlock boundingSphere{0x10};        // +0x148
        MemoryBlock materialPointerArray;        // +0x168

        /// The most LODs a shape has, at least 1
        void SetLodCountMaxFromShapes();
        /// The memory of the skeleton (unless another's), shapes, materials, visibility bits, sphere and material
        /// addresses, and their places in it
        GUEST_REPLACE(g3d_model_obj_memory_calc) void CalculateMemorySize();
    };

    /// Makes the model in the memory; false when the memory is too small or its size was not calculated
    GUEST_REPLACE(g3d_model_obj_init) bool Initialize(const InitializeArgument& arg, void* pMemory, usize memorySize);

    /// The bytes of the skeleton's, shapes' and materials' blocks not yet made, each part at its alignment
    GUEST_REPLACE(g3d_model_obj_block_buffer_size) usize CalculateBlockBufferSize(const nn::gfx::Device* pDevice) const;
    /// The largest alignment of those parts (at least 1)
    GUEST_REPLACE(g3d_model_obj_block_buffer_alignment) usize GetBlockBufferAlignment(const nn::gfx::Device* pDevice) const;
    /// Those blocks made in the pool from the offset, when they fit in memorySize bytes: whether every part was made
    GUEST_REPLACE(g3d_model_obj_block_buffer_setup) bool SetupBlockBuffer(const nn::gfx::Device* pDevice, nn::gfx::MemoryPool* pPool,
                                                                          s64 offset, usize memorySize);

    /// Every bone and material as visible as the file says; what changes is told to the callbacks
    void ClearBoneVisibility();
    void ClearMaterialVisibility();
    void SetBoneVisible(u32 bone, bool visible);
    void SetMaterialVisible(u32 material, bool visible);
    bool IsBoneVisible(u32 bone) const { return (m_pBoneVisibility[bone / 32] >> bone % 32 & 1u) != 0; }
    bool IsMaterialVisible(u32 material) const { return (m_pMaterialVisibility[material / 32] >> material % 32 & 1u) != 0; }

    const ResModel* GetResource() const { return m_pRes; }
    u32 GetMaterialCount() const { return m_MaterialCount; }
    /// The material's number, or -1. Of a model with other materials in place of its own those are found by their names
    s32 FindMaterialIndex(const char* pName) const;

    /// A copy of the rigid shapes' world matrices and of the blend shapes; not of the shapes that face the camera
    /// (shape_world_write_units)
    void CalculateShape(u32 copy) const;
    /// A view's copy of the world matrices of the shapes that face the camera (shape_world_write_billboard)
    void CalculateView(u32 view, const nn::util::MatrixColumnMajor4x3f& camera, u32 copy) const;

    SkeletonObj* GetSkeleton() const { return m_pSkeleton; }
    MaterialObj* GetMaterial(s32 index) const {
        return m_ppMaterialArray ? m_ppMaterialArray[index] : &m_pMaterialArray[index];
    }

private:
    /// Not skinned, or the model gives its skinned shapes a world matrix too
    bool HasWorldMatrix(const ShapeObj& shape) const;
    void InitializeShapes(const InitializeArgument& arg, void* pMemory);
    void InitializeMaterials(const InitializeArgument& arg, void* pMemory);

    const ResModel* m_pRes = nullptr;                           // +0x00
    u32* m_pBoneVisibility = nullptr;                           // +0x08: a bit per bone
    u32* m_pMaterialVisibility = nullptr;                       // +0x10: a bit per material
    u8 m_ViewCount = 0;                                         // +0x18
    u8 m_ViewDependent = 0;                                     // +0x19: a shape faces the camera
    u8 m_BlockBufferValid = 0;                                  // +0x1a: SetupBlockBuffer has run
    u8 m_Reserved1b = 0;                                        // +0x1b
    u16 m_ShapeCount = 0;                                       // +0x1c
    u16 m_MaterialCount = 0;                                    // +0x1e
    SkeletonObj* m_pSkeleton = nullptr;                         // +0x20
    ShapeObj* m_pShapeArray = nullptr;                          // +0x28
    MaterialObj* m_pMaterialArray = nullptr;                    // +0x30
    MaterialObj** m_ppMaterialArray = nullptr;                  // +0x38: or null
    gsys::ShapeSphere* m_pBounding = nullptr;                   // +0x40: the shapes' spheres' union
    void* m_pUserArea = nullptr;                                // +0x48
    void* m_pMemory = nullptr;                                  // +0x50
    void* m_pMemoryPool = nullptr;                              // +0x58: the blocks' memory ...
    u64 m_MemoryPoolOffset = 0;                                 // +0x60: ... and their place in it
    VisibilityCallback m_pBoneVisibilityCallback = nullptr;     // +0x68
    VisibilityCallback m_pMaterialVisibilityCallback = nullptr; // +0x70
    static constexpr u8 Flag_SkinnedShapeWorld = 1u << 0;
    u8 m_Flags = 0;                                             // +0x78
    u8 m_Reserved79[3] = {};
    s32 m_LodCountMax = 1;                                      // +0x7c

    friend struct ModelLayoutAssert;
};
static_assert(sizeof(ModelObj) == 0x80);

struct ModelLayoutAssert {
    static_assert(NN_OFFSETOF(ModelObj, m_ViewCount) == 0x18);
    static_assert(NN_OFFSETOF(ModelObj, m_ShapeCount) == 0x1c);
    static_assert(NN_OFFSETOF(ModelObj, m_pSkeleton) == 0x20);
    static_assert(NN_OFFSETOF(ModelObj, m_pBounding) == 0x40);
    static_assert(NN_OFFSETOF(ModelObj, m_pMemoryPool) == 0x58);
    static_assert(NN_OFFSETOF(ModelObj, m_pBoneVisibilityCallback) == 0x68);
    static_assert(NN_OFFSETOF(ModelObj, m_LodCountMax) == 0x7c);
    static_assert(NN_OFFSETOF(ModelObj::InitializeArgument, layout) == 0x38);
    static_assert(NN_OFFSETOF(ModelObj::InitializeArgument, skeletonMemory) == 0x48);
    static_assert(sizeof(ModelObj::InitializeArgument) == 0x188);
};

}  // namespace nn::g3d
