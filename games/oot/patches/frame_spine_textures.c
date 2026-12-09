/* Game patch: the texture manager (agl's TextureResourceMgr and TextureDataMgr) is libs' (libs/src/agl/agl_TextureRequest.cpp,
   agl_TextureData.cpp, agl_TextureReplace.cpp, agl_TextureDataMgrInit.cpp, agl_TextureRetry.cpp). texres_request answers in two registers (the texture and its
   status), so each of its calls is replaced, not the function (a site of a row cannot share its io); its callees
   (texres_register_file, texres_fallback_alias) are reached by nothing else. texres_acquire and texres_release are
   replaced whole. */
#include "hos.h"
#include "os.h"
#include "patches.h"
#include "image_symbols.h"
#include "../../../hrhost/hr_host.h"

/* texres_request(mgr, request, flags) at each call: x0 the texture, x1 its status (the calls in g3d_res_bind_textures and
   texres_bind_anim_texture are not patched: both functions are replaced whole, below) */
static uint64_t texres_request(uint64_t mgr, uint64_t req, uint32_t flags, uint64_t *status) {
    uint32_t s = 0;
    void *texture = hr_host_spine_texres_request(GP(mgr), GP(req), flags, &s);
    *status = s;
    return (uint64_t)(uintptr_t)texture;
}
PATCH_AT(0x833972e8, word(0x9748ba6e), instead, x0, spine_texres_request_833972e8, guest(computed), x0, x1, w2, io(x1)) {   /* f_83397280+0x68 */
    return texres_request(x0, x1, w2, &io->x1);
}
PATCH_AT(0x83397310, word(0x9748ba64), instead, x0, spine_texres_request_83397310, guest(computed), x0, x1, w2, io(x1)) {   /* f_83397280+0x90 */
    return texres_request(x0, x1, w2, &io->x1);
}
PATCH_AT(0x83397444, word(0x9748ba17), instead, x0, spine_texres_request_83397444, guest(computed), x0, x1, w2, io(x1)) {   /* f_83397280+0x1c4 */
    return texres_request(x0, x1, w2, &io->x1);
}
PATCH_AT(0x83397664, word(0x9748b98f), instead, x0, spine_texres_request_83397664, guest(computed), x0, x1, w2, io(x1)) {   /* f_83397280+0x3e4 */
    return texres_request(x0, x1, w2, &io->x1);
}
PATCH_AT(0x803fb0a4, word(0x94072aff), instead, x0, spine_texres_request_803fb0a4, guest(computed), x0, x1, w2, io(x1)) {   /* f_803fb030+0x74 */
    return texres_request(x0, x1, w2, &io->x1);
}
PATCH_AT(0x805c56fc, word(0x94000169), instead, x0, spine_texres_request_805c56fc, guest(computed), x0, x1, w2, io(x1)) {   /* f_805c5690+0x6c */
    return texres_request(x0, x1, w2, &io->x1);
}
PATCH_AT(0x80843f60, word(0x97f60750), instead, x0, spine_texres_request_80843f60, guest(computed), x0, x1, w2, io(x1)) {   /* f_80843f20+0x40 */
    return texres_request(x0, x1, w2, &io->x1);
}
PATCH_AT(0x80c4ef48, word(0x97e5db56), instead, x0, spine_texres_request_80c4ef48, guest(computed), x0, x1, w2, io(x1)) {   /* bake_records_textures_request+0x118 */
    return texres_request(x0, x1, w2, &io->x1);
}
PATCH_AT(0x81154f54, word(0x97d1c353), instead, x0, spine_texres_request_81154f54, guest(computed), x0, x1, w2, io(x1)) {   /* f_81154da0+0x1b4 */
    return texres_request(x0, x1, w2, &io->x1);
}
PATCH_AT(0x831def94, word(0x974f9b43), instead, x0, spine_texres_request_831def94, guest(computed), x0, x1, w2, io(x1)) {   /* texres_request_retry_dummy+0x264 */
    return texres_request(x0, x1, w2, &io->x1);
}
PATCH_AT(0x831f8c3c, word(0x974f3419), instead, x0, spine_texres_request_831f8c3c, guest(computed), x0, x1, w2, io(x1)) {   /* texdata_snapshot_textures+0x61c */
    return texres_request(x0, x1, w2, &io->x1);
}
PATCH_AT(0x83ad3318, word(0x972bca62), instead, x0, spine_texres_request_83ad3318, guest(computed), x0, x1, w2, io(x1)) {   /* f_83ad2f00+0x418 */
    return texres_request(x0, x1, w2, &io->x1);
}
PATCH_AT(0x83ad4744, word(0x972bc557), instead, x0, spine_texres_request_83ad4744, guest(computed), x0, x1, w2, io(x1)) {   /* f_83ad46f0+0x54 */
    return texres_request(x0, x1, w2, &io->x1);
}

/* texres_acquire(textures, description, key, listener, result) */
PATCH_FUNC(0x8051d560, word(0xd503237f), body(0xc80c9d87cd570bd6), aapcs, x0, spine_texres_acquire, as(x0, textures), as(x1, description),
           as(x2, key), as(x3, listener), as(x4, result)) {
    return (uint64_t)(uintptr_t)hr_host_spine_texres_acquire(GP(textures), GP(description), GP(key), listener ? GP(listener) : NULL,
                                                             result ? (int32_t *)GP(result) : NULL);
}
/* texres_release(textures, key, listener) */
PATCH_FUNC(0x80517d80, word(0xd503237f), body(0x3ab9e536ac70a7b8), aapcs, w0, spine_texres_release, as(x0, textures), as(x1, key), as(x2, listener)) {
    return (uint32_t)hr_host_spine_texres_release(GP(textures), GP(key), listener ? GP(listener) : NULL);
}

/* texres_init(mgr, arg): gfx_system_init's */
PATCH_FUNC(0x809ee0f0, word(0xd503237f), body(0xb3913c7107936882), aapcs, none, spine_texres_init, as(x0, mgr), as(x1, arg)) {
    hr_host_spine_texres_init(GP(mgr), GP(arg));
}
/* g3d_res_bind_textures(mgr, arg): 1, or 0 after the rollback */
PATCH_FUNC(0x80380230, word(0xd503237f), body(0x665c9ed6f8077c7d), aapcs, w0, spine_texres_bind, as(x0, mgr), as(x1, arg)) {
    return hr_host_spine_texres_bind(GP(mgr), GP(arg));
}
/* texres_bind_anim_texture(mgr, anim, index, file, listener, second, arg40, dummy owner) */
PATCH_FUNC(0x83ad1c90, word(0xd503237f), body(0xbdc83e52c0f47d98), aapcs, w0, spine_texres_bind_anim, as(x0, mgr), as(x1, anim), as(w2, index),
           as(x3, file), as(x4, listener), as(w5, second), as(x6, arg40), as(x7, owner)) {
    return hr_host_spine_texres_bind_anim(GP(mgr), GP(anim), (int32_t)index, GP(file), listener ? GP(listener) : NULL, second, arg40, owner);
}
/* g3d_res_unbind_textures(mgr, arg, bound): bound unsigned (-1: all) */
PATCH_FUNC(0x806db9c0, word(0xd503237f), body(0x6083f10bbe9cd4e5), aapcs, none, spine_texres_unbind, as(x0, mgr), as(x1, arg), as(w2, bound)) {
    hr_host_spine_texres_unbind(GP(mgr), GP(arg), bound);
}
/* texres_anim_texture_release(mgr, anim, index, file, listener) */
PATCH_FUNC(0x83ad1ea0, word(0xd503237f), body(0x913d40c635a552e0), aapcs, none, spine_texres_anim_release, as(x0, mgr), as(x1, anim), as(w2, index),
           as(x3, file), as(x4, listener)) {
    hr_host_spine_texres_anim_release(GP(mgr), GP(anim), (int32_t)index, GP(file), listener ? GP(listener) : NULL);
}

/* ---- agl::TextureDataMgr: libs (agl_TextureData.cpp, agl_TextureReplace.cpp, agl_TextureDataMgrInit.cpp). Each of the
   manager's functions the game's code still calls is replaced whole; the ones only these call are reached by nothing. Its
   heap compacts on its Compaction thread (libs: agl_HeapCompaction.cpp), the update sending the thread its message; the
   frame update rebinds the textures it moved. ---- */
/* texdata_mgr_create_instance(heap): gfx_system_init's */
PATCH_FUNC(0x80d322a0, word(0xd503237f), body(0x9e760a9f534010ec), aapcs, x0, spine_texdata_create_instance, as(x0, heap)) {
    return (uint64_t)(uintptr_t)hr_host_spine_texdata_create_instance(GP(heap));
}
/* texdata_mgr_delete_instance() */
PATCH_FUNC(0x83536ec0, word(0xf000cb48), body(0xdddd2f39ee80110a), aapcs, none, spine_texdata_delete_instance) {
    hr_host_spine_texdata_delete_instance();
}
/* texdata_mgr_holder_destruct(holder): the holder's destructor (its deleting one calls it) */
PATCH_FUNC(0x83536e30, word(0xb000b748), body(0xc4dce3d7632074c6), aapcs, none, spine_texdata_holder_destruct, as(x0, holder)) {
    hr_host_spine_texdata_holder_destruct(GP(holder));
}
/* texdata_mgr_destruct(mgr) */
PATCH_FUNC(0x83537220, word(0xd503237f), body(0xe01e8359790738d9), aapcs, none, spine_texdata_destruct, as(x0, mgr)) {
    hr_host_spine_texdata_destruct(GP(mgr));
}
/* agl_texture_heap_create(mgr, arg): gfx_system_init's */
PATCH_FUNC(0x80f6c580, word(0xd503237f), body(0xd879562121f32735), aapcs, none, spine_texdata_heap_create, as(x0, mgr), as(x1, arg)) {
    hr_host_spine_texdata_heap_create(GP(mgr), GP(arg));
}
/* texdata_shutdown(mgr) */
PATCH_FUNC(0x83537290, word(0xd503237f), body(0xc665fed7709fbf59), aapcs, none, spine_texdata_shutdown, as(x0, mgr)) {
    hr_host_spine_texdata_shutdown(GP(mgr));
}
/* texdata_cache_reject_per_frame(mgr): gfx_system_update's; 1 when textures were rebound */
PATCH_FUNC(0x80797240, word(0xd503237f), body(0x99d8ac1665d1c349), aapcs, w0, spine_texdata_update, as(x0, mgr)) {
    return hr_host_spine_texdata_update(GP(mgr));
}
/* texdata_evict_all(mgr) */
PATCH_FUNC(0x8079bb50, word(0xd503237f), body(0x731a8f6a794d3672), aapcs, none, spine_texdata_evict_all, as(x0, mgr)) {
    hr_host_spine_texdata_evict_all(GP(mgr));
}
/* texdata_pin_by_key(mgr, key), texdata_unpin_by_key(mgr, key): 1 when the texture is known */
PATCH_FUNC(0x83537f20, word(0xd503237f), body(0x9d13a26b926d402d), aapcs, w0, spine_texdata_pin, as(x0, mgr), as(x1, key)) {
    return hr_host_spine_texdata_pin(GP(mgr), GP(key), 1);
}
PATCH_FUNC(0x83537fc0, word(0xd503237f), body(0xb93ee642d1f9d7ef), aapcs, w0, spine_texdata_unpin, as(x0, mgr), as(x1, key)) {
    return hr_host_spine_texdata_pin(GP(mgr), GP(key), 0);
}
/* texdata_take_texture(mgr, key, listener): shape_list_draw_driver's */
PATCH_FUNC(0x809ef1e0, word(0xd503237f), body(0xa76442b9e65820c9), aapcs, x0, spine_texdata_take, as(x0, mgr), as(x1, key), as(x2, listener)) {
    return (uint64_t)(uintptr_t)hr_host_spine_texdata_take(GP(mgr), GP(key), listener ? GP(listener) : NULL);
}
/* texdata_from_texture_info_caller(mgr, info, key, listener, result) */
PATCH_FUNC(0x809ee850, word(0xd503237f), body(0x5671f9776c42b258), aapcs, x0, spine_texdata_from_info, as(x0, mgr), as(x1, info), as(x2, key),
           as(x3, listener), as(x4, result)) {
    return (uint64_t)(uintptr_t)hr_host_spine_texdata_from_info(GP(mgr), GP(info), GP(key), listener ? GP(listener) : NULL,
                                                                result ? (int32_t *)GP(result) : NULL);
}
/* texdata_from_texture_info_by_name(mgr, info, listener, result): the key of the info's name */
PATCH_FUNC(0x83537810, word(0xd503237f), body(0xd3865c13f44c7667), aapcs, none, spine_texdata_from_info_by_name, as(x0, mgr), as(x1, info), as(x2, listener),
           as(x3, result)) {
    hr_host_spine_texdata_from_info(GP(mgr), GP(info), NULL, listener ? GP(listener) : NULL, result ? (int32_t *)GP(result) : NULL);
}
/* texdata_make_alias(mgr, alias, target, listener, result): the retry's dummy texture */
PATCH_FUNC(0x807974f0, word(0xd503237f), body(0xe13accaaed24785d), aapcs, x0, spine_texdata_make_alias, as(x0, mgr), as(x1, alias), as(x2, target),
           as(x3, listener), as(x4, result)) {
    return (uint64_t)(uintptr_t)hr_host_spine_texdata_make_alias(GP(mgr), GP(alias), GP(target), listener ? GP(listener) : NULL,
                                                                 result ? (int32_t *)GP(result) : NULL);
}
/* texdata_replace_thread(mgr, thread, message): the Replace thread's call */
PATCH_FUNC(0x83537580, word(0xf103205f), body(0x02b15bd557b0b061), aapcs, none, spine_texdata_replace_thread, as(x0, mgr), as(x2, message)) {
    hr_host_spine_texdata_replace_message(GP(mgr), (int64_t)message);
}
/* texheap_compaction_thread(mgr, thread, message): the Compaction thread's call (libs' TextureDataMgr gives the thread its
   code pointer, f_texheap_compaction_thread) */
PATCH_FUNC(0x807da3f0, word(0xd503237f), body(0xf3408a70e29152c1), aapcs, none, spine_texdata_compaction_thread, as(x0, mgr), as(x2, message)) {
    hr_host_spine_texdata_compaction_message(GP(mgr), (int64_t)message);
}
/* texres_retry_thread(mgr, thread, message): the texture manager's retry thread's call (libs' TexResInit gives the thread
   its code pointer, f_texres_retry_thread) */
PATCH_FUNC(0x83ad18e0, word(0xf101945f), body(0xfa901a4fe65b0055), aapcs, none, spine_texres_retry_thread, as(x0, mgr), as(x2, message)) {
    hr_host_spine_texres_retry_message(GP(mgr), (int64_t)message);
}

/* ---- aglTextureDataMgr::CompactibleHeap: libs (libs/src/agl/agl_CompactibleHeap.cpp, agl_HeapCompaction.cpp). Its making,
   its virtual functions (every instance's table is the class's), its blocks' address tables and lookups, its compaction
   (the worker; its steps are reached only from it) and the texture side's calls: each is replaced whole, for the game's
   other heaps as for the manager's. ---- */
/* texheap_compaction_worker(heap, direction, selection, from end, whole range, mode): a step of the heap's compaction (the
   Compaction thread's, the stream managers' and the shutdown's) */
PATCH_FUNC(0x807da480, word(0xd503237f), body(0x48b00d906431d21c), aapcs, x0, spine_texheap_compact, as(x0, heap), as(w1, direction), as(w2, selection),
           as(w3, from_end), as(w4, whole_range), as(w5, mode)) {
    return hr_host_spine_texheap_compact(GP(heap), direction, selection, from_end, whole_range, mode);
}
/* texheap_compactible_create(name, place, record area size, start, size, mode, mover, gpu only) */
PATCH_FUNC(0x80f6dcf0, word(0xd503237f), body(0x25e65cc8cda026ef), aapcs, x0, spine_texheap_create, as(x0, name), as(x1, place), as(x2, records), as(x3, start), as(x4, size), as(w5, mode), as(x6, mover), as(w7, gpu_only)) {
    return (uint64_t)(uintptr_t)hr_host_spine_texheap_create(GP(name), GP(place), records, start, size, mode, mover ? GP(mover) : NULL, gpu_only);
}
/* texheap_calc_record_area_size(blocks, mode, has mover) */
PATCH_FUNC(0x80f6db80, word(0x12001c28), body(0x38ce4c3b0bd8dc8f), aapcs, x0, spine_texheap_calc_record_area_size, as(w0, count), as(w1, mode), as(w2, has_mover)) {
    return hr_host_spine_texheap_calc_record_area_size((int32_t)count, mode, has_mover);
}
/* texheap_destroy(heap): virtual +0x08 */
PATCH_FUNC(0x80dc9e40, word(0xd001f268), body(0xcac14c66c0f15416), aapcs, none, spine_texheap_destroy, as(x0, heap)) {
    hr_host_spine_texheap_destroy(GP(heap));
}
/* texheap_take_block(heap, block, size, offset, alignment, header, locked): virtual +0x18 */
PATCH_FUNC(0x8079a100, word(0xd503237f), body(0x9025c01107b8316f), aapcs, x0, spine_texheap_take_block, as(x0, heap), as(x1, block), as(x2, size), as(x3, offset), as(w4, alignment), as(w5, header), as(w6, locked)) {
    return (uint64_t)(uintptr_t)hr_host_spine_texheap_take_block(GP(heap), GP(block), size, (int64_t)offset, alignment, header, locked);
}
/* texheap_release_record(heap, block): virtual +0x20 */
PATCH_FUNC(0x83498650, word(0x6940a029), body(0x5ca85429d7fe625b), aapcs, none, spine_texheap_release_record, as(x0, heap), as(x1, block)) {
    hr_host_spine_texheap_release_record(GP(heap), GP(block));
}
/* texheap_finalize(heap): virtual +0x28 */
PATCH_FUNC(0x80dc9dc0, word(0xd503237f), body(0xbc3f96013d41e2f4), aapcs, none, spine_texheap_finalize, as(x0, heap)) {
    hr_host_spine_texheap_finalize(GP(heap));
}
/* texheap_reset(heap): virtual +0x30 */
PATCH_FUNC(0x80f6e000, word(0xd503237f), body(0x7795a3be589f9520), aapcs, none, spine_texheap_reset, as(x0, heap)) {
    hr_host_spine_texheap_reset(GP(heap));
}
/* texheap_reset_history(heap): virtual +0x38 */
PATCH_FUNC(0x83538ab0, word(0xf94f9c08), body(0x72b92dbd5f92514a), aapcs, none, spine_texheap_reset_history, as(x0, heap)) {
    hr_host_spine_texheap_reset_history(GP(heap));
}
/* texheap_allocate(heap, size, alignment, header, search, locked): virtual +0x40 */
PATCH_FUNC(0x80799ce0, word(0xd503237f), body(0x3b03e3711bea3ab1), aapcs, x0, spine_texheap_allocate, as(x0, heap), as(x1, size), as(w2, alignment), as(w3, header), as(w4, search), as(w5, locked)) {
    return hr_host_spine_texheap_allocate(GP(heap), size, (int32_t)alignment, header, (int32_t)search, locked);
}
/* texheap_free(heap, address): virtual +0x48 */
PATCH_FUNC(0x80696390, word(0xd503237f), body(0x5d9820bb5413eed8), aapcs, none, spine_texheap_free, as(x0, heap), as(x1, address)) {
    hr_host_spine_texheap_free(GP(heap), address);
}
/* texheap_insert_in_table(heap, block) */
PATCH_FUNC(0x80f6e460, word(0x3940e00b), body(0xef2f7575aa8a5363), aapcs, none, spine_texheap_insert_in_table, as(x0, heap), as(x1, block)) {
    hr_host_spine_texheap_insert_in_table(GP(heap), GP(block));
}
/* texheap_remove_from_table(heap, block) */
PATCH_FUNC(0x83498950, word(0x3940e008), body(0xa9d89374454db78b), aapcs, none, spine_texheap_remove_from_table, as(x0, heap), as(x1, block)) {
    hr_host_spine_texheap_remove_from_table(GP(heap), GP(block));
}
/* texheap_free_block(heap, block): the block it is joined into */
PATCH_FUNC(0x83498c00, word(0xd503237f), body(0xc136f60ca0ebb60b), aapcs, x0, spine_texheap_free_block, as(x0, heap), as(x1, block)) {
    return (uint64_t)(uintptr_t)hr_host_spine_texheap_free_block(GP(heap), GP(block));
}
/* texheap_find_below(heap, table, address, sorted, own slot) */
PATCH_FUNC(0x83498a50, word(0xf94f6c08), body(0x9680900b02874f0f), aapcs, x0, spine_texheap_find_below, as(x0, heap), as(x1, table), as(x2, address), as(w3, sorted), as(w4, own_slot)) {
    return (uint64_t)(uintptr_t)hr_host_spine_texheap_find_below(GP(heap), GP(table), address, sorted, own_slot);
}
/* texheap_find_above(heap, table, address, sorted, own slot) */
PATCH_FUNC(0x8079b0d0, word(0xf94f6c08), body(0xf5b6b0c44e358a2a), aapcs, x0, spine_texheap_find_above, as(x0, heap), as(x1, table), as(x2, address), as(w3, sorted), as(w4, own_slot)) {
    return (uint64_t)(uintptr_t)hr_host_spine_texheap_find_above(GP(heap), GP(table), address, sorted, own_slot);
}
/* texheap_find_block(heap, address) */
PATCH_FUNC(0x8079ac40, word(0xd503237f), body(0xb6e34bab5579734d), aapcs, x0, spine_texheap_find_block, as(x0, heap), as(x1, address)) {
    return (uint64_t)(uintptr_t)hr_host_spine_texheap_find_block(GP(heap), address);
}
/* texheap_count_free_blocks(heap): f_8114dd90's */
PATCH_FUNC(0x83538560, word(0xd503237f), body(0x6933a015cf94a983), aapcs, w0, spine_texheap_count_free_blocks, as(x0, heap)) {
    return (uint32_t)hr_host_spine_texheap_count_free_blocks(GP(heap));
}
/* texheap_block_lock(heap, address) */
PATCH_FUNC(0x807998c0, word(0xd503237f), body(0xe7037522cffadd3a), aapcs, w0, spine_texheap_block_lock, as(x0, heap), as(x1, address)) {
    return hr_host_spine_texheap_block_lock(GP(heap), address);
}
/* texheap_set_locked(heap, address, locked) */
PATCH_FUNC(0x807999d0, word(0xd503237f), body(0xcce951f0378f92de), aapcs, none, spine_texheap_set_locked, as(x0, heap), as(x1, address), as(w2, locked)) {
    hr_host_spine_texheap_set_locked(GP(heap), address, locked);
}
/* texheap_owner_tag(heap, address, owner) */
PATCH_FUNC(0x83538b70, word(0xd503237f), body(0xd22b62324129756b), aapcs, none, spine_texheap_owner_tag, as(x0, heap), as(x1, address), as(w2, owner)) {
    hr_host_spine_texheap_owner_tag(GP(heap), address, owner);
}
/* texheap_describe(heap, memory, address) */
PATCH_FUNC(0x83538d10, word(0xd503237f), body(0xceb5d44fdd28e4c1), aapcs, w0, spine_texheap_describe, as(x0, heap), as(x1, memory), as(x2, address)) {
    return hr_host_spine_texheap_describe(GP(heap), GP(memory), address);
}
/* texheap_lock_move(heap, address) */
PATCH_FUNC(0x807980e0, word(0xd503237f), body(0xc658fefad29f2a03), aapcs, w0, spine_texheap_lock_move, as(x0, heap), as(x1, address)) {
    return hr_host_spine_texheap_lock_move(GP(heap), address);
}
/* texheap_unlock_move(heap, address) */
PATCH_FUNC(0x80797fe0, word(0xd503237f), body(0xfff9734e474297a4), aapcs, none, spine_texheap_unlock_move, as(x0, heap), as(x1, address)) {
    hr_host_spine_texheap_unlock_move(GP(heap), address);
}
/* texmem_free(heap, memory) */
PATCH_FUNC(0x80696330, word(0xd503237f), body(0x17bea4559625a8b0), aapcs, none, spine_texmem_free, as(x0, heap), as(x1, memory)) {
    hr_host_spine_texmem_free(GP(heap), GP(memory));
}
/* texmem_take(to, from) */
PATCH_FUNC(0x83537100, word(0xd503237f), body(0x4235b5f7c812ca67), aapcs, x0, spine_texmem_take, as(x0, to), as(x1, from)) {
    return (uint64_t)(uintptr_t)hr_host_spine_texmem_take(GP(to), GP(from));
}
/* texheap_alloc_slot(texture data, heap, size, alignment) */
PATCH_FUNC(0x80799630, word(0xd503237f), body(0x6727c84ebaef0457), aapcs, w0, spine_texheap_alloc_slot, as(x0, data), as(x1, heap), as(x2, size), as(w3, alignment)) {
    return hr_host_spine_texheap_alloc_slot(GP(data), GP(heap), size, (int32_t)alignment);
}
/* texdata_update_lock(texture data) */
PATCH_FUNC(0x807997a0, word(0xd503237f), body(0x87dad439dcd042b8), aapcs, none, spine_texdata_update_lock, as(x0, data)) {
    hr_host_spine_texdata_update_lock(GP(data));
}
/* texdata_frame_update(mgr): the moved textures rebound (f_8114dd90's too) */
PATCH_FUNC(0x80797da0, word(0xd503237f), body(0x3a3092a0ea503307), aapcs, w0, spine_texdata_frame_update, as(x0, mgr)) {
    return hr_host_spine_texdata_frame_update(GP(mgr));
}
/* texdata_rebind_copy(texture data, pool): texdata_replace_copy's */
PATCH_FUNC(0x807981f0, word(0xd503237f), body(0xd8e8d96c2812b6c3), aapcs, none, spine_texdata_rebind_copy, as(x0, data), as(x1, pool)) {
    hr_host_spine_texdata_rebind_copy(GP(data), GP(pool));
}
