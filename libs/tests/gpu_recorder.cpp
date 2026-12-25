#include "gpu_recorder.h"

#include <type_traits>

#include "gpu_cmd_api.h"
#include "gpu_object_api.h"
#include "hos_window.h"
#include "vk_list_api.h"

namespace nn::test::gpu {
namespace {

constexpr s32 kMaxCalls = 256;
Call s_Calls[kMaxCalls];
s32 s_CallCount = 0;
s32 s_TextureRegistrations = 0;
s32 s_Programs = 0;
constexpr Call s_None = {};

template <typename T>
u64 ToArg(T value) {
    if constexpr (std::is_pointer_v<T>) {
        return reinterpret_cast<u64>(value);
    } else if constexpr (std::is_same_v<T, float>) {
        u64 bits = 0;
        std::memcpy(&bits, &value, sizeof(value));
        return bits;
    } else {
        return static_cast<u64>(static_cast<s64>(value));
    }
}

template <typename... Args>
void Keep(const char* pName, const void* pList, Args... args) {
    static_assert(sizeof...(Args) <= Call::MaxArgs);
    if (s_CallCount < kMaxCalls) s_Calls[s_CallCount++] = {pName, pList, {ToArg(args)...}};
}

}  // namespace

s32 GetProgramCount() { return s_Programs; }
s32 GetTextureRegistrations() { return s_TextureRegistrations; }

void Reset() {
    s_CallCount = 0;
}

s32 Count(const char* pName) {
    s32 count = 0;
    for (s32 i = 0; i < s_CallCount; ++i) count += std::strcmp(s_Calls[i].pName, pName) == 0;
    return count;
}

const Call& Last(const char* pName) {
    for (s32 i = s_CallCount; i-- > 0;) {
        if (std::strcmp(s_Calls[i].pName, pName) == 0) return s_Calls[i];
    }
    return s_None;
}

}  // namespace nn::test::gpu

using nn::test::gpu::Keep;

extern "C" {

// (runtime/hos.h: what a command says once; weak, for the tests that link libs/src/ounce/ounce_Log.cpp)
__attribute__((weak)) void hos_log(const char*, ...) {}

__attribute__((weak)) void hos_bench_recording(int) {}

// (a list is an int, its holders' count; the one begun last is the open one)
static int s_OpenList;
void* gpu_list_begin(const gpu_list_info* info) {
    Keep("list_begin", nullptr, info->kind, info->load_kind, info->pass_key);
    s_OpenList = 1;
    return &s_OpenList;
}
void gpu_list_end(void* list) { Keep("list_end", list); }
void gpu_list_call(void* list, void* const* ppLists, uint32_t count) { Keep("list_call", list, count, ppLists); }
void gpu_list_hold(void* list) { ++*static_cast<int*>(list); }
void gpu_list_released(void* list) { --*static_cast<int*>(list); }

// (a queue is its submissions' count, which is its fence too)
gpu_queue* gpu_queue_create(void) { return reinterpret_cast<gpu_queue*>(new u64(0)); }
void gpu_queue_submit(gpu_queue* queue, void* const*, uint32_t count) {
    Keep("queue_submit", nullptr, count);
    ++*reinterpret_cast<u64*>(queue);
}
uint64_t gpu_queue_fence(gpu_queue* queue) { return *reinterpret_cast<u64*>(queue); }
int gpu_fence_wait(uint64_t fence, uint64_t) {
    Keep("fence_wait", nullptr, fence);
    return 1;
}
void gpu_finish(void) { Keep("finish", nullptr); }
void gpu_queue_present(gpu_queue*, const nvn_tex* tex, const int*) { Keep("queue_present", nullptr, tex); }
void gpu_event_signal(gpu_event* event, uint32_t value) {
    Keep("event_signal", nullptr, value);
    event->value = value;
}
uint32_t gpu_event_value(const gpu_event* event) { return event->value; }
void hos_window_acquire(int active) { Keep("window_acquire", nullptr, active); }
void hos_window_interval(int vsyncs) { Keep("window_interval", nullptr, vsyncs); }
void hos_window_presented(void) { Keep("window_presented", nullptr); }

void gpu_signal_event(void* list, gpu_event* event, uint32_t value) { Keep("signal_event", list, event, value); }
void gpu_wait_event(void* list, gpu_event* event, uint32_t value) { Keep("wait_event", list, event, value); }
void gpu_barrier(void* list, uint32_t bits) { Keep("barrier", list, bits); }
void gpu_report_counter(void* list, uint64_t type, uint64_t addr) { Keep("report_counter", list, type, addr); }
void gpu_reset_counter(void* list, uint64_t type) { Keep("reset_counter", list, type); }
void gpu_set_render_enable(void* list, int enable) { Keep("set_render_enable", list, enable); }
void gpu_set_render_enable_conditional(void* list, int mode, uint64_t addr) { Keep("set_render_enable_conditional", list, mode, addr); }
void gpu_copy_buffer_to_buffer(void* list, uint64_t src, uint64_t dst, uint64_t size) { Keep("copy_buffer_to_buffer", list, src, dst, size); }
void gpu_clear_buffer(void* list, uint64_t dst, uint64_t size, uint32_t value) { Keep("clear_buffer", list, dst, size, value); }
void gpu_update_uniform_buffer(void* list, uint64_t dst, uint64_t size, const void* data) { Keep("update_uniform_buffer", list, dst, size, data); }
void gpu_set_copy_row_stride(void* list, int64_t stride) { Keep("set_copy_row_stride", list, stride); }
void gpu_copy_buffer_to_texture(void* list, uint64_t buf, const nvn_tex* tex, const nvn_view* view, const NVNcopyRegion* region, int flags) {
    Keep("copy_buffer_to_texture", list, buf, tex, view, region, flags);
}
void gpu_copy_texture_to_buffer(void* list, const nvn_tex* tex, const nvn_view* view, const NVNcopyRegion* region, uint64_t buf, int flags) {
    Keep("copy_texture_to_buffer", list, tex, view, region, buf, flags);
}
void gpu_copy_texture_to_texture(void* list, const nvn_tex* src, const nvn_view* sv, const NVNcopyRegion* sr, const nvn_tex* dst, const nvn_view* dv, const NVNcopyRegion* dr, int flags) {
    Keep("copy_texture_to_texture", list, src, sv, sr, dst, dv, dr, flags);
}
void gpu_clear_color(void* list, int index, const float rgba[4], int mask) { Keep("clear_color", list, index, rgba, mask); }
void gpu_clear_depth_stencil(void* list, float depth, int depth_mask, int stencil, int stencil_mask) {
    Keep("clear_depth_stencil", list, depth, depth_mask, stencil, stencil_mask);
}
void gpu_clear_texture(void* list, const nvn_tex* tex, const nvn_view* view, const NVNcopyRegion* region, const void* color, int mask, int is_uint) {
    Keep("clear_texture", list, tex, view, region, color, mask, is_uint);
}
void gpu_set_render_targets(void* list, int n, const nvn_tex *const* colors, const nvn_view *const* cviews, const nvn_tex* depth, const nvn_view* dview) {
    Keep("set_render_targets", list, n, colors, cviews, depth, dview);
}
void gpu_set_viewports(void* list, int first, int n, const float (*rects)[4]) { Keep("set_viewports", list, first, n, rects); }
void gpu_set_scissor(void* list, int x, int y, int w, int h) { Keep("set_scissor", list, x, y, w, h); }
void gpu_set_depth_range(void* list, float near_z, float far_z) { Keep("set_depth_range", list, near_z, far_z); }
void gpu_bind_program(void* list, vk::Program* prog, int stages) { Keep("bind_program", list, prog, stages); }
void gpu_bind_blend_state(void* list, const nn::gfx::BlendTargetState* st) { Keep("bind_blend_state", list, st); }
void gpu_bind_color_state(void* list, const nn::gfx::ColorState* st) { Keep("bind_color_state", list, st); }
void gpu_bind_channel_mask_state(void* list, const nn::gfx::ChannelMaskState* st) { Keep("bind_channel_mask_state", list, st); }
void gpu_bind_multisample_state(void* list, const nn::gfx::MultisampleState* st) { Keep("bind_multisample_state", list, st); }
void gpu_bind_polygon_state(void* list, const nn::gfx::PolygonState* st) { Keep("bind_polygon_state", list, st); }
void gpu_bind_depth_stencil_state(void* list, const nn::gfx::DepthStencilTestState* st) { Keep("bind_depth_stencil_state", list, st); }
void gpu_set_blend_color(void* list, const float rgba[4]) { Keep("set_blend_color", list, rgba); }
void gpu_set_stencil(void* list, int face, int which, int value) { Keep("set_stencil", list, face, which, value); }
void gpu_set_polygon_offset_clamp(void* list, float factor, float units, float clamp) {
    Keep("set_polygon_offset_clamp", list, factor, units, clamp);
}
void gpu_set_depth_clamp(void* list, int enable) { Keep("set_depth_clamp", list, enable); }
void gpu_set_rasterizer_discard(void* list, int enable) { Keep("set_rasterizer_discard", list, enable); }
void gpu_set_primitive_restart(void* list, int enable, int index) { Keep("set_primitive_restart", list, enable, index); }
void gpu_bind_vertex_attribs(void* list, int first, int n, const nn::gfx::VertexAttribState* st) { Keep("bind_vertex_attribs", list, first, n, st); }
void gpu_bind_vertex_streams(void* list, int first, int n, const nn::gfx::VertexStreamState* st) { Keep("bind_vertex_streams", list, first, n, st); }
void gpu_bind_vertex_buffers(void* list, int first, int n, const NVNbufferRange* ranges) {
    Keep("bind_vertex_buffers", list, first, n, ranges[0].address, ranges[0].size);   // (the first's: the array is the caller's local)
}
void gpu_bind_uniform_buffer(void* list, int stage, int slot, uint64_t addr, uint64_t size) {
    Keep("bind_uniform_buffer", list, stage, slot, addr, size);
}
void gpu_bind_storage_buffer(void* list, int stage, int slot, uint64_t addr, uint64_t size) {
    Keep("bind_storage_buffer", list, stage, slot, addr, size);
}
void gpu_bind_buffers_deferred(void* list, int ssbo, int stage, int first, int n, uint64_t src, const NVNbufferRange* ranges) {
    Keep("bind_buffers_deferred", list, ssbo, stage, first, n, src, ranges);
}
void gpu_bind_textures(void* list, int stage, int first, int n, uint64_t src, const uint64_t* handles) {
    Keep("bind_textures", list, stage, first, n, src, handles);
}
void gpu_bind_samplers(void* list, int stage, int first, int n, uint64_t src, const uint64_t* handles) {
    Keep("bind_samplers", list, stage, first, n, src, handles);
}
void gpu_bind_images(void* list, int stage, int first, int n, uint64_t src, const uint64_t* handles) {
    Keep("bind_images", list, stage, first, n, src, handles);
}
void gpu_push_constants(void* list, uint32_t stage, uint32_t offset, uint32_t size, const void* data) {
    Keep("push_constants", list, stage, offset, size, data);
}
void gpu_draw_arrays(void* list, int prim, int first, int count, int base_instance, int instances) {
    Keep("draw_arrays", list, prim, first, count, base_instance, instances);
}
void gpu_draw_elements(void* list, int prim, int itype, int count, int base_vertex, int base_instance, int instances, uint64_t ibuf) {
    Keep("draw_elements", list, prim, itype, count, base_vertex, base_instance, instances, ibuf);
}
void gpu_draw_indirect(void* list, int indexed, int prim, int itype, uint64_t ibuf, uint64_t indirect, uint64_t count_addr, int max_draws, int stride) {
    Keep("draw_indirect", list, indexed, prim, itype, ibuf, indirect, count_addr, max_draws, stride);
}
void gpu_draw_mesh(void* list, int kind, int x, int y, int z, uint64_t indirect, uint64_t count_addr, int max_draws, int stride) {
    Keep("draw_mesh", list, kind, x, y, z, indirect, count_addr, max_draws, stride);
}
void gpu_dispatch_compute(void* list, int x, int y, int z) { Keep("dispatch_compute", list, x, y, z); }
void gpu_dispatch_compute_indirect(void* list, uint64_t addr) { Keep("dispatch_compute_indirect", list, addr); }

}  // extern "C"

namespace vk {

void RegisterTexture(s32, const nvn_tex*, const nvn_view*) { nn::test::gpu::s_TextureRegistrations++; }
void RegisterSampler(s32, const nn::gfx::SamplerState&) {}
Program* CreateProgram(s32 count, const nn::gfx::ShaderStageCode*) {
    if (count < 0 || count > 6) return nullptr;
    nn::test::gpu::s_Programs++;
    return reinterpret_cast<Program*>(static_cast<uptr>(0x1000 + count));
}
void ReleaseProgram(Program* pProgram) { nn::test::gpu::s_Programs -= pProgram != nullptr; }

}  // namespace vk
