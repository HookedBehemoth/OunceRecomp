#pragma once

#include "nn/gfx/gfx_CommandList.h"
#include "nn/types.h"

// The queues the engine submits its lists to, and what orders the work: fences the CPU waits for, events that lists and
// the CPU set and lists wait for. The renderer's (libs/include/vk/vk_list_api.h)

namespace vk {
class Texture;
}  // namespace vk

namespace nn::gfx {

/// Called before each call of a queue, a sync, an event or a window that reaches the renderer or the host (a twin's child
/// refuses them: libs/src/ounce/ounce_Twin.cpp); null: nothing
extern void (*g_pBeforeSubmission)();

/// The renderer's queue
struct NativeQueue;

/// A point in a queue's work: what was submitted to it before (Queue::Fence)
class Sync {
public:
    /// Waits until the GPU is there; at once when no queue has set it
    void Wait() const;

private:
    friend class Queue;
    u64 m_Fence = 0;   // the renderer's; 0: none
};

/// A value that a list or the CPU sets and lists wait for (CommandBuffer::SignalEvent, WaitEvent), 0 when made. It
/// outlives the lists that name it
class alignas(8) Event {
public:
    /// Set by the CPU, in order with what is submitted
    void Signal(u32 value);
    u32 GetValue() const;

private:
    u32 m_Value = 0;
    u32 m_SetBy = 0;       // (the renderer's: who set it last, and where its work ends)
    u64 m_Timeline = 0;
};
static_assert(sizeof(Event) == 0x10);

/// Runs what is submitted to it in order. It lives until the process ends
class Queue {
public:
    Queue();
    Queue(const Queue&) = delete;
    Queue& operator=(const Queue&) = delete;

    void Submit(s32 count, NativeCommandList* const* ppLists);
    void Submit(const CommandListRef& list) {
        NativeCommandList* pList = list.Get();
        Submit(1, &pList);
    }
    /// The sync is what was submitted so far
    void Fence(Sync& sync);
    /// Waits until everything submitted to every queue is done and its reports are in memory
    void Finish();
    /// The texture to the screen once what was submitted before is done; crop: x, y, width, height
    void Present(const vk::Texture* pTexture, const s32 (&crop)[4]);

private:
    NativeQueue* m_pNative;
};

}  // namespace nn::gfx
