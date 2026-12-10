// The drawing helpers' entry points (docs/graphics/seam/frame-spine.md)
#include "hr_host.h"

#include "agl/agl_DynamicTexturePlaces.h"

extern "C" __attribute__((visibility("default"))) void hr_host_spine_texture_places_present(void) {
    agl::GetDynamicTexturePlaces().BeginPresent();
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_texture_places(hr_texture_places* out) {
    const agl::DynamicTexturePlaces::Counts c = agl::GetDynamicTexturePlaces().GetCounts();
    *out = {c.allocations, c.placed, c.slotsMade, c.evicted, c.outside, c.parked, c.givenAgain, c.released, c.stolen,
            c.slotSize, c.peakSlotSize, c.rangeSize, c.backedSize, c.peakHeldSize, c.slots, c.usedSlots, c.parkedNow};
}
