// The engine's resource system: its entry points that are libs code (games/oot/patches/resource.c) and the game's
// functions libs still calls (the job queue's, the per-thread tables, the making of the resource);
// work/handover/asset-loading.md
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
void WaitTicketDone(ResourceTicket& ticket) { CallGame<void>(GAME_FUNCTION(resource_ticket_wait_done), &ticket); }
void* GetThreadContext(ThreadContextTable* pTable) { return CallGame<void*>(GAME_FUNCTION(thread_context_get), pTable); }
void FinishUnit(Handle& handle, sead::Heap* pHeap) { CallGame<void>(GAME_FUNCTION(resource_unit_finish), &handle, pHeap); }

void ResourceListener::OnStatus(s32 status, const char* const* ppPath, s32 unk) {
    constexpr usize kVirtual_OnStatus = 0xa8 / sizeof(void*);
    engine::CallVirtual<void>("resource_listener_status", kVirtual_OnStatus, this, status, ppPath, unk);
}

void ResourceListener::OnRequest(const sead::SafeString& path, const FileLoadArg& request) {
    constexpr usize kVirtual_OnRequest = 0xb0 / sizeof(void*);
    engine::CallVirtual<void>("resource_listener_request", kVirtual_OnRequest, this, &path, &request);
}

}  // namespace engine::res

namespace engine {

void SubmitJob(JobQueue* pQueue, JobSubmit& submit) { CallGame<void>(GAME_FUNCTION(job_queue_submit), pQueue, &submit); }
void WaitJob(Job& job) { CallGame<void>(GAME_FUNCTION(job_wait), &job); }

}  // namespace engine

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
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_mgr_request(void* mgr, void* handle, void* path, void* arg) {
    return static_cast<uint32_t>(static_cast<engine::res::ResourceMgr*>(mgr)->RequestLoad(
        AsHandle(handle), *static_cast<const sead::SafeString*>(path), static_cast<const engine::res::LoadArg*>(arg)));
}
extern "C" __attribute__((visibility("default"))) void hr_host_res_mgr_fill_request(void* mgr, void* request, void* packOwner, void* path,
                                                                                  void* arg, uint32_t checksLoaderThread) {
    static_cast<engine::res::ResourceMgr*>(mgr)->FillRequest(
        *static_cast<engine::res::FileLoadArg*>(request), static_cast<engine::res::ResourceMgr**>(packOwner),
        *static_cast<const sead::SafeString*>(path), static_cast<const engine::res::LoadArg*>(arg), (checksLoaderThread & 1) != 0);
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_res_handle_wait_load(void* handle) { return AsHandle(handle).WaitLoad() ? 1 : 0; }
