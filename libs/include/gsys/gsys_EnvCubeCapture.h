#pragma once

#include "agl/agl_CubeMap.h"
#include "agl/agl_Draw.h"
#include "agl/agl_DrawContext.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

// The env cube capture's gate (pass_env_cube_capture_gate) and what it reads; the capture is gsys_EnvCubeDraw.cpp's
namespace gsys {

// What the capture's query finds: the default eye for new cubes
struct EnvCubeQueryResult {
    u8 unk00[0x44] = {};
    f32 eye[3] = {};              // +0x44
};
static_assert(NN_OFFSETOF(EnvCubeQueryResult, eye) == 0x44);

// The camera the gate asks for the default eye (a look-at camera, cast to its class: gsys::RuntimeTyped)
struct EnvCubeQuery {};

struct EnvCubeQueryHolder {
    u8 unk00[8] = {};
    EnvCubeQuery query;           // +0x08
};

// The view's scene object (the gate's query source)
struct EnvCubeSceneView {
    static constexpr u16 Flag_HolderQueryA = 0x21;   // with Flag_HolderQueryB: the holder's query
    static constexpr u16 Flag_HolderQueryB = 0x02;

    u8 unk00[0x78] = {};
    EnvCubeQuery* pQuery = nullptr;                  // +0x78 (null: the default query)
    u8 unk80[0x8a - 0x80] = {};
    u16 flags = 0;                                   // +0x8a
    u8 unk8c[0x1f0 - 0x8c] = {};
    EnvCubeQueryHolder* pQueryHolder = nullptr;      // +0x1f0
};
static_assert(NN_OFFSETOF(EnvCubeSceneView, pQuery) == 0x78);
static_assert(NN_OFFSETOF(EnvCubeSceneView, flags) == 0x8a);
static_assert(NN_OFFSETOF(EnvCubeSceneView, pQueryHolder) == 0x1f0);

/// EnvCubeView::flags
enum class EnvCubeViewFlag : u16 {
    None = 0,
    EnvCubeCapture = 1u << 2,
};
NN_UTIL_ENUM_FLAGS(EnvCubeViewFlag)

// The view the gate runs for
struct EnvCubeView {
    u8 unk0000[0x5f0] = {};
    EnvCubeSceneView* pSceneView = nullptr;          // +0x5f0
    u8 unk05f8[0x54dc - 0x5f8] = {};
    EnvCubeViewFlag flags = EnvCubeViewFlag::None;   // +0x54dc
};
static_assert(NN_OFFSETOF(EnvCubeView, pSceneView) == 0x5f0);
static_assert(NN_OFFSETOF(EnvCubeView, flags) == 0x54dc);

struct EnvCubeSceneState {
    u8 unk000[0x540] = {};
    u8 captureMode = 0;                              // +0x540 (1: the cubes are captured)
};
static_assert(NN_OFFSETOF(EnvCubeSceneState, captureMode) == 0x540);

struct EnvCubeScene {
    u8 unk000[8] = {};
    const EnvCubeSceneState* pState = nullptr;       // +0x08
    u8 unk010[0x1f0 - 0x10] = {};
    agl::env::CubeManager* pCubeManager = nullptr;   // +0x1f0
};
static_assert(NN_OFFSETOF(EnvCubeScene, pState) == 0x08);
static_assert(NN_OFFSETOF(EnvCubeScene, pCubeManager) == 0x1f0);

struct RmViewRecord;
/// The gate, recorded into the holder's command buffer
void DrawEnvCubeCaptures(const EnvCubeScene& scene, agl::DrawHolder& holder, const RmViewRecord& record);

}  // namespace gsys
