#include "nn/g3d/g3d_AnimObj.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "nn/util/util_BitArray.h"
#include "nn/util/util_BitUtil.h"

namespace nn::g3d {

namespace {

constexpr f32 NoFrame = agl::CurveCache::NoFrame;

usize GetBitsSize(usize bits) { return sizeof(u32) * nn::util::DivideUp(bits, nn::util::BitArray::BitsPerWord); }

s32 FindName(const nn::util::ResDic* pDic, const nn::util::ResString& name) {
    return pDic ? pDic->FindIndex(name.text, name.length) : nn::util::ResDic::Npos;
}

void SetBit(u32* pBits, u32 index, bool on) {
    u32& word = pBits[index / nn::util::BitArray::BitsPerWord];
    const u32 bit = 1u << index % nn::util::BitArray::BitsPerWord;
    word = on ? word | bit : word & ~bit;
}

agl::CurveCache MakeEmptyCache() {
    agl::CurveCache cache{};
    cache.start = NoFrame;
    return cache;
}

}  // namespace

f32 PlayOnce(f32 frame, f32 start, f32 end, u64) {
    if (!(frame < end)) return end;
    return frame < start ? start : frame;
}

f32 PlayLoop(f32 frame, f32 start, f32 end, u64) {
    const f32 length = end - start;
    if (frame >= end) {
        if (length == 0.0f) return start;
        const f32 past = frame - end;
        return start + (past - length * static_cast<f32>(static_cast<s32>(past / length)));
    }
    if (frame < start) {
        if (length == 0.0f) return start;
        const f32 before = start - frame;
        return end - (before - length * static_cast<f32>(static_cast<s32>(before / length)));
    }
    return frame;
}

void AnimFrameCtrl::Initialize(s32 frameCount, bool loop) {
    value = 0.0f;
    unk04 = 0.0f;
    unk08 = static_cast<f32>(frameCount);
    step = 1.0f;
    pFunction = loop ? PlayLoop : PlayOnce;
    functionArg = 0;
}

void AnimContextTable::Reset() {
    lastFrame = NoFrame;
    if (count > capacity) return;
    for (s32 i = 0; i < count; ++i) {
        pContexts[i].start = NoFrame;
        pContexts[i].valid = 0;
    }
}

void AnimBindTable::Clear(u32 targets) {
    targetCount = static_cast<u16>(targets);
    std::fill_n(pTable, nn::util::Max(animCount, targetCount), ~0u);
}

void AnimBindTable::BindAll(const u16* pTargets) {
    for (u32 i = 0; i < animCount; ++i) {
        if (pTargets[i] < NoTarget) Bind(i, pTargets[i]);
    }
}

void ModelAnimObj::InitializeTables(const MemoryBlock& bind, s32 bindCount, const MemoryBlock& context, s32 curveCount,
                                    const MemoryBlock& result, void* pMemory) {
    m_pMemory = pMemory;
    m_Bind.Initialize(bind.Get<u32>(pMemory), bindCount);
    m_Contexts.Initialize(context.Get<agl::CurveCache>(pMemory), curveCount);
    m_pResult = result.Get<void>(pMemory);
}

void ModelAnimObj::SetFile(s32 frameCount, bool loop, u16 animCount, s32 curveCount) {
    m_Bind.isBound = 0;
    m_FrameCtrl.Initialize(frameCount, loop);
    m_Bind.animCount = animCount;
    m_Contexts.count = curveCount;
    m_Contexts.Reset();
}

// ---- Skeletal animations ------------------------------------------------------

void SkeletalAnimObj::InitializeArgument::CalculateMemorySize() {
    layout.Reset();
    result.SetSize(ResultSize * static_cast<usize>(boneAnimCount), 8);
    bind.SetSize(sizeof(u32) * static_cast<usize>(GetBindCount(boneCount, boneAnimCount)), 8);
    contexts.SetSize(context && contextAllowed ? sizeof(agl::CurveCache) * static_cast<usize>(curveCount) : 0, 8);
    retargets.SetSize(retarget ? RetargetSize * static_cast<usize>(boneAnimCount) : 0, 0x10);
    layout.Append(result);
    layout.Append(bind);
    layout.Append(contexts);
    layout.Append(retargets);
}

void SkeletalAnimObj::Initialize(const InitializeArgument& arg, void* pMemory) {
    m_pRes = nullptr;
    InitializeTables(arg.bind, GetBindCount(arg.boneCount, arg.boneAnimCount), arg.contexts, arg.curveCount, arg.result, pMemory);
    m_ResultCount = arg.boneAnimCount;
    m_pRetargets = arg.retargets.Get<void>(pMemory);
}

void SkeletalAnimObj::SetResource(const ResSkeletalAnim& res) {
    m_pRes = &res;
    m_pBoneAnims = res.pBoneAnims;
    SetFile(res.frameCount, (res.flags & AnimFileFlag::Loop) != 0, res.boneAnimCount, res.curveCount);
}

u32 SkeletalAnimObj::BindBones(const ResSkeleton& skeleton) {
    m_Bind.Clear(skeleton.boneCount);
    u32 result = 0;
    for (u32 i = 0; i < m_Bind.animCount; ++i) {
        const char* pName = m_pBoneAnims[i].pName->text;
        const s32 bone = skeleton.pBoneDic ? skeleton.pBoneDic->FindIndex(pName, static_cast<u32>(std::strlen(pName))) : nn::util::ResDic::Npos;
        if (bone >= 0) m_Bind.Bind(i, IsMirrored(static_cast<u32>(bone)) ? static_cast<u32>(skeleton.GetMirrorBone(bone)) : static_cast<u32>(bone));
        result |= bone >= 0 ? AnimBindResult::Bound : AnimBindResult::NotFound;
    }
    SetBound();
    return result;
}

u32 SkeletalAnimObj::Bind(const BindArgument& arg) {
    m_pSkeleton = arg.pSkeleton;
    m_Modes &= ~RetargetModeMask;
    if (arg.isMirrored) m_Modes |= RetargetMode_Mirrored;
    u32 result = BindBones(*m_pSkeleton);
    if (arg.isRetargeted && arg.pMadeFor != arg.pSkeleton) {
        m_Modes |= RetargetMode_Retargeted;
        result = MakeRetargets(*arg.pMadeFor);
    }
    InitResult(*m_pSkeleton);
    return result;
}

namespace {

f32 GetLength(const nn::util::Float3& v) { return nn::util::math::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

/// The quaternion that turns and scales one vector into another
nn::util::Float4 MakeRetarget(const nn::util::Float3& from, const nn::util::Float3& to) {
    const f32 fromLength = GetLength(from);
    const f32 toLength = GetLength(to);
    if (fromLength == 0.0f || toLength == 0.0f) return {0.0f, 0.0f, 0.0f, 1.0f};
    const f32 size = nn::util::math::sqrt(toLength / fromLength);   // (its square scales)
    const nn::util::Float3 a{from.x / fromLength, from.y / fromLength, from.z / fromLength};
    const nn::util::Float3 b{to.x / toLength, to.y / toLength, to.z / toLength};
    const f32 square = 2.0f * (a.x * b.x + a.y * b.y + a.z * b.z + 1.0f);
    constexpr f32 Epsilon = 1.1920929e-07f;
    if (square >= Epsilon) {
        const f32 root = nn::util::math::sqrt(square);
        const f32 factor = size / root;
        return {(a.y * b.z - a.z * b.y) * factor, (a.z * b.x - a.x * b.z) * factor, (a.x * b.y - a.y * b.x) * factor, 0.5f * root * size};
    }
    // (half a turn, about an axis across)
    const nn::util::Float3 axis = nn::util::math::fabs(a.x) > nn::util::math::fabs(a.y) ? nn::util::Float3{-a.z, 0.0f, a.x} : nn::util::Float3{0.0f, a.z, -a.y};
    const f32 factor = size / GetLength(axis);
    return {axis.x * factor, axis.y * factor, axis.z * factor, 0.0f};
}

/// The Euler angles (about x, then y, then z) of a quaternion
nn::util::Float3 GetAngles(const nn::util::Float4& q) {
    const f32 sine = 2.0f * (q.w * q.y - q.x * q.z);
    const f32 cosine = nn::util::math::sqrt(nn::util::Max(0.0f, 1.0f - sine * sine));
    return {nn::util::math::atan2(2.0f * (q.y * q.z + q.x * q.w), q.w * q.w - q.x * q.x - q.y * q.y + q.z * q.z), nn::util::math::atan2(sine, cosine),
            nn::util::math::atan2(2.0f * (q.x * q.y + q.w * q.z), q.w * q.w + q.x * q.x - q.y * q.y - q.z * q.z)};
}

nn::util::Float4 MakeQuaternion(const nn::util::Float3& angles) {
    const f32 sinX = nn::util::math::sin(angles.x * 0.5f), cosX = nn::util::math::cos(angles.x * 0.5f);
    const f32 sinY = nn::util::math::sin(angles.y * 0.5f), cosY = nn::util::math::cos(angles.y * 0.5f);
    const f32 sinZ = nn::util::math::sin(angles.z * 0.5f), cosZ = nn::util::math::cos(angles.z * 0.5f);
    return {cosZ * (sinX * cosY) - sinZ * (cosX * sinY), sinX * cosY * sinZ + cosZ * (cosX * sinY),
            sinZ * (cosX * cosY) - cosZ * (sinX * sinY), sinX * sinY * sinZ + cosZ * (cosX * cosY)};
}

constexpr f32 HalfTurn = 3.1415927f;

/// Changes the angles of a rotation, whichever form it is in
template <class Change>
void ChangeAngles(BoneAnimResult& result, Change change) {
    if ((result.flags & ResBoneAnim::RotationModeMask) == 0) {
        nn::util::Float3 angles{result.rotation.x, result.rotation.y, result.rotation.z};
        change(angles);
        result.rotation.x = angles.x, result.rotation.y = angles.y, result.rotation.z = angles.z;
    } else {
        nn::util::Float3 angles = GetAngles(result.rotation);
        change(angles);
        result.rotation = MakeQuaternion(angles);
    }
}

enum MirrorPlane : u32 { MirrorPlane_X, MirrorPlane_Y, MirrorPlane_Z };

void MirrorRotation1(BoneAnimResult& result, u32 plane) {
    nn::util::Float4& r = result.rotation;
    if (plane == MirrorPlane_Y) {
        if ((result.flags & ResBoneAnim::RotationModeMask) == 0) {
            r.x = -r.x, r.z = HalfTurn - r.z;
        } else {
            r = {r.y, r.x, r.w, r.z};
        }
    } else if (plane == MirrorPlane_Z) {
        ChangeAngles(result, [](nn::util::Float3& a) { a.x = HalfTurn - a.x, a.z = HalfTurn - a.z; });
    }
}

void MirrorRotation3(BoneAnimResult& result, u32 plane) {
    nn::util::Float4& r = result.rotation;
    if (plane == MirrorPlane_X) {
        ChangeAngles(result, [](nn::util::Float3& a) { a.x += HalfTurn, a.y = -a.y, a.z = -a.z; });
    } else if (plane == MirrorPlane_Y) {
        ChangeAngles(result, [](nn::util::Float3& a) { a.y += HalfTurn, a.z = -a.z; });
    } else if ((result.flags & ResBoneAnim::RotationModeMask) == 0) {
        r.z += HalfTurn;
    } else {
        r = {-r.y, r.x, r.w, -r.z};
    }
}

void MirrorRotation(BoneAnimResult& result, u32 plane, u32 mode) {
    nn::util::Float4& r = result.rotation;
    switch (mode) {
    case ResBone::MirrorMode_Plane: r.y = -r.y, r.z = -r.z; break;
    case ResBone::MirrorMode_1: MirrorRotation1(result, plane); break;
    case ResBone::MirrorMode_2:
        if (plane == MirrorPlane_Y) r.x = -r.x, r.z = -r.z;
        if (plane == MirrorPlane_Z) r.x = -r.x, r.y = -r.y;
        break;
    case ResBone::MirrorMode_3: MirrorRotation3(result, plane); break;
    default: break;
    }
}

void MirrorTranslation(BoneAnimResult& result, u32 plane, u32 mode) {
    nn::util::Float3& t = result.translation;
    if (mode == ResBone::MirrorMode_Translation) {
        t = {-t.x, -t.y, -t.z};
    } else if (mode == ResBone::MirrorMode_Plane) {
        t.x = -t.x;
    } else if (plane == MirrorPlane_X) {
        if (mode == ResBone::MirrorMode_3) t.x = -t.x;
    } else if (mode == ResBone::MirrorMode_1) {
        t.x = -t.x;
    } else if (plane == MirrorPlane_Y) {
        t.y = -t.y;
    } else {
        t.z = -t.z;
    }
}

}  // namespace

u32 SkeletalAnimObj::MakeRetargets(const ResSkeleton& madeFor) {
    u32 result = 0;
    for (u32 i = 0; i < m_Bind.animCount; ++i) {
        GetRetargets()[i] = {0.0f, 0.0f, 0.0f, 1.0f};
        const char* pName = m_pBoneAnims[i].pName->text;
        s32 bone = madeFor.pBoneDic ? madeFor.pBoneDic->FindIndex(pName, static_cast<u32>(std::strlen(pName))) : nn::util::ResDic::Npos;
        const u32 target = m_Bind.GetTarget(i);
        if (bone < 0 || target == AnimBindTable::NoTarget) {
            result |= AnimBindResult::NotFound;
            continue;
        }
        if ((m_Modes & RetargetMode_Mirrored) != 0 && madeFor.GetMirrorBone(static_cast<u32>(bone)) >= 0) bone = madeFor.GetMirrorBone(static_cast<u32>(bone));
        result |= AnimBindResult::Bound;
        GetRetargets()[i] = MakeRetarget(madeFor.pBones[bone].translation, m_pSkeleton->pBones[target].translation);
    }
    return result;
}

void SkeletalAnimObj::RetargetTranslation(u32 i) {
    const nn::util::Float4& q = GetRetargets()[i];
    nn::util::Float3& t = GetResults()[i].translation;
    // (q t, then times q's conjugate)
    const f32 x = q.w * t.x + q.y * t.z - q.z * t.y;
    const f32 y = q.w * t.y + q.z * t.x - q.x * t.z;
    const f32 z = q.w * t.z + q.x * t.y - q.y * t.x;
    const f32 w = q.x * t.x + q.y * t.y + q.z * t.z;
    t = {w * q.x + x * q.w - y * q.z + z * q.y, w * q.y + y * q.w - z * q.x + x * q.z, w * q.z + z * q.w - x * q.y + y * q.x};
}

void SkeletalAnimObj::Mirror(u32 i, u32 bone, bool rotation, bool translation) {
    const u32 plane = m_pSkeleton->GetMirrorPlane();
    const u32 mode = m_pSkeleton->pBones[bone].GetMirrorMode();
    if (rotation) MirrorRotation(GetResults()[i], plane, mode);
    if (translation) MirrorTranslation(GetResults()[i], plane, mode);
}

u32 SkeletalAnimObj::Bind(const ResModel& res) {
    m_pSkeleton = res.pSkeleton;
    m_Modes &= ~RetargetModeMask;
    const u32 result = BindBones(*m_pSkeleton);
    InitResult(*m_pSkeleton);
    return result;
}

u32 SkeletalAnimObj::BindModel(ModelObj& model) {
    m_pSkeleton = model.GetSkeleton()->GetResource();
    m_Modes &= ~RetargetModeMask;
    const u32 result = BindBones(*m_pSkeleton);
    InitResult(*m_pSkeleton);
    return result;
}

void SkeletalAnimObj::BindFast(const ResModel& res) {
    m_Modes &= ~RetargetModeMask;
    m_Bind.Clear(res.pSkeleton->boneCount);
    m_Bind.BindAll(m_pRes->pBindIndices);
    m_pSkeleton = res.pSkeleton;
    SetBound();
    InitResult(*m_pSkeleton);
}

namespace {

/// The values a file has for a bone, else the bone's own, else none
void SetBaseValue(BoneAnimResult& result, const ResBoneAnim& anim, const ResBone* pBone) {
    const f32* pValues = anim.pBaseValues;
    result.flags = anim.flags & ResBoneAnim::TransformMask;
    if (anim.flags & ResBoneAnim::Flag_Scale) {
        result.scale = {pValues[0], pValues[1], pValues[2]};
        pValues += 3;
    } else {
        result.scale = pBone ? pBone->scale : nn::util::Float3{1.0f, 1.0f, 1.0f};
    }

    if (anim.flags & ResBoneAnim::Flag_Rotation) {
        result.rotation = {pValues[0], pValues[1], pValues[2], pValues[3]};
        result.flags |= anim.flags & ResBoneAnim::RotationModeMask;
        pValues += 4;
    } else if (pBone == nullptr) {
        result.rotation = {0.0f, 0.0f, 0.0f, 1.0f};
        result.flags |= anim.flags & ResBoneAnim::RotationModeMask;
    } else {
        constexpr u32 QuaternionMode = 1u << 20;
        result.rotation = pBone->rotation;
        if (pBone->GetRotationMode() == ResBone::RotationMode_Quaternion) result.flags |= QuaternionMode;
    }

    if (anim.flags & ResBoneAnim::Flag_Translation) {
        result.translation = {pValues[0], pValues[1], pValues[2]};
    } else {
        result.translation = pBone ? pBone->translation : nn::util::Float3{0.0f, 0.0f, 0.0f};
    }
}

template <typename T>
void SetResultValue(BoneAnimResult& result, u32 offset, const T& value) {
    std::memcpy(reinterpret_cast<u8*>(&result) + offset, &value, sizeof(value));
}

/// The curves of a bone at a frame; pCaches: their kept places, or null
void CalculateBone(BoneAnimResult& result, const ResBoneAnim& anim, agl::CurveCache* pCaches, f32 frame) {
    for (u32 i = 0; i < anim.curveCount; ++i) {
        const agl::ResAnimCurve& curve = anim.pCurves[i];
        agl::CurveCache empty = MakeEmptyCache();
        agl::CurveCache& cache = pCaches ? pCaches[i] : empty;
        if (i == 0 && curve.IsRotation()) {
            SetResultValue(result, curve.targetOffset, curve.EvalRotation(cache, frame));
        } else {
            SetResultValue(result, curve.targetOffset, curve.EvalFloat(cache, frame));
        }
    }
}

}  // namespace

void SkeletalAnimObj::InitResult(const ResSkeleton& skeleton) {
    bool hasQuaternion = false;
    bool hasEuler = false;
    for (u32 i = 0; i < m_Bind.animCount; ++i) {
        BoneAnimResult& result = GetResults()[i];
        const u32 bone = m_Bind.GetTarget(i);
        if (bone != AnimBindTable::NoTarget) {
            const u32 flags = m_pBoneAnims[i].flags;
            SetBaseValue(result, m_pBoneAnims[i], &skeleton.pBones[bone]);
            // (what has curves follows with them)
            const bool rotation = (flags & ResBoneAnim::Flag_Rotation) != 0 && (flags & ResBoneAnim::Flag_RotationCurves) == 0;
            const bool translation = (flags & ResBoneAnim::Flag_Translation) != 0 && (flags & ResBoneAnim::Flag_TranslationCurves) == 0;
            if (IsMirrored(bone)) Mirror(i, bone, rotation, translation);
            if (IsRetargeted() && translation) RetargetTranslation(i);
        }
        const bool isEuler = (result.flags & ResBoneAnim::RotationModeMask) == 0;
        hasEuler |= isEuler;
        hasQuaternion |= !isEuler;
    }
    u32 kind = RotationKind_Euler;
    if (hasQuaternion) kind = hasEuler ? RotationKind_PerBone : RotationKind_Quaternion;
    m_Modes = (m_Modes & ~RotationKindMask) | kind << RotationKindShift;
}

void SkeletalAnimObj::ClearResult() {
    for (u32 i = 0; i < m_Bind.animCount; ++i) SetBaseValue(GetResults()[i], m_pBoneAnims[i], nullptr);
}

/// Changes need the values before: what curves do not set again is put back first
void SkeletalAnimObj::CalculateAnim(u32 i, agl::CurveCache* pCaches) {
    const ResBoneAnim& anim = m_pBoneAnims[i];
    BoneAnimResult& result = GetResults()[i];
    const u32 bone = m_Bind.GetTarget(i);
    const bool mirrored = IsMirrored(bone);
    const bool rotation = (anim.flags & ResBoneAnim::Flag_RotationCurves) != 0;
    const bool translation = (anim.flags & ResBoneAnim::Flag_TranslationCurves) != 0;
    if (mirrored && rotation && m_pSkeleton->pBones[bone].GetMirrorMode() != ResBone::MirrorMode_Translation) {
        const f32* pValues = anim.pBaseValues + (anim.flags & ResBoneAnim::Flag_Scale ? 3 : 0);
        result.rotation.x = pValues[0], result.rotation.y = pValues[1], result.rotation.z = pValues[2];
    }
    if (translation && (mirrored || IsRetargeted())) {
        const f32* pValues = anim.pBaseValues + anim.baseTranslation;
        result.translation = {pValues[0], pValues[1], pValues[2]};
    }
    CalculateBone(result, anim, pCaches, m_FrameCtrl.value);
    if (mirrored) Mirror(i, bone, rotation, translation);
    if (IsRetargeted() && translation) RetargetTranslation(i);
}

void SkeletalAnimObj::Calculate() {
    if (IsFrameCalculated()) return;
    u32 firstContext = 0;
    for (u32 i = 0; i < m_Bind.animCount; ++i) {
        if (m_Bind.IsCalculated(i)) CalculateAnim(i, m_Contexts.IsUsed() ? m_Contexts.pContexts + firstContext : nullptr);
        firstContext += m_pBoneAnims[i].curveCount;
    }
    m_Contexts.lastFrame = m_FrameCtrl.value;
}

void SkeletalAnimObj::ApplyTo(ModelObj& model) const { ApplyTo(*model.GetSkeleton()); }

bool SkeletalAnimObj::IsEuler(u32 i) const {
    const u32 kind = (m_Modes & RotationKindMask) >> RotationKindShift;
    if (kind == RotationKind_PerBone) return (GetResults()[i].flags & ResBoneAnim::RotationModeMask) == 0;
    return kind == RotationKind_Euler;
}


void SkeletalAnimObj::ApplyTo(SkeletonObj& skeleton) const {
    for (u32 i = 0; i < m_Bind.animCount; ++i) {
        const u32 bone = m_Bind.GetTarget(i);
        if (!m_Bind.IsApplied(i) || bone == AnimBindTable::NoTarget) continue;
        const BoneAnimResult& result = GetResults()[i];
        skeleton.SetLocal(bone, result.flags & ResBoneAnim::TransformMask, result.scale, result.rotation, IsEuler(i), result.translation);
    }
}

// ---- Material animations ------------------------------------------------------

void MaterialAnimObj::InitializeArgument::CalculateMemorySize() {
    layout.Reset();
    result.SetSize(sizeof(f32) * static_cast<usize>(curveCount), 8);
    bind.SetSize(sizeof(u32) * static_cast<usize>(GetBindCount(materialCount, materialAnimCount)), 8);
    subBind.SetSize(nn::util::AlignUp(sizeof(u16) * static_cast<usize>(subBindCount), sizeof(u32)), 8);
    contexts.SetSize(context && contextAllowed ? sizeof(agl::CurveCache) * static_cast<usize>(curveCount) : 0, 8);
    textures.SetSize(sizeof(void*) * static_cast<usize>(textureCount), 8);
    textureDescriptors.SetSize(sizeof(u64) * static_cast<usize>(textureCount), 8);
    layout.Append(result);
    layout.Append(bind);
    layout.Append(subBind);
    layout.Append(contexts);
    layout.Append(textures);
    layout.Append(textureDescriptors);
}

void MaterialAnimObj::Initialize(const InitializeArgument& arg, void* pMemory) {
    m_pRes = nullptr;
    InitializeTables(arg.bind, GetBindCount(arg.materialCount, arg.materialAnimCount), arg.contexts, arg.curveCount, arg.result,
                     pMemory);
    m_MaterialAnimCount = arg.materialAnimCount;
    m_SubBindCount = arg.subBindCount;
    m_TextureCount = arg.textureCount;
    m_CurveCount = arg.curveCount;
    m_pSubBind = arg.subBind.Get<u16>(pMemory);
    m_ppTextures = arg.textures.Get<const nn::gfx::TextureView*>(pMemory);
    m_pTextureDescriptors = arg.textureDescriptors.Get<u64>(pMemory);
}

void MaterialAnimObj::SetResource(const ResMaterialAnim& res) {
    m_pRes = &res;
    m_pMaterialAnims = res.pMaterialAnims;
    SetFile(res.frameCount, (res.flags & AnimFileFlag::Loop) != 0, res.materialAnimCount, res.curveCount);
    for (u32 i = 0; i < res.textureCount; ++i) {
        m_ppTextures[i] = res.ppTextures[i];
        m_pTextureDescriptors[i] = res.pTextureDescriptors[i];
    }
}

u32 MaterialAnimObj::BindParams(const agl::ResPerMaterialAnim& anim, const ResMaterial& material, u32 firstSub) {
    u16* pSub = m_pSubBind + firstSub;
    u32 result = 0;
    const auto add = [&](s32 index) {
        *pSub++ = static_cast<u16>(index);
        result |= index >= 0 ? AnimBindResult::Bound : AnimBindResult::NotFound;
    };
    const ResShaderParamTable* pTable = material.GetParamTable();
    for (u32 i = 0; i < anim.paramCount; ++i) add(FindName(pTable ? pTable->GetParamDic() : nullptr, *anim.pParamAnims[i].pName));
    for (u32 i = 0; i < anim.patternCount; ++i) add(FindName(material.GetSamplerDic(), *anim.pPatternInfos[i].pName));
    return result;
}

u32 MaterialAnimObj::BindMaterial(u32 index, s32 target, const ResMaterial& material, u32 firstSub) {
    const agl::ResPerMaterialAnim& anim = m_pMaterialAnims[index];
    const u32 result = BindParams(anim, material, firstSub);
    const bool hasVisibility = anim.visibilityCurve != agl::ResPerMaterialAnim::kNone ||
                               anim.visibilityConstant != agl::ResPerMaterialAnim::kNone;
    if ((result & AnimBindResult::Bound) || hasVisibility) m_Bind.Bind(index, static_cast<u32>(target));
    return result | (hasVisibility ? AnimBindResult::Bound : 0);
}

u32 MaterialAnimObj::Bind(const ResModel& res) {
    m_Bind.Clear(res.materialCount);
    u32 result = 0;
    u32 firstSub = 0;
    for (u32 i = 0; i < m_Bind.animCount; ++i) {
        const agl::ResPerMaterialAnim& anim = m_pMaterialAnims[i];
        const char* pName = anim.pName->text;
        const s32 target = res.pMaterialDic ? res.pMaterialDic->FindIndex(pName, static_cast<u32>(std::strlen(pName))) : nn::util::ResDic::Npos;
        result |= target < 0 ? AnimBindResult::NotFound : BindMaterial(i, target, res.pMaterialArray[target], firstSub);
        firstSub += anim.paramCount + anim.patternCount;
    }
    SetBound();
    return result;
}

u32 MaterialAnimObj::BindModel(ModelObj& model) {
    m_Bind.Clear(model.GetMaterialCount());
    u32 result = 0;
    u32 firstSub = 0;
    for (u32 i = 0; i < m_Bind.animCount; ++i) {
        const agl::ResPerMaterialAnim& anim = m_pMaterialAnims[i];
        const s32 target = model.FindMaterialIndex(anim.pName->text);
        result |= target < 0 ? AnimBindResult::NotFound : BindMaterial(i, target, *model.GetMaterial(target)->GetResource(), firstSub);
        firstSub += anim.paramCount + anim.patternCount;
    }
    SetBound();
    return result;
}

void MaterialAnimObj::BindFast(const ResModel& res) {
    m_Bind.Clear(res.materialCount);
    m_Bind.BindAll(m_pRes->pBindIndices);
    u32 firstSub = 0;
    for (u32 i = 0; i < m_Bind.animCount; ++i) {
        const agl::ResPerMaterialAnim& anim = m_pMaterialAnims[i];
        if (m_Bind.GetTarget(i) != AnimBindTable::NoTarget) {
            u16* pSub = m_pSubBind + firstSub;
            u32 result = 0;
            const auto add = [&](u16 index) {
                *pSub++ = index;
                result |= index != NoIndex ? AnimBindResult::Bound : AnimBindResult::NotFound;
            };
            for (u32 k = 0; k < anim.paramCount; ++k) add(anim.pParamAnims[k].paramIndex);
            for (u32 k = 0; k < anim.patternCount; ++k) add(static_cast<u16>(anim.pPatternInfos[k].samplerIndex));
            if (result == AnimBindResult::NotFound) m_Bind.Unbind(i);
        }
        firstSub += anim.paramCount + anim.patternCount;
    }
    SetBound();
}

void MaterialAnimObj::ClearResult() {}

s32 MaterialAnimObj::EvalInt(const agl::ResAnimCurve& curve, u32 context) {
    agl::CurveCache cache = MakeEmptyCache();
    return curve.EvalInt(m_Contexts.IsUsed() ? m_Contexts.pContexts[context] : cache, m_FrameCtrl.value);
}

f32 MaterialAnimObj::EvalFloat(const agl::ResAnimCurve& curve, u32 context) {
    agl::CurveCache cache = MakeEmptyCache();
    return curve.EvalFloat(m_Contexts.IsUsed() ? m_Contexts.pContexts[context] : cache, m_FrameCtrl.value);
}

void MaterialAnimObj::CalculateParams(const agl::ResPerMaterialAnim& anim, u32 firstSub) {
    u32 context = anim.firstParamResult;   // (only the bound parameters' curves take one)
    for (u32 i = 0; i < anim.paramCount; ++i) {
        if (m_pSubBind[firstSub + i] == NoIndex) continue;
        const agl::ResParamAnim& param = anim.pParamAnims[i];
        const agl::ResAnimCurve* pCurve = anim.pCurves + param.firstCurve;
        Result* pResult = GetResults() + anim.firstParamResult + param.firstCurve;
        for (u32 k = 0; k < param.intCurveCount; ++k) (pResult++)->integer = EvalInt(*pCurve++, context++);
        for (u32 k = 0; k < param.floatCurveCount; ++k) (pResult++)->real = EvalFloat(*pCurve++, context++);
    }
}

void MaterialAnimObj::CalculatePatterns(const agl::ResPerMaterialAnim& anim, u32 firstSub) {
    u32 at = anim.firstPatternResult;   // (only the bound samplers' curves take one)
    for (u32 i = 0; i < anim.patternCount; ++i) {
        const u16 curve = anim.pPatternInfos[i].curveIndex;
        if (m_pSubBind[firstSub + i] == NoIndex || curve == agl::ResPatternInfo::kConstant) continue;
        GetResults()[at].integer = EvalInt(anim.pCurves[curve], at);
        ++at;
    }
}

void MaterialAnimObj::Calculate() {
    if (IsFrameCalculated()) return;
    u32 firstSub = 0;
    for (u32 i = 0; i < m_Bind.animCount; ++i) {
        const agl::ResPerMaterialAnim& anim = m_pMaterialAnims[i];
        if (m_Bind.IsCalculated(i)) {
            if (anim.firstParamResult != agl::ResPerMaterialAnim::kNone) CalculateParams(anim, firstSub);
            if (anim.firstPatternResult != agl::ResPerMaterialAnim::kNone) CalculatePatterns(anim, firstSub + anim.paramCount);
            if (anim.visibilityCurve != agl::ResPerMaterialAnim::kNone) {
                GetResults()[anim.visibilityResult].integer = EvalInt(anim.pCurves[anim.visibilityCurve], anim.visibilityResult);
            }
        }
        firstSub += anim.paramCount + anim.patternCount;
    }
    m_Contexts.lastFrame = m_FrameCtrl.value;
}

void MaterialAnimObj::ApplyParams(const agl::ResPerMaterialAnim& anim, MaterialObj& material, u32 firstSub) const {
    const Result* pResults = GetResults() + anim.firstParamResult;
    for (u32 i = 0; i < anim.paramCount; ++i) {
        const u16 index = m_pSubBind[firstSub + i];
        if (index == NoIndex) continue;
        const agl::ResParamAnim& param = anim.pParamAnims[i];
        u8* pValues = material.EditParam(index);
        const u32 curves = param.firstCurve + param.floatCurveCount + param.intCurveCount;
        for (u32 k = param.firstCurve; k < curves; ++k) std::memcpy(pValues + anim.pCurves[k].targetOffset, &pResults[k], sizeof(Result));
        for (u32 k = 0; k < param.constantCount; ++k) {
            const agl::ResPatternConstant& constant = anim.pConstants[param.firstConstant + k];
            std::memcpy(pValues + constant.targetOffset, &constant.value, sizeof(constant.value));
        }
    }
}

void MaterialAnimObj::ApplyPatterns(const agl::ResPerMaterialAnim& anim, MaterialObj& material, u32 firstSub) const {
    const Result* pResult = GetResults() + anim.firstPatternResult;
    for (u32 i = 0; i < anim.patternCount; ++i) {
        const u16 sampler = m_pSubBind[firstSub + i];
        if (sampler == NoIndex) continue;
        const agl::ResPatternInfo& pattern = anim.pPatternInfos[i];
        s32 texture;
        if (pattern.curveIndex == agl::ResPatternInfo::kConstant) {
            texture = anim.pConstants[pattern.constantIndex].value;
        } else {
            texture = nn::util::Max(0, nn::util::Min((pResult++)->integer, static_cast<s32>(m_pRes->textureCount) - 1));
        }
        material.SetTexture(sampler, m_ppTextures[texture], m_pTextureDescriptors[texture]);
    }
}

s32 MaterialAnimObj::GetPatternSampler(u32 materialAnim, u32 i) const {
    u32 sub = 0;
    for (u32 k = 0; k < materialAnim; ++k) sub += m_pMaterialAnims[k].paramCount + m_pMaterialAnims[k].patternCount;
    const u16 sampler = m_pSubBind[sub + m_pMaterialAnims[materialAnim].paramCount + i];
    return sampler == NoIndex ? -1 : sampler;
}

s32 MaterialAnimObj::GetPatternTexture(u32 materialAnim, u32 i) const {
    const agl::ResPerMaterialAnim& anim = m_pMaterialAnims[materialAnim];
    const agl::ResPatternInfo& pattern = anim.pPatternInfos[i];
    if (pattern.curveIndex == agl::ResPatternInfo::kConstant) return anim.pConstants[pattern.constantIndex].value;
    const Result* pResult = GetResults() + anim.firstPatternResult;
    for (u32 k = 0; k < i; ++k) {   // (the ones with a curve that are bound have a result)
        if (GetPatternSampler(materialAnim, k) >= 0 && anim.pPatternInfos[k].curveIndex != agl::ResPatternInfo::kConstant) ++pResult;
    }
    return nn::util::Max(0, nn::util::Min(pResult->integer, static_cast<s32>(m_pRes->textureCount) - 1));
}

void MaterialAnimObj::ApplyTo(ModelObj& model) const {
    u32 firstSub = 0;
    for (u32 i = 0; i < m_Bind.animCount; ++i) {
        const agl::ResPerMaterialAnim& anim = m_pMaterialAnims[i];
        if (m_Bind.IsApplied(i)) {
            const u32 target = m_Bind.GetTarget(i);
            MaterialObj& material = *model.GetMaterial(static_cast<s32>(target));
            ApplyParams(anim, material, firstSub);
            ApplyPatterns(anim, material, firstSub + anim.paramCount);
            ApplyVisibility(anim, model, target);
        }
        firstSub += anim.paramCount + anim.patternCount;
    }
}

void MaterialAnimObj::ApplyVisibility(const agl::ResPerMaterialAnim& anim, ModelObj& model, u32 target) const {
    if (anim.visibilityCurve != agl::ResPerMaterialAnim::kNone) {
        model.SetMaterialVisible(target, GetResults()[anim.visibilityResult].integer != 0);
    } else if (anim.visibilityConstant != agl::ResPerMaterialAnim::kNone) {
        model.SetMaterialVisible(target, anim.pConstants[anim.visibilityConstant].value != 0);
    }
}

namespace {

constexpr f32 Pi = 3.1415927f;

/// The same angle, at most half a turn from the other
f32 GetNearAngle(f32 angle, f32 other) {
    if (angle <= other + Pi && angle >= other - Pi) return angle;
    f32 difference = nn::util::math::fmod(angle - other, 2.0f * Pi);
    if (difference > Pi) {
        difference -= 2.0f * Pi;
    } else if (difference < -Pi) {
        difference += 2.0f * Pi;
    }
    return other + difference;
}

/// A value of a parameter part way to another
void MixValue(u8* pValue, f32 to, f32 weight, bool isAngle) {
    f32 from;
    std::memcpy(&from, pValue, sizeof(from));
    if (isAngle) from = GetNearAngle(from, to);
    const f32 value = (1.0f - weight) * from + weight * to;
    std::memcpy(pValue, &value, sizeof(value));
}

}  // namespace

void MaterialAnimObj::ApplyParams(const agl::ResPerMaterialAnim& anim, MaterialObj& material, u32 firstSub, f32 weight) const {
    constexpr u32 RotationOffset = 0x0c;   // of a texture transform's angle
    const Result* pResults = GetResults() + anim.firstParamResult;
    for (u32 i = 0; i < anim.paramCount; ++i) {
        const u16 index = m_pSubBind[firstSub + i];
        if (index == NoIndex) continue;
        const agl::ResParamAnim& param = anim.pParamAnims[i];
        const ResShaderParam::Type type = material.GetResource()->GetParamTable()->GetParams()[index].GetType();
        const bool isNumber = type >= ResShaderParam::Type_Uint;
        const bool isTransform = type == ResShaderParam::Type_TexSrt;
        u8* pValues = material.EditParam(index);
        const auto set = [&](u32 offset, const void* pTo) {
            if (!isNumber) {
                std::memcpy(pValues + offset, pTo, sizeof(Result));
                return;
            }
            f32 to;
            std::memcpy(&to, pTo, sizeof(to));
            MixValue(pValues + offset, to, weight, isTransform && offset == RotationOffset);
        };
        const u32 curves = param.firstCurve + param.floatCurveCount + param.intCurveCount;
        for (u32 k = param.firstCurve; k < curves; ++k) set(anim.pCurves[k].targetOffset, &pResults[k]);
        for (u32 k = 0; k < param.constantCount; ++k) {
            const agl::ResPatternConstant& constant = anim.pConstants[param.firstConstant + k];
            set(constant.targetOffset, &constant.value);
        }
    }
}

void MaterialAnimObj::ApplyTo(ModelObj& model, f32 weight) const {
    constexpr f32 SmallestWeight = 0.001f;
    if (nn::util::math::fabs(weight) < SmallestWeight) return;
    u32 firstSub = 0;
    for (u32 i = 0; i < m_Bind.animCount; ++i) {
        const agl::ResPerMaterialAnim& anim = m_pMaterialAnims[i];
        if (m_Bind.IsApplied(i)) {
            const u32 target = m_Bind.GetTarget(i);
            MaterialObj& material = *model.GetMaterial(static_cast<s32>(target));
            ApplyParams(anim, material, firstSub, weight);
            ApplyPatterns(anim, material, firstSub + anim.paramCount);
            ApplyVisibility(anim, model, target);
        }
        firstSub += anim.paramCount + anim.patternCount;
    }
}

// ---- Bone visibility animations -----------------------------------------------

void BoneVisibilityAnimObj::InitializeArgument::CalculateMemorySize() {
    layout.Reset();
    result.SetSize(GetBitsSize(static_cast<usize>(animCount)), 8);
    bind.SetSize(sizeof(u32) * static_cast<usize>(GetBindCount(boneCount, animCount)), 8);
    contexts.SetSize(context && contextAllowed ? sizeof(agl::CurveCache) * static_cast<usize>(curveCount) : 0, 8);
    layout.Append(result);
    layout.Append(bind);
    layout.Append(contexts);
}

void BoneVisibilityAnimObj::Initialize(const InitializeArgument& arg, void* pMemory) {
    m_pRes = nullptr;
    InitializeTables(arg.bind, GetBindCount(arg.boneCount, arg.animCount), arg.contexts, arg.curveCount, arg.result, pMemory);
    m_AnimCount = static_cast<u16>(arg.animCount);
}

void BoneVisibilityAnimObj::SetResource(const ResBoneVisibilityAnim& res) {
    m_pRes = &res;
    m_pCurves = res.pCurves;
    m_CurveCount = res.curveCount;
    SetFile(res.frameCount, (res.flags & AnimFileFlag::Loop) != 0, res.animCount, res.curveCount);
}

u32 BoneVisibilityAnimObj::Bind(const ResModel& res) {
    const ResSkeleton& skeleton = *res.pSkeleton;
    m_Unk72 = 0;
    m_Bind.Clear(skeleton.boneCount);
    u32 result = 0;
    for (u32 i = 0; i < m_Bind.animCount; ++i) {
        const s32 bone = FindName(skeleton.pBoneDic, *m_pRes->ppBoneNames[i]);
        if (bone >= 0) m_Bind.Bind(i, static_cast<u32>(bone));
        result |= bone >= 0 ? AnimBindResult::Bound : AnimBindResult::NotFound;
    }
    SetBound();
    ClearResult();
    return result;
}

u32 BoneVisibilityAnimObj::BindModel(ModelObj& model) { return Bind(*model.GetResource()); }

void BoneVisibilityAnimObj::BindFast(const ResModel& res) {
    m_Bind.Clear(res.pSkeleton->boneCount);
    m_Bind.BindAll(m_pRes->pBindIndices);
    SetBound();
    ClearResult();
}

void BoneVisibilityAnimObj::ClearResult() { std::memcpy(m_pResult, m_pRes->pBaseValues, GetBitsSize(m_Bind.animCount)); }

void BoneVisibilityAnimObj::Calculate() {
    if (IsFrameCalculated()) return;
    for (s32 i = 0; i < m_CurveCount; ++i) {
        const agl::ResAnimCurve& curve = m_pCurves[i];
        if (!m_Bind.IsCalculated(curve.targetOffset)) continue;
        agl::CurveCache cache = MakeEmptyCache();
        const s32 value = curve.EvalInt(m_Contexts.IsUsed() ? m_Contexts.pContexts[i] : cache, m_FrameCtrl.value);
        SetBit(GetResults(), curve.targetOffset, value != 0);
    }
    m_Contexts.lastFrame = m_FrameCtrl.value;
}

void BoneVisibilityAnimObj::ApplyTo(ModelObj& model) const {
    for (u32 i = 0; i < m_Bind.animCount; ++i) {
        if (!m_Bind.IsApplied(i)) continue;
        const u32 word = GetResults()[i / nn::util::BitArray::BitsPerWord];
        model.SetBoneVisible(m_Bind.GetTarget(i), (word >> i % nn::util::BitArray::BitsPerWord & 1u) != 0);
    }
}

}  // namespace nn::g3d
