// The effect manager's start state (VfxManager::Init). Most of its fields have no known name.
#include <algorithm>
#include <iterator>
#include <limits>

#include "gsys/gsys_VfxDraw.h"
#include "nn/vfx/vfx_Renderer.h"

namespace gsys {

void VfxManagerNames::Init() {
    unk04 = 0;
    unk18 = 0;
    unk20 = 0;
    unk00 = 0x10000;
    unk08 = 0;
    unk0c = -1;
    unk10 = 0;
    unk24[0] = 1;
    unk24[1] = 5;
    unk2c[0] = 0x15;
    unk2c[1] = 0x15;
    unk38 = 0;
    unk40 = -1;
    unk48 = -1;
    unk50 = 1;
    unk54 = 10.0f;
    unk58 = 0;
    unk60 = 0;
    std::fill(std::begin(unk68), std::end(unk68), 0);
    pNameA = nameA;
    nameACapacity = static_cast<s32>(sizeof(nameA));
    nameA[0] = '\0';
    nameA[sizeof(nameA) - 1] = '\0';
    pNameB = nameB;
    nameBCapacity = static_cast<s32>(sizeof(nameB));
    nameB[0] = '\0';
    nameB[sizeof(nameB) - 1] = '\0';
    unk238 = 0;
    unk240 = 0;
}

void BindNoVfxSystem(nn::vfx::System*, nn::vfx::CameraBlock& cb) { cb.reservedD8 = 0; }

void VfxManager::Init(const VfxManagerConfig& startConfig) {
    unk0008 = 0;
    unk0010 = 0;
    unk1018 = 0;
    unk1020 = 0;
    unk1024[0] = 0;
    unk1024[1] = 0;
    pSystem = nullptr;
    unk1038 = 0;
    names.Init();
    for (VfxManagerList& list : lists) std::fill(std::begin(list.unk00), std::end(list.unk00), 0);
    for (VfxManagerFlags& group : flagGroups) {
        group.unk00 = 0;
        group.unk02 = 0;
    }
    unk1360 = 0;
    unk1364 = 1;
    flags = 0;
    pBindFunction = BindNoVfxSystem;
    unk1388 = 0;
    unk1390 = 0;
    unk1392 = 0;
    std::fill(std::begin(unk1394), std::end(unk1394), 0);
    pUnk13d8 = VfxManagerUnk13d8;
    unk13e0 = 1.0f;
    unk13e4 = 0xc00;
    unk13e8 = -0xc01;
    methodEnable = ~0u;
    std::fill_n(unk13f0, 3, std::numeric_limits<f32>::max());
    unk13f0[3] = 800.0f;
    unk13f0[4] = 800.0f;
    waterVariation = 1;
    kind4Variation = 1;
    unk140c = -1;
    tailParam = 0.01f;
    unk1414 = -1;
    unk1418 = 0;
    unk141c = 0;
    for (VfxManagerRecord& record : records) {
        record.unk00[0] = 0;
        record.unk00[1] = 0;
        record.unk08 = 0;
    }
    std::fill(std::begin(unk1954), std::end(unk1954), 0);
    std::fill(std::begin(profileTicks), std::end(profileTicks), 0);
    for (u64& start : profileStart) start = GetVfxSystemTick();
    std::fill(std::begin(profileSlot), std::end(profileSlot), -1);
    std::fill(std::begin(profileOff), std::end(profileOff), 0);
    tickA = GetVfxSystemTick();
    unk1a08 = 0;
    tickB = GetVfxSystemTick();
    unk1a18 = 0;
    std::fill(std::begin(unk1a1c), std::end(unk1a1c), 0);
    unk1a2c[0] = 30.0f;
    unk1a2c[1] = 30.0f;
    pName = VfxManagerName;
    unk1a40 = 0;
    InitVfxManagerMutex(mutex);
    unk1a68[0] = {0.0f, 0.0f, 0.0f, 0.0f};
    unk1a68[1] = {0.0f, 0.0f, 0.0f, 1.0f};
    std::fill(std::begin(unk1a88), std::end(unk1a88), -1);
    std::fill(std::begin(unk1ab0), std::end(unk1ab0), 0);
    unk1ad8 = -1;
    unk1ae0 = -1;
    unk1ae8[0] = 0;
    unk1ae8[1] = 0;
    unk1af8 = -1;
    config = startConfig;
}

}  // namespace gsys
