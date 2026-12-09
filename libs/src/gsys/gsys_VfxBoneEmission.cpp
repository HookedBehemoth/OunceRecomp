// gsys' bone emission module (custom module 5): new particles put on bones of the set's actor's models, a model
// for each particle in turn and a bone for each round of the models, kept there while they live when the resource asks
// (docs/graphics/vfx-sim.md "BoneEmission")
#include "gsys/gsys_VfxBoneEmission.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>

#include "engine/engine_Virtual.h"
#include "gsys/gsys_VfxCallback.h"
#include "nn/util/util_Matrix.h"
#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterCalc.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_Resource.h"
#include "nn/vfx/vfx_System.h"

namespace gsys {
namespace {

constexpr s32 kMaxModels = 64;   // the models the module keeps bones of
constexpr s32 kMaxBones = 8;     // BoneIndex0..7

// A model of the actor's ([[proc+0x270]+0x1d0]'s entries, 0x28 bytes)
struct BoneModelEntry {
    const void* pModel = nullptr;   // +0x00: its +0x28 -> -> the skeleton
    u8 flags = 0;                   // +0x08: bit 0: it emits (else only a one-time emitter emits on it); its scale counts
    u8 reserved09[0x20 - 0x09] = {};
    f32 scale = 0.0f;               // +0x20
    u32 reserved24 = 0;
};
static_assert(sizeof(BoneModelEntry) == 0x28);

struct BoneModelList {
    u8 reserved00[0x20] = {};
    u32 count = 0;                        // +0x20
    u32 reserved24 = 0;
    const BoneModelEntry* pEntries = nullptr;   // +0x28

    // The entry, the first for an index past the end (as the engine reads it)
    const BoneModelEntry& At(u32 index) const { return pEntries[index < count ? index : 0]; }
};
static_assert(NN_OFFSETOF(BoneModelList, pEntries) == 0x28);

// A model's bone the module asks the model for (its +0xa0 table): the model and {skeleton index, bone index << 16}
struct BoneSlot {
    const void* pModel = nullptr;
    u64 handle = 0;
};
static_assert(sizeof(BoneSlot) == 0x10);

// The model's functions: 0 the handle's bone is there, 1 its matrix
constexpr usize kModelVirtual_IsBoneValid = 0;
constexpr usize kModelVirtual_CalcBoneMatrix = 1;
// The skeleton's: +0x30 its bone count, +0x78 a bone's matrix by index, +0x190 the model's scale (a material value)
constexpr usize kSkeletonVirtual_GetBoneCount = 0x30 / 8;
constexpr usize kSkeletonVirtual_CalcBoneMatrix = 0x78 / 8;
constexpr usize kSkeletonVirtual_GetScale = 0x190 / 8;

const void* GetSkeleton(const void* pModel) {
    if (pModel == nullptr) return nullptr;
    const auto* ppFirst = *reinterpret_cast<const void* const* const*>(static_cast<const u8*>(pModel) + 0x28);
    return ppFirst != nullptr ? *static_cast<const void* const*>(*ppFirst) : nullptr;
}

// f_80a54f40: the set's owner's actor's models (under the link's use lock), null without a live actor
const BoneModelList* FindOwnerModels(const nn::vfx::EmitterSet* pSet) {
    if (pSet == nullptr) return nullptr;
    const auto* pUserData = static_cast<const VfxSetUserData*>(pSet->GetUserData());
    if (pUserData == nullptr || pUserData->pOwner == nullptr) return nullptr;
    game::ProcLink& link = pUserData->pOwner->link;
    if (!link.IsAlive()) return nullptr;
    nn::os::MutexType* pUseLock = nullptr;
    const auto* pProc = static_cast<const u8*>(link.Acquire(&pUseLock));
    const BoneModelList* pList = nullptr;
    if (pProc != nullptr) {
        const u8* pUnit = *reinterpret_cast<const u8* const*>(pProc + 0x270);
        if (pUnit != nullptr) pList = *reinterpret_cast<const BoneModelList* const*>(pUnit + 0x1d0);
    }
    if (pUseLock != nullptr) nn::os::UnlockMutex(pUseLock);
    return pList;
}

f32 GetModelScale(const void* pSkeleton) {
    return engine::CallVirtual<f32>("vfx_bone_emission_model_scale", kSkeletonVirtual_GetScale, pSkeleton, 0, 0);
}

template <typename T>
T ReadValue(const T* pValue, T fallback = T{}) {
    return pValue != nullptr ? *pValue : fallback;
}

// Where a particle goes: the bone's world position and the scale for DefaultParticleAttribute's y
struct BonePlacement {
    nn::util::Float3 position{};
    f32 scale = 1.0f;
};

// The bone emission module (vtable g_84b39e50, 0x22b8 bytes)
class BoneEmissionModule final : public nn::vfx::Module {
public:
    // f_80d80430 (+0x318)
    bool OnStart(nn::vfx::ModuleStartInfo& info) override {
        FindInt(&m_pBoneCount, "BoneCount");
        FindBool(&m_pIsFollowing, "IsFollowingPositionAfterSpawnEnabled");
        info.pEmitter->FindBool(&m_pIsOneTime, "EmissionTimeBased/IsOneTimeEnabled");
        FindBool(&m_pIsClamping, "IsClampingOnModelCountByBoneIndexCountEnabled");
        for (s32 i = 0; i < kMaxBones; ++i) {
            char name[0x10];
            std::snprintf(name, sizeof name, "BoneIndex%d", i);
            FindInt(&m_pBoneIndices[i], name);
        }
        m_HasDefaultAttribute = info.pEmitter->FindParticleValue(&m_DefaultAttribute, "BasicChannels/DefaultParticleAttribute",
                                                                 nn::vfx::AttributeType::Float4) == nn::vfx::FindResult::Found;
        m_IsBoneSetUp = 0;
        m_pModels = nullptr;
        std::fill(std::begin(m_Scales), std::end(m_Scales), -1.0f);
        return true;
    }

    void OnCalcBegin(f32 step, nn::vfx::ModuleCalcBeginInfo& info) override;
    bool OnParticleInit(nn::vfx::ParticleAccessor& particle, nn::vfx::ParticleInitInfo& info) override;
    void OnParticlePreCalc(f32 step, nn::vfx::ParticleAccessor& particle, nn::vfx::ParticlePreCalcInfo& info) override;

    // f_82be73d0 (+0x3b0): no more than the models' bones
    s32 ModifyEmitCount(nn::vfx::EmitBatchInfo&, s32 count) override { return count < m_MaxEmitCount ? count : m_MaxEmitCount; }

    bool HasStartEvent() const override { return true; }             // f_82be73e0
    bool HasAttributeBindEvent() const override { return true; }     // f_82be73f0 (the base's bind, which does nothing)
    bool HasCalcBeginEvent() const override { return true; }         // f_82be7400
    bool HasParticleInitEvent() const override { return true; }      // f_82be7410
    bool HasParticlePreCalcEvent() const override { return true; }   // f_82be7420
    bool HasEmitCountEvent() const override { return true; }         // f_82be7430

private:
    bool PlaceOnBone(s32 index, const BoneModelList& models, BonePlacement* pOut) const;
    void Place(nn::vfx::ParticleAccessor& particle, const nn::vfx::Emitter& emitter, const nn::vfx::EmitterSet& set,
               const BonePlacement& placement) const;

    s32 m_MaxEmitCount = 0;                              // +0x2c: the emission's limit this frame
    const s32* m_pBoneCount = nullptr;                   // +0x30
    const u8* m_pIsFollowing = nullptr;                  // +0x38
    const u8* m_pIsOneTime = nullptr;                    // +0x40: the emitter's
    const u8* m_pIsClamping = nullptr;                   // +0x48
    const BoneModelList* m_pModels = nullptr;            // +0x50: the actor's models as of this frame's calc begin
    u8 m_IsBoneSetUp = 0;                                // +0x58: the slots are made
    const s32* m_pBoneIndices[kMaxBones] = {};           // +0x60
    BoneSlot m_Slots[kMaxModels][kMaxBones] = {};        // +0xa0
    s32 m_BoneCounts[kMaxModels] = {};                   // +0x20a0: each model's skeleton's
    f32 m_Scales[kMaxModels] = {};                       // +0x21a0: each model's, -1: not known
    nn::vfx::ParticleAttributeRef m_DefaultAttribute;    // +0x22a0
    bool m_HasDefaultAttribute = false;
};

// f_80520a20 (+0x330): the slots of the actor's models' bones made once (when one has a skeleton), the models' scales
// each frame after that, and the emission's limit: a particle for each model (each bone with IsClamping...)
void BoneEmissionModule::OnCalcBegin(f32, nn::vfx::ModuleCalcBeginInfo& info) {
    const BoneModelList* pOwnerModels = FindOwnerModels(info.pEmitterSet);
    if (pOwnerModels == nullptr) {
        m_MaxEmitCount = 1;
        return;
    }
    const s32 boneCount = ReadValue(m_pBoneCount);
    if (boneCount == 0) {
        m_MaxEmitCount = 0;
        return;
    }
    if ((m_IsBoneSetUp & 1) != 0) {
        m_pModels = FindOwnerModels(info.pEmitterSet);
        if (m_pModels != nullptr && m_pModels->count != 0) {
            std::fill(std::begin(m_Scales), std::end(m_Scales), -1.0f);
            const u32 count = std::min<u32>(m_pModels->count, kMaxModels);
            for (u32 i = 0; i < count; ++i) {
                const void* pSkeleton = GetSkeleton(m_pModels->At(i).pModel);
                if (pSkeleton == nullptr) continue;
                const f32 scale = GetModelScale(pSkeleton);
                m_Scales[i] = m_pModels->At(i).scale * scale;
            }
        }
    } else {
        m_pModels = FindOwnerModels(info.pEmitterSet);
        const s32 bones = ReadValue(m_pBoneCount);
        if (m_pModels != nullptr && m_pModels->count != 0 && bones != 0) {
            std::memset(m_BoneCounts, 0, sizeof m_BoneCounts);
            std::fill(std::begin(m_Scales), std::end(m_Scales), -1.0f);
            const s32 slotCount = std::min(bones, kMaxBones);
            const u32 count = std::min<u32>(m_pModels->count, kMaxModels);
            bool isFound = false;
            for (u32 i = 0; i < count; ++i) {
                const void* pModel = m_pModels->At(i).pModel;
                const void* pSkeleton = GetSkeleton(pModel);
                if (pSkeleton == nullptr) continue;
                const s32 skeletonBones =
                    engine::CallVirtual<s32>("vfx_bone_emission_bone_count", kSkeletonVirtual_GetBoneCount, pSkeleton);
                m_BoneCounts[i] = skeletonBones;
                for (s32 j = 0; j < slotCount; ++j) {
                    const s32 index = ReadValue(m_pBoneIndices[j]);
                    const s32 bone = index < 0 ? 0 : std::min(index, skeletonBones - 1);
                    m_Slots[i][j] = {pModel, static_cast<u64>(static_cast<u32>(bone << 16))};
                }
                isFound = true;
            }
            m_IsBoneSetUp = isFound ? 1 : 0;
        }
    }
    const s32 perModel = ReadValue(m_pIsClamping) != 0 ? boneCount : 1;
    m_MaxEmitCount = perModel * static_cast<s32>(pOwnerModels->count);
}

// The particle's model (its index over the models) and bone (the round of the models over BoneCount, at most the
// eighth): the slot's bone through the model, else the skeleton's by its BoneIndex. False: no bones, no models, or a
// model that does not emit for an emitter that is not one-time
bool BoneEmissionModule::PlaceOnBone(s32 index, const BoneModelList& models, BonePlacement* pOut) const {
    const u32 boneCount = static_cast<u32>(ReadValue(m_pBoneCount));
    if (boneCount == 0 || models.count == 0) return false;
    const u32 modelIndex = static_cast<u32>(index) % models.count;
    const u32 round = static_cast<u32>(index) / models.count;
    const BoneModelEntry& entry = models.pEntries[modelIndex];
    const bool isEmitting = (entry.flags & 1) != 0;
    if (!isEmitting && (ReadValue(m_pIsOneTime) & 1) == 0) return false;
    const void* pSkeleton = GetSkeleton(entry.pModel);
    if (pSkeleton == nullptr) return false;
    s32 skeletonBones = modelIndex < kMaxModels ? m_BoneCounts[modelIndex] : 0;
    if (skeletonBones == 0) {
        skeletonBones = engine::CallVirtual<s32>("vfx_bone_emission_bone_count", kSkeletonVirtual_GetBoneCount, pSkeleton);
    }
    const u32 slotIndex = std::min<u32>(round % boneCount, kMaxBones - 1);

    nn::util::MatrixRowMajor4x3f matrix{};
    bool isPlaced = false;
    if (modelIndex < kMaxModels) {
        const BoneSlot& slot = m_Slots[modelIndex][slotIndex];
        isPlaced = slot.pModel != nullptr &&
                   engine::CallVirtual<bool>("vfx_bone_emission_bone_valid", kModelVirtual_IsBoneValid, slot.pModel, &slot.handle) &&
                   engine::CallVirtual<bool>("vfx_bone_emission_bone_matrix", kModelVirtual_CalcBoneMatrix, slot.pModel, &matrix,
                                             &slot.handle);
    }
    if (!isPlaced) {
        const s32 wanted = ReadValue(m_pBoneIndices[slotIndex]);
        const s32 bone = wanted < 0 ? 0 : std::min(wanted, skeletonBones - 1);
        engine::CallVirtual<void>("vfx_bone_emission_skeleton_matrix", kSkeletonVirtual_CalcBoneMatrix, pSkeleton, &matrix,
                                  bone);
    }
    pOut->position = {matrix.m[0][3], matrix.m[1][3], matrix.m[2][3]};
    pOut->scale = 0.0f;
    if (isEmitting) {
        const f32 kept = modelIndex < kMaxModels ? m_Scales[modelIndex] : -1.0f;
        if (modelIndex < kMaxModels && kept >= 0.0f) {
            pOut->scale = kept;
        } else {
            const f32 scale = GetModelScale(pSkeleton);
            pOut->scale = models.At(modelIndex).scale * scale;
        }
    }
    return true;
}

// The bone's position into the emitter's space and the scale into DefaultParticleAttribute's y. The engine's emitter
// matrix here is the local one (scaled rotation L, translation T) over the set's: each set column through L, the set's
// position through L plus T
void BoneEmissionModule::Place(nn::vfx::ParticleAccessor& particle, const nn::vfx::Emitter& emitter,
                               const nn::vfx::EmitterSet& set, const BonePlacement& placement) const {
    const nn::util::MatrixColumnMajor4x3f local = emitter.CalcLocalMatrix();
    const nn::util::MatrixColumnMajor4x3f setMatrix = set.GetMatrix();
    const auto throughLocal = [&](const nn::util::Float4& v) -> nn::util::Float4 {
        return {local.c[0].x * v.x + local.c[1].x * v.y + local.c[2].x * v.z,
                local.c[0].y * v.x + local.c[1].y * v.y + local.c[2].y * v.z,
                local.c[0].z * v.x + local.c[1].z * v.y + local.c[2].z * v.z, 0.0f};
    };
    nn::util::MatrixColumnMajor4x3f world;
    for (s32 i = 0; i < 3; ++i) world.c[i] = throughLocal(setMatrix.c[i]);
    const nn::util::Float4 position = throughLocal(setMatrix.c[3]);
    world.c[3] = {position.x + local.c[3].x, position.y + local.c[3].y, position.z + local.c[3].z, 0.0f};

    nn::util::MatrixColumnMajor4x3f inverse;
    nn::util::MatrixInverse(&inverse, world);
    nn::util::Float3 inEmitter;
    nn::util::VectorTransform(&inEmitter, placement.position, inverse);
    particle.SetFloat3(emitter.GetPositionAttribute(), inEmitter);

    if (!m_HasDefaultAttribute) return;
    const nn::vfx::ParticleAttributeBuffer& buffer = *particle.pAttributes;
    nn::util::Float4 value;
    std::memcpy(&value, buffer.pData + buffer.stride * static_cast<s64>(particle.index) + m_DefaultAttribute.offset, sizeof value);
    value.y = placement.scale;
    particle.SetFloat4(m_DefaultAttribute, value);
}

// f_80a54870 (+0x358): without the actor's models, at the world's origin with scale 1
bool BoneEmissionModule::OnParticleInit(nn::vfx::ParticleAccessor& particle, nn::vfx::ParticleInitInfo& info) {
    if (info.pEmitter == nullptr) return false;
    const BoneModelList* pModels = m_pModels != nullptr ? m_pModels : FindOwnerModels(info.pEmitterSet);
    BonePlacement placement;
    if (pModels != nullptr && !PlaceOnBone(particle.index, *pModels, &placement)) return false;
    Place(particle, *info.pEmitter, *info.pEmitterSet, placement);
    return true;
}

// f_8003c440 (+0x360): the same each frame with IsFollowingPositionAfterSpawnEnabled
void BoneEmissionModule::OnParticlePreCalc(f32, nn::vfx::ParticleAccessor& particle, nn::vfx::ParticlePreCalcInfo& info) {
    if (info.pEmitter == nullptr || ReadValue(m_pIsFollowing) != 1) return;
    const BoneModelList* pModels = m_pModels != nullptr ? m_pModels : FindOwnerModels(info.pEmitterSet);
    BonePlacement placement;
    if (pModels != nullptr && !PlaceOnBone(particle.index, *pModels, &placement)) return;
    Place(particle, *info.pEmitter, *info.pEmitterSet, placement);
}

// In the emitter's memory, else from the sets' heap (as the other custom modules)
class BoneEmissionResource final : public nn::vfx::ModuleResource {
public:
    nn::vfx::Module* CreateModule(nn::vfx::ModuleCreateInfo& info) override {
        void* pMemory = nullptr;
        if (info.pAllocator != nullptr) {
            pMemory = info.pAllocator->Allocate(sizeof(BoneEmissionModule), alignof(BoneEmissionModule));
        } else if (info.pContext != nullptr && info.pContext->GetHostSetHeap() != nullptr) {
            pMemory = info.pContext->GetHostSetHeap()->Allocate(sizeof(BoneEmissionModule), alignof(BoneEmissionModule));
        }
        if (pMemory == nullptr) return nullptr;
        auto* pModule = std::construct_at(static_cast<BoneEmissionModule*>(pMemory));
        return pModule->Init(*this, info) ? pModule : nullptr;
    }
    nn::vfx::AlignedSize GetModuleSize() override { return {sizeof(BoneEmissionModule), alignof(BoneEmissionModule)}; }
};

}  // namespace

nn::vfx::ModuleResource* CreateVfxBoneEmissionResource(nn::vfx::InitContext* pContext) {
    if (pContext == nullptr || pContext->GetHostHeap() == nullptr) return nullptr;
    void* pMemory = pContext->GetHostHeap()->Allocate(sizeof(BoneEmissionResource), alignof(BoneEmissionResource));
    return pMemory != nullptr ? std::construct_at(static_cast<BoneEmissionResource*>(pMemory)) : nullptr;
}

}  // namespace gsys
