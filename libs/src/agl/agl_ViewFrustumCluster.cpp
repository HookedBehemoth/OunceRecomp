#include "agl/agl_ViewFrustumCluster.h"

#include <cmath>
#include <limits>

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Memory.h"

namespace agl {

namespace {

s32 TruncateFloatToS32(f32 s) {
    if (std::isnan(s)) return 0;
    if (s >= 2147483648.0f) return std::numeric_limits<s32>::max();
    if (s <= -2147483648.0f) return std::numeric_limits<s32>::min();
    return static_cast<s32>(s);
}

}  // namespace

s32 BuildViewFrustumClusterHeader(const ViewFrustumClusterParams& params,
                                  bool anyLights,
                                  ViewFrustumClusterHeader& header) {
    const f32 nearLimit = params.nearLimit;
    const f32 farLimit = params.farLimit;

    header.nearZ = params.nearZ;
    header.listDataSize = static_cast<u32>(params.types) << 1;
    header.nearClamped = nearLimit > params.nearZ ? nearLimit : params.nearZ;
    header.farZ = params.farZ;
    header.farClamped = farLimit < params.farZ ? farLimit : params.farZ;

    if ((params.flags & ViewFrustumClusterFlag::kFixedDepthRange) == 0u) {
        const f32 dmin = static_cast<f32>(params.depthMinMm) / 1000.0f;
        const f32 dmax = static_cast<f32>(params.depthMaxMm) / 1000.0f;
        header.nearClamped = nearLimit > dmin ? nearLimit : dmin;
        header.farClamped = farLimit < dmax ? farLimit : dmax;
    }

    header.flags3c = params.flags3c;

    s32 z = 1;
    if (!anyLights || (params.flags & ViewFrustumClusterFlag::kGridEnabled) == 0u) {
        header.sizeX = 1u;
        header.sizeY = 1u;
        header.invSizeY = 1.0f;
        header.invLogSliceRatio = 0.0f;
        header.negInvNear = 0.0f;
        header.sliceRatio = 1.0f;
        z = 1;
    } else {
        const s32 x = params.sizeX;
        const s32 y = params.sizeY;
        header.sizeX = static_cast<u32>(x);
        header.sizeY = static_cast<u32>(y);

        const f32 t2 = params.tanHalfFovy + params.tanHalfFovy;
        const f32 invY = 1.0f / static_cast<f32>(y);
        header.invSizeY = invY;

        const f32 invLog = 1.0f / nn::util::Log(std::fma(t2, invY, 1.0f));
        header.invLogSliceRatio = invLog;

        const f32 negInvNear = -1.0f / header.nearClamped;
        header.negInvNear = negInvNear;

        const f32 sliceRatio = (t2 / static_cast<f32>(y)) + 1.0f;
        header.sliceRatio = sliceRatio;

        const f32 s = nn::util::Log(-(header.farClamped * negInvNear)) * invLog;
        const s32 maxZ = params.maxZ;
        if (!std::isfinite(s)) {
            z = maxZ < 1 ? maxZ : 1;
        } else if (std::fabs(s) > 2147483648.0f) {
            z = 1;
        } else {
            const s32 zi = TruncateFloatToS32(s);
            const s32 z1 = static_cast<s32>(static_cast<u32>(zi) + 1u);
            z = z1 >= maxZ ? maxZ : z1;
            if (zi < 0) z = 1;
        }

        if ((params.flags & ViewFrustumClusterFlag::kFixedDepthRange) == 0u) {
            const s32 z1 = static_cast<s32>(static_cast<u32>(z) + 1u);
            z = z1 >= maxZ ? maxZ : z1;
            header.farZ = header.nearClamped * nn::util::Pow(sliceRatio, static_cast<f32>(z));
        }
    }

    const u32 x = header.sizeX;
    const u32 y = header.sizeY;
    header.sizeZ = static_cast<u32>(z);
    header.listHead = 0u;
    const u32 xy = y * x;
    const u32 xyz = xy * static_cast<u32>(z);
    header.sizeXY = xy;
    header.clusterCount = xyz;
    header.listTypeMax = params.types;
    header.invSizeZ = 1.0f / static_cast<f32>(z);
    header.elementHead = (xyz * params.types) << 1;
    header.invProjX = 1.0f / params.projScaleX;
    header.invProjY = 1.0f / params.projScaleY;
    header.invSizeX = 1.0f / static_cast<f32>(static_cast<s32>(x));
    header.listStride = params.listStride;
    return z;
}

bool GatherViewFrustumClusterCounters(const u32* pCounters, s32 count, u32 envObjNumArray[16]) {
    bool any = false;
    for (s32 k = 0; k < count; ++k) {
        envObjNumArray[k < 16 ? k : 0] = pCounters[k];
        any = any || (pCounters[k] != 0u);
    }
    return any;
}

void WriteViewFrustumClusterUbo(const ViewFrustumClusterHeader& header,
                                const nn::util::MatrixRowMajor4x3f& viewMatrix,
                                const u32 envObjNumArray[16],
                                u8 types,
                                ViewFrustumClusterUbo& outUbo) {
    outUbo.header = header;
    outUbo.viewMatrix = viewMatrix;
    const u32 vec4Count = (static_cast<u32>(types) + 3u) >> 2;
    const u32 copyCount = (vec4Count < 4u ? vec4Count : 4u) * 4u;
    nn::util::CopyMemory(outUbo.envObjNumArray, envObjNumArray, copyCount * sizeof(u32));
}

ViewFrustumClusterDispatchPlan BuildViewFrustumClusterDispatchPlan(const ViewFrustumClusterDispatchInput& in) {
    ViewFrustumClusterDispatchPlan plan{};
    if ((in.flags & ViewFrustumClusterFlag::kGateMask) != ViewFrustumClusterFlag::kGateEnabled ||
        !in.hasClusterData || !in.hasBounding) {
        return plan;
    }
    plan.run = true;
    plan.emitBarrier = in.hasBarrier;
    plan.barrierBits = ViewFrustumClusterBarrierBits;
    plan.bindOcclusion = ((in.flags & ViewFrustumClusterFlag::kNoOcclusion) == 0u) && in.hasOcclusion;
    const u32 u = plan.bindOcclusion ? 1u : 0u;
    const u32 idx = in.variationCount <= u ? 0u : u;
    plan.clusterVariation = 1u + idx;
    plan.clearGroupsX = 1u;
    const u32 total = in.sizeY * in.sizeX * in.sizeZ + 0x5fu;
    plan.clusterGroupsX = total / 0x60u;
    return plan;
}

}  // namespace agl
