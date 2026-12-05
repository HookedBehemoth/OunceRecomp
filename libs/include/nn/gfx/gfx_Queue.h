#pragma once

#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/types.h"

namespace nn::gfx {

class Sync {
public:
    explicit Sync(const void* pNative = nullptr) : m_pNative(pNative) {}

    const void* GetNative() const { return m_pNative; }
    void SetNative(const void* pNative) { m_pNative = pNative; }

    u32 Wait(u64 timeout) const { return GetResourceBackend().SyncWait(m_pNative, timeout); }
    static u32 Wait(const void* pNativeSync, u64 timeout) { return GetResourceBackend().SyncWait(pNativeSync, timeout); }

private:
    const void* m_pNative = nullptr;
};

class Queue {
public:
    explicit Queue(void* pNative = nullptr) : m_pNative(pNative) {}

    void* GetNative() const { return m_pNative; }
    void SetNative(void* pNative) { m_pNative = pNative; }

    void SubmitCommands(s32 count, const u64* pHandles) const {
        GetResourceBackend().QueueSubmitCommands(m_pNative, count, pHandles);
    }
    void Flush() const { GetResourceBackend().QueueFlush(m_pNative); }
    void Finish() const { GetResourceBackend().QueueFinish(m_pNative); }
    void FenceSync(void* pNativeSync, u32 condition, u32 flags) const {
        GetResourceBackend().QueueFenceSync(m_pNative, pNativeSync, condition, flags);
    }

    static void SubmitCommands(void* pNativeQueue, s32 count, const u64* pHandles) {
        GetResourceBackend().QueueSubmitCommands(pNativeQueue, count, pHandles);
    }
    static void Flush(void* pNativeQueue) { GetResourceBackend().QueueFlush(pNativeQueue); }
    static void Finish(void* pNativeQueue) { GetResourceBackend().QueueFinish(pNativeQueue); }
    static void FenceSync(void* pNativeQueue, void* pNativeSync, u32 condition, u32 flags) {
        GetResourceBackend().QueueFenceSync(pNativeQueue, pNativeSync, condition, flags);
    }

private:
    void* m_pNative = nullptr;
};

}  // namespace nn::gfx
