// The engine's resource system: its entry points that are libs code (games/oot/patches/resource.c) and the game's
// functions libs still calls (the job queue's); work/handover/asset-loading.md
#include "engine/engine_Resource.h"
#include "engine/engine_Virtual.h"
#include "game_call.h"
#include "hr_host.h"
#include "nn/gfx/gfx_ResTextureFile.h"
#include "sead/sead_SafeString.h"

using hrhost::CallGame;

namespace engine::res {

void WaitTicket(ResourceTicket& ticket) { CallGame<void>(GAME_FUNCTION(resource_ticket_wait), &ticket); }
void ReleaseTicket(ResourceTicket& ticket) { CallGame<void>(GAME_FUNCTION(resource_ticket_release), &ticket); }
void RequestLoad(ResourceMgr* pMgr, Handle& handle, const sead::SafeString& path, const LoadArg* pArg) {
    CallGame<u32>(GAME_FUNCTION(resource_mgr_request), pMgr, &handle, &path, pArg);
}
void FinishUnit(Handle& handle, sead::Heap* pHeap) { CallGame<void>(GAME_FUNCTION(resource_unit_finish), &handle, pHeap); }

void ResourceListener::OnStatus(s32 status, const char* const* ppPath, s32 unk) {
    constexpr usize kVirtual_OnStatus = 0xa8 / sizeof(void*);
    engine::CallVirtual<void>("resource_listener_status", kVirtual_OnStatus, this, status, ppPath, unk);
}

}  // namespace engine::res

namespace {

engine::res::Handle& AsHandle(void* handle) { return *static_cast<engine::res::Handle*>(handle); }

}  // namespace

extern "C" __attribute__((visibility("default"))) void* hr_host_res_texture_file_cast(void* file) {
    return nn::gfx::ResTextureFile::ResCast(file);
}
extern "C" __attribute__((visibility("default"))) void hr_host_res_handle_finalize(void* handle) { AsHandle(handle).Finalize(); }
extern "C" __attribute__((visibility("default"))) void hr_host_res_handle_unload(void* handle) { AsHandle(handle).Unload(); }
extern "C" __attribute__((visibility("default"))) void* hr_host_res_handle_load(void* handle, void* path, void* arg, void* status) {
    return AsHandle(handle).Load(*static_cast<const sead::SafeString*>(path), static_cast<const engine::res::LoadArg*>(arg),
                                 static_cast<s32*>(status));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_handle_update(void* handle, void* heap) {
    return AsHandle(handle).Update(static_cast<sead::Heap*>(heap)) ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_handle_is_load_done(void* handle) { return AsHandle(handle).IsLoadDone() ? 1 : 0; }
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_handle_is_failed(void* handle) { return AsHandle(handle).IsFailed() ? 1 : 0; }
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_handle_is_ready(void* handle) { return AsHandle(handle).IsReady() ? 1 : 0; }
extern "C" __attribute__((visibility("default"))) void hr_host_res_handle_report(void* handle) { AsHandle(handle).ReportStatus(); }
extern "C" __attribute__((visibility("default"))) void hr_host_res_handle_take_failure(void* handle) { AsHandle(handle).TakeFailure(); }
extern "C" __attribute__((visibility("default"))) void hr_host_res_mgr_release_unit(void* mgr, void* handle) {
    static_cast<engine::res::ResourceMgr*>(mgr)->ReleaseUnit(AsHandle(handle));
}
