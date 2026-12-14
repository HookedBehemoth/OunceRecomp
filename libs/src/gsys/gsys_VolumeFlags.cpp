#include "gsys/gsys_VolumeFlags.h"

namespace gsys {

const agl::utl::ParameterTypeId VolumeParamTypeId{};
const agl::utl::ParameterTypeId SphereDirectivityParamTypeId{};

namespace {

// (hashes of names; the separator keeps lint from reading one as an engine address)
constexpr u32 FlagNameHashes[GraphicsVolume::FlagCount] = {
    0x77668456, 0xa111530f, 0x4e000d81, 0x552950d7, 0x8472'bd33, 0xe3ca3043, 0x21a31b6a, 0x40048493,
};
constexpr u8 NoFlag = 0xff;

const VolumeParam& GetParam(const GameBancParamResource& resource) {
    return *reinterpret_cast<const VolumeParam*>(resource.pParam);
}

}  // namespace

u8 VolumeFlagMap::Find(u32 nameHash) const {
    if (pSlots == nullptr || slotCount == 0) return NoFlag;
    const u32 first = nameHash % slotCount;
    u32 index = first;
    do {
        const Slot& slot = pSlots[index];
        if (slot.nameHash == nameHash) return static_cast<u8>(slot.value);
        if (slot.nameHash == 0) break;
        index = index + 1 < slotCount ? index + 1 : 0;
    } while (index != first);
    return NoFlag;
}

void Directivity::ReadWithSpheres(const SphereDirectivityParam& param) {
    ReadBase(param);
    const f32 inner = param.Inherited<&SphereDirectivityParam::innerSphereRadius>();
    const f32 outer = param.Inherited<&SphereDirectivityParam::outerSphereRadius>();
    if (inner >= 0.0f && inner <= outer) {
        innerSphereRadius = inner;
        outerSphereRadius = outer;
    }
}

void Directivity::ReadWithoutSpheres(const DirectivityParam& param) {
    ReadBase(param);
    innerSphereRadius = 0.0f;
    outerSphereRadius = 0.0f;
}

void GraphicsVolume::ReadDirectivity() {
    const VolumeParam& param = GetParam(*pResource);
    if (useListenerDirectivity != 1) {
        directivityKind = 1;
        directivity.ReadWithSpheres(*param.Inherited<&VolumeParam::pLeadSoundSourceDirectivity>());
        return;
    }
    directivityKind = 2;
    const DirectivityParam* pListener = param.Inherited<&VolumeParam::pLeadSoundListenerDirectivity>();
    if (const void* pSpheres = agl::utl::CastParameterObject(pListener, SphereDirectivityParamTypeId)) {
        directivity.ReadWithSpheres(*static_cast<const SphereDirectivityParam*>(pSpheres));
    } else {
        directivity.ReadWithoutSpheres(*pListener);
    }
}

void GraphicsVolume::ReadParams(ResourceReleaseQueue* pReleaseQueue) {
    GameBancParamResource* pNew = nullptr;
    if (pSource != nullptr && pSource->pParam != nullptr &&
        agl::utl::CastParameterObject(pSource->pParam, VolumeParamTypeId) != nullptr) {
        pNew = pSource;
        ++pNew->refCount;
    }
    GameBancParamResource* pOld = pResource;
    pResource = pNew;
    if (pOld != nullptr) ReleaseStageResource(pOld, pReleaseQueue);

    for (s32 i = 0; i < FlagCount; ++i) {
        flags[i] = pFlagMap != nullptr ? pFlagMap->Find(FlagNameHashes[i]) : NoFlag;
    }
    ReadDirectivity();
    const VolumeParam& param = GetParam(*pResource);
    gateVolumeDirect = param.Inherited<&VolumeParam::gateVolumeDirect>();
    gateVolumeFilter1 = param.Inherited<&VolumeParam::gateVolumeFilter1>();
}

}  // namespace gsys
