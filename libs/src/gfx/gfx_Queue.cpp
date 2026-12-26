#include "nn/gfx/gfx_Queue.h"

#include "engine/engine_System.h"

namespace nn::gfx {

namespace {

void BeforeSubmission() {
    if (__builtin_expect(g_pBeforeSubmission != nullptr, 0)) g_pBeforeSubmission();
}

NativeQueue* CreateQueue() {
    BeforeSubmission();
    return vk::CreateQueue();
}

}  // namespace

void (*g_pBeforeSubmission)() = nullptr;

void Sync::Wait() const {
    BeforeSubmission();
    if (m_Fence != 0 && !vk::WaitFence(m_Fence, ~0ull)) engine::Fatal("gfx: a queue's work did not reach the GPU's end in an hour");
}

void Event::Signal(u32 value) {
    BeforeSubmission();
    vk::SetEvent(m_State, value);
}
u32 Event::GetValue() const { return vk::GetEventValue(m_State); }

Queue::Queue() : m_pNative(CreateQueue()) {}

void Queue::Submit(s32 count, NativeCommandList* const* ppLists) {
    BeforeSubmission();
    for (s32 i = 0; i < count; ++i) {
        if (ppLists[i] == nullptr) engine::Fatal("gfx: a submission of no list");
    }
    vk::Submit(m_pNative, count, ppLists);
}

void Queue::Fence(Sync& sync) {
    BeforeSubmission();
    sync.m_Fence = vk::GetFence(m_pNative);
}

void Queue::Finish() {
    BeforeSubmission();
    vk::Finish();
}

void Queue::Present(const vk::Texture* pTexture, const s32 (&crop)[4]) {
    BeforeSubmission();
    vk::Present(m_pNative, *pTexture, crop);
}

}  // namespace nn::gfx
