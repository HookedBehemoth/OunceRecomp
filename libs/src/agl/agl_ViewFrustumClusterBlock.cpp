// The frame's header of a view's light clusters and its uniform block.
#include "agl/agl_ViewFrustumCluster.h"

namespace agl {

namespace {

constexpr s32 kMemberHeader = 0;
constexpr s32 kMemberView = 1;
constexpr s32 kMemberCounters = 2;
constexpr s32 kCountersPerVector = 4;
constexpr s32 kCounterVectors = 4;

}  // namespace

void ViewFrustumCluster::UpdateHeader(bool anyLights) {
    ViewFrustumClusterParams params;
    params.flags = flags;
    params.maxZ = maxZ;
    params.sizeX = static_cast<s32>(sizeX);
    params.sizeY = static_cast<s32>(sizeY);
    params.types = types;
    params.listStride = static_cast<u32>(elementCount);
    params.nearLimit = nearLimit;
    params.farLimit = farLimit;
    params.flags3c = flags3c;
    params.depthMinMm = depthMinMm;
    params.depthMaxMm = depthMaxMm;
    params.projScaleX = frustum.projection.m[0][0];
    params.projScaleY = frustum.projection.m[1][1];
    params.nearZ = frustum.nearZ;
    params.farZ = frustum.farZ;
    params.tanHalfFovy = frustum.tanHalfFovy;
    sizeZ = static_cast<u32>(BuildViewFrustumClusterHeader(params, anyLights, header));
}

void ViewFrustumCluster::BeginFrame(const sead::Frustum& viewFrustum) {
    if ((flags & ViewFrustumClusterFlag::kGateMask) != ViewFrustumClusterFlag::kGateEnabled) return;
    flags &= ~ViewFrustumClusterFlag::kGridEnabled;
    if (NN_UTIL_HAS_ANY(viewFrustum.flags, sead::FrustumFlag::Perspective)) flags |= ViewFrustumClusterFlag::kGridEnabled;
    if ((flags & ViewFrustumClusterFlag::kKeepsFrustum) == 0) {
        const u64 vtable = frustum.engineVtable;
        frustum = viewFrustum;
        frustum.engineVtable = vtable;
    }
    for (u32 i = 0; i < counterCount; ++i) pCounters[i] = 0;
    depthMinMm = 0xffffffffu;
    depthMaxMm = 0;
    indexBlock.FlipCopy();
    flags |= ViewFrustumClusterFlag::kFrameBegun;
}

void ViewFrustumCluster::WriteBlock() {
    if ((flags & ViewFrustumClusterFlag::kGateMask) != ViewFrustumClusterFlag::kGateEnabled) return;
    flags &= ~ViewFrustumClusterFlag::kFrameMask;
    headerBlock.FlipCopy();

    nn::util::Float4 counters[kCounterVectors] = {};
    const bool anyLights = GatherViewFrustumClusterCounters(pCounters, static_cast<s32>(counterCount),
                                                            reinterpret_cast<u32*>(counters));
    UpdateHeader(anyLights);

    *reinterpret_cast<ViewFrustumClusterHeader*>(headerBlock.GetMemberData(kMemberHeader)) = header;
    headerBlock.WriteMemberVectors(kMemberView, reinterpret_cast<const nn::util::Float4*>(&frustum.view), 3);
    headerBlock.WriteMemberVectors(kMemberCounters, counters, (types + kCountersPerVector - 1) / kCountersPerVector);
}

}  // namespace agl
