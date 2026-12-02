#pragma once

#include "nn/gfx/gfx_Buffer.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace nn::g3d {

struct ResSkeleton {
    u8 reserved00[0x18] = {};                                       // +0x00
    const s16* matrixToBone = nullptr;                              // +0x18
    const nn::util::MatrixRowMajor4x3f* inverseModel = nullptr;     // +0x20
    u8 reserved28[0x10] = {};                                       // +0x28
    u16 boneCount = 0;                                              // +0x38
    u16 smoothCount = 0;                                            // +0x3a
    u16 rigidCount = 0;                                             // +0x3c
    u8 pad3e[2] = {};                                               // +0x3e
};
static_assert(sizeof(ResSkeleton) == 0x40);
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

    BillboardMode GetBillboardMode() const {
        return static_cast<BillboardMode>(flags & BillboardModeMask);
    }

    u8 reserved00[0x28] = {};      // +0x00
    u16 parentIndex = InvalidIndex;  // +0x28
    u8 reserved2a[0x04] = {};      // +0x2a
    u16 flags = 0;                 // +0x2e
    u8 reserved30[0x28] = {};      // +0x30
};
static_assert(sizeof(ResBone) == 0x58);
static_assert(NN_OFFSETOF(ResBone, parentIndex) == 0x28);
static_assert(NN_OFFSETOF(ResBone, flags) == 0x2e);

struct BoneBillboardState {
    u8 reserved00[0x30] = {};   // +0x00
    nn::util::Float2 direction = {};  // +0x30
    u8 reserved38[0x28] = {};   // +0x38
};
static_assert(sizeof(BoneBillboardState) == 0x60);
static_assert(NN_OFFSETOF(BoneBillboardState, direction) == 0x30);

class SkeletonObj {
public:
    static constexpr usize MtxBlockEntrySize = 0x30;

    using CustomBillboardCallback = void (*)(
        BillboardMode mode,
        nn::util::MatrixColumnMajor4x3f* pMtx,
        const nn::util::MatrixColumnMajor4x3f& cameraMtx,
        const nn::util::MatrixColumnMajor4x3f& worldMtx,
        const BoneBillboardState& state);

    void Initialize(const ResSkeleton* pRes,
                    const nn::util::MatrixColumnMajor4x3f* pWorldMatrices,
                    const ResBone* pBones = nullptr,
                    const BoneBillboardState* pBillboardStates = nullptr,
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
    const nn::util::MatrixColumnMajor4x3f& GetWorldMatrix(s32 boneIndex) const { return m_pWorldMatrices[boneIndex]; }
    const nn::gfx::Buffer* GetMtxBlock(s32 bufferIndex) const {
        return m_pMtxBlockBuffers ? &m_pMtxBlockBuffers[bufferIndex] : nullptr;
    }
    u64 GetMtxBlockSize() const { return m_MtxBlockSize; }

private:
    static void ApplyBillboardMode(BillboardMode mode,
                                   nn::util::MatrixColumnMajor4x3f* pMtx,
                                   const nn::util::MatrixColumnMajor4x3f& cameraMtx,
                                   const nn::util::MatrixColumnMajor4x3f& worldMtx,
                                   const BoneBillboardState& state,
                                   CustomBillboardCallback pCustomCallback);

    const ResSkeleton* m_pRes = nullptr;                                // +0x00
    u8 m_Reserved08[0x08] = {};                                         // +0x08
    const ResBone* m_pBones = nullptr;                                  // +0x10
    const BoneBillboardState* m_pBillboardStates = nullptr;             // +0x18
    const nn::util::MatrixColumnMajor4x3f* m_pWorldMatrices = nullptr;  // +0x20
    u8 m_Reserved28[0x10] = {};                                         // +0x28
    const nn::gfx::Buffer* m_pMtxBlockBuffers = nullptr;                // +0x38
    u64 m_MtxBlockSize = 0;                                             // +0x40

    friend struct SkeletonLayoutAssert;
};
static_assert(sizeof(SkeletonObj) == 0x48);

struct SkeletonLayoutAssert {
    static_assert(NN_OFFSETOF(SkeletonObj, m_pRes) == 0x00);
    static_assert(NN_OFFSETOF(SkeletonObj, m_pBones) == 0x10);
    static_assert(NN_OFFSETOF(SkeletonObj, m_pBillboardStates) == 0x18);
    static_assert(NN_OFFSETOF(SkeletonObj, m_pWorldMatrices) == 0x20);
    static_assert(NN_OFFSETOF(SkeletonObj, m_pMtxBlockBuffers) == 0x38);
    static_assert(NN_OFFSETOF(SkeletonObj, m_MtxBlockSize) == 0x40);
};

}  // namespace nn::g3d
