// Verified against 0x8051a4e0 .. 0x8051e08c (the listed ranges) by line on 2026-11-27: 1 deviation fixed
#include "port/model/shape_item_create.h"

#include "port/model/instance_set_create.h"
#include "port/model/setup_hooks.h"

namespace hr::port::model {

namespace {

/// The material set mark loop the engine inlines three times (0x8051ddcc, 0x8051cddc, 0x8051def4): a do-while over
/// the records with the base and the count reloaded every iteration; the caller tests the count first
void material_set_mark_all(MaterialSet& set) {
    uint64_t i = 0;
    do {
        set.records[i].flags = (uint8_t)(set.records[i].flags | MaterialSetRecord::kDirty);   // ldrb; orr #1; strb
        i++;
    } while (i < set.record_count);                                        // cmp x9, x11; b.lo
}

/// The view list's slot for view v ([SI+0x78] + 0x18·v)
ItemViewList& view_list_at(ItemViewList* lists, uint64_t v) {
    return *reinterpret_cast<ItemViewList*>(reinterpret_cast<uint8_t*>(lists) + v * kItemViewListStride);
}

}  // namespace

// ---- the address hash (crc32x) ------------------------------------------------------------------------------------

uint8_t shape_item_address_hash(uint64_t address) {
    uint32_t crc = 0xffffffffu;                                            // mov w8, #-1
    for (int b = 0; b < 64; b++) {                                         // crc32x: 64 data bits, low bit first
        const uint32_t bit = (crc ^ (uint32_t)(address >> b)) & 1u;
        crc = (crc >> 1) ^ (bit != 0 ? 0xedb88320u : 0u);
    }
    return (uint8_t)~crc;                                                  // mvn; strb
}

// ---- model_unit_instanced_items_create 0x8051a4e0..0x8051a588 -----------------------------------------------------

/// Creates the instance set, then for each shape k (count re-read from vfunc +0x1e8 after each) an instanced item;
/// when shape k already had an item before (model_unit_init clears them all first, so not from that caller) the new
/// item's bindings are built (vfunc +0x48, no null check). Returns the set instance_set_create returned.
InstanceSetObject* model_unit_instanced_items_create(ModelUnitSetup& unit, const InstancingBlock* block,
                                                     AllocContext* ctx) {
    InstanceSetObject* set = instance_set_create(unit, *block, ctx);       // bl f_8050f200
    if (model_shape_item_count(unit) < 1) return set;                      // cmp #1; b.lt (signed)
    int64_t k = 0;                                                         // x22
    do {
        ShapeItemObject* old = unit.items[k];                              // ldr x23 [x8, x22 lsl #3]
        ShapeItemObject* item = shape_item_create_b(unit.instance_set, (int32_t)k, ctx);   // [x20+0x48] reloaded
        if (old != nullptr) shape_item_bindings_init(item, ctx);           // blr [[x0]+0x48]
        k++;
    } while (k < (int64_t)model_shape_item_count(unit));                   // cmp x22, w0, sxtw
    return set;
}

// ---- model_unit_init's shape item parts ---------------------------------------------------------------------------

/// 0x8051c764: bit 6 from the model file's settings, bit 13 from record +0x1b == 1, then the copy count into
/// h[unit+0x14] bits 2..3 when record +0xc != -1 (the whole word shifted, the halfword store truncates).
void model_unit_init_unit_flags(ModelUnitSetup& unit, const ModelInitRecord& record) {
    if ((record.bfres_model->info->settings->flags_2ac & ModelFileSettings::kFlag2acBit1) != 0)   // tbnz #1
        unit.unit_flags = (uint16_t)(unit.unit_flags | UnitFlag::kModelFlag2ac);   // 0x8051d40c
    if (record.unk_1b == 1)                                                // 0x8051c784
        unit.unit_flags = (uint16_t)(unit.unit_flags | UnitFlag::kRecord1b);       // 0x8051d41c
    const int32_t copies = record.copy_count;                              // 0x8051c790 ldr w8
    if (copies != -1) {                                                    // cmn #1; b.ne
        const uint32_t ring = (uint32_t)unit.ring & ~UnitRing::kCopyCountField;   // 0x8051d220: & 0xfffffff3
        unit.ring = (uint16_t)(ring | ((uint32_t)copies << UnitRing::kCopyCountShift));
    }
}

void model_unit_init_calculator_clear(ModelUnitSetup& unit) {
    unit.unit_flags = (uint16_t)(unit.unit_flags & ~UnitFlag::kCalculator);       // & 0xfffffff7; strh
}

/// The instance set (vfunc +0x20) when the record has an instancing block. Then for each of h[unit+0xf4] shapes
/// (read once): the item, created by vfunc +0x318 when missing; the running LOD limit w22 = max(1, SR+0x69c bytes)
/// (signed); for an item: its LOD limit into +0x1e bits 4..7, the material set marked, kSubmeshesA (and kViewList
/// with record +0x1a) when the shape has LODs and LOD 0 has two or more submeshes (unit kSubmeshPaths), the occlusion
/// query noted, kRecord1b. After: kOcclusionQuery on the unit, vfunc +0x250(limit), and with kSubmeshPaths and
/// record +0x1a the per-view lists and run buffers (each view's buffer advanced by 6·(runs + 1) per item, the runs
/// LOD 0's submesh count or the most of any LOD, halved rounding up when the shape has at most one LOD).
void model_unit_items_finish(ModelUnitSetup& unit, const ModelInitRecord& record, AllocContext* ctx) {
    if (record.instancing != nullptr) model_unit_instancing_create(unit, record.instancing, ctx);   // 0x8051d388

    // 0x8051cd4c..0x8051ce80
    const uint32_t count = unit.shape_count;                               // ldrh w20 [+0xf4]
    const uint8_t view_lists = record.view_lists;                          // ldrb w21 [x27+0x1a]
    int32_t lod_limit;                                                     // w22
    if (count == 0) {
        lod_limit = 1;                                                     // 0x8051d3c8
    } else {
        lod_limit = 1;
        uint32_t queries = 0;                                              // w25
        for (uint64_t k = 0;;) {                                           // x23
            ShapeItemObject* item = unit.items[k];
            if (item == nullptr) item = model_unit_shape_item_create(unit, (int32_t)k, ctx->allocator);   // vfunc +0x318
            const ShapeFile* shape = unit.shape_entries[k].shape;          // [[+0x100] + k·0x70] (mul x23, x26)
            const uint8_t limit = shape->resource->lod_limit;              // ldrb [SR+0x69c]
            lod_limit = lod_limit > (int32_t)limit ? lod_limit : (int32_t)limit;   // csel gt
            if (item != nullptr) {
                item->lod_limit_bits = (uint16_t)(((uint32_t)item->lod_limit_bits & ~ShapeItemObject::kLodLimitField) |
                                                  ((uint32_t)limit << ShapeItemObject::kLodLimitShift));
                ModelUnitSetup* owner = item->model;                       // [x24+8]
                if (owner != nullptr && owner->material_set != nullptr && owner->material_set->record_count != 0)
                    material_set_mark_all(*owner->material_set);
                if (shape->lod_count != 0 && shape_item_vsubmesh_count(item, 0) >= 2) {   // 0x8051ce08..0x8051ce28
                    unit.unit_flags = (uint16_t)(unit.unit_flags | UnitFlag::kSubmeshPaths);   // 0x8051ce58
                    const uint32_t flags = item->path_flags;
                    item->path_flags = flags | ItemPathFlag::kSubmeshesA;
                    if (view_lists != 0)
                        item->path_flags = flags | ItemPathFlag::kSubmeshesA | ItemPathFlag::kViewList;   // orr #3
                }
                queries |= item->occlusion_query != nullptr ? 1u : 0u;     // 0x8051ce2c
                if (record.unk_1b == 1)                                    // ldrb [x27+0x1b] reloaded
                    item->path_flags = item->path_flags | ItemPathFlag::kRecord1b;   // 0x8051d3ec
            }
            k++;
            if (k == count) break;                                         // cmp x23, x20; b.eq
        }
        if ((queries & 1) != 0)                                            // tbnz w25, #0
            unit.query_flags = (uint16_t)(unit.query_flags | UnitQueryFlag::kOcclusionQuery);   // 0x8051d440
    }
    model_lod_limit_set(unit, (uint32_t)lod_limit);                        // 0x8051ce84 vfunc +0x250
    if ((unit.unit_flags & UnitFlag::kSubmeshPaths) == 0 || view_lists == 0) return;   // 0x8051ce98, 0x8051cea0

    // 0x8051d234..0x8051d384: the per-view lists
    unit.query_flags = (uint16_t)(unit.query_flags | UnitQueryFlag::kViewLists);
    for (uint64_t k = 0; k != count; k++) {                                // x21 steps 8 to count·8
        ShapeItemObject* item = unit.items[k];
        if (item != nullptr) shape_item_view_lists_alloc(item, ctx->allocator);   // f_8051d980
    }
    if (model_view_count(unit) < 1) return;                                // 0x8051d270
    for (int64_t v = 0;;) {                                                // x20
        uint8_t* runs = model_view_run_buffer(unit, ctx->allocator);       // vfunc +0x208
        const int32_t items = model_shape_item_count(unit);                // vfunc +0x1e8, once per view
        if (items >= 1) {
            for (uint64_t k = 0; k != (uint32_t)items; k++) {              // mov w9, w0; cmp x8, x9
                ShapeItemObject* item = unit.items[k];
                if (item == nullptr) continue;                             // cbz -> 0x8051d340 (no advance)
                if (item->view_lists != nullptr) view_list_at(item->view_lists, (uint64_t)v).runs = runs;   // x10 = v·0x18
                const ShapeFile* shape = unit.shape_entries[k].shape;
                const uint8_t lods = shape->lod_count;                     // ldrb +0x5b
                int32_t most;                                              // w11
                if ((shape->flags & ShapeFileFlag::kLod0RunsOnly) != 0) {  // tbnz #2 -> 0x8051d35c
                    most = shape->lods[0].submesh_count;
                } else {
                    most = 0;
                    for (uint64_t l = 0; l != lods; l++) {                 // subs x14 (not entered for 0 LODs)
                        const int32_t c = shape->lods[l].submesh_count;
                        most = most > c ? most : c;                        // csel gt
                    }
                }
                if (lods <= 1) most = (int32_t)(((uint32_t)most + 1) >> 1);   // cmp #1; b.ls; add; lsr (0 LODs too)
                runs = runs + (uint64_t)(uint32_t)most * kSubmeshRunSize + kSubmeshRunSize;   // umaddl; add #6
            }
        }
        v++;
        if (!(v < (int64_t)model_view_count(unit))) break;                 // cmp x20, w0, sxtw
    }
}

// ---- shape_item_create_default 0x8051dac0..0x8051db9c -------------------------------------------------------------

/// The default class (vtable 0x84c2a130): the empty carry, shape_item_alloc with the caller's allocator, the field
/// stores in the engine's order, then model_unit_shape_item_set. Returns the item (null when shape index does not
/// own its resource).
ShapeItemObject* shape_item_create_default(ModelUnitSetup& unit, int32_t index, Allocator* allocator) {
    ShapeItemCarry carry;                                                  // sp+0xc
    carry.has_old = 0;                                                     // strb wzr
    carry.unk_22 = 0;                                                      // strh wzr
    ShapeItemObject* item = static_cast<ShapeItemObject*>(shape_item_alloc(unit, index, &carry, kShapeItemSize, allocator));
    if (item == nullptr) return nullptr;
    item->unk_1c = ShapeItemObject::kUnk1cInitial;                         // strh +0x1c
    item->unk_22 = ShapeItemObject::kUnk22Initial;                         // strh +0x22
    item->address_hash = shape_item_address_hash(shape_item_address(item));   // crc32x; mvn; strb +0x20
    item->shape_index = 0;                                                 // str wzr +0x18 (+0x18..+0x1b)
    item->material_index = 0;
    item->model = nullptr;                                                 // stp xzr, xzr +8
    item->unk_10 = 0;                                                      // (+0x10..+0x17 with the next two)
    item->view_param_mask = 0;
    item->view_param_mask_any = 0;
    item->unk_24 = 0;                                                      // stur xzr +0x24 (+0x24..+0x2b)
    item->unk_28 = 0;
    item->path_flags = 0;                                                  // str wzr +0x54
    item->unk_57 = 0;                                                      // stur wzr +0x57 (+0x57..+0x5a)
    item->unk_58 = 0;
    item->flags_59 = 0;
    item->unk_5a = 0;
    item->unk_5e = 0;                                                      // stur xzr +0x5e, +0x66, +0x6e, +0x76,
    item->entry_stride = 0;                                                //   +0x7e; strh +0x86 (+0x5e..+0x87)
    item->entries = nullptr;
    item->shape = nullptr;
    item->binding_query_arg = nullptr;
    item->view_lists = nullptr;
    item->occlusion_query = nullptr;
    item->vtable = ShapeItemVtable::kDefault;                              // [g_84c2a120 + 0x10]
    item->instance_count = 1;                                              // strh +0x5c
    item->lod_limit_bits = ShapeItemObject::kLodLimitInitial;              // strh +0x1e
    model_unit_shape_item_set(unit, item, index, &carry, allocator);
    return item;
}

// ---- shape_item_alloc 0x8051dba0..0x8051dd04 ----------------------------------------------------------------------

/// An existing item hands its +0x22 and pass slots to the carry and is destroyed (vfunc +8), its slot cleared. Only
/// shape index whose resource names it as owner ([SR+8]+0x50 == index) gets memory: from the allocator, or the
/// thread's when null (the heap root is not checked here), size bytes aligned 0x40. Then the unit's copy mask (the
/// low `copy count` bits) goes into h[unit+0x14] bits 4..6 and the shape's copy record. Returns the memory.
void* shape_item_alloc(ModelUnitSetup& unit, int32_t index, ShapeItemCarry* carry, uint32_t size, Allocator* allocator) {
    const int64_t k = index;                                               // sxtw x21
    ShapeItemObject* old = unit.items[k];                                  // ldr [x8, w1, sxtw #3]
    if (old != nullptr) {                                                  // 0x8051dc50
        carry->has_old = 1;
        carry->unk_22 = old->unk_22;
        for (int i = 0; i < 15; i++) carry->pass_slot[i] = old->pass_slot[i];   // b+0x2c..+0x3a -> b+4..+0x12
        shape_item_destroy(old);                                           // blr [[old]+8]
        unit.items[k] = nullptr;                                           // [+0x158] reloaded
    }
    const ShapeFile* shape = unit.shape_entries[k].shape;                  // smull w21, 0x70
    if ((uint32_t)index != (uint32_t)shape->resource->fshp->index) return nullptr;   // cmp w20, w8; b.ne
    if (allocator == nullptr) allocator = heap_thread_allocator(heap_root());   // 0x8051dd08..0x8051dd40
    void* memory = allocator_alloc(allocator, size, kShapeItemAlign);      // blr [[x4]+0x30] (x4, size, 0x40)
    const uint32_t ring = unit.ring;                                       // ldrh +0x14
    const uint32_t copies = (ring >> UnitRing::kCopyCountShift) & UnitRing::kCopyCountMask;   // ubfx #2, #2
    const uint32_t mask = ~(0xffffffffu << copies);                        // lsl w10(-1), w8; mvn
    unit.ring = (uint16_t)((ring & ~UnitRing::kCopyMaskField) | (mask << UnitRing::kCopyMaskShift));   // & 0xff8f
    unit.copy_records[k].copy_mask = (uint8_t)mask;                        // strb [+0x160 + 16k + 8]
    return memory;
}

// ---- model_unit_shape_item_set 0x8051dd50..0x8051df20 -------------------------------------------------------------

/// Stores the item and runs its init (vfunc +0x10). For a replacement (carry has_old == 1): the old +0x22 and pass
/// slots, the owner's material set marked, the visible list (h[unit+0x24], [unit+0x30]) rebuilt from vfunc +0x1f0 /
/// item vfunc +0x20 bit 0 over the shapes (count re-read), then the unit's material set marked (no null check).
void model_unit_shape_item_set(ModelUnitSetup& unit, ShapeItemObject* item, int32_t index, const ShapeItemCarry* carry,
                               Allocator* allocator) {
    unit.items[(int64_t)index] = item;                                     // str [x8, w2, sxtw #3]
    shape_item_vinit(item, unit, index, allocator);                        // blr [[item]+0x10]
    if (carry->has_old != 1) return;                                       // cmp #1; b.eq
    item->unk_22 = carry->unk_22;                                          // 0x8051ddac
    ModelUnitSetup* owner = item->model;
    if (owner != nullptr && owner->material_set != nullptr && owner->material_set->record_count != 0)
        material_set_mark_all(*owner->material_set);
    for (int i = 0; i < 15; i++) item->pass_slot[i] = carry->pass_slot[i]; // 0x8051ddf8..0x8051de70
    unit.visible_count = 0;                                                // strh wzr +0x24
    if (model_shape_item_count(unit) >= 1) {
        int32_t i = 0;                                                     // w20
        do {
            ShapeItemObject* shape = model_shape_item_get(unit, i);        // vfunc +0x1f0
            if (shape != nullptr && (shape_item_visible(shape) & 1) != 0) {
                const uint16_t at = unit.visible_count;
                unit.visible_count = (uint16_t)(at + 1);                   // strh h24 + 1
                unit.visible_shapes[at] = (uint16_t)i;                     // strh w20 [x8, x9 lsl #1]
            }
            i++;
        } while (i < model_shape_item_count(unit));                        // cmp w20, w0; b.lt
    }
    MaterialSet& set = *unit.material_set;                                 // 0x8051dee8 (no null check)
    if (set.record_count != 0) material_set_mark_all(set);
}

// ---- shape_item_create_b 0x8051df30..0x8051e08c -------------------------------------------------------------------

/// The instanced class (vtable 0x84c324d0) for the set's model ([set+8]), only when that model casts to ModelUnit
/// (the cast's guarded type init 0x8051e040..0x8051e088 not ported). The allocator is the context's +8. Stores in
/// the engine's order (one stp writes +0x10 = 0, +0x18 = 0, +0x1c = 0xffff, +0x1e = 0x110), then
/// model_unit_shape_item_set. Returns null when there is no model, the cast fails or the shape does not own its
/// resource.
ShapeItemObject* shape_item_create_b(InstanceSetObject* set, int32_t index, AllocContext* ctx) {
    ModelUnitSetup* model = set->model;                                    // ldr x0, [x0, #8]
    if (model == nullptr) return nullptr;                                  // cbz -> 0x8051e038
    ModelUnitSetup* unit = model_unit_type_cast(model);                    // blr [[x0]] (x0, g_84ca3050)
    if (unit == nullptr) return nullptr;
    Allocator* allocator = ctx->allocator;                                 // ldr x21, [x21, #8]
    ShapeItemCarry carry;                                                  // sp+0xc
    carry.has_old = 0;
    carry.unk_22 = 0;
    ShapeItemObject* item = static_cast<ShapeItemObject*>(shape_item_alloc(*unit, index, &carry, kShapeItemSize, allocator));
    if (item == nullptr) return nullptr;
    item->unk_24 = 0;                                                      // stur xzr +0x24
    item->unk_28 = 0;
    item->path_flags = 0;                                                  // str wzr +0x54
    item->unk_57 = 0;                                                      // stur wzr +0x57 (+0x57..+0x5a)
    item->unk_58 = 0;
    item->flags_59 = 0;
    item->unk_5a = 0;
    item->unk_5e = 0;                                                      // stur xzr +0x5e..+0x7e; strh +0x86
    item->entry_stride = 0;
    item->entries = nullptr;
    item->shape = nullptr;
    item->binding_query_arg = nullptr;
    item->view_lists = nullptr;
    item->occlusion_query = nullptr;
    item->unk_10 = 0;                                                      // stp xzr, x8 [+0x10]
    item->view_param_mask = 0;                                             // (+0x14, +0x16: the same xzr)
    item->view_param_mask_any = 0;
    item->shape_index = 0;                                                 // x8 = 0x0110ffff00000000
    item->material_index = 0;
    item->unk_1c = ShapeItemObject::kUnk1cInitial;
    item->lod_limit_bits = ShapeItemObject::kLodLimitInitial;
    item->unk_22 = ShapeItemObject::kUnk22Initial;                         // strh +0x22
    item->address_hash = shape_item_address_hash(shape_item_address(item));   // strb +0x20
    item->instance_count = 1;                                              // strh +0x5c
    item->vtable = ShapeItemVtable::kInstanced;                            // stp x8, xzr [+0]
    item->model = nullptr;
    model_unit_shape_item_set(*unit, item, index, &carry, allocator);
    return item;
}

}  // namespace hr::port::model
