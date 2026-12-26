/* Game patch: agl's DynamicTextureAllocator of the translated frame (docs/graphics/seam/frame-spine.md); the drawing
   helpers are libs' (GUEST_REPLACE in libs/include/agl) */
#include "hos.h"
#include "os.h"
#include "patches.h"
#include <string.h>
#include "image_symbols.h"
#include "renderer.h"
#include "../../../hrhost/hr_host.h"

uint64_t dta_alloc_libs(uint64_t caller, uint64_t dta, uint64_t holder, uint64_t desc, uint64_t flags);
PATCH_FUNC(0x8005ed00, word(0xd503237f), body(0xa0d86942ab307816), aapcs, x0, spine_dta_alloc,
           as(x0, dta), as(x1, holder), as(x2, desc), as(x3, flags), as(x30, lr)) {
    return dta_alloc_libs(lr, dta, holder, desc, flags);
}
