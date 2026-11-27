// UNVERIFIED: written from the listings on 2026-11-27, not yet checked by line or run against the image.
// Sections (see renderer_module.h for the unit):
//   f_81252430 (inline in the header)
//   f_81252ac0 / f_81252b40 / f_81252be0 / f_81252d20 / f_81252da0 / f_81252e20 / f_81252ea0 0x81252ac0..0x81252ef8
//   f_812573a0
#include "port/vfx/renderer_module.h"

#include "port/vfx/system_callbacks.h"

namespace hr::port::vfx {
namespace {

const VfxModuleList& list(const VfxRenderer* r, ModuleSlot s) { return r->module_lists[(int)s]; }
VfxModule* module_at(const VfxRenderer* r, const VfxModuleList& l, uint32_t i) { return r->modules[l.indices[i]]; }

}  // namespace

void vfx_renderer_modules_340(VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks) {
    const VfxModuleList& l = list(r, ModuleSlot::k340);
    for (uint32_t i = 0; i < l.count; ++i) hooks.module_340(module_at(r, l, i), r, ri);
}

bool vfx_renderer_modules_348(VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks) {
    const VfxModuleList& l = list(r, ModuleSlot::k348);
    for (uint32_t i = 0; i < l.count; ++i)
        if (!hooks.module_348(module_at(r, l, i), r, ri)) return false;
    return true;
}

bool vfx_renderer_modules_350(VfxRenderer* r, VfxCmd8 cmd, VfxRenderInfo& ri, VfxHooks& hooks) {
    const VfxModuleList& l = list(r, ModuleSlot::k350);
    for (uint32_t i = 0; i < l.count; ++i)
        if (!hooks.module_350(module_at(r, l, i), cmd, r, ri)) return false;
    return true;
}

void vfx_renderer_modules_360(VfxRenderer* r, VfxCmd8 cmd, VfxRenderInfo& ri, VfxHooks& hooks) {
    const VfxModuleList& l = list(r, ModuleSlot::k360);
    for (uint32_t i = 0; i < l.count; ++i) hooks.module_360(module_at(r, l, i), cmd, r, ri);
}

void vfx_renderer_modules_368(VfxRenderer* r, VfxCmd8 cmd, VfxRenderInfo& ri, VfxHooks& hooks) {
    const VfxModuleList& l = list(r, ModuleSlot::k368);
    for (uint32_t i = 0; i < l.count; ++i) hooks.module_368(module_at(r, l, i), cmd, r, ri);
}

VfxPrimitive* vfx_renderer_modules_370(VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks) {
    const VfxModuleList& l = list(r, ModuleSlot::k370);
    for (uint32_t i = 0; i < l.count; ++i)
        if (VfxPrimitive* p = hooks.module_370(module_at(r, l, i), ri)) return p;
    return nullptr;
}

int32_t vfx_renderer_modules_378(VfxRenderer* r, int32_t n, VfxRenderInfo& ri, VfxHooks& hooks) {
    const VfxModuleList& l = list(r, ModuleSlot::k378);
    for (uint32_t i = 0; i < l.count; ++i) n = hooks.module_378(module_at(r, l, i), n, ri);
    return n;
}

void vfx_renderer_after_draw(VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks) {
    vfx_renderer_modules_368(r, cmd, ri, hooks);
    if (vfx_callbacks_present(ri.system->renderer_post)) vfx_callback_renderer_post(ri.system, cmd, r, ri, hooks);
}

}  // namespace hr::port::vfx
