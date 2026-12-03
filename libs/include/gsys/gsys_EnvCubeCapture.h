#pragma once

#include "agl/agl_CubeMap.h"
#include "agl/agl_Draw.h"
#include "agl/agl_DrawContext.h"
#include "nn/types.h"

// The env cube capture: the gate (pass_env_cube_capture_gate), the capture of the frame's faces
// (pass_env_cube_capture), one face (pass_env_cube_capture_face) with its camera
// (pass_env_cube_camera), its bake lights (f_80289240) and its end (pass_env_cube_face_end).
namespace gsys {

// What the capture's query finds: the default eye for new cubes
struct EnvCubeQueryResult {
    u8 unk00[0x44] = {};
    f32 eye[3] = {};              // +0x44
};
static_assert(NN_OFFSETOF(EnvCubeQueryResult, eye) == 0x44);

struct EnvCubeQuery {
    // The engine's (the object's virtual +0x00)
    const EnvCubeQueryResult* Find(const void* pKey);
};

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

// The view the gate runs for
struct EnvCubeView {
    static constexpr u16 Flag_EnvCubeCapture = 1u << 2;

    u8 unk0000[0x5f0] = {};
    EnvCubeSceneView* pSceneView = nullptr;          // +0x5f0
    u8 unk05f8[0x54dc - 0x5f8] = {};
    u16 flags = 0;                                   // +0x54dc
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

// The bake lights' programs (without and with a texture) and where the engine keeps them
struct EnvCubeBakePrograms {
    u8 unk00[0x10] = {};
    agl::ShaderProgram* pDefault = nullptr;          // +0x10
    u8 unk18[8] = {};
    agl::ShaderProgram* pTextured = nullptr;         // +0x20
};
static_assert(NN_OFFSETOF(EnvCubeBakePrograms, pDefault) == 0x10);
static_assert(NN_OFFSETOF(EnvCubeBakePrograms, pTextured) == 0x20);

struct EnvCubeShaderArchive {
    u8 unk00[8] = {};
    EnvCubeBakePrograms* pBakePrograms = nullptr;    // +0x08
};

struct EnvCubeShaderSet {
    u8 unk000[0x3b0] = {};
    EnvCubeShaderArchive* pArchive = nullptr;        // +0x3b0
};
static_assert(NN_OFFSETOF(EnvCubeShaderSet, pArchive) == 0x3b0);

struct EnvCubeShaderRoot {
    u8 unk00[0x10] = {};
    EnvCubeShaderSet* pShaderSet = nullptr;          // +0x10
};

struct EnvCubeBakeTextureDefaults {
    u8 unk00[0x40] = {};
    agl::env::CubeBakeTexture* pDefault = nullptr;   // +0x40
};
static_assert(NN_OFFSETOF(EnvCubeBakeTextureDefaults, pDefault) == 0x40);

struct EnvCubeClearContext {
    u8 unk00[0x18] = {};
    agl::env::CubeTextureClearer* pCubeClearer = nullptr;   // +0x18
};

struct EnvCubeGraphics {
    u8 unk000[0x9cc] = {};
    u32 flags = 0;                                   // +0x9cc (bit 1: the face buffers' barrier takes bit 8)
};
static_assert(NN_OFFSETOF(EnvCubeGraphics, flags) == 0x9cc);

struct DtaAllocator;

// The engine's globals the capture reads (the caller points them at the engine's)
struct EnvCubeCaptureGlobals {
    const s32* pDeviceRotation = nullptr;            // sead's device rotation (also the viewports' mode)
    const f32* pDeviceZScale = nullptr;
    const f32* pDeviceZOffset = nullptr;
    u64 viewportVtable = 0;                          // agl::Viewport's vtable
    const s32* pDepthMode = nullptr;                 // the global depth mode
    const s32* pProjectionRotation = nullptr;        // the face camera's projection: rotation, depth scale / offset
    const f32* pProjectionZScale = nullptr;
    const f32* pProjectionZOffset = nullptr;
    const f32 (*pFaceBasis)[9] = nullptr;            // the six faces' view rotations
    const u64* pDepthFormats = nullptr;              // the depth texture's format by the entry's depth kind
    EnvCubeQuery* pDefaultQuery = nullptr;
    const void* pQueryKey = nullptr;
    EnvCubeGraphics* const* ppGraphics = nullptr;
    DtaAllocator* const* ppDta = nullptr;
    agl::PrimitiveShapeMeshes* const* ppPrimitiveShapes = nullptr;
    agl::PrimitiveShapeVertexArrays* const* ppPrimitiveVertexArrays = nullptr;
    EnvCubeShaderRoot* const* ppShaderRoot = nullptr;
    EnvCubeClearContext* const* ppClearContext = nullptr;
    EnvCubeBakeTextureDefaults* const* ppBakeTextureDefaults = nullptr;
};

// The engine's (dta_free)
void FreeDta(DtaAllocator* pAllocator, void* pBlock);

struct RmViewRecord;
/// The gate, recorded into the holder's command buffer
void DrawEnvCubeCaptures(const EnvCubeScene& scene, agl::DrawHolder& holder, const RmViewRecord& record);

void DrawEnvCubeCaptureGate(EnvCubeScene& scene, agl::JobHolder& holder, EnvCubeView& view,
                            const EnvCubeCaptureGlobals& globals);
void CaptureEnvCubes(agl::env::CubeManager& manager, agl::JobHolder& holder, const EnvCubeQueryResult* pQueryResult,
                     const EnvCubeCaptureGlobals& globals);
void CaptureEnvCubeFace(agl::env::CubeManager& manager, agl::JobHolder& holder, agl::env::CubeEntry& entry, u32 index,
                        s32 face, const EnvCubeCaptureGlobals& globals);
void EndEnvCubeFace(agl::env::CubeEntry& entry, agl::JobHolder& holder, const EnvCubeCaptureGlobals& globals);
void SetupEnvCubeCamera(agl::env::CubeEntry& entry, agl::JobHolder& holder, u32 arg2,
                        const EnvCubeCaptureGlobals& globals);
void DrawEnvCubeBakeLights(f32 ratio, agl::env::CubeUnit& unit, agl::JobHolder& holder,
                           const nn::util::MatrixRowMajor4x4f& projection, const nn::util::MatrixRowMajor4x3f& view,
                           s32& blendCache, const EnvCubeCaptureGlobals& globals);

}  // namespace gsys
