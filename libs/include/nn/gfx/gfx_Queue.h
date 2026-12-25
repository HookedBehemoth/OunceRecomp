#pragma once

#include "nn/gfx/gfx_CommandList.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/types.h"

namespace nn::gfx {

class Sync {
public:
    explicit Sync(const NvnSyncObject* pNative = nullptr) : m_pNative(pNative) {}

    const NvnSyncObject* GetNative() const { return m_pNative; }
    void SetNative(const NvnSyncObject* pNative) { m_pNative = pNative; }

    u32 Wait(u64 timeout) const { return GetResourceBackend().SyncWait(m_pNative, timeout); }
    static u32 Wait(const NvnSyncObject* pNativeSync, u64 timeout) { return GetResourceBackend().SyncWait(pNativeSync, timeout); }

private:
    const NvnSyncObject* m_pNative = nullptr;
};

class Queue {
public:
    explicit Queue(NvnQueueObject* pNative = nullptr) : m_pNative(pNative) {}

    NvnQueueObject* GetNative() const { return m_pNative; }
    void SetNative(NvnQueueObject* pNative) { m_pNative = pNative; }

    void SubmitCommands(s32 count, NativeCommandList* const* ppLists) const {
        GetResourceBackend().QueueSubmitCommands(m_pNative, count, ppLists);
    }
    void Flush() const { GetResourceBackend().QueueFlush(m_pNative); }
    void Finish() const { GetResourceBackend().QueueFinish(m_pNative); }
    void FenceSync(NvnSyncObject* pNativeSync, u32 condition, u32 flags) const {
        GetResourceBackend().QueueFenceSync(m_pNative, pNativeSync, condition, flags);
    }

    static void SubmitCommands(NvnQueueObject* pNativeQueue, const CommandListRef& list) {
        NativeCommandList* pList = list.Get();
        GetResourceBackend().QueueSubmitCommands(pNativeQueue, 1, &pList);
    }
    static void Flush(NvnQueueObject* pNativeQueue) { GetResourceBackend().QueueFlush(pNativeQueue); }
    static void Finish(NvnQueueObject* pNativeQueue) { GetResourceBackend().QueueFinish(pNativeQueue); }
    static void FenceSync(NvnQueueObject* pNativeQueue, NvnSyncObject* pNativeSync, u32 condition, u32 flags) {
        GetResourceBackend().QueueFenceSync(pNativeQueue, pNativeSync, condition, flags);
    }

private:
    NvnQueueObject* m_pNative = nullptr;
};

}  // namespace nn::gfx
