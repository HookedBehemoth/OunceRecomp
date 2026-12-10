#pragma once
// The effect runtime's setup with the host's factories and callback objects in place of the game's (until the gsys
// manager's init is ported): DEVIATION(vfx-module-factories-replaced). The game's factories are objects of one vtable
// pointer: the standard one in the gsys manager (+0x2230, f_80f6b850), given to RuntimeManager::Initialize, and gsys's
// own (f_80eeaac0), given to SetModuleFactory later (f_8087b4c0)

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace nn::vfx {
class CallbackObject;
class RuntimeManager;
class System;
struct ModuleFactory;
struct RuntimeManagerInfo;
}  // namespace nn::vfx

namespace hrhost {

/// vfx_runtime_mgr_init(manager, info): RuntimeManager::Initialize with the info's factory made the host's standard one
GUEST_REPLACE(vfx_runtime_mgr_init) bool InitVfxRuntime(nn::vfx::RuntimeManager& manager, const nn::vfx::RuntimeManagerInfo& info);
/// vfx_runtime_mgr_set_factory(manager, factory): RuntimeManager::SetModuleFactory with the factory made gsys's (the host's)
GUEST_REPLACE(vfx_runtime_mgr_set_factory) void SetVfxModuleFactory(nn::vfx::RuntimeManager& manager, nn::vfx::ModuleFactory* pFactory);
/// vfx_system_register_callbacks(system, objects, count): the game's callback objects (gsys' one) made the host's,
/// keeping what the game made in them; then the system's lists of them built
GUEST_REPLACE(vfx_system_register_callbacks) void RegisterVfxCallbacks(nn::vfx::System& system, nn::vfx::CallbackObject** ppObjects,
                                                                      u64 count);

}  // namespace hrhost
