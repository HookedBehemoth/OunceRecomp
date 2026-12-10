/* Game patch: agl's DynamicTextureAllocator of the translated frame (docs/graphics/seam/frame-spine.md); the drawing
   helpers are libs' (GUEST_REPLACE in libs/include/agl) */
#include "hos.h"
#include "os.h"
#include "patches.h"
#include <string.h>
#include "image_symbols.h"
#include "renderer.h"
#include "../../../hrhost/hr_host.h"


/* ---- agl's DynamicTextureAllocator (frame_spine.c says who owns the transient textures) */
uint64_t dta_alloc_libs(uint64_t caller, uint64_t dta, uint64_t holder, uint64_t desc, uint64_t flags);
extern volatile int64_t nvn_texture_inits, nvn_texture_inits_dta;
PATCH_FUNC(0x8005ed00, word(0xd503237f), body(0xa0d86942ab307816), aapcs, x0, spine_dta_alloc,
           as(x0, dta), as(x1, holder), as(x2, desc), as(x3, flags), as(x30, lr)) {
    return dta_alloc_libs(lr, dta, holder, desc, flags);
}
/* (hooks.c, at each present) libs' places: a line every 600 presents, with the figures of rt_slots.c's */
void dta_frame(void) {
    static int64_t present, last_present, last_inits, last_dta_inits;
    static hr_texture_places last;
    hr_host_spine_texture_places_present();
    if (++present % 600) return;
    hr_texture_places t;
    hr_host_spine_texture_places(&t);
    const int64_t inits = nvn_texture_inits, dta_inits = nvn_texture_inits_dta;
    const double frames = (double)(present - last_present);
#define PER_FRAME(field) ((double)(t.field - last.field) / frames)
#define MB(field) ((unsigned long long)(t.field >> 20))
#define ALL(field) ((unsigned long long)t.field)
    hos_log("rt slots: libs, %u slots (%u busy), %llu MB (peak %llu) of %llu; a frame: %.1f allocs, %.1f placed, %.2f slots made, %.1f texture "
            "inits (%.1f by the allocator) | all: %llu slots made, %llu evicted, %llu targets outside the slots; parking: %u parked, %llu "
            "parked in all, %llu handed back, %llu released, %llu slots taken from parked entries; %llu MB held at a present at most since "
            "the last line, %llu MB backed", t.slots, t.used_slots, MB(slot_size), MB(peak_slot_size), MB(range_size), PER_FRAME(allocations),
            PER_FRAME(placed), PER_FRAME(slots_made), (double)(inits - last_inits) / frames, (double)(dta_inits - last_dta_inits) / frames,
            ALL(slots_made), ALL(evicted), ALL(outside), t.parked_now, ALL(parked), ALL(given_again), ALL(released), ALL(stolen),
            MB(peak_held_size), MB(backed_size));
#undef PER_FRAME
#undef MB
#undef ALL
    last = t, last_present = present, last_inits = inits, last_dta_inits = dta_inits;
}

