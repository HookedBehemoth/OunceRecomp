// Verified against vfx_particle_renderer_draw 0x812902e0..0x8129052c and vfx_resource_bind (phase 2) by line on 2026-11-27: 0 deviations fixed; differential test tests/vfx_renderer_bind
// Verified against vfx_particle_renderer_inst_draw 0x81291e00..0x812920e0 by line on 2026-11-27: 0 deviations fixed
// Sections (see particle_renderer.h for the unit):
//   vfx_particle_renderer_inst_draw 0x81291e00..0x812920e0 (f_812616e0 / f_805ea950 / f_802fd640: kind == 3 / 2 / 1,
//   true on the branch that calls them)
//   vfx_particle_renderer_draw 0x812902e0..0x8129052c (phase 2)
#include "port/vfx/particle_renderer.h"

#include <cstdlib>

#include "port/vfx/emitter_buffers.h"
#include "port/vfx/gfx_bind.h"
#include "port/vfx/mesh.h"
#include "port/vfx/renderer_bind.h"
#include "port/vfx/renderer_state.h"
#include "port/vfx/vertex_bind.h"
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

void vfx_particle_renderer_draw(VfxParticleResource* res, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri,
                                VfxHooks& hooks) {
    const int8_t c = load<int8_t>(res, 8 + (int64_t)ri.variation);         // ldrsw ri+0xac, ldrsb [res+x+8]
    if (c < 0) return;
    const VfxVariationRecord& rec = res->variations[c];                    // smaddl w25 * 0x108
    vfx_renderer_program_bind(cmd, r, rec.shader, ri, hooks);
    if (!vfx_view_block_bind(cmd, ri, rec.view_slots, res->view_block_alignment, hooks)) return;
    vfx_render_state_bind(cmd, &res->blend, &res->depth, &res->raster, hooks);
    vfx_system_textures_bind(cmd, ri, rec.texture_a_slots, rec.texture_b_slots, rec.texture_c_slots, hooks);
    vfx_emitter_c14_write(cmd, ri, rec.eset_owner_block, rec.eset_block, rec.emitter_owner_block, rec.emitter_block,
                          rec.emitter_block_4f0, ri.draw_pass, hooks);
    vfx_resource_textures_bind(cmd, rec.textures, rec.texture_count, &rec.texture_slots, hooks);
    const bool kind_1 = vfx_emitter_kind_1(ri.emitter);                    // f_802fd640, then f_802fd630
    const VfxEmitterBuffer* buf_288 = vfx_emitter_buffer_288(ri.emitter);
    vfx_emitter_buffer_bind_slots(cmd, buf_288, rec.emitter_block_288, rec.emitter_block_288.kind,
                                  kind_1 ? ri.draw_pass : 0, hooks);
    // the particle buffer: the resource's record by c (lsl #3), its vertex slot only, stage 0, copy ri+0xa0
    const VfxEmitterBuffer* particles = vfx_emitter_particle_buffer(ri.emitter);   // f_802fd360
    const VfxBufferSlots& pb = res->particle_blocks[c];
    if (pb.kind == (int32_t)BufferKind::kStorage) {
        if (pb.slot[0] >= 0)
            vfx_emitter_buffer_bind_storage(particles, cmd, pb.slot[0], GfxStage::kVertex, ri.draw_pass, hooks);
    } else if (pb.kind == (int32_t)BufferKind::kUniform) {
        if (pb.slot[0] >= 0)
            vfx_emitter_buffer_bind_uniform(particles, cmd, pb.slot[0], GfxStage::kVertex, ri.draw_pass, hooks);
    }
    if (rec.vertex.present) gfx_bind_vertex_state(cmd, rec.vertex, hooks);
    // blr [[r]+0x530] (r, ri): f_81252e20 in every renderer vtable; csel the resource's +0x70 when null
    VfxPrimitive* prim = vfx_renderer_modules_370(r, ri, hooks);
    if (!prim) prim = res->primitive;
    if (!prim) return;
    if (rec.bind_vertex_buffers != 1) return;
    VfxMeshInfo mi = mesh_info(ri);
    const int32_t n = rec.vertex_buffer_count;                             // ldrsw, cbz w
    if (n == 0) return;
    const VfxVertexBufferBind* vb = rec.vertex_buffers;
    for (uint64_t left = (uint64_t)(int64_t)n * 0x28; left != 0; left -= 0x28, ++vb)   // subs #0x28, b.eq
        if (vb->location >= 0) vfx_primitive_bind_vertex_buffer(prim, cmd, vb->buffer, mi, hooks);
}

void vfx_resource_bind(VfxRendererResource* res, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks) {
    if (res->vtable == kParticleResourceVtable)
        vfx_particle_renderer_draw(reinterpret_cast<VfxParticleResource*>(res), cmd, r, ri, hooks);
    else hooks.resource_bind(res, cmd, r, ri);
}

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
