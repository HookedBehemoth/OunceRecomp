#pragma once

#include "nn/g3d/g3d_MemoryBlock.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "nn/util/util_ResDic.h"

namespace nn::g3d {

struct ResBone;

struct ResSkeleton {
    u8 reserved00[0x04] = {};                                       // +0x00
    u32 flags = 0;                                                  // +0x04
    const nn::util::ResDic* pBoneDic = nullptr;                     // +0x08
    const ResBone* pBones = nullptr;                                // +0x10
    const s16* matrixToBone = nullptr;                              // +0x18
    const nn::util::MatrixRowMajor4x3f* inverseModel = nullptr;     // +0x20
    u8 reserved28[0x08] = {};                                       // +0x28
    const s16* pMirrorBones = nullptr;                              // +0x30: the bone on the other side, or -1; or null
    u16 boneCount = 0;                                              // +0x38
    u16 smoothCount = 0;                                            // +0x3a
    u16 rigidCount = 0;                                             // +0x3c
    u8 pad3e[2] = {};                                               // +0x3e

    /// The plane its poses are mirrored in: across 0 x, 1 y, 2 z
    u32 GetMirrorPlane() const { return flags >> 6 & 3u; }
    /// The bone on the other side, or negative
    s32 GetMirrorBone(u32 bone) const { return pMirrorBones[bone]; }
};
static_assert(sizeof(ResSkeleton) == 0x40);
static_assert(NN_OFFSETOF(ResSkeleton, flags) == 0x04);
static_assert(NN_OFFSETOF(ResSkeleton, pBones) == 0x10);
static_assert(NN_OFFSETOF(ResSkeleton, matrixToBone) == 0x18);
static_assert(NN_OFFSETOF(ResSkeleton, inverseModel) == 0x20);
static_assert(NN_OFFSETOF(ResSkeleton, boneCount) == 0x38);
static_assert(NN_OFFSETOF(ResSkeleton, smoothCount) == 0x3a);
static_assert(NN_OFFSETOF(ResSkeleton, rigidCount) == 0x3c);

enum BillboardMode : u16 {
    BillboardMode_None = 0,
    BillboardMode_Child = 1,
    BillboardMode_WorldViewVector = 2,
    BillboardMode_WorldViewPoint = 3,
    BillboardMode_ScreenViewVector = 4,
    BillboardMode_ScreenViewPoint = 5,
    BillboardMode_YAxisViewVector = 6,
    BillboardMode_YAxisViewPoint = 7,
};

struct ResBone {
    static constexpr u16 InvalidIndex = 0xffffu;
    static constexpr u16 BillboardModeMask = 0x7u;
    static constexpr u16 TransformMask = 0xf80u;   // which parts of the transform are 0 or 1 (meaning of the bits unknown)

    BillboardMode GetBillboardMode() const {
        return static_cast<BillboardMode>(flags & BillboardModeMask);
    }

    enum RotationMode : u32 { RotationMode_Quaternion, RotationMode_Euler };
    static constexpr s32 RotationModeShift = 12;   // in visibility
    static constexpr u32 RotationModeMask = 7u;

    bool IsVisible() const { return (visibility & 1u) != 0; }
    /// How its pose is mirrored
    enum MirrorMode : u32 { MirrorMode_Plane, MirrorMode_1, MirrorMode_2, MirrorMode_3, MirrorMode_Translation };
    u32 GetMirrorMode() const { return flags >> 4 & 7u; }
    u32 GetRotationMode() const { return visibility >> RotationModeShift & RotationModeMask; }

    u8 reserved00[0x28] = {};      // +0x00
    u16 parentIndex = InvalidIndex;  // +0x28
    u8 reserved2a[0x02] = {};      // +0x2a
    u16 visibility = 0;            // +0x2c: bit 0
    u16 flags = 0;                 // +0x2e
    nn::util::Float3 scale = {};   // +0x30
    nn::util::Float4 rotation = {};  // +0x3c: a quaternion, or the three Euler angles
    nn::util::Float3 translation = {};   // +0x4c
};
static_assert(sizeof(ResBone) == 0x58);
static_assert(NN_OFFSETOF(ResBone, parentIndex) == 0x28);
static_assert(NN_OFFSETOF(ResBone, visibility) == 0x2c);
static_assert(NN_OFFSETOF(ResBone, flags) == 0x2e);
static_assert(NN_OFFSETOF(ResBone, rotation) == 0x3c);
static_assert(NN_OFFSETOF(ResBone, translation) == 0x4c);

/// A bone's local state: its place in its parent
struct BoneBillboardState {
    u32 flags = 0;                           // +0x00: the bone's billboard and transform bits
    u8 reserved04[0x0c] = {};                // +0x04
    nn::util::Float4 scale = {};             // +0x10
    nn::util::Float4 rotation[3] = {};       // +0x20: the columns
    nn::util::Float4 translation = {};       // +0x50
};
static_assert(sizeof(BoneBillboardState) == 0x60);
static_assert(NN_OFFSETOF(BoneBillboardState, scale) == 0x10);
static_assert(NN_OFFSETOF(BoneBillboardState, rotation) == 0x20);
static_assert(NN_OFFSETOF(BoneBillboardState, translation) == 0x50);

class SkeletonObj {
public:
    static constexpr usize MtxBlockEntrySize = 0x30;
    enum Flag : u16 {
        Flag_BlocksMade = 1u << 0,      // SetupBlockBuffer made the matrix blocks
        Flag_RotationMask = 0x3000,     // the bones' rotations: 0 quaternions, else Euler angles
    };

    using CustomBillboardCallback = void (*)(
        BillboardMode mode,
        nn::util::MatrixColumnMajor4x3f* pMtx,
        const nn::util::MatrixColumnMajor4x3f& cameraMtx,
        const nn::util::MatrixColumnMajor4x3f& worldMtx,
        const BoneBillboardState& state);

    /// What Initialize makes, and where in the memory
    struct InitializeArgument {
        const ResSkeleton* pRes = nullptr;       // +0x00
        s32 copyCount = 1;                       // +0x08
        u8 pad0c[4] = {};                        // +0x0c
        MemoryLayout layout;                     // +0x10
        MemoryBlock worldMatrices{0x10};         // +0x20
        MemoryBlock localStates{0x10};           // +0x40
        MemoryBlock mtxBlocks;                   // +0x60

        void CalculateMemorySize();
    };

    /// Makes the skeleton in the memory, in the file's pose; false when the memory is too small
    bool Initialize(const InitializeArgument& arg, void* pMemory, usize memorySize);
    /// The bones' local states as the file has them
    void ClearLocalMtx();
    /// The alignment of its matrix blocks (one per copy) in GPU memory
    usize GetBlockBufferAlignment(const nn::gfx::Device* pDevice) const;
    /// The bytes of its matrix blocks (one per copy) in GPU memory
    usize CalculateBlockBufferSize(const nn::gfx::Device* pDevice) const;
    /// Its matrix blocks (one per copy) made in the pool at the offset, when they fit in memorySize bytes (and there are any): whether they fit
    bool SetupBlockBuffer(const nn::gfx::Device* pDevice, nn::gfx::MemoryPool* pPool, s64 offset, usize memorySize);

    /// The columns of a rotation given as a quaternion or as Euler angles
    static void CalculateRotation(nn::util::Float4 (&out)[3], const nn::util::Float4& rotation, bool isEuler);
    /// A bone's local state (transformFlags: its bits of BoneBillboardState::flags)
    void SetLocal(u32 bone, u32 transformFlags, const nn::util::Float3& scale, const nn::util::Float4& rotation, bool isEuler,
                  const nn::util::Float3& translation);

    void Initialize(const ResSkeleton* pRes,
                    const nn::util::MatrixColumnMajor4x3f* pWorldMatrices,
                    const ResBone* pBones = nullptr,
                    BoneBillboardState* pBillboardStates = nullptr,
                    const nn::gfx::Buffer* pMtxBlockBuffers = nullptr,
                    u64 mtxBlockSize = 0) {
        m_pRes = pRes;
        m_pWorldMatrices = pWorldMatrices;
        m_pBones = pBones;
        m_pBillboardStates = pBillboardStates;
        m_pMtxBlockBuffers = pMtxBlockBuffers;
        m_MtxBlockSize = mtxBlockSize;
    }

    void CalculateBillboardMtx(nn::util::MatrixColumnMajor4x3f* pOutMtx,
                               const nn::util::MatrixColumnMajor4x3f& cameraMtx,
                               s32 boneIndex,
                               bool combineWorld = true,
                               CustomBillboardCallback pCustomCallback = nullptr) const;

    void CalculateMtxBlock(void* pOutBlock) const;
    void CalculateMtxBlock(s32 bufferIndex) const;

    const ResSkeleton* GetResource() const { return m_pRes; }
    u32 GetBoneCount() const { return m_BoneCount; }
    /// A root bone past the skeleton's end is none
    void ResetRootBone() {
        if (m_RootBoneIndex >= m_BoneCount) m_RootBoneIndex = ResBone::InvalidIndex;
        m_Unk50 = 0;
    }
    const BoneBillboardState& GetLocal(u32 index) const { return m_pBillboardStates[index]; }
    BoneBillboardState& GetLocal(u32 index) { return m_pBillboardStates[index]; }
    const ResBone& GetBone(u32 index) const { return m_pBones[index]; }
    const nn::util::MatrixColumnMajor4x3f& GetWorldMatrix(s32 boneIndex) const { return m_pWorldMatrices[boneIndex]; }
    const nn::gfx::Buffer* GetMtxBlock(s32 bufferIndex) const {
        return m_pMtxBlockBuffers ? &m_pMtxBlockBuffers[bufferIndex] : nullptr;
    }
    u64 GetMtxBlockSize() const { return m_MtxBlockSize; }
    bool HasBlocks() const { return (m_Flags & Flag_BlocksMade) != 0; }

private:
    void SetupMtxBlocks(const nn::gfx::Device* pDevice, nn::gfx::MemoryPool* pPool, s64 offset);
    static void ApplyBillboardMode(BillboardMode mode,
                                   nn::util::MatrixColumnMajor4x3f* pMtx,
                                   const nn::util::MatrixColumnMajor4x3f& cameraMtx,
                                   const nn::util::MatrixColumnMajor4x3f& worldMtx,
                                   const BoneBillboardState& state,
                                   CustomBillboardCallback pCustomCallback);

    const ResSkeleton* m_pRes = nullptr;                                // +0x00
    u16 m_Flags = 0;                                                    // +0x08: the file's; bit 0: the blocks exist
    u8 m_CopyCount = 0;                                                 // +0x0a
    u8 m_Reserved0b[0x05] = {};                                         // +0x0b
    const ResBone* m_pBones = nullptr;                                  // +0x10
    BoneBillboardState* m_pBillboardStates = nullptr;                   // +0x18
    const nn::util::MatrixColumnMajor4x3f* m_pWorldMatrices = nullptr;  // +0x20
    void* m_pMemoryPool = nullptr;                                      // +0x28: the blocks' memory ...
    u64 m_MemoryPoolOffset = 0;                                         // +0x30: ... and their place in it
    const nn::gfx::Buffer* m_pMtxBlockBuffers = nullptr;                // +0x38
    u64 m_MtxBlockSize = 0;                                             // +0x40
    u16 m_BoneCount = 0;                                                // +0x48
    u16 m_RootBoneIndex = ResBone::InvalidIndex;                        // +0x4a
    u8 m_Reserved4c[0x04] = {};                                         // +0x4c
    u64 m_Unk50 = 0;                                                    // +0x50
    void* m_pLocalMemory = nullptr;                                     // +0x58: the local states' memory
    void* m_pWorldMemory = nullptr;                                     // +0x60: the world matrices' memory
    void* m_pUserPtr = nullptr;                                         // +0x68
    void* m_pMemory = nullptr;                                          // +0x70

    friend struct SkeletonLayoutAssert;
};
static_assert(sizeof(SkeletonObj) == 0x78);

struct SkeletonLayoutAssert {
    static_assert(NN_OFFSETOF(SkeletonObj, m_pRes) == 0x00);
    static_assert(NN_OFFSETOF(SkeletonObj, m_pBones) == 0x10);
    static_assert(NN_OFFSETOF(SkeletonObj, m_pBillboardStates) == 0x18);
    static_assert(NN_OFFSETOF(SkeletonObj, m_pWorldMatrices) == 0x20);
    static_assert(NN_OFFSETOF(SkeletonObj, m_pMtxBlockBuffers) == 0x38);
    static_assert(NN_OFFSETOF(SkeletonObj, m_MtxBlockSize) == 0x40);
    static_assert(NN_OFFSETOF(SkeletonObj, m_BoneCount) == 0x48);
    static_assert(NN_OFFSETOF(SkeletonObj, m_pLocalMemory) == 0x58);
    static_assert(sizeof(SkeletonObj::InitializeArgument) == 0x80);
};

}  // namespace nn::g3d
