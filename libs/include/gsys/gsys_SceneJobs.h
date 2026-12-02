#pragma once

#include "agl/agl_CubeMap.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_RenderJobEvent.h"
#include "gsys/gsys_ViewRequests.h"
#include "nn/types.h"

// What the scene does in the render pipeline's jobs

namespace gsys {

/// The scene's +0xc20 object (its meaning is U): some values of a view's item
struct EnvC20 {
    static constexpr u32 Flag_On = 1u << 0;
    static constexpr u32 Flag_Unk1 = 1u << 1;
    static constexpr u32 Flag_Unk2 = 1u << 2;
    static constexpr u32 Flag_Unk3 = 1u << 3;
    static constexpr u32 Flag_Unk4 = 1u << 4;
    static constexpr u32 Flag_Unk5 = 1u << 5;
    static constexpr u32 Flag_Unk7 = 1u << 7;
    static constexpr u32 Flag_Unk9 = 1u << 9;
    static constexpr u32 Flag_Unk10 = 1u << 10;
    static constexpr u32 Flag_Unk11 = 1u << 11;
    static constexpr u32 Flag_Unk12 = 1u << 12;
    static constexpr u32 Flag_Unk13 = 1u << 13;
    static constexpr u32 Flag_Unk14 = 1u << 14;

    u8 reserved00[0x10] = {};
    u32 flags = 0;        // +0x10
    u8 reserved14[0x14] = {};
    f32 unk28 = 0.0f;
    f32 unk2c = 0.0f;
    f32 unk30 = 0.0f;
    f32 unk34 = 0.0f;
    f32 unk38 = 0.0f;
    f32 unk3c = 0.0f;
    f32 unk40 = 0.0f;

    void WriteValues(RmItemC20Values* pValues) const;   // f_80353560
};
static_assert(NN_OFFSETOF(EnvC20, flags) == 0x10);
static_assert(NN_OFFSETOF(EnvC20, unk40) == 0x40);

/// The scene's +0xc40 object
struct EnvC40 {
    static constexpr s32 SetCount = 3;

    u8 reserved00[8] = {};
    ViewRequestSet* pSets[SetCount] = {};   // +0x08
};

/// The scene's +0xb08 object
struct EnvB08 {
    u8 reserved00[8] = {};
    u32 count = 0;                   // +0x08 (zeroed each frame)
    u8 reserved0c[0xc] = {};
    RenderQueue* pQueue = nullptr;   // +0x18
};

/// The scene's +0xb98 object: the white balance's rows
struct EnvB98 {
    u8 reserved00[8] = {};
    nn::util::Float4 rows[3] = {};   // +0x08 (w: 0)
};

/// The scene's +0xbe8 object: the frame's actors, some of them in each frame
struct EnvBe8 {
    static constexpr u32 LifeRounds = 2;   // rounds an actor that is no longer seen keeps its attachment

    u8 reserved00[8] = {};
    u32 next = 0;         // +0x08: the first actor of the next frame
    u32 frameCount = 0;   // +0x0c: the frames a round takes
    u32 roundStart = 0;   // +0x10: the frame counter at the round's start

    /// f_8002b300
    void Update(WaterVolumeObject& water, EnvBa0& lights, const SceneActorGlobals& globals);
    /// What was last seen in that frame is seen no more
    bool IsOver(u32 frame) const { return frame + frameCount * LifeRounds < roundStart; }

private:
    void UpdateActor(SceneActor& actor, u32 frame, WaterVolumeObject& water, EnvBa0& lights,
                     const SceneActorGlobals& globals);
};
static_assert(NN_OFFSETOF(EnvBe8, roundStart) == 0x10);

/// The scene's +0xbf8 object: something is done in one of eight frames
struct EnvBf8 {
    static constexpr u32 FrameCount = 8;

    u32 frame = 0;

    void Update(agl::env::CubeProbeCopy& probe, u8* pIsLastFrame);   // f_831f6180
};

struct PhysicsWorld;   // gsys_Water.h

/// What the frame's jobs read of the engine's globals
struct SceneJobGlobals {
    const RmGraphicsState* pGraphics = nullptr;   // *[g_84e5e258]
    const EnvPlayer* pPlayer = nullptr;           // *[g_84c9e740]
    VfxGsysState* pVfxGsys = nullptr;             // *[g_84c9e870]
    const FrameTimer* pFrameTimer = nullptr;      // *[g_84eb4b20]
    SceneActorGlobals actors;
    PhysicsWorld* pPhysics = nullptr;             // *[g_84c9df00]
    u8* pIsLastOfEight = nullptr;                 // *[g_84ca7c50] + 0x1e5
};

/// The listener whose job it is: the scenes' numbers
constexpr u32 kMainSceneListener = 0;
constexpr u32 kSecondSceneListener = 1;

/// A job of the frame of the scene (f_831f25a0)
bool RunSceneFrameJob(RmScene& scene, const FrameJobEvent& event, const SceneJobGlobals& globals);

/// A view's jobs of the main scene
enum ViewJob : u32 {
    ViewJob_Requests = 0,
    ViewJob_Af8 = 1,
    ViewJob_CameraUnk2e8 = 2,
    ViewJob_PostScales = 3,
    ViewJob_SunOcclusion = 5,
    ViewJob_DepthOfField = 6,
    ViewJob_SystemTextures = 7,
    ViewJob_Cascades = 8,
    ViewJob_WaterVolumes = 9,
    ViewJob_ItemCamera = 11,
    ViewJob_LightBlocks = 12,
    ViewJob_ScreenSpaceShadow = 13,
    ViewJob_GpuCullCamera = 14,
    ViewJob_ShadowBoxes = 15,
    ViewJob_Ssao = 16,
    ViewJob_LocalShadowCasters = 17,
    ViewJob_LocalShadowLightsFirst = 18,   // five jobs share the lights
    ViewJob_LocalShadowLightsLast = 22,
    ViewJob_C20 = 23,
};

/// A view's job of the scene (env_blocks_view_bind)
bool RunSceneViewJob(RmScene& scene, const ViewJobEvent& event);

}  // namespace gsys
