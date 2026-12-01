#pragma once

#include "nn/types.h"

namespace agl::env {

struct CubeTextureHeader {
    u8 reserved00[0x40] = {};
    u16 mipCount = 0;  // +0x40
};
static_assert(NN_OFFSETOF(CubeTextureHeader, mipCount) == 0x40);

struct CubeUnit {
    u8 unk000[0x10] = {};
    const CubeTextureHeader* pTexture = nullptr;
    u8 unk018[0x180 - 0x18] = {};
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
    u8 unk2c4[0x29c0 - 0x2c4] = {};
    u32 unk29c0 = 0;
    u32 unk29c4 = 0;
    u32 unk29c8 = 0;
    u32 unk29cc = 0;
    u32 unk29d0 = 0;
    f32 unk29d4 = 0.0f;
    f32 unk29d8 = 0.0f;
    u8 unk29dc[0x2d70 - 0x29dc] = {};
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
static_assert(NN_OFFSETOF(CubeUnit, unk29d0) == 0x29d0);
static_assert(NN_OFFSETOF(CubeUnit, entry) == 0x2d70);
static_assert(NN_OFFSETOF(CubeUnit, flags) == 0x2d78);
static_assert(sizeof(CubeUnit) == 0x2d80);

namespace CubeUnitFlag {
constexpr u32 kEnabled = 1u << 0;
constexpr u32 kUnk1 = 1u << 1;
constexpr u32 kPoolEye = 1u << 2;
}  // namespace CubeUnitFlag

struct CubeListNode {
    CubeListNode* pPrev = nullptr;
    CubeListNode* pNext = nullptr;
};
static_assert(sizeof(CubeListNode) == 0x10);

struct CubeEntry;
struct CubeProjection;
struct CubeFrustum;
struct CubeFrameConstants;

struct CubeUnitPool {
    u8 unk008[0x220] = {};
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
    u8 unk278[0x440 - 0x278] = {};
    u32 unk440 = 0;
    u32 unk444 = 0;
    f32 unk448 = 0.0f;
    f32 unk44c = 0.0f;
    f32 defaultEye[3] = {};
    u8 unk45c[0x470 - 0x45c] = {};
    u32 mode = 0;
    u8 unk474[0x660 - 0x474] = {};
    u8 mutex[0x20] = {};

    virtual void Lock();
    virtual void Unlock();

    bool LinkRequest(CubeUnit& unit);
    void RequestUnit(CubeEntry& entry, s32 face, u32 index);

    ~CubeUnitPool() = default;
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
static_assert(NN_OFFSETOF(CubeUnitPool, unk440) == 0x440);
static_assert(NN_OFFSETOF(CubeUnitPool, defaultEye) == 0x450);
static_assert(NN_OFFSETOF(CubeUnitPool, mode) == 0x470);
static_assert(NN_OFFSETOF(CubeUnitPool, mutex) == 0x660);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
static_assert(sizeof(CubeUnitPool) == 0x680);

struct CubeProbeCopy {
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

    virtual bool UpdateUnitPosition();

    ~CubeProbeCopy() = default;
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

struct CubeTarget {
    u8 unk000[0x3c8] = {};
    f32 rect[4] = {};
    const CubeSurface* pSurfaces[8] = {};
};
static_assert(NN_OFFSETOF(CubeTarget, rect) == 0x3c8);
static_assert(NN_OFFSETOF(CubeTarget, pSurfaces) == 0x3d8);

struct CubeTargetRef {
    u8 unk00[0x10] = {};
    const CubeTarget* pTarget = nullptr;
};
static_assert(NN_OFFSETOF(CubeTargetRef, pTarget) == 0x10);

struct CubeEntry {
    u8 unk000[0x130] = {};
    u64 unk130 = 0;
    f32 mipCount[2] = {};
    u8 unk140[0x10] = {};
    const CubeTargetRef* pTarget = nullptr;
    const u8* pTarget2 = nullptr;
    CubeUnit* pUnit = nullptr;
    u32 unk168 = 0;
    u8 unk16c[0x178 - 0x16c] = {};
    f32 eye[3] = {};
    f32 nearZ = 0.0f;
    f32 farZ = 0.0f;
    s32 face = 0;
    s32 unk190 = 0;
    u8 unk194[4] = {};
    u8 unk198 = 0;
    u8 unk199[3] = {};
    s32 shPending = 0;
    u8 unk1a0 = 0;
    u8 unk1a1[7] = {};
    CubeUnitPool* pPool = nullptr;
    u64 unk1b0 = 0;
    s8 faceBegin = 0;
    s8 faceEnd = 0;
    u8 unk1ba[6] = {};

    void UpdateSh();
};
static_assert(NN_OFFSETOF(CubeEntry, unk130) == 0x130);
static_assert(NN_OFFSETOF(CubeEntry, pTarget) == 0x150);
static_assert(NN_OFFSETOF(CubeEntry, pUnit) == 0x160);
static_assert(NN_OFFSETOF(CubeEntry, eye) == 0x178);
static_assert(NN_OFFSETOF(CubeEntry, nearZ) == 0x184);
static_assert(NN_OFFSETOF(CubeEntry, face) == 0x18c);
static_assert(NN_OFFSETOF(CubeEntry, unk198) == 0x198);
static_assert(NN_OFFSETOF(CubeEntry, shPending) == 0x19c);
static_assert(NN_OFFSETOF(CubeEntry, pPool) == 0x1a8);
static_assert(NN_OFFSETOF(CubeEntry, unk1b0) == 0x1b0);
static_assert(NN_OFFSETOF(CubeEntry, faceBegin) == 0x1b8);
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
    u8 unk08[8] = {};
    const CubeMemberEntry* const* ppLayout = nullptr;
    u64 currentCpu = 0;

    virtual u32 GetAlignment() const;

    ~CubeViewBlock() = default;
};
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

struct CubeView {
    u8 unk000[0x60] = {};
    u8 frustum[0x270] = {};   // +0x60: the view's CubeFrustum (the cull cameras point at it)
    u8 unk2d0[0x3e0 - 0x2d0] = {};
    CubeViewBlock block{};
    u8 unk400[0x480 - 0x400] = {};
};
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif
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

    void WriteSceneView();
    void WriteSystemTextureTable(u32 a1);
    void SetViewCamera(u32 index, const f32 view[3][4], CubeProjection& proj, const f32 frustumCamera[3][4],
                       const u64* pUnk470Source);
    void WriteViewPool(u32 index, CubeView* pView, const f32 (*pMatrix)[4], const CubeFrustum& frustum, u32 a5, u32 a6);
};
static_assert(NN_OFFSETOF(CubeViewArray, viewCount) == 0x10);
static_assert(NN_OFFSETOF(CubeViewArray, pViews) == 0x18);
static_assert(NN_OFFSETOF(CubeViewArray, systemTextures) == 0x20);
static_assert(NN_OFFSETOF(CubeViewArray, slots) == 0x188);

struct CubeKeyJob {
    u8 unk00[0x10] = {};
    u64 unk10 = 0;
    u64 unk18 = 0;
    u8 unk20[0x0c] = {};
    u32 unk2c = 0;
    u8 unk30[0x10] = {};
    u32 unk40 = 0;
    u8 unk44[0x100 - 0x44] = {};
};
static_assert(sizeof(CubeKeyJob) == 0x100);

struct CubeManager {
    u16 flags = 0;
    u8 lod = 0;
    u8 facesPerFrame = 0;
    s8 faceCount = 0;
    u8 unk00d[3] = {};
    f32 cullNear = 0.0f;
    f32 cullFar = 0.0f;
    u32 unk018 = 0;
    u8 unk01c[0x30 - 0x1c] = {};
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
    u8 unk1140[8] = {};
    u64 systemTextureSources[44] = {};
    u32 gpuRecordCount = 0;
    u32 unk12ac = 0;
    u8* pGpuRecords = nullptr;

    virtual void SetGpuRecord(u32 index, const CubeFrustum& frustum);

    void SetupFrame(const CubeFrameConstants& constants);

    ~CubeManager() = default;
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
static_assert(NN_OFFSETOF(CubeManager, gpuRecordCount) == 0x12a8);
static_assert(NN_OFFSETOF(CubeManager, pGpuRecords) == 0x12b0);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

namespace CubeManagerFlag {
constexpr u16 kActive = 1u << 2;
}  // namespace CubeManagerFlag

namespace CubeMode {
constexpr u32 kDoubleSize = 1u << 0;
constexpr s32 kDepthSwapBit = 17;
}  // namespace CubeMode

struct CubeProjection {
    u8 matrixDirty = 0;
    u8 deviceDirty = 0;
    u8 depthSwap = 0;
    s8 depthMode = 0;
    f32 matrix[4][4] = {};
    f32 deviceMatrix[4][4] = {};
    s32 rotation = 0;
    f32 deviceZScale = 0.0f;
    f32 deviceZOffset = 0.0f;
    f32 params[22] = {};

    virtual const f32 (*GetMatrix())[4];

    ~CubeProjection() = default;
};
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif
static_assert(NN_OFFSETOF(CubeProjection, matrix) == 0x0c);
static_assert(NN_OFFSETOF(CubeProjection, rotation) == 0x8c);
static_assert(NN_OFFSETOF(CubeProjection, params) == 0x98);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
static_assert(sizeof(CubeProjection) == 0xf0);

struct CubeFrustum {
    f32 sidePlanes[4][4] = {};
    f32 nearCorners[4][3] = {};
    f32 farCorners[4][3] = {};
    f32 view[3][4] = {};
    f32 inverseView[3][4] = {};
    f32 view44[4][4] = {};
    f32 projection[4][4] = {};
    f32 inverseProjection[4][4] = {};
    f32 nearZ = 0.0f;
    f32 farZ = 0.0f;
    f32 fovy = 0.0f;
    f32 aspect = 0.0f;
    f32 unk1d8 = 0.0f;
    f32 tanHalfFovy = 0.0f;
    f32 invTanHalfFovy = 0.0f;
    f32 invDepthRange = 0.0f;
    f32 offset[2] = {};
    f32 worldPlanes[6][4] = {};
    f32 aabbMin[3] = {};
    f32 aabbMax[3] = {};
    u16 unk268 = 0;
    u8 pad26a[6] = {};

    virtual void SetProjection(CubeProjection& proj);
    virtual void UpdateWorld();

    ~CubeFrustum() = default;
};
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif
static_assert(NN_OFFSETOF(CubeFrustum, sidePlanes) == 0x08);
static_assert(NN_OFFSETOF(CubeFrustum, view) == 0xa8);
static_assert(NN_OFFSETOF(CubeFrustum, inverseView) == 0xd8);
static_assert(NN_OFFSETOF(CubeFrustum, view44) == 0x108);
static_assert(NN_OFFSETOF(CubeFrustum, projection) == 0x148);
static_assert(NN_OFFSETOF(CubeFrustum, nearZ) == 0x1c8);
static_assert(NN_OFFSETOF(CubeFrustum, offset) == 0x1e8);
static_assert(NN_OFFSETOF(CubeFrustum, worldPlanes) == 0x1f0);
static_assert(NN_OFFSETOF(CubeFrustum, unk268) == 0x268);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
static_assert(sizeof(CubeFrustum) == 0x270);

struct CubeFaceCamera {
    f32 view[3][4] = {};
    f32 source[3][4] = {};

    virtual void SetView(const f32 m[3][4]);

    ~CubeFaceCamera() = default;
};
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif
static_assert(NN_OFFSETOF(CubeFaceCamera, view) == 0x08);
static_assert(NN_OFFSETOF(CubeFaceCamera, source) == 0x38);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
static_assert(sizeof(CubeFaceCamera) == 0x68);

struct CubeFrameConstants {
    u32 rotation = 0;
    f32 zScale = 1.0f;
    f32 zOffset = 0.0f;
    u32 depthMode = 0;
    u32 planeInit[3] = {};
    u32 identity34[12] = {};
    u32 identity44[16] = {};
    const u64* pUnk470Source = nullptr;
    const f32 (*pFaceTable)[9] = nullptr;
};

class CubeMap {
public:
    static bool LinkRequest(CubeUnitPool& owner, CubeUnit& unit);
    static bool UpdateUnitPosition(CubeProbeCopy& probeCopy);
    static void RequestUnit(CubeUnitPool& pool, CubeEntry& entry, s32 face, u32 index);
    static void SetupFrame(CubeManager& manager, const CubeFrameConstants& constants);
};

}  // namespace agl::env
