// The render pipeline's queue setup: what it resets before the frame's queues are built.
#include "gsys/gsys_RenderPipelineSetup.h"

#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

namespace {

/// A draw method with a vfx queue of its own: the method's bit and the queue's kind
struct VfxQueueMethod {
    u32 methodMask;
    u16 kind;
};
constexpr VfxQueueMethod kVfxQueueMethods[] = {{1u << 0, 0}, {1u << 1, 1}, {1u << 2, 2}, {1u << 8, 3}, {1u << 23, 4}, {1u << 19, 7}};

constexpr u32 kModelBlockSize = 0x70;
constexpr u32 kModelDataBlockSize = 0x50;

u8* GetBlockData(const agl::ShaderStorageBlock& block, u32 size) {
    PrepareStorageBlockWrite(block, size);
    return block.GetCpuAddress() + block.GetLayout()->pMembers[0].offset;
}

}  // namespace

void VfxViewQueues::Clear(u16 kind) {
    for (VfxQueueTable& table : tables) {
        for (u32 i = 0; i < table.count; ++i) {
            VfxQueueRecord& record = *table.ppRecords[i];
            if (record.pOwner->kind == kind) {
                record.count = 0;
                break;
            }
        }
    }
    flags |= Flag_Changed;
}

void VfxQueueSet::ClearUnused(const VfxDrawView& view) {
    const VfxManager* pManager = GetPipelineVfxManager();
    for (const VfxQueueMethod& method : kVfxQueueMethods) {
        const bool used = view.IsVfxEnabled() && pManager != nullptr &&
                          (pManager->methodEnable & method.methodMask) != 0 &&
                          ViewHasEmitters(*pManager, *view.pGroups, method.methodMask);
        if (!used) (*ppViews)[view.index].Clear(method.kind);
    }
}

void PipelineModelList::ListActiveModels() {
    activeCount = 0;
    for (s32 i = 0; i < modelCount; ++i) {
        PipelineModel* pModel = ppModels[i];
        if (pModel->isActive != 1 || activeCount >= activeCapacity) continue;
        ppActive[activeCount] = pModel;
        activeCount += 1;
    }
}

void PipelineModelList::ResolveNames() {
    nn::os::LockMutex(&nameMutex);
    for (PipelineNameNode* pNode = names.pNext; pNode != &names; pNode = pNode->pNext) {
        reinterpret_cast<PipelineNameRef*>(reinterpret_cast<u8*>(pNode) - nodeOffset)->Resolve();
    }
    nameFlags &= static_cast<u16>(~Names_Waiting);
    nn::os::UnlockMutex(&nameMutex);
}

void PipelineModelList::BeginFrame() {
    if ((requests & Request_Frame) != 0) {
        requests &= static_cast<u8>(~Request_Frame);
        state |= State_Requested;
    } else {
        state &= ~State_Requested;
    }
    if ((state & State_ListChanged) != 0) {
        ListActiveModels();
        state &= ~State_ListChanged;
    }
    unk2c0 = 0;
    unk2b8 = 0;
    unk2b4 = 0;
    unk2bc = 0;
    if (pBlockCount != nullptr && (state & State_KeepCount) == 0) *pBlockCount = 0;
    if ((nameFlags & Names_Waiting) != 0) ResolveNames();
}

void RenderPipeline::SetupQueues() {
    for (s32 i = 0; i < viewCount; ++i) pVfxQueues->ClearUnused(reinterpret_cast<const VfxDrawView&>(pViews[i]));

    if (pModelBlock != nullptr && (flags3b16 & Flag3b16_ModelBlocks) != 0) {
        models.pBlockCount = reinterpret_cast<u32*>(GetBlockData(*pModelBlock, kModelBlockSize));
        models.pBlockData = GetBlockData(*pModelDataBlock, kModelDataBlockSize);
    } else {
        models.pBlockCount = nullptr;
        models.pBlockData = nullptr;
    }
    models.BeginFrame();
}

}  // namespace gsys
