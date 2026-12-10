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



/* ---- agl::TextureDataMgr: libs (agl_TextureData.cpp, agl_TextureReplace.cpp, agl_TextureDataMgrInit.cpp). Each of the
   manager's functions the game's code still calls is replaced whole; the ones only these call are reached by nothing. Its
   heap compacts on its Compaction thread (libs: agl_HeapCompaction.cpp), the update sending the thread its message; the
   frame update rebinds the textures it moved. ---- */
/* texdata_mgr_destruct(mgr) */
PATCH_FUNC(0x83537220, word(0xd503237f), body(0xe01e8359790738d9), aapcs, none, spine_texdata_destruct, as(x0, mgr)) {
    hr_host_spine_texdata_destruct(GP(mgr));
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

/* ---- aglTextureDataMgr::CompactibleHeap: libs (libs/src/agl/agl_CompactibleHeap.cpp, agl_HeapCompaction.cpp). Its making,
   its virtual functions (every instance's table is the class's), its blocks' address tables and lookups, its compaction
   (the worker; its steps are reached only from it) and the texture side's calls: each is replaced whole, for the game's
   other heaps as for the manager's. ---- */
/* texmem_free(heap, memory) */
PATCH_FUNC(0x80696330, word(0xd503237f), body(0x17bea4559625a8b0), aapcs, none, spine_texmem_free, as(x0, heap), as(x1, memory)) {
    hr_host_spine_texmem_free(GP(heap), GP(memory));
}
