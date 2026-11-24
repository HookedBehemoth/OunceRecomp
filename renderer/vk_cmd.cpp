// Per-thread command pools by frame slot, and the per-thread upload ring (vk_cmd.h).
#include <chrono>
#include <algorithm>
#include <cstdio>
#include <memory>

#include "vk_check.h"
#include "vk_cmd.h"
#include "vk_draw.h"
#include "vk_lists.h"

namespace hsd {
namespace {

using clk = std::chrono::steady_clock;
constexpr int kSlots = 3, kUploads = 4;

struct UploadSlot {
    VkCommandBuffer cb = VK_NULL_HANDLE;
    VkBuffer staging = VK_NULL_HANDLE;
    Mem* mem = nullptr;
    uint8_t* map = nullptr;
    uint64_t cap = 0, value = 0;
};
struct Thread {
    // (its slots, at fixed addresses: kSlots of them in rotation, one more made whenever none can be reset because lists of
    // more than kSlots frames ago are still alive on all the others)
    std::vector<std::unique_ptr<CmdSlot>> slots;
    CmdSlot* cur = nullptr;   // (the slot of the frame it recorded in last)
    VkCommandPool upload_pool = VK_NULL_HANDLE;
    UploadSlot uploads[kUploads];
    int next = 0;
    UploadSlot* open = nullptr;
    int64_t aside = 0;   // (its part of st_aside_now)
    // (the most buffers one of its frames took, in this window of kWindow resets and in the one before: what its slots are
    // grown to at their reset, and what they are trimmed back to after a load's burst)
    size_t win_bufs = 0, win_secs = 0, prev_bufs = 0, prev_secs = 0;
    uint32_t resets = 0;
};
thread_local Thread* self = nullptr;

std::atomic<int64_t> st_resets{0}, st_kept{0}, st_reset_waits{0}, st_reset_wait_ns{0}, st_buffers{0}, st_uploads{0},
    st_upload_bytes{0}, st_upload_waits{0}, st_threads{0}, st_slots{0}, st_aside{0};
// (a command pool has no byte size to ask the driver for: counts stand in for it. st_aside_now sums each thread's last take)
std::atomic<int64_t> st_aside_now{0}, st_primaries{0}, st_secondaries{0}, st_upload_bufs{0}, st_trims{0}, st_trimmed{0};

VkCommandPool make_pool(VkCommandPoolCreateFlags flags) {
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pi.flags = flags;
    pi.queueFamilyIndex = dev.queue_family;
    VkCommandPool p = VK_NULL_HANDLE;
    if (vkCreateCommandPool(dev.device, &pi, nullptr, &p) != VK_SUCCESS) {
        logf("direct: vkCreateCommandPool failed");
        host->log_flush();
        abort();
    }
    object_made(1, "a command pool");
    return p;
}
Thread& me() {
    if (!self) {
        self = new Thread;   // (kept for the process: a thread that records again finds its pools)
        self->upload_pool = make_pool(VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT);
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
        host->log_flush();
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

CmdSlot* cmd_slot_take() {
    Thread& t = me();
    const uint64_t frame = present_count();
    if (!t.cur || t.cur->frame != frame) {
        if (t.cur) {   // (its last frame's use, into the window)
            t.win_bufs = std::max(t.win_bufs, t.cur->used), t.win_secs = std::max(t.win_secs, t.cur->secs_used);
            if (++t.resets % kWindow == 0) t.prev_bufs = t.win_bufs, t.prev_secs = t.win_secs, t.win_bufs = t.win_secs = 0;
        }
        // A slot can be reset once it was last recorded in kSlots frames ago or more (a list can reach the device two
        // presents after it was begun) and no list holding its buffers is alive. The one used last among those is taken, so
        // kSlots of them rotate. A slot with a list still alive is left as it is, with its buffers, until the list is gone:
        // recording on in it without a reset grew its pool by a frame's buffers every frame, for as long as the game kept
        // one list (a pause: 188,000 command buffers and 20 GB of the driver's memory in 30,000 presents).
        CmdSlot* s = nullptr;
        size_t aside = 0;
        for (auto& c : t.slots) {
            if (c->frame != UINT64_MAX && c->frame + kSlots > frame) continue;
            if (c->live.load(std::memory_order_acquire) > 0) {
                aside++;
                continue;
            }
            if (!s || (c->frame != UINT64_MAX && (s->frame == UINT64_MAX || c->frame > s->frame))) s = c.get();
        }
        if (aside) st_kept.fetch_add((int64_t)aside, std::memory_order_relaxed);
        if ((int64_t)aside != t.aside) st_aside_now.fetch_add((int64_t)aside - t.aside, std::memory_order_relaxed), t.aside = (int64_t)aside;
        if (!s) {
            t.slots.push_back(std::make_unique<CmdSlot>());
            s = t.slots.back().get();
            s->pool = make_pool(0);
            st_slots.fetch_add(1, std::memory_order_relaxed);
            if (t.slots.size() > kSlots) {
                st_aside.fetch_add(1, std::memory_order_relaxed);
                static std::atomic<int> told{0};
                if (told++ < 30)
                    logf("direct: a command slot made at present %llu: this thread now has %zu, %zu of them set aside with a list "
                         "of %d frames ago or more still alive", (unsigned long long)frame, t.slots.size(), aside, kSlots);
            }
        } else if (s->frame != UINT64_MAX) {
            const uint64_t v = s->value.load(std::memory_order_acquire);
            if (v && sync_completed() < v) {
                const auto t0 = clk::now();
                sync_wait_value(v, UINT64_MAX);
                st_reset_waits.fetch_add(1, std::memory_order_relaxed);
                st_reset_wait_ns.fetch_add(std::chrono::duration_cast<std::chrono::nanoseconds>(clk::now() - t0).count(),
                                           std::memory_order_relaxed);
            }
            const size_t need_bufs = std::max(t.win_bufs, t.prev_bufs), need_secs = std::max(t.win_secs, t.prev_secs);
            // (trimmed only once a whole window has been seen, so the need is a window's, not a burst's start)
            const bool trimmed = t.resets >= kWindow &&
                                 (trim(*s, s->bufs, need_bufs, st_primaries) | trim(*s, s->secs, need_secs, st_secondaries));
            vkResetCommandPool(dev.device, s->pool, trimmed ? VK_COMMAND_POOL_RESET_RELEASE_RESOURCES_BIT : 0);
            if (trimmed) st_trims.fetch_add(1, std::memory_order_relaxed);
            arena_reset(s->arena);
            query_slot_reset(s->q);
            task_pool_reset(s->task);
            s->used = 0, s->secs_used = 0;
            st_resets.fetch_add(1, std::memory_order_relaxed);
            if (!s->bufs.empty()) grow(*s, s->bufs, need_bufs, VK_COMMAND_BUFFER_LEVEL_PRIMARY);
            if (!s->secs.empty()) grow(*s, s->secs, need_secs, VK_COMMAND_BUFFER_LEVEL_SECONDARY);
        }
        s->frame = frame;
        t.cur = s;
    }
    t.cur->live.fetch_add(1, std::memory_order_acq_rel);
    return t.cur;
}

VkCommandBuffer cmd_buffer(CmdSlot* s) {
    if (s->used == s->bufs.size()) {
        // (a slot's buffers made in batches: 16 at its first use, then as many again. One at a time, a thread's peak (the job
        // system hands it a few more lists in some frame) grew over minutes of play)
        const size_t more = batch(s->bufs.size(), 0);
        for (size_t i = 0; i < more; i++) s->bufs.push_back(alloc_buffer(s->pool));
        static std::atomic<int> told{0};   // (made in play: named, with what holds the slot)
        if (present_count() > 1200 && told++ < 30)
            logf("direct: command buffer made at present %llu: thread slot %p now %zu buffers, frame %llu, %d lists alive on it",
                 (unsigned long long)present_count(), (void*)s, s->bufs.size(), (unsigned long long)s->frame, s->live.load());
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
        static std::atomic<int> told{0};
        if (present_count() > 1200 && told++ < 30)
            logf("direct: secondary command buffers made at present %llu: thread slot %p now %zu", (unsigned long long)present_count(),
                 (void*)s, s->secs.size());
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
    ii.occlusionQueryEnable = VK_TRUE;   // (M5: a job may run inside its caller's occlusion query)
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
        static std::atomic<int> told{0};
        if (present_count() > 1200 && told++ < 30)
            logf("direct: secondary command buffers made at present %llu: thread slot %p now %zu", (unsigned long long)present_count(),
                 (void*)s, s->secs.size());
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

Upload upload_begin(uint64_t bytes) {
    Thread& t = me();
    UploadSlot& u = t.uploads[t.next];
    t.next = (t.next + 1) % kUploads;
    if (u.value && sync_completed() < u.value) {
        st_upload_waits.fetch_add(1, std::memory_order_relaxed);
        sync_wait_value(u.value, UINT64_MAX);
    }
    if (!u.cb) u.cb = alloc_buffer(t.upload_pool), st_upload_bufs.fetch_add(1, std::memory_order_relaxed);
    if (bytes > u.cap) {
        if (u.staging) mem_buffer_free(u.staging, u.mem), u.staging = VK_NULL_HANDLE, u.map = nullptr, u.cap = 0;
        const uint64_t cap = std::max<uint64_t>(bytes, 1ull << 20);
        void* map = nullptr;
        if (!mem_buffer(cap, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true, u.staging, u.mem, &map, MO_UPLOAD) || !map) {
            logf("direct: an upload's staging buffer of %llu bytes not made", (unsigned long long)cap);
            u.staging = VK_NULL_HANDLE;
        } else {
            u.map = (uint8_t*)map, u.cap = cap;
        }
    }
    vkResetCommandBuffer(u.cb, 0);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(u.cb, &bi);
    t.open = &u;
    st_upload_bytes.fetch_add((int64_t)bytes, std::memory_order_relaxed);
    return {u.cb, bytes <= u.cap ? u.staging : VK_NULL_HANDLE, bytes <= u.cap ? u.map : nullptr};
}

std::atomic<uint64_t> newest_upload{0};
uint64_t upload_value() { return newest_upload.load(std::memory_order_acquire); }

uint64_t upload_end(Upload& u) {
    UploadSlot* s = self ? self->open : nullptr;
    if (!s || s->cb != u.cb) return 0;
    self->open = nullptr;
    if (s->mem) mem_flush(s->mem);
    VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    d.memoryBarrierCount = 1;
    d.pMemoryBarriers = &b;
    vkCmdPipelineBarrier2(u.cb, &d);
    vkEndCommandBuffer(u.cb);
    s->value = sync_send(0, &u.cb, 1);
    st_uploads.fetch_add(1, std::memory_order_relaxed);
    for (uint64_t m = newest_upload.load(std::memory_order_relaxed); s->value > m && !newest_upload.compare_exchange_weak(m, s->value);) {}
    return s->value;
}

size_t cmd_held_stats(char* out, size_t cap) {
    const int64_t up = st_upload_bufs.load(std::memory_order_relaxed);
    // (the driver gives no byte figure for a pool, and its usage did not move at a trim (RADV): the estimate is per buffer,
    // kBufferBytes, from the driver's unaccounted VRAM against the buffer count in two builds (inferred, RADV))
    const int64_t bufs = st_primaries.load() + st_secondaries.load();
    const int n = std::snprintf(out, cap, "command slots: %lld slots (%lld set aside now), %lld primaries, %lld secondaries, and %lld upload "
                                "buffers in %lld upload pools: about %lld MB (an estimate, %lld KB a buffer); %lld trims (%lld buffers "
                                "freed)", (long long)st_slots.load(), (long long)st_aside_now.load(), (long long)(st_primaries.load() - up),
                                (long long)st_secondaries.load(), (long long)up, (long long)st_threads.load(),
                                (long long)(bufs * kBufferBytes >> 20), (long long)(kBufferBytes >> 10), (long long)st_trims.load(),
                                (long long)st_trimmed.load());
    return n < 0 ? 0 : std::min((size_t)n, cap ? cap - 1 : 0);
}

void cmd_stats(char* out, size_t cap, double frames) {
    std::snprintf(out, cap, "command buffers: %lld threads, %lld slots (%lld made past a thread's %d because "
                  "the others had a list alive), %lld made since the start, slot resets %.1f a frame, slots passed over (a list "
                  "alive) %lld, reset waits %lld (%.2f ms); uploads %.1f a frame (%.1f KB a frame), upload waits %lld; Vulkan "
                  "objects made since the start %lld", (long long)st_threads.load(), (long long)st_slots.load(),
                  (long long)st_aside.load(), kSlots, (long long)st_buffers.load(),
                  st_resets.exchange(0) / frames, (long long)st_kept.exchange(0), (long long)st_reset_waits.exchange(0),
                  st_reset_wait_ns.exchange(0) / 1e6, st_uploads.exchange(0) / frames, st_upload_bytes.exchange(0) / 1024.0 / frames,
                  (long long)st_upload_waits.exchange(0), (long long)st_objects.load());
}

}  // namespace hsd
