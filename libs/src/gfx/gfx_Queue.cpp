#include "nn/gfx/gfx_Queue.h"

#include "engine/engine_System.h"
#include "vk_list_api.h"

namespace nn::gfx {

namespace {

static_assert(sizeof(Event) == sizeof(gpu_event));

gpu_queue* ToRenderer(NativeQueue* pQueue) { return reinterpret_cast<gpu_queue*>(pQueue); }

}  // namespace

void Sync::Wait() const {
    if (m_Fence != 0) gpu_fence_wait(m_Fence, ~0ull);
}

void Event::Signal(u32 value) { gpu_event_signal(reinterpret_cast<gpu_event*>(this), value); }
u32 Event::GetValue() const { return gpu_event_value(reinterpret_cast<const gpu_event*>(this)); }

Queue::Queue() : m_pNative(reinterpret_cast<NativeQueue*>(gpu_queue_create())) {}

void Queue::Submit(s32 count, NativeCommandList* const* ppLists) {
    for (s32 i = 0; i < count; ++i) {
        if (ppLists[i] == nullptr) engine::Fatal("gfx: a submission of no list");
    }
    gpu_queue_submit(ToRenderer(m_pNative), reinterpret_cast<void* const*>(ppLists), static_cast<u32>(count));
}

void Queue::Fence(Sync& sync) { sync.m_Fence = gpu_queue_fence(ToRenderer(m_pNative)); }
void Queue::Finish() { gpu_finish(); }

void Queue::Present(const NvnTextureObject* pTexture, const s32 (&crop)[4]) {
    gpu_queue_present(ToRenderer(m_pNative), reinterpret_cast<const nvn_tex*>(pTexture), crop);
}

}  // namespace nn::gfx
