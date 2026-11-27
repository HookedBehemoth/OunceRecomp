// Verified against 0x8050f200 .. 0x8050f67c by line on 2026-11-27: 0 deviations fixed
#include "port/model/instance_set_create.h"

#include <bit>
#include <cstring>

#include "port/model/setup_hooks.h"

namespace hr::port::model {

namespace {
constexpr float kFloatMax = std::bit_cast<float>(0x7f7fffffu);
constexpr float kFloatMaxNeg = std::bit_cast<float>(0xff7fffffu);
constexpr uint64_t kInstanceSetAlign = 8;
/// The scoped frame heap's vtable: [g_84cb5cf0] + 0x10
constexpr uint64_t kFrameHeapVtable = 0x84c28840 + 0x10;
}  // namespace

// ---- instance_set_create 0x8050f200..0x8050f314 -------------------------------------------------------------------

/// The model's vfunc +0x20 default. Allocates the 0xa0-byte set (heap root, else the context's allocator or the
/// thread's), fills it empty and stores it at unit+0x48 before instance_set_init runs, then returns unit+0x48 as
/// reloaded. Stores in the engine's order.
InstanceSetObject* instance_set_create(ModelUnitSetup& unit, const InstancingBlock& block, AllocContext* ctx) {
    void* root = heap_root();                                              // 0x8050f228
    void* memory;
    if (root == nullptr) {
        memory = heap_aligned_alloc(kInstanceSetAlign, kInstanceSetSize);  // 0x8050f308..0x8050f310
    } else {
        Allocator* allocator = ctx->allocator;                             // 0x8050f230
        if (allocator == nullptr) allocator = heap_thread_allocator(root); // 0x8050f238..0x8050f25c (no null check)
        memory = allocator_alloc(allocator, kInstanceSetSize, kInstanceSetAlign);   // 0x8050f260..0x8050f270
    }
    // 0x8050f274..0x8050f2e8: the empty set
    InstanceSetObject& set = *static_cast<InstanceSetObject*>(memory);
    set.view_record_count = 0;                                             // str wzr +0x30
    set.view_records = nullptr;                                            // str xzr +0x38
    set.instances = nullptr;                                               // stp +0x10, +0x18
    set.storage = nullptr;
    set.capacity = 0;                                                      // str xzr +0x20 (+0x20..+0x27)
    set.count = 0;
    set.live_end = 0;
    set.live_end_next = 0;
    set.live_count = 0;                                                    // strh +0x28
    set.vtable = kInstanceSetVtable;                                       // stp +0, +8
    set.model = nullptr;
    std::memcpy(set.rows, kIdentityRows, sizeof set.rows);                 // libc_memcpy(+0x40, g_84c9dee0, 0x30)
    set.flags = 0;                                                         // strb +0x70
    set.sphere[0] = 0;                                                     // stur xzr +0x8c
    set.sphere[1] = 0;
    set.sphere[2] = 0;                                                     // stur xzr +0x94
    set.sphere[3] = 0;
    set.box_min[0] = kFloatMax;                                            // stur +0x74 0x7f7fffff7f7fffff
    set.box_min[1] = kFloatMax;
    set.box_min[2] = kFloatMax;                                            // stur +0x7c 0xff7fffff7f7fffff
    set.box_max[0] = kFloatMaxNeg;
    set.box_max[1] = kFloatMaxNeg;                                         // stur +0x84 0xff7fffffff7fffff
    set.box_max[2] = kFloatMaxNeg;
    unit.instance_set = &set;                                              // 0x8050f2ec
    instance_set_init(set, &unit, block, ctx);                             // bl 0x8050f320
    return unit.instance_set;                                              // 0x8050f2f4 reload
}

// ---- instance_set_init 0x8050f320..0x8050f67c ---------------------------------------------------------------------

/// Stores the model, then (block count >= 1 with kAllocate) allocates count instances and their pointer array in a
/// frame heap keyed by the model's vfunc +0x28, constructs them, initialises them with instance_array_init and adds
/// each to the set (the flags take kUnk3 with bits 4..5 cleared after each). Always: one 0x10-byte view record per
/// model view (skipped when the allocation fails or no allocator exists), and registration with the global
/// manager. Meaning of the flags' bits and of the notify call unknown (rule C).
void instance_set_init(InstanceSetObject& set, ModelUnitSetup* model, const InstancingBlock& block, AllocContext* ctx) {
    set.model = model;                                                     // 0x8050f340
    // 0x8050f344..0x8050f380 (and the guard 0x8050f49c..0x8050f4d0, not ported): the ModelUnit cast
    ModelUnitSetup* unit = model != nullptr ? model_unit_type_cast(model) : nullptr;

    // 0x8050f384..0x8050f394, 0x8050f4d4..0x8050f670: the instances
    if (block.count >= 1 && (block.flags & InstancingFlag::kAllocate) != 0) {   // cmp #1 b.lt (signed); tbnz #0
        ScopedFrameHeap heap;                                              // sp: +0x10 vtable, +0x18..+0x2f 0
        heap.heap_vtable = kFrameHeapVtable;
        heap.base = nullptr;
        heap.unk_20 = 0;
        heap.unk_28 = 0;
        heap.key = model_heap_key(*model);                                 // blr [[model]+0x28]; str [sp]
        frame_heap_init(&heap, &heap.key, ctx->allocator,
                        (int64_t)block.count * (int64_t)(kInstanceSize + 8), 8);   // ldrsw; x*5 << 5 = x*0xa0
        uint8_t flags = set.flags;                                         // 0x8050f520
        flags |= InstanceSetSetupFlag::kStorage;
        set.flags = flags;                                                 // strb (|4)
        flags = (uint8_t)((flags & ~InstanceSetSetupFlag::kPendingDone) | InstanceSetSetupFlag::kUnk3);
        const int64_t count = block.count;                                 // ldrsw reload
        set.flags = flags;                                                 // strb ((|4) & 0xcf | 8)
        set.capacity = (uint16_t)count;                                    // strh +0x20
        set.instances = reinterpret_cast<InstanceObject**>(heap.base + count * (int64_t)kInstanceSize);   // smaddl
        const int32_t n = block.count;                                     // 0x8050f550 ldr w25
        uint8_t* storage = nullptr;
        if (n >= 1) {                                                      // b.lt -> 0x8050f59c
            storage = static_cast<uint8_t*>(frame_heap_alloc(&heap, (uint64_t)(uint32_t)n * kInstanceSize, 8));   // umull
            if (storage != nullptr) {                                      // cbz -> 0x8050f5a0
                uint8_t* p = storage;
                for (uint64_t left = (uint32_t)n; left != 0; left--) {     // subs x25 (64-bit counter)
                    instance_construct(reinterpret_cast<InstanceObject*>(p));
                    p += kInstanceSize;
                }
            }
        }
        set.storage = storage;                                             // 0x8050f5a4
        frame_heap_finish(&heap);                                          // f_80827470(sp)
        InstanceArrayParams params;                                        // reuses sp
        params.view_count = model_view_count(*set.model);                  // blr [[X+8]+0x228]; str w0 [sp]
        params.copy_count = unit != nullptr                                // [x29+0x18]: the cast
            ? ((uint32_t)unit->ring >> UnitRing::kCopyCountShift) & UnitRing::kCopyCountMask   // ubfx #2, #2
            : 1u;
        params.unk_8 = 0;                                                  // strb wzr [sp+8]
        params.unk_a = block.unk_6;                                        // strb [sp+0xa]
        instance_array_init(reinterpret_cast<InstanceObject*>(set.storage), block.count, &params, ctx);
        int32_t last = block.count;                                        // 0x8050f5f8 ldr w8
        if (last >= 1) {                                                   // b.lt -> 0x8050f654
            int64_t offset = 0;                                            // x23
            for (int64_t i = 0;;) {                                        // x24
                InstanceObject** pointers = set.instances;                 // ldp +0x10, +0x18 (reloaded)
                uint8_t* base = set.storage;
                pointers[set.count] = reinterpret_cast<InstanceObject*>(base + offset);   // ldrh +0x22
                set.count = (uint16_t)(set.count + 1);                     // reload; add; strh
                instance_set_model_notify(set.model);                      // bl f_83628800([X+8])
                i++;
                offset += (int64_t)kInstanceSize;
                set.flags = (uint8_t)((set.flags & ~InstanceSetSetupFlag::kPendingDone) | InstanceSetSetupFlag::kUnk3);
                const int64_t again = block.count;                         // ldrsw reload
                last = (int32_t)again;
                if (!(i < again)) break;                                   // cmp x24, x8; b.lt
            }
        }
        // 0x8050f654..0x8050f66c
        ModelUnitSetup* m = set.model;
        set.count = (uint16_t)last;                                        // strh w8 +0x22: the last count read
        instance_set_model_notify(m);
        set.flags = (uint8_t)((set.flags & ~InstanceSetSetupFlag::kPendingDone) | InstanceSetSetupFlag::kUnk3);
    }

    // 0x8050f398..0x8050f404: the view records
    const int32_t views = model_view_count(*model);                        // blr [[model]+0x228]
    if (views >= 1) {                                                      // b.lt -> 0x8050f408
        const uint64_t size = (uint64_t)(uint32_t)views << 4;              // ubfiz x1, x21, #4, #32
        void* root = heap_root();
        void* memory = nullptr;
        bool attempted = true;
        if (root == nullptr) {
            memory = heap_aligned_alloc(8, size);                          // 0x8050f450
        } else {
            Allocator* allocator = ctx->allocator;                         // 0x8050f3c8
            if (allocator == nullptr) {
                allocator = heap_thread_allocator(root);                   // 0x8050f45c..0x8050f488
                if (allocator == nullptr) attempted = false;               // cbnz x0 -> B8, else 0x8050f408
            }
            if (attempted) memory = allocator_alloc(allocator, size, 8);
        }
        if (attempted && memory != nullptr) {                              // cbz x0 -> 0x8050f408
            InstanceSetViewRecord* records = static_cast<InstanceSetViewRecord*>(memory);
            for (uint32_t i = 0; i != (uint32_t)views; i++) {              // subs x8 from w21
                records[i].unk_0 = 0;
                records[i].unk_8 = 0;
            }
            set.view_record_count = (uint32_t)views;                       // str w21 +0x30
            set.view_records = records;                                    // str x0 +0x38
        }
    }

    // 0x8050f408..0x8050f430: the registration
    InstanceSetManager* manager = instance_set_manager();
    if (manager != nullptr) instance_set_manager_register(manager, set.model, &set, ctx);   // [X+8] reloaded
}

}  // namespace hr::port::model
