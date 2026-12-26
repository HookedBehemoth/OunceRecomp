/* Game-free check of the direct typed Vulkan commands (libs/include/vk/vk_Commands.h + libs/src/vk/vk_Commands.cpp):
   - direct per-frame recording calls straight into typed pass/draw/state/compute functions (zero packet buffering);
   - packet recording (l->packet = true) buffers compact typed commands and cmd_replay_packet replays them faithfully;
   - a count no list has stops the game, and only a load-time list keeps textures, each
     with a hold on its image. */
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "vk_Commands.h"
#include "vk/vk_Program.h"
#include "vk_Texture.h"
#include "nn/gfx/gfx_Enum.h"
#include "vk_compute.h"
#include "vk_draw.h"
#include "vk_lists.h"
#include "vk_pass.h"
#include "vk_state.h"

namespace host {
void Log(const char*, ...) {}
/// (a fatal error ends the call, as an exception here)
struct Ended {};
[[noreturn]] void Fatal(const char*, ...) { throw Ended{}; }
}  // namespace host
namespace vk {
/// (each texture an image of its own: an address that is only compared)
vk::Image* TextureMade(const Texture& texture, const char*, const TextureContent&) { return reinterpret_cast<vk::Image*>(texture.GetSerial() * 16); }
void TextureEnded(const Texture&) {}
static int g_holds;
void image_hold(Image*) { g_holds++; }
}  // namespace vk

namespace vk {
void logf(const char* fmt, ...) { (void)fmt; }

static DState g_state;
static int g_draws, g_dispatches, g_barriers, g_cuts, g_rt_sets, g_ub_updates, g_buf_clears;
static int g_last_prim, g_last_count;
static uint64_t g_last_ibuf, g_last_ub_dst;
static uint32_t g_last_ub_word;

bool list_cmd_timed() { return false; }
void list_cmd_ticks(uint32_t, uint64_t) {}
// (debug.dlist's records, vk_dlist.cpp: no list here is captured)
void dlist_put(List*, uint32_t, const void*, size_t, const void*, size_t) {}
void dlist_replay_at(List*, size_t) {}

DState& draw_state_mut(List*) { return g_state; }
void draw_update_uniform_buffer(List*, uint64_t dst, uint64_t size, const void* data) {
    g_ub_updates++;
    g_last_ub_dst = dst;
    if (size >= 4 && data) std::memcpy(&g_last_ub_word, data, 4);
}

void state_set_viewports(DState& s, int first, int n, const float (*rects)[4]) {
    if (first == 0 && n > 0 && rects) std::memcpy(s.viewport, rects[0], 16);
}
void state_set_scissor(DState& s, int x, int y, int w, int h) { s.scissor[0] = x, s.scissor[1] = y, s.scissor[2] = w, s.scissor[3] = h; }
void state_set_depth_range(DState& s, float n, float f) { s.depth_near = n, s.depth_far = f; }
void state_bind_program(DState& s, vk::Program* p, nn::gfx::ProgramStageBit) { s.prog.set(p), s.has_prog = p != nullptr; }
void program_free(vk::Program* p) { delete p; }
void state_bind_blend(DState&, const nn::gfx::BlendTargetState&) {}
void state_bind_color(DState&, const nn::gfx::ColorState&) {}
void state_bind_channel_mask(DState&, const nn::gfx::ChannelMaskState&) {}
void state_bind_multisample(DState&, const nn::gfx::MultisampleState&) {}
void state_bind_polygon(DState&, const nn::gfx::PolygonState&) {}
void state_bind_depth_stencil(DState&, const nn::gfx::DepthStencilTestState&) {}
void state_bind_vertex_attribs(DState&, int, int, const nn::gfx::VertexAttribState*) {}
void state_bind_vertex_streams(DState&, int, int, const nn::gfx::VertexStreamState*) {}
void state_bind_vertex_buffers(DState&, int, int, const nn::gfx::BufferRange*) {}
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

void compute_bind_program(List*, vk::Program*, nn::gfx::ProgramStageBit) {}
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
void pass_clear_texture(List*, const vk::Texture*, const vk::TextureView*, const nn::gfx::CopyRegion*, const void*, int) {}
void pass_barrier(List*, uint32_t) { g_barriers++; }
void pass_copy_buffer_to_texture(List*, uint64_t, const vk::Texture*, const vk::TextureView*, const nn::gfx::CopyRegion*, nvn::CopyFlags) {}
void pass_copy_texture_to_buffer(List*, const vk::Texture*, const vk::TextureView*, const nn::gfx::CopyRegion*, uint64_t, nvn::CopyFlags) {}
static const vk::Texture *g_copy_src, *g_copy_dst;
void pass_copy_texture_to_texture(List*, const vk::Texture* src, const vk::TextureView*, const nn::gfx::CopyRegion*, const vk::Texture* dst, const vk::TextureView*, const nn::gfx::CopyRegion*, nvn::CopyFlags) {
    g_copy_src = src, g_copy_dst = dst;
}
void pass_draw(List*, const DrawCmd& dc) { g_draws++, g_last_prim = (int)dc.prim, g_last_count = dc.count, g_last_ibuf = dc.ibuf; }
void pass_dispatch(List*, int, int, int) { g_dispatches++; }
void pass_dispatch_indirect(List*, uint64_t) { g_dispatches++; }
void pass_clear_buffer(List*, uint64_t, uint64_t, uint32_t) { g_buf_clears++; }
void pass_report_counter(List*, nn::gfx::CounterType, uint64_t) {}
void pass_reset_counter(List*, nn::gfx::CounterType) {}
void pass_set_render_enable(List*, bool) {}
void pass_set_render_enable_conditional(List*, int, uint64_t) {}
void pass_set_scissor(List*, int, int, int, int) {}
void pass_set_viewports(List*, int, int, const float (*)[4]) {}

}  // namespace vk

template <class F>
static bool stops(F&& call) {
    try {
        call();
    } catch (const host::Ended&) {
        return true;
    }
    return false;
}

using namespace nn::gfx;

int main() {
    /* Direct per-frame list: executes immediately with zero packet buffering */
    vk::List direct{};
    direct.rec = true;
    direct.packet = false;
    vk::SetRenderTargets(&direct, 0, nullptr, nullptr, nullptr, nullptr);
    vk::SetScissor(&direct, 10, 20, 300, 400);
    vk::BindUniformBuffer(&direct, ProgramStage::Vertex, 2, 0x50000000ull, 256);
    vk::DrawElements(&direct, DrawPrimitive::Triangles, IndexType::UnsignedShort, 36, 0, 0, 1, 0x60000000ull);
    vk::EventState event{};
    vk::SignalEvent(&direct, &event, 42);
    vk::DispatchCompute(&direct, 8, 4, 1);
    vk::Barrier(&direct, 0xff);
    assert(direct.pkt.empty());
    assert(vk::g_rt_sets == 1);
    assert(vk::g_draws == 1 && vk::g_last_prim == 4 && vk::g_last_count == 36 && vk::g_last_ibuf == 0x60000000ull);
    assert(vk::g_cuts == 1 && direct.ops.size() == 1 && direct.ops[0].kind == vk::FrameOpKind::SignalEvent && direct.ops[0].event == &event &&
           direct.ops[0].value == 42);
    assert(vk::g_dispatches == 1 && vk::g_barriers == 1);
    assert(vk::g_state.scissor[0] == 10 && vk::g_state.scissor[3] == 400);
    assert(vk::g_state.ubo[0][2].addr == 0x50000000ull && vk::g_state.ubo[0][2].size == 256);

    /* Load-time packet list: records typed packet, replays cleanly into a recording list */
    vk::List pkt{};
    pkt.packet = true;
    const uint32_t ub_word = 0xdeadbeefu;
    vk::UpdateUniformBuffer(&pkt, 0x80000000ull, 4, &ub_word);
    vk::ClearBuffer(&pkt, 0x90000000ull, 16, 7);
    vk::DrawElements(&pkt, DrawPrimitive::TriangleStrip, IndexType::UnsignedInt, 12, 3, 1, 2, 0xa0000000ull);
    assert(pkt.pkt_ops == 3 && !pkt.pkt.empty());
    assert(vk::g_draws == 1 && vk::g_ub_updates == 0 && vk::g_buf_clears == 0);

    vk::cmd_replay_packet(&direct, pkt.pkt.data(), pkt.pkt.size());
    assert(vk::g_ub_updates == 1 && vk::g_last_ub_dst == 0x80000000ull && vk::g_last_ub_word == 0xdeadbeefu);
    assert(vk::g_buf_clears == 1);
    assert(vk::g_draws == 2 && vk::g_last_prim == 5 && vk::g_last_count == 12 && vk::g_last_ibuf == 0xa0000000ull);

    /* The arguments no list has a place for stop the game */
    const float rects[17][4] = {};
    const DescriptorHandle handles[33] = {};
    assert(!stops([&] { vk::SetViewports(&direct, 0, 16, rects); }) && stops([&] { vk::SetViewports(&direct, 1, 16, rects); }));
    assert(!stops([&] { vk::BindTextures(&direct, ProgramStage::Vertex, 0, 32, nullptr, handles); }) && stops([&] { vk::BindTextures(&direct, ProgramStage::Vertex, 0, 33, nullptr, handles); }));
    assert(stops([&] { vk::SetRenderTargets(&direct, 9, nullptr, nullptr, nullptr, nullptr); }));
    assert(stops([&] { vk::SetRenderEnableConditional(&direct, static_cast<ConditionalRenderMode>(2), 0); }));

    /* A list that records at once names the caller's texture; a load-time list has a copy, which outlives it, with a hold on its image */
    nn::gfx::TextureDesc desc;
    desc.format = nvn::Format::Rgba8;
    desc.width = 64;
    vk::Texture a{}, b{};
    a.Initialize(desc, nullptr, 0, "test");
    desc.width = 32;
    b.Initialize(desc, nullptr, 0, "test");
    vk::CopyTextureToTexture(&direct, &a, nullptr, nullptr, &b, nullptr, nullptr, nvn::CopyFlags::None);
    assert(vk::g_copy_src == &a && vk::g_copy_dst == &b && direct.textures.empty() && vk::g_holds == 0);
    vk::List load{};
    load.packet = true;
    vk::CopyTextureToTexture(&load, &a, nullptr, nullptr, &b, nullptr, nullptr, nvn::CopyFlags::None);
    assert(load.textures.size() == 2 && vk::g_holds == 2);
    const vk::Image* const image = a.GetImage();
    a.Finalize();
    vk::cmd_replay_packet(&direct, load.pkt.data(), load.pkt.size());
    assert(vk::g_copy_src == &load.textures[0] && vk::g_copy_src->GetWidth() == 64 && vk::g_copy_src->GetImage() == image && vk::g_copy_dst->GetWidth() == 32);
    const vk::Texture none{};
    assert(stops([&] { vk::CopyTextureToTexture(&direct, &none, nullptr, nullptr, &b, nullptr, nullptr, nvn::CopyFlags::None); }));

    puts("PASS: direct recording and load-time packet replay");
    return 0;
}
