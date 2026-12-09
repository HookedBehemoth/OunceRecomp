#pragma once

namespace nn::vfx {
struct InitContext;
class ModuleResource;
}  // namespace nn::vfx

namespace gsys {

/// gsys' EmissionSettings module resource (custom module 0; its modules' vtable g_84b3ae30, made by f_80875dc0;
/// gsys_VfxEmissionSettings.cpp). Its modules put new particles on the ground below them, at a fixed height, give them
/// the actor's velocity and kill them when they fall through the ground
nn::vfx::ModuleResource* CreateVfxEmissionSettingsResource(nn::vfx::InitContext* pContext);

}  // namespace gsys
