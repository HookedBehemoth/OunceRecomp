// The queues that nn::gfx::Queue submits to, the points in their work that the CPU waits for, and the events (libs/src/vk/vk_sync.cpp).
// What is submitted to one queue runs in its order; what is on two, only as events order it. Any thread, each call
#pragma once

#include "nn/gfx/gfx_CommandList.h"
#include "nn/types.h"

namespace nn::gfx {
struct NativeQueue;
}  // namespace nn::gfx

namespace vk {

class Texture;
using nn::gfx::NativeQueue;

/// It lives until the process ends
NativeQueue* CreateQueue();
/// In the lists' order; the queue holds them until they have run
void Submit(NativeQueue* pQueue, s32 count, nn::gfx::NativeCommandList* const* ppLists);
/// The texture to the screen, in the queue's order (the crop: x, y, width, height; a width of 0: whole)
void Present(NativeQueue* pQueue, const Texture& texture, const s32 (&crop)[4]);

/// Everything submitted to the queue so far: never 0
u64 GetFence(NativeQueue* pQueue);
/// Until the GPU is there and its reports are in memory; false: it was not within the time
bool WaitFence(u64 fence, u64 timeoutNs);
/// Everything submitted so far to every queue, done and its reports in memory
void Finish();
/// The same in two steps: noted now, and waited for later without what is submitted in between
void MarkWork();
void WaitMarkedWork();

/// Who set an event last
enum class EventSetter : u32 {
    None,
    Cpu,
    Graphics,
    Compute,
};
/// An event, in the engine's object: 0 when made. It outlives the lists that name it (gpu_cmd_api.h's SignalEvent, WaitEvent)
struct EventState {
    u32 value = 0;
    EventSetter setter = EventSetter::None;
    u64 timeline = 0;   ///< (Graphics, Compute) that queue's timeline value where the setter's work ends
};
static_assert(sizeof(EventState) == 0x10);

/// By the CPU, in order with what is submitted
void SetEvent(EventState& event, u32 value);
u32 GetEventValue(const EventState& event);

}  // namespace vk
