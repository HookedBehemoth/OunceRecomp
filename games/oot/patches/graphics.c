/* Game patch: the graphics settings the game itself draws by (libs/include/ounce/ounce_Settings.h): the sun's shadow resolution
   (shadow_resolution), the local lights' (local_shadow_resolution, applied in libs), the field of view, bloom and
   depth of field. Each is read from the store where it is used, so a change from the Options screen applies at
   the next frame; a shadow resolution above the boot one waits for the next start (below). The defaults are the game's
   own picture.

   The sun shadow: its three cascades are one array target, as large as the shadow object's size. libs writes the
   object's size table (gsys::SunShadowQuality) with the scale from here.

   The field of view: camera_view_loop copies the main camera's vertical angle (+0x13c) to its projection (+0xa0) and
   takes its half's sine, cosine and tangent. The angle just loaded is widened so that the tangent of its half is
   scaled. Culling reads the same projection, so what is drawn follows. Only the main camera goes through there.

   Bloom and depth of field: libs asks frame_spine.c (is_bloom_wanted, is_depth_of_field_wanted). */
#include "patches.h"
#include "hos.h"
#include <math.h>
#include <stdint.h>

/* The two shadow resolutions' scales (50%|100%|200%|400%). The render-target pool is sized at boot for the boot choice
   (oot_shadow_pool_extra), so a larger choice waits for the next start, as render_scale does: the scale used is the
   chosen one up to the boot one. The game's allocator has no way out of a full pool: at a 1920x1080 output (512 MB)
   with both at 400%, the allocator read through a null block for the sun's array (lr 0x80669534) and the game stopped. */
static const float resolution_scales[] = {0.5f, 1.0f, 2.0f, 4.0f};
static int resolution_boot(setting_id id) {
    static int boot[2] = {-1, -1};
    int *b = &boot[id == SET_LOCAL_SHADOW_RESOLUTION];
    if (*b < 0) *b = (int)setting_int(id);
    return *b;
}
static int resolution_choice(setting_id id) {
    const int64_t k = setting_int(id), boot = resolution_boot(id);
    if (k < 0 || k > 3) hos_fatal(NULL, "graphics: setting %d has no choice %lld", (int)id, (long long)k);
    return k < boot ? (int)k : boot;
}
static float resolution_scale(setting_id id) { return resolution_scales[resolution_choice(id)]; }

/* (oot_probes.c, at the pool's configuration) the bytes the boot choices add to the game's render-target pool over the
   game's own shadows: the sun's array at the table's largest size (2200, three D16 layers), and four local maps of D32F
   (the most seen at once, Kokiri Forest: three), the game's largest 2432 against its scaled class (at most 4096) */
uint64_t oot_shadow_pool_extra(void) {
    const float sun = resolution_scales[resolution_boot(SET_SHADOW_RESOLUTION)];
    const float local = resolution_scales[resolution_boot(SET_LOCAL_SHADOW_RESOLUTION)];
    uint64_t extra = 0;
    if (sun > 1.0f) {
        uint64_t w = (uint64_t)(2200 * sun);
        w = w > 8192 ? 8192 : w;
        extra += (w * w - 2200ull * 2200) * 2 * 3;
    }
    if (local > 1.0f) {
        uint64_t w = (uint64_t)(2432 * local);
        w = w > 4096 ? 4096 : w;
        extra += (w * w - 2432ull * 2432) * 4 * 4;
    }
    return (extra + 0xfffff) & ~0xfffffull;
}

/* ---- the sun shadow */

float oot_sun_shadow_scale(void) { return resolution_scale(SET_SHADOW_RESOLUTION); }   /* (libs) */

/* ---- the local lights' shadows (libs' size classes take the scale) */
float oot_local_shadow_scale(void) { return resolution_scale(SET_LOCAL_SHADOW_RESOLUTION); }

/* ---- the field of view */
/* camera_view_loop: the main camera's vertical angle, just loaded (ldr s0, [x19, #0x13c]) */
PATCH_AT(0x804e52f8, word(0xbd413e60), after, s0, oot_fov_widen, as(s0, fovy)) {
    static const float scale[] = {0.8f, 0.9f, 1.0f, 1.1f, 1.2f, 1.3f, 1.4f};
    const int64_t k = setting_int(SET_FIELD_OF_VIEW);
    if (k < 0 || k > 6) hos_fatal(NULL, "graphics: field_of_view has no choice %lld", (long long)k);
    if (k == 2) return fovy;
    const float wide = 2.0f * atanf(tanf(fovy * 0.5f) * scale[k]);
    return wide < 3.0f ? wide : 3.0f;
}

