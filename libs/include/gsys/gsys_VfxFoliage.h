#pragma once

namespace nn::vfx {
struct InitContext;
class ModuleResource;
}  // namespace nn::vfx

namespace gsys {

/// gsys' foliage module resource (custom module 2; its modules' vtable g_84b3a640; gsys_VfxFoliage.cpp). Its
/// particles start on the plants the GPU cut this frame (a leaf's place, rotation, texture and scale), or with no
/// rotation when foliage is off
nn::vfx::ModuleResource* CreateVfxFoliageResource(nn::vfx::InitContext* pContext);

}  // namespace gsys
