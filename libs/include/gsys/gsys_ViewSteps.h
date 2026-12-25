#pragma once

#include "engine/engine_Boundary.h"
#include "sead/sead_OffsetList.h"
#include "sead/sead_PtrArray.h"
#include "agl/agl_DrawContext.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Frustum.h"

namespace agl {
struct ViewCamera;
}  // namespace agl

// Small parts of the scene that write a block for each view

namespace agl {
struct DrawHolder;
struct ShaderProgramVariations;
}  // namespace agl

namespace game {
struct ActorTransformBlock;
}  // namespace game

namespace gsys {

/// Where the sun is on a view's picture, for its occlusion (the scene's +0xb50)
struct SunOcclusion {
    struct Programs {
        u8 reserved00[8] = {};
        const agl::ShaderProgramVariations* pVariations = nullptr;   // +0x08
    };
    struct View {
        agl::ShaderStorageBlock occlusion;    // +0x000
        agl::UniformBlock positionBlock;      // +0x090
    };
    static_assert(sizeof(View) == 0x118);

    u8 reserved00[8] = {};
    u32 viewCount = 0;                        // +0x08
    u8 pad0c[4] = {};
    View* pViews = nullptr;                   // +0x10
    const Programs* pPrograms = nullptr;      // +0x18
    u8 reserved20[8] = {};
    nn::util::Float3 sunPosition{};           // +0x28: in the world, the last view's
    f32 altitude = 0.0f;                      // +0x34: the world's; raises the direction

    /// A view's sun position and the next copy of its block
    GUEST_REPLACE(blocks_sun_occlusion_view) void UpdateView(u32 viewIndex, const sead::Frustum& frustum, const nn::util::Float3& sunDirection);
    /// The views' occlusion begins anew (pass_sun_occlusion_clear)
    void Clear(agl::DrawHolder& holder) const;

private:
    nn::util::Float3 CalcSunPosition(const sead::Frustum& frustum, const nn::util::Float3& sunDirection) const;
};
static_assert(NN_OFFSETOF(SunOcclusion, sunPosition) == 0x28);
static_assert(NN_OFFSETOF(SunOcclusion, altitude) == 0x34);

/// The scene's +0xaf8 (a grid over each view's picture; its pass is U)
struct EnvAf8 {
    /// The block as the shader reads it
    struct Uniform {
        nn::util::MatrixRowMajor4x3f view{};         // +0x00
        nn::util::MatrixRowMajor4x4f projection{};   // +0x30
        nn::util::Float2 size{};                     // +0x70
        nn::util::Float2 invSize{};                  // +0x78
        u32 unk80 = 0;                               // +0x80
    };
    struct View {
        u8 reserved00[0x10] = {};
        agl::UniformBlock block;                     // +0x10
        u32 width = 0;                               // +0x98
        u32 height = 0;                              // +0x9c
    };
    static_assert(sizeof(View) == 0xa0);

    static constexpr s32 AddedCapacity = 0x100;

    u8 reserved000[8] = {};
    nn::os::MutexType mutex;                         // +0x008: guards added
    u8 reserved028[8] = {};
    u32 viewCount = 0;                               // +0x030
    u8 pad034[4] = {};
    View* pViews = nullptr;                          // +0x038
    sead::OffsetList<game::ActorTransformBlock> added;   // +0x040: the blocks given the frame's copy
    sead::PtrArray<game::ActorTransformBlock> others;    // +0x058
    sead::PtrArray<game::ActorTransformBlock> main;      // +0x068: of mode 0
    u8 reserved078[0xa8] = {};
    u16 unk120 = 0;                                  // +0x120
    u8 copy = 0;                                     // +0x122: the frame's copy of the added blocks
    u8 reserved123 = 0;
    u32 width = 0;                                   // +0x124

    /// A view's size and block (in its current copy)
    GUEST_REPLACE(blocks_grid_view) void UpdateView(u32 viewIndex, const sead::Frustum& frustum);
};
static_assert(NN_OFFSETOF(EnvAf8, mutex) == 0x08);
static_assert(NN_OFFSETOF(EnvAf8, viewCount) == 0x30);
static_assert(NN_OFFSETOF(EnvAf8, added) == 0x40);
static_assert(NN_OFFSETOF(EnvAf8, others) == 0x58);
static_assert(NN_OFFSETOF(EnvAf8, copy) == 0x122);
static_assert(NN_OFFSETOF(EnvAf8, main) == 0x68);
static_assert(NN_OFFSETOF(EnvAf8, unk120) == 0x120);
static_assert(NN_OFFSETOF(EnvAf8, width) == 0x124);

/// The GPU culling's camera (the scene's +0xc80)
/// What the game's update of a cull camera is given: the view's camera at +0x18
struct CullCameraEvent {
    u8 reserved00[0x18] = {};
    const agl::ViewCamera* pCamera = nullptr;   // +0x18
};
static_assert(NN_OFFSETOF(CullCameraEvent, pCamera) == 0x18);

struct GpuCullCamera {
    /// The block as the shader reads it
    struct Uniform {
        nn::util::MatrixRowMajor4x3f view{};         // +0x00
        nn::util::MatrixRowMajor4x4f projection{};   // +0x30
        f32 clipMin = 0.0f;                          // +0x70: the nearest clip space depth
        f32 invClipRange = 0.0f;                     // +0x74
        u32 reserved78[2] = {};                      // +0x78
    };
    static_assert(sizeof(Uniform) == 0x80);

    u8 reserved000[0x21c] = {};
    Uniform uniform;                                 // +0x21c
    u8 pad29c[4] = {};
    agl::UniformBlock block;                         // +0x2a0

    /// The camera of a view into the block's next copy
    void Update(const sead::Frustum& frustum, sead::DepthMode graphicsDepthMode);
    /// The same of the event's camera in the graphics' depth mode (gpu_cull_camera_update)
    GUEST_REPLACE(gpu_cull_camera_update) void Update(const CullCameraEvent& event);
};
static_assert(NN_OFFSETOF(GpuCullCamera, uniform) == 0x21c);
static_assert(NN_OFFSETOF(GpuCullCamera, block) == 0x2a0);

/// A view's camera as the scene's item keeps it (the item's +0x18)
struct EnvItemCamera {
    u8 reserved00[8] = {};
    nn::util::Float3 position{};                     // +0x08: 0 for a view matrix without an inverse
    u8 reserved14[4] = {};
    agl::UniformBlock block;                         // +0x18: its first member is the world to clip space matrix

    GUEST_REPLACE(blocks_item_camera) void Update(u32 blockCopy, const nn::util::MatrixRowMajor4x3f& view,
                const nn::util::MatrixRowMajor4x4f& projection);
};
static_assert(NN_OFFSETOF(EnvItemCamera, position) == 0x08);
static_assert(NN_OFFSETOF(EnvItemCamera, block) == 0x18);

}  // namespace gsys
