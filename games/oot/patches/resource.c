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

PATCH_FUNC(0x801b4260, word(0xd503237f), body(0xe7f03de407b40153), aapcs, x0, res_handle_load, as(x0, handle), as(x1, path), as(x2, arg), as(x3, status)) {
    return (uint64_t)(uintptr_t)hr_host_res_handle_load(GP(handle), GP(path), arg ? GP(arg) : NULL, status ? GP(status) : NULL);
}

PATCH_FUNC(0x80383bc0, word(0xd503237f), body(0xe2101e5afeda31ba), aapcs, w0, res_handle_update, as(x0, handle), as(x1, heap)) {
    return hr_host_res_handle_update(GP(handle), heap ? GP(heap) : NULL);
}

PATCH_FUNC(0x836d7aa0, word(0x39400008), body(0xe1210414286d9af3), aapcs, w0, res_handle_is_load_done, as(x0, handle)) {
    return hr_host_res_handle_is_load_done(GP(handle));
}

PATCH_FUNC(0x80717dd0, word(0xf9400c08), body(0xcb298db3952e49c8), aapcs, w0, res_handle_is_failed, as(x0, handle)) {
    return hr_host_res_handle_is_failed(GP(handle));
}

PATCH_FUNC(0x801b13c0, word(0x39400008), body(0x48783b54da92fe56), aapcs, w0, res_handle_is_ready, as(x0, handle)) {
    return hr_host_res_handle_is_ready(GP(handle));
}

PATCH_FUNC(0x80387ce0, word(0xd503237f), body(0xac24f62c9c1fa385), aapcs, none, res_handle_report, as(x0, handle)) {
    hr_host_res_handle_report(GP(handle));
}

PATCH_FUNC(0x81038b90, word(0xd503237f), body(0x4b09597ea3065e3d), aapcs, none, res_handle_take_failure, as(x0, handle)) {
    hr_host_res_handle_take_failure(GP(handle));
}

PATCH_FUNC(0x80383e80, word(0xd503237f), body(0x54666607bfd53842), aapcs, w0, res_mgr_request, as(x0, mgr), as(x1, handle), as(x2, path), as(x3, arg)) {
    return hr_host_res_mgr_request(GP(mgr), GP(handle), GP(path), arg ? GP(arg) : NULL);
}

PATCH_FUNC(0x836dc5b0, word(0xd503237f), body(0x71083f541d1636c3), aapcs, none, res_mgr_fill_request, as(x0, mgr), as(x1, request), as(x2, pack_owner), as(x3, path), as(x4, arg), as(w5, checks_loader)) {
    hr_host_res_mgr_fill_request(GP(mgr), GP(request), GP(pack_owner), GP(path), arg ? GP(arg) : NULL, checks_loader);
}

PATCH_FUNC(0x8080c610, word(0xd503237f), body(0xeb79ea8efe88481a), aapcs, w0, res_handle_wait_load, as(x0, handle)) {
    return hr_host_res_handle_wait_load(GP(handle));
}

PATCH_FUNC(0x80387710, word(0xd503237f), body(0xd57b48aeddcdf27e), aapcs, none, res_handle_finish, as(x0, handle), as(x1, heap)) {
    hr_host_res_handle_finish(GP(handle), heap ? GP(heap) : NULL);
}

PATCH_FUNC(0x803875b0, word(0xf9422009), body(0x747d60f75ba5bd29), aapcs, none, res_mgr_queue_count, as(x0, mgr), as(x1, unit)) {
    hr_host_res_mgr_queue_count(GP(mgr), GP(unit));
}

PATCH_FUNC(0x801b6540, word(0xd503237f), body(0x5ba0cb483b74e57a), aapcs, none, res_unit_count_memory, as(x0, unit)) {
    hr_host_res_unit_count_memory(GP(unit));
}

PATCH_FUNC(0x8071e280, word(0xd503237f), body(0xaa9989f9036a0d8f), aapcs, none, job_ticket_wait, as(x0, ticket)) {
    hr_host_job_ticket_wait(GP(ticket));
}

PATCH_FUNC(0x801b27a0, word(0xd503237f), body(0x3bb7886f4586fb05), aapcs, w0, job_ticket_wait_done, as(x0, ticket)) {
    return hr_host_job_ticket_wait_done(GP(ticket));
}

PATCH_FUNC(0x80d99030, word(0xd503237f), body(0x1b426742cc0e1902), aapcs, none, job_ticket_release, as(x0, ticket)) {
    hr_host_job_ticket_release(GP(ticket));
}

PATCH_FUNC(0x8002f420, word(0xd503237f), body(0x0af783a42d458c76), aapcs, none, job_release, as(x0, job)) {
    hr_host_job_release(GP(job));
}

PATCH_FUNC(0x801b6120, word(0xd503237f), body(0x7a5283eb83f63e6a), aapcs, none, job_pool_return, as(x0, pool), as(x1, job)) {
    hr_host_job_pool_return(GP(pool), GP(job));
}

PATCH_FUNC(0x80036920, word(0xd503237f), body(0x6b491b9817993fe6), aapcs, none, job_wait, as(x0, job)) {
    hr_host_job_wait(GP(job));
}

PATCH_FUNC(0x801b5590, word(0xd503237f), body(0x4cd9e291f47def0a), aapcs, none, job_submit, as(x0, pool), as(x1, submit)) {
    hr_host_job_submit(GP(pool), GP(submit));
}

PATCH_FUNC(0x801b5b60, word(0xd503237f), body(0xacf468771dfe4ffc), aapcs, w0, job_queue_push, as(x0, queue), as(x1, push)) {
    return hr_host_job_queue_push(GP(queue), GP(push));
}

PATCH_FUNC(0x836e8be0, word(0x12001c48), body(0xd248159e3168acab), aapcs, none, job_queue_move_level, as(x0, queue), as(x1, moved), as(w2, direction)) {
    hr_host_job_queue_move_level(GP(queue), moved ? GP(moved) : NULL, direction);
}

PATCH_FUNC(0x801bf3f0, word(0xd503237f), body(0xfb94899ae0a38aea), aapcs, none, job_queue_wake_threads, as(x0, queue), as(w1, level), as(x2, thread)) {
    hr_host_job_queue_wake_threads(GP(queue), level, thread ? GP(thread) : NULL);
}

PATCH_FUNC(0x80036550, word(0xd503237f), body(0x24f8501ce28e1d02), aapcs, none, job_queue_signal, as(x0, queue)) {
    hr_host_job_queue_signal(GP(queue));
}

PATCH_FUNC(0x801c26c0, word(0x39435008), body(0x217f1f283369fee2), aapcs, w0, job_thread_is_wakeable, as(x0, thread)) {
    return hr_host_job_thread_is_wakeable(GP(thread));
}

PATCH_FUNC(0x80d98ff0, word(0xd503237f), body(0x2b7635e46d6f1a88), aapcs, w0, job_event_timed_wait, as(x0, event), as(x1, ticks)) {
    return hr_host_job_event_timed_wait(GP(event), (int64_t)ticks);
}

PATCH_FUNC(0x836e9140, word(0xd503237f), body(0x5057bfe4c19ef544), aapcs, none, job_thread_calc, as(x0, thread), as(x1, message)) {
    hr_host_job_thread_calc(GP(thread), message);
}

PATCH_FUNC(0x801be6e0, word(0xd503237f), body(0x36f1d1efc0e055d7), aapcs, none, resource_thread_calc, as(x0, thread), as(x1, message)) {
    hr_host_resource_thread_calc(GP(thread), message);
}

PATCH_FUNC(0x801bf890, word(0xd503237f), body(0xf084beff64fc865f), aapcs, none, job_queue_take, as(x0, queue), as(x1, job), as(x2, thread)) {
    hr_host_job_queue_take(GP(queue), GP(job), thread ? GP(thread) : NULL);
}

PATCH_FUNC(0x801bf640, word(0x39402008), body(0x29578e4efd1103f4), aapcs, none, job_queue_on_taken, as(x0, queue), as(x1, moved), as(x2, partner), as(x3, job), as(x4, thread)) {
    hr_host_job_queue_on_taken(GP(queue), moved ? GP(moved) : NULL, partner ? GP(partner) : NULL, job ? GP(job) : NULL, thread ? GP(thread) : NULL);
}

PATCH_FUNC(0x801be400, word(0xd503237f), body(0xce8c02f0f9fd9344), aapcs, none, job_queue_on_ran, as(x0, queue), as(x1, moved), as(w2, priority), as(x3, thread)) {
    hr_host_job_queue_on_ran(GP(queue), moved ? GP(moved) : NULL, priority, thread ? GP(thread) : NULL);
}

PATCH_FUNC(0x801be320, word(0xd503237f), body(0x97e03741c3787c73), aapcs, none, job_queue_wake_thread_at, as(x0, queue), as(w1, index), as(x2, thread)) {
    hr_host_job_queue_wake_thread_at(GP(queue), index, thread ? GP(thread) : NULL);
}

PATCH_FUNC(0x801c2630, word(0xeb03003f), body(0x90dc7797cd287707), aapcs, none, job_queue_wake_thread, as(x0, queue), as(x1, thread), as(w2, index), as(x3, except)) {
    hr_host_job_queue_wake_thread(GP(queue), GP(thread), index, except ? GP(except) : NULL);
}

PATCH_FUNC(0x801b8730, word(0xd503237f), body(0xe6caafdfa7adb4bb), aapcs, none, job_execute, as(x0, job)) {
    hr_host_job_execute(GP(job));
}

PATCH_FUNC(0x801bce70, word(0xd503237f), body(0x6cf27ee1c14eba1c), aapcs, none, job_complete, as(x0, job), as(x1, result)) {
    hr_host_job_complete(GP(job), GP(result));
}

PATCH_FUNC(0x836e9bf0, word(0xd503237f), body(0xf82cf45866f30d8b), aapcs, none, job_settle, as(x0, job)) {
    hr_host_job_settle(GP(job));
}

PATCH_FUNC(0x836e9890, word(0xd503237f), body(0x71afcd02c242fa94), aapcs, none, job_settle_ticket, as(x0, job)) {
    hr_host_job_settle_ticket(GP(job));
}

PATCH_FUNC(0x801aee20, word(0xd503237f), body(0xb9dc456287f907d5), aapcs, none, job_run_on_thread, as(x0, job), as(x1, thread)) {
    hr_host_job_run_on_thread(GP(job), GP(thread));
}

PATCH_FUNC(0x801bca90, word(0xd503237f), body(0xa47e964533360ddc), aapcs, w0, job_queue_from_arg, as(x0, job), as(x1, arg)) {
    return hr_host_job_queue_from_arg(GP(job), GP(arg));
}

PATCH_FUNC(0x80b7e970, word(0xf9401408), body(0x427b6133096f025c), aapcs, w0, job_is_running_here, as(x0, job)) {
    return hr_host_job_is_running_here(GP(job));
}

PATCH_FUNC(0x801ae2a0, word(0xd503237f), body(0x7bd801b9f3d1d7b7), aapcs, x0, res_unit_ring_pop, as(x0, ring), as(x1, remaining), as(w2, stops)) {
    return hr_host_res_unit_ring_pop(GP(ring), remaining ? GP(remaining) : NULL, stops);
}

PATCH_FUNC(0x801aef70, word(0xd503237f), body(0xa219a09da4eb3c78), aapcs, x0, res_unit_pool_take, as(x0, pool)) {
    return (uint64_t)(uintptr_t)hr_host_res_unit_pool_take(GP(pool));
}

PATCH_FUNC(0x801adf90, word(0xd503237f), body(0x6435609d3569ded2), aapcs, none, res_mgr_release_unit_of, as(x0, mgr), as(x1, unit)) {
    hr_host_res_mgr_release_unit_of(GP(mgr), GP(unit));
}

PATCH_FUNC(0x801ae480, word(0xd503237f), body(0xb3cdf12ef2851a7d), aapcs, x0, res_mgr_allocate_unit, as(x0, mgr), as(x1, arg)) {
    return (uint64_t)(uintptr_t)hr_host_res_mgr_allocate_unit(GP(mgr), GP(arg));
}

PATCH_FUNC(0x801bc280, word(0xd503237f), body(0xd82b31fe892e33ed), aapcs, w0, res_unit_take_back, as(x0, unit)) {
    return hr_host_res_unit_take_back(GP(unit));
}

PATCH_FUNC(0x836e48f0, word(0xb9409008), body(0xe35541ff8b740b26), aapcs, none, res_unit_release, as(x0, unit)) {
    hr_host_res_unit_release(GP(unit));
}

PATCH_FUNC(0x836e4a50, word(0xd503237f), body(0x806bbb5ff3cabf30), aapcs, none, res_unit_queue_release, as(x0, unit), as(x1, result), as(x2, message)) {
    hr_host_res_unit_queue_release(GP(unit), GP(result), GP(message));
}

PATCH_FUNC(0x836e6350, word(0x39400008), body(0x35d25c0e2eedce62), aapcs, none, res_unit_raise_priority, as(x0, unit), as(x1, load_queue), as(x2, queue), as(w3, priority)) {
    hr_host_res_unit_raise_priority(GP(unit), load_queue ? GP(load_queue) : NULL, GP(queue), priority);
}

PATCH_FUNC(0x836e4b00, word(0xd503237f), body(0x30fa58e8d70aafcb), aapcs, none, res_unit_take_heap, as(x0, unit), as(w1, priority), as(x2, heap), as(x3, pack)) {
    hr_host_res_unit_take_heap(GP(unit), priority, heap ? GP(heap) : NULL, pack ? GP(pack) : NULL);
}

PATCH_FUNC(0x836e4f20, word(0x39c01008), body(0xa672a43258ce97c7), aapcs, none, res_unit_submit_second, as(x0, unit), as(w1, priority), as(w2, loaded), as(x3, pack)) {
    hr_host_res_unit_submit_second(GP(unit), priority, loaded, pack ? GP(pack) : NULL);
}

PATCH_FUNC(0x80c7b180, word(0xd503237f), body(0xc581ded2041e9043), aapcs, x0, res_pack_resource_load, as(x0, handle), as(x1, path), as(x2, arg), as(x3, status)) {
    return (uint64_t)(uintptr_t)hr_host_res_pack_resource_load(GP(handle), GP(path), arg ? GP(arg) : NULL, status ? GP(status) : NULL);
}

PATCH_FUNC(0x801bb8e0, word(0xd503237f), body(0x2f1ee1151e2d17c6), aapcs, w0, res_unit_table_find_or_allocate, as(x0, table), as(x1, request)) {
    return hr_host_res_unit_table_find_or_allocate(GP(table), GP(request));
}

PATCH_FUNC(0x836e3080, word(0xf940000d), body(0xd19861489bf8e2a8), aapcs, none, res_unit_tree_insert, as(x0, root), as(x1, node), as(x2, tree)) {
    hr_host_res_unit_tree_insert(GP(root), GP(node), GP(tree));
}

PATCH_FUNC(0x836e0860, word(0xd503237f), body(0x2df4b2f611f041f0), aapcs, x0, res_extension_find, as(x0, table), as(x1, pack_name), as(x2, extension)) {
    return (uint64_t)(uintptr_t)hr_host_res_extension_find(GP(table), GP(pack_name), GP(extension));
}

PATCH_FUNC(0x809d78c0, word(0xf9400008), body(0x5b16a7719bb66af0), aapcs, w0, sead_string_find_index, as(x0, string), as(x1, other)) {
    return (uint32_t)hr_host_sead_string_find_index(GP(string), GP(other));
}
PATCH_FUNC(0x80108a40, word(0xd503237f), body(0xc6028ff00fca40d9), aapcs, x0, sead_file_device_try_open, as(x0, device), as(x1, handle),
           as(x2, path), as(w3, flag), as(w4, div_size)) {
    return (uint64_t)(uintptr_t)hr_host_sead_file_device_try_open(GP(device), GP(handle), GP(path), flag, div_size);
}
PATCH_FUNC(0x809d79d0, word(0xd503237f), body(0x967291f1f7e7bab3), aapcs, x0, sead_file_device_mgr_try_open, as(x0, mgr), as(x1, handle),
           as(x2, path), as(w3, flag), as(w4, div_size)) {
    return (uint64_t)(uintptr_t)hr_host_sead_file_device_mgr_try_open(GP(mgr), GP(handle), GP(path), flag, div_size);
}
PATCH_FUNC(0x809d7b00, word(0xd503237f), body(0x679a306b1d5a0337), aapcs, x0, sead_file_device_mgr_find_device, as(x0, mgr), as(x1, path),
           as(x2, no_drive_path)) {
    return (uint64_t)(uintptr_t)hr_host_sead_file_device_mgr_find_device(GP(mgr), GP(path), GP(no_drive_path));
}
PATCH_FUNC(0x809d7c10, word(0xd503237f), body(0xcc07773acc972309), aapcs, w0, sead_file_device_mgr_get_drive_name, as(x0, drive_name),
           as(x1, path)) {
    return hr_host_sead_file_device_mgr_get_drive_name(GP(drive_name), GP(path));
}
PATCH_FUNC(0x80524c50, word(0xd503237f), body(0xcd6beb97d62f1186), aapcs, none, sead_file_device_mgr_get_path_without_drive,
           as(x0, no_drive_path), as(x1, path)) {
    hr_host_sead_file_device_mgr_get_path_without_drive(GP(no_drive_path), GP(path));
}
PATCH_FUNC(0x836e2190, word(0xd503237f), body(0x7f4bfa30382ccb25), aapcs, none, res_factories_rebuild, as(x0, table)) {
    hr_host_res_factories_rebuild(GP(table));
}
PATCH_FUNC(0x8070ac00, word(0xd503237f), body(0xd547e578de618420), aapcs, x0, res_factory_find, as(x0, table), as(x1, path)) {
    return (uint64_t)(uintptr_t)hr_host_res_factory_find(GP(table), GP(path));
}
PATCH_FUNC(0x809d9c50, word(0xaa0003e2), body(0x2ba835a015bfc501), aapcs, w0, sead_file_handle_get_file_size, as(x0, handle)) {
    return hr_host_sead_file_handle_get_file_size(GP(handle));
}
PATCH_FUNC(0x836de2b0, word(0xd503237f), body(0xfd5ad2c791e0c215), aapcs, x0, sead_szs_decomp_from_device, as(x0, decompressor),
           as(x1, arg), as(x2, resource), as(x3, out_size), as(x4, out_alloc_size), as(x5, out_allocated)) {
    return (uint64_t)(uintptr_t)hr_host_sead_szs_decomp_from_device(GP(decompressor), GP(arg), GP(resource), GP(out_size),
                                                                    GP(out_alloc_size), GP(out_allocated));
}
PATCH_FUNC(0x80108da0, word(0xd503237f), body(0x3cd1321faa2ae535), aapcs, x0, sead_zstd_decomp_from_device, as(x0, decompressor),
           as(x1, arg), as(x2, resource), as(x3, out_size), as(x4, out_alloc_size), as(x5, out_allocated)) {
    return (uint64_t)(uintptr_t)hr_host_sead_zstd_decomp_from_device(GP(decompressor), GP(arg), GP(resource), GP(out_size),
                                                                     GP(out_alloc_size), GP(out_allocated));
}
PATCH_FUNC(0x8071e270, word(0x9102c000), body(0xdc5c53d1c063f627), aapcs, none, job_queue_lock_own, as(x0, queue)) {
    hr_host_job_queue_lock_own(GP(queue));
}
PATCH_FUNC(0x8071e260, word(0x9102c000), body(0xc3448324422a7388), aapcs, none, job_queue_unlock_own, as(x0, queue)) {
    hr_host_job_queue_unlock_own(GP(queue));
}
PATCH_FUNC(0x801c5ea0, word(0xb4000241), body(0xb3df44b82fa647b4), aapcs, w0, sead_thread_send_message, as(x0, thread),
           as(x1, message), as(w2, block_type)) {
    return hr_host_sead_thread_send_message(GP(thread), message, block_type);
}
PATCH_FUNC(0x801b80a0, word(0xd503237f), body(0x171341fb25d9b08c), aapcs, none, job_pool_run, as(x0, job)) {
    hr_host_job_pool_run(GP(job));
}
PATCH_FUNC(0x836e9e40, word(0xaa0003e9), body(0x26937324d6c95aa8), aapcs, none, job_tell_group, as(x0, job)) {
    hr_host_job_tell_group(GP(job));
}
PATCH_FUNC(0x801b52d0, word(0xd503237f), body(0x20dfb6f40eff7575), aapcs, none, job_release_handle, as(x0, job)) {
    hr_host_job_release_handle(GP(job));
}
PATCH_FUNC(0x801b6ed0, word(0xd503237f), body(0x53744c18ac6f3a69), aapcs, w0, job_function_group_tell, as(x0, group),
           as(x1, info)) {
    return hr_host_job_function_group_tell(GP(group), GP(info));
}
PATCH_FUNC(0x83bb8da0, word(0xf9400408), body(0xabb600c735f3d318), aapcs, w0, job_member_group_tell, as(x0, group),
           as(x1, info)) {
    return hr_host_job_member_group_tell(GP(group), GP(info));
}
PATCH_FUNC(0x81144d30, word(0xd503237f), body(0xb2cdc2378331659e), aapcs, w0, resource_count_ring_drain, as(x0, info)) {
    return hr_host_resource_count_ring_drain(GP(info));
}
PATCH_FUNC(0x81144f10, word(0xf941c808), body(0x7f4b5f09135f8e97), aapcs, w0, resource_unit_count_queued, as(x0, unit)) {
    return hr_host_resource_unit_count_queued(GP(unit));
}
/* The units' second jobs, run by the "ARes Compose" threads (engine JobThreads of the second queue, mgr +0xa8): the
   group's function (mgr +0x248) gives the message's unit to f_836e6ca0, which makes its resource (f_836e50d0, the part
   of resource_unit_finish after its gate) under its pack (the ThreadLocalArchiveSetter scope f_8080bec0/f_8080bdf0) */
PATCH_FUNC(0x836db430, word(0xf9400000), body(0x99930a476cdaef92), aapcs, w0, resource_second_job_of_tag, as(x0, info)) {
    return hr_host_resource_second_job_of_tag(GP(info));
}
PATCH_FUNC(0x836e6ca0, word(0xd503237f), body(0x389bc15398af8e5d), aapcs, w0, resource_unit_run_second_job, as(x0, unit)) {
    return hr_host_resource_unit_run_second_job(GP(unit));
}
PATCH_FUNC(0x836e50d0, word(0xd503237f), body(0x6077b4008e75f03f), aapcs, w0, resource_unit_make, as(x0, unit),
           as(x1, heap)) {
    return hr_host_resource_unit_make(GP(unit), GP(heap));
}
PATCH_FUNC(0x8080bec0, word(0xf9400008), body(0x00f4cb16435b3238), aapcs, none, thread_pack_scope_enter, as(x0, scope),
           as(x1, pack)) {
    hr_host_thread_pack_scope_enter(GP(scope), GP(pack));
}
PATCH_FUNC(0x8080bdf0, word(0xd503237f), body(0x7c4e60c83a78aad1), aapcs, none, thread_pack_scope_leave, as(x0, scope)) {
    hr_host_thread_pack_scope_leave(GP(scope));
}
PATCH_FUNC(0x801b2640, word(0xd503237f), body(0xfae6b668e2641ed1), aapcs, none, thread_pack_release, as(x0, packs)) {
    hr_host_thread_pack_release(GP(packs));
}
/* The resource manager's member function groups (libs/src/engine/engine_ResourceMgr.cpp): their virtual 0 is the member
   group's Tell with the manager's members inlined (the load job's, the "ClearCaches" job's); those members, the free
   ring's drain, the unloads' queue, the unit table's lookup, the count ring's drain and the units' rings' push */
PATCH_FUNC(0x801b9180, word(0xd503237f), body(0xba48b07b5a25f3b9), aapcs, w0, resource_load_group_tell, as(x0, group),
           as(x1, info)) {
    return hr_host_job_member_group_tell(GP(group), GP(info));
}
PATCH_FUNC(0x836db800, word(0xd503237f), body(0x63a6405bb03d30f6), aapcs, w0, resource_mgr_run_load_job, as(x0, mgr),
           as(x1, info)) {
    return hr_host_res_mgr_run_load_job(GP(mgr), GP(info));
}
PATCH_FUNC(0x836db580, word(0xd503237f), body(0x169f765648a3f31e), aapcs, w0, resource_mgr_clear_caches, as(x0, mgr),
           as(x1, info)) {
    return hr_host_res_mgr_clear_caches(GP(mgr), GP(info));
}
PATCH_FUNC(0x801adae0, word(0xd503237f), body(0x96eb7aa586031d07), aapcs, w0, resource_mgr_count_queued, as(x0, mgr)) {
    return hr_host_res_mgr_count_queued(GP(mgr));
}
PATCH_FUNC(0x801b4630, word(0xf9427408), body(0x2d59a2ff3f8bde4b), aapcs, none, resource_mgr_drain_free_units, as(x0, mgr)) {
    hr_host_res_mgr_drain_free_units(GP(mgr));
}
PATCH_FUNC(0x801c0500, word(0xf9428808), body(0x48c33951f086e18d), aapcs, none, resource_mgr_submit_unloads, as(x0, mgr)) {
    hr_host_res_mgr_submit_unloads(GP(mgr));
}
PATCH_FUNC(0x836dc260, word(0xf940002b), body(0x26bfc9a3e96f1f63), aapcs, w0, resource_mgr_find_unit_table, as(x0, mgr),
           as(x1, path)) {
    return (uint32_t)hr_host_res_mgr_find_unit_table(GP(mgr), GP(path));
}
PATCH_FUNC(0x801bd840, word(0xb4000561), body(0x9e01b246a5d9cd74), aapcs, w0, resource_unit_ring_push, as(x0, ring),
           as(x1, value), as(w2, fails_when_full)) {
    return hr_host_res_unit_ring_push(GP(ring), value, fails_when_full);
}

/* The units' holders and release (libs/src/engine/engine_ResourceUnit.cpp), the units' trees' erase
   (libs/src/engine/engine_UnitTree.cpp, its balance inlined) and a thread's object of a table */
PATCH_FUNC(0x801bb5c0, word(0xd503237f), body(0xcffae762904dff1b), aapcs, none, unit_tree_erase, as(x0, root), as(x1, node),
           as(x2, tree)) {
    hr_host_unit_tree_erase(GP(root), GP(node), GP(tree));
}
PATCH_FUNC(0x801b50c0, word(0xd503237f), body(0x32db3851a76b802f), aapcs, w0, resource_unit_change_holders, as(x0, unit),
           as(w1, count)) {
    return hr_host_res_unit_change_holders(GP(unit), (int32_t)count);
}
PATCH_FUNC(0x801bc650, word(0xd503237f), body(0xbe83c0f1cfb432e5), aapcs, none, resource_mgr_queue_unit_release, as(x0, mgr),
           as(x1, unit)) {
    hr_host_res_mgr_queue_unit_release(GP(mgr), GP(unit));
}
PATCH_FUNC(0x801b3f60, word(0xd503237f), body(0xc1716086d6f36e66), aapcs, x0, thread_context_get, as(x0, table)) {
    return (uint64_t)(uintptr_t)hr_host_thread_context_get(GP(table));
}

/* The units let go (libs/src/engine/engine_UnitUnload.cpp): a unit's resource unloaded and its teardown, off its tree
   when unheld, a cached unit discarded, a source's cache cleared, a unit back in the manager's cache and an allocator
   given back to its source */
PATCH_FUNC(0x80fcabe0, word(0xd503237f), body(0xdb52507dc1803b13), aapcs, w0, resource_source_clear_cache, as(x0, source),
           as(w1, count)) {
    return (uint32_t)hr_host_res_source_clear_cache(GP(source), (int32_t)count);
}
PATCH_FUNC(0x836dca10, word(0xb40009a1), body(0x90814b2a39079c92), aapcs, none, resource_mgr_discard_unit, as(x0, mgr),
           as(x1, unit_ref)) {
    hr_host_res_mgr_discard_unit(GP(mgr), unit_ref ? GP(unit_ref) : NULL);
}
PATCH_FUNC(0x801b90b0, word(0xd503237f), body(0xd1675ea609cfd0e1), aapcs, w0, resource_unit_leave_tree_if_unheld,
           as(x0, unit)) {
    return hr_host_res_unit_leave_tree_if_unheld(GP(unit));
}
PATCH_FUNC(0x801bdae0, word(0xd503237f), body(0x4bb1e4ed70be3779), aapcs, w0, resource_unit_unload, as(x0, unit)) {
    return hr_host_res_unit_unload_resource(GP(unit));
}
PATCH_FUNC(0x801b71b0, word(0xd503237f), body(0x23aab43febbbeab3), aapcs, w0, resource_unit_teardown, as(x0, unit)) {
    return hr_host_res_unit_teardown(GP(unit));
}
PATCH_FUNC(0x801bd480, word(0xd503237f), body(0x4b33f3b67c695f8a), aapcs, none, resource_mgr_cache_unit, as(x0, mgr),
           as(x1, unit)) {
    hr_host_res_mgr_cache_unit(GP(mgr), GP(unit));
}
PATCH_FUNC(0x836d6160, word(0xf9400c08), body(0xd0800d043700d917), aapcs, none, resource_source_release_allocator,
           as(x0, source), as(x1, allocator_ref), as(x2, unit)) {
    hr_host_res_source_release_allocator(GP(source), GP(allocator_ref), unit ? GP(unit) : NULL);
}

/* The units readied and read (libs/src/engine/engine_UnitLoad.cpp): the units' load jobs' group function (the count ring
   drained, the unit's file's size and allocator), the size tables' lookup, a unit's allocator from a source, a source's
   cache reclaimed for it (engine_UnitUnload.cpp), the file's size and find through the pack or a device, the paths a file
   is tried at and the unit's read; the listener's own source pick. The path calls' functions (the device's and the
   pack's reads) and sead's heap creates are the game's */
PATCH_FUNC(0x801b6840, word(0xd503237f), body(0xba62c1f9e6d9c44a), aapcs, w0, resource_mgr_prepare_unit_load, as(x0, info)) {
    return hr_host_res_mgr_prepare_unit_load(GP(info));
}
PATCH_FUNC(0x801b6340, word(0xd503237f), body(0x5d8e2e0c877465fa), aapcs, none, resource_mgr_find_file_size, as(x0, mgr),
           as(x1, hit), as(x2, query)) {
    hr_host_res_mgr_find_file_size(GP(mgr), GP(hit), GP(query));
}
PATCH_FUNC(0x836e3d30, word(0xf9400029), body(0x829fcb8761d4a887), aapcs, w0, resource_file_size_table_find, as(x0, table),
           as(x1, path)) {
    return (uint32_t)hr_host_res_file_size_table_find(GP(table), GP(path));
}
PATCH_FUNC(0x801b6d70, word(0xd503237f), body(0x1428f9b8aa287dce), aapcs, x0, resource_mgr_allocate_unit_memory, as(x0, mgr),
           as(x1, desc)) {
    return (uint64_t)(uintptr_t)hr_host_res_mgr_allocate_unit_memory(GP(mgr), GP(desc));
}
PATCH_FUNC(0x836d5cd0, word(0xf9400c08), body(0x919885a1078cdf82), aapcs, x0, resource_source_make_allocator, as(x0, source),
           as(w1, heap_kind), as(x2, size), as(x3, name), as(w4, direction), as(x5, unit)) {
    return (uint64_t)(uintptr_t)hr_host_res_source_make_allocator(GP(source), heap_kind & 0xff, size, GP(name), (int32_t)direction,
                                                                  unit ? GP(unit) : NULL);
}
PATCH_FUNC(0x836d5f30, word(0xd503237f), body(0x8de5f98edb17c36f), aapcs, w0, resource_source_reclaim, as(x0, source), as(x1, size)) {
    return hr_host_res_source_reclaim(GP(source), size);
}
PATCH_FUNC(0x801b61a0, word(0xd503237f), body(0x311aca2ae897ddb0), aapcs, x0, resource_unit_read_file_size, as(x0, unit)) {
    return hr_host_res_unit_read_file_size(GP(unit));
}
PATCH_FUNC(0x801b23b0, word(0x39403008), body(0x1c064a6f7b7d289c), aapcs, w0, resource_unit_find_file, as(x0, unit)) {
    return hr_host_res_unit_find_file(GP(unit));
}
PATCH_FUNC(0x836e5fe0, word(0xd503237f), body(0xe435ce4af5f92c76), aapcs, none, resource_unit_try_paths, as(x0, unit), as(x1, path),
           as(w2, in_pack), as(x3, call)) {
    hr_host_res_unit_try_paths(GP(unit), GP(path), in_pack, GP(call));
}
PATCH_FUNC(0x801b7d30, word(0xd503237f), body(0x178c85bef9279710), aapcs, w0, resource_unit_load, as(x0, unit), as(x1, arg)) {
    return hr_host_res_unit_load(GP(unit), arg ? GP(arg) : NULL);
}
PATCH_FUNC(0x83badcb0, word(0x39404029), body(0x8ab4f1e0aae2a876), aapcs, x0, resource_listener_find_source, as(x0, listener),
           as(x1, query)) {
    return (uint64_t)(uintptr_t)hr_host_res_listener_find_own_source(GP(listener), GP(query));
}
