// Verified against 0x80521420 .. 0x805215ac (model_lds_casters_add_a), 0x80521bb8 .. 0x80521cb0, 0x80521df0 ..
//   0x80521e18 (draw_binding_entries_init) by line on 2026-11-27: 1 deviation fixed (draw_binding_entries_init: the
//   binding query 0x80521df0 is f_83607df0(occlusion query, ShapeItem::binding_query_arg, entry) and its bit 0 sets
//   ShapeItem::path_flags |= PathFlag::kGates (0x80521e0c); the literal port had dropped both) (on the literal form,
//   hr/port/lds_casters_add.{h,cpp}, hr/port/ccs_model80_types.h, hr/port/rjr_program.{h,cpp}; this file is its
//   readability pass, object code identical: work/handover/tools/port_neutral.py)
//
// Translation unit: 0x80521420..0x80521e18, model_lds_casters_add_a 0x80521420 and draw_binding_entries_init
// 0x80521a70 (4 functions apart). Likely original unit (I): the model unit's draw setup of the g3d model instance
// (the shape items' bindings and the model's shadow-caster lists).
//
// model_lds_casters_add_a puts a model's shapes with a material pass bit into a local depth shadow's casters' list;
// its twin model_lds_casters_add_b 0x80b96390 (model/lds_casters_b.h) runs the same body behind another gate.
// draw_binding_entries_init fills a shape item's program entries from its shape resource's owning slots; the port
// covers the entries loop and the binding query.
#pragma once

#include <cstdint>

#include "port/render/job_record_types.h"

namespace hr::port::cull {
struct Occluder;   // hr/port/cull/occluder_sphere.h
}  // namespace hr::port::cull

namespace hr::port::model {

using render::ShapeItem;
using render::ShapeSlot;
using render::kShapeSlotCount;

// ---- the model and the local depth shadow, as the casters' list reads them ----------------------------------------
// The same objects as cull_cpu_shapes' region F inputs (hr/port/ccs_model80_types.h: the layout is that file's, field
// for field; pointers to structs this unit does not read are left incomplete). Owners: the local depth shadow "game
// logic" (its frame state), the model and its shapes "port" (the model's setup). The engine's atomics (ldadd) are plain
// read-modify-writes here: the ports run on one thread.

struct ShadowModel;
struct LdsLightSlot;     // cull_cpu_shapes' CcsLdsLightSlot
struct LdsLightList;     // CcsLdsLightList
struct LdsCamera;        // CcsLdsCamera
struct ModelUnk40;       // CcsModel40
struct ModelUnk78;       // CcsModel78
struct ModelUnk80;       // CcsModel80

/// A material's entry, [[model+0x38]+8] + 0x14·k (port: model_shape_flags_from_material 0x80518380 writes them)
struct Material {
    uint16_t pass_flags = 0;    // +0x0e: bit 1 a local light's caster, bit 2 a local depth shadow caster (the a2 = 2
                                // of every call), bit 5 [scene+0xb08]'s list; ModelResource::pass_flags_any is their OR
    uint8_t state_class = 0;    // +0x10: bits 0..3 into the record's state class
};

/// The model's resource ([model+0x38])
struct ModelResource {
    const Material* materials = nullptr;   // +0x08 (0x14 bytes each)
    uint16_t pass_flags_any = 0;           // +0x2a: the OR of the materials' pass flags
};

/// A shape of the model (the shape item, as the casters' list reads it)
struct ModelShape {
    const ShadowModel* model = nullptr;    // +0x08: the shape's model (the record's state reads its materials)
    uint16_t material_index = 0;           // +0x1a
    uint16_t flags = 0;                    // +0x1e: bit kGroupBit into the record's state group
    static constexpr int kGroupBit = 2;
};

/// A record of a list (0x18): the draw queue's record (render::QueueRecord) as its writer fills it
struct CasterRecord {
    uint64_t sort_key = 0;                 // +0x00: 0
    uint32_t pass_mask = 0;                // +0x08: kAllPasses
    uint16_t sub_index = 0;                // +0x0c: the light's face (I), or 0
    uint16_t state = 0;                    // +0x0e: render::RecordState (class, group, LOD)
    const ModelShape* shape = nullptr;     // +0x10
    static constexpr uint32_t kAllPasses = 0xffffffffu;
};

/// The record pool all the local depth shadow's lists take from
struct RecordPool {
    uint32_t capacity = 0;                 // +0x08 (compared unsigned)
    CasterRecord* records = nullptr;       // +0x10
};

/// A list of records
struct RecordList {
    CasterRecord** entries = nullptr;      // +0x20
    int32_t count = 0;                     // +0x2c (the index is sign-extended)
};

/// The model ([model+0x80]'s owner, cull_cpu_shapes' region F model)
struct ShadowModel {
    uint64_t shape_getter = 0;                    // +0x1f0 of the vtable: the guest address of the shape getter
                                                  // (model_shape_item_get 0x80517340 in the image)
    uint32_t unk_0c = 0;                          // +0x0c: read by cull_cpu_shapes after region F (0x8009fffc)
    uint16_t shape_count = 0;                     // +0x24
    const uint16_t* shape_ids = nullptr;          // +0x30 (shape_count of them)
    const ModelResource* resource = nullptr;      // +0x38
    const ModelUnk40* unk_40 = nullptr;           // +0x40
    const ModelUnk78* unk_78 = nullptr;           // +0x78: must be set (a null one faults at 0x8009fab8)
    const ModelUnk80* unk_80 = nullptr;           // +0x80
    const ModelShape* const* shapes_by_id = nullptr;   // +0x158 (model_shape_item_get)
};

/// sb, a local depth shadow ([scene+0xba8] or [scene+0xcc0])
struct LocalDepthShadow {
    uint32_t light_slot_count = 0;             // +0xa88 (compared unsigned)
    LdsLightSlot* light_slots = nullptr;       // +0xa90
    const LdsCamera* camera = nullptr;         // +0xb00
    const cull::Occluder* occluder = nullptr;  // +0xb08: the occluder f_8051b130 tests the light's box against
    uint32_t light_list_count = 0;             // +0xb10 (compared unsigned)
    LdsLightList* light_lists = nullptr;       // +0xb18
    RecordList* casters = nullptr;             // +0xb28: the casters' list
    int32_t caster_model_count = 0;            // +0xb30
    int32_t caster_model_capacity = 0;         // +0xb34
    const ShadowModel** caster_models = nullptr;   // +0xb38
    RecordPool* record_pool = nullptr;         // +0xb40: the pool of all the lists above
    int32_t records_taken = 0;                 // +0xb48: at most kMaxRecords (compared signed)
    uint8_t mode_a = 0, mode_b = 0;            // +0xbfc, +0xbfd: bit 0 of either gates model_lds_casters_add_a
    uint8_t mode_c = 0, mode_d = 0;            // +0xbfe (== 1), +0xbff (bit 0 clear) gate model_lds_casters_add_b
    uint8_t enabled = 0;                       // +0xc0c: bit 0
    int32_t light_count = 0, light_capacity = 0;   // +0xc40, +0xc44: the light list
    const LdsLightSlot** lights = nullptr;     // +0xc48
    int32_t unk_c60 = 0;                       // +0xc60: an index into g_83ca34e0 (read ldrsw)
    static constexpr int32_t kMaxRecords = 0x2000;
    static constexpr uint8_t kModeOn = 1;      // the mode bytes' bit 0 (meaning unknown beyond the gates)
};

/// Hook: [[model]+0x1f0](model, id), the model's shape getter (a virtual call: blr at 0x80521498, 0x80b96408). Contract:
/// the shape of id; the image's model_shape_item_get 0x80517340 returns shapes_by_id[(int32_t)id].
const ModelShape* model_shape_get(const ShadowModel& model, uint32_t id);

/// Hook: f_83607df0 (occlusion query, ShapeItem::binding_query_arg, entry) (draw_binding_entries_init 0x80521dfc, with
/// a query, after an entry is written): bit 0 set: ShapeItem::path_flags |= PathFlag::kGates
uint32_t occl_binding_query(const void* query, const void* arg, render::ProgramEntry* entry);

#if defined(__clang__)
#define HR_PORT_CASTERS_BODY [[maybe_unused, gnu::noinline]]
#else
#define HR_PORT_CASTERS_BODY [[maybe_unused, gnu::noinline, gnu::noclone]]
#endif

/// The casters' list body after the gate (0x80521460..0x8052158c). For each shape of the model (ids through the
/// model's shape getter, always a virtual call) whose material has pass bit `bit`, a record is taken from the shadow's
/// pool (at most kMaxRecords, counted even when refused) and appended to the casters' list, its state the material's
/// class and the shape's group bit. When any shape went in, the model goes to the model list (when it has room) and
/// the result is 1. model_lds_casters_add_b 0x80b963cc.. repeats the same code, so every file that includes this
/// header gets its own copy, as the engine has two; out of line and local to its file, as the literal form's local
/// function was (the gate's tail call stays PC-relative). The ldadd counters are plain increments; 0x8052158c's load
/// without a use is not ported.
HR_PORT_CASTERS_BODY static uint32_t model_lds_casters_add(LocalDepthShadow& sb, const ShadowModel& model, uint32_t bit) {
    const uint32_t n = model.shape_count;                                  // 0x80521460 ldrh
    if (n == 0) return 0;                                                  // cbz -> 0x80521588
    const uint32_t mask = (1u << (bit & 31)) & 0xffffu;                    // 0x80521480 lsl w8, w23, w2; and
    bool any = false;                                                      // w27
    // 0x80521488..0x80521550: the shapes
    for (uint32_t k = 0; k != n; k++) {
        const ModelShape* shape = model_shape_get(model, model.shape_ids[k]);   // blr [[model]+0x1f0]
        const Material& material = model.resource->materials[shape->material_index];   // umaddl 0x14
        if (!(material.pass_flags & mask)) continue;                       // 0x805214b4 tst; b.eq -> 0x805214cc
        const int32_t taken = sb.records_taken++;                          // 0x805214c0 ldadd
        if (!(taken < LocalDepthShadow::kMaxRecords)) continue;            // 0x805214c4 cmp; b.lt (signed)
        const RecordPool& pool = *sb.record_pool;
        any = true;
        const int32_t i = (uint32_t)taken < pool.capacity ? taken : 0;     // 0x805214ec cmp; csel lo
        CasterRecord& record = pool.records[i];                            // 0x805214f8 smaddl 0x18
        record.shape = shape;
        record.pass_mask = CasterRecord::kAllPasses;
        record.sub_index = 0;
        record.sort_key = 0;
        const Material& own = shape->model->resource->materials[shape->material_index];   // 0x8052150c..0x80521528
        record.sub_index = 0;                                              // 0x8052152c
        record.state = (uint16_t)((own.state_class & render::RecordState::kClassMask) |
                                  ((uint32_t)(shape->flags >> ModelShape::kGroupBit) & 1u) << render::RecordState::kGroupBit);   // and; bfi #4, #1
        RecordList& list = *sb.casters;                                    // 0x8052153c
        const int32_t j = list.count++;                                    // 0x80521548 ldadd
        list.entries[j] = &record;                                         // 0x8052154c str sxtw
        // (0x80521550: after the last shape this branches straight to 0x80521564, the loop's end with w27 = 1)
    }
    // 0x80521560..0x8052158c: the model list
    if (!any) return 0;                                                    // tbz w27 -> 0x80521588
    const int32_t j = sb.caster_model_count++;                             // 0x8052156c ldadd
    if (j < sb.caster_model_capacity) sb.caster_models[j] = &model;        // 0x80521574 cmp; b.ge; str
    return 1;
}

/// model_lds_casters_add_a 0x80521420 (sb, model, bit)
uint32_t model_lds_casters_add_a(LocalDepthShadow& sb, const ShadowModel& model, uint32_t bit);

/// Bits of the shape item's byte +0x59 (meaning unknown, rule C)
namespace ItemFlag59 {
constexpr uint8_t kRenderState = 1u << 2;   // a slot's render state has RenderStateFlag::kItemFlagBit
}  // namespace ItemFlag59

/// draw_binding_entries_init 0x80521c58..0x80521cb0, 0x80521df0..0x80521e18: the item's program entries from the shape
/// resource's owning slots (item_flags_59 = the item's byte +0x59)
void draw_binding_entries_fill(ShapeItem& item, uint8_t* entries, uint8_t& item_flags_59,
                               const ShapeSlot slots[kShapeSlotCount]);

}  // namespace hr::port::model
