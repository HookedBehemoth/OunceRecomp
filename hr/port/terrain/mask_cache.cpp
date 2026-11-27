// Verified against draw_deformable_model 0x80435ffc..0x80436140 (+ 0x80436ca4..0x80436d18, 0x80436d7c..0x80436dd8, 0x80436e10, 0x80436ffc..0x8043701c, 0x80437e38) by line on 2026-11-27: 0 deviations fixed
// tera_mask_cache_lookup: draw_deformable_model 0x80435bc0's record mask cache, 0x80435ffc..0x80436140 and its branches
// (see mask_cache.h for the ranges).
#include "port/terrain/mask_cache.h"

#include "port/os_core.h"

namespace hr::port::terrain {
namespace {

constexpr uint8_t kCtxNoSearch = 1u << 4;      // b[ctx+3] bit 4 (tbnz w8, #4 at 0x80436050)
constexpr uint8_t kPassMain = 0;               // passes 0 / 3 take the occluder (0x80435fe4 / 0x80435fe8)
constexpr uint8_t kPassMain2 = 3;
constexpr uint8_t kPassAltMeshes = 7;          // the far override (cmp w23, #7 at 0x80436ce0)
constexpr uint8_t kPassCascade = 8;            // tera_view_mask_build's [sp] (cset eq at 0x80436d08)
constexpr float kNoFarOverride = -1.0f;        // fmov s0, #-1.0 (0x80436e10)

bool entry_matches(const TeraMaskCacheEntry& e, uint32_t key, uint32_t stamp) {
    return e.key == key && e.stamp == stamp;   // ldr w [+0x204] / cmp w21; ldr w [+0x200] / cmp [x26]
}

}  // namespace

TeraMaskCacheEntry* tera_mask_cache_lookup(const TeraMaskCacheArgs& a) {
    const uint8_t* ctx = a.ctx;
    const uint8_t pass = ctx[0x39];            // w28 (0x80435ddc); w23 (0x80435bfc) is the same byte
    // 0x80435ff4..0x80435ff8, 0x80436ffc..0x8043701c: the occluder of the main passes
    const TeraMaskOccluder* occluder = (pass == kPassMain2 || pass == kPassMain) ? a.occluder : nullptr;

    // 0x80435ffc..0x80436040: the camera, its stamp, the key
    const uint8_t tera_view = ctx[0x38];                                       // ldrb w2, [x8, #0x38]
    const uint8_t camera = ctx[0x63];                                          // ldrb w20, [x8, #0x63]
    const uint32_t stamp_slot = a.cameras->count <= camera ? 0u : camera;      // cmp w11, w20; b.ls -> x10 = 0
    const uint32_t* stamp = &a.cameras->slots[stamp_slot].stamp;               // umaddl x9, w10, #0x480 + 0x46c
    const uint32_t key = (a.drawer_view << 16) | ((uint32_t)tera_view << 8) | camera;   // lsl / orr (32 bits)

    // 0x80436044..0x804360e4: the search over the first 8 * workers entries (4 probes an iteration)
    const uint32_t workers = a.workers;                                        // ldrb w9, [x9, #0x240]
    const uint32_t count = a.cache->count;
    TeraMaskCacheEntry* const entries = a.cache->entries;
    TeraMaskCacheEntry* entry = nullptr;
    if (!(ctx[3] & kCtxNoSearch) && workers != 0) {                           // tbnz w8, #4; cbz w9
        const uint32_t limit = workers << 3;                                   // lsl w8, w9, #3
        uint32_t i = 0;
        do {
            for (uint32_t p = 0; p < 4 && entry == nullptr; ++p) {
                const uint32_t idx = i + p < count ? i + p : 0u;               // csel lo / csinc hs
                TeraMaskCacheEntry* e = entries + idx;                         // umaddl x17, w, #0x208, x11
                if (entry_matches(*e, key, *stamp)) entry = e;
            }
            if (entry != nullptr) break;
            i += 4;                                                            // add w13, w14, #1
        } while (i != limit);                                                  // cmp w13, w8; b.ne
    }

    if (entry == nullptr) {
        // 0x80436d84..0x80436dd8: the miss slot 8 * workers + the core index (entry 0 past the table)
        const uint32_t slot = os_core_index(a.tls_slot) + (workers << 3);      // add w8, w0, w19
        entry = entries;                                                       // x17 = [x10+0x98]
        if (slot < count) entry = entries + (int64_t)(int32_t)slot;            // b.hs; smaddl x17, w8, w9, x17
    }

    // 0x80436120..0x8043613c, 0x80436cb8..0x80436d18: retag and rebuild when stale
    if (!entry_matches(*entry, key, *stamp)) {
        entry->key = key;                                                      // str w21, [x17, #0x204]
        entry->stamp = *stamp;                                                 // str w8, [x17, #0x200]
        TeraViewMaskArgs m;
        m.deformables = a.deformables;                                         // x1 = x25
        m.tera_view = tera_view;                                               // w2
        m.camera_index = camera;                                               // w3 = w20
        m.camera = &a.cameras->slots[camera].camera;                           // umaddl x8, w20, #0x480 + 0x60 (unclamped)
        m.occluder = occluder;                                                 // x5
        m.record_count = a.stage->record_count;                                // x6 = stage + 0xa0 (ldrsw [x6])
        m.records = a.stage->records;                                          // [x6+8]
        m.mask_records = (uint32_t)a.stage->record_count;                      // ldr w7, [x6, #0xa0]!
        m.far_override = pass == kPassAltMeshes ? a.alt_far : kNoFarOverride;  // 0x80436ce8 / 0x80436e10
        m.cascade_pass = pass == kPassCascade;                                 // strb (cset eq), [sp]
        m.deformable_group = 0;                                                // str xzr, [sp, #8]
        m.cascades = a.cascades;
        tera_view_mask_build(entry->mask, m);                                  // bl 0x8043d720 (x0 = entry)
    }
    return entry;                                                              // [sp+0xd0]
}

}  // namespace hr::port::terrain
