// Command buffers: each recording thread has a command pool per frame slot
// (three in rotation), its buffers kept and handed out again after the slot's reset. A slot is reset as a whole when its
// thread first records in a new frame and takes it: one last recorded in three frames ago or more, once the GPU is past
// the last submission that held one of its buffers and no list holding one is alive. A list alive past that (one kept
// for more than three frames, as in a pause) sets its slot aside untouched until the list is gone; the thread gets one
// slot more when it then has none to reset (counted). Each thread also has a few command buffers in turn for the CPU's
// texel writes and image initialization, sent at once on the one queue with their own timeline value.
#pragma once

#include <atomic>
#include <cstdint>
#include <vector>

#include "vk_internal.h"
#include "vk_arena.h"
#include "vk_staging.h"

namespace vk {

struct QSlot;   // (vk_query.cpp)
struct TaskPool;   // (vk_task.cpp)
void query_slot_reset(QSlot* q);
struct CmdSlot {
    VkCommandPool pool = VK_NULL_HANDLE;
    bool on_compute = false;          // (allocated from dev.compute_family for async compute)
    std::vector<VkCommandBuffer> bufs, secs;   // (the recording thread's alone)
    size_t used = 0, secs_used = 0;
    std::atomic<uint64_t> frame{UINT64_MAX};   // (written by its thread; a task pool asks from another)
    std::atomic<uint64_t> value{0};   // (the newest submission that held one of its buffers)
    std::atomic<int32_t> live{0};     // (lists alive holding its buffers)
    Arena* arena = nullptr;   // (its frame arena, reset with it)
    QSlot* q = nullptr;       // (its query pools and report records, reset with it)
    TaskPool* task = nullptr; // (its frame's, once it has an indirect task+mesh draw)
};

/// This thread's slot for the frame now (reset first when this is its first use in a new frame), with one list more
/// holding it
CmdSlot* cmd_slot_take(bool on_compute = false);
/// A primary command buffer of the slot, begun (SIMULTANEOUS_USE: a list may be called twice in a submission)
VkCommandBuffer cmd_buffer(CmdSlot* s);
/// A secondary command buffer of the slot, begun to continue a dynamic rendering of those formats
struct PassFormats;
VkCommandBuffer cmd_secondary(CmdSlot* s, const PassFormats& f, VkRenderingFlags flags);
/// A secondary command buffer of the slot, begun outside any rendering (a job's task step)
VkCommandBuffer cmd_secondary_plain(CmdSlot* s);
struct CmdCounts {
    int64_t primaries, secondaries;
};
/// Those of all the slots
CmdCounts cmd_counts();
/// A list holding the slot's buffers is gone
void cmd_slot_drop(CmdSlot* s);
/// A submission holding the slot's buffers was sent with timeline value v
void cmd_slot_sent(CmdSlot* s, uint64_t v);

struct Upload {
    VkCommandBuffer cb = VK_NULL_HANDLE;
    Staging staging;   // (none for 0 bytes)
    std::atomic<uint64_t>* sent = nullptr;   // (upload_begin_later's: the value it is sent with)
};
/// This thread's next upload: a begun command buffer and room for bytes (0: none)
Upload upload_begin(uint64_t bytes);
/// Ends it with a barrier that makes its writes visible to all later work on the queue, and sends it: its timeline value
uint64_t upload_end(Upload& u);
/// An upload that a later submission takes along (vk_fill.h): begun, ended with the same barrier, and sent with the value
Upload upload_begin_later(uint64_t bytes);
void upload_end_later(Upload& u);
void upload_sent(const Upload& u, uint64_t value);
/// The newest upload's timeline value (any thread's): a submission after it waits for it 
uint64_t upload_value();

}  // namespace vk
