#include "nn/g3d/g3d_SkeletalAnimBlender.h"
#include "nn/util/util_Math.h"

#include <cstring>

#include "nn/g3d/g3d_SkeletonObj.h"

namespace nn::g3d {

namespace {

using nn::util::Float3;
using nn::util::Float4;

constexpr f32 SmallestWeight = 1e-5f;
constexpr f32 AlmostEqual = 0.99999f;   // the cosine from which the arc is a straight line

bool IsZero(f32 weight) { return nn::util::math::fabs(weight) < SmallestWeight; }

f32 Dot3(const Float4& a, const Float4& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
f32 Dot(const Float4& a, const Float4& b) { return Dot3(a, b) + a.w * b.w; }
Float4 Scale(const Float4& v, f32 factor) { return {v.x * factor, v.y * factor, v.z * factor, v.w * factor}; }
Float4 Cross(const Float4& a, const Float4& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f}; }
void AddScaled(Float4& out, const Float4& v, f32 factor) {
    out = {out.x + v.x * factor, out.y + v.y * factor, out.z + v.z * factor, out.w + v.w * factor};
}
void AddScaled(Float4& out, const Float3& v, f32 factor) { AddScaled(out, Float4{v.x, v.y, v.z, 0.0f}, factor); }

Float4 Multiply(const Float4& a, const Float4& b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y + a.y * b.w + a.z * b.x - a.x * b.z,
            a.w * b.z + a.z * b.w + a.x * b.y - a.y * b.x, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

Float4 Inverse(const Float4& q) {
    const Float4 conjugate{-q.x, -q.y, -q.z, q.w};
    const f32 square = Dot(q, q);
    return square == 0.0f ? conjugate : Scale(conjugate, 1.0f / square);
}

Float4 Slerp(const Float4& a, const Float4& b, f32 t) {
    const f32 dot = Dot(a, b);
    const f32 cosine = nn::util::math::fabs(dot);
    f32 weightA = 1.0f - t;
    f32 weightB = t;
    if (cosine <= AlmostEqual) {
        const f32 angle = nn::util::math::acos(cosine);
        const f32 factor = 1.0f / nn::util::math::sin(angle);
        weightA = nn::util::math::sin(weightA * angle) * factor;
        weightB = nn::util::math::sin(weightB * angle) * factor;
    }
    Float4 result = Scale(a, weightA);
    AddScaled(result, b, dot < 0.0f ? -weightB : weightB);
    return result;
}

/// Row i of the rotation whose columns are these
Float4 GetRow(const Float4 (&columns)[3], s32 row) {
    const auto at = [&](const Float4& column) { return row == 0 ? column.x : row == 1 ? column.y : column.z; };
    return {at(columns[0]), at(columns[1]), at(columns[2]), 0.0f};
}

struct Rotation {
    Float4 rows[3];
};

/// The rotation next to two rows; the second row is kept. false: they span no plane
bool Orthonormalize(Rotation& out, const Float4& row0, const Float4& row1) {
    const f32 square1 = Dot(row1, row1);
    if (square1 == 0.0f) return false;
    const Float4 normal = Cross(row0, row1);
    const f32 square2 = Dot(normal, normal);
    if (square2 == 0.0f) return false;
    out.rows[1] = Scale(row1, 1.0f / nn::util::math::sqrt(square1));
    out.rows[2] = Scale(normal, 1.0f / nn::util::math::sqrt(square2));
    out.rows[0] = Cross(out.rows[1], out.rows[2]);
    return true;
}

/// From the largest of the four
Float4 ToQuaternion(const Float4 (&rows)[3]) {
    const f32 xx = rows[0].x, yy = rows[1].y, zz = rows[2].z;
    const f32 squareX = 1.0f + xx - yy - zz;
    const f32 squareY = 1.0f - xx + yy - zz;
    const f32 squareZ = 1.0f - xx - yy + zz;
    const f32 squareW = 1.0f + xx + yy + zz;
    const f32 sumXY = rows[0].y + rows[1].x, sumXZ = rows[0].z + rows[2].x, sumYZ = rows[1].z + rows[2].y;
    const f32 differenceX = rows[2].y - rows[1].z, differenceY = rows[0].z - rows[2].x, differenceZ = rows[1].x - rows[0].y;
    f32 largest = squareX;
    Float4 q{squareX, sumXY, sumXZ, differenceX};
    if (squareY >= largest) largest = squareY, q = {sumXY, squareY, sumYZ, differenceY};
    if (squareZ >= largest) largest = squareZ, q = {sumXZ, sumYZ, squareZ, differenceZ};
    if (squareW >= largest) q = {differenceX, differenceY, differenceZ, squareW};
    const f32 square = Dot(q, q);
    return square == 0.0f ? Float4{0.0f, 0.0f, 0.0f, 0.0f} : Scale(q, 1.0f / nn::util::math::sqrt(square));
}

Float4 ToQuaternion(const Float4& rotation, bool isEuler) {
    if (!isEuler) return rotation;
    Float4 columns[3];
    SkeletonObj::CalculateRotation(columns, rotation, true);
    const Float4 rows[3] = {GetRow(columns, 0), GetRow(columns, 1), GetRow(columns, 2)};
    return ToQuaternion(rows);
}

constexpr Float4 NoRotation{0.0f, 0.0f, 0.0f, 1.0f};
constexpr u32 QuaternionMode = 1u << 20;   // in BoneAnimResult::flags

/// A bone as the skeleton's file has it
BoneAnimResult MakeBaseResult(const ResBone& bone) {
    BoneAnimResult result;
    result.flags = static_cast<u32>(bone.flags & ResBone::TransformMask) << 16;
    if (bone.GetRotationMode() == ResBone::RotationMode_Quaternion) result.flags |= QuaternionMode;
    result.scale = bone.scale;
    result.rotation = bone.rotation;
    result.translation = bone.translation;
    return result;
}

}  // namespace

void SkeletalAnimBlender::Initialize(const InitializeArgument& arg, void* pMemory) {
    m_pMemory = pMemory;
    m_pBones = static_cast<BlendedBone*>(pMemory);
    m_Capacity = arg.boneCount;
    m_BoneCount = arg.boneCount;
}

void SkeletalAnimBlender::Clear() {
    m_Flags |= Flag_Ended;
    for (u32 i = 0; i < m_BoneCount; ++i) m_pBones[i] = BlendedBone{};
}

void SkeletalAnimBlender::Begin(bool isDifference, RotationBlend rotationBlend) {
    if (GetRotationBlend() != rotationBlend) ConvertRotations(rotationBlend);
    m_Flags = (isDifference ? Flag_Difference : 0) | static_cast<u32>(rotationBlend) << 1 | Flag_Begun;
}

void SkeletalAnimBlender::ConvertRotations(RotationBlend to) {
    for (u32 i = 0; i < m_BoneCount; ++i) {
        BlendedBone& bone = m_pBones[i];
        if (IsZero(bone.weight)) continue;
        if (to == RotationBlend_Slerp) {
            Rotation rotation;
            if (Orthonormalize(rotation, bone.rotation[0], bone.rotation[1])) bone.rotation[0] = ToQuaternion(rotation.rows);
        } else {
            Float4 columns[3];
            SkeletonObj::CalculateRotation(columns, bone.rotation[0], false);
            bone.rotation[0] = GetRow(columns, 0);
            bone.rotation[1] = GetRow(columns, 1);
        }
    }
}

f32 SkeletalAnimBlender::GetBoneWeight(f32 weight, const SkeletalAnimObj* pAnim, u32 bone) const {
    if (m_pCallback == nullptr) return weight;
    BlendWeight boneWeight{pAnim, static_cast<s32>(bone), weight};
    m_pCallback->Adjust(boneWeight);
    return boneWeight.weight;
}

void SkeletalAnimBlender::Add(f32 weight, SkeletalAnimObj& anim) {
    if (IsZero(weight)) return;
    m_Flags &= ~Flag_Ended;
    anim.Calculate();
    const AnimBindTable& bind = anim.GetBind();
    for (u32 i = 0; i < bind.animCount; ++i) {
        const u32 bone = bind.GetTarget(i);
        if (!bind.IsApplied(i) || bone == AnimBindTable::NoTarget) continue;
        const f32 boneWeight = GetBoneWeight(weight, &anim, bone);
        if (!IsZero(boneWeight)) AddBone(boneWeight, m_pBones[bone], anim.GetResult(i), anim.IsEuler(i));
    }
}

void SkeletalAnimBlender::AddRotation(f32 weight, BlendedBone& bone, const BoneAnimResult& result, bool isEuler) {
    if (!IsSlerp()) {
        Float4 columns[3];
        SkeletonObj::CalculateRotation(columns, result.rotation, isEuler);
        AddScaled(bone.rotation[0], GetRow(columns, 0), weight);
        AddScaled(bone.rotation[1], GetRow(columns, 1), weight);
        return;
    }
    const Float4 rotation = ToQuaternion(result.rotation, isEuler);
    bone.rotation[0] = bone.weight == 0.0f ? rotation : Slerp(bone.rotation[0], rotation, weight / (weight + bone.weight));
}

void SkeletalAnimBlender::AddBone(f32 weight, BlendedBone& bone, const BoneAnimResult& result, bool isEuler) {
    AddRotation(weight, bone, result, isEuler);
    if (m_Flags & Flag_Difference) {
        const Float4 scale = IsZero(bone.weight) ? Float4{1.0f, 1.0f, 1.0f, 0.0f} : bone.scale;
        bone.scale = {nn::util::math::pow(result.scale.x, weight) * scale.x, nn::util::math::pow(result.scale.y, weight) * scale.y,
                      nn::util::math::pow(result.scale.z, weight) * scale.z, 0.0f};
    } else {
        AddScaled(bone.scale, result.scale, weight);
    }
    AddScaled(bone.translation, result.translation, weight);
    bone.invertedFlags |= ~result.flags;
    bone.weight += weight;
}

void SkeletalAnimBlender::AddDifference(f32 weight, SkeletalAnimObj& anim, SkeletalAnimObj& reference) {
    if (IsZero(weight)) return;
    m_Flags &= ~Flag_Ended;
    anim.Calculate();
    reference.Calculate();
    const AnimBindTable& bind = anim.GetBind();
    const AnimBindTable& referenceBind = reference.GetBind();
    for (u32 i = 0; i < bind.animCount; ++i) {
        const u32 bone = bind.GetTarget(i);
        if (!bind.IsApplied(i) || bone == AnimBindTable::NoTarget) continue;
        const u32 other = referenceBind.GetAnim(bone);
        if (other == AnimBindTable::NoTarget || !referenceBind.IsCalculated(other) || !referenceBind.IsApplied(other)) continue;
        const f32 boneWeight = GetBoneWeight(weight, nullptr, bone);
        if (m_pCallback != nullptr && IsZero(boneWeight)) continue;
        AddBoneDifference(boneWeight, m_pBones[bone], anim.GetResult(i), anim.IsEuler(i), reference.GetResult(other), reference.IsEuler(other),
                          anim.GetSkeleton()->pBones[bone]);
    }
}

void SkeletalAnimBlender::AddBoneDifference(f32 weight, BlendedBone& bone, const BoneAnimResult& result, bool isEuler,
                                            const BoneAnimResult& reference, bool isReferenceEuler, const ResBone& base) {
    if (IsZero(bone.weight)) {
        const BoneAnimResult baseResult = MakeBaseResult(base);
        AddBone(1.0f, bone, baseResult, (baseResult.flags & ResBoneAnim::RotationModeMask) == 0);
        bone.weight = 0.0f;
    }

    BoneAnimResult difference;
    difference.flags = (result.flags & ~ResBoneAnim::RotationModeMask) | QuaternionMode;
    difference.scale = {1.0f / reference.scale.x * result.scale.x, 1.0f / reference.scale.y * result.scale.y,
                        1.0f / reference.scale.z * result.scale.z};
    difference.translation = {result.translation.x - reference.translation.x, result.translation.y - reference.translation.y,
                              result.translation.z - reference.translation.z};
    difference.rotation = Multiply(Inverse(ToQuaternion(reference.rotation, isReferenceEuler)), ToQuaternion(result.rotation, isEuler));

    Float4 current = bone.rotation[0];
    if (!IsSlerp()) {
        Rotation rotation;
        current = Orthonormalize(rotation, bone.rotation[0], bone.rotation[1]) ? ToQuaternion(rotation.rows) : NoRotation;
    }
    difference.rotation = Multiply(current, difference.rotation);

    m_Flags &= ~Flag_Ended;
    if (IsSlerp()) {
        const f32 weightBefore = bone.weight;
        bone.weight = 1.0f - weight;
        if (!IsZero(weight)) AddBone(weight, bone, difference, false);
        bone.weight = weightBefore + weight;
    } else {
        bone.rotation[0] = Scale(bone.rotation[0], 1.0f - weight);
        bone.rotation[1] = Scale(bone.rotation[1], 1.0f - weight);
        if (!IsZero(weight)) AddBone(weight, bone, difference, false);
    }
}

void SkeletalAnimBlender::End() {
    for (u32 i = 0; i < m_BoneCount; ++i) {
        BlendedBone& bone = m_pBones[i];
        if (IsZero(bone.weight)) continue;
        if ((m_Flags & Flag_Difference) == 0 && !IsZero(bone.weight - 1.0f)) {
            const f32 factor = 1.0f / bone.weight;
            bone.scale = Scale(bone.scale, factor);
            bone.translation = Scale(bone.translation, factor);
        }
        bone.weight = 1.0f;
    }
    m_Flags = (m_Flags & ~(Flag_Ended | Flag_Begun)) | Flag_Ended;
}

void SkeletalAnimBlender::ApplyTo(SkeletonObj& skeleton) const {
    for (u32 i = 0; i < m_BoneCount; ++i) {
        const BlendedBone& bone = m_pBones[i];
        if (IsZero(bone.weight)) continue;
        BoneBillboardState& state = skeleton.GetLocal(i);
        state.flags = ((state.flags & ~ResBoneAnim::TransformMask) | (bone.invertedFlags & ResBoneAnim::TransformMask)) ^ ResBoneAnim::TransformMask;
        state.scale = bone.scale;
        state.translation = bone.translation;
        if (IsSlerp()) {
            SkeletonObj::CalculateRotation(state.rotation, bone.rotation[0], false);
            continue;
        }
        Rotation rotation;
        if (!Orthonormalize(rotation, bone.rotation[0], bone.rotation[1])) continue;
        const Float4 (&rows)[3] = rotation.rows;
        state.rotation[0] = {rows[0].x, rows[1].x, rows[2].x, 0.0f};
        state.rotation[1] = {rows[0].y, rows[1].y, rows[2].y, 0.0f};
        state.rotation[2] = {rows[0].z, rows[1].z, rows[2].z, 0.0f};
        state.translation.w = 0.0f;
    }
}

}  // namespace nn::g3d
