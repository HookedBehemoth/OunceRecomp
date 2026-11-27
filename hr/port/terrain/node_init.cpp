// STATUS: verified against f_80a36ff0 0x80a36ff0..0x80a371c8 and f_83a6a4e0 0x83a6a4e0..0x83a6a51c by line on
// 2026-11-27: 0 deviations fixed (hook f_80062b70: {pointer, size} reloaded after it, as the engine does);
// tests/terrain_node_init seeds 1..3: 0 differ, coverage 133 / 133 (B19 by a stub rewriting the pointer; the real
// f_80062b70 never does), mutations 6 / 6.
// f_80a36ff0 0x80a36ff0..0x80a371c8 (118 instructions) and f_83a6a4e0 0x83a6a4e0..0x83a6a51c (15), see node_init.h.
// Integer only: the shifts mod 32 (lsl w), ldrsw / sxtw indices, byte stores of the w-register results.
#include "port/terrain/node_init.h"

#include <cstring>

namespace hr::port::terrain {

uint32_t tera_crc32_step(uint32_t crc, uint64_t value, uint32_t bits) {
    for (uint32_t b = 0; b < bits; b++) {                                // the data bits, low bit first
        const uint32_t bit = (crc ^ static_cast<uint32_t>(value >> b)) & 1u;
        crc = (crc >> 1) ^ (bit != 0 ? 0xedb88320u : 0u);
    }
    return crc;
}

uint32_t tera_node_attach(TeraNode* parent, int32_t index, TeraNode* child) {
    if (child == nullptr) return 0;                                      // cbz x2
    TeraNode** slot = &parent->children[index];                          // [x8, w1, sxtw #3]
    if (*slot != nullptr) return 0;
    const uint32_t b = child->bits;
    child->parent = parent;
    child->bits = static_cast<uint8_t>((b & 0xffffff8fu) | ((static_cast<uint32_t>(index) & 7u) << 4));   // ubfiz #4, #3
    *slot = child;
    return 1;
}

uint32_t tera_node_init(TeraNode* node, const TeraNodeInitArgs* args) {
    // B0..B2: the link
    TeraNode* parent = args->parent;
    if (parent != nullptr) {
        const int64_t index = args->child_index;                         // ldrsw x8, [x1, #8]
        TeraNode** slot = &parent->children[index];
        if (*slot != nullptr) return 0;                                  // B23
        node->parent = parent;
        node->bits = static_cast<uint8_t>((node->bits & 0xffffff8fu) | ((static_cast<uint32_t>(index) & 7u) << 4));
        *slot = node;
    }
    // B3
    char text[0x20];
    text[0x1f] = 0;                                                      // strb wzr, [sp, #0x2b]
    text[0] = 0;                                                         // strb wzr, [sp, #0xc]
    node->serial = (node->serial & 0xc0000000u) | (args->serial & 0x3fffffffu);   // bfxil w10, w9, #0, #0x1e
    uint32_t b = node->bits | 0xffffff80u;
    node->bits = static_cast<uint8_t>(b);
    b = (b & 0xfffffff0u) | (args->level & 0xfu);                        // bfxil w9, w10, #0, #4
    node->bits = static_cast<uint8_t>(b);
    TeraNameBuffer buffer{text, 0x20};
    // B4: the depth and the path
    uint32_t depth = 0xffffffffu, path = 0, shift = 0;
    for (const TeraNode* x = node; x != nullptr; x = x->parent) {
        depth++;
        path = (((static_cast<uint32_t>(x->bits) >> 4) & 3u) << (shift & 31)) | path;   // lsl w10, w10, w8
        shift += 2;
    }
    // B5
    tera_name_format(&buffer, "%X%X%08X", args->size_lz, depth, path);
    buffer.data[static_cast<int64_t>(buffer.size) - 1] = 0;              // ldrsw; sturb wzr, [x8, #-1]
    node->name_end = 0;                                                  // strb wzr, [x19, #0x4a]
    const char* src = buffer.data;
    uint8_t* name = reinterpret_cast<uint8_t*>(node->name);
    uint32_t crc;
    if (reinterpret_cast<const uint8_t*>(src) == name) {                 // B19
        node->name_length = 0;
        crc = 0xffffffffu;
    } else {
        // B6..B11: strlen up to 0x400000
        uint64_t len = 0;
        if (src != nullptr && src[0] != 0) {
            uint64_t i = 0;
            for (;;) {
                if (i == 0x400000) { len = 0; break; }
                const char c = src[1 + i];
                len = i + 1;
                i = len;
                if (c == 0) break;
            }
        }
        // B12
        const uint32_t n = static_cast<uint32_t>(len) < 10u ? static_cast<uint32_t>(len) : 10u;   // cmp w22, #0xa; csel lo
        std::memcpy(name, src, n);
        name[n] = 0;                                                     // strb wzr, [x20, w21, uxtw]
        node->name_length = static_cast<uint8_t>(n);
        crc = 0xffffffffu;
        const uint8_t* p = name;
        if (static_cast<uint32_t>(len) >= 8u) {                          // cmp w22, #8; b.lo
            uint64_t q;
            std::memcpy(&q, p, 8);
            crc = tera_crc32_step(crc, q, 64);                           // crc32x
            p = name + static_cast<uint64_t>((n >> 3) - 1u) * 8 + 8;
        }
        if (n & 4u) {                                                    // crc32w
            uint32_t w;
            std::memcpy(&w, p, 4);
            p += 4;
            crc = tera_crc32_step(crc, w, 32);
        }
        if (n & 2u) {                                                    // crc32h
            uint16_t h;
            std::memcpy(&h, p, 2);
            p += 2;
            crc = tera_crc32_step(crc, h, 16);
        }
        if (n & 1u) crc = tera_crc32_step(crc, *p, 8);                   // crc32b
    }
    node->name_hash = ~crc;                                              // B17: mvn; str w8, [x19, #0x4c]
    return 1;
}

}  // namespace hr::port::terrain
