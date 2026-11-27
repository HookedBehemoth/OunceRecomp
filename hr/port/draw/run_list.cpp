// draw_run_list_intersect 0x814e6dc0 (the whole span 0x814e6dc0..0x814e6eb8); the overview is in draw/run_list.h.
#include "port/draw/run_list.h"

namespace hr::port::draw {

int32_t draw_run_list_intersect(SubmeshRun* out, const SubmeshRun* a, const SubmeshRun* b) {
    const uint32_t a_first = a->h00, b_first = b->h00;
    const SubmeshRun* lead = a_first > b_first ? b : a;                // 0x814e6dcc csel hi
    int32_t n = 0;
    if (lead->h02 == 0) goto end;                                      // 0x814e6dd4 (n = 0 at 0x814e6ea8)
    {
        const SubmeshRun* other = a_first > b_first ? a : b;           // 0x814e6de0
        for (;;) {
            // 0x814e6e28
            if (other->h02 == 0) goto end;
            const uint32_t lead_end = (uint32_t)lead->h00 + lead->h02;
            const uint32_t other_first = other->h00;
            if (lead_end <= other_first) {                             // 0x814e6e40 b.ls: disjoint
                ++lead;                                                // 0x814e6e84 (pre-index)
                const SubmeshRun* advanced = lead;
                if (lead->h00 > other_first) lead = other, other = advanced;   // 0x814e6e90 b.ls keeps the order
            } else if (lead_end < other_first + other->h02) {          // 0x814e6e4c b.lo: lead ends inside other
                out->h00 = (uint16_t)other_first;
                ++n;
                out->h02 = (uint16_t)(lead_end - other->h00);
                out->h04 = lead->h04 > other->h04 ? lead->h04 : other->h04;
                ++out;
                const SubmeshRun* next = lead + 1;                     // 0x814e6e14
                lead = other;
                other = next;
            } else {                                                   // 0x814e6e50: other inside lead
                ++n;
                out->h04 = other->h04;                                 // (overwritten below)
                out->h00 = other->h00, out->h02 = other->h02;          // str w11 (the word h00, h02)
                out->h04 = lead->h04 > other->h04 ? lead->h04 : other->h04;
                ++other;
                ++out;
            }
            // 0x814e6e20
            if (lead->h02 == 0) goto end;
        }
    }
end:
    out->h04 = 0;                                                      // 0x814e6eac: the terminating run
    out->h00 = 0, out->h02 = 0;
    return n;
}

}  // namespace hr::port::draw
