// The guest's submits, its fences and its events. One Vulkan queue with one
// timeline semaphore. An NVN submission's command buffers and frame-level ops are run in their order (the lists cut
// their command buffers at each event signal and wait: vk_pass.cpp pass_cut), and its command buffers are sent in
// chunks: the ones before an event signal are sent before the signal is written, so another queue's work after its wait for
// that signal is sent after them, as the console's GPU runs it; a chunk after an event wait waits on the GPU for everything
// sent before it (the signal's work and its writes). Each chunk is one submit info that signals the next value.
//
// Sending is handed over: a timeline value is given in order (order_mu), and the work that signals it is queued for the
// sender thread, which makes the vkQueueSubmit2 calls in that order (queue_mu), so the guest's threads (the game's main
// thread at nvnEventSignal) do not wait in the kernel's submit. Whoever submits on the queue otherwise (the present) sends
// what is handed over first. A CPU wait for a value given and not yet submitted is a timeline wait like any other.
//
// An NVN queue's submissions run in order. A submission's frame-level ops (vk_lists.cpp) are applied when it runs: an
// event signal writes the event's word in guest memory (the value the game polls), a report writes its counter, and a wait
// whose event does not hold the value yet stops that queue there (held on the host, as the console's GPU would stall the
// queue) until another queue's signal or the CPU's (nvnEventSignal) meets it. nvnQueueWaitSync holds the queue's next
// submission until the fence's submission has been sent. An NVN fence names its queue and the submission (its sequence
// number on that queue); a CPU wait for it waits until that submission is sent and then for its timeline value on the GPU.
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <thread>
#include <unordered_map>

#include "os.h"

#include "vk_barrier.h"
#include "vk_check.h"
#include "vk_cmd.h"
#include "vk_compute.h"
#include "vk_draw.h"
#include "vk_fault.h"
#include "vk_dump.h"
#include "vk_internal.h"
#include "vk_lists.h"
#include "vk_dlist.h"
#include "vk_marks.h"
#include "vk_pass.h"
#include "vk_query.h"
#include "vk_readback.h"

namespace hsd {
std::atomic<int64_t> st_send_ns{0}, st_send_n{0};
std::unique_lock<std::mutex> lock_mu();   // (M6a: below)
namespace {

using clk = std::chrono::steady_clock;
constexpr int kFenceQueueShift = 40;   // (a fence: (queue index + 1) << 40 | its sequence number on that queue)

VkSemaphore timeline = VK_NULL_HANDLE;       // (graphics queue timeline)
VkSemaphore cmp_timeline = VK_NULL_HANDLE;   // (async compute queue timeline)
std::atomic<uint64_t> sent{0};               // (newest graphics timeline value given)
std::atomic<uint64_t> cmp_sent{0};           // (newest async-compute timeline value given)

enum class WaitBarrier : uint8_t { None = 0, VertexPipe = 1, Bottom = 2 };

struct Sub {
    std::vector<List*> lists;   // (referenced until it has run)
    std::vector<SubItem> items;   // (M4a: its command buffers and frame-level ops in their order)
    size_t at = 0;
    std::vector<VkCommandBuffer> pending;   // (M4a: the command buffers run past and not sent yet: the next chunk)
    uint32_t chunks = 0;   // (sent so far)
    bool cur_compute = false;                    // (queue family of s.pending: true -> dev.compute_queue)
    WaitBarrier wait_next = WaitBarrier::None;   // (same-queue barrier scope needed before the next chunk)
    uint64_t wait_gfx = 0, wait_cmp = 0;         // (cross-queue timeline semaphore waits for the next chunk)
    uint64_t last_gfx = 0, last_cmp = 0;         // (newest timeline values on graphics and compute queues in this sub)
    uint64_t seq = 0;
    std::vector<uint64_t> wait_fences;   // (nvnQueueWaitSync before it: fences of other queues)
    clk::time_point held_since{};
    bool held = false;
    // (M2a: the slots its command buffers come from, the dump's copies in them)
    std::vector<CmdSlot*> slots;
    std::vector<DumpItem*> dumps;
    uint64_t frame = 0;   // (presents before its hand-in)
    std::vector<ReadbackItem> readbacks;   // (the GPU's writes copied into guest memory once it completes)
    bool wait_held = false;    // (held at the event wait it is at)
    // (a present: its GPU work runs here, in its queue's order)
    bool present = false;
    nvn_tex tex{};
    int crop[4]{};
};
struct QueueVal {
    uint64_t seq = 0, gfx = 0, cmp = 0;
};
struct Queue {
    uint64_t id = 0;
    uint32_t index = 0;
    uint64_t seq = 0;        // (submissions handed in)
    uint64_t seq_sent = 0;   // (submissions run and sent)
    uint64_t last_gfx = 0, last_cmp = 0;   // (cumulative newest timeline values submitted on this NVN queue)
    bool last_on_compute = false;          // (queue of the last chunk sent on this NVN queue)
    std::deque<Sub> subs;    // (not run yet: the first may be held at a wait)
    std::vector<uint64_t> wait_fences;   // (for the next submission)
    std::deque<QueueVal> values;   // (seq -> timeline values of the recent ones, oldest first)
};
thread_local uint64_t present_queue = 0;   // (gpu_present_queue's, for the present that follows on this thread)
std::mutex mu;   // (the queues, their submissions, the event and report writes; queue_mu is taken inside it)
std::atomic<int64_t> st_finish_held{0};   // (finishes that waited for a held submission, since the start)
std::condition_variable sent_cv;   // (a submission sent: CPU waits for a fence not sent yet)
std::vector<Queue*> queues;   // (by index; never freed)
std::unordered_map<uint64_t, Queue*> by_id;
struct EventSig {
    bool on_compute = false;
    uint64_t value = 0;
    uint32_t location = NVN_EVENT_SIGNAL_LOCATION_BOTTOM;
};
std::unordered_map<uint64_t, EventSig> event_sigs;   // (mu: last signal per event GPU address; CPU signal = TOP)

// counts since the last line (mu held, or atomic)
int64_t st_chunks = 0, st_chunk_waits = 0, st_upload_waits_gpu = 0, st_cbs = 0, st_submits = 0, st_held = 0, st_waits_met = 0, st_signals = 0, st_reports = 0, st_resets = 0, st_fence_held = 0;
double st_hold_max_ms = 0, st_hold_ms = 0;
int64_t st_freed_cpu = 0, st_freed_queue = 0;   // (M5: holds ended by the CPU's nvnEventSignal / by another queue's signal)
bool in_cpu_signal = false;   // (progress() runs for nvnEventSignal; mu held)
int64_t st_sig_flush_ns = 0, st_sig_flush_n = 0;   // (the batch sends made for nvnEventSignal, on the game's thread; mu held)
std::atomic<int64_t> st_submit_ns{0}, st_submit_max_ns{0}, st_cpu_waits{0}, st_cpu_wait_ns{0}, st_cpu_signals{0};
// (the transient pool's rule, games/oot/patches/rt_slots.c REUSE_AFTER: how late a list reaches the queue. Presents between a list's
// first command buffer and its gpu_submit, and between the gpu_submit and its chunks' vkQueueSubmit2: 0, 1, 2, more)
std::atomic<int64_t> st_age_submit[4], st_age_sent[4];

Queue* queue_of(uint64_t id) {   // (mu held)
    auto it = by_id.find(id);
    if (it != by_id.end()) return it->second;
    Queue* q = new Queue;
    q->id = id;
    q->index = (uint32_t)queues.size();
    queues.push_back(q);
    by_id[id] = q;
    logf("direct: NVN queue %#llx is queue %u", (unsigned long long)id, q->index);
    return q;
}
uint64_t fence_of(const Queue* q, uint64_t seq) { return (uint64_t)(q->index + 1) << kFenceQueueShift | seq; }

/// The timeline value of a fence's submission once it is sent (mu held): true and the value, false while it is not sent.
/// A sequence number older than the ones kept: its queue's oldest kept value bounds it
bool fence_value(uint64_t fence, uint64_t& gfx_val, uint64_t& cmp_val) {
    const uint64_t qi = (fence >> kFenceQueueShift) - 1, seq = fence & ((1ull << kFenceQueueShift) - 1);
    if (!fence || qi >= queues.size() || !seq) return gfx_val = 0, cmp_val = 0, true;
    const Queue* q = queues[qi];
    if (seq > q->seq_sent) return false;
    gfx_val = 0, cmp_val = 0;
    for (const QueueVal& qv : q->values)
        if (qv.seq >= seq) return gfx_val = qv.gfx, cmp_val = qv.cmp, true;
    return true;   // (none kept: long done)
}

bool event_wait_met(uint32_t have, uint32_t mode, uint32_t want) {
    return mode == 0 ? have == want : (int32_t)(have - want) >= 0;   // (NVN: EQUAL, GEQUAL_WRAP)
}

// The chunks a pass of progress() sends, in one vkQueueSubmit2 at its end (one call costs ~0.1 ms on RADV: 34 chunks a
// frame sent one by one took 4.2 ms). Each chunk's value is given when it is added, order_mu held from the first until
// the hand-over, so no other submission (uploads) comes between their values (mu held)
struct Chunk {
    uint64_t wait_gfx = 0, wait_cmp = 0, value = 0;
    size_t first = 0, n = 0;
};
struct Batch {
    std::unique_lock<std::mutex> lk;
    bool on_compute = false;
    std::vector<Chunk> chunks;
    std::vector<VkCommandBuffer> cbs;
    WaitBarrier last_barrier = WaitBarrier::None;   // (non-None when cbs.back() is a wait barrier with no work after it)
};
Batch batch;
std::atomic<int64_t> st_batch_calls{0};

// The hand-over: the work of the values given, in their order. Pushed with order_mu held (so in value order), taken
// with queue_mu held (so submitted in that order). Never destroyed: the sender may wait on them at exit
std::mutex& order_mu = *new std::mutex;   // (the values given and the batch open; taken before fifo_mu)
std::mutex& fifo_mu = *new std::mutex;    // (handed; held only to push or take)
std::condition_variable& fifo_cv = *new std::condition_variable;
struct Handed {
    bool on_compute = false;
    std::vector<Chunk> chunks;
    std::vector<VkCommandBuffer> cbs;
};
std::deque<Handed>& handed = *new std::deque<Handed>;

/// One handed-over batch as one vkQueueSubmit2 (graphics: queue_mu held; compute: compute_queue_mu taken here)
void submit_handed(Handed& h) {
    if (!h.on_compute && !h.chunks.empty()) {
        const VkCommandBuffer sync_cb = memory_prepare_submit(h.chunks.back().value);
        if (sync_cb) {
            h.cbs.insert(h.cbs.begin() + (long)h.chunks[0].first, sync_cb);
            h.chunks[0].n++;
            for (size_t i = 1; i < h.chunks.size(); i++) h.chunks[i].first++;
        }
    }
    const size_t k = h.chunks.size();
    const VkSemaphore sig_sem = h.on_compute ? cmp_timeline : timeline;
    constexpr VkPipelineStageFlags2 sig_stage = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    std::vector<VkSubmitInfo2> si(k, VkSubmitInfo2{VK_STRUCTURE_TYPE_SUBMIT_INFO_2});
    std::vector<VkSemaphoreSubmitInfo> sigs(k, VkSemaphoreSubmitInfo{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO});
    std::vector<VkSemaphoreSubmitInfo> waits(2 * k, VkSemaphoreSubmitInfo{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO});
    std::vector<VkCommandBufferSubmitInfo> cb(h.cbs.size(), VkCommandBufferSubmitInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO});
    for (size_t i = 0; i < cb.size(); i++) cb[i].commandBuffer = h.cbs[i];
    for (size_t i = 0; i < k; i++) {
        const Chunk& c = h.chunks[i];
        sigs[i].semaphore = sig_sem, sigs[i].value = c.value, sigs[i].stageMask = sig_stage;
        si[i].commandBufferInfoCount = (uint32_t)c.n, si[i].pCommandBufferInfos = c.n ? cb.data() + c.first : nullptr;
        si[i].signalSemaphoreInfoCount = 1, si[i].pSignalSemaphoreInfos = &sigs[i];
        uint32_t nw = 0;
        if (c.wait_gfx) {
            VkSemaphoreSubmitInfo& w = waits[2 * i + nw++];
            w.semaphore = timeline, w.value = c.wait_gfx, w.stageMask = sig_stage;
        }
        if (c.wait_cmp && cmp_timeline) {
            VkSemaphoreSubmitInfo& w = waits[2 * i + nw++];
            w.semaphore = cmp_timeline, w.value = c.wait_cmp, w.stageMask = sig_stage;
        }
        if (nw) si[i].waitSemaphoreInfoCount = nw, si[i].pWaitSemaphoreInfos = &waits[2 * i];
    }
    if (k && !h.on_compute) fault_submit_note("a batch", h.chunks.front().value, h.chunks.back().value, (uint32_t)k, (uint32_t)h.cbs.size(),
                                              h.cbs.empty() ? 0 : (uint64_t)h.cbs[0]);   // (HOOKSHOT_GPU_FAULT)
    const auto t0 = clk::now();
    VkResult r;
    if (h.on_compute) {
        std::lock_guard ck(dev.compute_queue_mu);
        r = vkQueueSubmit2(dev.compute_queue, (uint32_t)k, si.data(), VK_NULL_HANDLE);
    } else {
        r = vkQueueSubmit2(dev.queue, (uint32_t)k, si.data(), VK_NULL_HANDLE);
    }
    st_send_ns.fetch_add(std::chrono::duration_cast<std::chrono::nanoseconds>(clk::now() - t0).count(), std::memory_order_relaxed);
    st_send_n.fetch_add(1, std::memory_order_relaxed), st_batch_calls.fetch_add((int64_t)k, std::memory_order_relaxed);
    if (r != VK_SUCCESS) {
        logf("direct: vkQueueSubmit2 (%s) of %zu chunks failed (VkResult %d)", h.on_compute ? "compute" : "graphics", k, (int)r);
        if (r == VK_ERROR_DEVICE_LOST) device_lost("a batch submit");
    }
}
/// Everything handed over, submitted in its order (queue_mu held)
void send_handed() {
    for (;;) {
        Handed h;
        {
            std::lock_guard fl(fifo_mu);
            if (handed.empty()) return;
            h = std::move(handed.front());
            handed.pop_front();
        }
        submit_handed(h);
    }
}
/// The work of values just given handed over (order_mu held: pushed in value order)
void hand_over(bool on_compute, std::vector<Chunk>&& chunks, std::vector<VkCommandBuffer>&& cbs) {
    {
        std::lock_guard fl(fifo_mu);
        handed.push_back({on_compute, std::move(chunks), std::move(cbs)});
    }
    fifo_cv.notify_one();
}
void sender_main() {
    for (;;) {
        {
            std::unique_lock fl(fifo_mu);
            fifo_cv.wait(fl, [] { return !handed.empty(); });
        }
        std::lock_guard qk(dev.queue_mu);
        send_handed();
    }
}
/// At exit: what is handed over submitted, unless the queue stays taken (a thread stopped holding it)
void sender_drain_at_exit() {
    for (int i = 0; i < 100; i++) {
        if (dev.queue_mu.try_lock()) {
            send_handed();
            dev.queue_mu.unlock();
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

// (debug.gputime= measurement) The GPU's own time: each vkQueueSubmit2 of the batch and each present's command
// buffer is bracketed by two timestamps (top of pipe before its first command, all commands after its last). In the
// queue's order these give the time the queue had work (the union of the brackets) and its idle gaps: the GPU waiting
// for the CPU. Read once available, at the presents; every 600 presents a line, and with debug.frames each present's
// row in frames.csv (vk_present.cpp)
struct GpuTime {
    bool on = false;
    VkQueryPool pool = VK_NULL_HANDLE;
    static constexpr uint32_t kSlots = 2048;
    VkCommandPool cpool = VK_NULL_HANDLE;
    VkCommandBuffer start[kSlots]{}, end[kSlots]{};
    uint32_t next = 0;
    std::deque<std::pair<uint32_t, int>> fifo;   // (slots sent, in queue order: kind 0 a batch, 1 a present)
    std::mutex mu;
    PFN_vkCmdWriteTimestamp2 write = nullptr;
    PFN_vkResetQueryPool reset = nullptr;
    PFN_vkGetQueryPoolResults results = nullptr;
    double period_ns = 10;
    uint64_t busy_end = 0;
    double busy_ns = 0, idle_ns = 0, frame_busy = 0, frame_idle = 0, last_present_end = 0;
    int64_t idle_gaps = 0, presents = 0;
    double longest_gap = 0;
    // (per present, for vk_present.cpp's rows: GPU frame time, busy, idle)
    std::deque<std::array<double, 3>> rows;
};
GpuTime gt;
void gputime_init() {
    gt.on = dbg(SET_DBG_GPUTIME);
    if (!gt.on) return;
    gt.write = (PFN_vkCmdWriteTimestamp2)vkGetDeviceProcAddr(dev.device, "vkCmdWriteTimestamp2");
    gt.reset = (PFN_vkResetQueryPool)vkGetDeviceProcAddr(dev.device, "vkResetQueryPool");
    gt.results = (PFN_vkGetQueryPoolResults)vkGetDeviceProcAddr(dev.device, "vkGetQueryPoolResults");
    auto create = (PFN_vkCreateQueryPool)vkGetDeviceProcAddr(dev.device, "vkCreateQueryPool");
    VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
    qi.queryType = VK_QUERY_TYPE_TIMESTAMP, qi.queryCount = 2 * GpuTime::kSlots;
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pi.queueFamilyIndex = dev.queue_family;
    if (!gt.write || !gt.reset || !gt.results || !create || create(dev.device, &qi, nullptr, &gt.pool) != VK_SUCCESS ||
        vkCreateCommandPool(dev.device, &pi, nullptr, &gt.cpool) != VK_SUCCESS) {
        gt.on = false;
        logf("direct: gputime: no query pool");
        return;
    }
    gt.period_ns = dev.props.limits.timestampPeriod;
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = gt.cpool, ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, ai.commandBufferCount = GpuTime::kSlots;
    vkAllocateCommandBuffers(dev.device, &ai, gt.start);
    vkAllocateCommandBuffers(dev.device, &ai, gt.end);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    for (uint32_t i = 0; i < GpuTime::kSlots; i++) {
        vkBeginCommandBuffer(gt.start[i], &bi);
        gt.write(gt.start[i], VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, gt.pool, 2 * i);
        vkEndCommandBuffer(gt.start[i]);
        vkBeginCommandBuffer(gt.end[i], &bi);
        gt.write(gt.end[i], VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, gt.pool, 2 * i + 1);
        vkEndCommandBuffer(gt.end[i]);
    }
    logf("direct: gputime: every submit and present bracketed by timestamps (debug.gputime/frames, measurement)");
}
/// a slot for the next submit (taken at the hand-over, order_mu held, or by the present after it, mu held: in queue order)
uint32_t gputime_slot(int kind) {
    std::lock_guard lk(gt.mu);
    const uint32_t s = gt.next;
    gt.next = (gt.next + 1) % GpuTime::kSlots;
    // (reset here, not by the slot's commands: the poll may read the slot before the queue runs them, and would find
    // queries never reset, or the times of the slot's last use, kSlots submits ago)
    gt.reset(dev.device, gt.pool, 2 * s, 2);
    gt.fifo.push_back({s, kind});
    return s;
}
/// the slots whose two timestamps are in, in queue order
void gputime_poll() {
    std::lock_guard lk(gt.mu);
    while (!gt.fifo.empty()) {
        const auto [s, kind] = gt.fifo.front();
        uint64_t v[4];   // (start, its availability, end, its availability)
        if (gt.results(dev.device, gt.pool, 2 * s, 2, sizeof v, v, 16, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT) != VK_SUCCESS || !v[1] || !v[3])
            break;
        gt.fifo.pop_front();
        const uint64_t a = v[0], b = v[2];
        if (gt.busy_end && a > gt.busy_end) {
            const double gap = (a - gt.busy_end) * gt.period_ns;
            gt.idle_ns += gap, gt.frame_idle += gap, gt.idle_gaps++;
            gt.longest_gap = std::max(gt.longest_gap, gap);
        }
        if (b > gt.busy_end) {
            const double d = (b - std::max(a, gt.busy_end)) * gt.period_ns;
            gt.busy_ns += d, gt.frame_busy += d;
            gt.busy_end = b;
        }
        if (kind == 1) {   // (a present: a GPU frame ends)
            const double end = b * gt.period_ns;
            if (gt.last_present_end > 0) gt.rows.push_back({(end - gt.last_present_end) / 1e6, gt.frame_busy / 1e6, gt.frame_idle / 1e6});
            while (gt.rows.size() > 4096) gt.rows.pop_front();
            gt.last_present_end = end, gt.frame_busy = gt.frame_idle = 0, gt.presents++;
        }
    }
}
/// Pre-recorded command buffers holding scoped event-wait barriers (graphics VertexPipe / Bottom, and async-compute)
VkCommandBuffer wait_barrier_buffer(WaitBarrier kind, bool on_compute) {
    struct WaitCBs {
        VkCommandBuffer vertex = VK_NULL_HANDLE;
        VkCommandBuffer bottom = VK_NULL_HANDLE;
        VkCommandBuffer compute = VK_NULL_HANDLE;
    };
    static const WaitCBs cbs = [] {
        auto make_pool_cbs = [](uint32_t fam, uint32_t n, VkCommandBuffer* out) {
            VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
            pi.queueFamilyIndex = fam;
            VkCommandPool pool;
            vkCreateCommandPool(dev.device, &pi, nullptr, &pool);
            VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
            ai.commandPool = pool, ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, ai.commandBufferCount = n;
            vkAllocateCommandBuffers(dev.device, &ai, out);
        };
        auto record = [](VkCommandBuffer c, const Dep& d) {
            VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
            bi.flags = VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT;
            vkBeginCommandBuffer(c, &bi);
            record_dep(c, d);
            vkEndCommandBuffer(c);
        };
        VkCommandBuffer gfx[2]{};
        make_pool_cbs(dev.queue_family, 2, gfx);
        constexpr VkPipelineStageFlags2 kAllWork =
            VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        constexpr VkAccessFlags2 kDataReadWrite =
            VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT |
            VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
            VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT |
            VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT |
            VK_ACCESS_2_UNIFORM_READ_BIT | VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT |
            VK_ACCESS_2_INDEX_READ_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT;
        record(gfx[0], Dep{VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_2_PRE_RASTERIZATION_SHADERS_BIT,
                           kAllWork, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, kDataReadWrite, 0});
        record(gfx[1], Dep{kAllWork, kAllWork,
                           VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT |
                               VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT,
                           kDataReadWrite, 0});
        VkCommandBuffer cmp = VK_NULL_HANDLE;
        if (dev.has_async_compute) {
            make_pool_cbs(dev.compute_family, 1, &cmp);
            constexpr VkPipelineStageFlags2 kCmpStages =
                VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT;
            constexpr VkAccessFlags2 kCmpAccess =
                VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_UNIFORM_READ_BIT |
                VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
            record(cmp, Dep{kCmpStages, kCmpStages, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT, kCmpAccess, 0});
        }
        object_made(dev.has_async_compute ? 3 : 2, "the event wait's barrier command buffers");
        return WaitCBs{gfx[0], gfx[1], cmp};
    }();
    if (on_compute) return cbs.compute;
    return kind == WaitBarrier::VertexPipe ? cbs.vertex : cbs.bottom;
}
void batch_flush();
/// A chunk into the batch: with the chunk before it in one submit info (its value theirs), unless it waits for a value
/// or switches between graphics and async-compute queues
uint64_t batch_add(bool on_compute, uint64_t wait_gfx, uint64_t wait_cmp, WaitBarrier barrier, const VkCommandBuffer* cbs, uint32_t n) {
    if (batch.lk.owns_lock() && !batch.chunks.empty() && batch.on_compute != on_compute) batch_flush();
    if (!batch.lk.owns_lock()) batch.lk = std::unique_lock<std::mutex>(order_mu), batch.on_compute = on_compute;
    if (batch.chunks.empty() || wait_gfx || wait_cmp) {
        auto& ctr = on_compute ? cmp_sent : sent;
        const uint64_t v = ctr.load(std::memory_order_relaxed) + 1;
        batch.chunks.push_back({wait_gfx, wait_cmp, v, batch.cbs.size(), 0});
        ctr.store(v, std::memory_order_release);
        if (wait_gfx || wait_cmp) batch.last_barrier = WaitBarrier::None;
    }
    Chunk& c = batch.chunks.back();
    if (barrier != WaitBarrier::None) {
        if (batch.last_barrier == WaitBarrier::None) {
            batch.cbs.push_back(wait_barrier_buffer(barrier, on_compute)), c.n++;
            batch.last_barrier = barrier;
        } else if (barrier > batch.last_barrier) {
            batch.cbs.back() = wait_barrier_buffer(barrier, on_compute);
            batch.last_barrier = barrier;
        }
    }
    if (n) {
        batch.cbs.insert(batch.cbs.end(), cbs, cbs + n), c.n += n;
        batch.last_barrier = WaitBarrier::None;
    }
    return c.value;
}
/// The batch handed to the sender (mu held)
void batch_flush() {
    if (!batch.lk.owns_lock()) return;
    const auto t0 = clk::now();
    const size_t k = batch.chunks.size();
    if (gt.on && k && !batch.on_compute) {   // (M6a: the batch's two timestamps, first and last; graphics queue only)
        const uint32_t slot = gputime_slot(0);
        batch.cbs.insert(batch.cbs.begin() + (long)batch.chunks[0].first, gt.start[slot]);
        batch.chunks[0].n++;
        for (size_t i = 1; i < k; i++) batch.chunks[i].first++;
        batch.cbs.insert(batch.cbs.begin() + (long)(batch.chunks[k - 1].first + batch.chunks[k - 1].n), gt.end[slot]);
        batch.chunks[k - 1].n++;
    }
    if (k && batch.on_compute && memory_uploads_due()) {
        // Pending CPU uploads run on the graphics queue; queue an upload-only graphics batch first (in strict sent order)
        // and make the async-compute batch wait on it via timeline semaphore.
        const uint64_t uv = sent.load(std::memory_order_relaxed) + 1;
        sent.store(uv, std::memory_order_release);
        hand_over(false, {Chunk{0, 0, uv, 0, 0}}, {});
        batch.chunks[0].wait_gfx = std::max(batch.chunks[0].wait_gfx, uv);
    }
    if (k) hand_over(batch.on_compute, std::move(batch.chunks), std::move(batch.cbs));
    batch.chunks.clear(), batch.cbs.clear(), batch.last_barrier = WaitBarrier::None;
    batch.lk.unlock();
    if (in_cpu_signal) st_sig_flush_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(clk::now() - t0).count(), st_sig_flush_n++;
}

/// The command buffers run past and not sent yet, sent as one chunk (mu held). The first chunk of a submission waits
/// for its fences (nvnQueueWaitSync) and the texture uploads; a chunk after an event wait for everything sent before it
void send_chunk(Queue& q, Sub& s, bool last) {
    if (s.pending.empty() && !last) return;
    uint64_t wait_gfx = s.wait_gfx, wait_cmp = s.wait_cmp;
    if (!s.chunks) {
        for (uint64_t f : s.wait_fences) {
            uint64_t gv = 0, cv = 0;
            fence_value(f, gv, cv);
            wait_gfx = std::max(wait_gfx, gv), wait_cmp = std::max(wait_cmp, cv);
        }
        if (s.cur_compute && q.last_gfx) wait_gfx = std::max(wait_gfx, q.last_gfx);
        if (!s.cur_compute && q.last_cmp) wait_cmp = std::max(wait_cmp, q.last_cmp);
    }
    if (last && s.pending.empty() && !wait_gfx && !wait_cmp && (s.last_gfx || s.last_cmp)) {
        s.wait_next = WaitBarrier::None;
        return;
    }
    if (s.wait_next != WaitBarrier::None || wait_gfx || wait_cmp) st_chunk_waits++;
    {   // (A-rt: the uploads of textures registered before it; one wait per new upload, mu held)
        static uint64_t waited = 0;
        const uint64_t up = upload_value();
        if (up > waited) wait_gfx = std::max(wait_gfx, up), waited = up, st_upload_waits_gpu++;
    }
    {   // (debug.sublog=<present>: the chunks sent while that present is the newest, in their order)
        static const int64_t at = [] {
            const char* v = dbg_value(SET_DBG_SUBLOG);
            return v ? atoll(v) : -1;
        }();
        if (at >= 0 && (int64_t)present_count() == at) {
            char b[600];
            int k = std::snprintf(b, sizeof b, "direct: sublog present %lld: queue %u seq %llu chunk %u%s%s%s: %zu command buffers (%zu of %zu items), lists:",
                                  (long long)at, q.index, (unsigned long long)s.seq, s.chunks, s.cur_compute ? " [compute]" : "",
                                  s.wait_next != WaitBarrier::None ? " after a wait" : "", last ? " last" : "",
                                  s.pending.size(), s.at, s.items.size());
            for (const List* l : s.lists)
                if (k < 540) k += std::snprintf(b + k, sizeof b - k, " %u/%#llx", l->info.kind, (unsigned long long)l->info.lr);
            logf("%s", b);
        }
    }
    st_age_sent[std::min<uint64_t>(present_count() - std::min(present_count(), s.frame), 3)].fetch_add(1, std::memory_order_relaxed);
    const WaitBarrier bar = !s.pending.empty() ? s.wait_next : WaitBarrier::None;
    const uint64_t val = batch_add(s.cur_compute, wait_gfx, wait_cmp, bar, s.pending.data(), (uint32_t)s.pending.size());
    if (s.cur_compute) s.last_cmp = val;
    else s.last_gfx = val;
    if (s.wait_next != WaitBarrier::None && s.pending.empty()) {
        s.wait_gfx = 0, s.wait_cmp = 0;
        return;   // (nothing after the wait yet: the barrier goes with the next chunk)
    }
    st_cbs += (int64_t)s.pending.size(), st_chunks++;
    s.pending.clear();
    s.chunks++;
    s.wait_next = WaitBarrier::None;
    s.wait_gfx = 0, s.wait_cmp = 0;
}

/// A submission's command buffers and ops from where it stopped; false: held at a wait not met (mu held). moved: it got on
bool run(Queue& q, Sub& s, bool& moved) {
    for (uint64_t f : s.wait_fences) {
        uint64_t gv, cv;
        if (!s.chunks && !fence_value(f, gv, cv)) {
            if (!s.held) st_fence_held++;
            return false;
        }
    }
    for (; s.at < s.items.size(); s.at++, moved = true) {
        const SubItem& it = s.items[s.at];
        if (it.cb) {
            if (it.on_compute != s.cur_compute) {
                if (!s.pending.empty()) send_chunk(q, s, false);
                if (it.on_compute && s.last_gfx) s.wait_gfx = std::max(s.wait_gfx, s.last_gfx);
                if (!it.on_compute && s.last_cmp) s.wait_cmp = std::max(s.wait_cmp, s.last_cmp);
                s.wait_next = WaitBarrier::None;
                s.cur_compute = it.on_compute;
            }
            s.pending.push_back(it.cb);
            continue;
        }
        const FrameOp& o = *it.op;
        switch (o.kind) {
        case FrameOpKind::SignalEvent: {
            send_chunk(q, s, false);   // (the work before it on the GPU's queue before any work after its wait)
            uint32_t v = o.value;
            if (o.mode == NVN_EVENT_SIGNAL_MODE_ADD) {
                uint32_t old = 0;
                nvn_gpu_read(o.addr, &old, 4);
                v += old;
            }
            nvn_gpu_write(o.addr, &v, 4);
            const bool sig_cmp = s.cur_compute;
            const uint64_t sv = sig_cmp ? (s.last_cmp ? s.last_cmp : (q.last_cmp ? q.last_cmp : cmp_sent.load(std::memory_order_relaxed)))
                                        : (s.last_gfx ? s.last_gfx : (q.last_gfx ? q.last_gfx : sent.load(std::memory_order_relaxed)));
            event_sigs[o.addr] = {sig_cmp, sv, o.location};
            st_signals++;
            break;
        }
        case FrameOpKind::WaitEvent: {
            uint32_t have = 0;
            nvn_gpu_read(o.addr, &have, 4);
            if (!event_wait_met(have, o.mode, o.value)) {
                send_chunk(q, s, false);   // (what came before it may run meanwhile)
                s.wait_held = true;
                return false;
            }
            st_waits_met++;
            s.wait_held = false;
            const auto it_sig = event_sigs.find(o.addr);
            bool next_cmp = s.cur_compute;
            for (size_t j = s.at + 1; j < s.items.size(); j++)
                if (s.items[j].cb) { next_cmp = s.items[j].on_compute; break; }
            const EventSig sig = it_sig != event_sigs.end() ? it_sig->second : EventSig{next_cmp, 0, NVN_EVENT_SIGNAL_LOCATION_BOTTOM};
            if (sig.location == NVN_EVENT_SIGNAL_LOCATION_TOP) break;
            send_chunk(q, s, false);
            if (next_cmp != s.cur_compute) {
                if (next_cmp && s.last_gfx) s.wait_gfx = std::max(s.wait_gfx, s.last_gfx);
                if (!next_cmp && s.last_cmp) s.wait_cmp = std::max(s.wait_cmp, s.last_cmp);
                s.wait_next = WaitBarrier::None;
                s.cur_compute = next_cmp;
            }
            if (sig.on_compute != s.cur_compute) {
                // Cross-queue wait: synchronize via the other queue's timeline semaphore (no full barrier on this queue).
                if (sig.on_compute) s.wait_cmp = std::max(s.wait_cmp, sig.value);
                else s.wait_gfx = std::max(s.wait_gfx, sig.value);
            } else {
                const WaitBarrier need = (!s.cur_compute && sig.location == NVN_EVENT_SIGNAL_LOCATION_VERTEX_PIPE)
                                             ? WaitBarrier::VertexPipe
                                             : WaitBarrier::Bottom;
                if (need > s.wait_next) s.wait_next = need;
            }
            break;
        }
        default: break;
        }
    }
    return true;
}

/// Every queue's first submissions run as far as they go, until none moves (a signal may let another queue on); each one
/// that ran to its end sent (mu held)
void progress() {
    for (bool moved = true; moved;) {
        moved = false;
        for (Queue* q : queues) {
            while (!q->subs.empty()) {
                Sub& s = q->subs.front();
                if (s.present) {
                    batch_flush();   // (the present submits on its own)
                    present_run(s.tex, s.crop);
                    q->subs.pop_front();
                    moved = true;
                    continue;
                }
                if (!run(*q, s, moved)) {
                    if (!s.held) s.held = true, s.held_since = clk::now(), st_held++;
                    break;
                }
                if (s.held) {
                    const double ms = std::chrono::duration<double, std::milli>(clk::now() - s.held_since).count();
                    if (ms > st_hold_max_ms) st_hold_max_ms = ms;
                    st_hold_ms += ms;
                    (in_cpu_signal ? st_freed_cpu : st_freed_queue)++;
                }
                const bool dumped = dump_claim(s.dumps, s.frame);
                send_chunk(*q, s, true);   // (the last, even with no command buffer: its value is the submission's fence)
                for (CmdSlot* c : s.slots) cmd_slot_sent(c, c->on_compute ? s.last_cmp : s.last_gfx);
                if (!s.readbacks.empty()) {
                    std::vector<ReadbackItem> gfx_rb, cmp_rb;
                    for (const ReadbackItem& r : s.readbacks) (r.on_compute ? cmp_rb : gfx_rb).push_back(r);
                    if (!gfx_rb.empty()) readback_add(s.last_gfx, std::move(gfx_rb), false);
                    if (!cmp_rb.empty()) readback_add(s.last_cmp, std::move(cmp_rb), true);
                }
                if (dumped) dump_sent(s.last_gfx);
                q->seq_sent = s.seq;
                if (s.last_gfx > q->last_gfx) q->last_gfx = s.last_gfx;
                if (s.last_cmp > q->last_cmp) q->last_cmp = s.last_cmp;
                q->last_on_compute = s.cur_compute;
                q->values.push_back({s.seq, q->last_gfx, q->last_cmp});
                while (q->values.size() > 64) q->values.pop_front();
                for (List* l : s.lists) list_unref(l);
                q->subs.pop_front();
                st_submits++;
                moved = true;
            }
        }
    }
    batch_flush();
    sent_cv.notify_all();
}

// ---- the table's sync entries ----
uint64_t nvn_fence() { return sent.load(std::memory_order_acquire); }
uint64_t nvn_fence_q(uint64_t queue) {
    std::lock_guard lk(mu);
    const Queue* q = queue_of(queue);
    return fence_of(q, q->seq);
}
uint64_t nvn_pushed() { return sync_pushed(); }
uint64_t nvn_replayed() { return sync_completed(); }
int nvn_wait(uint64_t fence, uint64_t timeout_ns) {
    const auto t0 = clk::now();
    uint64_t gfx_v = 0, cmp_v = 0;
    {
        std::unique_lock lk(mu);
        if (!fence_value(fence, gfx_v, cmp_v)) {
            if (!timeout_ns) return 0;
            const auto until = t0 + std::chrono::nanoseconds(std::min<uint64_t>(timeout_ns, 3600ull * 1000000000ull));
            if (!sent_cv.wait_until(lk, until, [&] { return fence_value(fence, gfx_v, cmp_v); })) return 0;
        }
    }
    const bool gfx_done = !gfx_v || sync_completed(false) >= gfx_v;
    const bool cmp_done = !cmp_v || sync_completed(true) >= cmp_v;
    if (gfx_done && cmp_done) return readback_drain(), 1;
    if (!timeout_ns) return 0;
    bool ok = true;
    if (!gfx_done) {
        const uint64_t spent = (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(clk::now() - t0).count();
        ok = sync_wait_value(gfx_v, timeout_ns > spent ? timeout_ns - spent : 0, false);
    }
    if (ok && !cmp_done) {
        const uint64_t spent = (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(clk::now() - t0).count();
        ok = sync_wait_value(cmp_v, timeout_ns > spent ? timeout_ns - spent : 0, true);
    }
    if (ok) readback_drain();
    st_cpu_waits.fetch_add(1, std::memory_order_relaxed);
    st_cpu_wait_ns.fetch_add(std::chrono::duration_cast<std::chrono::nanoseconds>(clk::now() - t0).count(), std::memory_order_relaxed);
    return ok ? 1 : 0;
}
/// nvnQueueFinish: everything submitted so far done. A submission held at a wait (for another queue or the CPU) is sent
/// first: the finish waits for the queues to drain, then for the GPU. Nothing held: one look under mu
void nvn_finish() {
    {
        std::unique_lock lk(mu);
        auto drained = [] {
            for (const Queue* q : queues)
                if (!q->subs.empty()) return false;
            return true;
        };
        if (!drained()) {
            st_finish_held.fetch_add(1, std::memory_order_relaxed);
            if (!sent_cv.wait_for(lk, std::chrono::seconds(2), drained)) {
                static std::atomic<int> told{0};
                if (told++ < 4) logf("direct: nvnQueueFinish waits over 2 s for a submission held at a wait");
                sent_cv.wait(lk, drained);
            }
        }
    }
    const uint64_t gv = sent.load(std::memory_order_acquire);
    const uint64_t cv = cmp_sent.load(std::memory_order_acquire);
    if (gv) sync_wait_value(gv, UINT64_MAX, false);
    if (cv) sync_wait_value(cv, UINT64_MAX, true);
    readback_drain();
}
void nvn_event_signal(uint64_t gpu, uint32_t) {   // (the host wrote the value: the queues held at waits may go on)
    st_cpu_signals.fetch_add(1, std::memory_order_relaxed);
    auto lk = lock_mu();
    event_sigs[gpu] = {false, 0, NVN_EVENT_SIGNAL_LOCATION_TOP};
    in_cpu_signal = true;
    progress();
    in_cpu_signal = false;
}

}  // namespace

// for vk_present.cpp
bool gputime_on() { return gt.on; }
void gputime_present_begin(VkCommandBuffer cb, uint32_t& slot) {
    slot = gputime_slot(1);
    gt.write(cb, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, gt.pool, 2 * slot);
}
void gputime_present_end(VkCommandBuffer cb, uint32_t slot) { gt.write(cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, gt.pool, 2 * slot + 1); }
void gputime_read() { gputime_poll(); }
bool gputime_row(double out[3]) {
    std::lock_guard lk(gt.mu);
    if (gt.rows.empty()) return false;
    const auto r = gt.rows.front();
    gt.rows.pop_front();
    out[0] = r[0], out[1] = r[1], out[2] = r[2];
    return true;
}
void gputime_stats(char* out, size_t cap) {
    std::lock_guard lk(gt.mu);
    const double f = gt.presents ? (double)gt.presents : 1;
    std::snprintf(out, cap, "gputime: %lld GPU frames: busy %.3f ms a frame, idle %.3f ms a frame (%.1f gaps a frame, longest %.3f ms)",
                  (long long)gt.presents, gt.busy_ns / 1e6 / f, gt.idle_ns / 1e6 / f, gt.idle_gaps / f, gt.longest_gap / 1e6);
    gt.busy_ns = gt.idle_ns = 0, gt.idle_gaps = 0, gt.presents = 0, gt.longest_gap = 0;
}
std::atomic<int64_t> st_mu_wait_ns{0}, st_mu_waits{0}, st_fence_wait_ns{0};
/// mu taken, its wait counted when it was held
std::unique_lock<std::mutex> lock_mu() {
    std::unique_lock lk(mu, std::try_to_lock);
    if (lk.owns_lock()) return lk;
    const auto t0 = clk::now();
    lk.lock();
    st_mu_wait_ns.fetch_add(std::chrono::duration_cast<std::chrono::nanoseconds>(clk::now() - t0).count(), std::memory_order_relaxed);
    st_mu_waits.fetch_add(1, std::memory_order_relaxed);
    return lk;
}

bool sync_init() {
    gputime_init();
    VkSemaphoreTypeCreateInfo ti{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
    ti.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    si.pNext = &ti;
    if (vkCreateSemaphore(dev.device, &si, nullptr, &timeline) != VK_SUCCESS) {
        logf("direct: no timeline semaphore");
        return false;
    }
    if (dev.has_async_compute && vkCreateSemaphore(dev.device, &si, nullptr, &cmp_timeline) != VK_SUCCESS) {
        logf("direct: no async compute timeline semaphore");
        return false;
    }
    os_thread_release(os_thread_start([](void*) { sender_main(); }, nullptr, 0, "direct sender"));
    readback_init();
    atexit(sender_drain_at_exit);
    return true;
}
void sync_send_handed() { send_handed(); }
uint64_t sync_pushed(bool on_compute) { return (on_compute ? cmp_sent : sent).load(std::memory_order_acquire); }
VkSemaphore timeline_semaphore() { return timeline; }
uint64_t sync_completed(bool on_compute) {
    VkSemaphore sem = on_compute ? cmp_timeline : timeline;
    if (!sem) return UINT64_MAX;
    uint64_t v = 0;
    vkGetSemaphoreCounterValue(dev.device, sem, &v);
    return v;
}
bool sync_wait_value(uint64_t value, uint64_t timeout_ns, bool on_compute) {
    VkSemaphore sem = on_compute ? cmp_timeline : timeline;
    if (!sem || !value) return true;
    VkSemaphoreWaitInfo wi{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
    wi.semaphoreCount = 1;
    wi.pSemaphores = &sem;
    wi.pValues = &value;
    const VkResult r = vkWaitSemaphores(dev.device, &wi, timeout_ns);
    if (r == VK_ERROR_DEVICE_LOST) device_lost("a timeline wait");   // (at once: no further submits)
    return r == VK_SUCCESS;
}
uint64_t sync_send(uint64_t wait_value, const VkCommandBuffer* cbs, uint32_t n) {
    std::lock_guard ok(order_mu);
    const uint64_t v = sent.load(std::memory_order_relaxed) + 1;
    sent.store(v, std::memory_order_release);
    hand_over(false, {Chunk{wait_value, 0, v, 0, n}}, std::vector<VkCommandBuffer>(cbs, cbs + n));
    return v;
}

void sync_age_stats(char* out, size_t cap) {
    std::snprintf(out, cap, "lists handed to the queue 0, 1, 2, 3+ presents after they were begun: %lld %lld %lld %lld; chunks sent to "
                  "the device 0, 1, 2, 3+ presents after their submit: %lld %lld %lld %lld (since the start; a slot's memory goes to "
                  "another target only after more presents than these)", (long long)st_age_submit[0].load(), (long long)st_age_submit[1].load(),
                  (long long)st_age_submit[2].load(), (long long)st_age_submit[3].load(), (long long)st_age_sent[0].load(),
                  (long long)st_age_sent[1].load(), (long long)st_age_sent[2].load(), (long long)st_age_sent[3].load());
}
void sync_stats(char* out, size_t cap, double frames) {
    std::lock_guard lk(mu);
    size_t held_now = 0;
    for (const Queue* q : queues) held_now += q->subs.size();
    const int64_t ns = st_submit_ns.exchange(0), mx = st_submit_max_ns.exchange(0);
    std::snprintf(out, cap, "submits %.1f a frame (%.1f chunks, %.1f of them after an event wait; %.1f command buffers; %.3f ms a frame in gpu_submit on the submitting threads, longest %.3f ms); "
                  "event signals %.1f, waits met %.1f, held at a wait %.1f (longest %.2f ms, %.2f ms a frame in all; ended by the CPU's signal %.1f, by another queue's %.1f; %zu held now), fence waits held %lld, "
                  "reports written by the CPU %.1f, resets on the CPU %.1f, CPU signals %.1f; CPU fence waits %.1f (%.3f ms a frame); submissions waiting for uploads %lld; "
                  "timeline %llu sent, %llu done; vkQueueSubmit2 %.1f a frame, %.3f ms a frame (all threads); waits for the submit lock %.1f a frame (%.3f ms a frame); "
                  "the present's fence wait %.3f ms a frame; sends for the CPU's signals %.1f a frame (%.3f ms a frame); finishes that waited for a held submission %lld",
                  st_submits / frames, st_chunks / frames, st_chunk_waits / frames, st_cbs / frames, ns / 1e6 / frames, mx / 1e6, st_signals / frames, st_waits_met / frames, st_held / frames,
                  st_hold_max_ms, st_hold_ms / frames, st_freed_cpu / frames, st_freed_queue / frames, held_now, (long long)st_fence_held, st_reports / frames, st_resets / frames,
                  st_cpu_signals.exchange(0) / frames, st_cpu_waits.exchange(0) / frames, st_cpu_wait_ns.exchange(0) / 1e6 / frames,
                  (long long)st_upload_waits_gpu, (unsigned long long)sent.load(), (unsigned long long)sync_completed(), st_send_n.exchange(0) / frames, st_send_ns.exchange(0) / 1e6 / frames,
                  st_mu_waits.exchange(0) / frames, st_mu_wait_ns.exchange(0) / 1e6 / frames, st_fence_wait_ns.exchange(0) / 1e6 / frames, st_sig_flush_n / frames, st_sig_flush_ns / 1e6 / frames, (long long)st_finish_held.load());
    st_sig_flush_ns = st_sig_flush_n = 0;
    st_chunks = st_chunk_waits = st_upload_waits_gpu = st_cbs = st_submits = st_held = st_waits_met = st_signals = st_reports = st_resets = st_fence_held = 0;
    st_hold_max_ms = st_hold_ms = 0, st_freed_cpu = st_freed_queue = 0;
}


}  // namespace hsd

using namespace hsd;

// ---- the fences and waits the host calls (renderer/api/rx_nvn.h)
extern "C" {
uint64_t rx_nvn_fence(void) { return hsd::nvn_fence(); }
uint64_t rx_nvn_fence_q(uint64_t queue) { return hsd::nvn_fence_q(queue); }
uint64_t rx_nvn_pushed(void) { return hsd::nvn_pushed(); }
uint64_t rx_nvn_replayed(void) { return hsd::nvn_replayed(); }
int rx_nvn_wait(uint64_t fence, uint64_t timeout_ns) { return hsd::nvn_wait(fence, timeout_ns); }
void rx_nvn_finish(void) { hsd::nvn_finish(); }
void rx_nvn_event_signal(uint64_t gpu, uint32_t value) { hsd::nvn_event_signal(gpu, value); }
}

extern "C" void gpu_submit(uint64_t queue, void* const* lists, uint32_t n) {
    const auto t0 = clk::now();
    Sub s;
    s.lists.reserve(n);
    for (uint32_t i = 0; i < n; i++) {
        if (!lists[i]) continue;
        list_submitted((List*)lists[i]);
        List* l = list_for_submit((List*)lists[i]);
        list_ref(l);
        if (l->slot && l->slot->frame != UINT64_MAX)
            st_age_submit[std::min<uint64_t>(present_count() - std::min(present_count(), l->slot->frame), 3)].fetch_add(1, std::memory_order_relaxed);
        draw_list_submitted(l);   // (M2b: the deferred binds' handles as the game's arrays hold them now)
        compute_list_submitted(l);   // (M4a: and the dispatches')
        s.lists.push_back(l);
        query_readbacks(l, s.readbacks);
        list_items(l, s.items, s.slots, dump_recording() ? &s.dumps : nullptr);
    }
    s.frame = present_count();
    for (const SubItem& it : s.items)
        if (it.cb) { s.cur_compute = it.on_compute; break; }
    if (dlist_enabled()) dlist_submit(queue, s.lists);   // (debug.dlist)
    {
        auto lk = lock_mu();
        Queue* q = queue_of(queue);
        static const bool cap = dbg(SET_DBG_CAPTURE);   // (debug.capture= an immediate list's submit, and what the queues hold)
        bool imm = false, drawn = false;
        struct R { static bool any(const List* l, int d) {
            if (l->cap_drawn) return true;
            if (d > 8) return false;
            for (const FrameOp& o : l->ops) if (o.kind == FrameOpKind::Call && o.callee && any(o.callee, d + 1)) return true;
            for (const Seg& g : l->segs) if (g.callee && any(g.callee, d + 1)) return true;
            return false;
        } };
        if (cap) for (const List* l : s.lists) imm |= l->info.kind == GPU_LIST_IMMEDIATE, drawn |= R::any(l, 0);
        if (cap && drawn) logf("capture: a list that renders the 543x306 target submitted on queue %u at present %llu", q->index,
                               (unsigned long long)present_count());
        if (cap && imm) {
            char b[256];
            int k = 0;
            for (const Queue* x : queues)
                k += std::snprintf(b + k, k < (int)sizeof b ? sizeof b - k : 0, " q%u %zu", x->index, x->subs.size());
            logf("capture: immediate list submitted on queue %u at present %llu; not sent yet per queue:%s", q->index,
                 (unsigned long long)present_count(), b);
        }
        s.seq = ++q->seq;
        s.wait_fences.swap(q->wait_fences);
        q->subs.push_back(std::move(s));
        progress();
    }
    const int64_t ns = std::chrono::duration_cast<std::chrono::nanoseconds>(clk::now() - t0).count();
    st_submit_ns.fetch_add(ns, std::memory_order_relaxed);
    for (int64_t m = st_submit_max_ns.load(); ns > m && !st_submit_max_ns.compare_exchange_weak(m, ns);) {}
}

namespace hsd {
/// A present in its queue's order (the queue gpu_present_queue named on this thread; none: at once)
void sync_present(const nvn_tex* t, const int crop[4]) {
    Sub s;
    s.present = true;
    if (t) s.tex = *t;
    else s.tex.gpu = 0;
    for (int i = 0; i < 4; i++) s.crop[i] = crop ? crop[i] : 0;
    auto lk = lock_mu();
    if (!present_queue) return present_run(s.tex, s.crop);
    Queue* q = queue_of(present_queue);
    present_queue = 0;
    q->subs.push_back(std::move(s));
    progress();
}
}  // namespace hsd

extern "C" void gpu_present_queue(uint64_t queue) { present_queue = queue; }

extern "C" void gpu_queue_wait_fence(uint64_t queue, uint64_t fence) {
    std::lock_guard lk(mu);
    Queue* q = queue_of(queue);
    q->wait_fences.push_back(fence);
}
