/* Game-free check of the direct typed Vulkan commands (libs/include/vk/gpu_cmd_api.h + libs/src/vk/vk_cmd_api.cpp):
   - direct per-frame recording calls straight into typed pass/draw/state/compute functions (zero packet buffering);
   - packet recording (l->packet = true) buffers compact typed commands and cmd_replay_packet replays them faithfully;
   - null list pointer is counted as a bad op without crashing;
   - a count no list has stops the game, and a texture is kept as one copy a content. */
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "gpu_cmd_api.h"
#include "gpu_object_api.h"
#include "nn/gfx/gfx_Enum.h"
#include "host.h"
#include "vk_compute.h"
#include "vk_draw.h"
#include "vk_lists.h"
#include "vk_pass.h"
#include "vk_state.h"

namespace host {
void Log(const char*, ...) {}
[[noreturn]] void Fatal(const char*, ...) { std::abort(); }
}  // namespace host
namespace vk {
/// (each texture an image of its own: an address that is only compared)
hsd::Image* TextureMade(const Texture& texture, const char*) { return reinterpret_cast<hsd::Image*>(texture.GetSerial() * 16); }
void TextureMoved(const Texture&, const Texture&) {}
void TextureEnded(const Texture&) {}
}  // namespace vk

namespace hsd {
void logf(const char* fmt, ...) { (void)fmt; }

static DState g_state;
static int g_draws, g_dispatches, g_barriers, g_cuts, g_rt_sets, g_bad_ops, g_ub_updates, g_buf_clears;
static int g_last_prim, g_last_count;
static uint64_t g_last_ibuf, g_last_ub_dst;
static uint32_t g_last_ub_word;

bool dbg_log(setting_id) { return false; }
bool list_cmd_timed() { return false; }
void list_cmd_ticks(uint32_t, uint64_t) {}
void list_bad_op() { g_bad_ops++; }
// (debug.dlist's records, vk_dlist.cpp: no list here is captured)
void dlist_put(List*, uint32_t, const void*, size_t, const void*, size_t) {}
void dlist_replay_at(List*, size_t) {}

DState& draw_state_mut(List*) { return g_state; }
void draw_update_uniform_buffer(List*, uint64_t dst, uint64_t size, const void* data) {
    g_ub_updates++;
    g_last_ub_dst = dst;
    if (size >= 4 && data) std::memcpy(&g_last_ub_word, data, 4);
}
void draw_log_dispatch(const List*, bool, int, int, int, uint64_t) {}
void draw_log_buffer_op(const List*, bool, uint64_t, uint64_t, uint64_t) {}

void state_set_viewports(DState& s, int first, int n, const float (*rects)[4]) {
    if (first == 0 && n > 0 && rects) std::memcpy(s.viewport, rects[0], 16);
}
void state_set_scissor(DState& s, int x, int y, int w, int h) { s.scissor[0] = x, s.scissor[1] = y, s.scissor[2] = w, s.scissor[3] = h; }
void state_set_depth_range(DState& s, float n, float f) { s.depth_near = n, s.depth_far = f; }
void state_bind_program(DState& s, vk::Program* p, int) { s.prog.set(p), s.has_prog = p != nullptr; }
void program_free(vk::Program* p) { delete p; }
void state_bind_blend(DState&, const nn::gfx::BlendTargetState&) {}
void state_bind_color(DState&, const nn::gfx::ColorState&) {}
void state_bind_channel_mask(DState&, const nn::gfx::ChannelMaskState&) {}
void state_bind_multisample(DState&, const nn::gfx::MultisampleState&) {}
void state_bind_polygon(DState&, const nn::gfx::PolygonState&) {}
void state_bind_depth_stencil(DState&, const nn::gfx::DepthStencilTestState&) {}
void state_bind_vertex_attribs(DState&, int, int, const nn::gfx::VertexAttribState*) {}
void state_bind_vertex_streams(DState&, int, int, const nn::gfx::VertexStreamState*) {}
void state_bind_vertex_buffers(DState&, int, int, const NVNbufferRange*) {}
void state_bind_uniform_buffer(DState& s, int st, int sl, uint64_t a, uint64_t sz) { s.ubo[st][sl] = {a, sz}; }
void state_bind_storage_buffer(DState& s, int st, int sl, uint64_t a, uint64_t sz) { s.ssbo[st][sl] = {a, sz}; }
void state_bind_textures(DState&, int, int, int, uint64_t, const uint64_t*) {}
void state_bind_images(DState&, int, int, int, uint64_t, const uint64_t*) {}
void state_push_constants(DState&, uint32_t, uint32_t, uint32_t, const void*) {}
void state_set_stencil(DState&, int, int, int) {}
void state_set_polygon_offset(DState&, float, float, float) {}
void state_set_blend_color(DState&, const float[4]) {}
void state_set_primitive_restart(DState&, bool) {}
void state_set_depth_clamp(DState&, bool) {}
void state_set_rasterizer_discard(DState&, bool) {}
void state_set_render_enable(DState& s, bool en) { s.render_enabled = en; }
void state_set_render_enable_conditional(DState& s) { s.conditional = true; }

void compute_bind_program(List*, vk::Program*, int) {}
void compute_bind_uniform_buffer(List*, int, uint64_t, uint64_t) {}
void compute_bind_storage_buffer(List*, int, uint64_t, uint64_t) {}
void compute_bind_textures(List*, int, int, uint64_t, const uint64_t*) {}
void compute_bind_images(List*, int, int, uint64_t, const uint64_t*) {}
void compute_push_constants(List*, uint32_t, uint32_t, const void*) {}
void compute_update_uniform_buffer(List*, uint64_t, uint64_t) {}

void pass_cut(List*) { g_cuts++; }
void pass_set_render_targets(List*, int, const vk::Texture* const*, const vk::TextureView* const*, const vk::Texture*, const vk::TextureView*) { g_rt_sets++; }
void pass_clear_color(List*, int, const float[4], int) {}
void pass_clear_depth_stencil(List*, float, int, int, int) {}
void pass_clear_texture(List*, const vk::Texture*, const vk::TextureView*, const NVNcopyRegion*, const void*, int, int) {}
void pass_barrier(List*, uint32_t) { g_barriers++; }
void pass_copy_buffer_to_texture(List*, uint64_t, const vk::Texture*, const vk::TextureView*, const NVNcopyRegion*, int) {}
void pass_copy_texture_to_buffer(List*, const vk::Texture*, const vk::TextureView*, const NVNcopyRegion*, uint64_t, int) {}
static const vk::Texture *g_copy_src, *g_copy_dst;
void pass_copy_texture_to_texture(List*, const vk::Texture* src, const vk::TextureView*, const NVNcopyRegion*, const vk::Texture* dst, const vk::TextureView*, const NVNcopyRegion*, int) {
    g_copy_src = src, g_copy_dst = dst;
}
void pass_draw(List*, const DrawCmd& dc) { g_draws++, g_last_prim = dc.prim, g_last_count = dc.count, g_last_ibuf = dc.ibuf; }
void pass_dispatch(List*, int, int, int) { g_dispatches++; }
void pass_dispatch_indirect(List*, uint64_t) { g_dispatches++; }
void pass_clear_buffer(List*, uint64_t, uint64_t, uint32_t) { g_buf_clears++; }
void pass_report_counter(List*, uint64_t, uint64_t) {}
void pass_reset_counter(List*, uint64_t) {}
void pass_set_render_enable(List*, bool) {}
void pass_set_render_enable_conditional(List*, int, uint64_t) {}
void pass_set_scissor(List*, int, int, int, int) {}
void pass_set_viewports(List*, int, int, const float (*)[4]) {}

}  // namespace hsd

/* (the host's: a fatal error ends the call, as an exception here) */
struct Fatal {};
extern "C" void hos_fatal(struct GuestContext*, const char*, ...) { throw Fatal{}; }
extern "C" uint32_t gpu_event_value(const gpu_event* e) { return e->value; }
template <class F>
static bool stops(F&& call) {
    try {
        call();
    } catch (const Fatal&) {
        return true;
    }
    return false;
}

using namespace nn::gfx;
static NativeCommandList* name(hsd::List& list) { return reinterpret_cast<NativeCommandList*>(&list); }

int main() {
    /* Null list safely counted as bad op */
    vk::Barrier(nullptr, 1);
    assert(hsd::g_bad_ops == 1);

    /* Direct per-frame list: executes immediately with zero packet buffering */
    hsd::List direct{};
    direct.rec = true;
    direct.packet = false;
    vk::SetRenderTargets(name(direct), 0, nullptr, nullptr, nullptr, nullptr);
    vk::SetScissor(name(direct), 10, 20, 300, 400);
    vk::BindUniformBuffer(name(direct), ProgramStage::Vertex, 2, 0x50000000ull, 256);
    vk::DrawElements(name(direct), DrawPrimitive::Triangles, IndexType::UnsignedShort, 36, 0, 0, 1, 0x60000000ull);
    gpu_event event{};
    vk::SignalEvent(name(direct), &event, 42);
    vk::DispatchCompute(name(direct), 8, 4, 1);
    vk::Barrier(name(direct), 0xff);
    assert(direct.pkt.empty());
    assert(hsd::g_rt_sets == 1);
    assert(hsd::g_draws == 1 && hsd::g_last_prim == 4 && hsd::g_last_count == 36 && hsd::g_last_ibuf == 0x60000000ull);
    assert(hsd::g_cuts == 1 && direct.ops.size() == 1 && direct.ops[0].kind == hsd::FrameOpKind::SignalEvent && direct.ops[0].event == &event &&
           direct.ops[0].value == 42);
    assert(hsd::g_dispatches == 1 && hsd::g_barriers == 1);
    assert(hsd::g_state.scissor[0] == 10 && hsd::g_state.scissor[3] == 400);
    assert(hsd::g_state.ubo[0][2].addr == 0x50000000ull && hsd::g_state.ubo[0][2].size == 256);

    /* Load-time packet list: records typed packet, replays cleanly into a recording list */
    hsd::List pkt{};
    pkt.packet = true;
    const uint32_t ub_word = 0xdeadbeefu;
    vk::UpdateUniformBuffer(name(pkt), 0x80000000ull, 4, &ub_word);
    vk::ClearBuffer(name(pkt), 0x90000000ull, 16, 7);
    vk::DrawElements(name(pkt), DrawPrimitive::TriangleStrip, IndexType::UnsignedInt, 12, 3, 1, 2, 0xa0000000ull);
    assert(pkt.pkt_ops == 3 && !pkt.pkt.empty());
    assert(hsd::g_draws == 1 && hsd::g_ub_updates == 0 && hsd::g_buf_clears == 0);

    hsd::cmd_replay_packet(&direct, pkt.pkt.data(), pkt.pkt.size());
    assert(hsd::g_ub_updates == 1 && hsd::g_last_ub_dst == 0x80000000ull && hsd::g_last_ub_word == 0xdeadbeefu);
    assert(hsd::g_buf_clears == 1);
    assert(hsd::g_draws == 2 && hsd::g_last_prim == 5 && hsd::g_last_count == 12 && hsd::g_last_ibuf == 0xa0000000ull);

    /* The arguments no list has a place for stop the game */
    const float rects[17][4] = {};
    const DescriptorHandle handles[33] = {};
    assert(!stops([&] { vk::SetViewports(name(direct), 0, 16, rects); }) && stops([&] { vk::SetViewports(name(direct), 1, 16, rects); }));
    assert(!stops([&] { vk::BindTextures(name(direct), ProgramStage::Vertex, 0, 32, nullptr, handles); }) && stops([&] { vk::BindTextures(name(direct), ProgramStage::Vertex, 0, 33, nullptr, handles); }));
    assert(stops([&] { vk::SetRenderTargets(name(direct), 9, nullptr, nullptr, nullptr, nullptr); }));
    assert(stops([&] { vk::SetRenderEnableConditional(name(direct), static_cast<ConditionalRenderMode>(2), 0); }));

    /* A list names a texture by a copy of its own: one for the same content under another serial */
    nn::gfx::TextureDesc desc;
    desc.format = nvn::Format::Rgba8;
    desc.width = 64;
    vk::Texture a{}, b{};
    a.Initialize(desc, nullptr, 0, "test"), b.Initialize(desc, nullptr, 0, "test");
    assert(a.GetSerial() != b.GetSerial());
    vk::CopyTextureToTexture(name(direct), &a, nullptr, nullptr, &b, nullptr, nullptr, 0);
    assert(hsd::g_copy_src && hsd::g_copy_src != &a && hsd::g_copy_src == hsd::g_copy_dst && hsd::g_copy_src->GetWidth() == 64);
    assert(a.GetImage() != b.GetImage() && hsd::g_copy_src->IsKeptCopy() && !hsd::g_copy_src->GetImage() && !a.IsKeptCopy());
    desc.width = 32;
    b.Initialize(desc, nullptr, 0, "test");
    vk::CopyTextureToTexture(name(direct), &a, nullptr, nullptr, &b, nullptr, nullptr, 0);
    assert(hsd::g_copy_src != hsd::g_copy_dst && hsd::g_copy_src->GetWidth() == 64 && hsd::g_copy_dst->GetWidth() == 32);
    const vk::Texture none{};
    assert(stops([&] { vk::CopyTextureToTexture(name(direct), &none, nullptr, nullptr, &a, nullptr, nullptr, 0); }));

    puts("PASS: direct recording and load-time packet replay");
    return 0;
}
