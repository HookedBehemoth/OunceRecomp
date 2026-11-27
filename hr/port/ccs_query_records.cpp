// Verified against 0x8366cb40 .. 0x8366cdb0, 0x8366cdc0 .. 0x8366d050 by line on 2026-11-27: 0 deviations fixed
// The occlusion query bookkeeping (header: hr/port/ccs_query_records.h). Addresses are f_8366cb40's; f_8366cdc0's
// read-back is the same operations in another block order (`dis.py 0x8366cdc0 0x8366d060`).
#include "port/ccs_query_records.h"

namespace hr::port {

namespace {

/// csel: ccmp of (res, o & bit): res != 0 or the bit already set → o | bit, else o & ~bit (= o)
uint32_t merge_bit(uint32_t o, uint64_t res, uint32_t bit) {
    const bool ne = res != 0 || (o & bit) != 0;
    return ne ? (o | bit) : (o & ~bit);
}

}  // namespace

void cull_query_rotate(const void* model, InstanceViewRecord& q, CcsQueryExt& x, uint32_t view, int32_t count,
                       bool pair, const CcsQueryGlobals& g) {
    const uint32_t frame = g.frame;                                        // 0x8366cb78
    x.q30 = 0;                                                             // stp xzr, xzr [Q+0x30]
    x.f38 = 0;
    x.w3c = 0;
    const CcsQueryBlock* B = hook_ccs_query_block(x.q20);
    if (B && B->w2c + 2 == frame) {                                        // 0x8366cb8c..0x8366cb9c
        uint64_t sum = 0;                                                  // x27
        if (hook_ccs_model_query_count(model) >= 1) {                      // 0x8366cbb4
            const uint32_t bit = 1u << (view & 31);                        // w28
            int32_t j = 0;
            do {
                CcsQueryObject* o = hook_ccs_model_query_object(model, j); // 0x8366cbe8
                const int32_t i7 = (int32_t)((uint32_t)hook_ccs_model_query_count(model) * view);   // mul w26
                const int32_t w2c = (int32_t)x.w2c;                        // w22
                B = hook_ccs_query_block(x.q20);
                const int32_t u1 = (int32_t)((uint32_t)j + (uint32_t)i7);  // adds
                const int32_t u2 = (int32_t)((uint32_t)u1 + (uint32_t)w2c);
                uint32_t cnt = B->h0c;
                if (u1 >= 0 && (uint32_t)u1 < cnt) {                       // b.mi, b.hs
                    uint32_t i = (uint32_t)j + ((uint32_t)B->b0f * cnt + (uint32_t)i7);
                    if (!(i < B->w18)) i = 0;
                    if (B->q20[i] & 1) {
                        uint64_t res = 0;
                        hook_ccs_query_result(B, res, 0, u2);              // 0x8366cc58
                        o->w24 = merge_bit(o->w24, res, bit);
                        B = hook_ccs_query_block(x.q20);
                        cnt = B->h0c;
                    }
                }
                if (u2 >= 0 && (uint32_t)u2 < cnt) {                       // 0x8366cc88: tbnz bit 31, b.hs
                    uint32_t i = ((uint32_t)j + (uint32_t)i7) + (cnt * (uint32_t)B->b0f + (uint32_t)w2c);
                    if (!(i < B->w18)) i = 0;
                    if (B->q20[i] & 1) {
                        uint64_t res = 0;
                        hook_ccs_query_result(B, res, 0, u2);              // 0x8366ccc8
                        sum = res + sum;
                        o->w28 = merge_bit(o->w28, res, bit);
                    }
                }
                j = j + 1;
            } while (j < hook_ccs_model_query_count(model));               // 0x8366cd04
        }
        B = hook_ccs_query_block(x.q20);                                   // 0x8366cd10
        const uint32_t n = B->w28;
        if (n != 0) {
            const float f = (float)sum / (float)n;                         // ucvtf x27, ucvtf w8, fdiv
            x.w3c = frame;
            x.q30 = x.q30 + sum;
            x.f38 = f;
        }
    }
    // 0x8366cd44: the rotation
    const uint64_t old18 = q.q18;
    const uint32_t old28 = q.w28;
    q.q18 = 0;
    x.q20 = old18;
    x.w2c = old28;
    int32_t slots;
    if (!pair) {
        q.w28 = 0;
        slots = (int32_t)((uint32_t)hook_ccs_model_query_count(model) * (uint32_t)count);   // 0x8366cd64
    } else {
        q.w28 = 0xffffffffu;                                               // 0x8366cfd8
        const int32_t n = hook_ccs_model_query_count(model);
        q.w28 = (uint32_t)n * (uint32_t)count;                             // 0x8366cff8
        const int32_t n2 = hook_ccs_model_query_count(model);
        slots = (int32_t)(((uint32_t)n2 + (uint32_t)n) * (uint32_t)count); // 0x8366d00c
    }
    q.q18 = slots >= 1 ? hook_ccs_query_alloc(g.pool, slots) : 0;          // 0x8366cd68..0x8366cd80
}

}  // namespace hr::port
