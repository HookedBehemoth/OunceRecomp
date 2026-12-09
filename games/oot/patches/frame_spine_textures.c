/* Game patch: the texture manager (agl's TextureResourceMgr) is libs' (libs/src/agl/agl_TextureRequest.cpp,
   agl_TextureData.cpp; work/handover/texture-manager.md). texres_request answers in two registers (the texture and its
   status), so each of its 18 calls is replaced, not the function (a site of a row cannot share its io); its callees
   (texres_register_file, texres_fallback_alias) are reached by nothing else. texres_acquire and texres_release are
   replaced whole. */
#include "hos.h"
#include "os.h"
#include "patches.h"
#include "image_symbols.h"
#include "../../../hrhost/hr_host.h"

/* texres_request(mgr, request, flags) at each call: x0 the texture, x1 its status */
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
PATCH_AT(0x80380410, word(0x94091624), instead, x0, spine_texres_request_80380410, guest(computed), x0, x1, w2, io(x1)) {   /* g3d_res_bind_textures+0x1e0 */
    return texres_request(x0, x1, w2, &io->x1);
}
PATCH_AT(0x80380460, word(0x94091610), instead, x0, spine_texres_request_80380460, guest(computed), x0, x1, w2, io(x1)) {   /* g3d_res_bind_textures+0x230 */
    return texres_request(x0, x1, w2, &io->x1);
}
PATCH_AT(0x83ad1de4, word(0x972bcfaf), instead, x0, spine_texres_request_83ad1de4, guest(computed), x0, x1, w2, io(x1)) {   /* texres_bind_anim_texture+0x154 */
    return texres_request(x0, x1, w2, &io->x1);
}
PATCH_AT(0x83ad1e2c, word(0x972bcf9d), instead, x0, spine_texres_request_83ad1e2c, guest(computed), x0, x1, w2, io(x1)) {   /* texres_bind_anim_texture+0x19c */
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
PATCH_AT(0x83ad1a10, word(0x972bd0a4), instead, x0, spine_texres_request_83ad1a10, guest(computed), x0, x1, w2, io(x1)) {   /* f_83ad18e0+0x130 */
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
