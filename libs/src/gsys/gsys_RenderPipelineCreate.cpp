// Steps of a render pipeline's creation.
#include "agl/agl_CubeMap.h"
#include "agl/agl_ViewFrustumCluster.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_ViewCreate.h"
#include "sead/sead_Delegate1.h"

namespace gsys {

namespace {

constexpr s32 kAlignment = 8;
constexpr u32 kMemberAlignment = 0x10;
constexpr u32 kStorageAlignment = 0x40;
constexpr u8 kTypeWords = 0x14;
constexpr s32 kEnvObjectCopies = 2;

agl::ShaderStorageBlock* NewStorageBlock(u32 memberCount, sead::Heap* pHeap) {
    auto* pBlock = new (pHeap, kAlignment) agl::ShaderStorageBlock;
    // (the engine's block: its memory is the game's ubo_object_pool_alloc's, which calls the block's own virtual functions)
    pBlock->ConstructOfGame();
    pBlock->SetLayoutFlags(agl::UniformBlock::LayoutFlag_Std430);
    pBlock->SetAlignment(kStorageAlignment);
    pBlock->Declare(memberCount, pHeap);
    return pBlock;
}

// The words of an array's element
template <typename T>
constexpr u32 WordCount = sizeof(T) / sizeof(u32);

}  // namespace

void RenderPipeline::CreateEnvObjectBlocks(sead::Heap* pHeap) {
    if ((pOptions->envObjDataArrayEnable & 1) != 0) {
        const s32 capacity = pOptions->envObjDataNum;

        // The header with the first element, then the other elements
        pEnvObjectBlock = NewStorageBlock(2, pHeap);
        pEnvObjectBlock->AddMember(1, WordCount<EnvObjectElementBlock>, kTypeWords, kMemberAlignment);
        pEnvObjectBlock->AddMember(static_cast<u32>(capacity - 1), WordCount<EnvObjectElement>, kTypeWords, kMemberAlignment);
        pEnvObjectBlock->AllocateMemoryOfGame(pHeap, kEnvObjectCopies, 1);
        for (u32 copy = 0; copy < kEnvObjectCopies; ++copy) {
            pEnvObjectBlock->SetCurrentCopy(copy);
            auto* pHeader = reinterpret_cast<EnvObjectElementBlock*>(pEnvObjectBlock->GetMemberData(0));
            pHeader->count = 0;
            pHeader->unk04 = 0;
            pHeader->capacity = capacity;
            pEnvObjectBlock->FlushCurrentCopy();
        }

        pEnvObjectDataBlock = NewStorageBlock(1, pHeap);
        pEnvObjectDataBlock->AddMember(static_cast<u32>(capacity), WordCount<EnvObjectBounds>, kTypeWords, kMemberAlignment);
        pEnvObjectDataBlock->AllocateMemoryOfGame(pHeap, kEnvObjectCopies, 1);
        flags3b16 = flags3b16 | PipelineFlag3b16::EnvObjectBlocks;
    }
    flags3b16 = flags3b16 | PipelineFlag3b16::Queue5;
}

void RenderPipeline::CreateViews(const ViewHeaps& heaps) {
    ViewSetup setup;
    setup.envBlockCount = envBlockCount;
    setup.envUserDataSize = static_cast<u64>(static_cast<s64>(pOptions->envStructSize));
    setup.cluster.sizeX = pOptions->viewFrustumClusterSizeX;
    setup.cluster.sizeY = pOptions->viewFrustumClusterSizeY;
    setup.cluster.sizeZ = pOptions->viewFrustumClusterSizeZ;
    setup.cluster.types = static_cast<u32>(pOptions->viewFrustumClusterListTypeNum);
    setup.cluster.elementCount = pOptions->viewFrustumClusterNum;
    setup.cluster.gate = pOptions->viewFrustumCluster;
    setup.drawListCapacity = pOptions->modelUnitNum;

    for (s32 i = 0; i < viewCount; ++i) {
        const u32 slot = static_cast<u32>(i);
        const RenderPassConfigEntry& config = pPassConfig->GetEntry(slot);
        setup.occluderWidth = static_cast<s32>(config.depthBuffer.gridX);
        setup.occluderHeight = static_cast<s32>(config.depthBuffer.gridY);
        setup.cluster.objectMask = 1u << (slot & 31);

        RmViewRecord& view = pViews[i];
        view.Create(slot, setup, heaps);
        view.pObject518 = object38e0;
        if (setup.cluster.gate == 1) envObjects.clusters.pushBack(&view.smallBlock);
    }
    if ((pOptions->viewFrustumCluster & 1) != 0) CreateClusterData(heaps.pHeap);
}

void RenderPipeline::CreateClusterData(sead::Heap* pHeap) {
    constexpr u32 kVectorWords = 4;
    pClusterData = NewStorageBlock(1, pHeap);
    pClusterData->AddMember(static_cast<u32>(pViews[0].smallBlock.indexVectorCount), kVectorWords, kTypeWords, kMemberAlignment);
    pClusterData->AllocateMemoryOfGame(pHeap, 1, 1);

    for (s32 i = 0; i < viewCount; ++i) {
        pViews[i].pBlocks538[1] = pClusterData;
        pViews[i].smallBlock.pClusterData = pClusterData;
    }

    if (pProbes != nullptr && pOptions->viewFrustumCluster == 1 && (pOptions->viewFrustumClusterCubemap & 1) != 0) {
        pProbes->pClusterData = pClusterData;
        for (u32 i = 0; i < pProbes->clusterCount; ++i) pProbes->pClusters[i].pClusterData = pClusterData;
        for (u32 i = 0; i < pProbes->clusterCount; ++i) envObjects.clusters.pushBack(&pProbes->pClusters[i]);
    }
    pViews[0].smallBlock.ClearData(*pClusterData);
}

void RenderPipeline::CreateViewClaims(s32 count, sead::Heap* pHeap) {
    if (count <= 0) return;
    auto* pNew = new (pHeap, kAlignment, std::nothrow) ViewPhaseClaim[static_cast<usize>(count)];
    if (pNew == nullptr) return;
    claimLimit = static_cast<u32>(count);
    pClaims = pNew;
}

}  // namespace gsys
