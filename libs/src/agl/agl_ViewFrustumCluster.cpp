#include "agl/agl_ViewFrustumCluster.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_Draw.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_OcclusionDepth.h"
#include "nn/util/util_Math.h"

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Memory.h"

namespace agl {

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

        const f32 invLog = 1.0f / nn::util::Log(t2 * invY + 1.0f);
        header.invLogSliceRatio = invLog;

        const f32 negInvNear = -1.0f / header.nearClamped;
        header.negInvNear = negInvNear;

        const f32 sliceRatio = (t2 / static_cast<f32>(y)) + 1.0f;
        header.sliceRatio = sliceRatio;

        const f32 s = nn::util::Log(-(header.farClamped * negInvNear)) * invLog;
        const s32 maxZ = params.maxZ;
        if (!nn::util::math::isfinite(s)) {
            z = nn::util::Min(maxZ, 1);
        } else if (s <= -1.0f || s > 2147483647.0f) {
            z = 1;
        } else {
            z = nn::util::Min(static_cast<s32>(s) + 1, maxZ);
        }

        if ((params.flags & ViewFrustumClusterFlag::kFixedDepthRange) == 0u) {
            z = nn::util::Min(z + 1, maxZ);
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

void DispatchViewFrustumCluster(ViewFrustumCluster& cluster, JobHolder& holder) {
    if ((cluster.flags & ViewFrustumClusterFlag::kGateMask) != ViewFrustumClusterFlag::kGateEnabled) return;
    if (cluster.pClusterData == nullptr || cluster.pBoundingData == nullptr) return;

    // The temp block's clear
    const ShaderProgram& clearProgram =
        *record::GetSystemProgram(SystemShaderProgram::ViewFrustumCluster).pVariations->pDefault;
    clearProgram.Activate(holder);
    cluster.tempBlock.Bind(holder, clearProgram.GetStorageBlockLocation(3), 0);
    holder.commandBuffer.Dispatch(1, 1, 1);
    if (cluster.tempBlock.IsGpuWritten()) holder.commandBuffer.Barrier(ViewFrustumClusterBarrierBits);

    // The clusters: variation 1 with the occlusion data, else 0
    const ShaderStorageBlock* pOcclusionData = nullptr;
    if (cluster.pOcclusion != nullptr) {
        pOcclusionData = &cluster.pOcclusion->occlusionData[cluster.pOcclusion->currentSlot];
    }
    const bool occlusion = (cluster.flags & ViewFrustumClusterFlag::kNoOcclusion) == 0 && pOcclusionData != nullptr;
    const ShaderProgramVariations& variations = *clearProgram.pVariations;
    const u32 variation = occlusion ? 1u : 0u;
    const ShaderProgram& program = variations.pPrograms[variations.count <= variation ? 0u : variation];
    program.Activate(holder);
    cluster.headerBlock.Bind(holder, program.GetUniformBlockLocation(0), 0);
    cluster.pClusterData->Bind(holder, program.GetStorageBlockLocation(0), 0);
    cluster.pBoundingData->Bind(holder, program.GetStorageBlockLocation(1), 0);
    cluster.indexBlock.Bind(holder, program.GetStorageBlockLocation(2), 0);
    cluster.tempBlock.Bind(holder, program.GetStorageBlockLocation(3), 0);
    if (occlusion) pOcclusionData->Bind(holder, program.GetStorageBlockLocation(4), 0);
    const u32 clusterCount = cluster.sizeY * cluster.sizeX * cluster.sizeZ;
    holder.commandBuffer.Dispatch(static_cast<s32>((clusterCount + 0x5fu) / 0x60u), 1, 1);

    ShaderStorageBlock::BarrierOption option;
    option.flags = ShaderStorageBlock::BarrierFlag_Shader;
    cluster.pClusterData->Barrier(holder, option);
}

}  // namespace agl
