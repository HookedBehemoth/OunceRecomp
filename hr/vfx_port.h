// The effects' draw path on its port (libs nn::vfx; hr/port/vfx retired): every draw_method_dispatch call of the compared present, run on
// draw_method_dispatch's port from the handed-over guest objects (hr/guest_objects.h tags 62..67, model_mirror.c
// mirror_vfx_dispatch / mirror_vfx_walk), with the engine outputs of the hooks (view parameters, the list order, the
// eset cull, the DrawPass switch, resource readiness / type, the sub-module slots, the particle sort runs) from the
// records the game's own calls left. The draws and binds the port reaches are recorded per call.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "guest_objects.h"

namespace hr {

/// One draw the port reached, with the state bound at it
struct VfxPortDraw {
    struct Buffer {
        uint32_t stage = 0;
        int32_t slot = 0;
        uint64_t address = 0, size = 0;
        std::vector<uint8_t> bytes;          // (the bound range's bytes: from = 1 the port's own ring copy, 2 the engine's
        uint8_t from = 0;                    // bytes captured at its bind (SNAP_EMITTER_BUFFER), 0 none)
    };
    struct Texture {
        uint32_t stage = 0;
        int32_t slot = 0;
        uint32_t texture = 0, sampler = 0;   // (the descriptor ids nvn_get_texture_handle got)
    };
    bool elements = false;                   // draw_elements_instanced (else draw_arrays_instanced)
    int32_t primitive = 0, count = 0, first = 0, instances = 0, base_instance = 0;
    uint64_t index_buffer = 0;               // (guest)
    uint64_t eset = 0, emitter = 0, renderer = 0, resource = 0;   // (guest)
    uint64_t program = 0;                    // (the NVNprogram's guest address)
    uint32_t stage_bits = 0;
    std::vector<Buffer> uniforms, storages, vertex_buffers;
    std::vector<Texture> textures;
    uint64_t blend = 0, depth = 0, polygon = 0;   // (the state objects' guest addresses)
    // (the bound state objects' bytes in the NVN layer's packed layouts (renderer/api/rx_nvn.h): nvn_blend_st per target
    // (blend_set bit t), nvn_color_st, nvn_chmask_st, nvn_poly_st, nvn_ds_st, the blend colour; have: 1 colour, 2 channel
    // mask, 4 polygon, 8 depth stencil, 16 blend colour)
    uint64_t blend_st[8] = {};
    uint8_t blend_set = 0, have = 0;
    uint32_t color_st = 0, chmask_st = 0, polygon_st = 0;
    uint64_t depth_st = 0;
    float blend_color[4] = {};
    std::vector<uint8_t> attribs, streams;   // (the bound nvn_va_st / nvn_vs_st arrays)
    int32_t index_type = -1;                 // (NVN: 0 u8, 1 u16, 2 u32; draw_elements_instanced's)
    std::vector<uint8_t> indices;            // (the index buffer's bytes, count << type)
};

/// One draw_method_dispatch call
struct VfxPortCall {
    uint64_t cb = 0;                         // (guest: the calling pass's camera block)
    uint64_t caller = 0;                     // (the guest return address in the calling pass: which of the 12 callers)
    uint32_t method = 0, variation = 0, mask = 0, count = 0;
    int32_t core = -1, pass = -1;
    bool run = false;
    std::string why;                         // (not run: the missing input)
    size_t listed = 0, listed_game = 0;      // (the list the port built, the game's)
    size_t misses = 0;                       // (hook outputs asked for and not handed over)
    size_t renderer_draws = 0, primitive_draws = 0, pass_callbacks = 0, binds = 0;
    size_t buffers_equal = 0, buffers_differ = 0, buffers_missing = 0;   // (the port's ring bytes against the engine's at a bind)
    size_t cull_calls = 0, cull_kept = 0, pass_calls = 0, outs = 0;   // (the port's calls of the two slots; the call's engine outputs)
    std::vector<VfxPortDraw> draws;
};

struct VfxPortFrame {
    long long present = -1;
    std::vector<VfxPortCall> calls;
};

/// Runs every captured draw_method_dispatch call in the game's order; false when the present has none. Logs per call.
bool vfx_port_run(const GuestObjects& go, VfxPortFrame& out);

}  // namespace hr
