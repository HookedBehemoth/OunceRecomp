#include "gsys/gsys_VfxRuntime.h"

#include <new>

#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_VfxDraw.h"
#include "gsys/gsys_VfxModuleFactory.h"
#include "nn/vfx/vfx_EmitterInit.h"

namespace gsys {

static_assert(sizeof(nn::vfx::DefaultModuleFactory) == 8);
static_assert(sizeof(VfxModuleFactory) == 8);

nn::vfx::System* GetVfxSystem() { return s_pVfxManager != nullptr ? s_pVfxManager->pSystem : nullptr; }

bool InitVfxRuntime(nn::vfx::RuntimeManager& manager, const nn::vfx::RuntimeManagerInfo& info) {
    nn::vfx::RuntimeManagerInfo managerInfo = info;
    if (managerInfo.pModuleFactory != nullptr) managerInfo.pModuleFactory = new (managerInfo.pModuleFactory) nn::vfx::DefaultModuleFactory;
    return manager.Initialize(managerInfo);
}

void SetVfxModuleFactory(nn::vfx::RuntimeManager& manager, nn::vfx::ModuleFactory* pFactory) {
    manager.SetModuleFactory(pFactory != nullptr ? new (pFactory) VfxModuleFactory : nullptr);
}

void RegisterVfxCallbacks(nn::vfx::System& system, nn::vfx::CallbackObject** ppObjects, u64 count) {
    for (u64 i = 0; i < count; ++i) {
        if (ppObjects[i] != nullptr) new (ppObjects[i]) VfxSystemCallback;
    }
    system.RegisterCallbackObjects(ppObjects, count);
}

}  // namespace gsys
