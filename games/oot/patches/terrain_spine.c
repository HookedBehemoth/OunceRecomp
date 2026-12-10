/* Game patch: the terrain of the translated frame (libs/docs/tera.md): libs' code (libs/src/tera) draws it
   instead of the game's. Off: the game's own functions */
#include "hos.h"
#include "patches.h"
#include "os.h"
#include "../../../hrhost/hr_host.h"

GUEST_FN(0x83c61f40, none, read_lock_acquire, as(x0, void *, lock));   /* nn::os::AcquireReadLock, ReleaseReadLock */
GUEST_FN(0x83c61f50, none, read_lock_release, as(x0, void *, lock));



/* A shape of the terrain's model in a render job */
PATCH_FUNC(0x80435bc0, word(0xd503237f), body(0x38d38aeb92ea969d), aapcs, none, terrain_draw, as(x0, drawable), as(x1, view), as(x2, args)) {
    static volatile int32_t n;
    if (os_atomic_inc(&n) == 1) hos_log("terrain: libs' drawer runs");
    hr_host_spine_terrain_draw(GP(drawable), (uint32_t)view, GP(args));
}
/* The block of a view of a terrain scene. A scene with a writer of its own (none is known) stays the game's */
PATCH_FUNC(0x80a33ad0, word(0xd503237f), body(0xf6c766b93df75914), aapcs, none, terrain_view_block, orig, as(x0, scene), as(w1, view), as(w2, all_copies)) {
    const int done = hr_host_spine_terrain_view_block(GP(scene), (uint32_t)view, (uint32_t)all_copies);
    static volatile int32_t n;
    if (os_atomic_inc(&n) == 1) hos_log("terrain: a view block is written, by %s", done ? "libs" : "the game");
    if (!done) guest_orig(orig, scene, view, all_copies);
}


/* The same block's values of the frame: the eye, the time, what the system asks for. It writes the whole block first, when that is out of date */
PATCH_FUNC(0x8068eee0, word(0xb9400008), body(0xa48249c2d460b290), aapcs, none, terrain_view_frame, orig, as(x0, scene), as(w1, view)) {
    void *lock = hr_host_spine_terrain_view_frame_lock(GP(scene));
    static volatile int32_t n;
    if (lock && os_atomic_inc(&n) == 1) hos_log("terrain: a view block's frame values are written, by libs");
    if (lock) {
        read_lock_acquire(lock);
        hr_host_spine_terrain_view_frame(GP(scene), (uint32_t)view);
        read_lock_release(lock);
    } else {
        guest_orig(orig, scene, view);
    }
}

/* A view's update: its distances, the tiles it keeps loaded, the choice of its tiles */
PATCH_FUNC(0x80a3bbd0, word(0xd503237f), body(0x49d20d98c1859676), aapcs, w0, terrain_view_update, orig, as(s0, range_scale), as(x0, view), as(x1, scene), as(x2, eye)) {
    const int changed = hr_host_spine_terrain_view_update(range_scale, GP(view), GP(scene), GP(eye));
    static volatile int32_t n;
    if (os_atomic_inc(&n) == 1) hos_log("terrain: a view is updated, by %s", changed >= 0 ? "libs" : "the game");
    if (changed >= 0) return (uint32_t)changed;
    return (uint32_t)guest_orig(orig, view, scene, eye);
}
