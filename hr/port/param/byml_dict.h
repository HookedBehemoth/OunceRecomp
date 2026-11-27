// Verified against byml_try_get_int 0x805ce4c0..0x805ce648 and shape_block_lod_seed_write's six inlined lookups by line on
// 2026-11-27: 0 deviations fixed. byml_try_get_int 0x805ce4c0 (99 insns, whole), and the dictionary float lookup
//   shape_block_lod_seed_write 0x800a9540 inlines six times (0x800a95e4.., 0x800a9610.., 0x800a9634..,
//   0x800a9658.., 0x800a9784.., 0x800a97a4.. with their out-of-line blocks 0x800aa954..0x800aaf90,
//   0x800aab44..0x800abc3c); byml_iter_size 0x80cc1f90 (27 insns) is described, not ported (see below).
//
// A BYML iterator (the engine's 0x10-byte value): the file, the node's offset in it and the node's type. A file
// whose first u16 is 0x5942 ("BY") is big-endian: every word read is byte-swapped (rev), the 24-bit counts and key
// indices by the bfi / bfxil pair. The dictionary node (type 0xc1 or 0xc4): word 0 the count (bits 8..31), then per
// entry 8 bytes: the key index (bits 0..23) and the value type (byte 3), and the value word. The key table is at the
// file's word +4 (signed; 0: no table); a key table node of type 0xc5 adds the 8-byte base it points at to the
// string offsets (offsets at table + 4, strings at table + base + offset). The lookup is a binary search with
// strcmp(key, entry key).
//
// byml_iter_size 0x80cc1f90 (x0 the iterator): the container's count (types 0xc0 / 0xc8, 0xc1, 0xc4 and
// (type & 0xe0) == 0x20; 0 otherwise). It reads only. shape_block_lod_seed_write calls it for (type & 0xe0) == 0x20
// and drops the result (then re-reads the type byte, which the call does not change): no effect, not ported.
#pragma once

#include <cstdint>

namespace hr::port::param {

/// The engine's BYML iterator. Owner: engine (the placement's user parameters)
struct BymlIter {
    const uint8_t* file = nullptr;   // +0x00: the file (header)
    uint32_t node = 0;               // +0x08: the node's offset in the file
    uint8_t type = 0;                // +0x0c: the node's type
};

namespace BymlType {
constexpr uint8_t kDict = 0xc1;
constexpr uint8_t kDictAlt = 0xc4;        // also searched as a dictionary (meaning U)
constexpr uint8_t kKeyTableBased = 0xc5;  // a key table whose strings sit at an 8-byte base
constexpr uint8_t kInt = 0xd1;
constexpr uint8_t kFloat = 0xd2;
}  // namespace BymlType

constexpr uint16_t kBymlBigEndianMagic = 0x5942;

/// The dictionary search both lookups inline: the entry's raw word (the file's byte order as read, type in bits
/// 24..31) and its value word (byte-swapped for a big-endian file). False when `it` is no dictionary, the file has no
/// key table, the dictionary is empty or the key is absent.
bool byml_dict_find(const BymlIter& it, const char* key, uint32_t& entry_word, uint32_t& value);

/// byml_try_get_int 0x805ce4c0(it, out, key): the int value of `key` (type 0xd1) into *out; false (out untouched)
/// otherwise
bool byml_try_get_int(const BymlIter& it, int32_t* out, const char* key);

/// The float lookup shape_block_lod_seed_write inlines: the value's bits when `key` holds a float (0xd2), else
/// 0x3f800000 (1.0)
uint32_t byml_dict_float_or_one(const BymlIter& it, const char* key);

}  // namespace hr::port::param
