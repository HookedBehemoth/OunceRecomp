#pragma once

#include <cfloat>
#include <cstring>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_PassKeyDraw.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SunShadow.h"
#include "nvn/nvn_Procs.h"

// What the scene's phases share (gsys_ScenePhases.cpp, gsys_SceneLights.cpp)

namespace gsys::scene {

constexpr u32 kRenderBufferEnd = 0x28 / 8;
constexpr u32 kL2Cache = 0x100;
constexpr u32 kTargetBarrier = 0x12;
constexpr u32 kShaderBarrier = 0x11;
constexpr s32 kAnySortKey = -1;

constexpr s32 kTexture_FogB = 2;
constexpr s32 kTexture_FogA = 11;
constexpr s32 kTexture_Fluid = 17;
constexpr s32 kTexture_Sampled = 18;
constexpr s32 kTexture_Skin = 3;
constexpr s32 kTexture_LocalShadow = 4;
constexpr s32 kTexture_LightDirection = 5;
constexpr s32 kTexture_Surfaces = 9;
constexpr s32 kTexture_PartB = 10;
constexpr s32 kTexture_PartOutput = 23;
constexpr s32 kTexture_FogC = 27;
constexpr s32 kTexture_FogD = 28;
constexpr s32 kTexture_FogDepth = 29;

template <typename T>
T& GetObject(const void* pAddress) { return **static_cast<T* const*>(pAddress); }

/// The system's own textures (the first part)
struct SystemTextures {
    u8 reserved00[0x18] = {};
    const void* pFluid = nullptr;   // +0x18: texture samplers
    u8 reserved20[8] = {};
    const void* pFog = nullptr;     // +0x28
    const void* pCubeA = nullptr;   // +0x30
    const void* pCubeB = nullptr;   // +0x38
    const void* pLight = nullptr;   // +0x40
};
static_assert(NN_OFFSETOF(SystemTextures, pFluid) == 0x18);
static_assert(NN_OFFSETOF(SystemTextures, pFog) == 0x28);
static_assert(NN_OFFSETOF(SystemTextures, pLight) == 0x40);

inline const SystemTextures& GetSystemTextures() { return GetObject<SystemTextures>(engine::GetAddresses().pSystemTextures); }
inline void* GetVfxManager() { return &GetObject<u8>(engine::GetAddresses().pVfxManager); }

/// The receiver of the sun shadow's light direction, with the fields after it
struct ReceiverWithMode : LightDirectionReceiver {
    u8 reserved250[0x18] = {};
    s32 depthKind = 0;   // +0x268: 1: the reduced depth is read
    u8 reserved26c[0x1c] = {};
    s32 hasTemporary = 0;   // +0x288: not 0
    u8 reserved28c[0x7c] = {};
    u8 hasUnk308 = 0;    // +0x308: bit 0, as of the next three: the textures have more channels
    u8 reserved309[0x3f] = {};
    u8 hasUnk348 = 0;    // +0x348
    u8 reserved349[0xff] = {};
    u8 hasUnk448 = 0;    // +0x448
    u8 reserved449[0x9f] = {};
    u8 hasHalf = 0;      // +0x4e8: 1
    u8 reserved4e9[0x1f] = {};
    u8 isHalfReduced = 0;   // +0x508: not 0: half is a quarter
    u8 reserved509[0x5f] = {};
    u8 hasUnk568 = 0;    // +0x568

    /// The frame's textures of the light's direction, with their samplers and targets (pass_shadow_prepass_light)
    /// @return the buffer of the main one; null when off
    agl::RenderBuffer* AllocateTextures(agl::DrawHolder& holder, u32 viewSlot, u32 width, u32 height);
};
static_assert(sizeof(LightDirectionReceiver) == 0x250);
static_assert(NN_OFFSETOF(ReceiverWithMode, hasTemporary) == 0x288);
static_assert(NN_OFFSETOF(ReceiverWithMode, hasHalf) == 0x4e8);
static_assert(NN_OFFSETOF(ReceiverWithMode, hasUnk568) == 0x568);

inline s32 GetDepthKind(const RenderPipeline& pipeline) {
    return static_cast<const ReceiverWithMode*>(pipeline.shadowModule.pLightReceiver)->depthKind;
}

inline const agl::record::ShownTexture& AsShown(const u8* pSampler) {
    return *reinterpret_cast<const agl::record::ShownTexture*>(pSampler);
}

inline void Barrier(agl::DrawHolder& holder, u32 bits) {
    const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
    nvn::GetProcs().CommandBufferBarrier(holder.pCommands, takesL2 ? bits | kL2Cache : bits);
}

inline void SetTexture(RmViewRecord& view, s32 slot, const void* pTexture) {
    if ((view.viewFlags & RmViewRecord::ViewFlag_KeepTextures) != 0) return;
    auto& table = reinterpret_cast<agl::SystemTextureTable&>(view);
    table.pSamplers[slot] = static_cast<agl::TextureSamplerData*>(const_cast<void*>(pTexture));
    table.slots[slot].flags &= static_cast<u8>(~agl::SystemTextureTable::Slot::Flag_Fallback);
}

inline void BeginView(agl::DrawHolder& holder, const RmViewRecord& view) {
    agl::record::BeginView(holder, reinterpret_cast<const agl::record::ViewTargets&>(view));
}

inline void EndView(agl::DrawHolder& holder, const RmViewRecord& view) {
    auto* pTarget = const_cast<RmViewViewport*>(view.pViewport);
    if (pTarget == nullptr) return;
    void* pCode = engine::GetVirtual(pTarget, kRenderBufferEnd);
    if (pCode == engine::GetAddresses().pRenderBufferEnd) {
        agl::record::PopTarget(holder);
    } else {
        engine::GetCalls().render_buffer_end(pCode, pTarget, &holder);
    }
}

/// The slot shows the texture until what it showed is put back; nothing while another is shown like this
inline void ShowMeanwhile(RmViewRecord& view, s32 slot, const void* pTexture) {
    auto& table = reinterpret_cast<agl::SystemTextureTable&>(view);
    auto*& pSaved = reinterpret_cast<agl::TextureSamplerData*&>(table.slots[slot].unk00);
    if (pSaved != nullptr) return;
    pSaved = table.pSamplers[slot];
    SetTexture(view, slot, pTexture);
}

/// The key of a pass over one of the view's queues, as the game makes it
inline PassCallKey MakeKey(const char* pName, RenderQueue& queue, u32 itemMask, u32 passByte, s32 tableIndex, u64 passFlags,
                           u32 viewIndex = 0) {
    constexpr usize kVtableHeader = 0x10;
    const engine::Addresses& addresses = engine::GetAddresses();
    PassCallKey call;
    RenderPassKey& key = call.key;
    key.itemMask = itemMask;
    key.passByte = passByte;
    key.viewIndex = viewIndex;
    key.unk0c = RenderPassKey::NoUnk0c;
    key.tableIndex = tableIndex;
    key.passFlags = passFlags;
    key.channelMask = 0xffffffffu;
    key.unk28 = 1;
    key.slotOverride = -1;
    key.passKind = -1;
    for (f32& value : key.blendColor) value = 1.0f;
    // (jobs are found by the key's bytes, and the empty delegate is part of them: the game's class)
    void* pNoDraw[4] = {static_cast<u8*>(addresses.pNoShapeDraw) + kVtableHeader};
    static_assert(sizeof(pNoDraw) == sizeof(key.perShapeDraw));
    std::memcpy(static_cast<void*>(&key.perShapeDraw), pNoDraw, sizeof(pNoDraw));
    key.pName = pName;
    key.scissor[0] = key.scissor[1] = FLT_MAX;
    key.scissor[2] = key.scissor[3] = -FLT_MAX;
    key.viewport.vtable = reinterpret_cast<decltype(key.viewport.vtable)>(static_cast<u8*>(addresses.pViewportVtable) + kVtableHeader);
    key.viewport.bounds = {FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX, *static_cast<const s32*>(addresses.pViewportMode), 0.0f, 1.0f};
    call.pQueue = &queue;
    call.range = 0xffffffff00000000ull;   // from 0, the whole queue
    return call;
}

}  // namespace gsys::scene
