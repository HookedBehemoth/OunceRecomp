#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "agl/agl_DrawContext.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Frustum.h"

namespace agl {

namespace ViewFrustumClusterFlag {
constexpr u32 kGateMask = 0x9u;
constexpr u32 kGateEnabled = 0x1u;
constexpr u32 kAddObjects = 7u;   // all three: objects are added
constexpr u32 kGridEnabled = 1u << 1;
constexpr u32 kFrameMask = 3u << 2;   // cleared when the block is written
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

struct DrawHolder;
struct JobHolder;
struct DepthBufferEx;

// What a view's cluster object is created with
struct ViewFrustumClusterSetup {
    s32 sizeX = 0;          // +0x00
    s32 sizeY = 0;          // +0x04
    s32 sizeZ = 0;          // +0x08
    u32 objectMask = 0;     // +0x0c
    u32 types = 0;          // +0x10: the low byte counts
    s32 elementCount = 0;   // +0x14
    u8 gate = 0;            // +0x18: set in the cluster's flags
};

// A view's cluster object: the light clusters of the view's frustum, built by two compute passes
struct ViewFrustumCluster {
    u32 flags = 0;                                  // +0x000 (ViewFrustumClusterFlag)
    s32 maxX = 0;                                   // +0x004
    s32 maxY = 0;                                   // +0x008
    s32 maxZ = 0;                                   // +0x00c
    u32 sizeX = 0;                                  // +0x010
    u32 sizeY = 0;                                  // +0x014
    u32 sizeZ = 0;                                  // +0x018
    s32 indexVectorCount = 0;                       // +0x01c
    u32 objectMask = 0;                             // +0x020: which objects are added (EnvObject::GetClusterMask)
    u8 types = 0;                                   // +0x024
    u8 reserved025[3] = {};
    s32 elementCount = 0;                           // +0x028
    u8 reserved02c[8] = {};
    f32 nearLimit = 0.0f;                           // +0x034: the clusters' depth range
    f32 farLimit = 0.0f;                            // +0x038
    u32 flags3c = 0;                                // +0x03c: in the header
    u8 reserved040[4] = {};
    u32 depthMinMm = 0;                             // +0x044: the nearest and farthest object depth, in thousandths
    u32 depthMaxMm = 0;                             // +0x048
    u8 reserved04c[0x70 - 0x4c] = {};
    sead::Frustum frustum{};                        // +0x070 (the frame's, view_frustum_cluster_frame_begin's copy)
    u8 reserved2e0[0x390 - 0x2e0] = {};
    ViewFrustumClusterHeader header{};              // +0x390
    ShaderStorageBlock* pClusterData = nullptr;     // +0x420: storage slot 0 AglViewFrustumClusterDataSSBO (the output)
    ShaderStorageBlock* pBoundingData = nullptr;    // +0x428: slot 1 AglEnvObjBoundingDataSSBO
    UniformBlock headerBlock;                       // +0x430: uniform slot 0 AglViewFrustumClusterUBO
    ShaderStorageBlock indexBlock;                  // +0x4b8: slot 2 AglEnvObjIndexSSBO
    ShaderStorageBlock tempBlock;                   // +0x548: slot 3 AglTempSSBO (the list allocator)
    u32 counterCount = 0;                           // +0x5d8
    u32* pCounters = nullptr;                       // +0x5e0: by list type
    DepthBufferEx* pOcclusion = nullptr;            // +0x5e8: its current occlusion data is slot 4 AglOcclusionDepthData
    u8 reserved5f0[8] = {};
    s64 heapSize = 0;                               // +0x5f8: what the creation took of the heap

    /// The most objects of one list type
    static constexpr u32 kMaxObjects = 0x200;

    /// Adds an object to a list type when its sphere touches the frustum (always, when it has no position), and widens
    /// the depth range by it
    void AddObject(u32 type, u32 index, const nn::util::Float4& sphere, bool hasPosition);
    /// Clears the clusters' data in the block (view_frustum_cluster_data_clear)
    void ClearData(const ShaderStorageBlock& data) const;
    /// The frame's header and uniform block, from the objects added (ubo_view_small_block_write; only the engine's jobs
    /// call it, hr does not)
    GUEST_REPLACE(ubo_view_small_block_write) void WriteBlock();
    /// Its sizes, list counters and blocks, made with the view
    GUEST_REPLACE(view_frustum_cluster_init) void Create(const ViewFrustumClusterSetup& setup, sead::Heap* pHeap);

private:
    void CreateBlocks(sead::Heap* pHeap);
    // view_frustum_cluster_header_write (BuildViewFrustumClusterHeader is its computation)
    void UpdateHeader(bool anyLights);
};
static_assert(NN_OFFSETOF(ViewFrustumCluster, types) == 0x024);
static_assert(NN_OFFSETOF(ViewFrustumCluster, nearLimit) == 0x034);
static_assert(NN_OFFSETOF(ViewFrustumCluster, depthMinMm) == 0x044);
static_assert(NN_OFFSETOF(ViewFrustumCluster, pCounters) == 0x5e0);
static_assert(NN_OFFSETOF(ViewFrustumCluster, heapSize) == 0x5f8);
static_assert(NN_OFFSETOF(ViewFrustumCluster, frustum) == 0x070);
static_assert(NN_OFFSETOF(ViewFrustumCluster, header) == 0x390);
static_assert(NN_OFFSETOF(ViewFrustumCluster, pClusterData) == 0x420);
static_assert(NN_OFFSETOF(ViewFrustumCluster, headerBlock) == 0x430);
static_assert(NN_OFFSETOF(ViewFrustumCluster, indexBlock) == 0x4b8);
static_assert(NN_OFFSETOF(ViewFrustumCluster, tempBlock) == 0x548);
static_assert(NN_OFFSETOF(ViewFrustumCluster, pOcclusion) == 0x5e8);
static_assert(sizeof(ViewFrustumCluster) == 0x600);

// view_frustum_cluster_dispatch: the cluster's compute passes (the temp block's clear, then the clusters, with the
// occlusion data when the view has it)
void DispatchViewFrustumCluster(ViewFrustumCluster& cluster, JobHolder& holder);
/// The same recorded into the holder's command buffer
void DispatchViewFrustumCluster(ViewFrustumCluster& cluster, DrawHolder& holder);
// The engine's (view_frustum_cluster_frame_begin): when the gate is on, the frame's frustum (planes, near / far),
// counters cleared, the depth range and the env object index buffer flipped
void BeginViewFrustumClusterFrame(ViewFrustumCluster& cluster, const sead::Frustum& frustum);

}  // namespace agl
