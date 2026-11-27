// Verified against 0x8028f770..0x8028f970 by line on 2026-11-27: 0 deviations fixed
// The sun shadow's cascade loop and the cascade end; the overview and the spans are in shadow/sun_shadow_cascades.h.
// Exactness: the cascade count's clamps keep their signedness (csinc gt signed, csel lo unsigned), the record index
// is clamped unsigned (hs), the target stack depth's decrements test signed (b.lt / b.ge); every store and call in
// the code's order. No float arithmetic.
#include "port/shadow/sun_shadow_cascades.h"

namespace hr::port::shadow {

namespace {

constexpr int64_t kCascadeRecordBytes = 0x628;
constexpr int64_t kRecordTarget618 = 0x618;     // the cascade record's sub-objects passed to the cascade
constexpr int64_t kRecordTarget620 = 0x620;
constexpr uint32_t kFinishPass = 1;             // SunShadowPass::unk_3e8 == 1: the finishing pass
constexpr uint32_t kBarrierBase = 0x12;         // nvn barrier bits (I: ORDER_FRAGMENTS | INVALIDATE_TEXTURE)
constexpr uint32_t kBarrierWithBit8 = 0x112;
constexpr int kBarrierBit = 1;                  // CascadeEndConstants::graphics_unk_9cc
constexpr uint8_t kHolderBit1 = 1u << 1;        // PassHolder::unk_168 bit 1 into PassHolder::unk_09 bit 1

}  // namespace

/// The cascade loop. n = min(max(cascade count, 1), record count) when there is a record (the count clamped
/// unsigned); per cascade: the target with the cascade record's sub-objects (the record index clamped to 0), F's
/// delegate with {k, F, holder} when set, the cascade end. Then the finishing pass when F asks for it.
void pass_sun_shadow_cascade_caller(SunShadowPass& f, PassHolder& holder, const CascadeEndConstants& constants) {
    // 0x8028f78c..0x8028f7c0
    const int32_t cascades = f.cascade_count;
    const int32_t records = (int32_t)f.record_count;
    CascadeArg arg;                                                        // sp+8
    arg.cascade = 0;
    arg.shadow = &f;
    arg.holder = &holder;
    if (records >= 1) {                                                    // b.lt (signed)
        const uint32_t c = (uint32_t)(cascades > 1 ? cascades : 1);        // csinc gt
        const uint32_t n = c < (uint32_t)records ? c : (uint32_t)records;  // csel lo
        // 0x8028f7c4..0x8028f834
        for (uint64_t k = 0; k != (uint64_t)n; k++) {
            const uint8_t* base = f.records;                               // [F+0x390]
            const uint64_t count = f.record_count;                         // reloaded
            const uint8_t* record = k >= count ? base : base + kCascadeRecordBytes * (int64_t)k;   // csel hs
            pass_sun_shadow_cascade(f.target, &holder, (int32_t)k, record + kRecordTarget618,
                                    record + kRecordTarget620, 1);
            const CascadeDelegate* d = f.delegate;                         // [F+0x15a0]
            arg.cascade = (int32_t)k;
            if (d != nullptr) call_cascade_delegate(d->invoke, d, &arg);
            sun_shadow_cascade_end(f, holder, (int32_t)k, constants);
        }
    }
    // 0x8028f838..0x8028f868
    if (f.unk_3e8 == kFinishPass) sun_shadow_cascades_finish(f.target, &holder);
}

/// The cascade end: the holder's target depth is decremented (not below 0), its state bits reset; while the depth
/// was positive the target on top is popped (the default pop called directly). Then a barrier when the target
/// asks for one, and after layer count - 1 the depth texture word (F+0x570) points at F+0x580.
void sun_shadow_cascade_end(SunShadowPass& f, PassHolder& holder, int32_t cascade,
                            const CascadeEndConstants& constants) {
    ShadowTarget& target = *f.target;
    // 0x8028f884..0x8028f8c8
    int32_t depth = holder.target_depth;
    if ((int64_t)depth - 1 >= 0) {                                         // subs w9, w8, #1; b.lt
        holder.target_depth = depth - 1;
        depth = depth - 1;
    }
    const uint8_t b168 = holder.unk_168;
    holder.unk_110 = 0;
    holder.unk_168 = (uint8_t)(b168 & 0xfe);
    holder.unk_09 = (uint8_t)((holder.unk_09 & 0xfd) | (b168 & kHolderBit1));
    // 0x8028f934..0x8028f970
    if ((int64_t)depth - 1 >= 0) {                                         // subs w8, w8, #1; b.ge
        const int32_t top = depth - 1;
        holder.target_depth = top;
        HolderTarget* t = holder.targets[(uint32_t)top];                   // uxtw #3
        if (t != nullptr) {
            const uint64_t pop = t->pop_function;
            if (pop == constants.default_target_pop) pass_set_rt_b(t, &holder);
            else call_target_pop(pop, t, &holder);
        }
    }
    // 0x8028f8cc..0x8028f920
    if (target.unk_5f8 != 0) {
        const uint32_t bits = (constants.graphics_unk_9cc >> kBarrierBit & 1) ? kBarrierWithBit8 : kBarrierBase;
        nvn_command_buffer_barrier(holder.command_buffer, bits);
    }
    if (cascade == (int32_t)target.layer_count - 1) f.depth_texture = f.texture_580;   // ldrb; sub; cmp w20, w8
}

}  // namespace hr::port::shadow
