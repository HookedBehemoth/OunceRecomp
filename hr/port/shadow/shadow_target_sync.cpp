// UNVERIFIED. f_807319e0 (shadow_target_sync); see the header.
#include "port/shadow/shadow_target_sync.h"

#include <cstring>

namespace hr::port::shadow {

namespace {

template <class V> void put(uint8_t* base, size_t off, V v) { std::memcpy(base + off, &v, sizeof v); }
TexSlot* slot_of(TexManager& m, int32_t id) {
    const uint32_t i = (uint32_t)(id - (int32_t)m.id_base);            // sub w8, w8, w9
    const int32_t k = i < m.slot_count ? (int32_t)i : 0;               // csel lo
    return reinterpret_cast<TexSlot*>(reinterpret_cast<uintptr_t>(m.slots) + (intptr_t)((int64_t)k * 0x28));   // smaddl
}

}  // namespace

void shadow_target_sync(ShadowTargetDescs& t, int32_t cascades, const TargetGraphicsGlobals& g, TexManager& m) {
    if (cascades == 1 && !(t.unk_d0 & 1)) {                             // B1: tbz #0 -> B12
        target_view_refresh(t.view_1e8, g.default_view);                // b f_809e8270
        return;
    }
    const TargetDescSource& s = *g.source;                              // B2: x20 = [G+0xe8]
    uint8_t* v = t.view_1e8;                                            // T+0x1e8
    put(v, 0x00, s.a_00), put(v, 0x08, s.a_08), put(v, 0x10, s.a_10), put(v, 0x18, s.a_18);
    put(v, 0x20, s.a_20), put(v, 0x28, s.a_28), put(v, 0x30, s.a_30), put(v, 0x38, s.a_38);
    std::memcpy(v + 0x40, s.a_40, 0x28);                                // libc_memcpy (T+0x228, S+0x40, 0x28)
    uint8_t* w = t.view_254;                                            // T+0x254
    auto at = [w](size_t off) { return off - 0x254; };
    if (t.view_id != -1) {                                              // cmn w8, #1; b.eq B8
        TexSlot* slot = slot_of(m, t.view_id);                          // B3
        const int32_t old = slot->refcount;
        slot->refcount = old - 1;                                       // ldadd w23 (-1)
        if (old == 1) {                                                 // B4
            m.live -= 1;                                                // ldadd w23, w8, [M+0xa68]
            tex_manager_lock(&m);
            TexSlotList& list = m.lists[m.list_select < 2 ? m.list_select : 0];
            if (list.count < list.capacity) {                           // b.ge B6
                list.items[list.count] = reinterpret_cast<uint64_t>(slot);
                list.count = list.count + 1;
            }
            tex_manager_unlock(&m);
        }
        t.view_id = -1;                                                 // B7: str w23 (-1)
        put(w, at(0x258), uint64_t{0});
        for (size_t o = 0x268; o <= 0x298; o += 8) put(w, at(o), uint64_t{0});
    }
    // B8
    const int32_t id = s.view_id;                                       // ldr w22, [x20, #0x68]
    t.view_id = id;
    put(w, at(0x258), s.b_70), put(w, at(0x260), s.b_78), put(w, at(0x268), s.b_80), put(w, at(0x270), s.b_88);
    std::memcpy(w + at(0x278), s.b_90, 0x28);                           // libc_memcpy (T+0x278, S+0x90, 0x28)
    if (id != -1) {                                                     // B9
        TexSlot* slot = slot_of(m, id);
        const int32_t old = slot->refcount;
        slot->refcount = old + 1;                                       // ldadd w9 (1)
        if (old == 0) {                                                 // cbz w9, B11
            slot->refcount = 0;                                         // swp wzr, w8, [x8]
            uint8_t desc[0x20] = {};
            std::memcpy(desc + 0x00, w + at(0x258), 8);                 // str x8, [sp]
            std::memcpy(desc + 0x08, w + at(0x260), 4);                 // str w8, [sp, #8]
            std::memcpy(desc + 0x10, w + at(0x268), 8);                 // stp x8, x9, [sp, #0x10]
            std::memcpy(desc + 0x18, w + at(0x270), 8);
            t.view_id = tex_register_view(&m, desc, w + at(0x278));     // str w0, [x19, #0x250]
        }
    }
    t.unk_2a0 = s.b_b8;                                                 // B10
    t.unk_2a2 = s.b_ba;
    t.dirty |= 1;                                                       // ldset
}

}  // namespace hr::port::shadow
