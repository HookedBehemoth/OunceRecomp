/* The game's counters that add the frame step, or the step times a whole number, cut to whole frames
   (libs/src/ounce/ounce_FrameWhole.cpp): the lifter's Value probes at their conversions. */
#include "hos.h"
#include "ounce/ounce_FrameWhole.h"

PATCH_AT(0x80a88300, word(0x1e38000c), instead, w12, hos_frame_whole, as(add(x19, 864), at), as(s0, amount)) {   /* fcvtzs w12, s0 */
    return hos_frame_whole_of(at, amount);
}
PATCH_AT_SITE(0x800675f8, word(0x1e380009), instead, w9, hos_frame_whole, x21, s0);   /* fcvtzs w9, s0 */
