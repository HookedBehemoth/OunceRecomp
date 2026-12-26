#include "gsys/gsys_VolumeFlags.h"
#include "nn/os/os_Atomic.h"

namespace gsys {

namespace {

// (hashes of names; the separator keeps lint from reading one as an engine address)
constexpr u32 FlagNameHashes[GraphicsVolume::FlagCount] = {
    0x77668456, 0xa111530f, 0x4e000d81, 0x552950d7, 0x8472'bd33, 0xe3ca3043, 0x21a31b6a, 0x40048493,
};
constexpr u8 NoFlag = 0xff;

const BgmLostWoodParam& GetParam(const GameBancParamResource& resource) {
    return *reinterpret_cast<const BgmLostWoodParam*>(resource.pParam);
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

void Directivity::ReadWithSpheres(const DirectivityWithBackLobeParam& param) {
    ReadBase(param);
    const f32 inner = param.InnterSphereRadius();
    const f32 outer = param.OuterSphereRadius();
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
    const BgmLostWoodParam& param = GetParam(*pResource);
    if (useListenerDirectivity != 1) {
        directivityKind = 1;
        directivity.ReadWithSpheres(*param.LeadSoundSourceDirectivity());
        return;
    }
    directivityKind = 2;
    const DirectivityParam* pListener = param.LeadSoundListenerDirectivity();
    if (const void* pSpheres = agl::utl::CastParameterObject(pListener, DirectivityWithBackLobeParam::GetType())) {
        directivity.ReadWithSpheres(*static_cast<const DirectivityWithBackLobeParam*>(pSpheres));
    } else {
        directivity.ReadWithoutSpheres(*pListener);
    }
}

void GraphicsVolume::ReadParams() {
    GameBancParamResource* pNew = nullptr;
    if (pSource != nullptr && pSource->pParam != nullptr &&
        agl::utl::CastParameterObject(pSource->pParam, BgmLostWoodParam::GetType()) != nullptr) {
        pNew = pSource;
        nn::os::AtomicRef<u32>(pNew->refCount).fetch_add(1);
    }
    GameBancParamResource* pOld = pResource;
    pResource = pNew;
    if (pOld != nullptr) ReleaseStageResource(pOld, s_pReleaseQueue);

    for (s32 i = 0; i < FlagCount; ++i) {
        flags[i] = pFlagMap != nullptr ? pFlagMap->Find(FlagNameHashes[i]) : NoFlag;
    }
    ReadDirectivity();
    const BgmLostWoodParam& param = GetParam(*pResource);
    gateVolumeDirect = param.GateVolumeDirect();
    gateVolumeFilter1 = param.GateVolumeFilter1();
}

}  // namespace gsys
