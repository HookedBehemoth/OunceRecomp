// The effect manager's start state (VfxManager::Init). Most of its fields have no known name.
#include <algorithm>
#include <iterator>
#include <limits>

#include "agl/agl_DrawHolder.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/gfx/gfx_StateInfo.h"
#include "nn/os/os_Mutex.h"
#include "nn/os/os_Tick.h"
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

namespace {

u64 GetTick() { return static_cast<u64>(nn::os::GetSystemTick()); }

}  // namespace

void VfxManager::Construct() {
    pVtable = s_VfxManagerVirtuals;
    unk0008 = 0;
    unk0010 = 0;
    unk1018 = 0;
    unk1020 = 0;
    unk1024[0] = 0;
    unk1024[1] = 0;
    pSystem = nullptr;
    effectModelHeap = 0;
    names.Init();
    nn::util::FillMemory(blendStates, 0, sizeof(blendStates));
    for (VfxBlendTargetMemory& memory : blendTargetMemory) {
        memory.unk00 = 0;
        memory.unk02 = 0;
    }
    unk1360 = 0;
    unk1364 = 1;
    flags = {};
    pBindFunction = reinterpret_cast<VfxBindFunction>(engine::addresses.pVfxNoBindFunction);
    unk1388 = 0;
    unk1390 = 0;
    unk1392 = 0;
    std::fill(std::begin(unk1394), std::end(unk1394), 0);
    pUnk13d8 = engine::pEmptyString;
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
    for (VfxGroupEffects& group : groups) std::fill(std::begin(group.unk44), std::end(group.unk44), 0);
    std::fill(std::begin(profileTicks), std::end(profileTicks), 0);
    for (u64& start : profileStart) start = GetTick();
    std::fill(std::begin(profileSlot), std::end(profileSlot), VfxProfileSlot::None);
    std::fill(std::begin(profileOff), std::end(profileOff), 0);
    tickA = GetTick();
    unk1a08 = 0;
    calcStart = GetTick();
    isCalcTimed = 0;
    std::fill(std::begin(unk1a1c), std::end(unk1a1c), 0);
    unk1a2c[0] = 30.0f;
    unk1a2c[1] = 30.0f;
    pName = VfxManagerName;
    unk1a40 = 0;
    nn::os::InitializeMutex(&groupsMutex, true, 0);
    unk1a68[0] = {0.0f, 0.0f, 0.0f, 0.0f};
    unk1a68[1] = {0.0f, 0.0f, 0.0f, 1.0f};
    std::fill(std::begin(unk1a88), std::end(unk1a88), -1);
    std::fill(std::begin(unk1ab0), std::end(unk1ab0), 0);
    unk1ad8 = -1;
    unk1ae0 = -1;
    unk1ae8[0] = 0;
    unk1ae8[1] = 0;
    unk1af8 = -1;
    config = s_VfxManagerConfig;
}

void VfxManager::InitBlendStates() {
    const auto* pDevice = static_cast<const nn::gfx::Device*>(agl::GetRenderManager().pDevice);
    using nn::gfx::BlendFactor;
    using nn::gfx::BlendFunction;
    struct Factors {
        BlendFactor sourceColor, destinationColor;
        BlendFunction colorFunction;
        BlendFactor sourceAlpha, destinationAlpha;
        BlendFunction alphaFunction;
    };
    static constexpr Factors kFactors[3] = {
        {BlendFactor::SourceAlpha, BlendFactor::OneMinusSourceAlpha, BlendFunction::Add, BlendFactor::Zero,
         BlendFactor::OneMinusSourceAlpha, BlendFunction::Add},
        {BlendFactor::SourceAlpha, BlendFactor::One, BlendFunction::Add, BlendFactor::Zero, BlendFactor::One,
         BlendFunction::Add},
        {BlendFactor::One, BlendFactor::One, BlendFunction::Max, BlendFactor::One, BlendFactor::One, BlendFunction::Min},
    };
    constexpr u16 Flag_IndependentBlend = 1u << 2;
    for (s32 i = 0; i < 3; ++i) {
        nn::gfx::BlendStateInfo info{};
        nn::gfx::BlendTargetStateInfo target{};
        target.flags |= nn::gfx::BlendTargetStateInfo::Flag_Blend;
        info.pTargets = &target;
        info.targetCount = 1;
        info.flags &= ~Flag_IndependentBlend;
        target.sourceColor = kFactors[i].sourceColor;
        target.destinationColor = kFactors[i].destinationColor;
        target.colorFunction = kFactors[i].colorFunction;
        target.sourceAlpha = kFactors[i].sourceAlpha;
        target.destinationAlpha = kFactors[i].destinationAlpha;
        target.alphaFunction = kFactors[i].alphaFunction;
        blendStates[i].SetMemory(&blendTargetMemory[i], info.CalcMemorySize());
        nn::gfx::InitializeState(&blendStates[i], pDevice, info);
    }
}

}  // namespace gsys
