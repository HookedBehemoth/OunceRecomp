/* Game patch: the engine's resource system as libs code (hrhost/game_resource.cpp; the map: work/handover/asset-loading.md).
   - gfx_res_texture_file is nn::gfx::ResTextureFile::ResCast (libs/src/gfx/gfx_ResTextureFile.cpp): the file relocated
     on its first use.
   - The handle's release (libs/src/engine/engine_Resource.cpp): texres_handle_release (Handle::Finalize),
     resource_handle_unload (Handle::Unload) and resource_mgr_release_unit (ResourceMgr::ReleaseUnit: the unit's number back on
     the manager's free ring).
   - texres_load_file is Handle::Load (the same file): a shared load argument's unit taken, else the manager's request;
     then the resource when it is ready.
   - The manager's request (the same file): resource_mgr_request (ResourceMgr::RequestLoad: the request's job submitted
     to the job queue, waited for, the handle updated), resource_mgr_fill_request (ResourceMgr::FillRequest) and
     resource_handle_wait_load (Handle::WaitLoad). The job queue (submit, waits) and the per-thread tables are still the
     game's.
   - The handle's state (the same file): resource_handle_update (Handle::Update), resource_handle_is_load_done,
     resource_handle_is_failed, resource_handle_is_ready, resource_handle_report (Handle::ReportStatus) and
     resource_handle_take_failure.
   - The resource made of the file (the same file): resource_unit_finish (Handle::FinishUnit, with ResourceUnit::
     MakeResource), resource_unit_count_memory (ResourceUnit::CountMemory) and resource_mgr_queue_count
     (ResourceMgr::QueueCount). The resource's virtual functions and the class checks are the game's.
   - The job queue's tickets (libs/src/engine/engine_Job.cpp): resource_ticket_wait (JobTicket::Wait),
     resource_ticket_wait_done (JobTicket::WaitDone), resource_ticket_release (JobTicket::Release), job_release
     (PoolJob::Release: a settled ticket's job back on its pool), job_pool_return (JobPool::Return) and job_wait
     (WaitJob: a queued job run on the waiting thread).
   - The job queue (libs/src/engine/engine_JobQueue.cpp): job_submit (SubmitJob: a job filled from its description, or
     one taken from the pool, tied to its ticket and queued; a waited one waited for), job_queue_push (JobQueue::Push),
     job_queue_move_level (JobQueue::MoveLevel), job_queue_wake_threads (JobQueue::WakeThreads), job_queue_signal
     (JobQueue::Signal), job_thread_is_wakeable (JobThread::IsWakeable) and job_event_timed_wait (JobEvent::TimedWait).
     The queue's lock, the thread's send and the job's fill are the game's.
   - The queue threads' loop (libs/src/engine/engine_JobThread.cpp, the queue's part in engine_JobQueue.cpp):
     job_thread_calc (JobThread::Calc), resource_thread_calc (ResourceThread::Calc: the same loop with the job's
     functions inlined in the game, and the physics message), job_queue_take (JobQueue::TakeJob), job_queue_on_taken
     (JobQueue::OnJobTaken), job_queue_on_ran (JobQueue::OnJobRan), job_queue_wake_thread_at (JobQueue::WakeThreadAt),
     job_queue_wake_thread (JobQueue::WakeThread), job_execute (Job::Execute), job_complete (Job::Complete), job_settle
     (Job::Settle), job_settle_ticket (PoolJob::SettleTicket) and job_run_on_thread (RunJobOnThread). The job's
     virtual functions (its work, its finish, its listeners) and the queue's picker are the game's.
   - The units (libs/src/engine/engine_ResourceUnit.cpp): resource_mgr_allocate_unit
     (ResourceMgr::AllocateUnit), resource_unit_pool_take (UnitPool::Take), resource_unit_ring_pop (UnitRing::Pop),
     resource_mgr_release_unit_of (ResourceMgr::ReleaseUnit of a unit), resource_unit_take_back, resource_unit_release,
     resource_unit_queue_release, resource_unit_raise_priority, resource_unit_take_heap, resource_unit_submit_second and
     resource_pack_load (LoadPackResource); job_queue_from_arg (QueueJob) and job_is_running_here
     (libs/src/engine/engine_JobQueue.cpp).
   - The manager's member groups (libs' JobMemberGroup::Tell, hrhost's CallJobGroupMember): resource_load_group_tell
     (their virtual 0), resource_mgr_run_load_job (ResourceMgr::RunLoadJob), resource_mgr_clear_caches
     (ResourceMgr::ClearCaches), resource_mgr_count_queued (ResourceMgr::CountQueuedUnits), resource_mgr_drain_free_units
     (ResourceMgr::DrainFreeUnits), resource_mgr_submit_unloads (ResourceMgr::SubmitUnloads), resource_mgr_find_unit_table
     (ResourceMgr::FindUnitTableIndex, libs/src/engine/engine_UnitTree.cpp) and resource_unit_ring_push (UnitRing::Push).
     The manager's update (resource_mgr_update) is still the game's.
   - The units let go (libs/src/engine/engine_UnitUnload.cpp): resource_source_clear_cache (ResourceSource::ClearCache),
     resource_mgr_discard_unit (ResourceMgr::DiscardUnit), resource_unit_unload (ResourceUnit::UnloadResource),
     resource_unit_teardown (ResourceUnit::Teardown), resource_unit_leave_tree_if_unheld, resource_mgr_cache_unit and
     resource_source_release_allocator.
   - A load's unit (the same file): resource_unit_find_or_allocate (UnitTable::FindOrAllocate: the path's unit in its
     table's tree, else one allocated and its load job queued), unit_tree_insert (InsertUnitNode) and
     res_extension_find (FindExtension). The tree's erase and the pack's checks are still the game's.
   - The factories (libs/src/engine/engine_Factory.cpp): res_factories_rebuild (RebuildFactories: the table's entries,
     its hashes' and colliding names' indexes rebuilt and heap-sorted; its name sort and compare inlined) and
     res_factory_find (FindFactory: the path's extensions looked up; its lookup inlined). The factories' cast is the game's.
   - The ".zs" files' load (libs/src/sead/sead_ZstdDecompressor.cpp): fs_ares_load_zstd (ZstdDecompressor::
     TryDecompFromDevice: the file opened, read a chunk at a time into the decompressor's workspace and decoded; its
     status map zstd_load_status inlined). zstd itself (nn_zstd.c's host decoder), the file devices' virtual functions,
     the heaps and the decoding thread are the game's.
   - sead's file open (libs/src/sead/sead_FileDevice.cpp): sead_file_device_try_open (FileDevice::TryOpen),
     sead_file_device_mgr_try_open (FileDeviceMgr::TryOpen: the device the path's drive names opens the rest),
     sead_file_device_mgr_find_device (FindDeviceFromPath), sead_file_device_mgr_get_drive_name (GetDriveName),
     sead_file_device_mgr_get_path_without_drive (GetPathWithoutDrive) and sead_string_find_index
     (SafeString::findIndex, libs/include/sead/sead_SafeString.h); sead_file_handle_get_file_size (FileHandle::GetFileSize).
   - The Yaz0 files' load (libs/src/sead/sead_SzsDecompressor.cpp): sead_szs_decomp_from_device (SzsDecompressor::
     TryDecompFromDevice: the first chunk read into the workspace and decoded at once when it is the whole file, else
     chunk by chunk by the decoding thread; its decoding, the header's reads, the context's init, the handle's read
     and the status map inlined). The thread's stream decoder is the game's.
   - The defaults the engine's code runs inline when an object's table has them (libs/src/engine: engine_JobQueue.cpp,
     engine_JobThread.cpp, engine_Resource.cpp; hrhost/game_resource.cpp compares the table's function as the
     engine's code does): job_queue_lock_own / job_queue_unlock_own (JobQueue::LockOwn / UnlockOwn: the queue's mutex),
     sead_thread_send_message (JobThread::SendThreadMessage), job_pool_run (PoolJob::Run), job_tell_group
     (Job::TellGroup), job_release_handle (HandleJob::ReleaseHandle), job_function_group_tell (JobFunctionGroup::Tell),
     job_member_group_tell (JobMemberGroup::Tell), resource_count_ring_drain (ResourceMgr::DrainCountRing) and
     resource_unit_count_queued (ResourceUnit::CountQueued). The units' load group, the units' holders and release,
     their teardown and the allocator are the game's.
   - The units readied and read (libs/src/engine/engine_UnitLoad.cpp): resource_mgr_prepare_unit_load
     (ResourceMgr::PrepareUnitLoad: the units' load jobs' group function), resource_mgr_find_file_size,
     resource_file_size_table_find (FileSizeTable::Find), resource_mgr_allocate_unit_memory, resource_source_make_allocator,
     resource_source_reclaim (engine_UnitUnload.cpp), resource_unit_read_file_size, resource_unit_find_file,
     resource_unit_try_paths, resource_unit_load (ResourceUnit::Load) and resource_listener_find_source (ResourceListener::FindOwnSource).
*/
#include "hos.h"
#include "patches.h"
#include "../../../hrhost/hr_host.h"

























































PATCH_FUNC(0x836e3080, word(0xf940000d), body(0xd19861489bf8e2a8), aapcs, none, res_unit_tree_insert, as(x0, root), as(x1, node), as(x2, tree)) {
    hr_host_res_unit_tree_insert(GP(root), GP(node), GP(tree));
}
PATCH_FUNC(0x836e0860, word(0xd503237f), body(0x2df4b2f611f041f0), aapcs, x0, res_extension_find, as(x0, table), as(x1, pack_name), as(x2, extension)) {
    return (uint64_t)(uintptr_t)hr_host_res_extension_find(GP(table), GP(pack_name), GP(extension));
}
PATCH_FUNC(0x809d78c0, word(0xf9400008), body(0x5b16a7719bb66af0), aapcs, w0, sead_string_find_index, as(x0, string), as(x1, other)) {
    return (uint32_t)hr_host_sead_string_find_index(GP(string), GP(other));
}
PATCH_FUNC(0x81144d30, word(0xd503237f), body(0xb2cdc2378331659e), aapcs, w0, resource_count_ring_drain, as(x0, info)) {
    return hr_host_resource_count_ring_drain(GP(info));
}
/* The resource manager's member function groups (libs/src/engine/engine_ResourceMgr.cpp): their virtual 0 is the member
   group's Tell with the manager's members inlined (the load job's, the "ClearCaches" job's); those members, the free
   ring's drain, the unloads' queue, the unit table's lookup, the count ring's drain and the units' rings' push */
PATCH_FUNC(0x801b9180, word(0xd503237f), body(0xba48b07b5a25f3b9), aapcs, w0, resource_load_group_tell, as(x0, group),
           as(x1, info)) {
    return hr_host_job_member_group_tell(GP(group), GP(info));
}

PATCH_FUNC(0x801b50c0, word(0xd503237f), body(0x32db3851a76b802f), aapcs, w0, resource_unit_change_holders, as(x0, unit),
           as(w1, count)) {
    return hr_host_res_unit_change_holders(GP(unit), (int32_t)count);
}


/* The units readied and read (libs/src/engine/engine_UnitLoad.cpp): the units' load jobs' group function (the count ring
   drained, the unit's file's size and allocator), the size tables' lookup, a unit's allocator from a source, a source's
   cache reclaimed for it (engine_UnitUnload.cpp), the file's size and find through the pack or a device, the paths a file
   is tried at and the unit's read; the listener's own source pick. The path calls' functions (the device's and the
   pack's reads) and sead's heap creates are the game's */
PATCH_FUNC(0x801b6840, word(0xd503237f), body(0xba62c1f9e6d9c44a), aapcs, w0, resource_mgr_prepare_unit_load, as(x0, info)) {
    return hr_host_res_mgr_prepare_unit_load(GP(info));
}
PATCH_FUNC(0x836e3d30, word(0xf9400029), body(0x829fcb8761d4a887), aapcs, w0, resource_file_size_table_find, as(x0, table),
           as(x1, path)) {
    return (uint32_t)hr_host_res_file_size_table_find(GP(table), GP(path));
}
