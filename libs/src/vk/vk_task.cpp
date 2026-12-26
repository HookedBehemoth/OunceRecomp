// The task stage as a compute step (vk_task.h).
#include <algorithm>
#include <cstdlib>
#include <vector>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>

#include "host/host_Log.h"
#include "vk_check.h"
#include "vk_cmd.h"
#include "vk_draw.h"
#include "vk_pool.h"
#include "vk_marks.h"
#include "vk_memlog.h"
#include "vk_passtime.h"
#include "vk_pstats.h"
#include "vk_pass.h"
#include "vk_shader.h"
#include "vk_task.h"
#include "vk_span.h"
#include <shaders/task_prep_spv.h>

namespace vk {

/// A frame's task pool: the maps and payload areas of all threads' indirect draws, taken by the GPU (the prep step's atomic on
/// word 0); word 1 counts the draws that did not fit, word 2 those past a dispatch. Another frame's once the GPU is past it
struct TaskPool {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    uint8_t* map = nullptr;
    VkDeviceAddress address = 0;
    uint64_t bytes = 0;
    uint64_t frame = 0;
    std::vector<CmdSlot*> slots;   // whose draws of that frame take from it
};

namespace {

constexpr uint64_t kPoolFirst = 16ull << 20, kPoolMost = 512ull << 20;
constexpr uint32_t kHeader = 64;

enum {
    T_DIRECT, T_INDIRECT, T_INLINE, T_JOB, T_POOLS, T_GROWN, T_REFUSED, T_COUNT
};
const char* const kNames[T_COUNT] = {"direct draws' task steps", "indirect draws' task steps (with a prep step)", "of them inline (a rendering ended)",
                                     "of them in a job's task step", "task pools made", "task pools grown", "indirect draws refused by a full pool (no task workgroup)"};
std::atomic<int64_t> st[T_COUNT], st_task_groups{0};
void count(int k, int64_t n = 1) { st[k].fetch_add(n, std::memory_order_relaxed); }

std::once_flag once;
PFN_vkCmdDispatch pDispatch = nullptr;
PFN_vkCmdDispatchIndirect pDispatchIndirect = nullptr;
PFN_vkCmdUpdateBuffer pUpdateBuffer = nullptr;
VkShaderEXT prep = VK_NULL_HANDLE;
uint32_t max_tasks = 65535, max_groups = 65535;
bool ready = false;

void init() {
    std::call_once(once, [] {
        pDispatch = (PFN_vkCmdDispatch)vkGetDeviceProcAddr(dev.device, "vkCmdDispatch");
        pDispatchIndirect = (PFN_vkCmdDispatchIndirect)vkGetDeviceProcAddr(dev.device, "vkCmdDispatchIndirect");
        pUpdateBuffer = (PFN_vkCmdUpdateBuffer)vkGetDeviceProcAddr(dev.device, "vkCmdUpdateBuffer");
        max_tasks = dev.props.limits.maxComputeWorkGroupCount[0];
        VkPhysicalDeviceMeshShaderPropertiesEXT mp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_PROPERTIES_EXT};
        VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
        p2.pNext = &mp;
        vkGetPhysicalDeviceProperties2(dev.physical, &p2);
        max_groups = std::min(mp.maxMeshWorkGroupCount[0], mp.maxMeshWorkGroupTotalCount);
        VkShaderCreateInfoEXT ci{VK_STRUCTURE_TYPE_SHADER_CREATE_INFO_EXT};
        pool_shader_layout(ci);
        ci.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        ci.codeType = VK_SHADER_CODE_TYPE_SPIRV_EXT;
        ci.codeSize = sizeof task_prep_spv;
        ci.pCode = task_prep_spv;
        ci.pName = "main";
        const VkResult r = vkCreateShadersEXT(dev.device, 1, &ci, nullptr, &prep);
        if (r == VK_SUCCESS) object_made(1, "the task prep shader");
        ready = r == VK_SUCCESS && pDispatch && pDispatchIndirect && pUpdateBuffer;
        if (!ready) logf("direct: task steps: the prep step was not made (%d): indirect task+mesh draws are skipped", (int)r);
    });
}

std::mutex pools_mu;
// (never destroyed: threads record until the process ends)
std::vector<std::unique_ptr<TaskPool>>& pools = *new std::vector<std::unique_ptr<TaskPool>>;
uint64_t pool_bytes = kPoolFirst;   // a pool's size: twice the most a frame took, so that it grows before a draw finds no room

void pool_make(TaskPool& p) {
    if (!mapped_buffer(pool_bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, p.buffer, p.memory, p.map, p.address, MO_TASK))
        host::Fatal("no memory for a task pool of %llu MB", (unsigned long long)(pool_bytes >> 20));
    object_made(2, "a task pool buffer");
    p.bytes = pool_bytes;
    count(T_POOLS);
}

/// No list with its frame's draws is alive, and the GPU has run all that were sent
bool pool_done(const TaskPool& p) {
    return std::ranges::all_of(p.slots, [&](const CmdSlot* s) {
        return s->frame.load(std::memory_order_acquire) != p.frame ||
               (s->live.load(std::memory_order_acquire) == 0 && sync_completed(s->on_compute) >= s->value.load(std::memory_order_acquire));
    });
}

/// What its frame's draws took, read; its size from it, and empty again
void pool_reset(TaskPool& p) {
    uint32_t w[3];
    std::memcpy(w, p.map, sizeof w);
    const int64_t used = (int64_t)w[0] * 4;
    memlog::NoteUse(memlog::gauges.taskMost, memlog::gauges.taskUsed, used);
    if (w[2]) host::Fatal("%u indirect task+mesh draws have more task workgroups than the %u that a dispatch holds", w[2], max_tasks);
    if (w[1]) {   // (what an indirect draw needs is known only once the GPU has read its record: those draws are missing in that frame)
        if (p.bytes >= kPoolMost)
            host::Fatal("%u indirect task+mesh draws found no room in a task pool of %llu MB, the largest there is", w[1], (unsigned long long)(p.bytes >> 20));
        logf("direct: error: %u indirect task+mesh draws were left out of a frame: its task pool of %llu MB was full (%lld bytes used); it grows", w[1],
             (unsigned long long)(p.bytes >> 20), (long long)used);
        strict_event(kNames[T_REFUSED], "%u draws refused by a pool of %llu MB (its use %lld bytes)", w[1], (unsigned long long)(p.bytes >> 20), (long long)used);
        count(T_REFUSED, w[1]);
        pool_bytes = std::max(pool_bytes, p.bytes * 2);   // (one draw past the whole pool is not in its use)
    }
    while (pool_bytes < kPoolMost && (uint64_t)used * 2 > pool_bytes) pool_bytes *= 2;
    if (p.bytes < pool_bytes) {
        mapped_buffer_free(p.buffer, p.memory, MO_TASK);
        pool_make(p);
        count(T_GROWN);
    }
    std::memset(p.map, 0, kHeader);
}

/// The pool of the slot's frame
TaskPool* pool_of(CmdSlot* slot) {
    if (slot->task) return slot->task;
    const uint64_t frame = slot->frame.load(std::memory_order_relaxed);
    const std::lock_guard lk(pools_mu);
    TaskPool* free = nullptr;
    for (const auto& p : pools) {
        if (p->frame == frame) {
            p->slots.push_back(slot);
            return slot->task = p.get();
        }
        if (!free && p->frame + 1 < frame && pool_done(*p)) free = p.get();   // (the last frame's threads may still take from theirs)
    }
    if (free) {
        pool_reset(*free);
    } else {
        free = pools.emplace_back(std::make_unique<TaskPool>()).get();
        pool_make(*free);
        std::memset(free->map, 0, kHeader);
    }
    free->frame = frame;
    free->slots.assign(1, slot);
    return slot->task = free;
}

void pipeline_barrier(VkCommandBuffer cb, VkPipelineStageFlags2 src, VkAccessFlags2 src_access, VkPipelineStageFlags2 dst, VkAccessFlags2 dst_access) {
    VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    b.srcStageMask = src, b.srcAccessMask = src_access, b.dstStageMask = dst, b.dstAccessMask = dst_access;
    VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    d.memoryBarrierCount = 1, d.pMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cb, &d);
}

}  // namespace

void task_barrier(VkCommandBuffer cb, bool to_draw) {
    if (to_draw)   // (the headers' groups, the maps and payloads: the mesh draw's indirect arguments and its mesh stage's reads)
        pipeline_barrier(cb, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                         VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_2_MESH_SHADER_BIT_EXT,
                         VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
    else   // (the headers' reset (an update: the clear stage, in ALL_TRANSFER) and the prep steps' words: the task dispatches' indirect arguments and their reads, atomics)
        pipeline_barrier(cb, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                         VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                         VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                         VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
}

bool task_step(List* l, const DrawProg& p, bool indirect, uint64_t rec, uint32_t first, uint32_t count_, uint8_t* push, VkBuffer& hb,
               VkDeviceSize& ho, const char*& why) {
    init();
    if (!ready) return why = "the task step's functions or prep step not made", false;
    if (!p.ts || !p.task_threads) return why = "no task shader object", false;
    const uint32_t threads = p.task_threads, pw = p.task_payload_words;
    VkDeviceAddress rec_addr = 0;
    TaskPool* pool = nullptr;
    if (indirect) {
        rec_addr = memory_address(l, MU_TASK_RECORD, rec, 16);
        pool = pool_of(l->slot);
    }
    // (the header, and a direct draw's map and payload area after it)
    uint32_t tasks = 0, groups = 0;
    if (!indirect) {
        if (count_ > max_tasks) return why = "more task workgroups than a dispatch holds", false;
        tasks = count_;
        groups = (uint32_t)std::min<uint64_t>((uint64_t)tasks * threads, max_groups);
    }
    const uint64_t bytes = kHeader + 4ull * groups + 4ull * tasks * pw;
    if (bytes > kArenaMost) return why = "its map and payloads past an arena block", false;
    uint8_t* map;
    VkDeviceAddress ha;
    draw_arena_buffer(l->slot, (uint32_t)bytes, map, ha, hb, ho);
    task_last_header = map;   // (debug.marks dumps it with its draw)
    uint32_t h[16]{};
    h[1] = h[2] = 1;
    if (!indirect) {
        const VkDeviceAddress m = ha + kHeader, pa = m + 4ull * groups;
        h[4] = (uint32_t)m, h[5] = (uint32_t)(m >> 32), h[6] = (uint32_t)pa, h[7] = (uint32_t)(pa >> 32);
        h[8] = groups, h[9] = tasks, h[10] = tasks;
    }
    h[11] = h[12] = 1;
    h[13] = pw, h[14] = threads;
    std::memcpy(map, h, sizeof h);
    // (the task stage's push data: the draw's, the header's address in the fallback's members (Eden's task reads its first
    // from MESH_FIRST_PUSH_OFFSET and, its indirect input being 0, a word of the records' address it does not use))
    {
        const uint64_t zero = 0;
        std::memcpy(push + 56, &first, 4);
        std::memcpy(push + 64, &ha, 8), std::memcpy(push + 72, &ha, 8), std::memcpy(push + 80, &zero, 8);
    }
    // (where it is recorded: a job's task step, or the list's own command buffer outside its rendering)
    VkCommandBuffer pre, task;
    const bool job = l->secondary;
    if (job) {
        if (!l->task_open) {
            l->task_pre = cmd_secondary_plain(l->slot), l->task_cb = cmd_secondary_plain(l->slot), l->task_open = true;
            pool_bind(l->task_pre, VK_PIPELINE_BIND_POINT_COMPUTE), pool_bind(l->task_cb, VK_PIPELINE_BIND_POINT_COMPUTE);
        }
        pre = l->task_pre, task = l->task_cb;
    } else {
        pre = task = pass_outside(l);
        pool_bind(pre, VK_PIPELINE_BIND_POINT_COMPUTE);
    }
    static const uint32_t reset[4] = {0, 1, 1, 0};
    pUpdateBuffer(pre, hb, ho, sizeof reset, reset);   // (a list run again: its groups counted again from 0)
    const VkShaderStageFlagBits cs = VK_SHADER_STAGE_COMPUTE_BIT;
    if (indirect) {
        struct Push {
            VkDeviceAddress header, record, pool;
            uint32_t pool_words, max_tasks, max_groups, threads, payload_words;
        } pp{ha, rec_addr, pool->address, (uint32_t)std::min<uint64_t>((pool->bytes - kHeader) / 4, 0xFFFFFFFFull), max_tasks, max_groups,
             threads, pw};
        vkCmdBindShadersEXT(pre, 1, &cs, &prep);
        pool_push(pre, &pp, sizeof pp);
        const CommandSpan prep_span = command_begin(pre, "task prep step", p.key, l->kind(), 0, 0, nullptr);
        pDispatch(pre, 1, 1, 1);
        command_end(pre, prep_span);
    }
    if (!job) task_barrier(pre, false);
    vkCmdBindShadersEXT(task, 1, &cs, &p.ts);
    pool_push(task, push, p.push_bytes);
    PstatWhat w;
    if (pstats_on()) {
        w.what = indirect ? "task step indirect" : "task step", w.key = p.key, w.codes[0] = p.codes[0], w.codes[1] = p.codes[1];
        w.codes[2] = p.task_code, w.kind = l->kind(), w.count = tasks, w.instances = threads;
    }
    const CommandSpan span = command_begin(task, indirect ? "task step indirect" : "task step", p.key, l->kind(), tasks, threads,
                                           pstats_on() ? &w : nullptr);
    if (indirect) pDispatchIndirect(task, hb, ho + 40);
    else pDispatch(task, tasks, 1, 1);
    command_end(task, span);
    if (!job) {
        task_barrier(task, true);
        if (passtime_on()) {
            PassLabel pl;
            pl.what = PT_TASK, pl.kind = l->kind(), pl.rt = (uint32_t)l->pass.set_rt_at, pl.prog = p.key;
            passtime_end(task, pl);
        }
        pass_resume(l);
    }
    count(indirect ? T_INDIRECT : T_DIRECT);
    count(job ? T_JOB : T_INLINE);
    st_task_groups.fetch_add(tasks, std::memory_order_relaxed);
    return true;
}

void task_list_end(List* l) {
    if (!l->task_open) return;
    vkEndCommandBuffer(l->task_pre), vkEndCommandBuffer(l->task_cb);
    l->task_open = false;
}

}  // namespace vk
