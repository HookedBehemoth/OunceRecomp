// The engine's resource system: its entry points that are libs code (games/oot/patches/resource.c) and the game's
// functions libs still calls (the job queue's); work/handover/asset-loading.md
#include "engine/engine_Resource.h"
#include "game_call.h"
#include "hr_host.h"
#include "nn/gfx/gfx_ResTextureFile.h"

using hrhost::CallGame;

namespace engine::res {

void WaitTicket(ResourceTicket& ticket) { CallGame<void>(GAME_FUNCTION(resource_ticket_wait), &ticket); }
void ReleaseTicket(ResourceTicket& ticket) { CallGame<void>(GAME_FUNCTION(resource_ticket_release), &ticket); }

}  // namespace engine::res

namespace {

engine::res::Handle& AsHandle(void* handle) { return *static_cast<engine::res::Handle*>(handle); }

}  // namespace

extern "C" __attribute__((visibility("default"))) void* hr_host_res_texture_file_cast(void* file) {
    return nn::gfx::ResTextureFile::ResCast(file);
}
extern "C" __attribute__((visibility("default"))) void hr_host_res_handle_finalize(void* handle) { AsHandle(handle).Finalize(); }
extern "C" __attribute__((visibility("default"))) void hr_host_res_handle_unload(void* handle) { AsHandle(handle).Unload(); }
extern "C" __attribute__((visibility("default"))) void hr_host_res_mgr_release_unit(void* mgr, void* handle) {
    static_cast<engine::res::ResourceMgr*>(mgr)->ReleaseUnit(AsHandle(handle));
}
