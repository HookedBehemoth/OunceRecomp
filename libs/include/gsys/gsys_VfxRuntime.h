#pragma once
// The effect runtime's setup with libs' factories and callback objects in place of the game's (until the gsys manager's init is
// ported): DEVIATION(vfx-module-factories-replaced). The game's factories are objects of one vtable pointer: the standard one in
// the gsys manager (+0x2230, f_80f6b850), and gsys's own (f_80eeaac0), which it sets later (f_8087b4c0)

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace nn::vfx {
class CallbackObject;
class RuntimeManager;
class System;
struct ModuleFactory;
struct RuntimeManagerInfo;
}  // namespace nn::vfx

namespace gsys {

/// The engine's effect system, null before it is made
nn::vfx::System* GetVfxSystem();

/// RuntimeManager::Initialize, the info's factory made the standard one
GUEST_REPLACE() bool InitVfxRuntime(nn::vfx::RuntimeManager& manager, const nn::vfx::RuntimeManagerInfo& info);
/// RuntimeManager::SetModuleFactory, the factory made gsys's
GUEST_REPLACE() void SetVfxModuleFactory(nn::vfx::RuntimeManager& manager, nn::vfx::ModuleFactory* pFactory);
/// The game's callback objects made VfxSystemCallback, with what the game put in them kept, and the system's lists of them built
GUEST_REPLACE() void RegisterVfxCallbacks(nn::vfx::System& system, nn::vfx::CallbackObject** ppObjects, u64 count);

}  // namespace gsys
