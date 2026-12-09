// gsys' blur module: the set's actor's bone, its animation track, and the trail made from the track's keys
#include "gsys/gsys_VfxBlurModule.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>

#include "engine/engine_Virtual.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_VfxBlurPrimitive.h"
#include "gsys/gsys_VfxCallback.h"
#include "nn/util/util_Arithmetic.h"
#include "nn/vfx/vfx_EmitterCalc.h"
#include "nn/vfx/vfx_Renderer.h"

namespace gsys {
namespace {

using Matrix34 = nn::util::MatrixRowMajor4x3f;

// The game's model and animation, as far as the module reads them

struct GameResName {
    u16 length;
    char text[2];   // (as long as length, then 0)
};

struct GameModelSlot {   // an animation slot of the model (0xb0)
    u32 id;          // +0x00: (bone << 16) | its animation; 0xffff in either half: none
    u8 reserved04[0x1c];
    const f32* pFrame;   // +0x20
    u8 reserved28[0x88];
};
static_assert(sizeof(GameModelSlot) == 0xb0);

struct GameModelBoneData {
    u8 reserved00[8];
    const GameResName* pName;   // +0x08
};

struct GameModelBone {   // 0x28
    const GameModelBoneData* pData;
    u8 reserved08[0x20];
};
static_assert(sizeof(GameModelBone) == 0x28);

struct GameModelState {
    u8 reserved00[0x38];
    u32 slotCount;            // +0x38
    const GameModelSlot* pSlots;  // +0x40
    u8 reserved48[0x48];
    u32 boneCount;            // +0x90
    const GameModelBone* pBones;  // +0x98

    const GameModelSlot& GetSlot(u32 index) const { return pSlots[index < slotCount ? index : 0]; }
};
static_assert(NN_OFFSETOF(GameModelState, pSlots) == 0x40);
static_assert(NN_OFFSETOF(GameModelState, pBones) == 0x98);

struct GameModel {
    u8 reserved00[0x20];
    u32 skeletonCount;              // +0x20
    void* const* const* ppSkeletons;   // +0x28: each the place of a skeleton object
    u8 reserved30[0x10];
    const GameModelState* pState;       // +0x40
};
static_assert(NN_OFFSETOF(GameModel, ppSkeletons) == 0x28);
static_assert(NN_OFFSETOF(GameModel, pState) == 0x40);

struct GameAnimationTrack {   // an unpacked track (0x28)
    u32 keyCount;
    u32 startFrame;           // +0x04
    u32 endFrame;             // +0x08
    s32 animationId;          // +0x0c
    const f32* pKeys;         // +0x10: each key's translation, then its rotation (axis times angle)
    const f32* pBaseKeys;     // +0x18: likewise
    const char* pName;        // +0x20: the bone's
};
static_assert(sizeof(GameAnimationTrack) == 0x28);

struct GamePackedTrack {   // at the packed data + index * 4
    char name[0x40];
    u32 startFrame;           // +0x40
    u32 endFrame;             // +0x44
    s32 animationId;          // +0x48
    u32 keyCount;             // +0x4c
    f32 keys[1][12];          // +0x50: each key's translation and rotation, then the base's
};
static_assert(NN_OFFSETOF(GamePackedTrack, keys) == 0x50);

struct GameAnimationData {
    u8 reserved00[8];
    const GameAnimationTrack* pTracks;   // +0x08
    const u8* pPacked;               // +0x10
    u32 packedIndexCount;            // +0x18
    const u32* pPackedIndices;       // +0x20
    u32 trackCount;                  // +0x28
    u8 isPacked;                     // +0x2c

    const GamePackedTrack& GetPacked(u32 track) const {
        const u32 offset = pPackedIndices[track < packedIndexCount ? track : 0];
        return *reinterpret_cast<const GamePackedTrack*>(pPacked + static_cast<usize>(offset) * 4);
    }
};
static_assert(NN_OFFSETOF(GameAnimationData, isPacked) == 0x2c);

struct GameAnimation {
    u8 reserved00[0x20];
    const u8* pResourceOwner;      // +0x20: its +0x150 is the resource
    u8 reserved28[0x98];
    const GameAnimationData* pData;    // +0xc0
};
static_assert(NN_OFFSETOF(GameAnimation, pData) == 0xc0);

struct GameModelUnit {   // an actor's +0x270
    u8 reserved00[8];
    void* pModelOwner;         // +0x008
    u8 reserved10[0x400];
    GameAnimation* pAnimation;     // +0x410
};
static_assert(NN_OFFSETOF(GameModelUnit, pAnimation) == 0x410);

GameModelUnit* GetModelUnit(void* pActor) { return *reinterpret_cast<GameModelUnit**>(static_cast<u8*>(pActor) + 0x270); }

// The model owner's models (its vtable +0x100 and +0x800; the game inlines its usual one, [+0x18])
const GameModel* GetModel(void* pOwner) {
    return engine::CallVirtual<const GameModel*>("vfx_blur_model", 0x100 / 8, pOwner);
}
const GameModel* GetAnimatedModel(void* pOwner) {
    return engine::CallVirtual<const GameModel*>("vfx_blur_animated_model", 0x800 / 8, pOwner);
}

/// f_801d3620: the skeleton and the bone of this name (the skeletons' vtable +0x40; the game inlines its usual
/// one, a dictionary search). 0xffffffff: none
u32 FindModelBone(const GameModel& model, const char* const* ppName) {
    for (u32 i = 0; i < model.skeletonCount; ++i) {
        void* pSkeleton = *model.ppSkeletons[i];
        const s32 bone = engine::CallVirtual<s32>("vfx_blur_bone_find", 0x40 / 8, pSkeleton, ppName);
        if (bone != -1) return (static_cast<u32>(bone) << 16) | (i & 0xffff);
    }
    return 0xffffffff;
}

// The axis-angle rotation and translation of a key (f_82bedc90; f_82bedab0 inlines the same)
void MakeKeyMatrix(Matrix34* pOut, const f32* pTranslation, const f32* pRotation) {
    auto& m = pOut->m;
    m[0][0] = 1.0f, m[0][1] = 0.0f, m[0][2] = 0.0f, m[0][3] = 0.0f;
    m[1][0] = 0.0f, m[1][1] = 1.0f, m[1][2] = 0.0f, m[1][3] = 0.0f;
    m[2][0] = 0.0f, m[2][1] = 0.0f, m[2][2] = 1.0f, m[2][3] = 0.0f;
    const f32 x = pRotation[0], y = pRotation[1], z = pRotation[2];
    const f32 angle = std::sqrt(std::fma(z, z, std::fma(y, y, x * x)));
    if (!(angle <= 1.1920929e-07f)) {
        f32 sine, cosine;
        nn::util::SinCos(&sine, &cosine, angle * 0.5f);
        const f32 scale = sine / angle;
        const f32 w2 = cosine + cosine;
        const f32 qx = scale * x, qy = scale * y, qz = scale * z;
        const f32 qy2 = qy + qy, qx2 = qx + qx;
        const f32 zz2 = (qz * qz) * -2.0f;
        const f32 wz = qz * w2, wy = qy * w2;
        const f32 xy = qx2 * qy;
        const f32 oneMinusYy = std::fma(-qy2, qy, 1.0f);
        const f32 yz = qy2 * qz, xz = qx2 * qz;
        const f32 minusXx = -(qx * qx2);
        const f32 wx = qx * w2;
        m[0][0] = oneMinusYy + zz2;
        m[0][1] = xy - wz;
        m[0][2] = xz + wy;
        m[1][0] = xy + wz;
        m[1][1] = (minusXx + 1.0f) + zz2;
        m[1][2] = yz - wx;
        m[2][0] = xz - wy;
        m[2][1] = yz + wx;
        m[2][2] = oneMinusYy + minusXx;
    }
    m[0][3] = pTranslation[0];
    m[1][3] = pTranslation[1];
    m[2][3] = pTranslation[2];
}

/// f_82bedab0: a key of a track as a matrix
void SampleKey(Matrix34* pOut, const GameAnimationData& data, u32 track, u32 key) {
    if (data.isPacked == 1) {
        const f32* pKey = data.GetPacked(track).keys[key];
        f32 translation[3], rotation[3];
        std::memcpy(translation, pKey, sizeof(translation));
        std::memcpy(rotation, pKey + 3, sizeof(rotation));
        MakeKeyMatrix(pOut, translation, rotation);
    } else {
        const f32* pKeys = data.pTracks[track].pKeys;
        MakeKeyMatrix(pOut, pKeys + key * 6, pKeys + key * 6 + 3);
    }
}

/// The game's sead matrix slerp (f_828a6360): out's rotation between a's and b's, its translation zero
void SlerpRotation(f32 t, Matrix34* pOut, const Matrix34* pA, const Matrix34* pB) {
    engine::CallCode<void>("vfx_blur_slerp", engine::addresses.pMatrixSlerp, t, pOut, pA, pB);
}

constexpr s32 MaxKeyCount = 0x400;
constexpr u32 SamplesPerGroup = 5;
// A group's slerp positions, and the weights of its two ends' translations (the engine's bit patterns)
constexpr f32 GroupT[SamplesPerGroup] = {0.0f, std::bit_cast<f32>(0x3e4ccccdu), std::bit_cast<f32>(0x3ecccccdu),
                                         std::bit_cast<f32>(0x3f19999au), std::bit_cast<f32>(0x3f4ccccdu)};
constexpr f32 GroupWeightA[SamplesPerGroup] = {0.0f, std::bit_cast<f32>(0x3f4ccccdu), std::bit_cast<f32>(0x3f19999au),
                                               std::bit_cast<f32>(0x3ecccccdu - 1), std::bit_cast<f32>(0x3e4ccccdu - 1)};

// A float to an int as the hardware does: toward zero, saturating, NaN 0
s32 TruncateToInt(f32 value) {
    if (std::isnan(value)) return 0;
    if (value >= 2147483648.0f) return std::numeric_limits<s32>::max();
    if (value <= -2147483648.0f) return std::numeric_limits<s32>::min();
    return static_cast<s32>(value);
}

// The keys of a trail (the engine's are on the stack: 0x400 x 0x30 bytes)
thread_local Matrix34 t_Keys[MaxKeyCount];

}  // namespace

void VfxBlurDrawModule::OnCalc(f32, nn::vfx::RendererCalcInfo& info) {
    m_pBuilt = nullptr;
    if (info.pEmitter == nullptr) return;
    const auto* pUserData = static_cast<const VfxSetUserData*>(info.pEmitterSet->GetUserData());
    if (pUserData == nullptr || pUserData->pOwner == nullptr || pUserData->pOwner->pInfo == nullptr) return;
    if (!m_Bone.m_Link.IsAlive() && !m_Bone.FindActorModel(*pUserData)) return;
    m_Bone.UpdateTrack(*pUserData);
}

bool VfxActorBone::FindActorModel(const VfxSetUserData& userData) {
    VfxSetUserDataOwner* pOwner = userData.pOwner;
    if (pOwner == nullptr || !pOwner->link.IsSet() || !pOwner->link.IsAlive()) return false;
    pOwner->link.Touch();
    m_Link.CopyFrom(pOwner->link);
    nn::os::MutexType* pUseLock = nullptr;
    if (m_Link.IsSet()) {
        if (void* pActor = m_Link.Acquire(&pUseLock)) {
            GameModelUnit* pUnit = GetModelUnit(pActor);
            const GameModel* pModel = nullptr;
            if (pUnit != nullptr && pUnit->pModelOwner != nullptr) pModel = GetModel(pUnit->pModelOwner);
            m_pModel = const_cast<GameModel*>(pModel);
            m_pAnimation = pUnit != nullptr ? pUnit->pAnimation : nullptr;
        }
    }
    const auto* pModel = static_cast<const GameModel*>(m_pModel);
    if (pModel == nullptr) {
        if (pUseLock != nullptr) nn::os::UnlockMutex(pUseLock);
        return false;
    }
    // The bone: the one of the animation's resource's name, else "Spine_1", else "Root"
    if (const auto* pAnimation = static_cast<const GameAnimation*>(m_pAnimation)) {
        const void* pResource = *reinterpret_cast<const void* const*>(pAnimation->pResourceOwner + 0x150);
        const auto* ppName = engine::CallCode<const char* const*>("vfx_blur_animation_name",
                                                                  engine::addresses.pAnimationName, pResource);
        const u32 bone = FindModelBone(*pModel, ppName);
        m_SkeletonIndex = static_cast<u16>(bone);
        m_BoneIndex = static_cast<u16>(bone >> 16);
    }
    if (m_BoneIndex == 0xffff) {
        static const char* const s_Spine = "Spine_1";
        u32 bone = FindModelBone(*pModel, &s_Spine);
        m_SkeletonIndex = static_cast<u16>(bone);
        m_BoneIndex = static_cast<u16>(bone >> 16);
        if (bone >= 0xffff0000u) {
            static const char* const s_Root = "Root";
            bone = FindModelBone(*pModel, &s_Root);
            m_SkeletonIndex = static_cast<u16>(bone);
            m_BoneIndex = static_cast<u16>(bone >> 16);
        }
    }
    if (pUseLock != nullptr) nn::os::UnlockMutex(pUseLock);
    return true;
}

bool VfxActorBone::UpdateTrack(const VfxSetUserData& userData, Matrix34* pBoneMatrix, bool* pIsBoneFound) {
    if (pIsBoneFound != nullptr) *pIsBoneFound = false;
    if (!m_Link.IsAlive()) return false;
    nn::os::MutexType* pUseLock = nullptr;
    void* pActor = m_Link.Acquire(&pUseLock);
    if (pActor != nullptr) {
        GameModelUnit* pUnit = GetModelUnit(pActor);
        GameAnimation* pAnimation = pUnit != nullptr ? pUnit->pAnimation : nullptr;
        const VfxSetUserDataOwner* pOwner = userData.pOwner;
        const s32 animationId = pOwner != nullptr ? pOwner->animationId : 0;
        const GameModel* pModel = nullptr;
        if (pUnit != nullptr && pUnit->pModelOwner != nullptr) pModel = GetModel(pUnit->pModelOwner);
        if (pAnimation != nullptr && pModel != nullptr) {
            // The first of up to three slots whose bone has a track of this animation at the slot's frame
            if (m_TrackIndex == -1 && pModel->pState != nullptr) {
                const GameAnimationData& data = *pAnimation->pData;
                const s32 slotCount = static_cast<s32>(GetAnimatedModel(pUnit->pModelOwner)->pState->slotCount);
                const s32 searched = slotCount > 2 ? 3 : slotCount;
                for (s32 slot = 0; slot < searched; ++slot) {
                    const u32 id = GetAnimatedModel(pUnit->pModelOwner)->pState->GetSlot(static_cast<u32>(slot)).id;
                    if (id >= 0xffff0000u || (id & 0xffff) == 0xffff) continue;
                    const GameModelState& state = *pModel->pState;
                    const u32 boneIndex = id >> 16;
                    const GameModelBone& bone =
                        boneIndex < state.boneCount ? state.pBones[static_cast<s16>(boneIndex)] : state.pBones[0];
                    const char* pBoneName = bone.pData->pName->text;
                    const f32 frame = *state.GetSlot(static_cast<u32>(slot)).pFrame;
                    s32 found = -1;
                    for (u32 track = 0; track < data.trackCount; ++track) {
                        u32 start, end;
                        if (data.isPacked == 0) {
                            const GameAnimationTrack& entry = data.pTracks[track];
                            if (entry.animationId != animationId || std::strcmp(entry.pName, pBoneName) != 0) continue;
                            start = entry.startFrame;
                            end = entry.endFrame;
                        } else {
                            const GamePackedTrack& entry = data.GetPacked(track);
                            if (entry.animationId != animationId || std::strcmp(entry.name, pBoneName) != 0) continue;
                            start = entry.startFrame;
                            end = entry.endFrame;
                        }
                        if (static_cast<f32>(start) + -1.0f <= frame && frame <= static_cast<f32>(end) + 1.0f) {
                            found = static_cast<s32>(track);
                            break;
                        }
                    }
                    m_TrackIndex = found;
                    m_AnimationSlot = slot;
                    m_AnimationId = id;
                    if (found != -1) break;
                }
            }
            if (m_AnimationSlot != -1 && pModel->pState != nullptr) {
                m_Frame = *pModel->pState->GetSlot(static_cast<u32>(m_AnimationSlot)).pFrame;
            }
            if (static_cast<s16>(m_SkeletonIndex) != -1 && m_BoneIndex != 0xffff) {
                // The bone's matrix (the blur asks for it and does not use it)
                void* pSkeleton = *pModel->ppSkeletons[static_cast<s16>(m_SkeletonIndex)];
                Matrix34 boneMatrix;
                engine::CallVirtual<void>("vfx_blur_bone_matrix", 0x78 / 8, pSkeleton, &boneMatrix,
                                          static_cast<s32>(static_cast<s16>(m_BoneIndex)));
                if (pBoneMatrix != nullptr) *pBoneMatrix = boneMatrix;
                if (pIsBoneFound != nullptr) *pIsBoneFound = true;
                if (m_AnimationSlot != -1 && pModel->pState != nullptr) {
                    m_Frame = *pModel->pState->GetSlot(static_cast<u32>(m_AnimationSlot)).pFrame;
                }
            }
        }
    }
    if (pUseLock != nullptr) nn::os::UnlockMutex(pUseLock);
    return true;
}

nn::vfx::Primitive* VfxBlurDrawModule::FindPrimitive(nn::vfx::RenderInfo& info) {
    if ((m_Bone.m_IsDisabled & 1) != 0 || info.pEmitter == nullptr) return nullptr;
    const auto* pUserData = static_cast<const VfxSetUserData*>(info.pEmitterSet->GetUserData());
    if (pUserData == nullptr || pUserData->pOwner == nullptr || pUserData->pOwner->pInfo == nullptr) return nullptr;
    // (the engine tests the link twice)
    if (!m_Bone.m_Link.IsAlive()) return nullptr;
    const auto* pAnimation = static_cast<const GameAnimation*>(m_Bone.m_pAnimation);
    if (pAnimation == nullptr || pAnimation->pData == nullptr) return nullptr;
    // The owner's link: when alive, it must still be
    if (const VfxSetUserDataOwner* pOwner = pUserData->pOwner; pOwner != nullptr && pOwner->link.IsSet()) {
        if (pOwner->link.IsAlive()) {
            pOwner->link.Touch();
            if (!pOwner->link.IsAlive()) return nullptr;
        }
    }

    VfxGsysState& state = *s_pVfxGsys;
    if (state.isBlurDisabled == 1) {
        m_Bone.m_IsDisabled = 1;
        return nullptr;
    }
    // (the engine then asks a game data expression when m_Bone.m_IsDisabled is 1: it is not, bit 0 returned above)
    if (m_Bone.m_TrackIndex == -1 || m_Bone.m_AnimationSlot == -1) return nullptr;
    if (VfxBlurPrimitiveRecord* pBuilt = m_pBuilt) {
        m_pBuilt = nullptr;
        return pBuilt->GetPrimitive();
    }

    // A record of the frame's
    VfxBlurPrimitivePool& pool = state.blurPrimitives;
    if (pool.writeFrame < 0) return nullptr;
    nn::os::LockMutex(&pool.mutex);
    const s32 poolFrame = pool.writeFrame;
    const u32 recordIndex = pool.counts[poolFrame];
    if (recordIndex >= VfxBlurPrimitivePool::RecordCount) {
        nn::os::UnlockMutex(&pool.mutex);
        return nullptr;
    }
    pool.counts[poolFrame] = recordIndex + 1;
    nn::os::UnlockMutex(&pool.mutex);
    VfxBlurPrimitiveRecord& record = pool.records[poolFrame][recordIndex];

    const VfxSetUserDataOwner* pOwner = pUserData->pOwner;
    const f32 scale = pOwner != nullptr ? pOwner->scale : 1.0f;
    const auto* pModel = static_cast<const GameModel*>(m_Bone.m_pModel);
    if (pModel == nullptr) return nullptr;
    const GameAnimationData* pData = pAnimation->pData;
    if (pData == nullptr) return nullptr;
    const f32 duration = *m_pDuration;
    if (duration + duration <= 0.0f) return nullptr;
    const s32 trackIndex = m_Bone.m_TrackIndex;
    if (trackIndex == -1) return nullptr;
    const u32 track = static_cast<u32>(trackIndex);
    if (m_Bone.m_AnimationId != pModel->pState->GetSlot(static_cast<u32>(m_Bone.m_AnimationSlot)).id) return nullptr;

    // The keys from the track's start (and the offset) to the frame, at most the duration's
    u32 start, end, keyCount;
    if (pData->isPacked == 1) {
        const GamePackedTrack& entry = pData->GetPacked(track);
        start = entry.startFrame;
        end = entry.endFrame;
        keyCount = entry.keyCount;
    } else {
        const GameAnimationTrack& entry = pData->pTracks[track];
        start = entry.startFrame;
        end = entry.endFrame;
        keyCount = entry.keyCount;
    }
    if (m_Bone.m_Frame > static_cast<f32>(end)) return nullptr;
    f32 elapsed = (m_Bone.m_Frame - static_cast<f32>(start)) + *m_pStartTimeOffset;
    if (elapsed < 0.0f) elapsed = 0.0f;
    const s32 last = static_cast<s32>(keyCount) - 1;
    const s32 reached = std::min(TruncateToInt(elapsed * 5.0f), last);
    const s32 durationKeys = TruncateToInt(duration * 10.0f);
    const s32 used = std::min(reached, durationKeys);
    if (used < 2) return nullptr;
    const s32 first = std::min(std::max(used - TruncateToInt(*m_pStartTimeOffset * 5.0f), 0), last);
    if (static_cast<s32>(keyCount) > MaxKeyCount - 1) return nullptr;
    const s32 skipped = std::max(reached - durationKeys, 0);
    const f32 width = *m_pWidth;

    Matrix34* pKeys = t_Keys;
    for (u32 key = 0; key != keyCount; ++key) SampleKey(&pKeys[key], *pData, track, key);

    // Each five keys between the group's ends: the rotation slerped, the translation halfway to the blend
    if (keyCount >= 10) {
        const u32 groupCount = (keyCount & 0xffff) / SamplesPerGroup - 1;
        for (u32 group = 0; group != groupCount; ++group) {
            Matrix34* pGroup = &pKeys[group * SamplesPerGroup];
            const Matrix34 a = pGroup[0];
            const Matrix34 b = pGroup[SamplesPerGroup];
            for (u32 j = 0; j < SamplesPerGroup; ++j) {
                f32 old[3];
                for (s32 row = 0; row < 3; ++row) old[row] = pGroup[j].m[row][3];
                SlerpRotation(GroupT[j], &pGroup[j], &a, &b);
                for (s32 row = 0; row < 3; ++row) {
                    pGroup[j].m[row][3] =
                        j == 0 ? std::fma(b.m[row][3], 0.0f, old[row])
                               : std::fma(b.m[row][3], GroupT[j], std::fma(a.m[row][3], GroupWeightA[j], old[row])) *
                                     0.5f;
                }
            }
        }
    }

    // The base: the key the trail starts at, of the base keys
    const u32 baseKey = static_cast<u32>(first + skipped);
    Matrix34 base;
    if (pData->isPacked == 1) {
        const f32* pKey = pData->GetPacked(track).keys[baseKey] + 6;
        f32 translation[3], rotation[3];
        std::memcpy(translation, pKey, sizeof(translation));
        std::memcpy(rotation, pKey + 3, sizeof(rotation));
        MakeKeyMatrix(&base, translation, rotation);
    } else {
        const f32* pBaseKeys = pData->pTracks[track].pBaseKeys;
        MakeKeyMatrix(&base, pBaseKeys + baseKey * 6, pBaseKeys + baseKey * 6 + 3);
    }
    if (!BuildVfxBlurPrimitive(scale * width, &record, s_pVfxGsysDefaults->pBlurHeap, &pKeys[skipped], &base,
                               static_cast<u32>(used), info)) {
        return nullptr;
    }
    m_pBuilt = &record;
    return record.GetPrimitive();
}

}  // namespace gsys
