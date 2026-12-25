#pragma once

#include "agl/agl_CubeFilter.h"
#include "agl/agl_OutputObject.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_TextureSampling.h"
#include "agl/agl_ViewCamera.h"
#include "engine/engine_Boundary.h"
#include "gsys/gsys_RenderPassKey.h"
#include "gsys/gsys_RenderQueue.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_Camera.h"
#include "sead/sead_Frustum.h"
#include "sead/sead_OffsetList.h"
#include "sead/sead_Projection.h"

namespace gsys {
struct SlotTextureView;
}

namespace agl {
struct DrawHolder;
struct JobHolder;
class RenderBuffer;
struct ViewFrustumCluster;
}  // namespace agl

namespace agl::env {

// A cube texture (the unit's raw cube, an entry's depth texture)
struct CubeTextureHeader {
    u8 reserved00[0x40] = {};
    u16 width = 0;          // +0x40
    u8 reserved42[7] = {};
    u8 mipLevels = 0;       // +0x49
    u8 reserved4a[0xb8 - 0x4a] = {};
    u8 format = 0;          // +0xb8 (a row of the texture format table)
};
static_assert(NN_OFFSETOF(CubeTextureHeader, width) == 0x40);
static_assert(NN_OFFSETOF(CubeTextureHeader, mipLevels) == 0x49);
static_assert(NN_OFFSETOF(CubeTextureHeader, format) == 0xb8);

// A bake light's light: its position
struct CubeBakeLightSource {
    u8 reserved00[8] = {};
    const f32* pPosition = nullptr;   // +0x08 (x, y, z)
};
static_assert(NN_OFFSETOF(CubeBakeLightSource, pPosition) == 0x08);

struct CubeBakeTexture;

struct CubeBakeTextureState {
    u8 reserved00[4] = {};

    // The engine's (f_834c1070): brings the state up to date for the texture
    void Update(CubeBakeTexture& texture);
};

// The texture a bake light's program samples
struct CubeBakeTexture {
    u8 reserved00[0x68] = {};
    s32 textureId = -1;             // +0x68
    u8 reserved6c[0x80] = {};
    CubeBakeTextureState state{};   // +0xec
    u8 flags = 0;                   // +0xf0 (bit 0: the program's flag uniform)
    u8 reservedF1 = 0;
    s16 samplerId = -1;             // +0xf2
    u8 reservedf4[4] = {};
};
static_assert(NN_OFFSETOF(CubeBakeTexture, textureId) == 0x68);
static_assert(NN_OFFSETOF(CubeBakeTexture, state) == 0xec);
static_assert(NN_OFFSETOF(CubeBakeTexture, flags) == 0xf0);
static_assert(NN_OFFSETOF(CubeBakeTexture, samplerId) == 0xf2);

struct CubeBakeTextureRef {
    u8 reserved00[8] = {};
    CubeBakeTexture* pTexture = nullptr;   // +0x08
};
static_assert(NN_OFFSETOF(CubeBakeTextureRef, pTexture) == 0x08);

// One of a unit's eight bake lights (drawn into each face as spheres)
struct CubeBakeLight {
    static constexpr u8 kEnabled = 1;

    u8 state = 0;                                // +0x00 (kEnabled: drawn)
    u8 reserved01[0xf] = {};
    const CubeBakeLightSource* pLight = nullptr; // +0x10
    u8 reserved18[8] = {};
    const CubeBakeTextureRef* pTexture = nullptr; // +0x20 (null: the default texture and program)
    f32 intensity = 0.0f;                        // +0x28
    f32 scale = 0.0f;                            // +0x2c
    f32 color[4] = {};                           // +0x30
    f32 radius = 0.0f;                           // +0x40
    u32 reserved44 = 0;
    u64 blendMode = 0;                           // +0x48 (0: blend 2, 1: blend 6, else the state's)
};
static_assert(NN_OFFSETOF(CubeBakeLight, pLight) == 0x10);
static_assert(NN_OFFSETOF(CubeBakeLight, pTexture) == 0x20);
static_assert(NN_OFFSETOF(CubeBakeLight, color) == 0x30);
static_assert(NN_OFFSETOF(CubeBakeLight, radius) == 0x40);
static_assert(NN_OFFSETOF(CubeBakeLight, blendMode) == 0x48);
static_assert(sizeof(CubeBakeLight) == 0x50);

struct CubeUnit {
    u8 reserved000[0x10] = {};
    const CubeTextureHeader* pTexture = nullptr;   // +0x10 (the raw cube)
    TextureData reduced;                 // +0x18 (one pixel, made of the captured cube when hdrEncodeKind is set)
    u8 reserved0d8[0x12c - 0xd8] = {};
    u32 unk12c = 0;                                // +0x12c (made -1; 2: the scene draws one sky model only into its faces; writer not known)
    u32 arrayIndex = 0;                            // +0x130 (the unit's layer in an array cube)
    u8 reserved134[0x180 - 0x134] = {};
    u64 unitLinkPrev = 0;                          // +0x180: its node in the pool's units (both 0: in no pool)
    u64 unitLinkNext = 0;                          // +0x188
    u64 requestLinkPrev = 0;                       // +0x190: its node in the pool's requests (both 0: not asked for)
    u64 requestLinkNext = 0;                       // +0x198
    u8 reserved1a0[0x278 - 0x1a0] = {};
    f32 eye[3] = {};
    u8 reserved284[0x2a0 - 0x284] = {};
    f32 nearZ = 0.0f;
    u8 reserved2a4[0x2c0 - 0x2a4] = {};
    f32 farZ = 0.0f;
    u8 reserved2c4[4] = {};
    OutputObject output;                           // +0x2c8
    u32 gaussianRepetitions = 0;                   // +0x2998 (the parameter gaussian_repetition_num): how often the captured cube is blurred first
    u8 reserved299c[0x29c0 - 0x299c] = {};
    u32 renderingRepetitions = 0;                  // +0x29c0 (the parameter rendering_repetition_num): how often a request captures the cube
    u32 reserved29c4 = 0;
    u32 repetitionsLeft = 0;                       // +0x29c8: the captures left of the request (0: none runs)
    u32 reserved29cc = 0;
    u32 hdrEncodeKind = 0;                         // +0x29d0: 0: the colours as they are, else CubemapHdrEncode's variation (1: the default one)
    f32 hdrDynamicRange = 0.0f;                    // +0x29d4
    f32 hdrDecodePower = 0.0f;                     // +0x29d8
    u8 reserved29dc[4] = {};
    char* pName = nullptr;                         // +0x29e0
    s32 nameSize = 0;
    u8 reserved29ec[0x2af0 - 0x29ec] = {};
    CubeBakeLight bakeLights[8] = {};              // +0x2af0
    u64 entry = 0;
    u32 flags = 0;
    u32 reserved2d7c = 0;
};
static_assert(NN_OFFSETOF(CubeUnit, pTexture) == 0x10);
static_assert(NN_OFFSETOF(CubeUnit, reduced) == 0x18);
static_assert(NN_OFFSETOF(CubeUnit, unitLinkPrev) == 0x180);
static_assert(NN_OFFSETOF(CubeUnit, output) == 0x2c8);
static_assert(NN_OFFSETOF(CubeUnit, eye) == 0x278);
static_assert(NN_OFFSETOF(CubeUnit, nearZ) == 0x2a0);
static_assert(NN_OFFSETOF(CubeUnit, farZ) == 0x2c0);
static_assert(NN_OFFSETOF(CubeUnit, renderingRepetitions) == 0x29c0);
static_assert(NN_OFFSETOF(CubeUnit, arrayIndex) == 0x130);
static_assert(NN_OFFSETOF(CubeUnit, gaussianRepetitions) == 0x2998);
static_assert(NN_OFFSETOF(CubeUnit, hdrEncodeKind) == 0x29d0);
static_assert(NN_OFFSETOF(CubeUnit, pName) == 0x29e0);
static_assert(NN_OFFSETOF(CubeUnit, bakeLights) == 0x2af0);
static_assert(NN_OFFSETOF(CubeUnit, entry) == 0x2d70);
static_assert(NN_OFFSETOF(CubeUnit, flags) == 0x2d78);
static_assert(sizeof(CubeUnit) == 0x2d80);

namespace CubeUnitFlag {
constexpr u32 kEnabled = 1u << 0;
constexpr u32 kClearOnCapture = 1u << 1;   // the raw cube is cleared before its first face
constexpr u32 kPoolEye = 1u << 2;
}  // namespace CubeUnitFlag

struct CubeEntry;
struct CubeFaceEndListener;
struct CubeFilterListener;
struct CubeCaptureListener;
struct CubeProjection;
struct CubeFrustum;
struct CubeFrameConstants;

// The pool's mutex
struct CubeUnitPoolMutex {
    u8 reserved00[0x20] = {};

    // The engine's (not ported)
    void Lock();
    void Unlock();
};
static_assert(sizeof(CubeUnitPoolMutex) == 0x20);

struct CubeUnitPool {
    static constexpr u32 Mode_Array = 1u << 16;   // CubeMode::kArray: without a probe the views' slot 22 takes the black cube array

    u8 reserved000[0x228] = {};
    sead::OffsetList<CubeUnit> units{};      // +0x228
    sead::OffsetList<CubeUnit> requests{};   // +0x240: the units asked for
    u32 targetCount = 0;
    u32 reserved25c = 0;
    u8* pTargets = nullptr;
    u32 target2Count = 0;
    u32 reserved26c = 0;
    u8* pTargets2 = nullptr;
    u8 reserved278[0x2dc - 0x278] = {};
    u32 faceFormat = 0;             // +0x2dc (a TextureFormat: of the texture the faces are drawn in when it is not the raw cube)
    TextureFormat filterFormat = TextureFormat::Invalid;   // +0x2e0 (of the texture a cube that can not be drawn to is filtered in)
    u8 reserved2e1[3] = {};
    u8 reserved2e4[4] = {};
    u32 filterLevelCount = 0;       // +0x2e8 (a filter's)
    u32 sumsLevel = 0;              // +0x2ec (the level the light sums are gathered from)
    u8 reserved2f0[0x440 - 0x2f0] = {};
    u32 depthKind = 0;              // +0x440 (the entries' depth texture kind: 3 with one face a frame, else 0)
    u32 hdrEncodeKind = 0;          // +0x444: these three are given to a unit with its request
    f32 hdrDynamicRange = 0.0f;     // +0x448
    f32 hdrDecodePower = 0.0f;      // +0x44c
    f32 defaultEye[3] = {};         // +0x450
    u32 reserved45c = 0;
    CubeFaceEndListener* pFaceEndListener = nullptr;   // +0x460
    CubeFilterListener* pFilterListener = nullptr;     // +0x468
    u32 mode = 0;                   // +0x470 (CubeMode)
    u8 reserved474[0x660 - 0x474] = {};
    CubeUnitPoolMutex mutex{};      // +0x660

    bool LinkRequest(CubeUnit& unit);
    void RequestUnit(CubeEntry& entry, s32 face, u32 index);
    /// The unit at a place of the list
    CubeUnit& GetUnit(u32 index);
    void ClearRequests();
};
using CubePool = CubeUnitPool;
static_assert(NN_OFFSETOF(CubeUnitPool, units) == 0x228);
static_assert(NN_OFFSETOF(CubeUnitPool, requests) == 0x240);
static_assert(NN_OFFSETOF(CubeUnitPool, pTargets) == 0x260);
static_assert(NN_OFFSETOF(CubeUnitPool, pTargets2) == 0x270);
static_assert(NN_OFFSETOF(CubeUnitPool, faceFormat) == 0x2dc);
static_assert(NN_OFFSETOF(CubeUnitPool, filterLevelCount) == 0x2e8);
static_assert(NN_OFFSETOF(CubeUnitPool, pFilterListener) == 0x468);
static_assert(NN_OFFSETOF(CubeUnitPool, depthKind) == 0x440);
static_assert(NN_OFFSETOF(CubeUnitPool, pFaceEndListener) == 0x460);
static_assert(NN_OFFSETOF(CubeUnitPool, defaultEye) == 0x450);
static_assert(NN_OFFSETOF(CubeUnitPool, mode) == 0x470);
static_assert(NN_OFFSETOF(CubeUnitPool, mutex) == 0x660);
static_assert(sizeof(CubeUnitPool) == 0x680);

struct CubeManager;

struct CubeProbeCopy {
    static constexpr u8 AllFaces = 7;

    CubeManager* pManager = nullptr;
    CubeUnitPool* pOwner = nullptr;
    const gsys::SlotTextureView* pTexture = nullptr;   // +0x10: the views' slot 22
    f32 weight = 0.0f;
    f32 weightFloor = 0.0f;
    f32 position[3] = {};
    f32 blendedPosition[3] = {};    // +0x2c: where the picture that is shown was taken
    u8 level = 0;                   // +0x38: picks weightFloor
    u8 firstFace = 0;               // +0x39: of the next frame
    u8 facesPerFrame = 0;           // +0x3a: while it blends
    u8 sourceIndex = 0;
    s8 burstFrames = 0;             // +0x3c: < 0: a burst of all faces each frame is asked for; > 0: its frames left
    s8 delay = 0;
    u8 reserved3e[2] = {};
    u32 flags = 0;
    u8 reserved44[0x0c] = {};

    bool UpdateUnitPosition();
    /// The frame's step: the cube's place, the capture's restart, the blend of the two units
    void Update(const f32 (&newPosition)[3]);
    /// Draws the newest unit's cube into the shown one: all of it, or some faces blended over it (pass_env_cubemap)
    void Draw(DrawHolder& holder);

private:
    void DrawFace(DrawHolder& holder, TextureSamplerData& source, u32 face, u32 level);
    void UpdateBurst();
    void Restart();
    void UpdateBlend();
};
static_assert(NN_OFFSETOF(CubeProbeCopy, blendedPosition) == 0x2c);
static_assert(NN_OFFSETOF(CubeProbeCopy, burstFrames) == 0x3c);
static_assert(NN_OFFSETOF(CubeProbeCopy, weight) == 0x18);
static_assert(NN_OFFSETOF(CubeProbeCopy, position) == 0x20);
static_assert(NN_OFFSETOF(CubeProbeCopy, sourceIndex) == 0x3b);
static_assert(NN_OFFSETOF(CubeProbeCopy, delay) == 0x3d);
static_assert(NN_OFFSETOF(CubeProbeCopy, flags) == 0x40);
static_assert(sizeof(CubeProbeCopy) == 0x50);

namespace CubeCopyFlag {
constexpr u32 kEnabled = 1u << 0;
constexpr u32 kStarted = 1u << 1;
constexpr u32 kRestart = 1u << 2;
constexpr u32 kAlwaysMoves = 1u << 3;
constexpr u32 kMoves = 1u << 6;
constexpr u32 kDisabled = 1u << 7;
}  // namespace CubeCopyFlag

struct CubeSurface {
    u8 reserved00[0xc0] = {};
    u8 reservedC0 = 0;
};
static_assert(NN_OFFSETOF(CubeSurface, reservedC0) == 0xc0);

using CubeRenderBuffer = agl::RenderBuffer;

/// CubeTarget::flags
enum class CubeTargetFlag : u8 {
    None = 0,
    CubeShown = 1u << 0,   // the cube is over its memory and the sampler shows it
    FaceBuffers = 1u << 3,   // the face's buffers are freed at its end
    FaceSizeSet = 1u << 4,   // faceColor and faceDepth are made for faceSize
    Drawing = 1u << 5,   // faces can be drawn
    DoubleSize = 1u << 6,   // the faces are drawn at double size
};
NN_UTIL_ENUM_FLAGS(CubeTargetFlag)

struct CubeTarget {
    static constexpr CubeTargetFlag FaceBufferFlags = static_cast<CubeTargetFlag>(0x78);         // bits 3..6, cleared with them

    static constexpr s32 NoFace = -1;

    /// Makes ready to draw faces, with a colour texture of double size and a depth texture as asked
    /// (pass_cubemap_depth_alloc)
    bool BeginDrawing(DrawHolder& holder, bool isDoubleSize, bool hasDepth);
    /// A face's level is what is drawn to (pass_env_cubemap_face)
    bool BeginFace(DrawHolder& holder, s32 newFace, u32 newLevel, s32 newCubeIndex = 0);
    /// The face drawn at double size is drawn into the cube (f_802b80d0)
    /// Ends the face; a face drawn to the face buffer is drawn over the cube's face (isFlipped picks one of two models,
    /// both the scale by 2, so it changes nothing) (cube_target_end_face)
    GUEST_REPLACE(cube_target_end_face) void EndFace(DrawHolder& holder, bool isFlipped = false);
    /// Every face and level of a cube becomes the color (f_8353ed30)
    void ClearFaces(DrawHolder& holder, u32 index, const f32 (&color)[4]);
    /// Begins to gather the light sums of a level of a cube (f_8353f450)
    void GatherSums(DrawHolder& holder, TextureSamplerData& source, u32 sourceLevel);
    /// The levels from firstLevel to before levelEnd, each the one before it blurred (pass_cubemap_gaussian_caller)
    void BlurLevels(DrawHolder& holder, f32 amount, u32 index, u32 firstLevel, u32 levelEnd, u32 times);
    /// The first cube of the source becomes this one's, blurred so many times (f_8353fda0)
    void CopyBlurred(DrawHolder& holder, TextureSamplerData& source, u32 times);
    /// Gives the textures back, once the cube is written (cube_target_end_drawing)
    GUEST_REPLACE(cube_target_end_drawing) void EndDrawing(DrawHolder& holder);
    /// Draws to a texture's layer and level, with the depth texture and its zcull memory when one is given; waits for the
    /// texture first when asked; clears color target 0 to the colour when one is given (cube_target_begin_target)
    GUEST_REPLACE(cube_target_begin_target) void BeginTargetWith(DrawHolder& holder, const TextureData& texture, u32 textureLevel, u32 layer,
                                                                 const TextureData* pDepth, const GPUMemAddress* pZcull, bool waits,
                                                                 const f32* pClearColor);
    /// The cube over its memory (and its second memory, where there is one), written back from the CPU's cache, and
    /// shown by the sampler
    GUEST_REPLACE(cube_target_show_cube) void ShowCube();
    /// The source's cube and level blurred to the side into the temporary cube (level 0), then down into this one's cube
    /// and level; each face is drawn with cube_face_blur_draw or, for an array, cube_array_face_blur_draw
    /// (cube_target_blur_with)
    GUEST_REPLACE(cube_target_blur_with) void BlurWith(DrawHolder& holder, TextureSamplerData& source, TextureSamplerData& temporary,
                                                       u32 sourceCube, u32 sourceLevel, u32 toCube, u32 toLevel, f32 amount);

    TextureSamplerData sampler;               // +0x000
    TextureData cube;               // +0x0f8
    GPUMemAddress cubeMemory{};               // +0x1b8
    GPUMemAddress cubeSecondMemory{};         // +0x1d8: no pool: none
    void* pFaceBuffer = nullptr;              // +0x1f8: a dynamic texture, or none
    TextureData faceColor;          // +0x200: its memory, at a level's size
    void* pFaceBuffer2 = nullptr;             // +0x2c0: the depth's dynamic texture, or none
    GPUMemAddress zcullMemory{};              // +0x2c8
    TextureData faceDepth;          // +0x2e8
    s32 cubeIndex = NoFace;                   // +0x3a8: of an array
    s32 face = NoFace;                        // +0x3ac
    s32 level = NoFace;                       // +0x3b0
    s32 faceSize = NoFace;                    // +0x3b4
    CubeRenderBuffer renderBuffer{};          // +0x3b8
    TargetData colorTarget;                   // +0x420
    TargetData depthTarget;                   // +0x528
    u8 reserved630[0x710 - 0x630] = {};
    s32 computeId = NoFace;                   // +0x710: not NoFace: the filter begins a dispatch for the cube
    s32 sumsKind = 0;                         // +0x714
    UniformBlock sums;                        // +0x718: the light sums a dispatch writes
    u8 reserved7a0[8] = {};
    CubeTargetFlag flags = CubeTargetFlag::None;                             // +0x7a8

    RenderBuffer& GetBuffer() { return renderBuffer; }

private:
    void SetUpFaceTexture(TextureData& texture, const TextureData& allocated, TextureFormat format, u8 samples, u32 size);
    /// Draws to a texture's layer and level (f_8026fc50)
    void BeginTarget(DrawHolder& holder, const TextureData& texture, u32 textureLevel, u32 layer, bool hasDepth);
    void BeginColorTarget(DrawHolder& holder, const TextureData& texture, u32 textureLevel, u32 layer);
    struct BlurStep;
    void Blur(DrawHolder& holder, const BlurStep& step);
};
static_assert(NN_OFFSETOF(CubeTarget, cube) == 0x0f8);
static_assert(NN_OFFSETOF(CubeTarget, cubeMemory) == 0x1b8);
static_assert(NN_OFFSETOF(CubeTarget, cubeSecondMemory) == 0x1d8);
static_assert(NN_OFFSETOF(CubeTarget, faceColor) == 0x200);
static_assert(NN_OFFSETOF(CubeTarget, pFaceBuffer2) == 0x2c0);
static_assert(NN_OFFSETOF(CubeTarget, faceDepth) == 0x2e8);
static_assert(NN_OFFSETOF(CubeTarget, cubeIndex) == 0x3a8);
static_assert(NN_OFFSETOF(CubeTarget, colorTarget) == 0x420);
static_assert(NN_OFFSETOF(CubeTarget, depthTarget) == 0x528);
static_assert(NN_OFFSETOF(CubeTarget, pFaceBuffer) == 0x1f8);
static_assert(NN_OFFSETOF(CubeTarget, pFaceBuffer2) == 0x2c0);
static_assert(NN_OFFSETOF(CubeTarget, renderBuffer) == 0x3b8);
static_assert(NN_OFFSETOF(CubeTarget, computeId) == 0x710);
static_assert(NN_OFFSETOF(CubeTarget, sums) == 0x718);
static_assert(NN_OFFSETOF(CubeTarget, flags) == 0x7a8);

/// The sampler's texture on the primitive sphere through viewProjection * model in the colour, with the program the caller
/// bound (constants 0 the matrix, 9 the colour, 11 the swizzle)
GUEST_REPLACE(agl_texture_sphere_draw) void DrawTextureSphere(DrawHolder& holder, const ShaderProgram& program, TextureSamplerData& sampler,
                                                              const nn::util::MatrixRowMajor4x3f& model,
                                                              const nn::util::MatrixRowMajor4x4f& viewProjection, const nn::util::Float4& color);
/// A cube's face at a level drawn into the bound target: the first program of the cube's kind (the default one for level
/// -1), constants cube 0, the face and the level, then the texture sphere through viewProjection * model in white
GUEST_REPLACE(cube_face_draw) void DrawCubeFace(f32 level, DrawHolder& holder, TextureSamplerData& source,
                                                const nn::util::MatrixRowMajor4x3f& model,
                                                const nn::util::MatrixRowMajor4x4f& viewProjection, u32 face);
/// A face of a cube's level blurred in one direction (2: to the side, 3: down), the sphere drawn into the bound target
/// (CubemapGaussian's default program; constants the swizzle, face, level, size, amount and direction)
GUEST_REPLACE(cube_face_blur_draw) void DrawBlurredCubeFace(f32 amount, DrawHolder& holder, TextureSamplerData& source, u32 level, u32 face,
                                                            s32 direction);
/// A face of an array cube's level blurred in one direction (2: to the side, 3: down), the sphere drawn into the bound
/// target (CubemapGaussian's first program; constants the swizzle, face, cube, level, size, amount and direction)
GUEST_REPLACE(cube_array_face_blur_draw) void DrawBlurredArrayFace(f32 amount, DrawHolder& holder, TextureSamplerData& source, u32 cube,
                                                                   u32 level, u32 face, s32 direction);

struct GUEST_CLASS(vt_cube_target_ref) CubeTargetRef {
    u8 reserved00[0x10] = {};
    CubeTarget* pTarget = nullptr;            // +0x10
    u8 reserved18[0x138 - 0x18] = {};
    TextureSamplerData drawn;                 // +0x138: what was drawn last
    TextureSamplerData reduced;               // +0x230: a unit's
    TextureSamplerData faces;                 // +0x328: the six faces, a layer each

    /// The cube's levels, drawn into a cube of another target (f_8353fde0)
    void CopyTo(CubeTarget& to, DrawHolder& holder, u32 index, CubeUnit& unit);
    /// The texture the faces render into (the engine's)
    GUEST_VIRTUAL(0x28) void SetTexture(const TextureData* pTexture);

private:
    void DrawFaces(DrawHolder& holder, const DynamicTexture& to);
    void Reduce(DrawHolder& holder, const TextureData& to);
};
static_assert(NN_OFFSETOF(CubeTargetRef, pTarget) == 0x10);
static_assert(NN_OFFSETOF(CubeTargetRef, drawn) == 0x138);
static_assert(NN_OFFSETOF(CubeTargetRef, reduced) == 0x230);
static_assert(NN_OFFSETOF(CubeTargetRef, faces) == 0x328);

// The entry's face camera (a sead::DirectCamera in the engine, here by its layout: the engine object's virtual table
// is the engine's)
struct GUEST_CLASS(vt_direct_camera) CubeFaceCamera {
    u64 engineVtable = 0;                          // +0x00
    nn::util::MatrixRowMajor4x3f view{};           // +0x08 (sead::Camera's view matrix)
    nn::util::MatrixRowMajor4x3f directMatrix{};   // +0x38 (the matrix it is set to)

    /// Whether its view is the matrix it is set to (sead::Camera::updateViewMatrix of the class the engine makes)
    GUEST_VIRTUAL_IS(0x20, cascade_camera_update) bool IsDirect() const;
};
static_assert(NN_OFFSETOF(CubeFaceCamera, view) == 0x08);
static_assert(NN_OFFSETOF(CubeFaceCamera, directMatrix) == 0x38);
static_assert(sizeof(CubeFaceCamera) == 0x68);

// A cube being captured: one unit's six faces over the frames
struct CubeEntry {
    sead::PerspectiveProjection projection;   // +0x000 (the faces' 90-degree projection)
    CubeFaceCamera camera;                    // +0x0c0 (the face's view)
    Viewport viewport{};                      // +0x128
    CubeTargetRef* pTarget = nullptr;         // +0x150
    CubeTargetRef* pTarget2 = nullptr;        // +0x158: what the filter writes
    CubeUnit* pUnit = nullptr;                // +0x160
    u32 depthKind = 0;                        // +0x168
    u32 reserved16c = 0;
    CubeTextureHeader* pDepthTexture = nullptr;   // +0x170
    f32 eye[3] = {};                          // +0x178
    f32 nearZ = 0.0f;                         // +0x184
    f32 farZ = 0.0f;                          // +0x188
    s32 face = 0;                             // +0x18c (the face being captured)
    s32 cameraFace = 0;                       // +0x190 (the face the camera is set up for; -1: none)
    u8 reserved194[4] = {};
    u8 filterWhenDone = 0;                    // +0x198 (bit 0: filtered after the sixth face)
    u8 reserved199[3] = {};
    s32 shPending = 0;                        // +0x19c
    u8 cancelled = 0;                         // +0x1a0 (1: the unit went away; released)
    u8 reserved1a1[7] = {};
    CubeUnitPool* pPool = nullptr;            // +0x1a8
    CubeFilter* pFilter = nullptr;            // +0x1b0: null: a Gaussian blur
    s8 faceBegin = 0;                         // +0x1b8
    s8 faceEnd = 0;                           // +0x1b9
    u8 reserved1ba[6] = {};

    // The engine's (not ported): the SH update of the finished cube
    void UpdateSh();
};
static_assert(NN_OFFSETOF(CubeEntry, camera) == 0x0c0);
static_assert(NN_OFFSETOF(CubeEntry, viewport) == 0x128);
static_assert(NN_OFFSETOF(CubeEntry, pTarget) == 0x150);
static_assert(NN_OFFSETOF(CubeEntry, pUnit) == 0x160);
static_assert(NN_OFFSETOF(CubeEntry, depthKind) == 0x168);
static_assert(NN_OFFSETOF(CubeEntry, pDepthTexture) == 0x170);
static_assert(NN_OFFSETOF(CubeEntry, eye) == 0x178);
static_assert(NN_OFFSETOF(CubeEntry, nearZ) == 0x184);
static_assert(NN_OFFSETOF(CubeEntry, face) == 0x18c);
static_assert(NN_OFFSETOF(CubeEntry, cameraFace) == 0x190);
static_assert(NN_OFFSETOF(CubeEntry, filterWhenDone) == 0x198);
static_assert(NN_OFFSETOF(CubeEntry, shPending) == 0x19c);
static_assert(NN_OFFSETOF(CubeEntry, cancelled) == 0x1a0);
static_assert(NN_OFFSETOF(CubeEntry, pPool) == 0x1a8);
static_assert(NN_OFFSETOF(CubeEntry, pFilter) == 0x1b0);
static_assert(NN_OFFSETOF(CubeEntry, faceBegin) == 0x1b8);
static_assert(sizeof(CubeEntry) == 0x1c0);

// The view block's screen member: the face's size and its reciprocal, twice
struct CubeViewScreen {
    f32 size[2] = {};       // +0x00
    f32 invSize[2] = {};    // +0x08
    f32 size2[2] = {};      // +0x10
    f32 invSize2[2] = {};   // +0x18

    void SetSize(f32 width, f32 height) {
        const f32 invWidth = width > 0.0f ? 1.0f / width : 0.0f;
        const f32 invHeight = height > 0.0f ? 1.0f / height : 0.0f;
        size[0] = size2[0] = width;
        size[1] = size2[1] = height;
        invSize[0] = invSize2[0] = invWidth;
        invSize[1] = invSize2[1] = invHeight;
    }
};
static_assert(sizeof(CubeViewScreen) == 0x20);

constexpr s32 kCubeViewMemberScreen = 2;

struct CubeViewArray {
    u8 reserved000[0x0a] = {};
    u8 flags = 0;
    u8 reserved00b[5] = {};
    u32 viewCount = 0;
    u32 reserved14 = 0;
    ViewCamera* pViews = nullptr;
    u64 systemTextures[44] = {};
    u8 reserved180[8] = {};
    struct Slot {
        u8 flags = 0;
        u8 reserved01[15] = {};
    } slots[44]{};

    // The engine's (not ported)
    void WriteSceneView();                                                         // ubo_model_scene_view_write
    void WriteSystemTextureTable(u32 arg1);                                        // system_texture_table_write
    void SetViewCamera(u32 index, const nn::util::MatrixRowMajor4x3f& view, sead::Projection& projection,
                       const nn::util::MatrixRowMajor4x3f& frustumCamera, const u64* pUnk470Source);   // view_camera_set
    void WriteViewPool(u32 index, ViewCamera* pView, const nn::util::MatrixRowMajor4x4f& projection,
                       const sead::Frustum& frustum, u32 arg5, u32 arg6);           // ubo_view_pool_write
};
static_assert(NN_OFFSETOF(CubeViewArray, viewCount) == 0x10);
static_assert(NN_OFFSETOF(CubeViewArray, pViews) == 0x18);
static_assert(NN_OFFSETOF(CubeViewArray, systemTextures) == 0x20);
static_assert(NN_OFFSETOF(CubeViewArray, slots) == 0x188);

struct CubeManager {
    u8 reserved000[8] = {};
    u16 flags = 0;                   // +0x08 (CubeManagerFlag)
    u8 lod = 0;
    u8 facesPerFrame = 0;
    s8 faceCount = 0;
    u8 reserved00d[3] = {};
    f32 cullNear = 0.0f;
    f32 cullFar = 0.0f;
    u32 recordCount = 0;             // +0x18: the shape records taken for the faces this frame (cull_cube_record_add)
    f32 clearColor[4] = {};          // +0x1c (the faces' clear colour)
    u32 reserved02c = 0;
    u8 recordBuffer[0x48 - 0x30] = {};   // +0x30: the records: their count at +0x08, 0x18 bytes each at +0x10
    gsys::RenderQueue queues[2];     // +0x48: the records of the faces' first and second keys
    u32 keyCount = 0;                // +0x248
    u32 reserved24c = 0;
    gsys::RenderPassKey* pKeys = nullptr;   // +0x250: two a face (an index past the count takes key 0)
    CubeViewArray views{};
    u8 reserved6a0[0x790 - 0x6a0] = {};
    const ShaderStorageBlock* pEnvObjectBlock = nullptr;   // +0x790: (in the views) the environment objects' block
    const ShaderStorageBlock* pClusterData = nullptr;   // +0x798: (in the views) the light clusters' data block
    u8 reserved7a0[0x7e0 - 0x7a0] = {};
    const void* pSceneMaterialUnit = nullptr;   // +0x7e0: (with the probes' jobs) the scene's material unit
    u8 reserved7e8[0x848 - 0x7e8] = {};
    CubeUnitPool pool{};
    u8 reservedEc8[0xee8 - 0xec8] = {};
    s32 entryCount = 0;
    u32 reservedEec = 0;
    CubeEntry* pEntries = nullptr;
    CubeFilter* pFilter = nullptr;   // +0xef8: the entries'
    u32 listLimit = 0;               // +0xf00: a list entry at or past it goes to entry 0
    u32 reservedF04 = 0;
    s32* pList = nullptr;            // +0xf08: the frame's face indices
    s32 listCount = 0;               // +0xf10
    u32 reservedF14 = 0;
    s32 cameraCount = 0;
    u32 cameraLod = 0;
    const void* cameraFrustums[64] = {};   // the faces' views' frustums (ViewCamera::frustum)
    const u32* pRecordCount = nullptr;      // +0x1120: &recordCount
    const u8* pRecordBuffer = nullptr;      // +0x1128: recordBuffer
    const gsys::RenderQueue* pQueue = nullptr;    // +0x1130: &queues[0]
    const gsys::RenderQueue* pQueue2 = nullptr;   // +0x1138: &queues[1]
    CubeCaptureListener* pListener = nullptr;   // +0x1140
    u64 systemTextureSources[44] = {};
    u32 clusterCount = 0;            // +0x12a8
    u32 reserved12ac = 0;
    ViewFrustumCluster* pClusters = nullptr;   // +0x12b0 (one a face)

    void SetupFrame(const CubeFrameConstants& constants);
    /// The texture the faces' views have in a slot
    void SetSystemTexture(u32 slot, const TextureSamplerData* pTexture) {
        systemTextureSources[slot] = reinterpret_cast<u64>(pTexture);
    }
};
static_assert(NN_OFFSETOF(CubeManager, cullNear) == 0x10);
static_assert(NN_OFFSETOF(CubeManager, queues) == 0x48);
static_assert(NN_OFFSETOF(CubeManager, keyCount) == 0x248);
static_assert(NN_OFFSETOF(CubeManager, views) == 0x258);
static_assert(NN_OFFSETOF(CubeManager, pClusterData) == 0x798);
static_assert(NN_OFFSETOF(CubeManager, pool) == 0x848);
static_assert(NN_OFFSETOF(CubeManager, entryCount) == 0xee8);
static_assert(NN_OFFSETOF(CubeManager, pEntries) == 0xef0);
static_assert(NN_OFFSETOF(CubeManager, listLimit) == 0xf00);
static_assert(NN_OFFSETOF(CubeManager, pList) == 0xf08);
static_assert(NN_OFFSETOF(CubeManager, listCount) == 0xf10);
static_assert(NN_OFFSETOF(CubeManager, cameraCount) == 0xf18);
static_assert(NN_OFFSETOF(CubeManager, cameraFrustums) == 0xf20);
static_assert(NN_OFFSETOF(CubeManager, pRecordCount) == 0x1120);
static_assert(NN_OFFSETOF(CubeManager, pQueue2) == 0x1138);
static_assert(NN_OFFSETOF(CubeManager, systemTextureSources) == 0x1148);
static_assert(NN_OFFSETOF(CubeManager, clearColor) == 0x1c);
static_assert(NN_OFFSETOF(CubeManager, pListener) == 0x1140);
static_assert(NN_OFFSETOF(CubeManager, clusterCount) == 0x12a8);
static_assert(NN_OFFSETOF(CubeManager, pClusters) == 0x12b0);

namespace CubeManagerFlag {
constexpr u16 kClearColor = 1u << 1;   // the faces' clear takes the colour too
constexpr u16 kActive = 1u << 2;
}  // namespace CubeManagerFlag

namespace CubeMode {
constexpr u32 kDoubleSize = 1u << 0;
constexpr u32 kClearsName = 1u << 29;      // a filtered unit's string is emptied
constexpr u32 kArray = 1u << 16;          // the units are layers of one array cube
constexpr s32 kDepthSwapBit = 17;
constexpr u32 kDepthSwap = 1u << kDepthSwapBit;
constexpr u32 kRenderToCube = 1u << 30;   // the faces render into the raw cube (else into a depth texture)
}  // namespace CubeMode

// The engine globals the frame setup reads
struct CubeFrameConstants {
    sead::DeviceRotation rotation = sead::DeviceRotation::kNone;  // the projections' device rotation and the face records'
    f32 zScale = 1.0f;                       // the projections' device depth scale
    f32 zOffset = 0.0f;                      // and offset
    u32 depthMode = 0;                       // the global depth mode
    const u64* pUnk470Source = nullptr;      // the views' +0x470 word
    const f32 (*pFaceTable)[9] = nullptr;    // the six faces' rotations (three rows of three)
};

// The engine's (its globals; not ported)
const CubeFrameConstants& GetCubeFrameConstants();

// An entry's depth texture as f_8353fd20 creates it
struct CubeDepthTextureDesc {
    u64 format = 0;     // +0x00 (by the entry's depth kind)
    u32 unk08 = 0;      // +0x08 (the pool's +0x2dc)
    u32 reserved0c = 0;
    u32 width = 0;      // +0x10
    u32 height = 0;     // +0x14
    u32 reserved18 = 0;
    u32 reserved1c = 0;
    u32 reserved20 = 0;
    u32 reserved24 = 0;
    u32 unk28 = 0;      // +0x28 (the kind is neither 0 nor 2)
    u32 reserved2c = 0;
    u32 reserved30 = 0;
    u8 reserved34[8] = {};
};
static_assert(NN_OFFSETOF(CubeDepthTextureDesc, width) == 0x10);
static_assert(NN_OFFSETOF(CubeDepthTextureDesc, unk28) == 0x28);
static_assert(sizeof(CubeDepthTextureDesc) == 0x40);

// What the capture's listener gets for a face (phase 0: before the first key draw, 1: after it, 2: at the end); it may
// clear the flags (bit 0: the first key draw, bit 1: the second)
struct CubeCaptureEvent {
    CubeManager* pManager = nullptr;            // +0x00
    const CubeRenderBuffer* pBuffer = nullptr;  // +0x08
    CubeViewArray* pViews = nullptr;            // +0x10
    CubeEntry* pEntry = nullptr;                // +0x18
    u32* pFlags = nullptr;                      // +0x20
    s32 face = 0;                               // +0x28
    u32 index = 0;                              // +0x2c
    u32 phase = 0;                              // +0x30
};
static_assert(NN_OFFSETOF(CubeCaptureEvent, pFlags) == 0x20);
static_assert(NN_OFFSETOF(CubeCaptureEvent, phase) == 0x30);

/// The capture's listener (an engine delegate)
struct GUEST_CLASS(vt_cube_listener) CubeCaptureListener {
    GUEST_VIRTUAL(0x0) void OnCapture(DrawHolder& holder, CubeCaptureEvent& event);
};

struct CubeFaceEndEvent {
    const CubeRenderBuffer* pBuffer = nullptr;
    s32 face = 0;
};

/// A finished cube, before it is filtered
struct CubeFilterEvent {
    CubeTarget* pTarget = nullptr;
    u8 isFiltered = 1;   // +0x08: the listener may clear it
};

/// A face's end's listener (an engine delegate)
struct GUEST_CLASS(vt_cube_listener) CubeFaceEndListener {
    GUEST_VIRTUAL(0x0) void OnFaceEnd(DrawHolder& holder, const CubeFaceEndEvent& event);
};

/// The filter's listener, before a finished cube is filtered (an engine delegate)
struct GUEST_CLASS(vt_cube_listener) CubeFilterListener {
    GUEST_VIRTUAL(0x0) void OnFilter(DrawHolder& holder, CubeFilterEvent& event);
};

struct CubeTextureClearer;

// The engine's (not ported)
void ClearRenderBuffer(const CubeRenderBuffer& buffer, JobHolder& holder, s32 arg2, u32 flags, const f32* pColor,
                       s32 arg5, const Viewport& viewport, bool arg7, f32 depth);   // pass_clear_helper
void ApplyViewportScissor(const Viewport& viewport, JobHolder& holder,
                          const CubeRenderBuffer& buffer);                       // draw_viewport_scissor
void AllocCubeDepthTarget(CubeTarget& target, JobHolder& holder, bool doubleSize,
                          bool arg3);                                            // pass_cubemap_depth_alloc
void BeginCubeFace(CubeTarget& target, JobHolder& holder, s32 face, u32 arg3);   // pass_env_cubemap_face
void BeginCubeArrayFace(CubeTarget& target, JobHolder& holder, u32 layer, s32 face, u32 arg4);   // f_8353e930
void EndCubeTarget(CubeTarget& target, JobHolder& holder, bool arg2);            // f_802b80d0
void CreateCubeDepthTexture(CubeTextureHeader** ppTexture, JobHolder& holder, bool isArray,
                            const CubeDepthTextureDesc& desc);                   // f_8353fd20
void ClearCubeTexture(const CubeTextureHeader& texture, JobHolder& holder, u32 layer,
                      const f32 color[4]);                                       // f_8353ed30
void ClearCubeTextureLayers(CubeTextureClearer* pClearer, JobHolder& holder, const CubeTextureHeader& texture,
                            s32 faceCount, s32 mipLevels, u32 firstLayer, s32 arg6, s32 arg7,
                            s32 arg8);                                           // f_8353c990
void FilterCubeEntry(CubeEntry& entry);                                          // pass_cubemap_filter_caller
void ReleaseCubeEntry(CubeEntry& entry, bool arg1);                              // env_cube_entry_release

}  // namespace agl::env
