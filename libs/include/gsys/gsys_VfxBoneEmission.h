#pragma once

namespace nn::vfx {
struct InitContext;
class ModuleResource;
}  // namespace nn::vfx

namespace gsys {

/// gsys' bone emission module resource (custom module 5; its modules' vtable g_84b39e50; gsys_VfxBoneEmission.cpp).
/// Its particles start on bones of the set's actor's models (BoneIndex0..7), one model after the other, and follow
/// them when the resource says so
nn::vfx::ModuleResource* CreateVfxBoneEmissionResource(nn::vfx::InitContext* pContext);

}  // namespace gsys
