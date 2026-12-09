#pragma once

namespace nn::vfx {
struct InitContext;
class ModuleResource;
}  // namespace nn::vfx

namespace gsys {

/// gsys' event link module resource (custom module 3; its modules' vtable g_84b3bf68, made by f_80876170;
/// gsys_VfxEventLink.cpp). Its sets follow their actor's bone, and its emitters stop once they ran and have no
/// particles left
nn::vfx::ModuleResource* CreateVfxEventLinkResource(nn::vfx::InitContext* pContext);

}  // namespace gsys
