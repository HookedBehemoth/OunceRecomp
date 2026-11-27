// Verified against vfx_particle_renderer_inst_draw 0x81291e00..0x812920e0 by line on 2026-11-27: 0 deviations fixed
// Sections (see particle_renderer.h for the unit):
//   vfx_particle_renderer_inst_draw 0x81291e00..0x812920e0 (f_812616e0 / f_805ea950 / f_802fd640: kind == 3 / 2 / 1,
//   true on the branch that calls them)
#include "port/vfx/particle_renderer.h"

#include <cstdlib>

#include "port/vfx/mesh.h"
#include "port/vfx/renderer_module.h"
#include "port/vfx/renderer_setup.h"

namespace hr::port::vfx {
namespace {

VfxMeshInfo mesh_info(const VfxRenderInfo& ri) {
    VfxMeshInfo mi{};
    mi.camera = ri.camera;
    mi.core = ri.core;
    mi.draw_pass = ri.draw_pass;
    mi.variation = ri.variation;
    mi.core_block_718 = ri.core_block_718;
    mi.core_entry_748 = ri.core_entry_748;
    mi.slot_708 = ri.slot_708;
    return mi;
}

}  // namespace

void vfx_particle_renderer_inst_draw(VfxRenderer* r, VfxCmd8 cmd, VfxRenderInfo& ri, VfxHooks& hooks) {
    VfxEmitter* em = ri.emitter;
    const int32_t kind = em->kind;
    if (kind != 1 && kind != 2 && kind != 3) std::abort();                 // nn::detail::UnexpectedDefaultImpl
    const int32_t live = em->live_count;
    if (live == 0) return;
    if (!vfx_renderer_draw_setup(cmd, r, ri, hooks)) return;

    VfxPrimitive* prim = vfx_renderer_modules_370(r, ri, hooks);           // slot +0x530
    if (!prim) prim = r->primitive;

    if (r->sort_enabled && *r->sort_enabled) {
        const int32_t k = vfx_renderer_modules_378(r, 1, ri, hooks);       // slot +0x538
        uint8_t* const* run_buffer = reinterpret_cast<uint8_t* const*>(ri.core_block_760);
        VfxSortRuns runs{};
        runs.buffer = run_buffer[0];
        runs.live_count = live;
        runs.capacity = (uint32_t)(reinterpret_cast<const uint64_t*>(ri.core_block_760)[1] >> 3);
        runs.one = 1;
        int32_t count = 0;
        hooks.particle_sort_runs(r, runs, &count, ri);
        if (count >= 1) {
            const uint8_t* entry = run_buffer[0] + 4;                      // x25 + 4: the buffer read before the sort
            for (int64_t i = 0; i < (int64_t)count; ++i, entry += 8) {     // count re-read (ldursw) each step
                const uint32_t idx = load<uint32_t>(entry, 0);
                const int32_t base = (int32_t)(idx * (uint32_t)k);         // mul w
                if (!prim || *r->mesh_ready == 0) {
                    hooks.draw_arrays_instanced(cmd, 4, 4, 0, k, base);
                } else {
                    VfxMeshInfo mi = mesh_info(ri);
                    vfx_primitive_draw(prim, cmd, k, base, mi, hooks);
                }
            }
        }
    } else {
        const int32_t n = vfx_renderer_modules_378(r, live, ri, hooks);
        if (prim && *r->mesh_ready != 0) {
            VfxMeshInfo mi = mesh_info(ri);
            vfx_primitive_draw(prim, cmd, n, 0, mi, hooks);
        } else {
            hooks.draw_arrays_instanced(cmd, 4, 4, 0, n, 0);               // 0x81292094
        }
    }
    vfx_renderer_after_draw(cmd, r, ri, hooks);                            // f_812573a0
}

}  // namespace hr::port::vfx
