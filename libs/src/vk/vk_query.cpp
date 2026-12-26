// Reports and render conditions on the GPU (vk_query.h has the rules).
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <mutex>

#include "guest/guest_Clock.h"
#include "host/host_Log.h"
#include "vk_check.h"
#include "os.h"
#include "vk_cmd.h"
#include "vk_compute.h"
#include "vk_counters.h"
#include "vk_draw.h"
#include "vk_pool.h"
#include "vk_query.h"
#include "vk_address_map.h"
#include <shaders/report_resolve_spv.h>

namespace hsd {

constexpr uint32_t kRecs = 4096, kOcc = 4096, kSegs = 4;
struct Rec {   // (report_resolve.comp's)
    uint64_t addr;
    uint32_t kind, n;
};
static_assert(sizeof(Rec) == 16);
constexpr uint32_t kInRegion = 0x80000000u;   // (of kind: the resolve program writes the report at its address too)
/// A block of a command slot's queries and report records. A slot has one, and another when its lists take more: a frame whose
/// passes are all recorded by one thread (the first of a scene, no pass key known) needs about 5970 in Kokiri Forest
struct QSlot {
    VkQueryPool occ = VK_NULL_HANDLE, ts = VK_NULL_HANDLE;
    VkBuffer buf = VK_NULL_HANDLE;
    Mem* mem = nullptr;
    uint8_t* map = nullptr;
    VkDeviceAddress addr = 0;
    uint32_t recs = 0, occs = 0;   // (used since the reset: the owner thread's alone)
    QSlot* next = nullptr;
    Rec* rec() const { return (Rec*)map; }
    static constexpr VkDeviceSize kOccAt = sizeof(Rec) * kRecs, kTsAt = kOccAt + 8 * kSegs * kRecs, kOutAt = kTsAt + 8 * kRecs,
                                  kBytes = kOutAt + 16 * kRecs;   // (occ: kSegs results a record; out: its 16 bytes, for guest memory)
};
/// An occlusion query: its block and its index there
struct Query {
    QSlot* q;
    uint32_t i;
};
/// A report waiting to be written: its record, and the queries it sums
struct Pend {
    QSlot* q;
    uint32_t rec, n;
    Query occ[kSegs];
};
struct ListQuery {
    bool counting = false;   // (a samples-passed reset seen: the counter runs)
    bool has_ops = false;    // (it begins queries of its own: a job like that is not executed inside its caller's query)
    int32_t open = -1;       // (the occlusion query active in the command buffer now)
    QSlot* open_q = nullptr;
    Query segs[kSegs]{};
    uint32_t nsegs = 0;   // (the queries since the reset, ended)
    bool over = false;                   // (more stretches than kSegs since the reset)
    bool clobbered = false;              // (a job with counters of its own ran since the reset: NVN's counter is the job's then)
    std::vector<Pend> pend;
    std::vector<std::pair<QSlot*, uint32_t>> written;   // (the records its resolve steps write: copied out at each submission's end)
    bool cond_want = false, cond_on = false;   // (a condition set; begun in the command buffer)
    uint64_t cond_addr = 0;
    int32_t cond_mode = 0;
};

namespace {

PFN_vkCreateQueryPool pCreateQueryPool;
PFN_vkResetQueryPool pResetQueryPool;
PFN_vkCmdBeginQuery pBeginQuery;
PFN_vkCmdEndQuery pEndQuery;
PFN_vkCmdWriteTimestamp2 pWriteTimestamp2;
PFN_vkCmdCopyQueryPoolResults pCopyResults;
PFN_vkCmdDispatch pDispatch;
PFN_vkCmdBeginConditionalRenderingEXT pBeginCond;
PFN_vkCmdEndConditionalRenderingEXT pEndCond;
PFN_vkGetCalibratedTimestampsKHR pCalibrated;

VkShaderEXT resolve = VK_NULL_HANDLE;
std::atomic<uint64_t> cal_dev{0};
std::atomic<double> cal_host{0}, cal_scale{0};

enum {
    Q_REPORTS, Q_SAMPLES, Q_TIMESTAMP, Q_TOP, Q_OTHER, Q_RESETS, Q_RESETS_OTHER, Q_QUERIES, Q_STRETCHES, Q_NO_RESET,
    Q_SUMMED, Q_WRITTEN, Q_FLUSHES, Q_DISPATCHES, Q_IN_JOB,
    Q_CONDS, Q_COND_JOB, Q_COND_BEGUN, Q_COND_DRAWS, Q_COND_CLEARS, Q_COND_PENDING,
    Q_COND_AT_EXEC, Q_EXEC_COUNTING, Q_EXEC_OWN, Q_JOB_PENDING_LEFT, Q_CLOBBERED, Q_COUNT
};
const char* const kNames[Q_COUNT] = {
    "reports", "samples passed", "timestamp", "timestamp (top)", "other types", "resets of samples passed", "resets of other types",
    "occlusion queries", "stretches ended at a rendering's end", "samples reports with no reset in their list",
    "reports summing stretches", "reports written by the GPU",
    "flushes", "resolve dispatches", "reports in job secondaries", "conditions", "of them in job secondaries",
    "conditions begun", "gated draws", "gated clears", "conditions on a report not written yet in their list",
    "jobs executed under their caller's condition", "jobs executed in a counting rendering",
    "jobs with counters of their own executed in a counting rendering", "job reports never executed", "reports after a job with counters of its own since their reset (not NVN's value)"};
struct QueryStats;
ThreadCounters<QueryStats, Q_COUNT> st;
void count(int k, int64_t n = 1) {
    st.add(k, n);
    // (a report that is not NVN's value or whose job was never executed, and a condition on a report that is not written yet: strict's events)
    if (strict_on() && (k == Q_JOB_PENDING_LEFT || k == Q_CLOBBERED || k == Q_COND_PENDING))
        strict_event(kNames[k], "%lld at present %llu", (long long)n, (unsigned long long)present_count());
}

ListQuery& qx(List* l) {
    if (!l->qctx) l->qctx = new ListQuery;
    return *l->qctx;
}

QSlot* make_block() {
    QSlot* n = new QSlot;
    VkQueryPoolCreateInfo pi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
    pi.queryType = VK_QUERY_TYPE_OCCLUSION, pi.queryCount = kOcc;
    VkResult r = pCreateQueryPool(dev.device, &pi, nullptr, &n->occ);
    pi.queryType = VK_QUERY_TYPE_TIMESTAMP, pi.queryCount = kRecs;
    if (r == VK_SUCCESS) r = pCreateQueryPool(dev.device, &pi, nullptr, &n->ts);
    void* map = nullptr;
    if (r != VK_SUCCESS || !mem_buffer(QSlot::kBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                                          VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, true, n->buf, n->mem, &map, MO_QUERY) || !map) {
        logf("direct: a command slot's query pools or report buffer not made");
        host::FlushLog();
        abort();
    }
    object_made(2, "a command slot's query pools and report buffer");
    n->map = (uint8_t*)map;
    VkBufferDeviceAddressInfo ai{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
    ai.buffer = n->buf;
    n->addr = vkGetBufferDeviceAddress(dev.device, &ai);
    pResetQueryPool(dev.device, n->occ, 0, kOcc);
    pResetQueryPool(dev.device, n->ts, 0, kRecs);
    static std::atomic<int> told{0};
    if (present_count() > 1200 && told++ < 8) logf("direct: query pools made for a command slot at present %llu", (unsigned long long)present_count());
    return n;
}
/// The list's slot's block with room for a query and a record
QSlot* slot_of(List* l) {
    QSlot** at = &l->slot->q;
    int blocks = 1;
    for (; *at && ((*at)->occs == kOcc || (*at)->recs == kRecs); at = &(*at)->next) blocks++;
    if (*at) return *at;
    if (blocks > 1) logf("direct: a command slot has %d blocks of queries at present %llu", blocks, (unsigned long long)present_count());
    return *at = make_block();
}

void cond_end(ListQuery& x, VkCommandBuffer cb) {
    if (x.cond_on) pEndCond(cb), x.cond_on = false;
}
/// The open stretch ended (kept: true, it counts into the reports after it)
void stretch_end(ListQuery& x, VkCommandBuffer cb, bool keep) {
    if (x.open < 0) return;
    pEndQuery(cb, x.open_q->occ, (uint32_t)x.open);
    if (keep) {
        if (x.nsegs < kSegs) x.segs[x.nsegs++] = {x.open_q, (uint32_t)x.open};
        else x.over = true;
    }
    x.open = -1, x.open_q = nullptr;
}

void report(List* l, ListQuery& x, nn::gfx::CounterType type, uint64_t addr, bool rendering, CmdOf cmd) {
    count(Q_REPORTS);
    count(type == nn::gfx::CounterType::SamplesPassed ? Q_SAMPLES : type == nn::gfx::CounterType::Timestamp ? Q_TIMESTAMP
                                                  : type == nn::gfx::CounterType::TimestampTop ? Q_TOP : Q_OTHER);
    if (l->secondary) count(Q_IN_JOB);
    if (!l->rec) return;   // (a job with no secondary: pass_call says so)
    if (addr & 7) host::Fatal("a counter is reported to %#llx, which is not aligned to 8 bytes", (unsigned long long)addr);
    VkCommandBuffer cb = cmd(l);
    QSlot* q = slot_of(l);
    const uint32_t ri = q->recs++;
    Rec& r = q->rec()[ri];
    r.addr = addr, r.kind = (uint32_t)type | (memory_holds(addr, 16) ? kInRegion : 0), r.n = 0;
    Pend p{q, ri, 0, {}};
    if (type == nn::gfx::CounterType::SamplesPassed) {
        stretch_end(x, cb, true);   // (the counter goes on: the next draw opens the next stretch)
        if (!x.counting) count(Q_NO_RESET);
        if (x.nsegs > 1) count(Q_SUMMED);
        if (x.over) host::Fatal("a report counts the samples of more than %u renderings", kSegs);
        if (x.clobbered) count(Q_CLOBBERED);
        r.n = p.n = x.nsegs;
        std::copy_n(x.segs, x.nsegs, p.occ);
    }
    const VkPipelineStageFlags2 stage = type == nn::gfx::CounterType::TimestampTop ? VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT : VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    pWriteTimestamp2(cb, stage, q->ts, ri);
    x.pend.push_back(p);
    if (!rendering && !l->secondary) query_flush(l, cmd);   // (outside a rendering: written here, in the list's order)
}

}  // namespace

namespace {
void calibrate() {
    VkCalibratedTimestampInfoKHR ti[2] = {{VK_STRUCTURE_TYPE_CALIBRATED_TIMESTAMP_INFO_KHR}, {VK_STRUCTURE_TYPE_CALIBRATED_TIMESTAMP_INFO_KHR}};
    ti[0].timeDomain = VK_TIME_DOMAIN_DEVICE_KHR, ti[1].timeDomain = VK_TIME_DOMAIN_CLOCK_MONOTONIC_KHR;
    uint64_t t[2], dev_max = 0;
    const int64_t a = os_now_ns();   // (CLOCK_MONOTONIC, the time domain asked for)
    const uint64_t h = guest::GetTick() * 32;   // (the guest's tick clock in ns, as nvnDeviceGetCurrentTimestampInNanoseconds)
    const int64_t z = os_now_ns();
    if (const VkResult r = pCalibrated(dev.device, 2, ti, t, &dev_max); r != VK_SUCCESS)
        host::Fatal("the GPU's clock cannot be read (VkResult %d)", (int)r);
    const double mono_at_h = ((double)a + (double)z) / 2;
    const double host_ns = (double)h + ((double)t[1] - mono_at_h);   // (the device timestamp's moment on the guest clock)
    cal_host.store(host_ns * 12 / 625, std::memory_order_relaxed);   // (counter ticks: 19.2 MHz)
    cal_scale.store(dev.props.limits.timestampPeriod * 12.0 / 625, std::memory_order_relaxed);
    cal_dev.store(t[0], std::memory_order_release);
}
}  // namespace

void query_device_created() {
#define L(f, t, n) p##f = (t)vkGetDeviceProcAddr(dev.device, n)
    L(CreateQueryPool, PFN_vkCreateQueryPool, "vkCreateQueryPool");
    L(ResetQueryPool, PFN_vkResetQueryPool, "vkResetQueryPool");
    L(BeginQuery, PFN_vkCmdBeginQuery, "vkCmdBeginQuery");
    L(EndQuery, PFN_vkCmdEndQuery, "vkCmdEndQuery");
    L(WriteTimestamp2, PFN_vkCmdWriteTimestamp2, "vkCmdWriteTimestamp2");
    L(Dispatch, PFN_vkCmdDispatch, "vkCmdDispatch");
#undef L
    pCopyResults = (PFN_vkCmdCopyQueryPoolResults)vkGetDeviceProcAddr(dev.device, "vkCmdCopyQueryPoolResults");
    pBeginCond = (PFN_vkCmdBeginConditionalRenderingEXT)vkGetDeviceProcAddr(dev.device, "vkCmdBeginConditionalRenderingEXT");
    pEndCond = (PFN_vkCmdEndConditionalRenderingEXT)vkGetDeviceProcAddr(dev.device, "vkCmdEndConditionalRenderingEXT");
    pCalibrated = (PFN_vkGetCalibratedTimestampsKHR)vkGetDeviceProcAddr(dev.device, "vkGetCalibratedTimestampsKHR");
    VkShaderCreateInfoEXT ci{VK_STRUCTURE_TYPE_SHADER_CREATE_INFO_EXT};
    pool_shader_layout(ci);
    ci.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    ci.codeType = VK_SHADER_CODE_TYPE_SPIRV_EXT;
    ci.codeSize = sizeof report_resolve_spv;
    ci.pCode = report_resolve_spv;
    ci.pName = "main";
    if (const VkResult r = vkCreateShadersEXT(dev.device, 1, &ci, nullptr, &resolve); r != VK_SUCCESS)
        host::Fatal("the report resolve shader was not made (VkResult %d)", (int)r);
    object_made(1, "the report resolve shader");
    calibrate();
    logf("direct: reports and conditions on the GPU: timestamp period %.3f ns", dev.props.limits.timestampPeriod);
}

void query_slot_reset(QSlot* q) {
    for (const QSlot* b = q; b; b = b->next)
        if (b->recs) {   // (the records' last values out before the slot's next work writes them)
            readback_drain();
            break;
        }
    for (; q; q = q->next) {
        if (q->occs) pResetQueryPool(dev.device, q->occ, 0, q->occs);
        if (q->recs) pResetQueryPool(dev.device, q->ts, 0, q->recs);
        q->occs = q->recs = 0;
    }
}

void query_reset_counter(List* l, nn::gfx::CounterType type) {
    ListQuery& x = qx(l);
    if (type != nn::gfx::CounterType::SamplesPassed) return count(Q_RESETS_OTHER);
    count(Q_RESETS);
    x.has_ops = true;
    if (x.open >= 0) stretch_end(x, l->cur, false);   // (its samples are not counted)
    x.counting = true, x.nsegs = 0, x.over = false, x.clobbered = false;
}

void query_report_counter(List* l, nn::gfx::CounterType type, uint64_t addr, bool rendering, CmdOf cmd) {
    ListQuery& x = qx(l);
    if (type == nn::gfx::CounterType::SamplesPassed) x.has_ops = true;
    report(l, x, type, addr, rendering, cmd);
}

void query_set_render_enable_conditional(List* l, int mode, uint64_t addr) {
    ListQuery& x = qx(l);
    count(Q_CONDS);
    if (l->secondary) count(Q_COND_JOB);
    if (x.cond_on && l->cur) cond_end(x, l->cur);
    x.cond_want = true, x.cond_addr = addr, x.cond_mode = mode;
    for (const Pend& p : x.pend)
        if (p.q->rec()[p.rec].addr == addr) {
            count(Q_COND_PENDING);
            break;
        }
}

void query_set_render_enable(List* l) {
    ListQuery& x = qx(l);
    if (x.cond_on && l->cur) cond_end(x, l->cur);
    x.cond_want = false;
}

void query_draw(List* l, VkCommandBuffer cb) {
    if (!l->qctx) return;
    ListQuery& x = *l->qctx;
    if (x.counting && x.open < 0) {
        QSlot* q = slot_of(l);
        x.open = (int32_t)q->occs++, x.open_q = q;
        pBeginQuery(cb, q->occ, (uint32_t)x.open, VK_QUERY_CONTROL_PRECISE_BIT);
        count(Q_QUERIES);
    }
    query_condition(l, cb);
}

void query_condition(List* l, VkCommandBuffer cb) {
    if (!l->qctx) return;
    ListQuery& x = *l->qctx;
    if (x.cond_want && !x.cond_on) {
        VkBuffer b;
        VkDeviceSize off;
        memory_span(l, MU_CONDITION, x.cond_addr, 4, b, off);
        VkConditionalRenderingBeginInfoEXT bi{VK_STRUCTURE_TYPE_CONDITIONAL_RENDERING_BEGIN_INFO_EXT};
        bi.buffer = b, bi.offset = off;
        bi.flags = x.cond_mode == 0 ? VK_CONDITIONAL_RENDERING_INVERTED_BIT_EXT : 0;   // (render when equal to 0 / not)
        pBeginCond(cb, &bi);
        x.cond_on = true;
        count(Q_COND_BEGUN);
    }
    if (x.cond_want) count(Q_COND_DRAWS);
}

bool query_cond_wanted(const List* l) { return l->qctx && l->qctx->cond_want; }

void query_suspend(List* l, VkCommandBuffer cb) {
    if (!l->qctx || !cb) return;
    ListQuery& x = *l->qctx;
    cond_end(x, cb);
    if (x.open >= 0) stretch_end(x, cb, true), count(Q_STRETCHES);
}

void query_flush(List* l, CmdOf cmd) {
    if (!l->qctx || l->qctx->pend.empty() || l->secondary) return;
    ListQuery& x = *l->qctx;
    VkCommandBuffer cb = cmd(l);
    count(Q_FLUSHES);
    // (the queries' results into their records' places: a copy for each run of records and queries that go up by one together)
    std::sort(x.pend.begin(), x.pend.end(), [](const Pend& a, const Pend& b) { return a.q != b.q ? a.q < b.q : a.rec < b.rec; });
    const auto copy = [cb](VkQueryPool pool, uint32_t first, uint32_t n, const Pend& to, VkDeviceSize at, VkDeviceSize stride) {
        pCopyResults(cb, pool, first, n, to.q->buf, at + stride * to.rec, stride, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
    };
    const size_t count_of = x.pend.size();
    for (size_t i = 0; i < count_of;) {
        const Pend& a = x.pend[i];
        size_t j = i + 1;
        while (j < count_of && x.pend[j].q == a.q && x.pend[j].rec == a.rec + (j - i)) j++;
        copy(a.q->ts, a.rec, (uint32_t)(j - i), a, QSlot::kTsAt, 8);
        i = j;
    }
    for (uint32_t k = 0; k < kSegs; k++)
        for (size_t i = 0; i < count_of;) {
            const Pend& a = x.pend[i];
            size_t j = i + 1;
            if (k < a.n) {
                const auto follows = [&](const Pend& b, uint32_t d) {
                    return b.q == a.q && b.rec == a.rec + d && k < b.n && b.occ[k].q == a.occ[k].q && b.occ[k].i == a.occ[k].i + d;
                };
                while (j < count_of && follows(x.pend[j], (uint32_t)(j - i))) j++;
                copy(a.occ[k].q->occ, a.occ[k].i, (uint32_t)(j - i), a, QSlot::kOccAt + 8 * k, 8 * kSegs);
            }
            i = j;
        }
    VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    mb.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT, mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    mb.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, mb.dstAccessMask = VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
    vkCmdPipelineBarrier2(cb, &di);
    pool_bind(cb, VK_PIPELINE_BIND_POINT_COMPUTE);
    const VkShaderStageFlagBits stage = VK_SHADER_STAGE_COMPUTE_BIT;
    vkCmdBindShadersEXT(cb, 1, &stage, &resolve);
    struct Push {
        VkDeviceAddress recs, idx, occ, ts, windows, outs;
        uint64_t dev0;
        double host0, scale;
        uint32_t n, pad;
    } push{};
    push.windows = draw_window_table();
    push.dev0 = cal_dev.load(std::memory_order_acquire), push.host0 = cal_host.load(std::memory_order_relaxed);
    push.scale = cal_scale.load(std::memory_order_relaxed);
    for (size_t i = 0; i < x.pend.size();) {
        size_t j = i;
        QSlot* q = x.pend[i].q;
        while (j < x.pend.size() && x.pend[j].q == q) j++;
        uint8_t* map;
        VkDeviceAddress a;
        const uint32_t n = (uint32_t)(j - i);
        draw_arena(l->slot, 4 * n, map, a);
        for (uint32_t k = 0; k < n; k++) std::memcpy(map + 4 * k, &x.pend[i + k].rec, 4);
        push.recs = q->addr, push.idx = a, push.occ = q->addr + QSlot::kOccAt, push.ts = q->addr + QSlot::kTsAt, push.n = n;
        push.outs = q->addr + QSlot::kOutAt;
        for (uint32_t k = 0; k < n; k++) x.written.push_back({q, x.pend[i + k].rec});
        pool_push(cb, &push, sizeof push);
        pDispatch(cb, (n + 63) / 64, 1, 1);
        count(Q_DISPATCHES), count(Q_WRITTEN, n);
        i = j;
    }
    // (the reports' words visible to all that follows: conditions, shaders, copies; the CPU reads them when it likes)
    mb.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, mb.srcAccessMask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    mb.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, mb.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    vkCmdPipelineBarrier2(cb, &di);
    x.pend.clear();
    draw_push_invalidate(l);   // (the push data and the bound compute program are this step's now)
    compute_invalidate(l);
}

void query_execute(List* l, VkCommandBuffer cb, const List* job) {
    ListQuery& x = qx(l);
    if (x.cond_want) count(Q_COND_AT_EXEC);
    cond_end(x, cb);
    const bool own = job->qctx && job->qctx->has_ops;
    if (x.counting) {
        count(Q_EXEC_COUNTING);
        if (own) count(Q_EXEC_OWN), query_suspend(l, cb), x.clobbered = true;   // (its queries may not run inside the caller's)
        else query_draw(l, cb);                            // (the job's draws count: the secondary inherits the query)
    }
}
void query_executed(List* l, const List* job) {
    if (!job->qctx || job->qctx->pend.empty()) return;
    ListQuery& x = qx(l);
    x.pend.insert(x.pend.end(), job->qctx->pend.begin(), job->qctx->pend.end());
    job->qctx->pend.clear();
}

void query_list_free(List* l) {
    if (l->qctx && l->secondary && !l->qctx->pend.empty()) count(Q_JOB_PENDING_LEFT, (int64_t)l->qctx->pend.size());
    delete l->qctx;
    l->qctx = nullptr;
}

void query_readbacks(const List* l, std::vector<ReadbackItem>& out) {
    if (l->qctx) {
        const bool cmp = l->slot ? l->slot->on_compute : l->on_compute;
        for (const auto& [q, ri] : l->qctx->written) {
            const Rec& r = q->rec()[ri];
            // (the resolve program has written it to the CPU's own memory: a copy here comes later, over what the game or a newer
            // report has put there since)
            if ((r.kind & kInRegion) != 0 && vk::IsMapped(r.addr)) continue;
            out.push_back({q->map + QSlot::kOutAt + 16 * ri, q->mem, r.addr, 16, cmp});
        }
    }
    for (const Seg& s : l->segs)
        if (s.callee) query_readbacks(s.callee, out);
}

void query_stats(char* out, size_t cap, double frames) {
    calibrate();
    int k = std::snprintf(out, cap, "reports a frame:");
    for (int i = 0; i < Q_COUNT; i++) {
        if (i == Q_CONDS) logf("direct: %s", out), k = std::snprintf(out, cap, "conditions a frame:");
        k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, "%s %s %.1f", i == 0 || i == Q_CONDS ? "" : ",", kNames[i], st.take(i) / frames);
    }
    static const bool log_pass = dbg(SET_DBG_LOGALL);   // (the caller prints nothing for an empty text)
    if (!log_pass) out[0] = 0;
}

}  // namespace hsd
