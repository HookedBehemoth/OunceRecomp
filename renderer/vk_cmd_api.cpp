/* Direct, typed Vulkan command-recording entry points (renderer/api/gpu_cmd_api.h).
   Stage 2 single-pass recording: every per-frame NVN command calls straight into its typed Vulkan recorder on the
   calling thread with zero NOP_* serialization/decoding. Compact typed replay packets are used strictly for
   pre-recorded load-time lists (l->packet) expanded into callers at gpu_list_call. */
#include "gpu_cmd_api.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

#include "os.h"
#include "vk_compute.h"
#include "vk_draw.h"
#include "vk_internal.h"
#include "vk_lists.h"
#include "vk_pass.h"
#include "vk_state.h"

namespace hsd {
namespace {

// ---- Direct execution helpers (called directly on per-frame lists, and on packet replay) ----

void exec_signal_event(List* l, uint64_t gpu, uint32_t mode, uint32_t value) {
    pass_cut(l);
    FrameOp o;
    o.kind = FrameOpKind::SignalEvent, o.addr = gpu, o.mode = mode, o.value = value, o.seg = (uint32_t)l->segs.size();
    l->ops.push_back(o);
}

void exec_wait_event(List* l, uint64_t gpu, uint32_t mode, uint32_t value) {
    pass_cut(l);
    FrameOp o;
    o.kind = FrameOpKind::WaitEvent, o.addr = gpu, o.mode = mode, o.value = value, o.seg = (uint32_t)l->segs.size();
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
void exec_bind_blend_state(List* l, const nvn_blend_st* st) { if (st) state_bind_blend(draw_state_mut(l), *st); }
void exec_bind_color_state(List* l, const nvn_color_st* st) { if (st) state_bind_color(draw_state_mut(l), *st); }
void exec_bind_channel_mask_state(List* l, const nvn_chmask_st* st) { if (st) state_bind_channel_mask(draw_state_mut(l), *st); }
void exec_bind_multisample_state(List* l, const nvn_ms_st* st) { if (st) state_bind_multisample(draw_state_mut(l), *st); }
void exec_bind_polygon_state(List* l, const nvn_poly_st* st) { if (st) state_bind_polygon(draw_state_mut(l), *st); }
void exec_bind_depth_stencil_state(List* l, const nvn_ds_st* st) { if (st) state_bind_depth_stencil(draw_state_mut(l), *st); }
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

void exec_bind_vertex_attribs(List* l, int first, int n, const uint32_t* st) {
    state_bind_vertex_attribs(draw_state_mut(l), first, n, st);
}
void exec_bind_vertex_streams(List* l, int first, int n, const nvn_vs_st* st) {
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

// ---- Compact typed packet storage (load-time pre-recorded lists ONLY: l->packet == true) ----

struct PktHdr {
    uint32_t kind;
    uint32_t size;   // payload bytes following this header
};

template <class T>
void pkt_put(List* l, CmdKind kind, const T& rec) {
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

struct PEvent { uint64_t gpu; uint32_t mode, value; };
struct PCounter { uint64_t type, addr; };
struct PCond { int mode; uint64_t addr; };
struct PCopyBB { uint64_t src, dst, size; };
struct PClearBuf { uint64_t dst, size; uint32_t value; };
struct PUpdateUb { uint64_t dst, size; };
struct PCopyBT { uint64_t buf; const nvn_tex* tex; nvn_view view; NVNcopyRegion region; int flags; uint8_t has_view; };
struct PCopyTT { const nvn_tex* src; const nvn_tex* dst; nvn_view sv, dv; NVNcopyRegion sr, dr; int flags; uint8_t has_sv, has_dv; };
struct PClearColor { int index, mask; float rgba[4]; };
struct PClearDS { float depth; int depth_mask, stencil, stencil_mask; };
struct PClearTex { const nvn_tex* tex; nvn_view view; NVNcopyRegion region; uint8_t color[16]; int mask, is_uint; uint8_t has_view; };
struct PSetRT { int n; const nvn_tex* color[8]; nvn_view cview[8]; uint8_t has_cview[8]; const nvn_tex* depth; nvn_view dview; uint8_t has_dview; };
struct PViewports { int first, n; };
struct PScissor { int x, y, w, h; };
struct PDepthRange { float near_z, far_z; };
struct PBindProg { nvn_prog prog; int stages; uint8_t has_prog; };
struct PBlendColor { float rgba[4]; };
struct PStencil { int face, which, value; };
struct PPolyOffset { float factor, units, clamp; };
struct PRestart { int enable, index; };
struct PSlice { int first, n; };
struct PBindBuf { int stage, slot; uint64_t addr, size; };
struct PBindBufsDef { int ssbo, stage, first, n; uint64_t src; };
struct PBindHandles { int stage, first, n; uint64_t src; };
struct PPushConst { uint32_t stage, offset, size; };
struct PDrawArrays { int prim, first, count, base_instance, instances; };
struct PDrawElements { int prim, itype, count, base_vertex, base_instance, instances; uint64_t ibuf; };
struct PDrawIndirect { int indexed, prim, itype, max_draws, stride; uint64_t ibuf, indirect, count_addr; };
struct PDrawMesh { int kind, x, y, z, max_draws, stride; uint64_t indirect, count_addr; };
struct PDispatch { int x, y, z; };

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

// ---- The 52 direct GpuCmdApi entry points ----

void api_signal_event(void* list, uint64_t gpu, uint32_t mode, uint32_t value) {
    CMD_ENTER(list, CMD_SIGNAL_EVENT);
    if (l->packet) return pkt_put(l, CMD_SIGNAL_EVENT, PEvent{gpu, mode, value});
    exec_signal_event(l, gpu, mode, value);
}

void api_wait_event(void* list, uint64_t gpu, uint32_t mode, uint32_t value) {
    CMD_ENTER(list, CMD_WAIT_EVENT);
    if (l->packet) return pkt_put(l, CMD_WAIT_EVENT, PEvent{gpu, mode, value});
    exec_wait_event(l, gpu, mode, value);
}

void api_barrier(void* list, uint32_t bits) {
    CMD_ENTER(list, CMD_BARRIER);
    if (l->packet) return pkt_put(l, CMD_BARRIER, bits);
    exec_barrier(l, bits);
}

void api_report_counter(void* list, uint64_t type, uint64_t addr) {
    CMD_ENTER(list, CMD_REPORT_COUNTER);
    if (l->packet) return pkt_put(l, CMD_REPORT_COUNTER, PCounter{type, addr});
    exec_report_counter(l, type, addr);
}

void api_reset_counter(void* list, uint64_t type) {
    CMD_ENTER(list, CMD_RESET_COUNTER);
    if (l->packet) return pkt_put(l, CMD_RESET_COUNTER, type);
    exec_reset_counter(l, type);
}

void api_set_render_enable(void* list, int enable) {
    CMD_ENTER(list, CMD_SET_RENDER_ENABLE);
    if (l->packet) return pkt_put(l, CMD_SET_RENDER_ENABLE, enable);
    exec_set_render_enable(l, enable);
}

void api_set_render_enable_conditional(void* list, int mode, uint64_t addr) {
    CMD_ENTER(list, CMD_SET_RENDER_ENABLE_CONDITIONAL);
    if (l->packet) return pkt_put(l, CMD_SET_RENDER_ENABLE_CONDITIONAL, PCond{mode, addr});
    exec_set_render_enable_conditional(l, mode, addr);
}

void api_copy_buffer_to_buffer(void* list, uint64_t src, uint64_t dst, uint64_t size) {
    CMD_ENTER(list, CMD_COPY_BUFFER_TO_BUFFER);
    if (l->packet) return pkt_put(l, CMD_COPY_BUFFER_TO_BUFFER, PCopyBB{src, dst, size});
    exec_copy_buffer_to_buffer(l, src, dst, size);
}

void api_clear_buffer(void* list, uint64_t dst, uint64_t size, uint32_t value) {
    CMD_ENTER(list, CMD_CLEAR_BUFFER);
    if (l->packet) return pkt_put(l, CMD_CLEAR_BUFFER, PClearBuf{dst, size, value});
    exec_clear_buffer(l, dst, size, value);
}

void api_update_uniform_buffer(void* list, uint64_t dst, uint64_t size, const void* data) {
    CMD_ENTER(list, CMD_UPDATE_UNIFORM_BUFFER);
    if (l->packet) return pkt_put_var(l, CMD_UPDATE_UNIFORM_BUFFER, PUpdateUb{dst, size}, data, (size_t)size);
    exec_update_uniform_buffer(l, dst, size, data);
}

void api_set_copy_row_stride(void* list, int64_t stride) {
    CMD_ENTER(list, CMD_SET_COPY_ROW_STRIDE);
    if (l->packet) return pkt_put(l, CMD_SET_COPY_ROW_STRIDE, stride);
    exec_set_copy_row_stride(l, stride);
}

void api_copy_buffer_to_texture(void* list, uint64_t buf, const nvn_tex* tex, const nvn_view* view,
                                const NVNcopyRegion* region, int flags) {
    CMD_ENTER(list, CMD_COPY_BUFFER_TO_TEXTURE);
    if (l->packet) {
        PCopyBT r{};
        r.buf = buf, r.tex = tex, r.flags = flags, r.has_view = view != nullptr;
        if (view) r.view = *view;
        if (region) r.region = *region;
        return pkt_put(l, CMD_COPY_BUFFER_TO_TEXTURE, r);
    }
    exec_copy_buffer_to_texture(l, buf, tex, view, region, flags);
}

void api_copy_texture_to_buffer(void* list, const nvn_tex* tex, const nvn_view* view,
                                const NVNcopyRegion* region, uint64_t buf, int flags) {
    CMD_ENTER(list, CMD_COPY_TEXTURE_TO_BUFFER);
    if (l->packet) {
        PCopyBT r{};
        r.buf = buf, r.tex = tex, r.flags = flags, r.has_view = view != nullptr;
        if (view) r.view = *view;
        if (region) r.region = *region;
        return pkt_put(l, CMD_COPY_TEXTURE_TO_BUFFER, r);
    }
    exec_copy_texture_to_buffer(l, tex, view, region, buf, flags);
}

void api_copy_texture_to_texture(void* list, const nvn_tex* src, const nvn_view* sv, const NVNcopyRegion* sr,
                                 const nvn_tex* dst, const nvn_view* dv, const NVNcopyRegion* dr, int flags) {
    CMD_ENTER(list, CMD_COPY_TEXTURE_TO_TEXTURE);
    if (l->packet) {
        PCopyTT r{};
        r.src = src, r.dst = dst, r.flags = flags, r.has_sv = sv != nullptr, r.has_dv = dv != nullptr;
        if (sv) r.sv = *sv;
        if (dv) r.dv = *dv;
        if (sr) r.sr = *sr;
        if (dr) r.dr = *dr;
        return pkt_put(l, CMD_COPY_TEXTURE_TO_TEXTURE, r);
    }
    exec_copy_texture_to_texture(l, src, sv, sr, dst, dv, dr, flags);
}

void api_clear_color(void* list, int index, const float rgba[4], int mask) {
    CMD_ENTER(list, CMD_CLEAR_COLOR);
    if (l->packet) {
        PClearColor r{index, mask, {}};
        if (rgba) std::memcpy(r.rgba, rgba, 16);
        return pkt_put(l, CMD_CLEAR_COLOR, r);
    }
    exec_clear_color(l, index, rgba, mask);
}

void api_clear_depth_stencil(void* list, float depth, int depth_mask, int stencil, int stencil_mask) {
    CMD_ENTER(list, CMD_CLEAR_DEPTH_STENCIL);
    if (l->packet) return pkt_put(l, CMD_CLEAR_DEPTH_STENCIL, PClearDS{depth, depth_mask, stencil, stencil_mask});
    exec_clear_depth_stencil(l, depth, depth_mask, stencil, stencil_mask);
}

void api_clear_texture(void* list, const nvn_tex* tex, const nvn_view* view, const NVNcopyRegion* region,
                       const void* color, int mask, int is_uint) {
    CMD_ENTER(list, CMD_CLEAR_TEXTURE);
    if (l->packet) {
        PClearTex r{};
        r.tex = tex, r.mask = mask, r.is_uint = is_uint, r.has_view = view != nullptr;
        if (view) r.view = *view;
        if (region) r.region = *region;
        if (color) std::memcpy(r.color, color, 16);
        return pkt_put(l, CMD_CLEAR_TEXTURE, r);
    }
    exec_clear_texture(l, tex, view, region, color, mask, is_uint);
}

void api_set_render_targets(void* list, int n, const nvn_tex* const* colors, const nvn_view* const* cviews,
                            const nvn_tex* depth, const nvn_view* dview) {
    CMD_ENTER(list, CMD_SET_RENDER_TARGETS);
    if (l->packet) {
        PSetRT r{};
        r.n = std::clamp(n, 0, 8);
        for (int i = 0; i < r.n; i++) {
            r.color[i] = colors ? colors[i] : nullptr;
            r.has_cview[i] = cviews && cviews[i] != nullptr;
            if (r.has_cview[i]) r.cview[i] = *cviews[i];
        }
        r.depth = depth, r.has_dview = dview != nullptr;
        if (dview) r.dview = *dview;
        return pkt_put(l, CMD_SET_RENDER_TARGETS, r);
    }
    exec_set_render_targets(l, n, colors, cviews, depth, dview);
}

void api_set_viewports(void* list, int first, int n, const float (*rects)[4]) {
    CMD_ENTER(list, CMD_SET_VIEWPORTS);
    if (l->packet) {
        const int cnt = std::clamp(n, 0, 16);
        return pkt_put_var(l, CMD_SET_VIEWPORTS, PViewports{first, cnt}, rects, (size_t)cnt * 16);
    }
    exec_set_viewports(l, first, n, rects);
}

void api_set_scissor(void* list, int x, int y, int w, int h) {
    CMD_ENTER(list, CMD_SET_SCISSOR);
    if (l->packet) return pkt_put(l, CMD_SET_SCISSOR, PScissor{x, y, w, h});
    exec_set_scissor(l, x, y, w, h);
}

void api_set_depth_range(void* list, float near_z, float far_z) {
    CMD_ENTER(list, CMD_SET_DEPTH_RANGE);
    if (l->packet) return pkt_put(l, CMD_SET_DEPTH_RANGE, PDepthRange{near_z, far_z});
    exec_set_depth_range(l, near_z, far_z);
}

void api_bind_program(void* list, const nvn_prog* prog, int stages) {
    CMD_ENTER(list, CMD_BIND_PROGRAM);
    if (l->packet) {
        PBindProg r{};
        r.stages = stages, r.has_prog = prog != nullptr;
        if (prog) r.prog = *prog;
        return pkt_put(l, CMD_BIND_PROGRAM, r);
    }
    exec_bind_program(l, prog, stages);
}

void api_bind_blend_state(void* list, const nvn_blend_st* st) {
    CMD_ENTER(list, CMD_BIND_BLEND_STATE);
    if (!st) return;
    if (l->packet) return pkt_put(l, CMD_BIND_BLEND_STATE, *st);
    exec_bind_blend_state(l, st);
}

void api_bind_color_state(void* list, const nvn_color_st* st) {
    CMD_ENTER(list, CMD_BIND_COLOR_STATE);
    if (!st) return;
    if (l->packet) return pkt_put(l, CMD_BIND_COLOR_STATE, *st);
    exec_bind_color_state(l, st);
}

void api_bind_channel_mask_state(void* list, const nvn_chmask_st* st) {
    CMD_ENTER(list, CMD_BIND_CHANNEL_MASK_STATE);
    if (!st) return;
    if (l->packet) return pkt_put(l, CMD_BIND_CHANNEL_MASK_STATE, *st);
    exec_bind_channel_mask_state(l, st);
}

void api_bind_multisample_state(void* list, const nvn_ms_st* st) {
    CMD_ENTER(list, CMD_BIND_MULTISAMPLE_STATE);
    if (!st) return;
    if (l->packet) return pkt_put(l, CMD_BIND_MULTISAMPLE_STATE, *st);
    exec_bind_multisample_state(l, st);
}

void api_bind_polygon_state(void* list, const nvn_poly_st* st) {
    CMD_ENTER(list, CMD_BIND_POLYGON_STATE);
    if (!st) return;
    if (l->packet) return pkt_put(l, CMD_BIND_POLYGON_STATE, *st);
    exec_bind_polygon_state(l, st);
}

void api_bind_depth_stencil_state(void* list, const nvn_ds_st* st) {
    CMD_ENTER(list, CMD_BIND_DEPTH_STENCIL_STATE);
    if (!st) return;
    if (l->packet) return pkt_put(l, CMD_BIND_DEPTH_STENCIL_STATE, *st);
    exec_bind_depth_stencil_state(l, st);
}

void api_set_blend_color(void* list, const float rgba[4]) {
    CMD_ENTER(list, CMD_SET_BLEND_COLOR);
    if (l->packet) {
        PBlendColor r{};
        if (rgba) std::memcpy(r.rgba, rgba, 16);
        return pkt_put(l, CMD_SET_BLEND_COLOR, r);
    }
    exec_set_blend_color(l, rgba);
}

void api_set_stencil(void* list, int face, int which, int value) {
    CMD_ENTER(list, CMD_SET_STENCIL);
    if (l->packet) return pkt_put(l, CMD_SET_STENCIL, PStencil{face, which, value});
    exec_set_stencil(l, face, which, value);
}

void api_set_polygon_offset_clamp(void* list, float factor, float units, float clamp) {
    CMD_ENTER(list, CMD_SET_POLYGON_OFFSET_CLAMP);
    if (l->packet) return pkt_put(l, CMD_SET_POLYGON_OFFSET_CLAMP, PPolyOffset{factor, units, clamp});
    exec_set_polygon_offset_clamp(l, factor, units, clamp);
}

void api_set_depth_clamp(void* list, int enable) {
    CMD_ENTER(list, CMD_SET_DEPTH_CLAMP);
    if (l->packet) return pkt_put(l, CMD_SET_DEPTH_CLAMP, enable);
    exec_set_depth_clamp(l, enable);
}

void api_set_rasterizer_discard(void* list, int enable) {
    CMD_ENTER(list, CMD_SET_RASTERIZER_DISCARD);
    if (l->packet) return pkt_put(l, CMD_SET_RASTERIZER_DISCARD, enable);
    exec_set_rasterizer_discard(l, enable);
}

void api_set_primitive_restart(void* list, int enable, int index) {
    CMD_ENTER(list, CMD_SET_PRIMITIVE_RESTART);
    if (l->packet) return pkt_put(l, CMD_SET_PRIMITIVE_RESTART, PRestart{enable, index});
    exec_set_primitive_restart(l, enable, index);
}

void api_bind_vertex_attribs(void* list, int first, int n, const uint32_t* st) {
    CMD_ENTER(list, CMD_BIND_VERTEX_ATTRIBS);
    if (l->packet) {
        const int cnt = std::clamp(n, 0, 16);
        return pkt_put_var(l, CMD_BIND_VERTEX_ATTRIBS, PSlice{first, cnt}, st, (size_t)cnt * sizeof(uint32_t));
    }
    exec_bind_vertex_attribs(l, first, n, st);
}

void api_bind_vertex_streams(void* list, int first, int n, const nvn_vs_st* st) {
    CMD_ENTER(list, CMD_BIND_VERTEX_STREAMS);
    if (l->packet) {
        const int cnt = std::clamp(n, 0, 16);
        return pkt_put_var(l, CMD_BIND_VERTEX_STREAMS, PSlice{first, cnt}, st, (size_t)cnt * sizeof(nvn_vs_st));
    }
    exec_bind_vertex_streams(l, first, n, st);
}

void api_bind_vertex_buffers(void* list, int first, int n, const NVNbufferRange* ranges) {
    CMD_ENTER(list, CMD_BIND_VERTEX_BUFFERS);
    if (l->packet) {
        const int cnt = std::clamp(n, 0, 16);
        return pkt_put_var(l, CMD_BIND_VERTEX_BUFFERS, PSlice{first, cnt}, ranges, (size_t)cnt * sizeof(NVNbufferRange));
    }
    exec_bind_vertex_buffers(l, first, n, ranges);
}

void api_bind_uniform_buffer(void* list, int stage, int slot, uint64_t addr, uint64_t size) {
    CMD_ENTER(list, CMD_BIND_UNIFORM_BUFFER);
    if (l->packet) return pkt_put(l, CMD_BIND_UNIFORM_BUFFER, PBindBuf{stage, slot, addr, size});
    exec_bind_uniform_buffer(l, stage, slot, addr, size);
}

void api_bind_storage_buffer(void* list, int stage, int slot, uint64_t addr, uint64_t size) {
    CMD_ENTER(list, CMD_BIND_STORAGE_BUFFER);
    if (l->packet) return pkt_put(l, CMD_BIND_STORAGE_BUFFER, PBindBuf{stage, slot, addr, size});
    exec_bind_storage_buffer(l, stage, slot, addr, size);
}

void api_bind_buffers_deferred(void* list, int ssbo, int stage, int first, int n, uint64_t src, const NVNbufferRange* ranges) {
    CMD_ENTER(list, CMD_BIND_BUFFERS_DEFERRED);
    if (l->packet) {
        const int cnt = std::clamp(n, 0, 16);
        return pkt_put_var(l, CMD_BIND_BUFFERS_DEFERRED, PBindBufsDef{ssbo, stage, first, cnt, src}, ranges,
                           (size_t)cnt * sizeof(NVNbufferRange));
    }
    exec_bind_buffers_deferred(l, ssbo, stage, first, n, src, ranges);
}

void api_bind_textures(void* list, int stage, int first, int n, uint64_t src, const uint64_t* handles) {
    CMD_ENTER(list, CMD_BIND_TEXTURES);
    if (l->packet) {
        const int cnt = std::clamp(n, 0, 32);
        return pkt_put_var(l, CMD_BIND_TEXTURES, PBindHandles{stage, first, cnt, src}, handles, (size_t)cnt * sizeof(uint64_t));
    }
    exec_bind_textures(l, stage, first, n, src, handles);
}

void api_bind_samplers(void* list, int stage, int first, int n, uint64_t src, const uint64_t* handles) {
    CMD_ENTER(list, CMD_BIND_SAMPLERS);
    if (l->packet) {
        const int cnt = std::clamp(n, 0, 32);
        return pkt_put_var(l, CMD_BIND_SAMPLERS, PBindHandles{stage, first, cnt, src}, handles, (size_t)cnt * sizeof(uint64_t));
    }
    exec_bind_samplers(l, stage, first, n, src, handles);
}

void api_bind_images(void* list, int stage, int first, int n, uint64_t src, const uint64_t* handles) {
    CMD_ENTER(list, CMD_BIND_IMAGES);
    if (l->packet) {
        const int cnt = std::clamp(n, 0, 32);
        return pkt_put_var(l, CMD_BIND_IMAGES, PBindHandles{stage, first, cnt, src}, handles, (size_t)cnt * sizeof(uint64_t));
    }
    exec_bind_images(l, stage, first, n, src, handles);
}

void api_set_texture_pool(void* list, const nvn_dpool* pool) {
    (void)pool;
    CMD_ENTER(list, CMD_SET_TEXTURE_POOL);
}

void api_set_sampler_pool(void* list, const nvn_dpool* pool) {
    (void)pool;
    CMD_ENTER(list, CMD_SET_SAMPLER_POOL);
}

void api_push_constants(void* list, uint32_t stage, uint32_t offset, uint32_t size, const void* data) {
    CMD_ENTER(list, CMD_PUSH_CONSTANTS);
    if (l->packet) return pkt_put_var(l, CMD_PUSH_CONSTANTS, PPushConst{stage, offset, size}, data, size);
    exec_push_constants(l, stage, offset, size, data);
}

void api_draw_arrays(void* list, int prim, int first, int count, int base_instance, int instances) {
    CMD_ENTER(list, CMD_DRAW_ARRAYS);
    if (l->packet) return pkt_put(l, CMD_DRAW_ARRAYS, PDrawArrays{prim, first, count, base_instance, instances});
    exec_draw_arrays(l, prim, first, count, base_instance, instances);
}

void api_draw_elements(void* list, int prim, int itype, int count, int base_vertex, int base_instance,
                       int instances, uint64_t ibuf) {
    CMD_ENTER(list, CMD_DRAW_ELEMENTS);
    if (l->packet)
        return pkt_put(l, CMD_DRAW_ELEMENTS, PDrawElements{prim, itype, count, base_vertex, base_instance, instances, ibuf});
    exec_draw_elements(l, prim, itype, count, base_vertex, base_instance, instances, ibuf);
}

void api_draw_indirect(void* list, int indexed, int prim, int itype, uint64_t ibuf, uint64_t indirect,
                       uint64_t count_addr, int max_draws, int stride) {
    CMD_ENTER(list, CMD_DRAW_INDIRECT);
    if (l->packet)
        return pkt_put(l, CMD_DRAW_INDIRECT, PDrawIndirect{indexed, prim, itype, max_draws, stride, ibuf, indirect, count_addr});
    exec_draw_indirect(l, indexed, prim, itype, ibuf, indirect, count_addr, max_draws, stride);
}

void api_draw_mesh(void* list, int kind, int x, int y, int z, uint64_t indirect, uint64_t count_addr,
                   int max_draws, int stride) {
    CMD_ENTER(list, CMD_DRAW_MESH);
    if (l->packet)
        return pkt_put(l, CMD_DRAW_MESH, PDrawMesh{kind, x, y, z, max_draws, stride, indirect, count_addr});
    exec_draw_mesh(l, kind, x, y, z, indirect, count_addr, max_draws, stride);
}

void api_dispatch_compute(void* list, int x, int y, int z) {
    CMD_ENTER(list, CMD_DISPATCH_COMPUTE);
    if (l->packet) return pkt_put(l, CMD_DISPATCH_COMPUTE, PDispatch{x, y, z});
    exec_dispatch_compute(l, x, y, z);
}

void api_dispatch_compute_indirect(void* list, uint64_t addr) {
    CMD_ENTER(list, CMD_DISPATCH_COMPUTE_INDIRECT);
    if (l->packet) return pkt_put(l, CMD_DISPATCH_COMPUTE_INDIRECT, addr);
    exec_dispatch_compute_indirect(l, addr);
}

const GpuCmdApi kCmdApi = {
    api_signal_event,
    api_wait_event,
    api_barrier,
    api_report_counter,
    api_reset_counter,
    api_set_render_enable,
    api_set_render_enable_conditional,
    api_copy_buffer_to_buffer,
    api_clear_buffer,
    api_update_uniform_buffer,
    api_set_copy_row_stride,
    api_copy_buffer_to_texture,
    api_copy_texture_to_buffer,
    api_copy_texture_to_texture,
    api_clear_color,
    api_clear_depth_stencil,
    api_clear_texture,
    api_set_render_targets,
    api_set_viewports,
    api_set_scissor,
    api_set_depth_range,
    api_bind_program,
    api_bind_blend_state,
    api_bind_color_state,
    api_bind_channel_mask_state,
    api_bind_multisample_state,
    api_bind_polygon_state,
    api_bind_depth_stencil_state,
    api_set_blend_color,
    api_set_stencil,
    api_set_polygon_offset_clamp,
    api_set_depth_clamp,
    api_set_rasterizer_discard,
    api_set_primitive_restart,
    api_bind_vertex_attribs,
    api_bind_vertex_streams,
    api_bind_vertex_buffers,
    api_bind_uniform_buffer,
    api_bind_storage_buffer,
    api_bind_buffers_deferred,
    api_bind_textures,
    api_bind_samplers,
    api_bind_images,
    api_set_texture_pool,
    api_set_sampler_pool,
    api_push_constants,
    api_draw_arrays,
    api_draw_elements,
    api_draw_indirect,
    api_draw_mesh,
    api_dispatch_compute,
    api_dispatch_compute_indirect,
};

template <class T>
T pkt_get(const uint8_t* p) {
    T v;
    std::memcpy(&v, p, sizeof v);
    return v;
}

}  // namespace

void cmd_replay_packet(List* l, const uint8_t* data, size_t size) {
    for (size_t at = 0; at + sizeof(PktHdr) <= size;) {
        PktHdr h;
        std::memcpy(&h, data + at, sizeof h);
        const uint8_t* p = data + at + sizeof h;
        const size_t step = sizeof h + ((h.size + 7) & ~(size_t)7);
        if (at + step > size) break;
        at += step;
        switch ((CmdKind)h.kind) {
        case CMD_SIGNAL_EVENT: { const auto r = pkt_get<PEvent>(p); exec_signal_event(l, r.gpu, r.mode, r.value); break; }
        case CMD_WAIT_EVENT: { const auto r = pkt_get<PEvent>(p); exec_wait_event(l, r.gpu, r.mode, r.value); break; }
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
        case CMD_BIND_BLEND_STATE: { const auto r = pkt_get<nvn_blend_st>(p); exec_bind_blend_state(l, &r); break; }
        case CMD_BIND_COLOR_STATE: { const auto r = pkt_get<nvn_color_st>(p); exec_bind_color_state(l, &r); break; }
        case CMD_BIND_CHANNEL_MASK_STATE: { const auto r = pkt_get<nvn_chmask_st>(p); exec_bind_channel_mask_state(l, &r); break; }
        case CMD_BIND_MULTISAMPLE_STATE: { const auto r = pkt_get<nvn_ms_st>(p); exec_bind_multisample_state(l, &r); break; }
        case CMD_BIND_POLYGON_STATE: { const auto r = pkt_get<nvn_poly_st>(p); exec_bind_polygon_state(l, &r); break; }
        case CMD_BIND_DEPTH_STENCIL_STATE: { const auto r = pkt_get<nvn_ds_st>(p); exec_bind_depth_stencil_state(l, &r); break; }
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
            uint32_t st[16];
            const int cnt = std::clamp(r.n, 0, 16);
            if (cnt) std::memcpy(st, p + sizeof r, (size_t)cnt * sizeof(uint32_t));
            exec_bind_vertex_attribs(l, r.first, cnt, cnt ? st : nullptr);
            break;
        }
        case CMD_BIND_VERTEX_STREAMS: {
            const auto r = pkt_get<PSlice>(p);
            nvn_vs_st st[16];
            const int cnt = std::clamp(r.n, 0, 16);
            if (cnt) std::memcpy(st, p + sizeof r, (size_t)cnt * sizeof(nvn_vs_st));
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

extern "C" MKWVK_EXPORT const GpuCmdApi* gpu_cmd_api(void) { return &hsd::kCmdApi; }
