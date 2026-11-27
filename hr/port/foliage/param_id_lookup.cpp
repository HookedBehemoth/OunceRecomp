// UNVERIFIED vegetation_shootbranch_id_lookup 0x80cb2560, vegetation_shootleaf_id_lookup 0x80cb20c0, f_80cb2320,
// murmur3_32 0x801939e0, the maps' insert and value steps. Ranges: param_id_lookup.h.
#include "port/foliage/param_id_lookup.h"

#include <cstring>

namespace hr::port::foliage {

uint32_t murmur3_32(const char* s, uint32_t h) {
    const uint8_t* p = (const uint8_t*)s;
    const uint32_t len = (uint32_t)std::strlen(s);
    auto mix = [](uint32_t k) {
        k *= 0xcc9e2d51u;
        k = (k << 15) | (k >> 17);
        return k * 0x1b873593u;
    };
    uint32_t i = 0;
    for (; i + 4 <= len; i += 4) {
        const uint32_t k = p[i] | (uint32_t)p[i + 1] << 8 | (uint32_t)p[i + 2] << 16 | (uint32_t)p[i + 3] << 24;
        h ^= mix(k);
        h = ((h << 13) | (h >> 19)) * 5u + 0xe6546b64u;
    }
    const uint32_t rest = len - i;
    if (rest) {
        uint32_t k = p[i];
        if (rest >= 2) k |= (uint32_t)p[i + 1] << 8;
        if (rest >= 3) k |= (uint32_t)p[i + 2] << 16;
        h ^= mix(k);
    }
    h ^= len;
    h ^= h >> 16;
    h *= 0x85ebca6bu;
    h ^= h >> 13;
    h *= 0xc2b2ae35u;
    return h ^ (h >> 16);
}

std::string param_path_stem(const char* path) {
    std::string s(path);
    const size_t len = std::strlen(path);
    uint32_t dots = 0;
    for (size_t n = len; n >= 1; --n) {                     // u6 = n, u3 = n - 1; while 1 < u6
        const size_t at = n - 1;
        const char c = s[at];
        if (c == '.') {
            if (dots == 0) {
                dots = 1;
            } else {
                ++dots;
                if (dots != 2) continue;                    // a third '.' is kept
            }
            s[at] = 0;                                      // 0x80cb23d8
        } else if (c == '/') {
            return std::string(s.c_str() + at + 1);         // a2 = str + u6; the '/' cut
        }
    }
    return std::string(s.c_str());                          // 0x80cb23b4: no '/': the whole (cut) string
}

int32_t param_id_map_find(const ParamIdMap& map, uint32_t key) {
    const uint32_t cap = (uint32_t)map.slots.size();
    if (key == 0 || cap == 0) return -1;
    const uint32_t start = key % cap;
    uint32_t i = start;
    do {
        const uint32_t k = map.slots[i][0];
        if (k == key) return (int32_t)map.slots[i][1];
        if (k == 0) return -1;
        i = (i + 1 < cap) ? i + 1 : 0;
    } while (i != start);
    return -1;
}

int32_t vegetation_param_id_lookup(const ParamIdMap& map, const char* name) {
    if (name[0] == 0) return -1;
    char buf[0x100];
    const size_t n = strnlen(name, 0xff);                   // copied, at most 0xff bytes
    std::memcpy(buf, name, n);
    buf[n] = 0;
    const std::string stem = param_path_stem(buf);
    return param_id_map_find(map, murmur3_32(stem.c_str(), 0));
}

void param_id_map_init(ParamIdMap& map, uint32_t n) {
    map.slots.assign((size_t)n * 2, {0u, 0u});
    map.used = 0;
}

void param_id_map_insert(ParamIdMap& map, uint32_t key) {
    const uint32_t cap = (uint32_t)map.slots.size();
    if (key == 0 || cap == 0) return;
    const uint32_t start = key % cap;
    uint32_t i = start;
    do {
        const uint32_t k = map.slots[i][0];
        if (k == 0) {
            map.slots[i] = {key, 0u};
            ++map.used;
            return;
        }
        if (k == key) return;
        i = (i + 1 < cap) ? i + 1 : 0;
    } while (i != start);
}

void param_id_map_set(ParamIdMap& map, uint32_t key, uint32_t value) {
    const uint32_t cap = (uint32_t)map.slots.size();
    if (key == 0 || cap == 0) return;
    const uint32_t start = key % cap;
    uint32_t i = start;
    do {
        const uint32_t k = map.slots[i][0];
        if (k == key) {
            map.slots[i][1] = value;
            return;
        }
        if (k == 0) return;
        i = (i + 1 < cap) ? i + 1 : 0;
    } while (i != start);
}

}  // namespace hr::port::foliage
