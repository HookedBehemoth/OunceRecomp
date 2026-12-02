#pragma once

#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace sead {
struct Frustum;
}  // namespace sead

namespace agl {

namespace ViewFrustumClusterFlag {
constexpr u32 kGateMask = 0x9u;
constexpr u32 kGateEnabled = 0x1u;
constexpr u32 kGridEnabled = 1u << 1;
constexpr u32 kFixedDepthRange = 1u << 4;
constexpr u32 kNoOcclusion = 0x800000u;
}  // namespace ViewFrustumClusterFlag

inline constexpr u32 ViewFrustumClusterBarrierBits = 0x21u;

struct ViewFrustumClusterHeader {
    u32 sizeY = 0u;              // +0x00 (mSizeY)
    u32 sizeXY = 0u;             // +0x04 (mSizeXY)
    u32 listHead = 0u;           // +0x08 (mListHead)
    u32 listDataSize = 0u;       // +0x0c (mListDataSize)
    u32 elementHead = 0u;        // +0x10 (mElementHead)
    u32 sizeX = 0u;              // +0x14 (mSizeX)
    u32 sizeZ = 0u;              // +0x18 (mSizeZ)
    u32 listTypeMax = 0u;        // +0x1c (mListTypeMax)
    f32 invSizeX = 0.0f;         // +0x20
    f32 invSizeY = 0.0f;         // +0x24
    f32 invSizeZ = 0.0f;         // +0x28
    f32 invLogSliceRatio = 0.0f; // +0x2c
    f32 negInvNear = 0.0f;       // +0x30
    f32 sliceRatio = 0.0f;       // +0x34
    f32 nearZ = 0.0f;            // +0x38
    u32 reserved3c = 0u;         // +0x3c
    f32 invProjX = 0.0f;         // +0x40
    f32 invProjY = 0.0f;         // +0x44
    u32 clusterCount = 0u;       // +0x48
    u32 listStride = 0u;         // +0x4c
    f32 farZ = 0.0f;             // +0x50
    f32 nearClamped = 0.0f;      // +0x54
    f32 farClamped = 0.0f;       // +0x58
    u32 flags3c = 0u;            // +0x5c
    u32 reserved60[12] = {};     // +0x60..+0x8f
};
static_assert(sizeof(ViewFrustumClusterHeader) == 0x90);
static_assert(NN_OFFSETOF(ViewFrustumClusterHeader, sizeX) == 0x14);
static_assert(NN_OFFSETOF(ViewFrustumClusterHeader, invSizeX) == 0x20);
static_assert(NN_OFFSETOF(ViewFrustumClusterHeader, nearZ) == 0x38);
static_assert(NN_OFFSETOF(ViewFrustumClusterHeader, invProjX) == 0x40);
static_assert(NN_OFFSETOF(ViewFrustumClusterHeader, farZ) == 0x50);
static_assert(NN_OFFSETOF(ViewFrustumClusterHeader, flags3c) == 0x5c);

struct ViewFrustumClusterUbo {
    ViewFrustumClusterHeader header{};          // +0x00 (cViewFrustumClusterHeader)
    nn::util::MatrixRowMajor4x3f viewMatrix{};  // +0x90 (cViewMatrix)
    u32 envObjNumArray[16] = {};                // +0xc0 (cEnvObjNumArray)
};
static_assert(sizeof(ViewFrustumClusterUbo) == 0x100);
static_assert(NN_OFFSETOF(ViewFrustumClusterUbo, viewMatrix) == 0x90);
static_assert(NN_OFFSETOF(ViewFrustumClusterUbo, envObjNumArray) == 0xc0);

struct ViewFrustumClusterParams {
    u32 flags = 0u;
    s32 maxZ = 0;
    s32 sizeX = 0;
    s32 sizeY = 0;
    u8 types = 0u;
    u32 listStride = 0u;
    f32 nearLimit = 0.0f;
    f32 farLimit = 0.0f;
    u32 flags3c = 0u;
    u32 depthMinMm = 0u;
    u32 depthMaxMm = 0u;
    f32 projScaleX = 0.0f;
    f32 projScaleY = 0.0f;
    f32 nearZ = 0.0f;
    f32 farZ = 0.0f;
    f32 tanHalfFovy = 0.0f;
};

s32 BuildViewFrustumClusterHeader(const ViewFrustumClusterParams& params,
                                  bool anyLights,
                                  ViewFrustumClusterHeader& header);

bool GatherViewFrustumClusterCounters(const u32* pCounters, s32 count, u32 envObjNumArray[16]);

void WriteViewFrustumClusterUbo(const ViewFrustumClusterHeader& header,
                                const nn::util::MatrixRowMajor4x3f& viewMatrix,
                                const u32 envObjNumArray[16],
                                u8 types,
                                ViewFrustumClusterUbo& outUbo);

struct ViewFrustumClusterDispatchInput {
    u32 flags = 0u;
    u32 sizeX = 0u;
    u32 sizeY = 0u;
    u32 sizeZ = 0u;
    bool hasClusterData = false;
    bool hasBounding = false;
    bool hasBarrier = false;
    bool hasOcclusion = false;
    u32 variationCount = 0u;  // number of cluster variations (1..N), excluding variation 0 (clear)
};

struct ViewFrustumClusterDispatchPlan {
    bool run = false;
    bool emitBarrier = false;
    u32 barrierBits = ViewFrustumClusterBarrierBits;
    bool bindOcclusion = false;
    u32 clusterVariation = 1u;  // sharcb variation index (1 or 2; 0 is always clear)
    u32 clearGroupsX = 1u;
    u32 clusterGroupsX = 0u;
};

ViewFrustumClusterDispatchPlan BuildViewFrustumClusterDispatchPlan(const ViewFrustumClusterDispatchInput& in);

struct JobHolder;

// A view's cluster object
struct ViewFrustumCluster {
    u8 unk000[0x600] = {};
};
static_assert(sizeof(ViewFrustumCluster) == 0x600);

// The engine's (view_frustum_cluster_dispatch): the cluster's compute passes
void DispatchViewFrustumCluster(ViewFrustumCluster& cluster, JobHolder& holder);
// The engine's (view_frustum_cluster_frame_begin): when the gate is on, the frame's frustum (planes, near / far),
// counters cleared, the depth range and the env object index buffer flipped
void BeginViewFrustumClusterFrame(ViewFrustumCluster& cluster, const sead::Frustum& frustum);

}  // namespace agl
