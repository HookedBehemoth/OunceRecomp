// Verified against 0x814e6dc0 .. 0x814e6eb8, 0x835b4c50 .. 0x835b4c68 by line on 2026-11-27: 0 deviations fixed
// (notes: the header)
#include "port/rjr_run_intersect.h"

namespace hr::port {

int32_t rjr_run_intersect(CcsRun* out, const CcsRun* a, const CcsRun* b) {
    const uint32_t sa = a->h00, sb = b->h00;
    const CcsRun* x9 = sa > sb ? b : a;                       // 0x814e6dcc csel hi
    int32_t n = 0;
    if (x9->h02 == 0) goto end;                               // 0x814e6dd4 (n = 0 at 0x814e6ea8)
    {
        const CcsRun* x10 = sa > sb ? a : b;                  // 0x814e6de0
        for (;;) {
            // 0x814e6e28
            if (x10->h02 == 0) goto end;
            const uint32_t e9 = (uint32_t)x9->h00 + x9->h02;
            const uint32_t s10 = x10->h00;
            if (e9 <= s10) {                                  // 0x814e6e40 b.ls: disjoint
                ++x9;                                         // 0x814e6e84 (pre-index)
                const CcsRun* x1 = x9;
                if (x9->h00 > s10) x9 = x10, x10 = x1;        // 0x814e6e90 b.ls keeps the order
            } else if (e9 < s10 + x10->h02) {                 // 0x814e6e4c b.lo: x9 ends inside x10
                out->h00 = (uint16_t)s10;
                ++n;
                out->h02 = (uint16_t)(e9 - x10->h00);
                out->h04 = x9->h04 > x10->h04 ? x9->h04 : x10->h04;
                ++out;
                const CcsRun* x11 = x9 + 1;                   // 0x814e6e14
                x9 = x10;
                x10 = x11;
            } else {                                          // 0x814e6e50: x10 inside x9
                ++n;
                out->h04 = x10->h04;                          // (overwritten below)
                out->h00 = x10->h00, out->h02 = x10->h02;     // str w11 (the word h00, h02)
                out->h04 = x9->h04 > x10->h04 ? x9->h04 : x10->h04;
                ++x10;
                ++out;
            }
            // 0x814e6e20
            if (x9->h02 == 0) goto end;
        }
    }
end:
    out->h04 = 0;                                             // 0x814e6eac
    out->h00 = 0, out->h02 = 0;
    return n;
}

int32_t rjr_run_bound(int32_t a, int32_t b) {
    int32_t h = (int32_t)((uint32_t)b + 1);                   // 0x835b4c50
    h = (int32_t)((uint32_t)h + ((uint32_t)h >> 31)) >> 1;
    return (a > 1 ? b : h) + 1;                               // csel gt
}

}  // namespace hr::port
