/* The game's names for its image (runtime/patch.h; docs/patches.md, "Name the image"): data at fixed addresses
   (IMAGE_DATA), lifted functions (IMAGE_FN) and the vtables of the objects the patches call into (GUEST_VTABLE). The
   lift reads this file (game.toml image_symbols) and defines each name at its address; C and C++ include it. One
   declaration a name, at file scope: no include guard (#pragma once), no #if. */
#pragma once
#include <stdint.h>
#include "patch.h"

/* the object whose +0x1e8 is the scene (docs/graphics/fluid.md, sky.md: [[g_84c9e740]+0x1e8]; 0x84c9e740 is its GOT
   slot): a guest pointer */
IMAGE_DATA(0x84e5e258, uint64_t, g_scene_owner);

/* agl::UniformBlock's vtable +0x28 (the alignment, 0x100), as the blocks' vtables hold it */
IMAGE_FN(0x8002a580, f_ubo_alignment_get);

/* the layer phase's queue items (games/oot/patches/layer_ahead.c): the scheduler runs [[item] + 0x10](item) */
GUEST_VTABLE(JobItem, slot(0x10, none, run));
IMAGE_DATA(0x84c227d0, const JobItemVt, job_item_vtbl_scheduler);   /* job_scheduler_sibling at +0x10 */
