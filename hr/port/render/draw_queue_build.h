// UNVERIFIED (line verification pending; tested by emulation: hr/port/tests/draw_queue_build)
// The draw queues of the layers' views: f_800738e0 (whole), f_80073410 (whole), f_835c3d30 (whole). f_800738e0 is
// called by job_scheduler 0x8007fe60 and job_scheduler_virtual 0x80083960; every scheduler thread runs it, claiming
// work with the layer's counters. Its phases for the manager M (types: render/draw_queue_types.h):
//   0. per layer i not yet claimed (M+0x20c bit i): the layer's setup f_80279140 (hook), then M+0x210 bit i;
//   1. per layer: claim views (L+0x32e0) while below L+0x32a2. For each: material_groups_build (f_80073410), the
//      view's flag bit 1 from the layer config, and each non-empty queue (count >= 1) takes the layer's sort mode
//      for it and is listed in L+0x32b8. The thread that completes the layer's views (L+0x32e4) clears L+0x3200
//      bit 12, sorts the list by record count (largest first) and sets M+0x218 bit i;
//   2. until M+0x210 and M+0x218 are full (snapshots taken before the pass): per layer with both bits, claim the
//      listed queues (L+0x32e8) and finish each non-empty one (draw_queue_finish: the sort keys, the queue's flags
//      and masks, the sort by key), then add the claimed count to L+0x32ec; then per layer f_80074b60 (hook: the
//      views' update), and a wait (hook) when not yet full.
// Single-threaded, phase 2 finds both masks full in its first pass whenever the layers' counters start at 0 (as
// job_list_reset leaves them) and M+0x20c / +0x210 / +0x218 start equal.
//
// The sorts are one heap sort (1-based, the build from n / 2 down, then the extraction that moves the root to the
// end; record_heap_sort's comments) with three orders: records ascending by the unsigned 64-bit sort key; the
// queue list by its signed record count, descending (a min-heap); the material groups ascending by depth, equal
// depths by min_key (A64 compares: a NaN difference neither picks the right child nor stops the sift).
//
// Exactness: index registers are 32-bit (sxtw) as in the code: exact for counts below 2^30. Not modelled: a negative
// count in material_groups_build (the do-while loops run ~2^32 times), a negative layer count in phase 0 (likewise),
// L+0x32b0 past L+0x32b4 (the code then sorts and claims entries past the list's capacity: the port reads them too).
//
// Game-state inputs (from captures): M+0x30/0x38 and the masks' start; per layer the view limit, count and views,
// the sort-mode bytes L+0x32a6.., the list capacity, the config word; per view the index, the queues' flags byte
// (bits 5) and item bit +9, the records (cull output) and their items' unk_10, flags, unk_28, model, material index;
// the models' view blocks (+0x40 .. +0x60) and spheres; the materials' group ids; the groups' queue pointers,
// capacity, entry limit and arrays. Counters: zero (job_list_reset).
#pragma once

#include <cstdint>

#include "port/render/draw_queue_types.h"

namespace hr::port::render {

/// HOOK f_80279140 (L): the layer's setup (phase 0; 0x80073954)
void hook_layer_queue_setup(QueueLayer& layer);
/// HOOK f_80074b60 (L, &{w core, w 0, b 0}): the layer's views update (phase 3; 0x80074740)
void hook_layer_views_update(QueueLayer& layer, uint32_t core);
/// HOOK 0x8007476c..0x800747a8: the wait between passes (the guarded static g_84e415f0 = f_80e5a620(), then
/// os_sleep_thread(os_convert_to_time_span([[g_84ca2d20]] / 50000)))
void hook_queue_wait();
/// HOOK nn::os::YieldThread (declared in render/job_scheduler.h)
void os_yield_thread();

/// f_835c3d30 (records, n) and the inline copies of mode 0 (0x8007411c..0x8007456c) and mode 1 (0x80074578..
/// 0x80074630): the heap sort, ascending by the unsigned sort key. n < 2: nothing
void record_heap_sort(ShapeListRecord** records, int32_t n);

/// f_800738e0 0x80073b40..0x80073df8: the queue list's heap sort by signed record count, descending (n >= 2)
void queue_list_sort(ViewQueue** list, int32_t n);

/// f_80073410 (G, view): the view's material groups over the two queues' records: each record's sub_index is its
/// material's group (in first-seen order), each group's depth the largest, min_key the smallest over its records;
/// the group list sorted (n >= 2)
void material_groups_build(MaterialGroups& g, uint16_t view);

/// f_800738e0 0x80073a5c..0x80073aec with B12..B17, B227, B228, B234..B237: one claimed view's gather
void view_queues_gather(QueueLayer& layer, int32_t claim);

/// f_800738e0 0x80073ee4..0x8007483c (count >= 1): one listed queue's finish: each record's sort key (bits 44..47
/// cleared; bit 45 set by QueueFlag::kKeyBit45), the flags' bits 0..1, the masks, then the sort by mode
void draw_queue_finish(ViewQueue& q);

/// f_800738e0 (M): one thread's run (all phases). tls_slot: w[[g_84ca78d0]] (the core index's slot, os_core.h)
void draw_queues_build(QueueManager& m, uint32_t tls_slot);

}  // namespace hr::port::render
