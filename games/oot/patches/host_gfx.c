/* OoT replacement seam for graphics work owned by the host. Stage 1 exposes a semantic UI submit; no NVN records are
   emitted by this module and there is deliberately no fallback to the translated list path. */
#include "host_gfx_runtime.h"
#include "patches.h"
#include "hos.h"

static int oot_host_ui_decode(uint64_t layer, HostGfxUiBatch *batch) {
    /* Stage 1: the layer pointer is not handed to the renderer. Decoding real OoT pane items is the next patch, and it
       must populate a fully owned batch before submission. This function currently rejects incomplete replacement. */
    (void)layer;
    (void)batch;
    return 0;
}

uint64_t oot_host_ui_layer(uint64_t layer) {
    HostGfxUiBatch batch;
    if (oot_host_ui_decode(layer, &batch)) host_gfx_ui_submit(&batch);
    else hos_fatal(NULL, "host graphics: OoT UI layer reached before migration");
    return 0;
}
