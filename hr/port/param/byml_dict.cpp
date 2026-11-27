// Verified against byml_try_get_int 0x805ce4c0..0x805ce648 and shape_block_lod_seed_write 0x800aa954..0x800aaf90,
// 0x800aab44..0x800abc3c by line on 2026-11-27: 0 deviations fixed; see param/byml_dict.h.
#include "port/param/byml_dict.h"

#include <cstring>

namespace hr::port::param {

namespace {

uint32_t rd32(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
uint64_t rd64(const uint8_t* p) { uint64_t v; std::memcpy(&v, p, 8); return v; }
uint32_t rev32(uint32_t v) { return __builtin_bswap32(v); }

// the 24-bit swap of a big-endian count / key index: and 0xff00; bfi #16, #8; bfxil (#24 or #16), #8
uint32_t swap24(uint32_t low24_src, uint32_t top_byte) {
    return (low24_src & 0xff00) | (low24_src & 0xff) << 16 | (top_byte & 0xff);
}

bool is_dict(uint8_t type) { return type == BymlType::kDict || type == BymlType::kDictAlt; }

}  // namespace

// 0x805ce4f4..0x805ce5d4 (B1..B11, B16); the inlined copies 0x800aa954..0x800aaa38 / 0x800aab44..0x800aac2c etc.
bool byml_dict_find(const BymlIter& it, const char* key, uint32_t& entry_word, uint32_t& value) {
    if (!is_dict(it.type)) return false;
    const uint8_t* file = it.file;
    uint16_t magic;
    std::memcpy(&magic, file, 2);                                                    // ldrh w21, [x10]
    const bool be = magic == kBymlBigEndianMagic;
    uint32_t kt = rd32(file + 4);
    if (be) kt = rev32(kt);                                                          // csel eq
    if (kt == 0) return false;                                                       // cbz w8
    const uint8_t* keys = file + (int64_t)(int32_t)kt;                               // add x8, x10, w8, sxtw
    uint64_t base = 0;
    if (keys[0] == BymlType::kKeyTableBased) {                                       // B16
        uint32_t o = rd32(keys + 4);
        if (be) o = rev32(o);
        base = rd64(keys + o);                                                       // ldr x9, [x8, w9, uxtw]
    }
    const uint8_t* node = file + it.node;                                            // ldr w11, [x0, #8]; add
    const uint32_t w0 = rd32(node);
    uint32_t count = w0 >> 8;                                                        // lsr w22, w11, #8
    if (be) count = swap24(count, w0 >> 24);                                         // B5
    if (count == 0) return false;
    const uint8_t* entries = node + 4;                                               // x23
    const uint8_t* offsets = keys + 4;                                               // x25
    const uint8_t* strings = keys + base;                                            // x26
    uint32_t lo = 0, hi = count;                                                     // w24, w22
    do {
        const uint32_t mid = (hi + lo) >> 1;                                         // add w; lsr #1
        const uint32_t e = rd32(entries + ((uint64_t)mid << 3));                     // ubfiz x8, x28, #3, #32
        const uint32_t idx = be ? swap24(e, e >> 16) : (e & 0xffffff);
        uint32_t so = rd32(offsets + ((uint64_t)idx << 2));                          // ldr w8, [x25, w8, uxtw #2]
        if (be) so = rev32(so);
        const int r = std::strcmp(key, (const char*)(strings + so));
        if (r == 0) {
            entry_word = e;
            uint32_t v = rd32(entries + ((uint64_t)mid << 3) + 4);
            if (be) v = rev32(v);
            value = v;
            return true;
        }
        if (r > 0) lo = mid + 1;                                                     // csinc w24, w24, w28, le
        else hi = mid;                                                               // csel w22, w22, w28, gt
    } while ((int32_t)lo < (int32_t)hi);                                             // b.lt
    return false;
}

// byml_try_get_int 0x805ce4c0
bool byml_try_get_int(const BymlIter& it, int32_t* out, const char* key) {
    uint32_t e = 0, v = 0;
    if (!byml_dict_find(it, key, e, v)) return false;
    if (e >> 24 != BymlType::kInt) return false;                                     // B11: lsr #24; cmp #0xd1
    *out = (int32_t)v;                                                               // B12
    return true;
}

// shape_block_lod_seed_write's float lookup (e.g. 0x800a9784..0x800a97a0, B237..B245, B299..B301)
uint32_t byml_dict_float_or_one(const BymlIter& it, const char* key) {
    uint32_t e = 0, v = 0;
    if (byml_dict_find(it, key, e, v) && (e & 0xff000000u) == (uint32_t)BymlType::kFloat << 24) return v;
    return 0x3f800000u;                                                              // mov w27, #0x3f800000
}

}  // namespace hr::port::param
