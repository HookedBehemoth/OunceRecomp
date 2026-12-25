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

constexpr u32 kEnvObjectBlockSize = 0x70;
constexpr u32 kEnvObjectDataBlockSize = 0x50;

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
    flags = flags | VfxViewQueuesFlag::Changed;
}

void VfxQueueSet::ClearUnused(const VfxDrawView& view) {
    const VfxManager* pManager = GetPipelineVfxManager();
    for (const VfxQueueMethod& method : kVfxQueueMethods) {
        const bool used = view.IsVfxEnabled() && pManager != nullptr &&
                          (pManager->methodEnable & method.methodMask) != 0 &&
                          ViewHasEmitters(*pManager, *view.pShadowHolder, method.methodMask);
        if (!used) (*ppViews)[view.viewSlot].Clear(method.kind);
    }
}

void RenderPipeline::SetupQueues() {
    for (s32 i = 0; i < viewCount; ++i) pVfxQueues->ClearUnused(pViews[i]);

    if (pEnvObjectBlock != nullptr && NN_UTIL_HAS_ANY(flags3b16, PipelineFlag3b16::EnvObjectBlocks)) {
        envObjects.pElements = reinterpret_cast<EnvObjectElementBlock*>(GetBlockData(*pEnvObjectBlock, kEnvObjectBlockSize));
        envObjects.pBounds = reinterpret_cast<EnvObjectBounds*>(GetBlockData(*pEnvObjectDataBlock, kEnvObjectDataBlockSize));
    } else {
        envObjects.pElements = nullptr;
        envObjects.pBounds = nullptr;
    }
    envObjects.BeginFrame();
}

}  // namespace gsys
