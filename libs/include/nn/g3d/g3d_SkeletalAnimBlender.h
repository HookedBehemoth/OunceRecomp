#pragma once

#include "nn/g3d/g3d_AnimObj.h"

namespace nn::g3d {

/// A bone's weighted sum
struct BlendedBone {
    nn::util::Float4 scale = {};         // +0x00
    nn::util::Float4 translation = {};   // +0x10
    nn::util::Float4 rotation[2] = {};   // +0x20: a matrix' first two rows, or a quaternion in the first
    u32 invertedFlags = 0;               // +0x40: the transform bits some animation does not have
    f32 weight = 0.0f;                   // +0x44: of the sum so far
    u8 reserved48[8] = {};               // +0x48
};
static_assert(sizeof(BlendedBone) == 0x50);
static_assert(NN_OFFSETOF(BlendedBone, rotation) == 0x20);
static_assert(NN_OFFSETOF(BlendedBone, invertedFlags) == 0x40);
static_assert(NN_OFFSETOF(BlendedBone, weight) == 0x44);

/// A bone's weight in a mix
struct BlendWeight {
    const SkeletalAnimObj* pAnim = nullptr;   // +0x00: null for a difference
    s32 bone = 0;                             // +0x08
    f32 weight = 0.0f;                        // +0x0c
};
static_assert(sizeof(BlendWeight) == 0x10);

class BlendWeightCallback {
public:
    virtual ~BlendWeightCallback() = default;
    virtual void Adjust(BlendWeight& weight) = 0;   // +0x10
};

/// A pose mixed from several skeletal animations: Clear, then for a set of animations Begin, Add each, End, then ApplyTo
class SkeletalAnimBlender {
public:
    /// How the rotations are mixed
    enum RotationBlend : u32 { RotationBlend_Matrix = 0, RotationBlend_Slerp = 2 };

    struct InitializeArgument {
        u16 boneCount = 0;         // +0x00
        usize memorySize = 0;      // +0x08
        void CalculateMemorySize() { memorySize = sizeof(BlendedBone) * boneCount; }
    };
    void Initialize(const InitializeArgument& arg, void* pMemory);
    void SetBoneCount(u16 count) { m_BoneCount = count; }

    /// No animation yet
    void Clear();
    /// isDifference: what is added are differences, whose scales are factors
    void Begin(bool isDifference, RotationBlend rotationBlend);
    /// An animation at its frame
    void Add(f32 weight, SkeletalAnimObj& anim);
    /// What an animation has more than another, on top of the sum
    void AddDifference(f32 weight, SkeletalAnimObj& anim, SkeletalAnimObj& reference);
    /// Sums become means
    void End();
    void ApplyTo(SkeletonObj& skeleton) const;

    BlendedBone* GetBones() { return m_pBones; }
    const BlendedBone* GetBones() const { return m_pBones; }
    /// Changes the weights per bone; or null
    void SetCallback(BlendWeightCallback* pCallback) { m_pCallback = pCallback; }
    u16 GetBoneCount() const { return m_BoneCount; }
    RotationBlend GetRotationBlend() const { return static_cast<RotationBlend>(m_Flags >> 1 & 3); }

private:
    static constexpr u32 Flag_Difference = 1u << 0;
    static constexpr u32 Flag_RotationBlendMask = 3u << 1;
    static constexpr u32 Flag_Ended = 1u << 3;
    static constexpr u32 Flag_Begun = 1u << 4;
    bool IsSlerp() const { return GetRotationBlend() == RotationBlend_Slerp; }
    f32 GetBoneWeight(f32 weight, const SkeletalAnimObj* pAnim, u32 bone) const;
    void ConvertRotations(RotationBlend to);
    void AddBone(f32 weight, BlendedBone& bone, const BoneAnimResult& result, bool isEuler);
    void AddRotation(f32 weight, BlendedBone& bone, const BoneAnimResult& result, bool isEuler);
    void AddBoneDifference(f32 weight, BlendedBone& bone, const BoneAnimResult& result, bool isEuler, const BoneAnimResult& reference,
                           bool isReferenceEuler, const ResBone& base);

    BlendedBone* m_pBones = nullptr;   // +0x00
    u16 m_Capacity = 0;                // +0x08
    u16 m_BoneCount = 0;               // +0x0a
    u32 m_Flags = 0;                   // +0x0c
    void* m_pMemory = nullptr;         // +0x10
    BlendWeightCallback* m_pCallback = nullptr;   // +0x18
};
static_assert(sizeof(SkeletalAnimBlender) == 0x20);

}  // namespace nn::g3d
