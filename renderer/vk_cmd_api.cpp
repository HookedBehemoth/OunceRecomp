/* Direct, typed Vulkan command recording: renderer/api/gpu_cmd_api.h's gpu_* functions.
   A command of a per-frame list records its Vulkan commands on the calling thread. A load-time list (l->packet) keeps
   typed packets instead, expanded into its callers at gpu_list_call. */
#include "gpu_cmd_api.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <unordered_set>

#include "host.h"
#include "os.h"
#include "vk_compute.h"
#include "vk_draw.h"
#include "vk_internal.h"
#include "vk_dlist.h"
#include "vk_lists.h"
#include "vk_packet.h"
#include "vk_pass.h"
#include "vk_state.h"

namespace hsd {
namespace {

// ---- Direct execution helpers (called directly on per-frame lists, and on packet replay) ----

void exec_signal_event(List* l, gpu_event* event, uint32_t value) {
    pass_cut(l);
    FrameOp o;
    o.kind = FrameOpKind::SignalEvent, o.event = event, o.value = value, o.seg = (uint32_t)l->segs.size();
    l->ops.push_back(o);
}

void exec_wait_event(List* l, gpu_event* event, uint32_t value) {
    pass_cut(l);
    FrameOp o;
    o.kind = FrameOpKind::WaitEvent, o.event = event, o.value = value, o.seg = (uint32_t)l->segs.size();
    l->ops.push_back(o);
}

void exec_barrier(List* l, uint32_t bits) { pass_barrier(l, bits); }

void exec_report_counter(List* l, uint64_t type, uint64_t addr) { pass_report_counter(l, type, addr); }
void exec_reset_counter(List* l, uint64_t type) { pass_reset_counter(l, type); }
void exec_set_render_enable(List* l, int enable) {
    state_set_render_enable(draw_state_mut(l), enable != 0);
    pass_set_render_enable(l, enable != 0);
}
void exec_set_render_enable_conditional(List* l, int mode, uint64_t addr) {
    state_set_render_enable_conditional(draw_state_mut(l));
    pass_set_render_enable_conditional(l, mode, addr);
}

void exec_copy_buffer_to_buffer(List* l, uint64_t src, uint64_t dst, uint64_t size) {
    draw_log_buffer_op(l, false, src, dst, size);
    pass_copy_buffer_to_buffer(l, src, dst, size);
}
void exec_clear_buffer(List* l, uint64_t dst, uint64_t size, uint32_t value) {
    draw_log_buffer_op(l, true, dst, size, value);
    pass_clear_buffer(l, dst, size, value);
}
void exec_update_uniform_buffer(List* l, uint64_t dst, uint64_t size, const void* data) {
    draw_update_uniform_buffer(l, dst, size, data);
    compute_update_uniform_buffer(l, dst, size);
}
void exec_set_copy_row_stride(List* l, int64_t stride) { pass_set_copy_row_stride(l, stride); }
void exec_copy_buffer_to_texture(List* l, uint64_t buf, const nvn_tex* tex, const nvn_view* view, const NVNcopyRegion* region, int flags) {
    pass_copy_buffer_to_texture(l, buf, tex, view, region, flags);
}
void exec_copy_texture_to_buffer(List* l, const nvn_tex* tex, const nvn_view* view, const NVNcopyRegion* region, uint64_t buf, int flags) {
    pass_copy_texture_to_buffer(l, tex, view, region, buf, flags);
}
void exec_copy_texture_to_texture(List* l, const nvn_tex* src, const nvn_view* sv, const NVNcopyRegion* sr,
                                  const nvn_tex* dst, const nvn_view* dv, const NVNcopyRegion* dr, int flags) {
    pass_copy_texture_to_texture(l, src, sv, sr, dst, dv, dr, flags);
}
void exec_clear_color(List* l, int index, const float rgba[4], int mask) { pass_clear_color(l, index, rgba, mask); }
void exec_clear_depth_stencil(List* l, float depth, int depth_mask, int stencil, int stencil_mask) {
    pass_clear_depth_stencil(l, depth, depth_mask, stencil, stencil_mask);
}
void exec_clear_texture(List* l, const nvn_tex* tex, const nvn_view* view, const NVNcopyRegion* region, const void* color, int mask, int is_uint) {
    pass_clear_texture(l, tex, view, region, color, mask, is_uint);
}

void exec_set_render_targets(List* l, int n, const nvn_tex* const* colors, const nvn_view* const* cviews,
                             const nvn_tex* depth, const nvn_view* dview) {
    pass_set_render_targets(l, n, colors, cviews, depth, dview);
}
void exec_set_viewports(List* l, int first, int n, const float (*rects)[4]) {
    state_set_viewports(draw_state_mut(l), first, n, rects);
    pass_set_viewports(l, first, n, rects);
}
void exec_set_scissor(List* l, int x, int y, int w, int h) {
    state_set_scissor(draw_state_mut(l), x, y, w, h);
    pass_set_scissor(l, x, y, w, h);
}
void exec_set_depth_range(List* l, float near_z, float far_z) { state_set_depth_range(draw_state_mut(l), near_z, far_z); }

void exec_bind_program(List* l, const nvn_prog* prog, int stages) {
    state_bind_program(draw_state_mut(l), prog, stages);
    if (stages & NVN_SHADER_STAGE_COMPUTE_BIT) compute_bind_program(l, prog, stages);
}
void exec_bind_blend_state(List* l, const nn::gfx::BlendTargetState* st) { if (st) state_bind_blend(draw_state_mut(l), *st); }
void exec_bind_color_state(List* l, const nn::gfx::ColorState* st) { if (st) state_bind_color(draw_state_mut(l), *st); }
void exec_bind_channel_mask_state(List* l, const nn::gfx::ChannelMaskState* st) { if (st) state_bind_channel_mask(draw_state_mut(l), *st); }
void exec_bind_multisample_state(List* l, const nn::gfx::MultisampleState* st) { if (st) state_bind_multisample(draw_state_mut(l), *st); }
void exec_bind_polygon_state(List* l, const nn::gfx::PolygonState* st) { if (st) state_bind_polygon(draw_state_mut(l), *st); }
void exec_bind_depth_stencil_state(List* l, const nn::gfx::DepthStencilTestState* st) { if (st) state_bind_depth_stencil(draw_state_mut(l), *st); }
void exec_set_blend_color(List* l, const float rgba[4]) { state_set_blend_color(draw_state_mut(l), rgba); }
void exec_set_stencil(List* l, int face, int which, int value) { state_set_stencil(draw_state_mut(l), face, which, value); }
void exec_set_polygon_offset_clamp(List* l, float factor, float units, float clamp) {
    state_set_polygon_offset(draw_state_mut(l), factor, units, clamp);
}
void exec_set_depth_clamp(List* l, int enable) { state_set_depth_clamp(draw_state_mut(l), enable != 0); }
void exec_set_rasterizer_discard(List* l, int enable) { state_set_rasterizer_discard(draw_state_mut(l), enable != 0); }
void exec_set_primitive_restart(List* l, int enable, int index) {
    (void)index;
    state_set_primitive_restart(draw_state_mut(l), enable != 0);
}

void exec_bind_vertex_attribs(List* l, int first, int n, const nn::gfx::VertexAttribState* st) {
    state_bind_vertex_attribs(draw_state_mut(l), first, n, st);
}
void exec_bind_vertex_streams(List* l, int first, int n, const nn::gfx::VertexStreamState* st) {
    state_bind_vertex_streams(draw_state_mut(l), first, n, st);
}
void exec_bind_vertex_buffers(List* l, int first, int n, const NVNbufferRange* ranges) {
    state_bind_vertex_buffers(draw_state_mut(l), first, n, ranges);
}
void exec_bind_uniform_buffer(List* l, int stage, int slot, uint64_t addr, uint64_t size) {
    state_bind_uniform_buffer(draw_state_mut(l), stage, slot, addr, size);
    if (stage == 5) compute_bind_uniform_buffer(l, slot, addr, size);
}
void exec_bind_storage_buffer(List* l, int stage, int slot, uint64_t addr, uint64_t size) {
    state_bind_storage_buffer(draw_state_mut(l), stage, slot, addr, size);
    if (stage == 5) compute_bind_storage_buffer(l, slot, addr, size);
}
void exec_bind_buffers_deferred(List* l, int ssbo, int stage, int first, int n, uint64_t src, const NVNbufferRange* ranges) {
    state_bind_buffers_deferred(draw_state_mut(l), ssbo != 0, stage, first, n, src, ranges);
    if (stage == 5) compute_bind_buffers_deferred(l, ssbo != 0, first, n, ranges);
}
void exec_bind_textures(List* l, int stage, int first, int n, uint64_t src, const uint64_t* handles) {
    state_bind_handles(draw_state_mut(l), 0, stage, first, n, src, handles);
    if (stage == 5) compute_bind_handles(l, 0, first, n, src, handles);
}
void exec_bind_samplers(List* l, int stage, int first, int n, uint64_t src, const uint64_t* handles) {
    state_bind_handles(draw_state_mut(l), 1, stage, first, n, src, handles);
    if (stage == 5) compute_bind_handles(l, 1, first, n, src, handles);
}
void exec_bind_images(List* l, int stage, int first, int n, uint64_t src, const uint64_t* handles) {
    state_bind_handles(draw_state_mut(l), 2, stage, first, n, src, handles);
    if (stage == 5) compute_bind_handles(l, 2, first, n, src, handles);
}
void exec_push_constants(List* l, uint32_t stage, uint32_t offset, uint32_t size, const void* data) {
    if (stage == 5) compute_push_constants(l, offset, size, data);
    else state_push_constants(draw_state_mut(l), stage, offset, size, data);
}

void exec_draw_arrays(List* l, int prim, int first, int count, int base_instance, int instances) {
    DrawCmd dc{};
    dc.kind = DrawCmd::Arrays, dc.prim = prim, dc.first = first, dc.count = count, dc.base_instance = base_instance, dc.instances = instances;
    pass_draw(l, dc);
}
void exec_draw_elements(List* l, int prim, int itype, int count, int base_vertex, int base_instance, int instances, uint64_t ibuf) {
    DrawCmd dc{};
    dc.kind = DrawCmd::Elements, dc.indexed = true, dc.prim = prim, dc.itype = itype, dc.count = count;
    dc.base_vertex = base_vertex, dc.base_instance = base_instance, dc.instances = instances, dc.ibuf = ibuf;
    pass_draw(l, dc);
}
void exec_draw_indirect(List* l, int indexed, int prim, int itype, uint64_t ibuf, uint64_t indirect, uint64_t count_addr,
                        int max_draws, int stride) {
    DrawCmd dc{};
    dc.kind = DrawCmd::Indirect, dc.indexed = indexed != 0, dc.prim = prim, dc.itype = itype;
    dc.ibuf = ibuf, dc.indirect = indirect, dc.count_addr = count_addr, dc.max_draws = max_draws, dc.stride = stride;
    pass_draw(l, dc);
}
void exec_draw_mesh(List* l, int kind, int x, int y, int z, uint64_t indirect, uint64_t count_addr, int max_draws, int stride) {
    DrawCmd dc{};
    dc.kind = DrawCmd::Mesh, dc.mesh_kind = kind, dc.x = x, dc.y = y, dc.z = z;
    dc.indirect = indirect, dc.count_addr = count_addr, dc.max_draws = max_draws, dc.stride = stride;
    pass_draw(l, dc);
}
void exec_dispatch_compute(List* l, int x, int y, int z) {
    draw_log_dispatch(l, false, x, y, z, 0);
    pass_dispatch(l, x, y, z);
}
void exec_dispatch_compute_indirect(List* l, uint64_t addr) {
    draw_log_dispatch(l, true, 0, 0, 0, addr);
    pass_dispatch_indirect(l, addr);
}

// ---- Compact typed packet storage (load-time pre-recorded lists: l->packet; and debug.dlist's captured lists: l->dl) ----

template <class T>
void pkt_put(List* l, CmdKind kind, const T& rec) {
    if (!l->packet) return dlist_put(l, kind, &rec, sizeof rec, nullptr, 0);   // (debug.dlist: a captured list's record)
    const size_t at = l->pkt.size();
    const size_t padded = (sizeof(T) + 7) & ~(size_t)7;
    l->pkt.resize(at + sizeof(PktHdr) + padded);
    const PktHdr h{(uint32_t)kind, (uint32_t)sizeof(T)};
    std::memcpy(l->pkt.data() + at, &h, sizeof h);
    std::memcpy(l->pkt.data() + at + sizeof h, &rec, sizeof rec);
    l->pkt_ops++;
}

template <class T>
void pkt_put_var(List* l, CmdKind kind, const T& rec, const void* extra, size_t extra_bytes) {
    if (!l->packet) return dlist_put(l, kind, &rec, sizeof rec, extra, extra_bytes);
    const size_t total = sizeof(T) + extra_bytes;
    const size_t at = l->pkt.size();
    const size_t padded = (total + 7) & ~(size_t)7;
    l->pkt.resize(at + sizeof(PktHdr) + padded);
    const PktHdr h{(uint32_t)kind, (uint32_t)total};
    std::memcpy(l->pkt.data() + at, &h, sizeof h);
    std::memcpy(l->pkt.data() + at + sizeof h, &rec, sizeof rec);
    if (extra_bytes && extra) std::memcpy(l->pkt.data() + at + sizeof h + sizeof rec, extra, extra_bytes);
    l->pkt_ops++;
}

// Sampled timer RAII guard matching the previous 1-in-16 TSC sampling
struct CmdScope {
    List* l;
    uint32_t kind;
    uint64_t t0;
    bool timed;
    CmdScope(List* list, CmdKind k) : l(list), kind((uint32_t)k), t0(0), timed(false) {
        l->counts[kind]++;
        if (list_cmd_timed()) timed = true, t0 = __builtin_ia32_rdtsc();
    }
    ~CmdScope() {
        l->last_op2 = l->last_op, l->last_op = kind;
        if (timed) list_cmd_ticks(l->info.kind, __builtin_ia32_rdtsc() - t0);
    }
};

#define CMD_ENTER(list_ptr, KIND)                     \
    List* l = static_cast<List*>(list_ptr);           \
    if (!l) { list_bad_op(); return; }                \
    const CmdScope cmd_scope_(l, (KIND))

// ---- What a caller may ask ----

/// n of a thing from first on, of the `limit` a list has
void check_range(const char* what, int first, int n, int limit) {
    if (first < 0 || n < 0 || first + n > limit) hos_fatal(nullptr, "%s %d+%d, of %d", what, first, n, limit);
}
void check_handles(int n) {
    if (n < 0 || n > 32) hos_fatal(nullptr, "bind of %d handles", n);
}

/// debug.lognvn: a command's first calls logged, then every so many
bool log_now(std::atomic<int64_t>& calls, int64_t first, int64_t every, int64_t& n) {
    static const bool on = dbg_log(SET_DBG_LOGNVN);
    n = calls.fetch_add(1, std::memory_order_relaxed) + 1;
    return on && (n <= first || n % every == 0);
}

// Lists keep textures by pointer to an immutable copy: the caller may finalize or reuse a texture object after recording,
// before the submit. One copy a content (the object with its serial left out): the engine initializes its transient
// targets again every frame, the same texture under a new serial. Copies live for the session (~100 bytes each)
struct TexHash {
    size_t operator()(const nvn_tex& t) const {   // (FNV-1a over the object, its serial as 0)
        nvn_tex k = t;
        k.serial = 0;
        const auto* p = reinterpret_cast<const uint8_t*>(&k);
        uint64_t h = 0xcbf29ce484222325ull;
        for (size_t i = 0; i < sizeof k; i++) h = (h ^ p[i]) * 0x100000001b3ull;
        return (size_t)(h ^ h >> 32);
    }
};
struct TexSame {
    bool operator()(const nvn_tex& a, const nvn_tex& b) const {
        nvn_tex x = a, y = b;
        x.serial = y.serial = 0;
        return !std::memcmp(&x, &y, sizeof x);
    }
};
const nvn_tex* kept(const nvn_tex* t) {
    if (!t) return nullptr;
    if (!t->serial) hos_fatal(nullptr, "a command names an uninitialized texture object %p", (const void*)t);
    static std::mutex mu;
    static auto& copies = *new std::unordered_set<nvn_tex, TexHash, TexSame>;   // (never destroyed: threads record until the end)
    std::lock_guard lk(mu);
    return &*copies.insert(*t).first;
}

}  // namespace
}  // namespace hsd

using namespace hsd;

// ---- the commands (renderer/api/gpu_cmd_api.h), one function each ----

void gpu_signal_event(void* list, gpu_event* event, uint32_t value) {
    CMD_ENTER(list, CMD_SIGNAL_EVENT);
    static std::atomic<int64_t> calls;
    int64_t n;
    if (log_now(calls, 40, 5000, n)) logf("direct: event signal #%lld: event %p value %u", (long long)n, (void*)event, value);
    if (l->packet || l->dl) { pkt_put(l, CMD_SIGNAL_EVENT, PEvent{(uint64_t)(uintptr_t)event, 0, value}); if (l->packet) return; }
    exec_signal_event(l, event, value);
}

void gpu_wait_event(void* list, gpu_event* event, uint32_t value) {
    CMD_ENTER(list, CMD_WAIT_EVENT);
    static std::atomic<int64_t> calls;
    int64_t n;
    if (log_now(calls, 40, 5000, n))
        logf("direct: event wait #%lld: event %p value %u (now %u)", (long long)n, (void*)event, value, gpu_event_value(event));
    if (l->packet || l->dl) { pkt_put(l, CMD_WAIT_EVENT, PEvent{(uint64_t)(uintptr_t)event, 0, value}); if (l->packet) return; }
    exec_wait_event(l, event, value);
}

void gpu_barrier(void* list, uint32_t bits) {
    CMD_ENTER(list, CMD_BARRIER);
    if (l->packet || l->dl) { pkt_put(l, CMD_BARRIER, bits); if (l->packet) return; }
    exec_barrier(l, bits);
}

void gpu_report_counter(void* list, uint64_t type, uint64_t addr) {
    CMD_ENTER(list, CMD_REPORT_COUNTER);
    static std::atomic<uint64_t> seen;
    if (type < 64 && !(seen.load(std::memory_order_relaxed) >> type & 1) && !(seen.fetch_or(1ull << type) >> type & 1))
        logf("nvn: the game reports counter type %u", (unsigned)type);
    if (l->packet || l->dl) { pkt_put(l, CMD_REPORT_COUNTER, PCounter{type, addr}); if (l->packet) return; }
    exec_report_counter(l, type, addr);
}

void gpu_reset_counter(void* list, uint64_t type) {
    CMD_ENTER(list, CMD_RESET_COUNTER);
    if (l->packet || l->dl) { pkt_put(l, CMD_RESET_COUNTER, type); if (l->packet) return; }
    exec_reset_counter(l, type);
}

void gpu_set_render_enable(void* list, int enable) {
    CMD_ENTER(list, CMD_SET_RENDER_ENABLE);
    if (l->packet || l->dl) { pkt_put(l, CMD_SET_RENDER_ENABLE, enable); if (l->packet) return; }
    exec_set_render_enable(l, enable);
}

void gpu_set_render_enable_conditional(void* list, int mode, uint64_t addr) {
    CMD_ENTER(list, CMD_SET_RENDER_ENABLE_CONDITIONAL);
    if (mode != 0 && mode != 1) hos_fatal(nullptr, "SetRenderEnableConditional mode %d", mode);
    if (l->packet || l->dl) { pkt_put(l, CMD_SET_RENDER_ENABLE_CONDITIONAL, PCond{mode, addr}); if (l->packet) return; }
    exec_set_render_enable_conditional(l, mode, addr);
}

void gpu_copy_buffer_to_buffer(void* list, uint64_t src, uint64_t dst, uint64_t size) {
    CMD_ENTER(list, CMD_COPY_BUFFER_TO_BUFFER);
    if (l->packet || l->dl) { pkt_put(l, CMD_COPY_BUFFER_TO_BUFFER, PCopyBB{src, dst, size}); if (l->packet) return; }
    exec_copy_buffer_to_buffer(l, src, dst, size);
}

void gpu_clear_buffer(void* list, uint64_t dst, uint64_t size, uint32_t value) {
    CMD_ENTER(list, CMD_CLEAR_BUFFER);
    if (l->packet || l->dl) { pkt_put(l, CMD_CLEAR_BUFFER, PClearBuf{dst, size, value}); if (l->packet) return; }
    exec_clear_buffer(l, dst, size, value);
}

void gpu_update_uniform_buffer(void* list, uint64_t dst, uint64_t size, const void* data) {
    CMD_ENTER(list, CMD_UPDATE_UNIFORM_BUFFER);
    if (l->packet || l->dl) { pkt_put_var(l, CMD_UPDATE_UNIFORM_BUFFER, PUpdateUb{dst, size}, data, (size_t)size); if (l->packet) return; }
    exec_update_uniform_buffer(l, dst, size, data);
}

void gpu_set_copy_row_stride(void* list, int64_t stride) {
    CMD_ENTER(list, CMD_SET_COPY_ROW_STRIDE);
    if (l->packet || l->dl) { pkt_put(l, CMD_SET_COPY_ROW_STRIDE, stride); if (l->packet) return; }
    exec_set_copy_row_stride(l, stride);
}

void gpu_copy_buffer_to_texture(void* list, uint64_t buf, const nvn_tex* tex, const nvn_view* view,
                                const NVNcopyRegion* region, int flags) {
    CMD_ENTER(list, CMD_COPY_BUFFER_TO_TEXTURE);
    tex = kept(tex);
    if (l->packet || l->dl) {
        PCopyBT r{};
        r.buf = buf, r.tex = tex, r.flags = flags, r.has_view = view != nullptr;
        if (view) r.view = *view;
        if (region) r.region = *region;
        pkt_put(l, CMD_COPY_BUFFER_TO_TEXTURE, r);
        if (l->packet) return;
    }
    exec_copy_buffer_to_texture(l, buf, tex, view, region, flags);
}

void gpu_copy_texture_to_buffer(void* list, const nvn_tex* tex, const nvn_view* view,
                                const NVNcopyRegion* region, uint64_t buf, int flags) {
    CMD_ENTER(list, CMD_COPY_TEXTURE_TO_BUFFER);
    tex = kept(tex);
    if (l->packet || l->dl) {
        PCopyBT r{};
        r.buf = buf, r.tex = tex, r.flags = flags, r.has_view = view != nullptr;
        if (view) r.view = *view;
        if (region) r.region = *region;
        pkt_put(l, CMD_COPY_TEXTURE_TO_BUFFER, r);
        if (l->packet) return;
    }
    exec_copy_texture_to_buffer(l, tex, view, region, buf, flags);
}

void gpu_copy_texture_to_texture(void* list, const nvn_tex* src, const nvn_view* sv, const NVNcopyRegion* sr,
                                 const nvn_tex* dst, const nvn_view* dv, const NVNcopyRegion* dr, int flags) {
    CMD_ENTER(list, CMD_COPY_TEXTURE_TO_TEXTURE);
    src = kept(src), dst = kept(dst);
    if (l->packet || l->dl) {
        PCopyTT r{};
        r.src = src, r.dst = dst, r.flags = flags, r.has_sv = sv != nullptr, r.has_dv = dv != nullptr;
        if (sv) r.sv = *sv;
        if (dv) r.dv = *dv;
        if (sr) r.sr = *sr;
        if (dr) r.dr = *dr;
        pkt_put(l, CMD_COPY_TEXTURE_TO_TEXTURE, r);
        if (l->packet) return;
    }
    exec_copy_texture_to_texture(l, src, sv, sr, dst, dv, dr, flags);
}

void gpu_clear_color(void* list, int index, const float rgba[4], int mask) {
    CMD_ENTER(list, CMD_CLEAR_COLOR);
    if (l->packet || l->dl) {
        PClearColor r{index, mask, {}};
        if (rgba) std::memcpy(r.rgba, rgba, 16);
        pkt_put(l, CMD_CLEAR_COLOR, r);
        if (l->packet) return;
    }
    exec_clear_color(l, index, rgba, mask);
}

void gpu_clear_depth_stencil(void* list, float depth, int depth_mask, int stencil, int stencil_mask) {
    CMD_ENTER(list, CMD_CLEAR_DEPTH_STENCIL);
    if (l->packet || l->dl) { pkt_put(l, CMD_CLEAR_DEPTH_STENCIL, PClearDS{depth, depth_mask, stencil, stencil_mask}); if (l->packet) return; }
    exec_clear_depth_stencil(l, depth, depth_mask, stencil, stencil_mask);
}

void gpu_clear_texture(void* list, const nvn_tex* tex, const nvn_view* view, const NVNcopyRegion* region,
                       const void* color, int mask, int is_uint) {
    CMD_ENTER(list, CMD_CLEAR_TEXTURE);
    tex = kept(tex);
    if (l->packet || l->dl) {
        PClearTex r{};
        r.tex = tex, r.mask = mask, r.is_uint = is_uint, r.has_view = view != nullptr;
        if (view) r.view = *view;
        if (region) r.region = *region;
        if (color) std::memcpy(r.color, color, 16);
        pkt_put(l, CMD_CLEAR_TEXTURE, r);
        if (l->packet) return;
    }
    exec_clear_texture(l, tex, view, region, color, mask, is_uint);
}

void gpu_set_render_targets(void* list, int n, const nvn_tex* const* colors, const nvn_view* const* cviews,
                            const nvn_tex* depth, const nvn_view* dview) {
    CMD_ENTER(list, CMD_SET_RENDER_TARGETS);
    if (n < 0 || n > 8) hos_fatal(nullptr, "SetRenderTargets with %d targets", n);
    const nvn_tex* kept_colors[8]{};
    for (int i = 0; i < n; i++) kept_colors[i] = colors ? kept(colors[i]) : nullptr;
    colors = kept_colors, depth = kept(depth);
    if (l->packet || l->dl) {
        PSetRT r{};
        r.n = n;
        for (int i = 0; i < n; i++) {
            r.color[i] = colors[i];
            r.has_cview[i] = cviews && cviews[i] != nullptr;
            if (r.has_cview[i]) r.cview[i] = *cviews[i];
        }
        r.depth = depth, r.has_dview = dview != nullptr;
        if (dview) r.dview = *dview;
        pkt_put(l, CMD_SET_RENDER_TARGETS, r);
        if (l->packet) return;
    }
    exec_set_render_targets(l, n, colors, cviews, depth, dview);
}

void gpu_set_viewports(void* list, int first, int n, const float (*rects)[4]) {
    CMD_ENTER(list, CMD_SET_VIEWPORTS);
    check_range("SetViewports", first, n, 16);
    if (l->packet || l->dl) {
        pkt_put_var(l, CMD_SET_VIEWPORTS, PViewports{first, n}, rects, (size_t)n * 16);
        if (l->packet) return;
    }
    exec_set_viewports(l, first, n, rects);
}

void gpu_set_scissor(void* list, int x, int y, int w, int h) {
    CMD_ENTER(list, CMD_SET_SCISSOR);
    if (l->packet || l->dl) { pkt_put(l, CMD_SET_SCISSOR, PScissor{x, y, w, h}); if (l->packet) return; }
    exec_set_scissor(l, x, y, w, h);
}

void gpu_set_depth_range(void* list, float near_z, float far_z) {
    CMD_ENTER(list, CMD_SET_DEPTH_RANGE);
    if (l->packet || l->dl) { pkt_put(l, CMD_SET_DEPTH_RANGE, PDepthRange{near_z, far_z}); if (l->packet) return; }
    exec_set_depth_range(l, near_z, far_z);
}

void gpu_bind_program(void* list, const nvn_prog* prog, int stages) {
    CMD_ENTER(list, CMD_BIND_PROGRAM);
    if (l->packet || l->dl) {
        PBindProg r{};
        r.stages = stages, r.has_prog = prog != nullptr;
        if (prog) r.prog = *prog;
        pkt_put(l, CMD_BIND_PROGRAM, r);
        if (l->packet) return;
    }
    exec_bind_program(l, prog, stages);
}

void gpu_bind_blend_state(void* list, const nn::gfx::BlendTargetState* st) {
    CMD_ENTER(list, CMD_BIND_BLEND_STATE);
    if (!st) return;
    if (l->packet || l->dl) { pkt_put(l, CMD_BIND_BLEND_STATE, *st); if (l->packet) return; }
    exec_bind_blend_state(l, st);
}

void gpu_bind_color_state(void* list, const nn::gfx::ColorState* st) {
    CMD_ENTER(list, CMD_BIND_COLOR_STATE);
    if (!st) return;
    if (l->packet || l->dl) { pkt_put(l, CMD_BIND_COLOR_STATE, *st); if (l->packet) return; }
    exec_bind_color_state(l, st);
}

void gpu_bind_channel_mask_state(void* list, const nn::gfx::ChannelMaskState* st) {
    CMD_ENTER(list, CMD_BIND_CHANNEL_MASK_STATE);
    if (!st) return;
    if (l->packet || l->dl) { pkt_put(l, CMD_BIND_CHANNEL_MASK_STATE, *st); if (l->packet) return; }
    exec_bind_channel_mask_state(l, st);
}

void gpu_bind_multisample_state(void* list, const nn::gfx::MultisampleState* st) {
    CMD_ENTER(list, CMD_BIND_MULTISAMPLE_STATE);
    if (!st) return;
    if (l->packet || l->dl) { pkt_put(l, CMD_BIND_MULTISAMPLE_STATE, *st); if (l->packet) return; }
    exec_bind_multisample_state(l, st);
}

void gpu_bind_polygon_state(void* list, const nn::gfx::PolygonState* st) {
    CMD_ENTER(list, CMD_BIND_POLYGON_STATE);
    if (!st) return;
    if (l->packet || l->dl) { pkt_put(l, CMD_BIND_POLYGON_STATE, *st); if (l->packet) return; }
    exec_bind_polygon_state(l, st);
}

void gpu_bind_depth_stencil_state(void* list, const nn::gfx::DepthStencilTestState* st) {
    CMD_ENTER(list, CMD_BIND_DEPTH_STENCIL_STATE);
    if (!st) return;
    if (l->packet || l->dl) { pkt_put(l, CMD_BIND_DEPTH_STENCIL_STATE, *st); if (l->packet) return; }
    exec_bind_depth_stencil_state(l, st);
}

void gpu_set_blend_color(void* list, const float rgba[4]) {
    CMD_ENTER(list, CMD_SET_BLEND_COLOR);
    if (l->packet || l->dl) {
        PBlendColor r{};
        if (rgba) std::memcpy(r.rgba, rgba, 16);
        pkt_put(l, CMD_SET_BLEND_COLOR, r);
        if (l->packet) return;
    }
    exec_set_blend_color(l, rgba);
}

void gpu_set_stencil(void* list, int face, int which, int value) {
    CMD_ENTER(list, CMD_SET_STENCIL);
    if (l->packet || l->dl) { pkt_put(l, CMD_SET_STENCIL, PStencil{face, which, value}); if (l->packet) return; }
    exec_set_stencil(l, face, which, value);
}

void gpu_set_polygon_offset_clamp(void* list, float factor, float units, float clamp) {
    CMD_ENTER(list, CMD_SET_POLYGON_OFFSET_CLAMP);
    if (l->packet || l->dl) { pkt_put(l, CMD_SET_POLYGON_OFFSET_CLAMP, PPolyOffset{factor, units, clamp}); if (l->packet) return; }
    exec_set_polygon_offset_clamp(l, factor, units, clamp);
}

void gpu_set_depth_clamp(void* list, int enable) {
    CMD_ENTER(list, CMD_SET_DEPTH_CLAMP);
    if (l->packet || l->dl) { pkt_put(l, CMD_SET_DEPTH_CLAMP, enable); if (l->packet) return; }
    exec_set_depth_clamp(l, enable);
}

void gpu_set_rasterizer_discard(void* list, int enable) {
    CMD_ENTER(list, CMD_SET_RASTERIZER_DISCARD);
    if (l->packet || l->dl) { pkt_put(l, CMD_SET_RASTERIZER_DISCARD, enable); if (l->packet) return; }
    exec_set_rasterizer_discard(l, enable);
}

void gpu_set_primitive_restart(void* list, int enable, int index) {
    CMD_ENTER(list, CMD_SET_PRIMITIVE_RESTART);
    if (l->packet || l->dl) { pkt_put(l, CMD_SET_PRIMITIVE_RESTART, PRestart{enable, index}); if (l->packet) return; }
    exec_set_primitive_restart(l, enable, index);
}

void gpu_bind_vertex_attribs(void* list, int first, int n, const nn::gfx::VertexAttribState* st) {
    CMD_ENTER(list, CMD_BIND_VERTEX_ATTRIBS);
    check_range("BindVertexAttribState", first, n, 16);
    if (l->packet || l->dl) {
        pkt_put_var(l, CMD_BIND_VERTEX_ATTRIBS, PSlice{first, n}, st, (size_t)n * sizeof *st);
        if (l->packet) return;
    }
    exec_bind_vertex_attribs(l, first, n, st);
}

void gpu_bind_vertex_streams(void* list, int first, int n, const nn::gfx::VertexStreamState* st) {
    CMD_ENTER(list, CMD_BIND_VERTEX_STREAMS);
    check_range("BindVertexStreamState", first, n, 16);
    if (l->packet || l->dl) {
        pkt_put_var(l, CMD_BIND_VERTEX_STREAMS, PSlice{first, n}, st, (size_t)n * sizeof(nn::gfx::VertexStreamState));
        if (l->packet) return;
    }
    exec_bind_vertex_streams(l, first, n, st);
}

void gpu_bind_vertex_buffers(void* list, int first, int n, const NVNbufferRange* ranges) {
    CMD_ENTER(list, CMD_BIND_VERTEX_BUFFERS);
    check_range("BindVertexBuffers", first, n, 16);
    if (l->packet || l->dl) {
        pkt_put_var(l, CMD_BIND_VERTEX_BUFFERS, PSlice{first, n}, ranges, (size_t)n * sizeof(NVNbufferRange));
        if (l->packet) return;
    }
    exec_bind_vertex_buffers(l, first, n, ranges);
}

void gpu_bind_uniform_buffer(void* list, int stage, int slot, uint64_t addr, uint64_t size) {
    CMD_ENTER(list, CMD_BIND_UNIFORM_BUFFER);
    if (l->packet || l->dl) { pkt_put(l, CMD_BIND_UNIFORM_BUFFER, PBindBuf{stage, slot, addr, size}); if (l->packet) return; }
    exec_bind_uniform_buffer(l, stage, slot, addr, size);
}

void gpu_bind_storage_buffer(void* list, int stage, int slot, uint64_t addr, uint64_t size) {
    CMD_ENTER(list, CMD_BIND_STORAGE_BUFFER);
    if (l->packet || l->dl) { pkt_put(l, CMD_BIND_STORAGE_BUFFER, PBindBuf{stage, slot, addr, size}); if (l->packet) return; }
    exec_bind_storage_buffer(l, stage, slot, addr, size);
}

void gpu_bind_buffers_deferred(void* list, int ssbo, int stage, int first, int n, uint64_t src, const NVNbufferRange* ranges) {
    CMD_ENTER(list, CMD_BIND_BUFFERS_DEFERRED);
    check_range("a deferred bind of buffers", 0, n, 16);
    if (l->packet || l->dl) {
        pkt_put_var(l, CMD_BIND_BUFFERS_DEFERRED, PBindBufsDef{ssbo, stage, first, n, src}, ranges,
                           (size_t)n * sizeof(NVNbufferRange));
        if (l->packet) return;
    }
    exec_bind_buffers_deferred(l, ssbo, stage, first, n, src, ranges);
}

void gpu_bind_textures(void* list, int stage, int first, int n, uint64_t src, const uint64_t* handles) {
    CMD_ENTER(list, CMD_BIND_TEXTURES);
    check_handles(n);
    if (l->packet || l->dl) {
        pkt_put_var(l, CMD_BIND_TEXTURES, PBindHandles{stage, first, n, src}, handles, (size_t)n * sizeof(uint64_t));
        if (l->packet) return;
    }
    exec_bind_textures(l, stage, first, n, src, handles);
}

void gpu_bind_samplers(void* list, int stage, int first, int n, uint64_t src, const uint64_t* handles) {
    CMD_ENTER(list, CMD_BIND_SAMPLERS);
    check_handles(n);
    if (l->packet || l->dl) {
        pkt_put_var(l, CMD_BIND_SAMPLERS, PBindHandles{stage, first, n, src}, handles, (size_t)n * sizeof(uint64_t));
        if (l->packet) return;
    }
    exec_bind_samplers(l, stage, first, n, src, handles);
}

void gpu_bind_images(void* list, int stage, int first, int n, uint64_t src, const uint64_t* handles) {
    CMD_ENTER(list, CMD_BIND_IMAGES);
    check_handles(n);
    if (l->packet || l->dl) {
        pkt_put_var(l, CMD_BIND_IMAGES, PBindHandles{stage, first, n, src}, handles, (size_t)n * sizeof(uint64_t));
        if (l->packet) return;
    }
    exec_bind_images(l, stage, first, n, src, handles);
}

void gpu_set_texture_pool(void* list, const nvn_dpool* pool) {
    (void)pool;
    CMD_ENTER(list, CMD_SET_TEXTURE_POOL);
}

void gpu_set_sampler_pool(void* list, const nvn_dpool* pool) {
    (void)pool;
    CMD_ENTER(list, CMD_SET_SAMPLER_POOL);
}

void gpu_push_constants(void* list, uint32_t stage, uint32_t offset, uint32_t size, const void* data) {
    CMD_ENTER(list, CMD_PUSH_CONSTANTS);
    if (l->packet || l->dl) { pkt_put_var(l, CMD_PUSH_CONSTANTS, PPushConst{stage, offset, size}, data, size); if (l->packet) return; }
    exec_push_constants(l, stage, offset, size, data);
}

void gpu_draw_arrays(void* list, int prim, int first, int count, int base_instance, int instances) {
    CMD_ENTER(list, CMD_DRAW_ARRAYS);
    if (l->packet || l->dl) { pkt_put(l, CMD_DRAW_ARRAYS, PDrawArrays{prim, first, count, base_instance, instances}); if (l->packet) return; }
    exec_draw_arrays(l, prim, first, count, base_instance, instances);
}

void gpu_draw_elements(void* list, int prim, int itype, int count, int base_vertex, int base_instance,
                       int instances, uint64_t ibuf) {
    CMD_ENTER(list, CMD_DRAW_ELEMENTS);
    if (l->packet || l->dl) {
        pkt_put(l, CMD_DRAW_ELEMENTS, PDrawElements{prim, itype, count, base_vertex, base_instance, instances, ibuf});
        if (l->packet) return;
    }
    exec_draw_elements(l, prim, itype, count, base_vertex, base_instance, instances, ibuf);
}

void gpu_draw_indirect(void* list, int indexed, int prim, int itype, uint64_t ibuf, uint64_t indirect,
                       uint64_t count_addr, int max_draws, int stride) {
    CMD_ENTER(list, CMD_DRAW_INDIRECT);
    if (l->packet || l->dl) {
        pkt_put(l, CMD_DRAW_INDIRECT, PDrawIndirect{indexed, prim, itype, max_draws, stride, ibuf, indirect, count_addr});
        if (l->packet) return;
    }
    exec_draw_indirect(l, indexed, prim, itype, ibuf, indirect, count_addr, max_draws, stride);
}

void gpu_draw_mesh(void* list, int kind, int x, int y, int z, uint64_t indirect, uint64_t count_addr,
                   int max_draws, int stride) {
    CMD_ENTER(list, CMD_DRAW_MESH);
    static std::atomic<int64_t> calls;
    int64_t n;
    if (log_now(calls, 3, 20000, n))
        logf("nvn: DrawMeshTasks%s: %lld so far (%d %d %d, arguments at %#llx)", kind == 0 ? "" : kind == 1 ? "Indirect" : " (multi, indirect count)",
             (long long)n, x, y, z, (unsigned long long)indirect);
    if (l->packet || l->dl) {
        pkt_put(l, CMD_DRAW_MESH, PDrawMesh{kind, x, y, z, max_draws, stride, indirect, count_addr});
        if (l->packet) return;
    }
    exec_draw_mesh(l, kind, x, y, z, indirect, count_addr, max_draws, stride);
}

void gpu_dispatch_compute(void* list, int x, int y, int z) {
    CMD_ENTER(list, CMD_DISPATCH_COMPUTE);
    if (l->packet || l->dl) { pkt_put(l, CMD_DISPATCH_COMPUTE, PDispatch{x, y, z}); if (l->packet) return; }
    exec_dispatch_compute(l, x, y, z);
}

void gpu_dispatch_compute_indirect(void* list, uint64_t addr) {
    CMD_ENTER(list, CMD_DISPATCH_COMPUTE_INDIRECT);
    if (l->packet || l->dl) { pkt_put(l, CMD_DISPATCH_COMPUTE_INDIRECT, addr); if (l->packet) return; }
    exec_dispatch_compute_indirect(l, addr);
}

namespace hsd {

void cmd_replay_packet(List* l, const uint8_t* data, size_t size) {
    for (size_t at = 0, k = 0; at + sizeof(PktHdr) <= size; k++) {
        PktHdr h;
        std::memcpy(&h, data + at, sizeof h);
        const uint8_t* p = data + at + sizeof h;
        const size_t step = sizeof h + ((h.size + 7) & ~(size_t)7);
        if (at + step > size) break;
        at += step;
        if (l->dl) dlist_replay_at(l, k);   // (debug.dlist: the record a skip is noted at)
        switch ((CmdKind)h.kind) {
        case CMD_SIGNAL_EVENT: { const auto r = pkt_get<PEvent>(p); exec_signal_event(l, (gpu_event*)(uintptr_t)r.event, r.value); break; }
        case CMD_WAIT_EVENT: { const auto r = pkt_get<PEvent>(p); exec_wait_event(l, (gpu_event*)(uintptr_t)r.event, r.value); break; }
        case CMD_BARRIER: exec_barrier(l, pkt_get<uint32_t>(p)); break;
        case CMD_REPORT_COUNTER: { const auto r = pkt_get<PCounter>(p); exec_report_counter(l, r.type, r.addr); break; }
        case CMD_RESET_COUNTER: exec_reset_counter(l, pkt_get<uint64_t>(p)); break;
        case CMD_SET_RENDER_ENABLE: exec_set_render_enable(l, pkt_get<int>(p)); break;
        case CMD_SET_RENDER_ENABLE_CONDITIONAL: { const auto r = pkt_get<PCond>(p); exec_set_render_enable_conditional(l, r.mode, r.addr); break; }
        case CMD_COPY_BUFFER_TO_BUFFER: { const auto r = pkt_get<PCopyBB>(p); exec_copy_buffer_to_buffer(l, r.src, r.dst, r.size); break; }
        case CMD_CLEAR_BUFFER: { const auto r = pkt_get<PClearBuf>(p); exec_clear_buffer(l, r.dst, r.size, r.value); break; }
        case CMD_UPDATE_UNIFORM_BUFFER: {
            const auto r = pkt_get<PUpdateUb>(p);
            exec_update_uniform_buffer(l, r.dst, r.size, p + sizeof r);
            break;
        }
        case CMD_SET_COPY_ROW_STRIDE: exec_set_copy_row_stride(l, pkt_get<int64_t>(p)); break;
        case CMD_COPY_BUFFER_TO_TEXTURE: {
            const auto r = pkt_get<PCopyBT>(p);
            exec_copy_buffer_to_texture(l, r.buf, r.tex, r.has_view ? &r.view : nullptr, &r.region, r.flags);
            break;
        }
        case CMD_COPY_TEXTURE_TO_BUFFER: {
            const auto r = pkt_get<PCopyBT>(p);
            exec_copy_texture_to_buffer(l, r.tex, r.has_view ? &r.view : nullptr, &r.region, r.buf, r.flags);
            break;
        }
        case CMD_COPY_TEXTURE_TO_TEXTURE: {
            const auto r = pkt_get<PCopyTT>(p);
            exec_copy_texture_to_texture(l, r.src, r.has_sv ? &r.sv : nullptr, &r.sr,
                                         r.dst, r.has_dv ? &r.dv : nullptr, &r.dr, r.flags);
            break;
        }
        case CMD_CLEAR_COLOR: { const auto r = pkt_get<PClearColor>(p); exec_clear_color(l, r.index, r.rgba, r.mask); break; }
        case CMD_CLEAR_DEPTH_STENCIL: {
            const auto r = pkt_get<PClearDS>(p);
            exec_clear_depth_stencil(l, r.depth, r.depth_mask, r.stencil, r.stencil_mask);
            break;
        }
        case CMD_CLEAR_TEXTURE: {
            const auto r = pkt_get<PClearTex>(p);
            exec_clear_texture(l, r.tex, r.has_view ? &r.view : nullptr, &r.region, r.color, r.mask, r.is_uint);
            break;
        }
        case CMD_SET_RENDER_TARGETS: {
            const auto r = pkt_get<PSetRT>(p);
            const nvn_view* cvs[8];
            for (int i = 0; i < r.n && i < 8; i++) cvs[i] = r.has_cview[i] ? &r.cview[i] : nullptr;
            exec_set_render_targets(l, r.n, r.color, cvs, r.depth, r.has_dview ? &r.dview : nullptr);
            break;
        }
        case CMD_SET_VIEWPORTS: {
            const auto r = pkt_get<PViewports>(p);
            float rects[16][4];
            const int cnt = std::clamp(r.n, 0, 16);
            if (cnt) std::memcpy(rects, p + sizeof r, (size_t)cnt * 16);
            exec_set_viewports(l, r.first, cnt, cnt ? rects : nullptr);
            break;
        }
        case CMD_SET_SCISSOR: { const auto r = pkt_get<PScissor>(p); exec_set_scissor(l, r.x, r.y, r.w, r.h); break; }
        case CMD_SET_DEPTH_RANGE: { const auto r = pkt_get<PDepthRange>(p); exec_set_depth_range(l, r.near_z, r.far_z); break; }
        case CMD_BIND_PROGRAM: {
            const auto r = pkt_get<PBindProg>(p);
            exec_bind_program(l, r.has_prog ? &r.prog : nullptr, r.stages);
            break;
        }
        case CMD_BIND_BLEND_STATE: { const auto r = pkt_get<nn::gfx::BlendTargetState>(p); exec_bind_blend_state(l, &r); break; }
        case CMD_BIND_COLOR_STATE: { const auto r = pkt_get<nn::gfx::ColorState>(p); exec_bind_color_state(l, &r); break; }
        case CMD_BIND_CHANNEL_MASK_STATE: { const auto r = pkt_get<nn::gfx::ChannelMaskState>(p); exec_bind_channel_mask_state(l, &r); break; }
        case CMD_BIND_MULTISAMPLE_STATE: { const auto r = pkt_get<nn::gfx::MultisampleState>(p); exec_bind_multisample_state(l, &r); break; }
        case CMD_BIND_POLYGON_STATE: { const auto r = pkt_get<nn::gfx::PolygonState>(p); exec_bind_polygon_state(l, &r); break; }
        case CMD_BIND_DEPTH_STENCIL_STATE: { const auto r = pkt_get<nn::gfx::DepthStencilTestState>(p); exec_bind_depth_stencil_state(l, &r); break; }
        case CMD_SET_BLEND_COLOR: { const auto r = pkt_get<PBlendColor>(p); exec_set_blend_color(l, r.rgba); break; }
        case CMD_SET_STENCIL: { const auto r = pkt_get<PStencil>(p); exec_set_stencil(l, r.face, r.which, r.value); break; }
        case CMD_SET_POLYGON_OFFSET_CLAMP: {
            const auto r = pkt_get<PPolyOffset>(p);
            exec_set_polygon_offset_clamp(l, r.factor, r.units, r.clamp);
            break;
        }
        case CMD_SET_DEPTH_CLAMP: exec_set_depth_clamp(l, pkt_get<int>(p)); break;
        case CMD_SET_RASTERIZER_DISCARD: exec_set_rasterizer_discard(l, pkt_get<int>(p)); break;
        case CMD_SET_PRIMITIVE_RESTART: { const auto r = pkt_get<PRestart>(p); exec_set_primitive_restart(l, r.enable, r.index); break; }
        case CMD_BIND_VERTEX_ATTRIBS: {
            const auto r = pkt_get<PSlice>(p);
            nn::gfx::VertexAttribState st[16];
            const int cnt = std::clamp(r.n, 0, 16);
            if (cnt) std::memcpy(st, p + sizeof r, (size_t)cnt * sizeof *st);
            exec_bind_vertex_attribs(l, r.first, cnt, cnt ? st : nullptr);
            break;
        }
        case CMD_BIND_VERTEX_STREAMS: {
            const auto r = pkt_get<PSlice>(p);
            nn::gfx::VertexStreamState st[16];
            const int cnt = std::clamp(r.n, 0, 16);
            if (cnt) std::memcpy(st, p + sizeof r, (size_t)cnt * sizeof(nn::gfx::VertexStreamState));
            exec_bind_vertex_streams(l, r.first, cnt, cnt ? st : nullptr);
            break;
        }
        case CMD_BIND_VERTEX_BUFFERS: {
            const auto r = pkt_get<PSlice>(p);
            NVNbufferRange rg[16];
            const int cnt = std::clamp(r.n, 0, 16);
            if (cnt) std::memcpy(rg, p + sizeof r, (size_t)cnt * sizeof(NVNbufferRange));
            exec_bind_vertex_buffers(l, r.first, cnt, cnt ? rg : nullptr);
            break;
        }
        case CMD_BIND_UNIFORM_BUFFER: { const auto r = pkt_get<PBindBuf>(p); exec_bind_uniform_buffer(l, r.stage, r.slot, r.addr, r.size); break; }
        case CMD_BIND_STORAGE_BUFFER: { const auto r = pkt_get<PBindBuf>(p); exec_bind_storage_buffer(l, r.stage, r.slot, r.addr, r.size); break; }
        case CMD_BIND_BUFFERS_DEFERRED: {
            const auto r = pkt_get<PBindBufsDef>(p);
            NVNbufferRange rg[16];
            const int cnt = std::clamp(r.n, 0, 16);
            if (cnt) std::memcpy(rg, p + sizeof r, (size_t)cnt * sizeof(NVNbufferRange));
            exec_bind_buffers_deferred(l, r.ssbo, r.stage, r.first, cnt, r.src, cnt ? rg : nullptr);
            break;
        }
        case CMD_BIND_TEXTURES: {
            const auto r = pkt_get<PBindHandles>(p);
            uint64_t hs[32];
            const int cnt = std::clamp(r.n, 0, 32);
            if (cnt) std::memcpy(hs, p + sizeof r, (size_t)cnt * sizeof(uint64_t));
            exec_bind_textures(l, r.stage, r.first, cnt, r.src, cnt ? hs : nullptr);
            break;
        }
        case CMD_BIND_SAMPLERS: {
            const auto r = pkt_get<PBindHandles>(p);
            uint64_t hs[32];
            const int cnt = std::clamp(r.n, 0, 32);
            if (cnt) std::memcpy(hs, p + sizeof r, (size_t)cnt * sizeof(uint64_t));
            exec_bind_samplers(l, r.stage, r.first, cnt, r.src, cnt ? hs : nullptr);
            break;
        }
        case CMD_BIND_IMAGES: {
            const auto r = pkt_get<PBindHandles>(p);
            uint64_t hs[32];
            const int cnt = std::clamp(r.n, 0, 32);
            if (cnt) std::memcpy(hs, p + sizeof r, (size_t)cnt * sizeof(uint64_t));
            exec_bind_images(l, r.stage, r.first, cnt, r.src, cnt ? hs : nullptr);
            break;
        }
        case CMD_SET_TEXTURE_POOL:
        case CMD_SET_SAMPLER_POOL:
            break;
        case CMD_PUSH_CONSTANTS: {
            const auto r = pkt_get<PPushConst>(p);
            exec_push_constants(l, r.stage, r.offset, r.size, p + sizeof r);
            break;
        }
        case CMD_DRAW_ARRAYS: {
            const auto r = pkt_get<PDrawArrays>(p);
            exec_draw_arrays(l, r.prim, r.first, r.count, r.base_instance, r.instances);
            break;
        }
        case CMD_DRAW_ELEMENTS: {
            const auto r = pkt_get<PDrawElements>(p);
            exec_draw_elements(l, r.prim, r.itype, r.count, r.base_vertex, r.base_instance, r.instances, r.ibuf);
            break;
        }
        case CMD_DRAW_INDIRECT: {
            const auto r = pkt_get<PDrawIndirect>(p);
            exec_draw_indirect(l, r.indexed, r.prim, r.itype, r.ibuf, r.indirect, r.count_addr, r.max_draws, r.stride);
            break;
        }
        case CMD_DRAW_MESH: {
            const auto r = pkt_get<PDrawMesh>(p);
            exec_draw_mesh(l, r.kind, r.x, r.y, r.z, r.indirect, r.count_addr, r.max_draws, r.stride);
            break;
        }
        case CMD_DISPATCH_COMPUTE: { const auto r = pkt_get<PDispatch>(p); exec_dispatch_compute(l, r.x, r.y, r.z); break; }
        case CMD_DISPATCH_COMPUTE_INDIRECT: exec_dispatch_compute_indirect(l, pkt_get<uint64_t>(p)); break;
        default: break;
        }
        l->last_op2 = l->last_op, l->last_op = h.kind;
    }
}

}  // namespace hsd
