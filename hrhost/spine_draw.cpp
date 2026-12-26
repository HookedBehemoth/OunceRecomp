// The drawing helpers' entry points (docs/graphics/seam/frame-spine.md)
#include "hr_host.h"

#include "agl/agl_DynamicTexturePlaces.h"

void hr_host_spine_texture_places_present(void) {
    agl::GetDynamicTexturePlaces().BeginPresent();
}
