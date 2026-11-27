// STATUS: verified against f_80a33720, f_80a33a00, f_80a33960, f_80a33690, f_8034b0c0 and f_8034b240 by line on
// 2026-11-27: 0 deviations fixed (hooks f_80a34640 / f_8019d5e0 / f_80a33ad0: arguments, bit 0 of the first's result,
// the re-reads after them); tests/terrain_node_ids seeds 1..3: 0 differ, coverage 367 / 369 (0x8034b234..0x8034b238
// unreachable: i <= n / 2), mutations 7 / 7.
// f_80a33720 0x80a33720..0x80a33958 (142 instructions), f_80a33a00 0x80a33a00..0x80a33ad0 (52), f_80a33960
// 0x80a33960..0x80a339fc (39), f_80a33690 0x80a33690..0x80a33714 (33), f_8034b0c0 0x8034b0c0..0x8034b23c (95) and
// f_8034b240 (8), see node_ids.h. Integer only: the w-register arithmetic wraps, the compares are the code's (signed
// lt / ge / gt / le, unsigned lo / hi / ls), the indices sign-extended (sxtw) where the code does.
#include "port/terrain/node_ids.h"

#include <cstring>

namespace hr::port::terrain {

void tera_node_levels(TeraNode* node, uint32_t* max_level, uint32_t path) {
    for (;;) {                                                           // B1 (the tail loop over child 3)
        uint32_t level = 0;
        if (node->parent != nullptr) level = (node->parent->bits + 1u) & 0xfu;   // ldrb; add; and #0xf
        uint32_t b = (node->bits & 0xfffffff0u) | level;
        node->bits = static_cast<uint8_t>(b);                            // strb w9, [x20]
        if (*max_level < level) {                                        // cmp w10, w8; b.lo B13
            *max_level = level;
            b = node->bits;                                              // ldrb w9, [x20]
        }
        const uint32_t p = path | ((b >> 4) & 3u);                       // ubfx w8, w9, #4, #2; orr
        path = p << 2;
        node->path = p;                                                  // str w8, [x20, #8]
        if (node->children[0] != nullptr) tera_node_levels(node->children[0], max_level, path);
        if (node->children[1] != nullptr) tera_node_levels(node->children[1], max_level, path);
        if (node->children[2] != nullptr) tera_node_levels(node->children[2], max_level, path);
        node = node->children[3];                                        // ldr x20, [x20, #0x38]
        if (node == nullptr) return;
    }
}

void tera_node_ids_at_level(TeraNode* node, uint32_t level, uint32_t* counter) {
    for (;;) {
        if (level == (node->bits & 0xfu)) {                              // B10
            node->id = static_cast<uint16_t>(*counter);                  // strh w8, [x20, #2]
            *counter = *counter + 1u;
            return;
        }
        if (node->children[0] != nullptr) tera_node_ids_at_level(node->children[0], level, counter);
        if (node->children[1] != nullptr) tera_node_ids_at_level(node->children[1], level, counter);
        if (node->children[2] != nullptr) tera_node_ids_at_level(node->children[2], level, counter);
        node = node->children[3];
        if (node == nullptr) return;
    }
}

void tera_node_table_fill(TeraScene* scene, TeraNode* node) {
    for (;;) {
        const uint64_t id = node->id;                                    // ldrh w8, [x19, #2]
        const uint32_t count = static_cast<uint32_t>(scene->node_count);
        scene->node_table[count > id ? id : 0] = node;                   // cmp w9, w8; csel hi; str
        if (node->children[0] != nullptr) tera_node_table_fill(scene, node->children[0]);
        if (node->children[1] != nullptr) tera_node_table_fill(scene, node->children[1]);
        if (node->children[2] != nullptr) tera_node_table_fill(scene, node->children[2]);
        node = node->children[3];
        if (node == nullptr) return;
    }
}

int32_t tera_node_serial_compare(const TeraNode* a, const TeraNode* b) {
    const uint32_t x = a->serial & 0x3fffffffu, y = b->serial & 0x3fffffffu;
    const int32_t gt = x > y ? 1 : 0;                                    // cset hi
    return x >= y ? gt : -1;                                             // csinv w0, w8, wzr, hs
}

void tera_node_heap_sort(int32_t count, TeraNode** entries, int32_t (*compare)(const TeraNode*, const TeraNode*)) {
    // B0
    const int32_t n = count;                                             // ldr w21, [x0]
    if (n < 2) return;
    TeraNode** const a = entries - 1;                                    // x23: a[1..n]
    auto at = [&](int64_t i) -> TeraNode*& { return a[i]; };
    const auto neg = [](int32_t r) { return static_cast<uint32_t>(r) >> 31; };
    // B1..B8: the heap
    int64_t i = static_cast<uint32_t>(n) >> 1;                           // lsr x24, x21, #1
    int32_t hole;
    for (;;) {
        TeraNode* v = at(i);                                             // B2
        int32_t c = static_cast<int32_t>(static_cast<uint32_t>(i) << 1);
        if (c > n) {
            hole = static_cast<int32_t>(i);                              // B23
        } else {
            int32_t h = static_cast<int32_t>(i);                         // B3: w25
            for (;;) {
                int32_t pick;
                if (c >= n) {
                    pick = c;                                            // B22
                } else {                                                 // B5
                    TeraNode** p = entries + static_cast<uint32_t>(c);   // add x9, x22, w27, uxtw #3
                    pick = static_cast<int32_t>(static_cast<uint32_t>(c) | neg(compare(p[-1], p[0])));
                }
                if ((compare(v, at(pick)) & 0x80000000) == 0) {          // B6: tbz w0, #31
                    hole = h;                                            // B21
                    break;
                }
                at(h) = at(pick);                                        // B7
                c = static_cast<int32_t>(static_cast<uint32_t>(pick) << 1);
                h = pick;
                if (!(c <= n)) {
                    hole = pick;
                    break;
                }
            }
        }
        i = i - 1;                                                       // B8: subs x24, x24, #1
        at(hole) = v;
        if (!(i > 0)) break;
    }
    // B9..B19: the extraction
    int64_t m = static_cast<uint32_t>(n);                                // x21
    TeraNode* v = at(m);
    at(m) = entries[0];
    if (n == 2) {
        entries[0] = v;                                                  // B19
        return;
    }
    for (;;) {
        const int64_t size = m;                                          // B10: x24
        m = m - 1;
        int32_t h = 1, c = 2, pick;
        for (;;) {
            int64_t ci = c;                                              // B11: sxtw x28, w27
            if (m <= static_cast<int64_t>(c)) {
                pick = c;                                                // B18
            } else {                                                     // B12
                TeraNode** p = entries + ci;
                pick = static_cast<int32_t>(static_cast<uint32_t>(c) | neg(compare(p[-1], p[0])));
                ci = pick;
            }
            if ((compare(v, a[ci]) & 0x80000000) == 0) {                 // B13
                pick = h;                                                // B17
                break;
            }
            TeraNode* moved = a[ci];                                     // B14
            c = static_cast<int32_t>(static_cast<uint32_t>(pick) << 1);
            at(h) = moved;
            h = pick;
            if (!(size > static_cast<int64_t>(c))) break;
        }
        at(pick) = v;                                                    // B15
        v = at(m);
        at(m) = entries[0];
        if (static_cast<uint64_t>(m) <= 2) break;                        // cmp x21, #2; b.ls B19
    }
    entries[0] = v;                                                      // B19
}

void tera_scene_node_ids(TeraScene* scene) {
    uint32_t top_level = 0;                                              // w22
    if (scene->root == nullptr) {                                        // B32
        std::memset(scene->level_ends, 0, sizeof(scene->level_ends));
    } else {
        uint32_t max_level = 0, counter = 0;                             // [x29, #0x18], [x29, #0x1c]
        uint16_t ends[16] = {};
        TeraNode* top;
        TeraNode* x = scene->root;
        do {                                                             // B2
            top = x;
            x = x->parent;
        } while (x != nullptr);
        tera_node_levels(top, &max_level, 0);
        top_level = max_level;
        uint32_t l = 0;
        do {                                                             // B4
            tera_node_ids_at_level(top, l, &counter);
            ends[static_cast<int32_t>(l)] = static_cast<uint16_t>(counter);
            l++;
        } while (l <= top_level);
        if (top_level <= 0xf) {                                          // B5..B7
            for (uint32_t k = top_level; k < 16; k++) ends[k] = static_cast<uint16_t>(counter);
        }
        std::memcpy(scene->level_ends, ends, sizeof(ends));              // B8
    }
    // B9..B13: the id table
    const int32_t count = scene->node_count;
    scene->max_level = static_cast<uint8_t>(top_level);
    if (count >= 1) {
        for (uint64_t k = 0; k != static_cast<uint64_t>(static_cast<uint32_t>(count)); k++)
            scene->node_table[k] = nullptr;                              // ldr x10, [x19, #0x58] each time
    }
    if (scene->root != nullptr) tera_node_table_fill(scene, scene->root);
    // B14..B18: the list
    scene->list_count = 0;
    uint32_t l = scene->max_level;
    if (scene->level_ends[l] != 0) {
        int32_t w = 0;
        uint64_t k = 0;
        do {
            if (w < scene->list_capacity) {                              // cmp w10, w12; b.ge
                const uint64_t idx = k < static_cast<uint32_t>(scene->node_count) ? k : 0;   // csel lo
                TeraNode* node = scene->node_table[idx];
                scene->list[w] = node;                                   // str x11, [x12, w10, sxtw #3]
                w = static_cast<int32_t>(static_cast<uint32_t>(scene->list_count) + 1u);
                scene->list_count = w;
                l = scene->max_level;
            }
            k++;
        } while (k < scene->level_ends[l]);                              // b.lo
    }
    // B19
    tera_node_heap_sort(scene->list_count, scene->list, tera_node_serial_compare);
    if ((tera_scene_request_levels(scene, scene->request_levels, 1) & 1u) != 0) tera_scene_stream_refresh(scene, 0, 1);
    // B20..B31
    void** views = scene->views;
    if (views == nullptr) return;
    const auto has = [](void* v) {
        if (v == nullptr) return false;
        uint64_t q;
        std::memcpy(&q, static_cast<uint8_t*>(v) + 0x10, 8);
        return q != 0;
    };
    if (!has(views[0]) && !has(views[1]) && !has(views[2])) return;
    const uint32_t n = scene->view_count;                                // B23
    for (uint32_t i = 0; i != n; i++) tera_scene_view_refresh(scene, i, 1);
}

}  // namespace hr::port::terrain
