// Verified against f_83a741c0 0x83a741c0..0x83a7468c (tera_drawable_precull 0x83398530 inlined) by line on 2026-11-27: 0 deviations fixed
// tera_drawable_precull 0x83398530 / f_83a741c0's inline copy 0x83a74248..0x83a743c0, and f_83a741c0 0x83a741c0
// (see precull.h). The static type-info guard (g_84ca7bf8 / g_84ca7bf0 = g_84ca7c00 + 0x10) is the engine's one-time
// init and has no effect on the result.
#include "port/terrain/precull.h"

#include <cstring>

#include "port/terrain/ground_select.h"
#include "port/terrain/view_mask.h"

namespace hr::port::terrain {
namespace {

constexpr uint32_t kReleased = 0xffffffffu;        // key -1 (str w28 / cmn w10, #1)
constexpr uint32_t kCascadeFirst = 5;              // sub w8, w3, #5
constexpr uint32_t kCascadeCount = 5;              // cmp w8, #5; cset lo
constexpr float kNoFarOverride = -1.0f;            // fmov s0, #-1.0

}  // namespace

void tera_drawable_precull(TeraDrawable* d, const TeraPrecullArgs& a) {
    TeraMaskCache& cache = d->cache;
    const uint32_t count = cache.count;                                     // ldrsw x10, [x8, #0x90]
    // 0x83a742fc..0x83a74314: no camera, release all
    if (a.camera == nullptr) {
        for (uint32_t i = 0; i < count; ++i) cache.entries[i].key = kReleased;
        return;
    }
    // 0x83a7425c..0x83a74278: the first released entry
    TeraMaskCacheEntry* entry = nullptr;
    for (uint32_t i = 0; i < count; ++i)
        if (cache.entries[i].key == kReleased) { entry = &cache.entries[i]; break; }
    if (entry == nullptr) return;
    // 0x83a7427c..0x83a742b4, 0x83a74460..0x83a7446c: the view entry's Ground stage
    const TeraDrawer* s = d->drawer;                                        // ldr x1, [x8, #0x18]
    const uint32_t view = a.drawer_view < s->view_count ? a.drawer_view : 0u;   // cmp w18, w8; csel lo
    const TeraDrawViewEntry& ve = s->views[(int32_t)view];                  // smaddl x8, w8, #0xf8, x9
    const TeraDrawView* tv = ve.view;
    void* stage = nullptr;
    for (int32_t i = 0; i < tv->stage_count; ++i) {                         // cmp w8, #1; b.lt
        void* st = tv->stages[i];
        uint32_t type;
        std::memcpy(&type, static_cast<const uint8_t*>(st) + 0x10, 4);      // ldr w10, [x6, #0x10]
        if (type == kTeraGroundStageType) { stage = st; break; }
    }
    if (stage == nullptr) return;                                           // cbz x6
    // 0x83a742c4..0x83a742d4, 0x83a74564..0x83a745f0: the cast when the vtable[0] is not the Ground stage's
    uint64_t cast_fn;
    std::memcpy(&cast_fn, *static_cast<uint8_t* const*>(stage), 8);        // ldr x8, [x6]; ldr x9, [x8]
    if (cast_fn != kTeraGroundStageCast) {
        stage = tera_stage_cast(stage);                                     // blr x9 (x6, g_84ca7bf0)
        if (stage == nullptr) return;
    }
    TeraGroundStage* g = static_cast<TeraGroundStage*>(stage);
    // 0x83a742f0..0x83a7432c: the occluder of camera 0 (the view entry re-read)
    const TeraMaskOccluder* occluder = nullptr;
    if (a.camera_index == 0) {                                              // cbz w3
        std::memcpy(&occluder, reinterpret_cast<const uint8_t*>(&s->views[(int32_t)view]) + 0xd0, 8);   // ldr x5, [x8, #0xd0]
    }
    // 0x83a74330..0x83a7437c: the tag and the build
    entry->key = (a.tera_view << 8) | (a.drawer_view << 16) | a.camera_index;   // lsl; orr lsl #16; orr
    entry->stamp = *a.stamp;                                                // ldr w9, [x4]; str w9, [x0, #0x200]
    TeraViewMaskArgs m;
    m.deformables = reinterpret_cast<const TeraDeformableList*>(reinterpret_cast<const uint8_t*>(s) + 0x2d58);   // x1 = S (its list +0x2d58)
    m.tera_view = a.tera_view;                                              // w2
    m.camera_index = a.camera_index;                                        // w3
    m.camera = a.camera;                                                    // x4 = x12
    m.occluder = occluder;                                                  // x5
    m.record_count = g->record_count;                                       // x6 = stage + 0xa0 (ldr w7, [x6, #0xa0]!)
    m.records = g->records;
    m.mask_records = (uint32_t)g->record_count;                             // w7
    m.far_override = kNoFarOverride;                                        // s0
    m.cascade_pass = a.camera_index - kCascadeFirst < kCascadeCount;        // strb (cset lo), [sp]
    m.deformable_group = 0;                                                 // str xzr, [sp, #8]
    m.cascades = a.cascades;
    tera_view_mask_build(entry->mask, m);                                   // bl 0x8043d720 (x0 = entry)
}

void tera_scene_precull(TeraPrecullScene* scene, const TeraPrecullArgs& a) {
    TeraDrawableLink* const end = &scene->head;                             // x16 = a0 + 0x2c90
    const int64_t offset = scene->link_offset;                              // ldrsw x8, [x0, #0x2ca4]
    for (TeraDrawableLink* link = end->next; link != end; link = link->next) {   // [x0+0x2c98]; [x25+8]
        auto* d = reinterpret_cast<TeraDrawable*>(reinterpret_cast<uint8_t*>(link) - offset);   // add x8, x25, x17
        if (d->vtable[0x38 / 8] == kTeraDrawablePrecull) tera_drawable_precull(d, a);   // cmp x9, x11
        else tera_drawable_precull_virtual(d, a);                           // B25: blr x9
    }
}

}  // namespace hr::port::terrain
