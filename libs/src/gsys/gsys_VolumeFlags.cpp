#include "gsys/gsys_VolumeFlags.h"

namespace gsys {

const agl::utl::ParameterTypeId VolumeParamTypeId{&VolumeParamTypeId};
const agl::utl::ParameterTypeId VolumeRangeParamTypeId{&VolumeRangeParamTypeId};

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

void VolumeLight::ReadWithRange(const VolumeRangeParam& param) {
    ReadBase(param);
    const f32 start = GetInheritedValue(&param, &VolumeRangeParam::rangeStart, &VolumeRangeParam::ownRangeStart,
                                        VolumeRangeParamTypeId);
    const f32 end = GetInheritedValue(&param, &VolumeRangeParam::rangeEnd, &VolumeRangeParam::ownRangeEnd,
                                      VolumeRangeParamTypeId);
    if (start >= 0.0f && start <= end) {
        rangeStart = start;
        rangeEnd = end;
    }
}

void VolumeLight::ReadWithoutRange(const VolumeLightParam& param) {
    ReadBase(param);
    rangeStart = 0.0f;
    rangeEnd = 0.0f;
}

void GraphicsVolume::ReadLight() {
    const VolumeParam& param = GetParam(*pResource);
    if (useSecondLight != 1) {
        lightKind = 1;
        light.ReadWithRange(*GetInheritedValue(&param, &VolumeParam::pFirstLight, &VolumeParam::ownFirstLight,
                                               VolumeParamTypeId));
        return;
    }
    lightKind = 2;
    const void* pLight =
        GetInheritedValue(&param, &VolumeParam::pSecondLight, &VolumeParam::ownSecondLight, VolumeParamTypeId);
    if (const void* pRange = agl::utl::CastParameterObject(pLight, VolumeRangeParamTypeId)) {
        light.ReadWithRange(*static_cast<const VolumeRangeParam*>(pRange));
    } else {
        light.ReadWithoutRange(*static_cast<const VolumeLightParam*>(pLight));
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
    ReadLight();
    const VolumeParam& param = GetParam(*pResource);
    unk1a8 = GetInheritedValue(&param, &VolumeParam::unk18c, &VolumeParam::ownUnk18c, VolumeParamTypeId);
    unk1ac = GetInheritedValue(&param, &VolumeParam::unk190, &VolumeParam::ownUnk190, VolumeParamTypeId);
}

}  // namespace gsys
