#include "gsys/gsys_ModelInstance.h"
#include "gsys/gsys_ViewCreate.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Matrix.h"

#include <cstring>
#include <new>

namespace gsys {

namespace {

using nn::g3d::MemberDirtyBit;
using nn::g3d::ShapeMemberTable;

constexpr u16 NewInstanceFlags = ModelInstanceFlag::kDraw | ModelInstanceFlag::kWorldPending | ModelInstanceFlag::kHasRecords;
constexpr u16 NewInstanceRing = 2u << nn::g3d::RingState::CountShift;   // two copies, at the first
constexpr u32 AllViewsMask = 0xffffffff;
constexpr f32 Identity[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
constexpr f32 Zero[3] = {0, 0, 0};
constexpr nn::util::MatrixRowMajor4x3f IdentityMatrix = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}};
constexpr nn::util::Float3 ZeroVector = {0, 0, 0};

/// A member's floats into the instance's copy
void WriteRingMember(ModelInstance& instance, const ShapeMemberTable& tab, s32 member, const f32* pSrc, u32 count, u32 copy) {
    std::memcpy(instance.MapElement(copy) + tab.offset[member], pSrc, count * sizeof(f32));
    FlushElement(*instance.pUniformBlock, instance.GetElement(copy));
    instance.MarkOtherCopies(member, copy);
}

/// A member's offset in an element: a row member (14..21) at member 14's offset + rowBytes each
u32 RingMemberOffset(u32 member, u32 rowBytes) {
    const agl::UniformBlockMember* pMembers = GetSceneViewLayout().shapeBlock.GetLayout()->pMembers;
    const u32 row = member - ShapeMemberTable::Member_Rows;
    if (row < static_cast<u32>(ShapeMemberTable::RowCount)) return pMembers[ShapeMemberTable::Member_Rows].offset + row * rowBytes;
    return pMembers[member].offset;
}

/// A member's dirty bit in copy 0, as the engine's tables give it: members 0..9 and the rows 14..21 have one (bits 0..17
/// of the copy's 18), any other takes the 32 low bits
u32 RingMemberBits(u32 member) {
    if (member < static_cast<u32>(ShapeMemberTable::SingleMemberBits)) return 1u << member;
    const u32 row = member - ShapeMemberTable::Member_Rows;
    if (row < static_cast<u32>(ShapeMemberTable::RowCount)) return 1u << (ShapeMemberTable::SingleMemberBits + row);
    return 0xffffffffu;
}

/// The member current in copy `copy` and out of date in the others, copy 0's bits first (a word of the 32 low bits
/// overlaps the next copies')
void MarkRingMember(u64& outdated, u32 member, u32 copy) {
    u64 mask = outdated;
    for (u32 other = 0; other < static_cast<u32>(ShapeMemberTable::CopyMax); ++other) {
        const u64 bits = static_cast<u64>(RingMemberBits(member)) << (ShapeMemberTable::MemberBitsPerCopy * other);
        mask = other == copy ? (mask & ~bits) : (mask | bits);
    }
    outdated = mask;
}

/// Where member `member` of the element's copy `copy` is written
u8* RingMemberAddress(const InstanceRingRef& ref, u32 member, u32 rowBytes, s32 element) {
    const agl::UniformBlock& block = *ref.pBlock;
    const u32 offset = RingMemberOffset(member, rowBytes);
    return block.GetCpuAddress() + static_cast<u64>(block.GetAlignedSize()) * static_cast<s64>(element) + offset;
}

constexpr u32 kRingMatrixBytes = 0x30;
constexpr u32 kRingVectorBytes = 0xc;

/// An identity instance's matrix members: the identity and zeros through the ring writers, the copy read again from the
/// ring for the vectors
void WriteIdentityMembers(ModelInstance& inst, u32 copy);

/// The current copy's members that are out of date, from the other copies
void RefreshCurrentCopy(ModelInstance& instance, const ShapeMemberTable& tab) {
    const u64 copyMembers = ShapeMemberTable::CopyMemberBits << (ShapeMemberTable::MemberBitsPerCopy * instance.GetCopy());
    if ((instance.outdated & copyMembers) && instance.GetCopyCount() >= 2) RefreshRingCopies(instance, tab);
    instance.flags = static_cast<u16>(instance.flags & ~ModelInstanceFlag::kMembersStored);
}

}  // namespace

f32* ModelInstance::GetComputedSphere() const {
    return (flags & ModelInstanceFlag::kEntryFrom90) ? pConditionalBlock->sphere : reinterpret_cast<f32*>(pConditionalBlock);
}

u8* ModelInstance::MapElement(u32 copy) const {
    return pUniformBlock->GetCpuAddress() + static_cast<u64>(pUniformBlock->GetAlignedSize()) * GetElement(copy);
}

void ModelInstance::MarkOtherCopies(s32 member, u32 copy) {
    for (s32 other = 0; other < nn::g3d::ShapeMemberTable::CopyMax; ++other) {
        const u64 bit = MemberDirtyBit(member, other);
        outdated = other == static_cast<s32>(copy) ? (outdated & ~bit) : (outdated | bit);
    }
}

void ConstructModelInstance(ModelInstance* pInstance) {
    ModelInstance& instance = *new (pInstance) ModelInstance;
    instance.matrix = {{{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}}};
    instance.scale = {1.0f, 1.0f, 1.0f};
    instance.viewMask = AllViewsMask;
    instance.flags = NewInstanceFlags;
    instance.ring = NewInstanceRing;
}

// ---- World matrix & ring copies ---------------------------------------------

void SetModelWorldMatrixFull(f32 radius, ModelInstance& inst, const f32* pCenter, const f32* pModelMtx, u32 flags) {
    const ShapeMemberTable tab = ReadShapeMembers();
    // the instance's rows, scaled
    f32 local[12];
    f32* pWorld = inst.pWorldMatrix ? inst.pWorldMatrix : local;
    const f32 pScale[3] = {inst.scale.x, inst.scale.y, inst.scale.z};
    for (s32 row = 0; row < 3; ++row) {
        for (s32 column = 0; column < 3; ++column) pWorld[4 * row + column] = inst.matrix.m[row][column] * pScale[column];
        pWorld[4 * row + 3] = inst.matrix.m[row][3];
    }

    // the world sphere
    f32* pSphere = inst.GetComputedSphere();
    if (inst.flags & ModelInstanceFlag::kKeepSphere) {
        for (s32 i = 0; i < 4; ++i) pSphere[i] = inst.pWorldSphere[i];
    } else {
        for (s32 row = 0; row < 3; ++row) {
            const f32* pRow = &pWorld[4 * row];
            // (fused as model_world_matrix_set_full's fmul / fmadd: the y product first)
            const f32 xy = nn::util::math::fma(pRow[0], pCenter[0], pRow[1] * pCenter[1]);
            pSphere[row] = pRow[3] + nn::util::math::fma(pRow[2], pCenter[2], xy);
        }
        const f32 xz = pScale[0] > pScale[2] ? pScale[0] : pScale[2];
        const f32 yz = pScale[1] > pScale[2] ? pScale[1] : pScale[2];
        pSphere[3] = radius * (pScale[0] > pScale[1] ? xz : yz);
    }

    // the translation, kept apart when it is split off
    if (flags & WorldMatrixSplitOffset) {
        for (s32 row = 0; row < 3; ++row) pWorld[4 * row + 3] = 0.0f;
        inst.flags |= ModelInstanceFlag::kSplitOffset;
    } else {
        inst.flags = static_cast<u16>(inst.flags & ~ModelInstanceFlag::kSplitOffset);
    }

    // then the model's matrix: each row's columns fused (fmul, fmla, fmla), then added to (0, 0, 0, translation) as
    // the game's vector add (a -0 column becomes +0)
    for (s32 row = 0; row < 3; ++row) {
        f32* pRow = &pWorld[4 * row];
        const f32 x = pRow[0], y = pRow[1], z = pRow[2];
        const f32 add[4] = {0.0f, 0.0f, 0.0f, pRow[3]};
        for (s32 column = 0; column < 4; ++column) {
            const f32 xy = nn::util::math::fma(pModelMtx[4 + column], y, pModelMtx[column] * x);
            pRow[column] = add[column] + nn::util::math::fma(pModelMtx[8 + column], z, xy);
        }
    }
    inst.flags = static_cast<u16>(inst.flags & ~ModelInstanceFlag::kWorldPending);

    // into the ring's next copy
    const u32 copy = nn::g3d::RingNext(inst.ring);
    inst.ring = static_cast<u16>((inst.ring & ~nn::g3d::RingState::CopyMask) | copy);
    nn::util::Float3 rowTranslation;
    nn::util::MatrixGetAxisW(&rowTranslation, inst.matrix);
    const f32 worldTranslation[3] = {pWorld[3], pWorld[7], pWorld[11]};
    if (inst.flags & ModelInstanceFlag::kIdentity) {
        WriteIdentityMembers(inst, copy);
    } else {
        const bool split = inst.flags & ModelInstanceFlag::kSplitOffset;
        WriteRingMember(inst, tab, ShapeMemberTable::Member_World, pWorld, 12, copy);
        WriteRingMember(inst, tab, ShapeMemberTable::Member_Offset, split ? &rowTranslation.x : Zero, 3, copy);
        WriteRingMember(inst, tab, ShapeMemberTable::Member_Translation, worldTranslation, 3, copy);
    }

    RefreshCurrentCopy(inst, tab);
}

void WriteRingMatrix(const InstanceRingRef& ref, u32 member, const nn::util::MatrixRowMajor4x3f& value, u32 copy) {
    const s32 element = static_cast<s32>(static_cast<u32>(ref.element) + copy);
    std::memmove(RingMemberAddress(ref, member, kRingMatrixBytes, element), &value, kRingMatrixBytes);
    ref.pBlock->FlushElement(element);
    MarkRingMember(*ref.pOutdated, member, copy);
}

void WriteRingVector(const InstanceRingRef& ref, u32 member, const nn::util::Float3& value, u32 copy) {
    const agl::UniformBlock& block = *ref.pBlock;
    const s32 element = static_cast<s32>(static_cast<u32>(ref.element) + copy);
    std::memcpy(RingMemberAddress(ref, member, kRingVectorBytes, element), &value, kRingVectorBytes);
    const agl::GPUMemAddress place(block.GetElementOffset(block.GetCurrentCopy(), element), block.GetPoolSerial(),
                                   block.GetMemoryPool(), block.GetMemBlock());
    place.FlushCpuCache(block.GetSize());
    MarkRingMember(*ref.pOutdated, member, copy);
}

namespace {

void WriteIdentityMembers(ModelInstance& inst, u32 copy) {
    const InstanceRingRef ref = {inst.pUniformBlock, static_cast<s32>(inst.GetElement(0)), &inst.outdated};
    WriteRingMatrix(ref, ShapeMemberTable::Member_World, IdentityMatrix, copy);
    WriteRingVector(ref, ShapeMemberTable::Member_Offset, ZeroVector, inst.GetCopy());
    WriteRingVector(ref, ShapeMemberTable::Member_Translation, ZeroVector, inst.GetCopy());
}

}  // namespace

void WriteInstanceWorldMatrix(ModelInstance& inst, const nn::util::MatrixRowMajor4x3f* pWorld) {
    const ShapeMemberTable tab = ReadShapeMembers();
    const u32 copy = nn::g3d::RingNext(inst.ring);
    inst.ring = static_cast<u16>((inst.ring & ~nn::g3d::RingState::CopyMask) | copy);
    if (inst.flags & ModelInstanceFlag::kIdentity) {
        WriteIdentityMembers(inst, copy);
    } else if (pWorld != nullptr) {
        WriteRingMember(inst, tab, ShapeMemberTable::Member_World, &pWorld->m[0][0], 12, copy);
        // (the offset: the instance's own translation when it is split off, else zeros)
        const bool split = inst.flags & ModelInstanceFlag::kSplitOffset;
        nn::util::Float3 rowTranslation;
        nn::util::MatrixGetAxisW(&rowTranslation, inst.matrix);
        WriteRingMember(inst, tab, ShapeMemberTable::Member_Offset, split ? &rowTranslation.x : Zero, 3, inst.GetCopy());
        nn::util::Float3 translation;
        nn::util::MatrixGetAxisW(&translation, *pWorld);
        WriteRingMember(inst, tab, ShapeMemberTable::Member_Translation, &translation.x, 3, inst.GetCopy());
    }
    RefreshCurrentCopy(inst, tab);
}

void AdvanceInstanceCopy(ModelInstance& inst, const ShapeMemberTable& tab) {
    const u32 copy = nn::g3d::RingNext(inst.ring);
    inst.ring = static_cast<u16>((inst.ring & ~nn::g3d::RingState::CopyMask) | copy);
    if (inst.flags & ModelInstanceFlag::kIdentity) {
        WriteRingMember(inst, tab, ShapeMemberTable::Member_World, Identity, 12, copy);
        WriteRingMember(inst, tab, ShapeMemberTable::Member_Offset, Zero, 3, copy);
        WriteRingMember(inst, tab, ShapeMemberTable::Member_Translation, Zero, 3, copy);
    }
    RefreshCurrentCopy(inst, tab);
}

void RefreshRingCopies(ModelInstance& inst, const ShapeMemberTable& tab) {
    const u32 count = inst.GetCopyCount();
    const u32 current = inst.GetCopy();
    const u64 copyMembers = ShapeMemberTable::CopyMemberBits << (ShapeMemberTable::MemberBitsPerCopy * current);

    // the other copies, newest first
    for (u32 back = 1; back < count; ++back) {
        const u32 other = (current + count - back) % count;
        bool written = false;
        for (s32 member = 0; member < ShapeMemberTable::MemberBitsPerCopy; ++member) {
            const u64 currentBit = MemberDirtyBit(member, static_cast<s32>(current));
            if (!(inst.outdated & currentBit) || (inst.outdated & MemberDirtyBit(member, static_cast<s32>(other)))) continue;
            u32 offset, size;
            if (member < ShapeMemberTable::SingleMemberBits) {
                offset = tab.offset[member];
                size = ShapeMemberTable::SingleMemberBytes[member];
            } else {
                const u32 row = static_cast<u32>(member - ShapeMemberTable::SingleMemberBits);
                offset = tab.offset[ShapeMemberTable::Member_Rows] + ShapeMemberTable::RowStride * row;
                size = ShapeMemberTable::RowStride;
            }
            const u8* pSrc = inst.MapElement(other);
            u8* pDst = inst.MapElement(current);
            nn::util::CopyMemory(pDst + offset, pSrc + offset, size);
            inst.outdated &= ~currentBit;
            written = true;
        }
        if (written) FlushElement(*inst.pUniformBlock, inst.GetElement(current));
        if (!(inst.outdated & copyMembers)) return;
    }
}

}  // namespace gsys
