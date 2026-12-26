// Per-thread command pools by frame slot, and the per-thread upload command buffers (vk_cmd.h).
#include <chrono>
#include <algorithm>
#include <cstdio>
#include <memory>

#include "host/host_Log.h"
#include "vk_check.h"
#include "vk_cmd.h"
#include "vk_draw.h"
#include "vk_lists.h"

namespace vk {
namespace {

using clk = std::chrono::steady_clock;
constexpr int kSlots = 3, kUploads = 4;

struct UploadSlot {
    VkCommandBuffer cb = VK_NULL_HANDLE;
    Staging staging;      // (the open upload's)
    uint64_t value = 0;
};
/// An upload's command buffer that waits for a submission: used again by its thread once the GPU is done with it
struct LaterSlot {
    VkCommandBuffer cb = VK_NULL_HANDLE;
    std::atomic<uint64_t> sent{0};   // (its timeline value; UINT64_MAX: not sent yet)
};
struct Thread {
    // (its slots, at fixed addresses: kSlots of them in rotation, one more made whenever none can be reset because lists of
    // more than kSlots frames ago are still alive on all the others; index 0 = graphics, 1 = async compute)
    std::vector<std::unique_ptr<CmdSlot>> slots[2];
    CmdSlot* cur[2] = {nullptr, nullptr};   // (the slot of the frame it recorded in last)
    VkCommandPool upload_pool = VK_NULL_HANDLE;
    UploadSlot uploads[kUploads];
    std::vector<std::unique_ptr<LaterSlot>> later;
    int next = 0;
    UploadSlot* open = nullptr;
    int64_t aside[2] = {0, 0};   // (its part of st_aside_now)
    // (the most buffers one of its frames took, in this window of kWindow resets and in the one before: what its slots are
    // grown to at their reset, and what they are trimmed back to after a load's burst)
    size_t win_bufs[2] = {0, 0}, win_secs[2] = {0, 0}, prev_bufs[2] = {0, 0}, prev_secs[2] = {0, 0};
    uint32_t resets[2] = {0, 0};
};
thread_local Thread* self = nullptr;

std::atomic<int64_t> st_resets{0}, st_kept{0}, st_reset_waits{0}, st_reset_wait_ns{0}, st_buffers{0}, st_uploads{0},
    st_upload_bytes{0}, st_upload_waits{0}, st_threads{0}, st_slots{0}, st_aside{0};
// (a command pool has no byte size to ask the driver for: counts stand in for it. st_aside_now sums each thread's last take)
std::atomic<int64_t> st_aside_now{0}, st_primaries{0}, st_secondaries{0}, st_upload_bufs{0}, st_trims{0}, st_trimmed{0};

VkCommandPool make_pool(VkCommandPoolCreateFlags flags, uint32_t family) {
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pi.flags = flags;
    pi.queueFamilyIndex = family;
    VkCommandPool p = VK_NULL_HANDLE;
    if (vkCreateCommandPool(dev.device, &pi, nullptr, &p) != VK_SUCCESS) {
        logf("direct: vkCreateCommandPool failed");
        host::FlushLog();
        abort();
    }
    object_made(1, "a command pool");
    return p;
}
Thread& me() {
    if (!self) {
        self = new Thread;   // (kept for the process: a thread that records again finds its pools)
        self->upload_pool = make_pool(VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, dev.queue_family);
        st_threads.fetch_add(1, std::memory_order_relaxed);
    }
    return *self;
}
VkCommandBuffer alloc_buffer(VkCommandPool pool, VkCommandBufferLevel level = VK_COMMAND_BUFFER_LEVEL_PRIMARY) {
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = pool, ai.level = level, ai.commandBufferCount = 1;
    VkCommandBuffer cb = VK_NULL_HANDLE;
    if (vkAllocateCommandBuffers(dev.device, &ai, &cb) != VK_SUCCESS) {
        logf("direct: vkAllocateCommandBuffers failed");
        host::FlushLog();
        abort();
    }
    object_made(1, level == VK_COMMAND_BUFFER_LEVEL_PRIMARY ? "a command buffer" : "a secondary command buffer");
    st_buffers.fetch_add(1, std::memory_order_relaxed);
    (level == VK_COMMAND_BUFFER_LEVEL_PRIMARY ? st_primaries : st_secondaries).fetch_add(1, std::memory_order_relaxed);
    return cb;
}

// A slot's buffers follow its own thread's need: grown at its reset to the most buffers one frame of that thread took (this
// window of kWindow resets or the one before), and made in batches while recording past that. After a burst (an area loads:
// one thread's frame took hundreds of buffers), a slot holding more than twice that need is trimmed back to the need and a
// quarter more, its pool reset releasing the driver's memory: frames in steady play neither make nor free buffers. Grown to
// the most any frame of all threads took, every slot held a whole frame's buffers for ever (2,256 primaries and 7,024
// secondaries in 214 s of play, about 1.2 GB of the driver's memory).
constexpr uint32_t kWindow = 600;
// (the driver's memory a command buffer holds, estimated: the driver's unaccounted VRAM fell by 536 MB for 8,000 buffers
// fewer in options_menu and by 289 MB for 3,700 in kokiri_outdoor, RADV on an RX 6950 XT: about 70 KB each)
constexpr int64_t kBufferBytes = 70 << 10;
size_t round16(size_t n) { return (n + 15) & ~size_t(15); }
void grow(CmdSlot& s, std::vector<VkCommandBuffer>& v, size_t to, VkCommandBufferLevel level) {
    to = round16(to);
    while (v.size() < to) v.push_back(alloc_buffer(s.pool, level));
}
size_t keep_for(size_t need) { return round16(need + need / 4); }
bool over(const std::vector<VkCommandBuffer>& v, size_t need) { return v.size() > std::max<size_t>(2 * keep_for(need), 32); }
/// The buffers past the need and a quarter freed (the slot is idle: the GPU is past it); 1 if any were
bool trim(CmdSlot& s, std::vector<VkCommandBuffer>& v, size_t need, std::atomic<int64_t>& count) {
    const size_t keep = keep_for(need);
    if (!over(v, need)) return false;
    vkFreeCommandBuffers(dev.device, s.pool, (uint32_t)(v.size() - keep), v.data() + keep);
    st_trimmed.fetch_add((int64_t)(v.size() - keep), std::memory_order_relaxed);
    count.fetch_sub((int64_t)(v.size() - keep), std::memory_order_relaxed);
    st_buffers.fetch_sub((int64_t)(v.size() - keep), std::memory_order_relaxed);
    v.resize(keep);
    return true;
}
size_t batch(size_t have, size_t need) { return std::max<size_t>({16, have / 2, need > have ? need - have : 0}); }

}  // namespace

CmdSlot* cmd_slot_take(bool on_compute) {
    const int qi = on_compute ? 1 : 0;
    Thread& t = me();
    const uint64_t frame = present_count();
    if (!t.cur[qi] || t.cur[qi]->frame != frame) {
        if (t.cur[qi]) {   // (its last frame's use, into the window)
            t.win_bufs[qi] = std::max(t.win_bufs[qi], t.cur[qi]->used), t.win_secs[qi] = std::max(t.win_secs[qi], t.cur[qi]->secs_used);
            if (++t.resets[qi] % kWindow == 0) t.prev_bufs[qi] = t.win_bufs[qi], t.prev_secs[qi] = t.win_secs[qi], t.win_bufs[qi] = t.win_secs[qi] = 0;
        }
        CmdSlot* s = nullptr;
        size_t aside = 0;
        for (auto& c : t.slots[qi]) {
            if (c->frame != UINT64_MAX && c->frame + kSlots > frame) continue;
            if (c->live.load(std::memory_order_acquire) > 0) {
                aside++;
                continue;
            }
            if (!s || (c->frame != UINT64_MAX && (s->frame == UINT64_MAX || c->frame > s->frame))) s = c.get();
        }
        if (aside) st_kept.fetch_add((int64_t)aside, std::memory_order_relaxed);
        if ((int64_t)aside != t.aside[qi]) st_aside_now.fetch_add((int64_t)aside - t.aside[qi], std::memory_order_relaxed), t.aside[qi] = (int64_t)aside;
        if (!s) {
            t.slots[qi].push_back(std::make_unique<CmdSlot>());
            s = t.slots[qi].back().get();
            s->on_compute = (qi == 1);
            s->pool = make_pool(0, qi == 1 ? dev.compute_family : dev.queue_family);
            st_slots.fetch_add(1, std::memory_order_relaxed);
            if (t.slots[qi].size() > kSlots) st_aside.fetch_add(1, std::memory_order_relaxed);
        } else if (s->frame != UINT64_MAX) {
            const uint64_t v = s->value.load(std::memory_order_acquire);
            if (v && sync_completed(s->on_compute) < v) {
                const auto t0 = clk::now();
                sync_wait_value(v, UINT64_MAX, s->on_compute);
                st_reset_waits.fetch_add(1, std::memory_order_relaxed);
                st_reset_wait_ns.fetch_add(std::chrono::duration_cast<std::chrono::nanoseconds>(clk::now() - t0).count(),
                                           std::memory_order_relaxed);
            }
            const size_t need_bufs = std::max(t.win_bufs[qi], t.prev_bufs[qi]), need_secs = std::max(t.win_secs[qi], t.prev_secs[qi]);
            // (trimmed only once a whole window has been seen, so the need is a window's, not a burst's start)
            const bool trimmed = t.resets[qi] >= kWindow &&
                                 (trim(*s, s->bufs, need_bufs, st_primaries) | trim(*s, s->secs, need_secs, st_secondaries));
            vkResetCommandPool(dev.device, s->pool, trimmed ? VK_COMMAND_POOL_RESET_RELEASE_RESOURCES_BIT : 0);
            if (trimmed) st_trims.fetch_add(1, std::memory_order_relaxed);
            arena_reset(s->arena);
            query_slot_reset(s->q);
            s->task = nullptr;
            s->used = 0, s->secs_used = 0;
            st_resets.fetch_add(1, std::memory_order_relaxed);
            if (!s->bufs.empty()) grow(*s, s->bufs, need_bufs, VK_COMMAND_BUFFER_LEVEL_PRIMARY);
            if (!s->secs.empty()) grow(*s, s->secs, need_secs, VK_COMMAND_BUFFER_LEVEL_SECONDARY);
        }
        s->frame = frame;
        t.cur[qi] = s;
    }
    t.cur[qi]->live.fetch_add(1, std::memory_order_acq_rel);
    return t.cur[qi];
}

CmdCounts cmd_counts() { return {st_primaries.load(std::memory_order_relaxed), st_secondaries.load(std::memory_order_relaxed)}; }

VkCommandBuffer cmd_buffer(CmdSlot* s) {
    if (s->used == s->bufs.size()) {
        // (a slot's buffers made in batches: 16 at its first use, then as many again. One at a time, a thread's peak (the job
        // system hands it a few more lists in some frame) grew over minutes of play)
        const size_t more = batch(s->bufs.size(), 0);
        for (size_t i = 0; i < more; i++) s->bufs.push_back(alloc_buffer(s->pool));
    }
    VkCommandBuffer cb = s->bufs[s->used++];
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT;
    vkBeginCommandBuffer(cb, &bi);
    return cb;
}

VkCommandBuffer cmd_secondary(CmdSlot* s, const PassFormats& f, VkRenderingFlags flags) {
    if (s->secs_used == s->secs.size()) {
        const size_t more = batch(s->secs.size(), 0);
        for (size_t i = 0; i < more; i++) s->secs.push_back(alloc_buffer(s->pool, VK_COMMAND_BUFFER_LEVEL_SECONDARY));
    }
    VkCommandBuffer cb = s->secs[s->secs_used++];
    VkCommandBufferInheritanceRenderingInfo ri{VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_RENDERING_INFO};
    ri.flags = flags;
    ri.colorAttachmentCount = f.n;
    ri.pColorAttachmentFormats = f.color;
    ri.depthAttachmentFormat = f.depth;
    ri.stencilAttachmentFormat = f.stencil;
    ri.rasterizationSamples = f.samples;
    VkCommandBufferInheritanceInfo ii{VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO};
    ii.pNext = &ri;
    ii.occlusionQueryEnable = VK_TRUE;   // (a job may run inside its caller's occlusion query)
    ii.queryFlags = VK_QUERY_CONTROL_PRECISE_BIT;
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT | VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT;
    bi.pInheritanceInfo = &ii;
    vkBeginCommandBuffer(cb, &bi);
    return cb;
}

VkCommandBuffer cmd_secondary_plain(CmdSlot* s) {
    if (s->secs_used == s->secs.size()) {
        const size_t more = batch(s->secs.size(), 0);
        for (size_t i = 0; i < more; i++) s->secs.push_back(alloc_buffer(s->pool, VK_COMMAND_BUFFER_LEVEL_SECONDARY));
    }
    VkCommandBuffer cb = s->secs[s->secs_used++];
    VkCommandBufferInheritanceInfo ii{VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO};
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT;
    bi.pInheritanceInfo = &ii;
    vkBeginCommandBuffer(cb, &bi);
    return cb;
}

void cmd_slot_drop(CmdSlot* s) { s->live.fetch_sub(1, std::memory_order_acq_rel); }

void cmd_slot_sent(CmdSlot* s, uint64_t v) {
    for (uint64_t m = s->value.load(std::memory_order_relaxed); v > m && !s->value.compare_exchange_weak(m, v);) {}
}

namespace {
void begin_upload(VkCommandBuffer cb, uint64_t bytes) {
    vkResetCommandBuffer(cb, 0);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cb, &bi);
    st_upload_bytes.fetch_add((int64_t)bytes, std::memory_order_relaxed);
}
/// Ended with a barrier that makes its writes visible to all later work on the queue
void end_upload(VkCommandBuffer cb, const Staging& staging) {
    VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    d.memoryBarrierCount = 1;
    d.pMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cb, &d);
    vkEndCommandBuffer(cb);
    if (staging.block) staging_written(staging);
}
std::atomic<uint64_t> newest_upload{0};
void note_upload(uint64_t value) {
    st_uploads.fetch_add(1, std::memory_order_relaxed);
    for (uint64_t m = newest_upload.load(std::memory_order_relaxed); value > m && !newest_upload.compare_exchange_weak(m, value);) {}
}
}  // namespace

Upload upload_begin(uint64_t bytes) {
    Thread& t = me();
    UploadSlot& u = t.uploads[t.next];
    t.next = (t.next + 1) % kUploads;
    if (u.value && sync_completed() < u.value) {
        st_upload_waits.fetch_add(1, std::memory_order_relaxed);
        sync_wait_value(u.value, UINT64_MAX);
    }
    if (!u.cb) u.cb = alloc_buffer(t.upload_pool), st_upload_bufs.fetch_add(1, std::memory_order_relaxed);
    u.staging = bytes ? staging_take(bytes) : Staging{};
    begin_upload(u.cb, bytes);
    t.open = &u;
    return {u.cb, u.staging};
}

uint64_t upload_value() { return newest_upload.load(std::memory_order_acquire); }

uint64_t upload_end(Upload& u) {
    UploadSlot* s = self ? self->open : nullptr;
    if (!s || s->cb != u.cb) return 0;
    self->open = nullptr;
    end_upload(u.cb, s->staging);
    s->value = sync_send(0, &u.cb, 1);
    if (s->staging.block) staging_sent(s->staging, s->value);
    note_upload(s->value);
    return s->value;
}

Upload upload_begin_later(uint64_t bytes) {
    Thread& t = me();
    const uint64_t done = sync_completed();
    LaterSlot* slot = nullptr;
    for (const auto& s : t.later)
        if (s->sent.load(std::memory_order_acquire) <= done) slot = s.get();
    if (!slot) {
        slot = t.later.emplace_back(std::make_unique<LaterSlot>()).get();
        slot->cb = alloc_buffer(t.upload_pool), st_upload_bufs.fetch_add(1, std::memory_order_relaxed);
    }
    slot->sent.store(UINT64_MAX, std::memory_order_relaxed);
    begin_upload(slot->cb, bytes);
    return {slot->cb, staging_take(bytes), &slot->sent};
}
void upload_end_later(Upload& u) { end_upload(u.cb, u.staging); }
void upload_sent(const Upload& u, uint64_t value) {
    staging_sent(u.staging, value);
    note_upload(value);
    u.sent->store(value, std::memory_order_release);
}

}  // namespace vk
