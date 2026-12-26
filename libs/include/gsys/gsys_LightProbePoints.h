#pragma once

#include "agl/agl_Draw.h"
#include "engine/engine_Boundary.h"
#include "agl/agl_DrawContext.h"
#include "gsys/gsys_Env.h"
#include "nn/os/os_Mutex.h"

namespace gsys {

/// A model's point, where the light probes are interpolated
struct LightProbePoint {
    nn::util::Float3 position;   // +0x00
    s32 slot;                    // +0x0c: above 0: in use
};
static_assert(sizeof(LightProbePoint) == 0x10);

struct LightProbePointSlot {
    nn::os::MutexType mutex;     // +0x00
    LightProbePoint point;       // +0x20
    u64 frame;                   // +0x30: the frame the point was set in
};
static_assert(NN_OFFSETOF(LightProbePointSlot, point) == 0x20);
static_assert(sizeof(LightProbePointSlot) == 0x38);

/// What the game's update of the points' view is given: the view's camera at +0x18
struct LightProbeViewEvent {
    u8 reserved00[0x18] = {};
    const agl::ViewCamera* pCamera = nullptr;   // +0x18
};
static_assert(NN_OFFSETOF(LightProbeViewEvent, pCamera) == 0x18);

/// What the interpolation is run with
struct LightProbeDispatchArg {
    const agl::TextureSampler* pInnerMaskLinear = nullptr;    // +0x00
    const agl::TextureSampler* pInnerMaskNearest = nullptr;   // +0x08
    RmViewRecord* pView = nullptr;                            // +0x10
};
static_assert(sizeof(LightProbeDispatchArg) == 0x18);

/// The points' manager (the scene's +0xc80): each frame the points set in it, and some of the older ones, are interpolated
/// on the GPU
struct LightProbePoints {
    /// The view as the program reads it
    struct View {
        nn::util::MatrixRowMajor4x3f view{};         // +0x00
        nn::util::MatrixRowMajor4x4f projection{};   // +0x30
        f32 clipMin = 0.0f;                          // +0x70: the nearest clip space depth
        f32 invClipRange = 0.0f;                     // +0x74
        u32 reserved78[2] = {};                      // +0x78
    };
    static_assert(sizeof(View) == 0x80);

    static constexpr s32 MaxOldPoints = 2000;   // of a frame
    static constexpr s32 OptionCount = 4;

    const void* pVtable;                        // +0x000
    agl::ShaderStorageBlock resultBlock;        // +0x008: the light at the points
    u8 reserved098[0xd0 - 0x98];
    s32 slotCount;                              // +0x0d0
    u8 reserved0d4[4];
    LightProbePointSlot* pSlots;                // +0x0d8
    u64 frame;                                  // +0x0e0
    u8 reserved0e8[4];
    s32 nextSlot;                               // +0x0ec: where a frame's slots start
    agl::ShaderStorageBlock pointBlock;         // +0x0f0: the frame's points
    agl::ShaderStorageBlock unkBlock180;        // +0x180
    const agl::ShaderProgram* pProgram;         // +0x210: light_probe_interpolator
    u8 options[OptionCount];                    // +0x218: the program's options' values
    View view;                                  // +0x21c
    u8 reserved29c[4];
    agl::UniformBlock viewBlock;                // +0x2a0
    u8 isReady;                                 // +0x328: 1

    /// Where the slot's model asks for its light from now on (the class's virtual function +0x18)
    void SetPoint(s32 slot, const nn::util::Float3& position);
    /// The camera of a view into the view block's next copy
    void SetView(const sead::Frustum& frustum, sead::DepthMode graphicsDepthMode);
    /// The same of the event's camera in the graphics' depth mode
    GUEST_REPLACE() void SetView(const LightProbeViewEvent& event);

    void Dispatch(agl::JobHolder& holder, const LightProbeDispatchArg& arg);

private:
    u32 WritePoints(u64 thisFrame);
    const agl::ShaderProgram& SelectProgram() const;
};
static_assert(NN_OFFSETOF(LightProbePoints, resultBlock) == 0x008);
static_assert(NN_OFFSETOF(LightProbePoints, slotCount) == 0x0d0);
static_assert(NN_OFFSETOF(LightProbePoints, frame) == 0x0e0);
static_assert(NN_OFFSETOF(LightProbePoints, nextSlot) == 0x0ec);
static_assert(NN_OFFSETOF(LightProbePoints, pointBlock) == 0x0f0);
static_assert(NN_OFFSETOF(LightProbePoints, pProgram) == 0x210);
static_assert(NN_OFFSETOF(LightProbePoints, view) == 0x21c);
static_assert(NN_OFFSETOF(LightProbePoints, viewBlock) == 0x2a0);
static_assert(NN_OFFSETOF(LightProbePoints, isReady) == 0x328);

/// What the engine has measured of the scene's shading
struct SceneShadingAnalysis {
    u8 reserved00[0xc0];
    agl::ShaderStorageBlock block;              // +0xc0: SceneShadingAnalyzeInfo
};
static_assert(NN_OFFSETOF(SceneShadingAnalysis, block) == 0xc0);

/// The render settings the interpolation reads (ModelSetupEnv's object)
struct LightProbeSettings {
    static constexpr u32 FlagE20_Probes = 1u << 1;

    u8 reserved000[0xc00];
    const SceneShadingAnalysis* pShadingAnalysis;   // +0xc00
    u8 reservedc08[0xe20 - 0xc08];
    u8 flagsE20;                                    // +0xe20
};
static_assert(NN_OFFSETOF(LightProbeSettings, pShadingAnalysis) == 0xc00);
static_assert(NN_OFFSETOF(LightProbeSettings, flagsE20) == 0xe20);

/// The engine's globals: the settings (null: none) and the storage block the program reads the probes through
const LightProbeSettings* GetLightProbeSettings();
const agl::ShaderStorageBlock& GetLightProbeBlock();

}  // namespace gsys
