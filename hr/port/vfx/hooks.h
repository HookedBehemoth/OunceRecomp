// Phase 2 edits (VfxHooks derives from VfxBindHooks; gsys_pass_bind ported, resource_bind moved to bind_hooks.h):
//   structural only, checked on 2026-11-27 (the moved hooks' sites verified in bind_hooks.h by both phase-2 verifiers)
// Verified against the call sites and arguments of each hook (both vfx verifiers, each for its own files) by line on 2026-11-27: 1 deviation fixed
//   (the per-DrawPass callback's blr is at 0x812ac5ec, not 0x812ac5f8)
// The engine calls the phase-1 vfx draw path leaves to the integration: the draws themselves, the binds (phase 2),
// engine pure functions whose outputs are handed over (view parameters, the list sort, the particle sort), the
// vfuncs of objects whose code is not ported (resources, sub-modules, foreign callback objects, the stripe / gsys
// renderers), and the gsys callback slots that hold game logic. Each method names the call site(s) and the exact
// arguments; the ports call them in the engine's order, so a recording implementation sees the engine's sequence.
#pragma once

#include <cstdint>

#include "port/vfx/bind_hooks.h"
#include "port/vfx/types.h"

namespace hr::port::vfx {

/// The phase-2 binds' calls (the NVN calls, the bind vfuncs) are the base VfxBindHooks (bind_hooks.h)
struct VfxHooks : VfxBindHooks {
    virtual ~VfxHooks() = default;

    // ---- the engine ----

    /// os_get_tls_value([g_84ca78d0]) - 1, or nn::os::GetCurrentCoreNumber() when the slot is 0
    /// (by_method 0x8027c0d8 / 0x8027c118 / 0x8027c2b4, scene_method 0x8027c498 / 0x8027c4b8, dispatch 0x8027ca38 /
    /// 0x8027ca74 / 0x8027ccec)
    virtual int32_t core_number() = 0;
    /// nn::os::GetSystemTick (dispatch 0x8027ca68, 0x8027cd08)
    virtual uint64_t system_tick() = 0;

    // ---- the dispatch (draw_method_dispatch 0x8027c9e0) ----

    /// sysbind_system(CB) at 0x8027ca9c, when [mgr+0x1380] == f_80664580 (phase 2: the system binder block)
    virtual void sysbind_system(VfxCameraBlock& cb) = 0;
    /// blr [mgr+0x1380](sys, CB) at 0x8027cd70 for any other function
    virtual void system_bind_other(uint64_t function, VfxSystem* sys, VfxCameraBlock& cb) = 0;
    /// nvnCommandBufferSetGeometryProcessingMode(cmd, 0) (0x8027cacc on [[CB+0xb0]+0xd8], 0x8027cd9c on
    /// [[L+0x28]+0xd8])
    virtual void set_geometry_processing_mode_off(void* nvn_command_buffer) = 0;
    /// vfx_view_param_build 0x8027d040 (0x8027cc1c): x1 / x2 the target size (at least 1), v0..v3 the view's columns
    /// (r0[k], r1[k], r2[k], 0), v4..v7 the projection's columns, the stack words CB+0x84 / CB+0x88
    virtual void view_param_build(VfxViewParam& block, int32_t width, int32_t height, const float view_columns[4][4],
                                  const float projection_columns[4][4], float near_84, float far_88) = 0;
    /// vfx_view_param_finish 0x8027cde0 (0x8027cc30): s0 = [sys+0x22d0], s1 = CB+0x90
    virtual void view_param_finish(VfxViewParam& block, float s0, float s1) = 0;

    // ---- the draw list ----

    /// f_812b9c10 (0x8027cfe0): emplace one zeroed 16-byte entry at the vector's end (grows through the engine's
    /// allocator; std::vector::emplace_back)
    virtual void draw_list_emplace(VfxDrawEntryVector& v) = 0;
    /// blr [sys+0x930](eset, &{sys, view, camera}) at 0x8027d00c: the entry's key (float return)
    virtual float draw_list_key(uint64_t function, VfxEmitterSet* eset, const VfxDrawKeyArgs& args) = 0;
    /// std_sort_vfx_draw_entries 0x812afcc0 (0x8027ce58): introsort, depth limit (clz(n) * 2) ^ 0x7e, flag 1
    virtual void draw_list_sort(VfxDrawEntry* begin, VfxDrawEntry* end, uint64_t depth_limit) = 0;

    // ---- the system's callback objects (any vtable but the gsys one: blr [[obj]+slot]) ----

    virtual bool callback_eset_check(VfxCallbackObject* obj, VfxEmitterSet* eset, VfxEsetInfo& ei) = 0;     // +0xf8
    virtual bool callback_emitter_check(VfxCallbackObject* obj, VfxEmitter* em, VfxEmitterInfo& emi) = 0;   // +0x100
    virtual void callback_renderer_prepare(VfxCallbackObject* obj, VfxRenderer* r, VfxRenderInfo& ri) = 0; // +0x108
    virtual bool callback_renderer_check(VfxCallbackObject* obj, VfxRenderer* r, VfxRenderInfo& ri) = 0;   // +0x110
    virtual bool callback_renderer_check_cmd(VfxCallbackObject* obj, VfxCmd8 cmd, VfxRenderer* r,
                                             VfxRenderInfo& ri) = 0;                                        // +0x118
    virtual void callback_renderer_bind(VfxCallbackObject* obj, VfxCmd8 cmd, VfxRenderer* r,
                                        VfxRenderInfo& ri) = 0;                                             // +0x130
    virtual void callback_renderer_bind_pass(VfxCallbackObject* obj, VfxCmd8 cmd, VfxRenderer* r, int32_t pass,
                                             uint64_t mask, VfxCallbackDrawArgs& args) = 0;                 // +0x138
    virtual void callback_pass_bind(VfxCallbackObject* obj, VfxCmd8 cmd, VfxRenderer* r, int32_t pass,
                                    uint64_t pass_bit, VfxCallbackDrawArgs& args) = 0;                      // +0x140
    virtual void callback_renderer_post(VfxCallbackObject* obj, VfxCmd8 cmd, VfxRenderer* r,
                                        VfxRenderInfo& ri) = 0;                                             // +0x148
    /// +0x190 / +0x198 (eset begin / end: a = eset, info = VfxEsetInfo), +0x1a0 / +0x1a8 (emitter: a = emitter,
    /// info = VfxEmitterInfo)
    virtual void callback_notify(VfxCallbackObject* obj, uint32_t slot, VfxCmd8 cmd, void* a, void* info) = 0;

    // ---- the gsys VfxSystemCallback (vtable 0x84b3ffb8) slots that are game logic or binds ----

    /// +0xf8 vfx_gsys_eset_cull 0x82bf1020 (the eset cull). Ported: vfx/gsys_cull.h vfx_gsys_eset_cull; the adapter's
    /// override calls it (kept a hook here so the tests that log this slot need not link the port)
    virtual bool gsys_eset_cull(VfxCallbackObject* obj, VfxEmitterSet* eset, VfxEsetInfo& ei) = 0;
    /// +0x108 f_8003bf90 (273 insns): for a DrawPass 7 renderer without flag bit 3 and the global switch on, rewrites
    /// ri.renderer_pass to 7 (near) or 6 by the "NSurface/AfterDofAutoSwitchDist" distance (0x8003c36c). Ported:
    /// vfx/gsys_pass_switch.h vfx_gsys_renderer_pass_switch; the adapter's override calls it
    virtual void gsys_renderer_prepare(VfxCallbackObject* obj, VfxRenderer* r, VfxRenderInfo& ri) = 0;
    /// +0x130 f_80105170 (827 insns: textures, depth clamp; phase 2)
    virtual void gsys_renderer_bind(VfxCallbackObject* obj, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri) = 0;
    // +0x140 vfx_gsys_blend_override 0x80038110: ported (gsys_blend.cpp)

    /// One per-DrawPass draw callback (sys+0x80 table) at 0x812ac5ec: fn(cmd, args)
    virtual void pass_draw_callback(uint64_t function, VfxCmd8 cmd, VfxPassDrawArgs& args) = 0;

    // ---- renderer resources, sub-modules, primitives ----

    /// res->vf320() (0x805e5aa8): the resource is ready
    virtual bool resource_ready(VfxRendererResource* res) = 0;
    /// res->vf330() (0x8002e280 / 0x8002e2fc): the resource's type number
    virtual uint32_t resource_type(VfxRendererResource* res) = 0;
    // res->vf358 (0x805e5ad4): vfx_resource_bind (particle_renderer.cpp); other resources: VfxBindHooks::resource_bind

    /// The sub-module slots (renderer_module.cpp's fan-outs): +0x340 (m, r, ri), +0x348 (m, r, ri) -> bool,
    /// +0x350 (m, cmd, r, ri) -> bool, +0x360 / +0x368 (m, cmd, r, ri), +0x370 (m, ri) -> primitive,
    /// +0x378 (m, n, ri) -> instance count
    virtual void module_340(VfxModule* m, VfxRenderer* r, VfxRenderInfo& ri) = 0;
    virtual bool module_348(VfxModule* m, VfxRenderer* r, VfxRenderInfo& ri) = 0;
    virtual bool module_350(VfxModule* m, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri) = 0;
    virtual void module_360(VfxModule* m, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri) = 0;
    virtual void module_368(VfxModule* m, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri) = 0;
    virtual VfxPrimitive* module_370(VfxModule* m, VfxRenderInfo& ri) = 0;
    virtual int32_t module_378(VfxModule* m, int32_t n, VfxRenderInfo& ri) = 0;

    /// The +0x2b8 draw of a renderer type that is not ported (RendererVtable kStripeA/B/C, kGsysMesh)
    virtual void renderer_draw(VfxRenderer* r, VfxCmd8 cmd, VfxRenderInfo& ri) = 0;
    /// prim->vf80(prim, cmd, instances, base, &mi) for a primitive that is not the static mesh
    virtual void primitive_draw(VfxPrimitive* prim, VfxCmd8 cmd, int32_t instances, int32_t base_instance,
                                VfxMeshInfo& mi) = 0;
    /// vfx_particle_sort_runs 0x81291800 (0x81291f10): writes the sorted entries into runs.buffer, *count
    virtual void particle_sort_runs(VfxRenderer* r, VfxSortRuns& runs, int32_t* count, VfxRenderInfo& ri) = 0;

    // ---- the draws ----

    /// gfx_draw_arrays_instanced 0x812bd870(cmd, g3d primitive, count, first, instances, base instance):
    /// nvnCommandBufferDrawArraysInstanced([cmd+0xd0], prim, first, count, base, instances)
    virtual void draw_arrays_instanced(VfxCmd8 cmd, int32_t primitive, int32_t count, int32_t first,
                                       int32_t instances, int32_t base_instance) = 0;
    /// draw_elements_instanced(cmd, 3 triangles, 2 u32, index buffer, count, 0, instances, base) from
    /// vfx_mesh_draw_instanced 0x812aaafc
    virtual void draw_elements_instanced(VfxCmd8 cmd, int32_t primitive, int32_t index_type, const void* index_buffer,
                                         uint32_t count, int32_t first, int32_t instances, int32_t base_instance) = 0;

    // ---- the water pass (pass_water.cpp; call sites and arguments verified by line on 2026-11-27: 0 deviations) ----

    /// blr [drawer+0x150](gfx, views, view, w4 index, ctx) at 0x80279448 (pass_water, when the slot is set)
    virtual void water_pre_draw(uint64_t function, VfxGfxContext* gfx, const VfxViewSet* views, VfxDrawView* view,
                                uint32_t index, VfxPassContext* ctx) = 0;
    /// f_80105fa0(cmd = gfx + 8, mask): the colour write mask of the eight targets, target k from mask bits
    /// 4k..4k+3 (nvnChannelMaskStateSetChannelMask(k, r, g, b, a) 0x80105fe4..0x801060c4, then the bind; phase 2;
    /// 0xf: target 0 only). pass_water 0x802794f4 (0), tail call 0x80279578 (0xf); f_83539270's tail call
    /// 0x83539284 (0 / 0xf) from f_802795c0 0x8027963c / 0x802796c0 and f_80279730 0x802797ac / 0x80279830
    virtual void colour_write_mask(VfxCmd8 cmd, uint32_t mask) = 0;
};

}  // namespace hr::port::vfx
