// draw_run_list_intersect 0x814e6dc0 (the whole span 0x814e6dc0..0x814e6eb8); the overview is in draw/run_list.h.
#include "port/draw/run_list.h"

namespace hr::port::draw {

int32_t draw_run_list_intersect(SubmeshRun* out, const SubmeshRun* a, const SubmeshRun* b) {
    const uint32_t a_first = a->first, b_first = b->first;
    const SubmeshRun* lead = a_first > b_first ? b : a;                // 0x814e6dcc csel hi
    int32_t n = 0;
    if (lead->count == 0) goto end;                                      // 0x814e6dd4 (n = 0 at 0x814e6ea8)
    {
        const SubmeshRun* other = a_first > b_first ? a : b;           // 0x814e6de0
        for (;;) {
            // 0x814e6e28
            if (other->count == 0) goto end;
            const uint32_t lead_end = (uint32_t)lead->first + lead->count;
            const uint32_t other_first = other->first;
            if (lead_end <= other_first) {                             // 0x814e6e40 b.ls: disjoint
                ++lead;                                                // 0x814e6e84 (pre-index)
                const SubmeshRun* advanced = lead;
                if (lead->first > other_first) lead = other, other = advanced;   // 0x814e6e90 b.ls keeps the order
            } else if (lead_end < other_first + other->count) {          // 0x814e6e4c b.lo: lead ends inside other
                out->first = (uint16_t)other_first;
                ++n;
                out->count = (uint16_t)(lead_end - other->first);
                out->lod = lead->lod > other->lod ? lead->lod : other->lod;
                ++out;
                const SubmeshRun* next = lead + 1;                     // 0x814e6e14
                lead = other;
                other = next;
            } else {                                                   // 0x814e6e50: other inside lead
                ++n;
                out->lod = other->lod;                                 // (overwritten below)
                out->first = other->first, out->count = other->count;          // str w11 (the word h00, h02)
                out->lod = lead->lod > other->lod ? lead->lod : other->lod;
                ++other;
                ++out;
            }
            // 0x814e6e20
            if (lead->count == 0) goto end;
        }
    }
end:
    out->lod = 0;                                                      // 0x814e6eac: the terminating run
    out->first = 0, out->count = 0;
    return n;
}

}  // namespace hr::port::draw
