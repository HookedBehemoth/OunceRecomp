// STATUS: verified against f_80a33720, f_80a33a00, f_80a33960, f_80a33690, f_8034b0c0 and f_8034b240 by line on
// 2026-11-27: 0 deviations fixed (hooks f_80a34640 / f_8019d5e0 / f_80a33ad0: arguments, bit 0 of the first's result,
// the re-reads after them); tests/terrain_node_ids seeds 1..3: 0 differ, coverage 367 / 369 (0x8034b234..0x8034b238
// unreachable: i <= n / 2), mutations 7 / 7.
//
// The node ids (TeraNode +2, the residency bit index node_residency.h sets) are computed after a tscb load by
// tera_scene_node_ids = f_80a33720 (142 instructions; from tera_scene_load_tscb and f_80a34330):
//   - from the topmost ancestor of the scene's root (+8; none: the level ends are zeroed, max level 0):
//     tera_node_levels (f_80a33a00) gives every node its level (the parent's + 1, mod 16; the top 0) and path code
//     (+8: the child indices from bits 4..5 of each node's byte +0, base 4, the top's own index included) and the max
//     level; tera_node_ids_at_level (f_80a33960) numbers the nodes of level 0, then 1, ... through the max level in
//     depth-first order (children 0..3) from one counter, so ids are breadth-ordered by level; the counter after level
//     l is level_ends[l] (+0x1e48, u16, padded to 16 entries with the last);
//   - the max level goes to +7; the id table (+0x50 count, +0x58) is cleared and filled from the root by
//     tera_node_table_fill (f_80a33690: table[id < count ? id : 0] = node);
//   - the list (+0x60 count, +0x64 capacity, +0x68) gets table[0 .. level_ends[max level]) (index past the table: 0)
//     while below the capacity, then is sorted by tera_node_heap_sort (f_8034b0c0, a heap sort) with
//     tera_node_serial_compare (f_8034b240: the serials' low 30 bits, -1 / 0 / 1): a max-heap, so ascending;
//   - then the hooks: f_80a34640(scene, +0x2db1, 1) (the resource requests of the top levels, streaming); when it
//     returns bit 0, f_8019d5e0(scene, 0, 1) (the stream refresh); when any of the views +0x78[0..2] has a nonzero
//     +0x10, f_80a33ad0(scene, i, 1) for every view index i < +0x1e28 (the views' refresh).
// The serial (+4) is file order: f_80a36ff0 stores the scene's counter +0x2db4 into each new node (tree building).
#pragma once

#include <cstdint>

#include "port/terrain/ground_select.h"

namespace hr::port::terrain {

/// f_80a33720
void tera_scene_node_ids(TeraScene* scene);
/// f_80a33a00 (x0 = the node, x1 = the max level, w2 = the path so far, shifted)
void tera_node_levels(TeraNode* node, uint32_t* max_level, uint32_t path);
/// f_80a33960 (x0 = the node, w1 = the level, x2 = the counter)
void tera_node_ids_at_level(TeraNode* node, uint32_t level, uint32_t* counter);
/// f_80a33690 (x0 = the scene, x1 = the node)
void tera_node_table_fill(TeraScene* scene, TeraNode* node);
/// f_8034b240: -1 / 0 / 1 by the serials' low 30 bits
int32_t tera_node_serial_compare(const TeraNode* a, const TeraNode* b);
/// f_8034b0c0 (x0 = the list {s32 count, +8 entries}: scene +0x60; x1 = a pointer to the comparator; the port takes
/// the count, the entries and the comparator)
void tera_node_heap_sort(int32_t count, TeraNode** entries, int32_t (*compare)(const TeraNode*, const TeraNode*));

// ---- engine functions the integration defines ----

/// f_80a34640 (scene, levels, 1): requests the resources of the top levels (streaming); bit 0 of the result
uint32_t tera_scene_request_levels(TeraScene* scene, uint32_t levels, uint32_t request);
/// f_8019d5e0 (scene, 0, 1): the stream refresh
void tera_scene_stream_refresh(TeraScene* scene, uint32_t a, uint32_t b);
/// f_80a33ad0 (scene, view index, 1): the view's refresh
void tera_scene_view_refresh(TeraScene* scene, uint32_t view, uint32_t flag);

}  // namespace hr::port::terrain
