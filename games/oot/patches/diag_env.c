/* debug.capture (diagnosis only): the read-back of texdata_serialize_jpg. */
#include "hos.h"
#include <stdlib.h>
#include <string.h>
#include "os.h"
#include "image_symbols.h"

extern volatile int64_t hos_present_count;

/* (debug.capture, diagnosis) texdata_serialize_jpg right after its texdata_copy_to_buffer: the read-back's mean byte */
PATCH_AT(0x80bd1eb0, word(0x71000b7f), after, none, diag_capture, as(x23, buf), as(w27, h)) {
    static int on = -1;
    if (on < 0) on = setting_bool(SET_DBG_CAPTURE);
    if (!on || !buf || !hos_guest_range(buf, (uint64_t)h * 543 * 4)) return;
    const uint8_t *p = (const uint8_t *)GP(buf);
    uint64_t sum = 0, nz = 0, n = (uint64_t)h * 543 * 4;
    for (uint64_t i = 0; i < n; i++) sum += p[i], nz += p[i] != 0;
    hos_log("capture: read back %#llx rows %u: mean byte %.2f, nonzero %llu of %llu", (unsigned long long)buf, h, (double)sum / n,
            (unsigned long long)nz, (unsigned long long)n);
}
