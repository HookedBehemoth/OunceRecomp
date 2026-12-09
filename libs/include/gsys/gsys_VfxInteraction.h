#pragma once

namespace nn::vfx {
struct InitContext;
class ModuleResource;
}  // namespace nn::vfx

namespace gsys {

/// gsys' interaction module resource (custom module 1; its modules' vtable g_84b3b778; gsys_VfxInteraction.cpp). Its
/// particles push the water's surface, the wind's fluid, and post their positions for the confetti repulsion
nn::vfx::ModuleResource* CreateVfxInteractionResource(nn::vfx::InitContext* pContext);

}  // namespace gsys
