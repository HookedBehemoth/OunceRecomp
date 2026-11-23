/* Host-owned graphics entry points. Passes of draw records are checked and counted; resource use that has not yet moved
   to the new renderer is rejected. This module is intentionally independent of NVN command lists. */
#include "graphics_host_api.h"
#include "vk_internal.h"
#include "vk_check.h"
#include "vk_draw.h"
#include "vk_pass.h"
#include "vk_pool.h"
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace hsd {
namespace {

std::atomic<uint64_t> passes{0}, empty_passes{0}, draws{0}, bindings{0}, data_bytes{0}, unbound{0}, with_program{0},
    target_w{0}, target_h{0};
std::mutex programs_lock;
std::unordered_set<uint64_t> program_sources; /* game programs bound by draws that have no host program */

/* Host programs: the game's stages as it set them up. They are translated by the shader translator on their first
   execution, through a program whose serial is the handle's (with bit 62 set, past the runtime's own serials); the
   legacy path prefetches the same code meanwhile, and the translator shares translations by code. */
std::mutex host_programs_lock;
std::unordered_map<uint64_t, nvn_prog> host_programs;
uint64_t next_program = 1;
std::atomic<uint64_t> programs_made{0}, programs_gone{0};

/* Immutable host copies of the state objects the guest used to own. */
std::mutex host_states_lock;
std::unordered_map<uint64_t, HostGfxRenderStateDesc> host_states;
uint64_t next_state = 1;
std::atomic<uint64_t> states_made{0}, states_gone{0};

HostGfxHandle program_create(const HostGfxProgramDesc* d) {
    nvn_prog p{};
    p.magic = NVN_MAGIC('P', 'R', 'O', 'G');
    p.nstage = d->stage_count;
    for (uint32_t i = 0; i < d->stage_count; i++) p.sd[i] = {d->stages[i].code_source, d->stages[i].control_source};
    std::lock_guard<std::mutex> g(host_programs_lock);
    const uint64_t h = next_program++;
    p.serial = 1ull << 62 | h;
    host_programs.emplace(h, p);
    programs_made.fetch_add(1, std::memory_order_relaxed);
    return {h};
}

void program_release(HostGfxHandle h) {
    std::lock_guard<std::mutex> g(host_programs_lock);
    if (!host_programs.erase(h.value)) {
        strict_event("host graphics invalid program", "released a program the renderer did not make");
        return;
    }
    programs_gone.fetch_add(1, std::memory_order_relaxed);
}

HostGfxHandle state_create(const HostGfxRenderStateDesc* d) {
    if (!d) {
        strict_event("host graphics invalid state", "created a render state without a description");
        return {};
    }
    std::lock_guard<std::mutex> g(host_states_lock);
    const uint64_t h = next_state++;
    host_states.emplace(h, *d);
    states_made.fetch_add(1, std::memory_order_relaxed);
    return {h};
}

void state_release(HostGfxHandle h) {
    std::lock_guard<std::mutex> g(host_states_lock);
    if (!host_states.erase(h.value)) {
        strict_event("host graphics invalid state", "released a render state the renderer does not hold");
        return;
    }
    states_gone.fetch_add(1, std::memory_order_relaxed);
}

int nvn_stage(uint32_t stage) {
    static constexpr int map[HOST_GFX_STAGES] = {0, 3, 4, 2, 1, 5};
    return stage < HOST_GFX_STAGES ? map[stage] : -1;
}

template <class T> void bind_state(List* l, int kind, const T& value) {
    nvn_p_bind_state op{};
    op.kind = kind;
    std::memcpy(op.bytes, &value, sizeof value);
    draw_state(l, NOP_BIND_STATE, &op, sizeof op);
}

bool apply_polygon_state(List* l, const HostGfxRenderStateDesc& s) {
    nvn_poly_st polygon{};
    polygon.cull = s.polygon_cull;
    polygon.front = s.polygon_front;
    polygon.mode = s.polygon_mode;
    polygon.offset_en = s.polygon_offset_enable;
    bind_state(l, 4, polygon);

    nvn_ms_st multisample{};
    multisample.enable = s.multisample_enable;
    multisample.samples = s.samples;
    multisample.a2c = s.alpha_to_coverage;
    multisample.a2c_dither = s.alpha_to_coverage_dither;
    multisample.raster_samples = s.raster_samples;
    multisample.cov_mod = s.coverage_modulation;
    multisample.cov2color_en = s.coverage_to_color_enable;
    multisample.cov2color_out = s.coverage_to_color_output;
    bind_state(l, 3, multisample);
    return true;
}

bool apply_blend_state(List* l, const HostGfxRenderStateDesc& s) {
    nvn_color_st color{};
    color.blend_en = 0;
    for (uint32_t i = 0; i < 8; i++) color.blend_en |= (s.blend[i].enabled != 0) << i;
    color.logic_op = s.logic_op;
    color.alpha_func = s.alpha_func;
    bind_state(l, 1, color);

    nvn_chmask_st mask{};
    for (uint32_t i = 0; i < 8; i++) mask.mask |= (s.channel_mask[i] & 0xf) << (i * 4);
    bind_state(l, 2, mask);

    for (uint32_t i = 0; i < 8; i++) {
        nvn_blend_st blend{};
        blend.target = i;
        blend.src_rgb = s.blend[i].src_rgb;
        blend.dst_rgb = s.blend[i].dst_rgb;
        blend.src_a = s.blend[i].src_alpha;
        blend.dst_a = s.blend[i].dst_alpha;
        blend.eq_rgb = s.blend[i].op_rgb;
        blend.eq_a = s.blend[i].op_alpha;
        bind_state(l, 0, blend);
    }
    nvn_p_blend_color blend_color{};
    std::memcpy(blend_color.rgba, s.blend_color, sizeof blend_color.rgba);
    draw_state(l, NOP_BLEND_COLOR, &blend_color, sizeof blend_color);
    return true;
}

void draw_submit(void* command_list, const HostGfxDraw* d, const HostGfxBinding* b, const void* data,
                 uint64_t index_address) {
    List* l = static_cast<List*>(command_list);
    if (!l || !d || (d->binding_count && !b) || !index_address || !d->program.value) {
        strict_event("host graphics invalid UI draw", "the host submitted an incomplete indexed draw");
        return;
    }
    nvn_prog* program = nullptr;
    HostGfxRenderStateDesc polygon{}, blend{};
    {
        std::lock_guard<std::mutex> g(host_programs_lock);
        auto it = host_programs.find(d->program.value);
        if (it != host_programs.end()) program = &it->second;
    }
    if (!program) {
        strict_event("host graphics invalid program", "the host draw names a program the renderer does not hold");
        return;
    }
    {
        std::lock_guard<std::mutex> g(host_states_lock);
        if (d->state[HOST_GFX_STATE_POLYGON].value) {
            auto it = host_states.find(d->state[HOST_GFX_STATE_POLYGON].value);
            if (it == host_states.end()) {
                strict_event("host graphics invalid state", "the host draw names a missing polygon state");
                return;
            }
            polygon = it->second;
        }
        if (d->state[HOST_GFX_STATE_BLEND].value) {
            auto it = host_states.find(d->state[HOST_GFX_STATE_BLEND].value);
            if (it == host_states.end()) {
                strict_event("host graphics invalid state", "the host draw names a missing blend state");
                return;
            }
            blend = it->second;
        }
    }

    nvn_p_bind_program bind_program{program, 0x1ff};
    draw_state(l, NOP_BIND_PROGRAM, &bind_program, sizeof bind_program);
    apply_polygon_state(l, polygon);
    apply_blend_state(l, blend);

    for (uint32_t i = 0; i < d->binding_count; i++) {
        const HostGfxBinding& x = b[i];
        const int stage = nvn_stage(x.stage);
        if (stage < 0 || x.slot > 127) {
            strict_event("host graphics invalid binding", "a UI binding has an invalid stage or slot");
            return;
        }
        if (x.kind == HOST_GFX_BIND_UNIFORM || x.kind == HOST_GFX_BIND_STORAGE) {
            if (!x.source_address || !x.size) {
                strict_event("host graphics invalid binding", "a UI block has no GPU address or size");
                return;
            }
            nvn_p_bind_buf op{stage, (int32_t)x.slot, x.source_address, x.size};
            draw_state(l, x.kind == HOST_GFX_BIND_UNIFORM ? NOP_BIND_UBO : NOP_BIND_SSBO, &op, sizeof op);
        } else if (x.kind == HOST_GFX_BIND_TEXTURE) {
            if (!x.texture.value || !x.sampler.value ||
                !pool_texture_id_valid((uint32_t)(x.texture.value - 1)) ||
                !pool_sampler_id_valid((uint32_t)(x.sampler.value - 1))) {
                strict_event("host graphics invalid texture", "a UI draw names an unregistered pool id");
                return;
            }
            nvn_p_bind_handles texture{};
            texture.stage = stage, texture.first = (int32_t)x.slot, texture.n = 1;
            /* OoT's UI helper calls BindTexture with a combined NVN handle. The game's shaders read that packed
               texture+sampler value from the texture-handle table; putting the sampler in the separate-sampler table
               loses its high bits and makes the shader sample sampler 0. */
            const uint32_t texture_id = (uint32_t)(x.texture.value - 1);
            const uint32_t sampler_id = (uint32_t)(x.sampler.value - 1);
            if (texture_id > 0xfffff || sampler_id > 0xfff) {
                strict_event("host graphics invalid texture", "a UI combined texture handle exceeds NVN's id fields");
                return;
            }
            texture.h[0] = texture_id | (sampler_id << 20);
            draw_state(l, NOP_BIND_TEX, &texture, sizeof texture);
        }
    }
    (void)data; // block data is copied into the records; their GPU-visible source addresses remain the bound storage.

    nvn_p_draw_idx op{};
    switch (d->primitive) {
    case HOST_GFX_PRIMITIVE_POINTS: op.prim = 0; break;
    case HOST_GFX_PRIMITIVE_LINES: op.prim = 1; break;
    case HOST_GFX_PRIMITIVE_LINE_STRIP: op.prim = 3; break;
    case HOST_GFX_PRIMITIVE_TRIANGLES: op.prim = 4; break;
    case HOST_GFX_PRIMITIVE_TRIANGLE_STRIP: op.prim = 5; break;
    case HOST_GFX_PRIMITIVE_TRIANGLE_FAN: op.prim = 6; break;
    default: strict_event("host graphics invalid UI draw", "the host draw has an unknown primitive"); return;
    }
    switch (d->index_type) {
    case HOST_GFX_INDEX_U8: op.itype = 0; break;
    case HOST_GFX_INDEX_U16: op.itype = 1; break;
    case HOST_GFX_INDEX_U32: op.itype = 2; break;
    default: strict_event("host graphics invalid UI draw", "the host draw has an unknown index type"); return;
    }
    op.count = (int32_t)d->count;
    op.base_vertex = d->base_vertex;
    op.instances = (int32_t)d->instances;
    op.base_instance = (int32_t)d->base_instance;
    op.ibuf = index_address;
    if (!pass_host_draw(l, op)) {
        strict_event("host graphics UI draw skipped", "the active renderer list has no usable UI target or shader");
    }
}

HostGfxHandle unavailable_buffer(const HostGfxBufferDesc*) {
    strict_event("host graphics buffer not implemented", "a migrated OoT path created a host buffer");
    return {};
}
void unavailable_buffer_release(HostGfxHandle) {}
void* unavailable_map(HostGfxHandle, uint64_t, uint64_t) { return nullptr; }
HostGfxHandle unavailable_texture(const HostGfxTextureDesc*) {
    strict_event("host graphics texture not implemented", "a migrated OoT path created a host texture");
    return {};
}
void unavailable_texture_release(HostGfxHandle) {}
void unavailable_upload(HostGfxHandle, const HostGfxUpload*) {
    strict_event("host graphics upload not implemented", "a migrated OoT path uploaded host texture data");
}
/* Records are checked and counted. */
void pass_submit(const HostGfxPass* p) {
    if (!p) {
        strict_event("host graphics invalid pass", "renderer received no pass");
        return;
    }
    passes.fetch_add(1, std::memory_order_relaxed);
    if (!p->draw_count) {
        empty_passes.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    if (!p->width || !p->height) {
        strict_event("host graphics invalid pass", "a pass with draws has no target size");
        return;
    }
    target_w.store(p->width, std::memory_order_relaxed);
    target_h.store(p->height, std::memory_order_relaxed);
    draws.fetch_add(p->draw_count, std::memory_order_relaxed);
    bindings.fetch_add(p->binding_count, std::memory_order_relaxed);
    data_bytes.fetch_add(p->data_bytes, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> g(programs_lock);
        std::lock_guard<std::mutex> h(host_programs_lock);
        for (uint32_t i = 0; i < p->draw_count; i++) {
            const HostGfxDraw& d = p->draws[i];
            if (!d.program.value) {
                unbound.fetch_add(1, std::memory_order_relaxed);
                program_sources.insert(d.program_source);
            } else if (!host_programs.count(d.program.value)) {
                strict_event("host graphics invalid program", "a draw binds a program the renderer does not hold");
            } else {
                with_program.fetch_add(1, std::memory_order_relaxed);
            }
            for (HostGfxHandle s : d.state) {
                if (!s.value) continue;
                std::lock_guard<std::mutex> state_guard(host_states_lock);
                if (!host_states.count(s.value))
                    strict_event("host graphics invalid state", "a draw binds a state the renderer does not hold");
            }
            for (uint32_t b = d.first_binding; b < d.first_binding + d.binding_count; b++) {
                const HostGfxBinding& binding = p->bindings[b];
                if (binding.kind != HOST_GFX_BIND_TEXTURE) continue;
                if (!binding.texture.value || !pool_texture_id_valid((uint32_t)(binding.texture.value - 1)))
                    strict_event("host graphics invalid texture", "a UI draw names a texture not registered in the renderer pool");
                if (!binding.sampler.value || !pool_sampler_id_valid((uint32_t)(binding.sampler.value - 1)))
                    strict_event("host graphics invalid sampler", "a UI draw names a sampler not registered in the renderer pool");
            }
        }
    }
    static std::atomic<uint64_t> last_report{0};
    const uint64_t n = passes.load(std::memory_order_relaxed);
    uint64_t expected = last_report.load(std::memory_order_relaxed);
    if (n - expected >= 1000 && last_report.compare_exchange_strong(expected, n, std::memory_order_relaxed)) {
        size_t programs;
        {
            std::lock_guard<std::mutex> g(programs_lock);
            programs = program_sources.size();
        }
        logf("host graphics: %llu passes (%llu empty) to %llux%llu, %llu draws, %llu bindings, %llu KiB of blocks and "
             "indices; %llu draws with a host program, %llu without (%zu game programs); host programs %llu made, "
             "%llu released",
             (unsigned long long)n, (unsigned long long)empty_passes.load(std::memory_order_relaxed),
             (unsigned long long)target_w.load(std::memory_order_relaxed),
             (unsigned long long)target_h.load(std::memory_order_relaxed),
             (unsigned long long)draws.load(std::memory_order_relaxed),
             (unsigned long long)bindings.load(std::memory_order_relaxed),
             (unsigned long long)(data_bytes.load(std::memory_order_relaxed) >> 10),
             (unsigned long long)with_program.load(std::memory_order_relaxed),
             (unsigned long long)unbound.load(std::memory_order_relaxed), programs,
             (unsigned long long)programs_made.load(std::memory_order_relaxed),
             (unsigned long long)programs_gone.load(std::memory_order_relaxed));
    }
}

const HostGfxApi api = {
    unavailable_buffer,
    unavailable_buffer_release,
    unavailable_map,
    unavailable_texture,
    unavailable_texture_release,
    unavailable_upload,
    program_create,
    program_release,
    state_create,
    state_release,
    draw_submit,
    pass_submit,
};

}  // namespace
}  // namespace hsd

extern "C" MKWVK_EXPORT const HostGfxApi* host_gfx_api() { return &hsd::api; }
