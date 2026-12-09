/* Game patch: the engine's resource system as libs code (hrhost/game_resource.cpp; the map: work/handover/asset-loading.md).
   - gfx_res_texture_file is nn::gfx::ResTextureFile::ResCast (libs/src/gfx/gfx_ResTextureFile.cpp): the file relocated
     on its first use.
   - The handle's release (libs/src/engine/engine_Resource.cpp): texres_handle_release (Handle::Finalize),
     resource_handle_unload (Handle::Unload) and resource_mgr_release_unit (ResourceMgr::ReleaseUnit: the unit's number back on
     the manager's free ring). The ticket's wait and release (the job queue) are still the game's. */
#include "hos.h"
#include "patches.h"
#include "../../../hrhost/hr_host.h"

PATCH_FUNC(0x80792df0, word(0xd503237f), body(0xc3374084b55c67f9), aapcs, x0, res_texture_file_cast, as(x0, file)) {
    return (uint64_t)(uintptr_t)hr_host_res_texture_file_cast(GP(file));
}

PATCH_FUNC(0x8080b4c0, word(0xd503237f), body(0x39b8031e5277847c), aapcs, none, res_handle_finalize, as(x0, handle)) {
    hr_host_res_handle_finalize(GP(handle));
}
PATCH_FUNC(0x801b4090, word(0xd503237f), body(0xc69d277f6cc8380c), aapcs, none, res_handle_unload, as(x0, handle)) {
    hr_host_res_handle_unload(GP(handle));
}
PATCH_FUNC(0x80387170, word(0xf9400428), body(0x862b66f68cb1da4c), aapcs, none, res_mgr_release_unit, as(x0, mgr), as(x1, handle)) {
    hr_host_res_mgr_release_unit(GP(mgr), GP(handle));
}
