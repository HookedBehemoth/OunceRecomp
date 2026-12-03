#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_ViewFrustumCluster.h"
#include "nvn/nvn_Procs.h"

namespace agl {

void DispatchViewFrustumCluster(ViewFrustumCluster& cluster, DrawHolder& holder) {
    if ((cluster.flags & ViewFrustumClusterFlag::kGateMask) != ViewFrustumClusterFlag::kGateEnabled) return;
    if (cluster.pClusterData == nullptr || cluster.pBoundingData == nullptr) return;
    enum Storage : u32 { Storage_Data, Storage_Bounding, Storage_Index, Storage_Temp, Storage_Occlusion };
    constexpr u32 kGroupSize = 0x60;
    const nvn::Procs& procs = nvn::GetProcs();
    const auto bindStorage = [&](const ShaderProgram& program, Storage slot, const UniformBlock& block) {
        record::ResolveProgram(program.state.lock, program);
        record::BindBlock(holder, block, program.GetStorageBlockLocation(slot), 0);
    };

    // The temp block's clear
    const ShaderProgramVariations& variations = *record::GetSystemProgram(SystemShaderProgram::kViewFrustumCluster).pVariations;
    const ShaderProgram& clear = *variations.pDefault;
    record::BindProgram(holder, clear);
    bindStorage(clear, Storage_Temp, cluster.tempBlock);
    procs.CommandBufferDispatchCompute(holder.pCommands, 1, 1, 1);
    if (cluster.tempBlock.IsGpuWritten()) procs.CommandBufferBarrier(holder.pCommands, ViewFrustumClusterBarrierBits);

    // The clusters: variation 1 with the occlusion data, else 0
    const ShaderStorageBlock* pOcclusion = nullptr;
    if (cluster.pOcclusion != nullptr) pOcclusion = &cluster.pOcclusion->occlusionData[cluster.pOcclusion->currentSlot];
    const bool hasOcclusion = (cluster.flags & ViewFrustumClusterFlag::kNoOcclusion) == 0 && pOcclusion != nullptr;
    const u32 variation = hasOcclusion ? 1u : 0u;
    const ShaderProgram& program = variations.pPrograms[variation < variations.count ? variation : 0u];
    record::BindProgram(holder, program);
    record::ResolveProgram(program.state.lock, program);
    record::BindBlock(holder, cluster.headerBlock, program.GetUniformBlockLocation(0), 0);
    bindStorage(program, Storage_Data, *cluster.pClusterData);
    bindStorage(program, Storage_Bounding, *cluster.pBoundingData);
    bindStorage(program, Storage_Index, cluster.indexBlock);
    bindStorage(program, Storage_Temp, cluster.tempBlock);
    if (hasOcclusion) bindStorage(program, Storage_Occlusion, *pOcclusion);
    const u32 count = cluster.sizeY * cluster.sizeX * cluster.sizeZ;
    procs.CommandBufferDispatchCompute(holder.pCommands, static_cast<s32>((count + kGroupSize - 1) / kGroupSize), 1, 1);

    ShaderStorageBlock::BarrierOption option;
    option.flags = ShaderStorageBlock::BarrierFlag_Shader;
    record::Barrier(holder, *cluster.pClusterData, option);
}

}  // namespace agl
