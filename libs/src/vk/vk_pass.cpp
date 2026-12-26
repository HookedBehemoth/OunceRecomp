// A list's passes. SetRenderTargets notes the targets; the rendering is begun at the first draw, job call or call of a
// list that draws (the load-time draw lists) after it, so the clears between become its load ops; a clear after that,
// or one with a scissor short of the whole area, is vkCmdClearAttachments. A barrier, a dispatch, a copy or a texture
// clear ends the rendering (the targets stay set: the next draw begins it again, loading); the next SetRenderTargets or
// the list's end ends the pass. A barrier, and the waits the console makes with none (vk_barrier.h), wait for the
// list's next command and are recorded before it, merged into one pipeline barrier. Everything is in
// VK_IMAGE_LAYOUT_GENERAL.
//
// Lists of the layer, gate, compute and queue-head kinds record into command buffers of their thread's slot (vk_cmd.h),
// jobs into secondaries, load-time and unclassified lists into packets. A call of a list that has command buffers cuts
// the caller's: the rendering is ended, the caller's buffer too, and the callee's buffers run between (vk_lists.cpp
// list_buffers).

#include <chrono>
#include <mutex>
#include <thread>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "vk_counters.h"

#include "vk_barrier.h"
#include "vk_check.h"
#include "vk_cmd.h"
#include "vk_compute.h"
#include "vk_dlist.h"
#include "vk_draw.h"
#include "vk_dump.h"
#include "vk_fence.h"
#include "vk_image.h"
#include "vk_pass.h"
#include "vk_passtime.h"
#include "vk_query.h"
#include "vk_task.h"
#include "os.h"

namespace hsd {
namespace {

enum {
    S_SET_RT, S_EMPTY_RT, S_BEGUN, S_LOAD_CLEARS, S_CLEARS_IN, S_CLEAR_NO_TARGET, S_CLEAR_DISABLED,
    S_DRAWS, S_DISPATCHES, S_BARRIERS, S_BARRIERS_NONE, S_DEPS, S_DEPS_DISPATCH, S_COPIES, S_CLEAR_TEX, S_BUF_OPS, S_UNRECORDED,
    S_CUTS, S_OTHER_THREAD, S_JOB_OUTSIDE, S_EVENT_CUTS, S_TASK_JOB_STEPS, S_TASK_JOB_SPLITS, S_TASK_INLINE_SPLITS, S_TASK_JOB_AGAIN,
    S_COUNT
};
const char* const kNames[S_COUNT] = {
    "SetRenderTargets", "with no target (drawn with no attachments)", "renderings begun", "clears as load ops",
    "clears in a rendering", "clears with no target", "clears not rendered", "draws",
    "dispatches", "barriers", "barriers that order nothing", "pipeline barriers recorded", "of them after a dispatch", "copies", "texture clears",
    "buffer ops in lists that record nothing", "ops of lists that record nothing (job, load, packet)", "calls that cut a rendering",
    "records on another thread", "ops a job's rendering cannot hold (skipped)", "command buffers cut at an event op",
    "jobs' task steps executed", "of them in a begun rendering (ended and begun again)", "renderings ended for an inline task step",
    "jobs' task steps run again (a job called again)"};
struct PassStats;
struct BarrierBits;
ThreadCounters<PassStats, S_COUNT> st;
ThreadCounters<BarrierBits, 16> st_bits;   // (barriers by NVN bit)
thread_local const List* tl_list = nullptr;   // (the list pass_emit, pass_call or a job's begin is handling: strict's where)
thread_local uint32_t tl_op = 0;
struct Handling {   // (tl_list and tl_op for the scope of one call)
    const List* prev;
    uint32_t prev_op;
    Handling(const List* l, uint32_t op) : prev(tl_list), prev_op(tl_op) { tl_list = l, tl_op = op; }
    ~Handling() { tl_list = prev, tl_op = prev_op; }
};
void strict_pass(int k) {
    char w[512] = "no list";
    if (tl_list) pass_where(tl_list, w, sizeof w);
    strict_event(kNames[k], "op %u (after %u); %s", tl_op, tl_list ? tl_list->last_op : 0u, w);
}
void count(int k) {
    st.add(k);
    // (the counters of a skipped or dropped clear, copy or op are strict's events)
    if (strict_on() && (k == S_CLEAR_NO_TARGET || k == S_CLEAR_DISABLED || k == S_BUF_OPS || k == S_UNRECORDED || k == S_JOB_OUTSIDE))
        strict_pass(k);
}

uint64_t thread_id() { return os_tid(); }

// ---- jobs: the format table by pass key, the job's secondary, its execution at its call ----
enum {
    J_RECORDED, J_NO_FORMATS, J_NO_NESTING, J_EXECUTED, J_MISMATCH, J_UNENDED, J_NOT_SECONDARY, J_NO_PASS, J_SIZE, J_KNOWN,
    J_MISSED, J_INLINE, J_INLINE_NO_PASS, J_COUNT
};
const char* const kJobNames[J_COUNT] = {
    "recorded as secondaries", "recorded with no formats known (no secondary)", "recorded with no nested rendering",
    "executed", "not executed: formats differ from the pass at the call (key forgotten)", "not executed: not ended at the call",
    "called with no secondary", "called with no pass in the caller", "executed in a pass of another size",
    "recorder asked: key known", "recorder asked: key not known (the game's early return)", "passes drawn inline",
    "passes drawn inline with no targets set"};
struct JobStats;
struct JobTicks;
ThreadCounters<JobStats, J_COUNT> st_jobs;
enum { JT_FIRST_TICKS, JT_FIRST_N, JT_OTHER_TICKS, JT_OTHER_N, JT_COUNT };
ThreadCounters<JobTicks, JT_COUNT> st_job_ticks;   // (a secondary's first draw and its others)
void strict_job(int k) {
    char w[512] = "no list";
    if (tl_list) pass_where(tl_list, w, sizeof w);
    strict_event(kJobNames[k], "%s", w);
}

void jcount(int k) {
    st_jobs.add(k);
    // (a job not recorded, not executed or drawn inline is strict's event)
    if (strict_on() && (k == J_NO_FORMATS || k == J_NO_NESTING || k == J_MISMATCH || k == J_UNENDED || k == J_NOT_SECONDARY || k == J_NO_PASS ||
                        k == J_SIZE || k == J_INLINE_NO_PASS))
        strict_job(k);
}

constexpr uint32_t kKeys = 1024, kSets = 256;
struct KeySlot {
    std::atomic<uint64_t> key{0};
    std::atomic<uint32_t> set{0};   // (1 + its formats' index in sets; 0: not known)
    std::atomic<int64_t> inl{0}, inl_all{0}, executed{0}, forgotten{0}, drawn{0};
    std::atomic<uint64_t> target{0};   // (the pass's first colour target, or its depth: the dump's name for it)
};
KeySlot keys[kKeys];
PassFormats sets[kSets];
uint32_t nsets = 0;
std::mutex sets_mu;   // (the formats seen: a few, written when a key's targets change, never per draw)

KeySlot* key_slot(uint64_t key, bool make) {
    if (!key) return nullptr;
    for (uint32_t k = (uint32_t)((key * 0x9E3779B97F4A7C15ull) >> 54) & (kKeys - 1), tries = 0; tries < kKeys; k = (k + 1) & (kKeys - 1), tries++) {
        KeySlot& s = keys[k];
        uint64_t have = s.key.load(std::memory_order_acquire);
        if (have == key) return &s;
        if (!have) {
            if (!make) return nullptr;
            if (s.key.compare_exchange_strong(have, key, std::memory_order_acq_rel) || have == key) return &s;
        }
    }
    return nullptr;
}
bool exact(const PassFormats& a, const PassFormats& b) { return a.same(b) && a.w == b.w && a.h == b.h; }
uint32_t intern(const PassFormats& f) {
    std::lock_guard lk(sets_mu);
    for (uint32_t i = 0; i < nsets; i++)
        if (exact(sets[i], f)) return i + 1;
    if (nsets == kSets) return 0;
    sets[nsets] = f;
    return ++nsets;
}
PassFormats formats_of(const PassRec& p) {
    PassFormats f;
    f.n = (uint32_t)p.n;
    for (int i = 0; i < p.n; i++) f.color[i] = p.color[i].format;
    f.depth_aspect = p.depth.aspect;
    if (p.depth.aspect & VK_IMAGE_ASPECT_DEPTH_BIT) f.depth = p.depth.format;
    if (p.depth.aspect & VK_IMAGE_ASPECT_STENCIL_BIT) f.stencil = p.depth.format;
    f.samples = p.samples, f.w = p.w, f.h = p.h;
    return f;
}
/// The pass key's formats now: those of the targets the caller set
void key_put(uint64_t key, const PassFormats& f) {
    KeySlot* s = key_slot(key, true);
    if (!s) return;
    const uint32_t have = s->set.load(std::memory_order_acquire);
    if (have && exact(sets[have - 1], f)) return;
    if (const uint32_t i = intern(f)) s->set.store(i, std::memory_order_release);
}
void jobs_draw_timed(bool first, uint64_t ticks) {
    st_job_ticks.add(first ? JT_FIRST_TICKS : JT_OTHER_TICKS, (int64_t)ticks);
    st_job_ticks.add(first ? JT_FIRST_N : JT_OTHER_N);
}
double ticks_per_us() {
    static const double r = [] {
        const auto a = std::chrono::steady_clock::now();
        const uint64_t t = __builtin_ia32_rdtsc();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        const double us = (double)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - a).count() / 1e3;
        return (double)(__builtin_ia32_rdtsc() - t) / us;
    }();
    return r;
}

bool records(const List* l) { return l->rec; }

VkCommandBuffer cmd_raw(List* l);
void sanitize_compute_access(VkPipelineStageFlags2 stages, VkAccessFlags2& access) {
    if (stages & VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT) return;
    VkAccessFlags2 allowed = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    if (stages & VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT)
        allowed |= VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT |
                   VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT |
                   VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_UNIFORM_READ_BIT;
    if (stages & (VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT | VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT))
        allowed |= VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
    if (stages & VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT)
        allowed |= VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT;
    access &= allowed;
}
/// Clamp a dependency to stages and accesses legal on a compute-only queue family
void clamp_compute_dep(Dep& d) {
    constexpr VkPipelineStageFlags2 kComputeStages =
        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT |
        VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT |
        VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_2_HOST_BIT |
        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    d.src &= kComputeStages;
    d.dst &= kComputeStages;
    sanitize_compute_access(d.src, d.src_access);
    sanitize_compute_access(d.dst, d.dst_access);
    d.flags &= ~VK_DEPENDENCY_BY_REGION_BIT;
}
/// The list's waiting dependencies recorded into cb as one barrier; a dispatch leaves the one a dispatch made waiting
void flush_deps(List* l, VkCommandBuffer cb, bool dispatch) {
    Dep d = l->wait;
    if (l->after_dispatch && !dispatch) {
        d |= kAfterDispatch, count(S_DEPS_DISPATCH);
        l->after_dispatch = false;
    }
    l->wait = {};
    if (l->on_compute) clamp_compute_dep(d);
    if (d.empty() || !d.dst) return;
    record_dep(cb, d);
    if ((d.src & VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT) && (d.src_access & VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT))
        l->dirty &= ~List::DIRTY_GFX;
    if ((d.src & VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT) && (d.src_access & VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT))
        l->dirty &= ~List::DIRTY_COMPUTE;
    if ((d.src & (VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT | VK_PIPELINE_STAGE_2_COPY_BIT)) && (d.src_access & VK_ACCESS_2_TRANSFER_WRITE_BIT))
        l->dirty &= ~List::DIRTY_XFER;
    count(S_DEPS);
}
/// The list's command buffer, its waiting dependencies recorded first
VkCommandBuffer cmd(List* l) {
    VkCommandBuffer cb = cmd_raw(l);
    flush_deps(l, cb, false);
    return cb;
}
/// The same for a dispatch
VkCommandBuffer cmd_dispatch(List* l) {
    VkCommandBuffer cb = cmd_raw(l);
    flush_deps(l, cb, true);
    return cb;
}
VkCommandBuffer cmd_raw(List* l) {
    if (l->cur) {
        if (l->thread != thread_id()) count(S_OTHER_THREAD);
        return l->cur;
    }
    if (!l->slot) l->slot = cmd_slot_take(l->on_compute), l->thread = thread_id();
    else if (l->thread != thread_id()) count(S_OTHER_THREAD);
    l->cur = cmd_buffer(l->slot);
    if (passtime_on() && !l->secondary) passtime_top(l->cur);
    l->segs.push_back({l->cur, nullptr});
    l->has_cmds = true;
    return l->cur;
}

/// A pass with no target: its area, the viewport's (x + w, y + h)
/// (passtime) a copy, a texture clear or a task step recorded in the list's command buffer: its stamp
void work_done(List* l, PassWhat what, uint32_t w, uint32_t h, uint64_t pass_key = 0) {
    PassLabel pl;
    pl.what = what, pl.kind = l->info.kind, pl.rt = (uint32_t)l->pass.set_rt_at, pl.w = w, pl.h = h, pl.pass_key = pass_key;
    passtime_end(l->cur, pl);
}

void bare_area(PassRec& p) {
    const uint32_t most = std::min(dev.props.limits.maxFramebufferWidth, dev.props.limits.maxFramebufferHeight);
    p.w = (uint32_t)std::clamp(p.viewport[0] + p.viewport[2], 1.0f, (float)most);
    p.h = (uint32_t)std::clamp(p.viewport[1] + p.viewport[3], 1.0f, (float)most);
    p.samples = VK_SAMPLE_COUNT_1_BIT;
}

void begin(List* l) {
    PassRec& p = l->pass;
    if (p.bare) bare_area(p);   // (the viewport as the rendering begins: set after the SetRenderTargets, before the draw)
    VkCommandBuffer cb = cmd(l);
    VkRenderingAttachmentInfo ca[8]{}, da{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    for (int i = 0; i < p.n; i++) {
        ca[i].sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        ca[i].imageView = p.color[i].view;
        ca[i].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        ca[i].loadOp = p.load >> i & 1 ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        ca[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        ca[i].clearValue = p.clear[i];
        if (p.color[i].im) p.color[i].im->written.fetch_or(W_ATTACHMENT, std::memory_order_relaxed);
    }
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    // (every rendering may execute job secondaries among its inline commands: VK_KHR_maintenance7)
    if (dev.nested_rendering) ri.flags = VK_RENDERING_CONTENTS_SECONDARY_COMMAND_BUFFERS_BIT | VK_RENDERING_CONTENTS_INLINE_BIT_KHR;
    ri.renderArea = {{0, 0}, {p.w, p.h}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = (uint32_t)p.n;
    ri.pColorAttachments = ca;
    VkRenderingAttachmentInfo sa = da;
    if (p.depth.view) {
        const VkImageAspectFlags a = p.depth.im->aspect;
        da.imageView = sa.imageView = p.depth.view;
        da.imageLayout = sa.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        da.storeOp = sa.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        da.loadOp = p.load >> 8 & 1 ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        sa.loadOp = p.load >> 9 & 1 ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        da.clearValue = p.clear[8], sa.clearValue = p.clear[9];
        if (a & VK_IMAGE_ASPECT_DEPTH_BIT) ri.pDepthAttachment = &da;
        if (a & VK_IMAGE_ASPECT_STENCIL_BIT) ri.pStencilAttachment = &sa;
        p.depth.im->written.fetch_or(W_ATTACHMENT, std::memory_order_relaxed);
    }
    vkCmdBeginRendering(cb, &ri);
    l->dirty |= List::DIRTY_GFX;
    p.begun = p.rendered = true;
    p.drawn_at = l->n_drawn;
    p.load = 0;
    count(S_BEGUN);
}

/// The rendering ended, its waiting clears done first; the targets stay noted
void suspend(List* l) {
    PassRec& p = l->pass;
    if (!p.noted || p.inherited) return;
    if (!p.begun && p.load) begin(l);
    if (!p.begun) return;
    query_suspend(l, l->cur);   // (its occlusion query and condition end inside it)
    vkCmdEndRendering(l->cur);
    p.begun = false;
    if (passtime_on()) {
        PassLabel pl;
        pl.what = PT_RENDER, pl.kind = l->info.kind, pl.rt = (uint32_t)p.set_rt_at, pl.w = p.w, pl.h = p.h;
        pl.targets = (uint32_t)p.n, pl.format = p.n ? (int32_t)p.color[0].format : -1, pl.depth = p.depth.view ? (int32_t)p.depth.format : -1;
        pl.pass_key = p.job_key, pl.prog = p.last_prog, pl.draws = l->n_drawn - p.drawn_at + p.job_draws, pl.jobs = p.jobs;
        passtime_end(l->cur, pl);
    }
    p.jobs = p.job_draws = 0;
    dump_pass(l, l->cur);
    texdump_pass(l, l->cur);
    ubopeek_pass(l, l->cur);
    p.last_prog = 0;
    query_flush(l, &cmd);   // (its reports written, after it and before what follows)
}
static bool cap_target(const PassRec& p) {   // (debug.capture= a pass whose first colour target is 543x306)
    static const bool cap = dbg(SET_DBG_CAPTURE);
    static const uint32_t also = [] { const char* v = dbg_value(SET_DBG_CAPID); return v ? (uint32_t)atoi(v) : 0u; }();   // (capid:<image id>)
    return cap && p.noted && p.n && p.color[0].im &&
           ((p.color[0].im->width == 543 && p.color[0].im->height == 306) || (also && p.color[0].im->id == also));
}
void end_pass(List* l) {
    static std::atomic<int> cap_lines{0};
    if (cap_target(l->pass) && (l->pass.color[0].im->width == 543 || cap_lines++ < 20000))
        logf("capture: pass on image %u ends: list kind %u at present %llu, rendered %d, load %#x, rt %llu", l->pass.color[0].im->id,
             l->info.kind, (unsigned long long)present_count(), (int)l->pass.rendered, l->pass.load, (unsigned long long)l->pass.set_rt_at), l->cap_drawn = true;
    suspend(l);
    l->pass.noted = false;
}

void set_rt(List* l, int n_in, const vk::Texture* const* colors, const vk::TextureView* const* cviews, const vk::Texture* depth, const vk::TextureView* dview) {
    end_pass(l);
    count(S_SET_RT);
    PassRec& p = l->pass;
    const int32_t scissor[4] = {p.scissor[0], p.scissor[1], p.scissor[2], p.scissor[3]};
    float viewport[4];
    std::memcpy(viewport, p.viewport, sizeof viewport);
    const bool enabled = p.render_enabled;
    p = PassRec{};
    std::memcpy(p.scissor, scissor, sizeof scissor);
    std::memcpy(p.viewport, viewport, sizeof viewport);
    p.render_enabled = enabled;
    p.set_rt_at = l->set_rts++;
    p.n = std::clamp(n_in, 0, 8);
    p.w = p.h = UINT32_MAX;
    bool any = false;
    auto target = [&](const vk::Texture* t, const vk::TextureView* v, Target& out) {
        if (!t) return;
        Image* im = image_find(t);
        const uint32_t level = v ? v->GetFirstLevel() : 0, layer = v ? v->GetFirstLayer() : 0;
        out.view = im ? image_attachment_view(im, image_view_format(t, v), level, layer, &out.format) : VK_NULL_HANDLE;
        if (!out.view) {
            char what[256];
            image_key_describe(t, what, sizeof what);
            hos_fatal(nullptr, "a render target has no image: texture %#llx %ux%u NVN format %#x, level %u, layer %u; %s", (unsigned long long)t->GetGpuAddress(),
                      t->GetShape().width, t->GetShape().height, (int)t->GetFormat(), level, layer, what);
        }
        out.im = im, out.level = level, out.layer = layer, out.aspect = im->aspect;
        if (!any) p.samples = im->samples;
        out.w = std::max(1u, im->width >> level), out.h = std::max(1u, im->height >> level);
        if (im->compressed)   // (a view of its blocks: the attachment is its block grid)
            out.w = (out.w + im->bw - 1) / im->bw, out.h = (out.h + im->bh - 1) / im->bh;
        p.w = std::min(p.w, out.w), p.h = std::min(p.h, out.h);
        any = true;
    };
    for (int i = 0; i < p.n; i++) target(colors ? colors[i] : nullptr, cviews ? cviews[i] : nullptr, p.color[i]);
    target(depth, dview, p.depth);
    static const bool log_rt = dbg(SET_DBG_RTLOG);   // (debug.rtlog= 200 SetRenderTargets from present 1500 on, named)
    static std::atomic<int> logged{0};
    if (log_rt && present_count() >= 1500 && logged++ < 200) {
        char b[1024];
        int k = std::snprintf(b, sizeof b, "direct: rtlog present %llu list %u rt %llu n %d:", (unsigned long long)present_count(),
                              l->info.kind, (unsigned long long)p.set_rt_at, p.n);
        for (int i = 0; i < p.n && k < 900; i++)
            k += std::snprintf(b + k, sizeof b - k, " [%#llx L%u l%u %s]", (colors && colors[i]) ? (unsigned long long)colors[i]->GetGpuAddress() : 0ull,
                               p.color[i].level, p.color[i].layer, p.color[i].view ? "ok" : "none");
        if (depth) std::snprintf(b + k, sizeof b - k, " depth %#llx %s", (unsigned long long)depth->GetGpuAddress(), p.depth.view ? "ok" : "none");
        logf("%s", b);
    }
    if (!any) {   // (no target at all: drawn with no attachments over the viewport's area (a fragment stage that writes memory), as
                  // NVN draws it)
        count(S_EMPTY_RT);
        p.n = 0, p.bare = true;
        bare_area(p);
    }
    p.noted = true;
}

/// The clear's rectangle: the scissor's, within the area (whole: no scissor or one past the area)
VkRect2D clear_rect(const PassRec& p, bool& whole) {
    VkRect2D r{{0, 0}, {p.w, p.h}};
    whole = true;
    if (p.scissor[2] > 0 && p.scissor[3] > 0) {
        const int32_t x0 = std::clamp(p.scissor[0], 0, (int32_t)p.w), y0 = std::clamp(p.scissor[1], 0, (int32_t)p.h);
        const int32_t x1 = std::clamp(p.scissor[0] + p.scissor[2], 0, (int32_t)p.w);
        const int32_t y1 = std::clamp(p.scissor[1] + p.scissor[3], 0, (int32_t)p.h);
        r = {{x0, y0}, {(uint32_t)std::max(0, x1 - x0), (uint32_t)std::max(0, y1 - y0)}};
        whole = !x0 && !y0 && r.extent.width == p.w && r.extent.height == p.h;
    }
    return r;
}

void clear(List* l, uint32_t bit_mask, VkImageAspectFlags aspect, uint32_t colour_index, const VkClearValue& v) {
    PassRec& p = l->pass;
    if (!p.render_enabled) return count(S_CLEAR_DISABLED);
    bool whole;
    const VkRect2D rect = clear_rect(p, whole);
    if (!rect.extent.width || !rect.extent.height) return;
    if (draw_log_frame()) {   // (which pass clears which image, with what: the targets by image number and the guest's caller)
        char b[600];
        int k = std::snprintf(b, sizeof b, "direct: drawlog clear mask %#x idx %u value %.4g,%.4g,%.4g,%.4g rt %llu %ux%u list kind %u", bit_mask,
                              colour_index, v.color.float32[0], v.color.float32[1], v.color.float32[2], v.color.float32[3],
                              (unsigned long long)p.set_rt_at, p.w, p.h, l->info.kind);
        for (int i = 0; i < 8 && i < p.n; i++)
            if (p.color[i].im) k += std::snprintf(b + k, sizeof b - k, " tg c%d #%u", i, p.color[i].im->id);
        if (p.depth.im) k += std::snprintf(b + k, sizeof b - k, " tg d #%u", p.depth.im->id);
        drawlog_bt(b, k, (int)sizeof b);
        logf("%s", b);
    }
    if (!p.begun && whole && !query_cond_wanted(l)) {   // (a gated clear is no load op)
        for (int b = 0; b < 10; b++)
            if (bit_mask >> b & 1) p.clear[b] = v;
        p.load |= bit_mask;
        l->dirty |= List::DIRTY_GFX;
        return count(S_LOAD_CLEARS);
    }
    if (!p.begun) begin(l);
    l->dirty |= List::DIRTY_GFX;
    VkClearAttachment ca{};
    ca.aspectMask = aspect;
    ca.colorAttachment = colour_index;
    ca.clearValue = v;
    const VkClearRect cr{rect, 0, 1};
    query_draw(l, l->cur);
    vkCmdClearAttachments(l->cur, 1, &ca, 1, &cr);
    count(S_CLEARS_IN);
}

/// A stencil clear of some bits only
void clear_stencil_bits(List* l, uint32_t value, uint32_t mask) {
    PassRec& p = l->pass;
    if (!p.render_enabled) return count(S_CLEAR_DISABLED);
    bool whole;
    const VkRect2D rect = clear_rect(p, whole);
    if (!rect.extent.width || !rect.extent.height) return;
    if (!p.begun) begin(l);
    l->dirty |= List::DIRTY_GFX;
    query_suspend(l, l->cur);
    query_condition(l, l->cur);
    draw_clear_stencil(l, p, rect, value, mask);
    count(S_CLEARS_IN);
}

void barrier_impl(List* l, int32_t bits) {
    for (int b = 0; b < 16; b++)
        if (bits >> b & 1) st_bits.add(b);
    count(S_BARRIERS);
    Dep d = nvn_barrier_dep(bits);
    if (d.empty()) return count(S_BARRIERS_NONE);
    // Narrow source stages/accesses to engines that actually have unflushed writes on this list
    if (!(l->dirty & List::DIRTY_GFX)) {
        d.src &= ~(VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT | VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                   VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT |
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);
        d.src_access &= ~(VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
    }
    if (!(l->dirty & List::DIRTY_COMPUTE)) d.src &= ~VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    if (!(l->dirty & (List::DIRTY_GFX | List::DIRTY_COMPUTE)))
        d.src_access &= ~(VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    if (!(l->dirty & List::DIRTY_XFER)) {
        d.src &= ~(VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT | VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT);
        d.src_access &= ~VK_ACCESS_2_TRANSFER_WRITE_BIT;
    }
    if (l->on_compute) clamp_compute_dep(d);
    if (d.empty() || !d.dst) return count(S_BARRIERS_NONE);
    suspend(l);
    // (one that waits for compute work takes the dispatch's wait along; one that does not leaves it for the next non-dispatch)
    if (l->after_dispatch && (d.src & kAfterDispatch.src)) {
        d |= kAfterDispatch, count(S_DEPS_DISPATCH);
        l->after_dispatch = false;
    }
    l->wait |= d;
}

/// A copy or a clear that the renderer cannot make: the end, as a picture without it is wrong
[[noreturn]] void copy_refused(const char* why, const vk::Texture* src, const vk::Texture* dst, const NVNcopyRegion& region, const Sub& s, const Sub& d) {
    const auto describe = [](const vk::Texture* t, const Sub& part) {
        char b[256] = "a buffer or a value";
        if (t)
            std::snprintf(b, sizeof b, "texture %#llx %ux%ux%u NVN format %#x vk %d, level %u layer %u, %ux%ux%u of it", (unsigned long long)t->GetGpuAddress(),
                          t->GetShape().width, t->GetShape().height, t->GetShape().depth, (int)t->GetFormat(), part.im ? (int)part.im->format : -1, part.level,
                          part.layer, part.w, part.h, part.d);
        return std::string(b);
    };
    hos_fatal(nullptr, "a copy or clear cannot be made (%s): from %s to %s, region %d,%d,%d %dx%dx%d", why, describe(src, s).c_str(), describe(dst, d).c_str(),
              region.xoffset, region.yoffset, region.zoffset, region.width, region.height, region.depth);
}

/// The flags of a copy that change no texel's place
constexpr int kCopyHints = NVN_COPY_FLAGS_LINEAR_FILTER_BIT | NVN_COPY_FLAGS_ENGINE_2D_BIT;

void copy_bt(List* l, uint64_t buf_addr, const vk::Texture* tex, const vk::TextureView* view, const NVNcopyRegion& region, int flags, bool to_image) {
    Sub s;
    const bool ok = image_sub(tex, view, region, s);
    static const bool cap = dbg(SET_DBG_CAPTURE);   // (debug.capture, diagnosis: each copy to a buffer, its source image)
    if (cap && !to_image) {
        const Image* im = s.im;
        logf("capture: T2B list kind %u at present %llu: tex %#llx -> buf %#llx (%dx%d): %s; image %u %ux%u pooled %d owner %d "
             "claimed %llu written %#x placeholder %d", l->info.kind, (unsigned long long)present_count(),
             (unsigned long long)(tex ? tex->GetGpuAddress() : 0), (unsigned long long)buf_addr, region.width, region.height, ok ? "found" : "NO IMAGE",
             im ? im->id : 0, im ? im->width : 0, im ? im->height : 0, im ? (int)im->pooled : -1, im ? (int)im->owner.load() : -1,
             im ? (unsigned long long)im->claimed.load() : 0ull, im ? im->written.load() : 0, im ? (int)im->placeholder : -1);
    }
    const char* why = flags & ~kCopyHints ? "mirrored"
                      : !ok ? "no image, the placeholder or outside it"
                      : to_image && s.im->aspect == (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT) ? "into depth and stencil"
                      : nvn_astc(s.im->nvn_format) ? "the buffer's bytes are ASTC blocks, the image BC7" : nullptr;
    if (why) copy_refused(why, to_image ? nullptr : tex, to_image ? tex : nullptr, region, s, s);
    const uint64_t wb = (s.w + s.bw - 1) / s.bw, hb = (s.h + s.bh - 1) / s.bh;
    const uint64_t size = wb * s.bpb * hb * s.layers * s.d;   // (rows and layers packed)
    VkBuffer buf;
    VkDeviceSize off;
    if (!memory_span(l, to_image ? MU_TEXELS : MU_COPY_DST, buf_addr, size, buf, off))
        hos_fatal(nullptr, "a copy %s texture %#llx: its buffer %#llx + %#llx is in no memory pool", to_image ? "to" : "from", (unsigned long long)tex->GetGpuAddress(),
                  (unsigned long long)buf_addr, (unsigned long long)size);
    suspend(l);
    VkBufferImageCopy c{};
    c.bufferOffset = off;
    c.bufferRowLength = (uint32_t)wb * (uint32_t)s.bw;
    c.bufferImageHeight = (uint32_t)hb * (uint32_t)s.bh;
    c.imageSubresource = {s.aspect, s.level, s.layer, s.layers};
    c.imageOffset = {s.x, s.y, s.z};
    c.imageExtent = {s.w, s.h, s.d};
    if (to_image) {
        vkCmdCopyBufferToImage(cmd(l), buf, s.im->image, VK_IMAGE_LAYOUT_GENERAL, 1, &c);
        s.im->written.fetch_or(W_COPY, std::memory_order_relaxed);
    } else {
        vkCmdCopyImageToBuffer(cmd(l), s.im->image, VK_IMAGE_LAYOUT_GENERAL, buf, 1, &c);
    }
    l->wait |= kAfterTransfer;
    l->dirty |= List::DIRTY_XFER;
    if (passtime_on()) work_done(l, PT_COPY, s.w, s.h);
    count(S_COPIES);
}

void copy_tt(List* l, const vk::Texture* src, const vk::TextureView* sv, const NVNcopyRegion& sr,
             const vk::Texture* dst, const vk::TextureView* dv, const NVNcopyRegion& dr, int flags) {
    Sub s, d;
    if (!image_sub(src, sv, sr, s) || !image_sub(dst, dv, dr, d))
        copy_refused("no image, the placeholder or outside it", src, dst, sr, s, d);
    if (s.im == d.im && s.level == d.level && s.layer == d.layer) copy_refused("onto itself", src, dst, sr, s, d);
    const bool colour = s.aspect == VK_IMAGE_ASPECT_COLOR_BIT && d.aspect == VK_IMAGE_ASPECT_COLOR_BIT;
    if (!colour && s.im->format != d.im->format) copy_refused("depth of another format", src, dst, sr, s, d);
    auto bc7 = [](VkFormat f) { return f == VK_FORMAT_BC7_UNORM_BLOCK || f == VK_FORMAT_BC7_SRGB_BLOCK; };
    if ((nvn_astc(s.im->nvn_format) || nvn_astc(d.im->nvn_format)) && s.im->format != d.im->format && !(bc7(s.im->format) && bc7(d.im->format)))
        copy_refused("an ASTC texture's BC7 or BC5 and another format", src, dst, sr, s, d);
    if (d.im->compressed) {
        auto fits = [](const Sub& u) {
            const uint32_t lw = std::max(1u, u.im->width >> u.level), lh = std::max(1u, u.im->height >> u.level);
            return u.x % 4 == 0 && u.y % 4 == 0 && (u.w % 4 == 0 || (uint32_t)u.x + u.w == lw) && (u.h % 4 == 0 || (uint32_t)u.y + u.h == lh);
        };
        if (!fits(s) || !fits(d)) copy_refused("off the 4x4 blocks", src, dst, sr, s, d);
    }
    s.layers = d.layers = std::min(s.layers, d.layers);
    const bool mirrored = flags & ~kCopyHints;
    const bool same = s.w == d.w && s.h == d.h && s.d == d.d && !mirrored;
    const VkImageSubresourceLayers sl{s.aspect, s.level, s.layer, s.layers}, dl{d.aspect, d.level, d.layer, d.layers};
    suspend(l);
    VkCommandBuffer cb = cmd(l);
    if (s.im->samples != VK_SAMPLE_COUNT_1_BIT && d.im->samples == VK_SAMPLE_COUNT_1_BIT && same) {
        const VkImageResolve r{sl, {s.x, s.y, s.z}, dl, {d.x, d.y, d.z}, {s.w, s.h, s.d}};
        vkCmdResolveImage(cb, s.im->image, VK_IMAGE_LAYOUT_GENERAL, d.im->image, VK_IMAGE_LAYOUT_GENERAL, 1, &r);
    } else if (same && s.bpb == d.bpb && s.bw == d.bw && s.bh == d.bh && s.im->samples == d.im->samples) {
        const VkImageCopy c{sl, {s.x, s.y, s.z}, dl, {d.x, d.y, d.z}, {s.w, s.h, s.d}};
        vkCmdCopyImage(cb, s.im->image, VK_IMAGE_LAYOUT_GENERAL, d.im->image, VK_IMAGE_LAYOUT_GENERAL, 1, &c);
    } else if (colour && !s.im->compressed && !d.im->compressed && s.im->samples == VK_SAMPLE_COUNT_1_BIT && d.im->samples == VK_SAMPLE_COUNT_1_BIT) {
        VkImageBlit b{};
        b.srcSubresource = sl, b.dstSubresource = dl;
        b.srcOffsets[0] = {s.x, s.y, s.z}, b.srcOffsets[1] = {s.x + (int32_t)s.w, s.y + (int32_t)s.h, s.z + (int32_t)s.d};
        b.dstOffsets[0] = {d.x, d.y, d.z}, b.dstOffsets[1] = {d.x + (int32_t)d.w, d.y + (int32_t)d.h, d.z + (int32_t)d.d};
        if (flags & NVN_COPY_FLAGS_MIRROR_X_BIT) std::swap(b.srcOffsets[0].x, b.srcOffsets[1].x);
        if (flags & NVN_COPY_FLAGS_MIRROR_Y_BIT) std::swap(b.srcOffsets[0].y, b.srcOffsets[1].y);
        if (flags & NVN_COPY_FLAGS_MIRROR_Z_BIT) std::swap(b.srcOffsets[0].z, b.srcOffsets[1].z);
        vkCmdBlitImage(cb, s.im->image, VK_IMAGE_LAYOUT_GENERAL, d.im->image, VK_IMAGE_LAYOUT_GENERAL, 1, &b,
                       flags & NVN_COPY_FLAGS_LINEAR_FILTER_BIT ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);
    } else {
        copy_refused(mirrored ? "mirrored" : "sizes or block shapes differ, a compressed side", src, dst, sr, s, d);
    }
    d.im->written.fetch_or(W_COPY, std::memory_order_relaxed);
    l->wait |= kAfterTransfer;
    l->dirty |= List::DIRTY_XFER;
    if (passtime_on()) work_done(l, PT_COPY, d.w, d.h);
    count(S_COPIES);
    static std::atomic<int> told{0};   // (named: late copies are rare)
    if (present_count() > 1200 && told++ < 8)
        logf("direct: texture copy after its SetRenderTargets %llu (the ops before it %u, %u): #%u %#llx %ux%u vk %d "
             "level %u -> #%u %#llx vk %d level %u", (unsigned long long)l->pass.set_rt_at, l->last_op2, l->last_op,
             s.im->id, (unsigned long long)s.im->gpu, s.w, s.h, (int)s.im->format, s.level, d.im->id, (unsigned long long)d.im->gpu,
             (int)d.im->format, d.level);
}

/// A part of a level, or some of its channels: a rendering on each of its layers or slices
void clear_tex_part(List* l, const vk::Texture* tex, const vk::TextureView* view, const NVNcopyRegion& region, const Sub& s, const VkClearColorValue& color,
                    uint32_t channels) {
    const VkCommandBuffer cb = cmd(l);
    PassRec p;
    p.n = 1, p.w = s.x + s.w, p.h = s.y + s.h, p.samples = s.im->samples;
    const VkRect2D rect{{s.x, s.y}, {s.w, s.h}};
    for (uint32_t i = 0; i < s.layers * s.d; i++) {
        const uint32_t layer = s.layer + (uint32_t)s.z + i;
        const VkImageView target = image_attachment_view(s.im, image_view_format(tex, view), s.level, layer, &p.color[0].format);
        if (!target) copy_refused("a clear of a part of a texture that is no render target", nullptr, tex, region, s, s);
        VkRenderingAttachmentInfo a{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        a.imageView = target, a.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        a.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea = rect, ri.layerCount = 1, ri.colorAttachmentCount = 1, ri.pColorAttachments = &a;
        vkCmdBeginRendering(cb, &ri);
        if (channels == 0xF) {
            const VkClearAttachment ca{VK_IMAGE_ASPECT_COLOR_BIT, 0, {.color = color}};
            const VkClearRect cr{rect, 0, 1};
            vkCmdClearAttachments(cb, 1, &ca, 1, &cr);
        } else {
            draw_clear_color(l, p, rect, color.float32, channels);
        }
        vkCmdEndRendering(cb);
    }
    l->wait |= kAfterClearDraw;
    l->dirty |= List::DIRTY_GFX;
}

void clear_tex(List* l, const vk::Texture* tex, const vk::TextureView* view, const NVNcopyRegion& region, const void* color, uint32_t channels) {
    if (!channels) return;
    Sub s;
    if (!image_sub(tex, view, region, s)) copy_refused("no image, the placeholder or outside it", nullptr, tex, region, s, s);
    if (!(s.im->aspect & VK_IMAGE_ASPECT_COLOR_BIT) || s.im->compressed) copy_refused("a clear of a depth or a compressed texture", nullptr, tex, region, s, s);
    suspend(l);
    VkClearColorValue c;
    std::memcpy(&c, color, 16);
    const bool whole = !s.x && !s.y && s.w == std::max(1u, s.im->width >> s.level) && s.h == std::max(1u, s.im->height >> s.level) &&
                       s.im->type != VK_IMAGE_TYPE_3D;
    if (whole && channels == 0xF) {
        const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, s.level, 1, s.layer, s.layers};
        vkCmdClearColorImage(cmd(l), s.im->image, VK_IMAGE_LAYOUT_GENERAL, &c, 1, &range);
        l->wait |= kAfterTransfer;
        l->dirty |= List::DIRTY_XFER;
    } else {
        if (l->on_compute) copy_refused("a clear of a part of a texture in a compute queue's list", nullptr, tex, region, s, s);
        clear_tex_part(l, tex, view, region, s, c, channels);
    }
    if (passtime_on()) work_done(l, PT_CLEAR, s.w, s.h);
    s.im->written.fetch_or(W_CLEAR, std::memory_order_relaxed);
    count(S_CLEAR_TEX);
}

bool check_outside_op(List* l, uint32_t op) {
    if (l->secondary) {
        static std::atomic<int> told{0};
        if (told++ < 12)
            logf("direct: op %u in a job's rendering secondary (pass key %#llx): skipped, counted", op, (unsigned long long)l->info.pass_key);
        count(S_JOB_OUTSIDE);
        return false;
    }
    if (!records(l)) {
        static std::atomic<int> told{0};
        if (present_count() > 1200 && told++ < 12)
            logf("direct: op %u in a list of kind %u that records nothing at this stage: counted", op, l->info.kind);
        count(S_UNRECORDED);
        return false;
    }
    return true;
}

}  // namespace
bool cap_pass(const List* l) { return cap_target(l->pass); }   // (debug.capture)

void pass_set_scissor(List* l, int x, int y, int w, int h) {
    l->pass.scissor[0] = x, l->pass.scissor[1] = y, l->pass.scissor[2] = w, l->pass.scissor[3] = h;
}
void pass_set_viewports(List* l, int first, int n, const float (*rects)[4]) {
    if (first == 0 && n > 0 && rects) std::memcpy(l->pass.viewport, rects[0], sizeof l->pass.viewport);
}
void pass_report_counter(List* l, uint64_t type, uint64_t addr) {
    const Handling handling(l, CMD_REPORT_COUNTER);
    query_report_counter(l, type, addr, l->pass.begun || l->secondary, &cmd);
}
void pass_reset_counter(List* l, uint64_t type) {
    const Handling handling(l, CMD_RESET_COUNTER);
    query_reset_counter(l, type);
}
void pass_set_render_enable(List* l, bool enable) {
    const Handling handling(l, CMD_SET_RENDER_ENABLE);
    query_set_render_enable(l);
    l->pass.render_enabled = enable;
}
void pass_set_render_enable_conditional(List* l, int mode, uint64_t addr) {
    const Handling handling(l, CMD_SET_RENDER_ENABLE_CONDITIONAL);
    query_set_render_enable_conditional(l, mode, addr);
}
void pass_draw(List* l, const DrawCmd& dc) {
    const uint32_t op = dc.kind == DrawCmd::Elements ? CMD_DRAW_ELEMENTS : dc.kind == DrawCmd::Indirect ? CMD_DRAW_INDIRECT
                        : dc.kind == DrawCmd::Mesh ? CMD_DRAW_MESH : CMD_DRAW_ARRAYS;
    const Handling handling(l, op);
    PassRec& p = l->pass;
    if (l->info.kind == GPU_LIST_GATE && draw_log_frame())
        logf("direct: drawlog gate op %u (noted %d begun %d cur %p segs %zu)", op, (int)p.noted, (int)p.begun, (void*)l->cur, l->segs.size());
    count(S_DRAWS);
    l->draws = true;
    l->dirty |= List::DIRTY_GFX;
    if (records(l) && !p.noted && !l->secondary) {
        count(S_EMPTY_RT);
        p.n = 0, p.bare = p.noted = true;
        bare_area(p);
    }
    if (records(l) && p.noted && !p.begun) begin(l);
    if (records(l) && (p.begun || l->secondary)) query_draw(l, l->cur);
    if (l->secondary) {
        const uint64_t t0 = __builtin_ia32_rdtsc();
        draw_emit(l, dc, true);
        jobs_draw_timed(l->sec_draws++ == 0, __builtin_ia32_rdtsc() - t0);
        return;
    }
    draw_emit(l, dc, records(l) && p.begun);
}
void pass_dispatch(List* l, int x, int y, int z) {
    const Handling handling(l, CMD_DISPATCH_COMPUTE);
    count(S_DISPATCHES);
    if (l->secondary) return count(S_JOB_OUTSIDE);
    if (records(l)) suspend(l), compute_dispatch(l, x, y, z, &cmd_dispatch);
}
void pass_dispatch_indirect(List* l, uint64_t addr) {
    const Handling handling(l, CMD_DISPATCH_COMPUTE_INDIRECT);
    count(S_DISPATCHES);
    if (l->secondary) return count(S_JOB_OUTSIDE);
    if (records(l)) suspend(l), compute_dispatch_indirect(l, addr, &cmd_dispatch);
}
void pass_clear_buffer(List* l, uint64_t dst, uint64_t size, uint32_t value) {
    const Handling handling(l, CMD_CLEAR_BUFFER);
    if (l->secondary) return count(S_JOB_OUTSIDE);
    if (!records(l)) return count(S_BUF_OPS);
    suspend(l), compute_clear_buffer(l, dst, size, value, &cmd);
}
void pass_set_render_targets(List* l, int n, const vk::Texture* const* colors, const vk::TextureView* const* cviews,
                             const vk::Texture* depth, const vk::TextureView* dview) {
    const Handling handling(l, CMD_SET_RENDER_TARGETS);
    if (!check_outside_op(l, CMD_SET_RENDER_TARGETS)) return;
    set_rt(l, n, colors, cviews, depth, dview);
}
void pass_clear_color(List* l, int index, const float rgba[4], int mask) {
    const Handling handling(l, CMD_CLEAR_COLOR);
    if (!records(l)) return count(S_UNRECORDED);
    if (!(mask & 0xF)) return;
    PassRec& p = l->pass;
    if (!p.noted || index < 0 || index >= p.n || p.color[index].format == VK_FORMAT_UNDEFINED) return count(S_CLEAR_NO_TARGET);
    if ((mask & 0xF) != 0xF) hos_fatal(nullptr, "a clear of colour target %d with the channel mask %#x", index, mask);
    VkClearValue v;
    std::memcpy(&v.color, rgba, 16);
    clear(l, 1u << index, VK_IMAGE_ASPECT_COLOR_BIT, (uint32_t)index, v);
}
void pass_clear_depth_stencil(List* l, float depth, int depth_mask, int stencil, int stencil_mask) {
    const Handling handling(l, CMD_CLEAR_DEPTH_STENCIL);
    if (!records(l)) return count(S_UNRECORDED);
    PassRec& p = l->pass;
    if (!p.noted || !p.depth.aspect) return count(S_CLEAR_NO_TARGET);
    const VkImageAspectFlags a = p.depth.aspect;
    uint32_t bits = 0;
    VkImageAspectFlags aspect = 0;
    if (depth_mask && (a & VK_IMAGE_ASPECT_DEPTH_BIT)) bits |= 1u << 8, aspect |= VK_IMAGE_ASPECT_DEPTH_BIT;
    const uint32_t stencil_bits = a & VK_IMAGE_ASPECT_STENCIL_BIT ? stencil_mask & 0xFF : 0;
    if (stencil_bits == 0xFF) bits |= 1u << 9, aspect |= VK_IMAGE_ASPECT_STENCIL_BIT;
    VkClearValue v;
    v.depthStencil = {std::clamp(depth, 0.0f, 1.0f), (uint32_t)stencil & 0xFF};
    if (bits) clear(l, bits, aspect, 0, v);
    if (stencil_bits && stencil_bits != 0xFF) clear_stencil_bits(l, (uint32_t)stencil & 0xFF, stencil_bits);
}
void pass_clear_texture(List* l, const vk::Texture* tex, const vk::TextureView* view, const NVNcopyRegion* region,
                        const void* color, int mask) {
    const Handling handling(l, CMD_CLEAR_TEXTURE);
    if (!check_outside_op(l, CMD_CLEAR_TEXTURE)) return;
    clear_tex(l, tex, view, *region, color, (uint32_t)mask & 0xF);
}
void pass_barrier(List* l, uint32_t bits) {
    const Handling handling(l, CMD_BARRIER);
    if (!check_outside_op(l, CMD_BARRIER)) return;
    barrier_impl(l, (int32_t)bits);
}
void pass_copy_buffer_to_texture(List* l, uint64_t buf, const vk::Texture* tex, const vk::TextureView* view,
                                 const NVNcopyRegion* region, int flags) {
    const Handling handling(l, CMD_COPY_BUFFER_TO_TEXTURE);
    if (!check_outside_op(l, CMD_COPY_BUFFER_TO_TEXTURE)) return;
    copy_bt(l, buf, tex, view, *region, flags, true);
}
void pass_copy_texture_to_buffer(List* l, const vk::Texture* tex, const vk::TextureView* view,
                                 const NVNcopyRegion* region, uint64_t buf, int flags) {
    const Handling handling(l, CMD_COPY_TEXTURE_TO_BUFFER);
    if (!check_outside_op(l, CMD_COPY_TEXTURE_TO_BUFFER)) return;
    copy_bt(l, buf, tex, view, *region, flags, false);
}
void pass_copy_texture_to_texture(List* l, const vk::Texture* src, const vk::TextureView* sv, const NVNcopyRegion* sr,
                                  const vk::Texture* dst, const vk::TextureView* dv, const NVNcopyRegion* dr, int flags) {
    const Handling handling(l, CMD_COPY_TEXTURE_TO_TEXTURE);
    if (!check_outside_op(l, CMD_COPY_TEXTURE_TO_TEXTURE)) return;
    copy_tt(l, src, sv, *sr, dst, dv, *dr, flags);
}

/// A job's task step (the compute work of its task+mesh draws, vk_task.cpp) executed in its caller before the job,
/// outside the caller's rendering: ended first when it is begun (counted); its headers reset and made, a barrier, its task
/// dispatches, a barrier that makes the headers, maps and payloads visible to the mesh draws (indirect arguments, mesh shader
/// reads). Each call of the job runs it (a job called again: counted)
void task_job_step(List* l, const List* callee) {
    if (!callee->task_cb || callee->task_open || !records(l) || !l->pass.noted || l->secondary || !callee->ended || !callee->sec) return;
    if (!callee->fmt.same(formats_of(l->pass))) return;   // (it will not be executed)
    if (callee->task_runs.fetch_add(1, std::memory_order_relaxed)) count(S_TASK_JOB_AGAIN);
    if (l->pass.begun) suspend(l), count(S_TASK_JOB_SPLITS);
    VkCommandBuffer cb = cmd(l);
    vkCmdExecuteCommands(cb, 1, &callee->task_pre);
    task_barrier(cb, false);
    vkCmdExecuteCommands(cb, 1, &callee->task_cb);
    task_barrier(cb, true);
    if (passtime_on()) work_done(l, PT_TASK, 0, 0, callee->info.pass_key);
    draw_invalidate(l);   // (the caller's state is undefined after a secondary)
    count(S_TASK_JOB_STEPS);
}

void pass_where(const List* l, char* out, size_t cap) {
    const PassRec& p = l->pass;
    const Target& t = p.n && p.color[0].im ? p.color[0] : p.depth;
    std::snprintf(out, cap, "list kind %u%s, rt %llu %s %ux%u, target %#llx vk %d", l->info.kind,
                  l->secondary ? " (job)" : "", (unsigned long long)p.set_rt_at, p.noted ? "noted" : "not noted", p.w == UINT32_MAX ? 0 : p.w,
                  p.h == UINT32_MAX ? 0 : p.h, t.im ? (unsigned long long)t.im->gpu : 0ull, (int)t.format);
}

void pass_call(List* l, const List* callee) {
    const Handling handling(l, 0xffff);   // (a call)
    if (l->info.kind == GPU_LIST_GATE && draw_log_frame())
        logf("direct: drawlog gate call kind %u draws %d cmds %d (noted %d begun %d)", callee->info.kind, (int)callee->draws, (int)callee->has_cmds,
             (int)l->pass.noted, (int)l->pass.begun);
    if (callee->info.kind == GPU_LIST_JOB && draw_log_frame()) {   // (the pass key of a job call, and the guest's caller: pass_job_caller's)
        char b[400];
        int k = std::snprintf(b, sizeof b, "direct: drawlog job call key %#llx draws %d rt %llu %ux%u list kind %u",
                              (unsigned long long)callee->info.pass_key, (int)callee->draws, (unsigned long long)l->pass.set_rt_at, l->pass.w,
                              l->pass.h, l->info.kind);
        drawlog_bt(b, k, (int)sizeof b);
        logf("%s", b);
    }
    if (callee->info.kind == GPU_LIST_JOB) task_job_step(l, callee);
    if (callee->draws) l->draws = true;
    if ((callee->info.kind == GPU_LIST_JOB || callee->draws) && records(l) && l->pass.noted && !l->pass.begun) begin(l);
    if (cap_target(l->pass))
        logf("capture: a call into the pass on image %u: callee kind %u, has_cmds %d draws %d secondary %d ended %d sec %d, n_drawn %u",
             l->pass.color[0].im->id, callee->info.kind, (int)callee->has_cmds, (int)callee->draws,
             (int)callee->secondary, (int)callee->ended, callee->sec != VK_NULL_HANDLE, (unsigned)callee->n_drawn);
    if (callee->info.kind == GPU_LIST_JOB) {   // (executed inside the caller's rendering; the key's formats noted)
        const auto not_executed = [l](int k) {   // (debug.dlist: noted at the call's record)
            jcount(k);
            if (l->dl) dlist_skip(l, kJobNames[k]);
        };
        if (!records(l) || !l->pass.noted || l->secondary) return not_executed(J_NO_PASS);
        const PassFormats now = formats_of(l->pass);
        if (!callee->secondary) return not_executed(J_NOT_SECONDARY), key_put(callee->info.pass_key, now);
        KeySlot* ks = key_slot(callee->info.pass_key, true);
        if (!callee->ended || !callee->sec) return not_executed(J_UNENDED);
        if (!callee->fmt.same(now)) {
            not_executed(J_MISMATCH);
            if (ks) ks->set.store(0, std::memory_order_release), ks->forgotten.fetch_add(1, std::memory_order_relaxed);
            static std::atomic<int> told{0};
            if (told++ < 12)
                logf("direct: job of pass key %#llx not executed: recorded for %u colour targets (%d) and depth %d, the pass has %u (%d) and %d",
                     (unsigned long long)callee->info.pass_key, callee->fmt.n, (int)callee->fmt.color[0], (int)callee->fmt.depth, now.n,
                     (int)now.color[0], (int)now.depth);
            return;
        }
        if (!l->pass.begun) begin(l);
        query_execute(l, cmd(l), callee);   // (no condition across it; the caller's query inherited, or ended)
        vkCmdExecuteCommands(cmd(l), 1, &callee->sec);
        l->dirty |= List::DIRTY_GFX;
        query_executed(l, callee);
        if (callee->last_prog) l->pass.last_prog = callee->last_prog;
        if (!l->pass.jobs++) l->pass.job_key = callee->info.pass_key;
        l->pass.job_draws += callee->n_drawn;
        draw_invalidate(l);   // (the caller's dynamic state, shaders, buffers and push data are undefined after it)
        l->executed.push_back(callee);
        jcount(J_EXECUTED);
        fence_executed(l, callee);   // (hr.compare: the job's draws and samples are this rendering's)
        if (draw_log_frame())   // (the verify capture: a job's draws (drawlog ls) belong to this pass of the caller)
            logf("direct: verify exec ls %u rt %llu job ls %u key %#llx", l->serial, (unsigned long long)l->pass.set_rt_at, callee->serial,
                 (unsigned long long)callee->info.pass_key);
        if (ks) {
            ks->executed.fetch_add(1, std::memory_order_relaxed);
            ks->drawn.fetch_add(callee->n_drawn, std::memory_order_relaxed);
            const Target& t = l->pass.n && l->pass.color[0].im ? l->pass.color[0] : l->pass.depth;
            if (t.im) ks->target.store(t.im->gpu, std::memory_order_relaxed);
        }
        if (callee->fmt.w != now.w || callee->fmt.h != now.h) jcount(J_SIZE);
        key_put(callee->info.pass_key, now);
        return;
    }
    if (!callee->has_cmds) return;
    if (l->pass.begun) count(S_CUTS);
    suspend(l);
    if (!l->wait.empty() || l->after_dispatch) cmd(l);   // (what waits: before the callee's commands)
    if (l->cur) vkEndCommandBuffer(l->cur), l->cur = VK_NULL_HANDLE;
    l->segs.push_back({VK_NULL_HANDLE, callee});
    l->has_cmds = true;
    l->dirty = l->on_compute ? (List::DIRTY_COMPUTE | List::DIRTY_XFER) : List::DIRTY_ALL;
}

void pass_cut(List* l) {
    if (!records(l)) return;
    if (l->secondary) {
        static std::atomic<int> told{0};
        if (told++ < 12) logf("direct: an event op in a job's rendering secondary (pass key %#llx): not cut", (unsigned long long)l->info.pass_key);
        return count(S_JOB_OUTSIDE);
    }
    suspend(l);
    if (l->cur) vkEndCommandBuffer(l->cur), l->cur = VK_NULL_HANDLE, count(S_EVENT_CUTS);   // (what waits goes with the next command)
}

VkCommandBuffer pass_outside(List* l) {
    if (l->pass.begun) suspend(l), count(S_TASK_INLINE_SPLITS);
    return cmd(l);
}
VkCommandBuffer pass_dispatch(List* l, const Dep& before) {
    suspend(l);
    l->wait |= before;
    return cmd_dispatch(l);
}
void pass_resume(List* l) {
    PassRec& p = l->pass;
    if (!records(l) || !p.noted || p.begun || p.inherited) return;
    begin(l);
    query_draw(l, l->cur);   // (the draw's query and condition, as before the rendering ended)
}

void pass_list_end(List* l) {
    task_list_end(l);   // (its task step, if it has one)
    if (l->secondary) {   // (its caller executes it)
        query_suspend(l, l->cur);   // (a secondary's query and condition end in it)
        if (l->cur) vkEndCommandBuffer(l->cur), l->sec = l->cur, l->cur = VK_NULL_HANDLE;
        return;
    }
    if (records(l)) end_pass(l), query_flush(l, &cmd);
    if (!l->wait.empty() || l->after_dispatch) cmd(l);   // (what waits: before the work of the lists after it)
    if (l->cur) vkEndCommandBuffer(l->cur), l->cur = VK_NULL_HANDLE;
}

bool PassFormats::same(const PassFormats& o) const {
    if (n != o.n || depth != o.depth || stencil != o.stencil || samples != o.samples) return false;
    for (uint32_t i = 0; i < n; i++)
        if (color[i] != o.color[i]) return false;
    return true;
}

void pass_job_begin(List* l) {
    const Handling handling(l, 0xfffe);   // (a job begun)
    const KeySlot* ks = key_slot(l->info.pass_key, false);
    const uint32_t set = ks ? ks->set.load(std::memory_order_acquire) : 0;
    if (!set) return jcount(J_NO_FORMATS);
    if (!dev.nested_rendering) return jcount(J_NO_NESTING);
    const PassFormats& f = sets[set - 1];
    l->fmt = f;
    l->secondary = l->rec = true;
    l->slot = cmd_slot_take(), l->thread = thread_id();
    l->cur = cmd_secondary(l->slot, f, 0);
    PassRec& p = l->pass;
    p.noted = p.begun = p.inherited = true;
    p.n = (int)f.n;
    for (uint32_t i = 0; i < f.n; i++) p.color[i].format = f.color[i];
    p.depth.format = f.depth ? f.depth : f.stencil, p.depth.aspect = f.depth_aspect;
    p.w = f.w, p.h = f.h, p.samples = f.samples;
    jcount(J_RECORDED);
}

void jobs_stats(char* out, size_t cap, double frames) {
    int k = std::snprintf(out, cap, "jobs a frame:");
    for (int i = 0; i < J_COUNT; i++) k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, "%s %s %.2f", i ? "," : "", kJobNames[i], st_jobs.take(i) / frames);
    const int64_t fn = st_job_ticks.take(JT_FIRST_N), on = st_job_ticks.take(JT_OTHER_N);
    const double ft = st_job_ticks.take(JT_FIRST_TICKS) / ticks_per_us(), ot = st_job_ticks.take(JT_OTHER_TICKS) / ticks_per_us();
    k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, "; a secondary's first draw %.2f us (%.1f a frame), its others %.2f us (%.1f a frame)",
                       fn ? ft / fn : 0.0, fn / frames, on ? ot / on : 0.0, on / frames);
    uint32_t known = 0, seen = 0;
    for (KeySlot& s : keys) {
        if (!s.key.load(std::memory_order_acquire)) continue;
        seen++;
        if (s.set.load(std::memory_order_acquire)) known++;
    }
    k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, "; format table: %u keys, %u known, %u format sets; keys drawn inline (since the last line):",
                       seen, known, nsets);
    for (KeySlot& s : keys)
        if (const int64_t n = s.inl.exchange(0)) k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, " %#llx %lld", (unsigned long long)s.key.load(), (long long)n);
    static const bool log_pass = dbg_log(SET_DBG_LOGPASS);
    for (KeySlot& s : keys)   // (one line each: the line's length is bounded)
        if (const int64_t e = log_pass ? s.executed.exchange(0) : 0)
            logf("direct: pass key %#llx (target %#llx): a frame %.2f jobs executed, their draws %.1f",
                 (unsigned long long)s.key.load(), (unsigned long long)s.target.load(), e / frames, s.drawn.exchange(0) / frames);
    for (KeySlot& s : keys)
        if (const int64_t n = s.forgotten.exchange(0)) k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, "; forgotten %#llx %lld", (unsigned long long)s.key.load(), (long long)n);
}

void pass_stats(char* out, size_t cap, double frames) {
    int k = std::snprintf(out, cap, "passes a frame:");
    for (int i = 0; i < S_COUNT; i++) k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, "%s %s %.1f", i ? "," : "", kNames[i], st.take(i) / frames);
    k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, "; barrier bits a frame:");
    for (int b = 0; b < 16; b++)
        if (const int64_t n = st_bits.take(b)) k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, " %#x %.1f", 1 << b, n / frames);
}

}  // namespace hsd

using namespace hsd;

/// The job recorder's entry (libs/src/ounce/ounce_Passes.cpp): 1 the pass key's formats are known (the job records a secondary),
/// 0 not (the recorder takes the game's own early return; the layer list draws the pass inline)
extern "C" int gpu_pass_known(uint64_t key) {
    const KeySlot* ks = key_slot(key, false);
    const bool known = ks && ks->set.load(std::memory_order_acquire);
    jcount(known ? J_KNOWN : J_MISSED);
    if (!known) strict_event(kJobNames[J_MISSED], "pass key %#llx", (unsigned long long)key);   // 
    return known ? 1 : 0;
}
/// The game's inline path (f_80681320) draws the pass of that key into the list now, after its SetRenderTargets: the
/// key's formats noted from them
extern "C" void gpu_pass_inline(void* list, uint64_t key) {
    List* l = (List*)list;
    jcount(J_INLINE);
    if (KeySlot* ks = key_slot(key, true)) ks->inl.fetch_add(1, std::memory_order_relaxed), ks->inl_all.fetch_add(1, std::memory_order_relaxed);
    if (!l || !l->rec || !l->pass.noted || l->secondary) return jcount(J_INLINE_NO_PASS);
    key_put(key, formats_of(l->pass));
}
