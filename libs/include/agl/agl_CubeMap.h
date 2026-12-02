#pragma once

#include "agl/agl_OcclusionDepth.h"
#include "nn/types.h"
#include "sead/sead_Camera.h"
#include "sead/sead_Frustum.h"
#include "sead/sead_Projection.h"

namespace agl {
struct JobHolder;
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
    u8 unk00[8] = {};
    const f32* pPosition = nullptr;   // +0x08 (x, y, z)
};
static_assert(NN_OFFSETOF(CubeBakeLightSource, pPosition) == 0x08);

struct CubeBakeTexture;

struct CubeBakeTextureState {
    u8 unk00[4] = {};

    // The engine's (f_834c1070): brings the state up to date for the texture
    void Update(CubeBakeTexture& texture);
};

// The texture a bake light's program samples
struct CubeBakeTexture {
    u8 unk00[0x68] = {};
    u8 descriptor[0x84] = {};       // +0x68 (bound with the stage mask +0xf2)
    CubeBakeTextureState state{};   // +0xec
    u8 flags = 0;                   // +0xf0 (bit 0: the program's flag uniform)
    u8 unkF1 = 0;
    u8 stageMask[6] = {};           // +0xf2
};
static_assert(NN_OFFSETOF(CubeBakeTexture, descriptor) == 0x68);
static_assert(NN_OFFSETOF(CubeBakeTexture, state) == 0xec);
static_assert(NN_OFFSETOF(CubeBakeTexture, flags) == 0xf0);
static_assert(NN_OFFSETOF(CubeBakeTexture, stageMask) == 0xf2);

struct CubeBakeTextureRef {
    u8 unk00[8] = {};
    CubeBakeTexture* pTexture = nullptr;   // +0x08
};
static_assert(NN_OFFSETOF(CubeBakeTextureRef, pTexture) == 0x08);

// One of a unit's eight bake lights (drawn into each face as spheres)
struct CubeBakeLight {
    static constexpr u8 kEnabled = 1;

    u8 state = 0;                                // +0x00 (kEnabled: drawn)
    u8 unk01[0xf] = {};
    const CubeBakeLightSource* pLight = nullptr; // +0x10
    u8 unk18[8] = {};
    const CubeBakeTextureRef* pTexture = nullptr; // +0x20 (null: the default texture and program)
    f32 unk28 = 0.0f;                            // +0x28 (uniform 6)
    f32 unk2c = 0.0f;                            // +0x2c (uniform 4)
    f32 unk30[4] = {};                           // +0x30 (uniform 5)
    f32 radius = 0.0f;                           // +0x40
    u32 unk44 = 0;
    u64 blendMode = 0;                           // +0x48 (0: blend 2, 1: blend 6, else the state's)
};
static_assert(NN_OFFSETOF(CubeBakeLight, pLight) == 0x10);
static_assert(NN_OFFSETOF(CubeBakeLight, pTexture) == 0x20);
static_assert(NN_OFFSETOF(CubeBakeLight, unk30) == 0x30);
static_assert(NN_OFFSETOF(CubeBakeLight, radius) == 0x40);
static_assert(NN_OFFSETOF(CubeBakeLight, blendMode) == 0x48);
static_assert(sizeof(CubeBakeLight) == 0x50);

struct CubeUnit {
    u8 unk000[0x10] = {};
    const CubeTextureHeader* pTexture = nullptr;   // +0x10 (the raw cube)
    u8 unk018[0x130 - 0x18] = {};
    u32 arrayIndex = 0;                            // +0x130 (the unit's layer in an array cube)
    u8 unk134[0x180 - 0x134] = {};
    u64 unk180 = 0;
    u64 unk188 = 0;
    u64 unk190 = 0;
    u64 unk198 = 0;
    u8 unk1a0[0x278 - 0x1a0] = {};
    f32 eye[3] = {};
    u8 unk284[0x2a0 - 0x284] = {};
    f32 nearZ = 0.0f;
    u8 unk2a4[0x2c0 - 0x2a4] = {};
    f32 farZ = 0.0f;
    u8 unk2c4[0x2998 - 0x2c4] = {};
    u32 unk2998 = 0;
    u8 unk299c[0x29c0 - 0x299c] = {};
    u32 unk29c0 = 0;
    u32 unk29c4 = 0;
    u32 unk29c8 = 0;
    u32 unk29cc = 0;
    u32 unk29d0 = 0;
    f32 unk29d4 = 0.0f;
    f32 unk29d8 = 0.0f;
    u8 unk29dc[0x2af0 - 0x29dc] = {};
    CubeBakeLight bakeLights[8] = {};              // +0x2af0
    u64 entry = 0;
    u32 flags = 0;
    u32 unk2d7c = 0;
};
static_assert(NN_OFFSETOF(CubeUnit, pTexture) == 0x10);
static_assert(NN_OFFSETOF(CubeUnit, unk180) == 0x180);
static_assert(NN_OFFSETOF(CubeUnit, eye) == 0x278);
static_assert(NN_OFFSETOF(CubeUnit, nearZ) == 0x2a0);
static_assert(NN_OFFSETOF(CubeUnit, farZ) == 0x2c0);
static_assert(NN_OFFSETOF(CubeUnit, unk29c0) == 0x29c0);
static_assert(NN_OFFSETOF(CubeUnit, arrayIndex) == 0x130);
static_assert(NN_OFFSETOF(CubeUnit, unk2998) == 0x2998);
static_assert(NN_OFFSETOF(CubeUnit, unk29d0) == 0x29d0);
static_assert(NN_OFFSETOF(CubeUnit, bakeLights) == 0x2af0);
static_assert(NN_OFFSETOF(CubeUnit, entry) == 0x2d70);
static_assert(NN_OFFSETOF(CubeUnit, flags) == 0x2d78);
static_assert(sizeof(CubeUnit) == 0x2d80);

namespace CubeUnitFlag {
constexpr u32 kEnabled = 1u << 0;
constexpr u32 kClearOnCapture = 1u << 1;   // the raw cube is cleared before its first face
constexpr u32 kPoolEye = 1u << 2;
}  // namespace CubeUnitFlag

struct CubeListNode {
    CubeListNode* pPrev = nullptr;
    CubeListNode* pNext = nullptr;
};
static_assert(sizeof(CubeListNode) == 0x10);

struct CubeEntry;
struct CubeFaceEndListener;
struct CubeCaptureListener;
struct CubeProjection;
struct CubeFrustum;
struct CubeFrameConstants;

// The pool's mutex
struct CubeUnitPoolMutex {
    u8 unk00[0x20] = {};

    // The engine's (not ported)
    void Lock();
    void Unlock();
};
static_assert(sizeof(CubeUnitPoolMutex) == 0x20);

struct CubeUnitPool {
    u8 unk000[0x228] = {};
    CubeListNode units{};
    u32 unitCount = 0;
    s32 unitNodeOffset = 0;
    CubeListNode requests{};
    s32 requestCount = 0;
    s32 requestNodeOffset = 0;
    u32 targetCount = 0;
    u32 unk25c = 0;
    u8* pTargets = nullptr;
    u32 target2Count = 0;
    u32 unk26c = 0;
    u8* pTargets2 = nullptr;
    u8 unk278[0x2dc - 0x278] = {};
    u32 unk2dc = 0;                 // +0x2dc (a depth texture's +0x08)
    u8 unk2e0[0x440 - 0x2e0] = {};
    u32 depthKind = 0;              // +0x440 (the entries' depth texture kind: 3 with one face a frame, else 0)
    u32 unk444 = 0;
    f32 unk448 = 0.0f;
    f32 unk44c = 0.0f;
    f32 defaultEye[3] = {};         // +0x450
    u32 unk45c = 0;
    CubeFaceEndListener* pFaceEndListener = nullptr;   // +0x460
    u8 unk468[8] = {};
    u32 mode = 0;                   // +0x470 (CubeMode)
    u8 unk474[0x660 - 0x474] = {};
    CubeUnitPoolMutex mutex{};      // +0x660

    bool LinkRequest(CubeUnit& unit);
    void RequestUnit(CubeEntry& entry, s32 face, u32 index);
};
using CubePool = CubeUnitPool;
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif
static_assert(NN_OFFSETOF(CubeUnitPool, units) == 0x228);
static_assert(NN_OFFSETOF(CubeUnitPool, unitCount) == 0x238);
static_assert(NN_OFFSETOF(CubeUnitPool, requests) == 0x240);
static_assert(NN_OFFSETOF(CubeUnitPool, requestCount) == 0x250);
static_assert(NN_OFFSETOF(CubeUnitPool, requestNodeOffset) == 0x254);
static_assert(NN_OFFSETOF(CubeUnitPool, pTargets) == 0x260);
static_assert(NN_OFFSETOF(CubeUnitPool, pTargets2) == 0x270);
static_assert(NN_OFFSETOF(CubeUnitPool, unk2dc) == 0x2dc);
static_assert(NN_OFFSETOF(CubeUnitPool, depthKind) == 0x440);
static_assert(NN_OFFSETOF(CubeUnitPool, pFaceEndListener) == 0x460);
static_assert(NN_OFFSETOF(CubeUnitPool, defaultEye) == 0x450);
static_assert(NN_OFFSETOF(CubeUnitPool, mode) == 0x470);
static_assert(NN_OFFSETOF(CubeUnitPool, mutex) == 0x660);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
static_assert(sizeof(CubeUnitPool) == 0x680);

struct CubeProbeCopy {
    u8 unk00[8] = {};
    CubeUnitPool* pOwner = nullptr;
    u64 unk10 = 0;
    f32 weight = 0.0f;
    f32 weightFloor = 0.0f;
    f32 position[3] = {};
    u8 unk2c[0x3b - 0x2c] = {};
    u8 sourceIndex = 0;
    u8 unk3c = 0;
    s8 delay = 0;
    u8 unk3e[2] = {};
    u32 flags = 0;
    u8 unk44[0x0c] = {};

    bool UpdateUnitPosition();
};
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif
static_assert(NN_OFFSETOF(CubeProbeCopy, weight) == 0x18);
static_assert(NN_OFFSETOF(CubeProbeCopy, position) == 0x20);
static_assert(NN_OFFSETOF(CubeProbeCopy, sourceIndex) == 0x3b);
static_assert(NN_OFFSETOF(CubeProbeCopy, delay) == 0x3d);
static_assert(NN_OFFSETOF(CubeProbeCopy, flags) == 0x40);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
static_assert(sizeof(CubeProbeCopy) == 0x50);

namespace CubeCopyFlag {
constexpr u32 kEnabled = 1u << 0;
constexpr u32 kDisabled = 1u << 7;
}  // namespace CubeCopyFlag

struct CubeSurface {
    u8 unk00[0xc0] = {};
    u8 unkC0 = 0;
};
static_assert(NN_OFFSETOF(CubeSurface, unkC0) == 0xc0);

// A cube target's render buffer (the faces' colour and depth targets)
struct CubeRenderBuffer {
    u8 unk00[8] = {};
    f32 width = 0.0f;                         // +0x08
    f32 height = 0.0f;                        // +0x0c
    f32 rect[4] = {};                         // +0x10
    const CubeSurface* pSurfaces[8] = {};     // +0x20
};
static_assert(NN_OFFSETOF(CubeRenderBuffer, width) == 0x08);
static_assert(NN_OFFSETOF(CubeRenderBuffer, rect) == 0x10);
static_assert(NN_OFFSETOF(CubeRenderBuffer, pSurfaces) == 0x20);
static_assert(sizeof(CubeRenderBuffer) == 0x60);

struct CubeTarget {
    static constexpr u8 Flag_FaceBuffers = 1u << 3;     // the face's buffers are freed at its end
    static constexpr u8 FaceBufferFlags = 0x78;         // bits 3..6, cleared with them

    u8 unk000[0x108] = {};
    const void* pUnk108 = nullptr;            // +0x108 (set: a barrier before the buffers are freed)
    u8 unk110[0x1f8 - 0x110] = {};
    void* pFaceBuffer = nullptr;              // +0x1f8
    u8 unk200[0x2c0 - 0x200] = {};
    void* pFaceBuffer2 = nullptr;             // +0x2c0
    u64 unk2c8 = 0;
    u64 unk2d0 = 0;
    u64 unk2d8 = 0;
    u64 unk2e0 = 0;
    u8 unk2e8[0x3b8 - 0x2e8] = {};
    CubeRenderBuffer renderBuffer{};          // +0x3b8
    u8 unk418[0x7a8 - 0x418] = {};
    u8 flags = 0;                             // +0x7a8
};
static_assert(NN_OFFSETOF(CubeTarget, pUnk108) == 0x108);
static_assert(NN_OFFSETOF(CubeTarget, pFaceBuffer) == 0x1f8);
static_assert(NN_OFFSETOF(CubeTarget, pFaceBuffer2) == 0x2c0);
static_assert(NN_OFFSETOF(CubeTarget, unk2d8) == 0x2d8);
static_assert(NN_OFFSETOF(CubeTarget, renderBuffer) == 0x3b8);
static_assert(NN_OFFSETOF(CubeTarget, flags) == 0x7a8);

struct CubeTargetRef {
    u8 unk00[0x10] = {};
    CubeTarget* pTarget = nullptr;            // +0x10

    // The engine's (the object's virtual +0x28): the texture the faces render into
    void SetTexture(const CubeTextureHeader* pTexture);
};
static_assert(NN_OFFSETOF(CubeTargetRef, pTarget) == 0x10);

// The entry's face camera (a sead::DirectCamera in the engine, here by its layout: the engine object's virtual table
// is the engine's)
struct CubeFaceCamera {
    u64 engineVtable = 0;                          // +0x00
    nn::util::MatrixRowMajor4x3f view{};           // +0x08 (sead::Camera's view matrix)
    nn::util::MatrixRowMajor4x3f directMatrix{};   // +0x38 (the matrix it is set to)

    // The engine's (sead::Camera::updateViewMatrix, through the camera's virtual table)
    void UpdateViewMatrix();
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
    const u8* pTarget2 = nullptr;             // +0x158
    CubeUnit* pUnit = nullptr;                // +0x160
    u32 depthKind = 0;                        // +0x168
    u32 unk16c = 0;
    CubeTextureHeader* pDepthTexture = nullptr;   // +0x170
    f32 eye[3] = {};                          // +0x178
    f32 nearZ = 0.0f;                         // +0x184
    f32 farZ = 0.0f;                          // +0x188
    s32 face = 0;                             // +0x18c (the face being captured)
    s32 cameraFace = 0;                       // +0x190 (the face the camera is set up for; -1: none)
    u8 unk194[4] = {};
    u8 filterWhenDone = 0;                    // +0x198 (bit 0: filtered after the sixth face)
    u8 unk199[3] = {};
    s32 shPending = 0;                        // +0x19c
    u8 cancelled = 0;                         // +0x1a0 (1: the unit went away; released)
    u8 unk1a1[7] = {};
    CubeUnitPool* pPool = nullptr;            // +0x1a8
    u64 unk1b0 = 0;
    s8 faceBegin = 0;                         // +0x1b8
    s8 faceEnd = 0;                           // +0x1b9
    u8 unk1ba[6] = {};

    // The engine's (not ported): the SH update of the finished cube
    void UpdateSh();
};
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif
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
static_assert(NN_OFFSETOF(CubeEntry, unk1b0) == 0x1b0);
static_assert(NN_OFFSETOF(CubeEntry, faceBegin) == 0x1b8);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
static_assert(sizeof(CubeEntry) == 0x1c0);

struct CubeFaceRecord {
    u8 unk00[0x78] = {};
    f32 rect[4] = {};
    u8 unk88[8] = {};
    f32 rectCopy[4] = {};
    u32 rotation = 0;
    u32 unkA4 = 0;
    f32 unkA8 = 0.0f;
    u8 unkAc[4] = {};
    u8 surfaceBytes[8] = {};
    u8 unkB8 = 0;
    u8 unkB9[7] = {};
};
static_assert(NN_OFFSETOF(CubeFaceRecord, rect) == 0x78);
static_assert(NN_OFFSETOF(CubeFaceRecord, rectCopy) == 0x90);
static_assert(NN_OFFSETOF(CubeFaceRecord, surfaceBytes) == 0xb0);
static_assert(sizeof(CubeFaceRecord) == 0xc0);

struct CubeMemberEntry {
    u32 count = 0;
    u32 offset = 0;
    u16 elementWords = 0;
    u16 unkA = 0;
};
static_assert(sizeof(CubeMemberEntry) == 0x0c);

struct CubeViewBlock {
    u8 unk00[0x10] = {};
    const CubeMemberEntry* const* ppLayout = nullptr;   // +0x10
    u64 currentCpu = 0;                                 // +0x18 (the current copy's CPU address)

    static constexpr s32 kMemberScreen = 2;

    // A member of the current copy (its CPU mapping)
    template <typename T>
    T* GetMember(s32 index) const {
        return reinterpret_cast<T*>(currentCpu + (*ppLayout)[index].offset);
    }
};

// The view block's screen member: the face's size and its reciprocal, twice
struct CubeViewScreen {
    f32 size[2] = {};       // +0x00
    f32 invSize[2] = {};    // +0x08
    f32 size2[2] = {};      // +0x10
    f32 invSize2[2] = {};   // +0x18
};
static_assert(sizeof(CubeViewScreen) == 0x20);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif
static_assert(NN_OFFSETOF(CubeViewBlock, ppLayout) == 0x10);
static_assert(NN_OFFSETOF(CubeViewBlock, currentCpu) == 0x18);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
static_assert(sizeof(CubeViewBlock) == 0x20);

// A view record (the layout of sead::CameraView, with the view's uniform block at +0x3e0)
struct CubeView {
    nn::util::MatrixRowMajor4x3f viewMatrix{};      // +0x00
    nn::util::MatrixRowMajor4x3f inverseView{};     // +0x30
    sead::Frustum frustum;       // +0x60 (the cull cameras point at it)
    u8 unk2d0[0x3e0 - 0x2d0] = {};
    CubeViewBlock block{};
    u8 unk400[0x480 - 0x400] = {};
};
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif
static_assert(NN_OFFSETOF(CubeView, frustum) == 0x60);
static_assert(NN_OFFSETOF(CubeView, block) == 0x3e0);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
static_assert(sizeof(CubeView) == 0x480);

struct CubeViewArray {
    u8 unk000[0x0a] = {};
    u8 flags = 0;
    u8 unk00b[5] = {};
    u32 viewCount = 0;
    u32 unk14 = 0;
    CubeView* pViews = nullptr;
    u64 systemTextures[44] = {};
    u8 unk180[8] = {};
    struct Slot {
        u8 flags = 0;
        u8 unk01[15] = {};
    } slots[44]{};

    // The engine's (not ported)
    void WriteSceneView();                                                         // ubo_model_scene_view_write
    void WriteSystemTextureTable(u32 arg1);                                        // system_texture_table_write
    void SetViewCamera(u32 index, const nn::util::MatrixRowMajor4x3f& view, sead::Projection& projection,
                       const nn::util::MatrixRowMajor4x3f& frustumCamera, const u64* pUnk470Source);   // view_camera_set
    void WriteViewPool(u32 index, CubeView* pView, const nn::util::MatrixRowMajor4x4f& projection,
                       const sead::Frustum& frustum, u32 arg5, u32 arg6);           // ubo_view_pool_write
};
static_assert(NN_OFFSETOF(CubeViewArray, viewCount) == 0x10);
static_assert(NN_OFFSETOF(CubeViewArray, pViews) == 0x18);
static_assert(NN_OFFSETOF(CubeViewArray, systemTextures) == 0x20);
static_assert(NN_OFFSETOF(CubeViewArray, slots) == 0x188);

// A pass key queue (gsys::PassKeyQueue's head): the jobs recorded for the faces' key draws
struct CubeKeyJob {
    u8 unk00[0x10] = {};
    u32 requiredMask = 0;     // +0x10
    u32 presentMask = 0;      // +0x14
    u64 unk18 = 0;
    u8 unk20[0x0c] = {};
    s32 recordCount = 0;      // +0x2c
    u8 unk30[0x10] = {};
    s32 keyRecordCount = 0;   // +0x40
    u8 unk44[0x100 - 0x44] = {};
};
static_assert(NN_OFFSETOF(CubeKeyJob, requiredMask) == 0x10);
static_assert(NN_OFFSETOF(CubeKeyJob, recordCount) == 0x2c);
static_assert(NN_OFFSETOF(CubeKeyJob, keyRecordCount) == 0x40);
static_assert(sizeof(CubeKeyJob) == 0x100);

struct CubeManager {
    u8 unk000[8] = {};
    u16 flags = 0;                   // +0x08 (CubeManagerFlag)
    u8 lod = 0;
    u8 facesPerFrame = 0;
    s8 faceCount = 0;
    u8 unk00d[3] = {};
    f32 cullNear = 0.0f;
    f32 cullFar = 0.0f;
    u32 unk018 = 0;
    f32 clearColor[4] = {};          // +0x1c (the faces' clear colour)
    u32 unk02c = 0;
    u8 unk030[0x48 - 0x30] = {};
    CubeKeyJob keyJob{};
    CubeKeyJob keyJob2{};
    u32 recordCount = 0;
    u32 unk24c = 0;
    CubeFaceRecord* pRecords = nullptr;
    CubeViewArray views{};
    u8 unk6a0[0x848 - 0x6a0] = {};
    CubeUnitPool pool{};
    u8 unkEc8[0xee8 - 0xec8] = {};
    s32 entryCount = 0;
    u32 unkEec = 0;
    CubeEntry* pEntries = nullptr;
    u64 unkEf8 = 0;
    u8 unkF00[0xf18 - 0xf00] = {};
    s32 cameraCount = 0;
    u32 cameraLod = 0;
    const void* cameraFrustums[64] = {};   // the faces' views' frustums (CubeView::frustum)
    const u32* pUnk018 = nullptr;           // +0x1120: &unk018
    const u8* pUnk030 = nullptr;            // +0x1128: unk030
    const CubeKeyJob* pKeyJob = nullptr;    // +0x1130: &keyJob
    const CubeKeyJob* pKeyJob2 = nullptr;   // +0x1138: &keyJob2
    CubeCaptureListener* pListener = nullptr;   // +0x1140
    u64 systemTextureSources[44] = {};
    u32 clusterCount = 0;            // +0x12a8
    u32 unk12ac = 0;
    ViewFrustumCluster* pClusters = nullptr;   // +0x12b0 (one a face)

    void SetupFrame(const CubeFrameConstants& constants);
};
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif
static_assert(NN_OFFSETOF(CubeManager, cullNear) == 0x10);
static_assert(NN_OFFSETOF(CubeManager, keyJob) == 0x48);
static_assert(NN_OFFSETOF(CubeManager, keyJob2) == 0x148);
static_assert(NN_OFFSETOF(CubeManager, recordCount) == 0x248);
static_assert(NN_OFFSETOF(CubeManager, views) == 0x258);
static_assert(NN_OFFSETOF(CubeManager, pool) == 0x848);
static_assert(NN_OFFSETOF(CubeManager, entryCount) == 0xee8);
static_assert(NN_OFFSETOF(CubeManager, pEntries) == 0xef0);
static_assert(NN_OFFSETOF(CubeManager, cameraCount) == 0xf18);
static_assert(NN_OFFSETOF(CubeManager, cameraFrustums) == 0xf20);
static_assert(NN_OFFSETOF(CubeManager, pUnk018) == 0x1120);
static_assert(NN_OFFSETOF(CubeManager, pKeyJob2) == 0x1138);
static_assert(NN_OFFSETOF(CubeManager, systemTextureSources) == 0x1148);
static_assert(NN_OFFSETOF(CubeManager, clearColor) == 0x1c);
static_assert(NN_OFFSETOF(CubeManager, pListener) == 0x1140);
static_assert(NN_OFFSETOF(CubeManager, clusterCount) == 0x12a8);
static_assert(NN_OFFSETOF(CubeManager, pClusters) == 0x12b0);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

namespace CubeManagerFlag {
constexpr u16 kClearColor = 1u << 1;   // the faces' clear takes the colour too
constexpr u16 kActive = 1u << 2;
}  // namespace CubeManagerFlag

namespace CubeMode {
constexpr u32 kDoubleSize = 1u << 0;
constexpr u32 kArray = 1u << 16;          // the units are layers of one array cube
constexpr s32 kDepthSwapBit = 17;
constexpr u32 kDepthSwap = 1u << kDepthSwapBit;
constexpr u32 kRenderToCube = 1u << 30;   // the faces render into the raw cube (else into a depth texture)
}  // namespace CubeMode


// The engine globals the frame setup reads
struct CubeFrameConstants {
    u32 rotation = 0;                        // the projections' device rotation and the face records'
    f32 zScale = 1.0f;                       // the projections' device depth scale
    f32 zOffset = 0.0f;                      // and offset
    u32 depthMode = 0;                       // the global depth mode
    const u64* pUnk470Source = nullptr;      // the views' +0x470 word
    const f32 (*pFaceTable)[9] = nullptr;    // the six faces' rotations (three rows of three)
};

// An entry's depth texture as f_8353fd20 creates it
struct CubeDepthTextureDesc {
    u64 format = 0;     // +0x00 (by the entry's depth kind)
    u32 unk08 = 0;      // +0x08 (the pool's +0x2dc)
    u32 unk0c = 0;
    u32 width = 0;      // +0x10
    u32 height = 0;     // +0x14
    u32 unk18 = 0;
    u32 unk1c = 0;
    u32 unk20 = 0;
    u32 unk24 = 0;
    u32 unk28 = 0;      // +0x28 (the kind is neither 0 nor 2)
    u32 unk2c = 0;
    u32 unk30 = 0;
    u8 unk34[8] = {};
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

struct CubeCaptureListener {
    // The engine's (the object's virtual +0x00)
    void OnCapture(JobHolder& holder, CubeCaptureEvent& event);
};

struct CubeFaceEndEvent {
    const CubeRenderBuffer* pBuffer = nullptr;
    s32 face = 0;
};

struct CubeFaceEndListener {
    // The engine's (the object's virtual +0x00)
    void OnFaceEnd(JobHolder& holder, const CubeFaceEndEvent& event);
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
