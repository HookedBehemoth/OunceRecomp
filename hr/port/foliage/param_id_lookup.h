// UNVERIFIED vegetation_shootbranch_id_lookup 0x80cb2560 (0x80cb2560..0x80cb2690), vegetation_shootleaf_id_lookup
// 0x80cb20c0 (0x80cb20c0..0x80cb21f0), f_80cb2320 (the path split, 0x80cb2320..0x80cb2554), murmur3_32 0x801939e0,
// and the maps' insert (in vegetation_res_lists_load 0x82c24db0: 0x82c28768..0x82c287b8 for mgr+0x820, 0x82c2921c..
// for mgr+0x880) and value pass (0x82c2ba00..0x82c2bb14, 0x82c2bdf4..)
//
// The two lookups are the same code on different maps: the ShootBranch map mgr+0x820 and the ShootLeaf map mgr+0x880
// (each {+0 slots (u32 key, u32 value), +8 used, +0xc capacity}). name: empty -> -1; else copied into a 0x100 buffer
// (at most 0xff bytes), split by f_80cb2320 (the stem: after the last '/', before the last two '.'), hashed with
// murmur3_32 (seed 0); a zero hash or capacity -> -1; else linear probe from hash % capacity: the key's value, -1 at
// an empty slot or after a full wrap.
//
// The maps (G, built at the lists' load): capacity 2 * the list's size, slots zeroed; per list entry in order, the
// key murmur3_32(the entry's stem) inserted by the same probe (a key already present is kept; value 0); then per entry
// k the value: the running id of the entries whose resource resolves, or -1 (0x82c2bc48). The entry's stem in the
// builder is cut by its own code (after '/', minus a suffix: 0x82c284fc..0x82c28608), I: the same stem as
// f_80cb2320's for the lists' paths.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace hr::port::foliage {

/// The map {+0 slots, +0xc capacity = slots.size()}
struct ParamIdMap {
    std::vector<std::array<uint32_t, 2>> slots;   // (key, value); key 0: empty
    uint32_t used = 0;                            // +8
};

/// murmur3_32 0x801939e0: MurmurHash3_x86_32 of the C string's bytes
uint32_t murmur3_32(const char* s, uint32_t seed);

/// f_80cb2320's stem (its third output, a2): the part after the last '/', with the last two '.'-suffixes cut
std::string param_path_stem(const char* path);

/// The probe of the lookups: the value, or -1
int32_t param_id_map_find(const ParamIdMap& map, uint32_t key);

/// vegetation_shootbranch_id_lookup / vegetation_shootleaf_id_lookup (map, name)
int32_t vegetation_param_id_lookup(const ParamIdMap& map, const char* name);

/// The builder's steps: an empty map of capacity 2 * n; insert a key (value 0); set a present key's value
void param_id_map_init(ParamIdMap& map, uint32_t n);
void param_id_map_insert(ParamIdMap& map, uint32_t key);
void param_id_map_set(ParamIdMap& map, uint32_t key, uint32_t value);

}  // namespace hr::port::foliage
