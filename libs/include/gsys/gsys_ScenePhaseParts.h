#pragma once

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Env.h"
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
    u8 reserved30[0x10] = {};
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
};
static_assert(sizeof(LightDirectionReceiver) == 0x250);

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

}  // namespace gsys::scene
