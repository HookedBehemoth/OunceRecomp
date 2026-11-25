// A map's baked light probes (probe_bake_load, probe_meta_parse 0x80a9e1a0): romfs Bake/Probe/Scene/<map>/ meta.bkprmb, resident.bkprcb
// and per top cell X<x>_Y<y>_Z<z>_<lod>.bkprb, built into the five buffers the game's programs read through the 0x40-byte
// pointer table (gsys_user5 of the model and foliage stages; ProbeReference of volume fog 879):
//   A: u32 strides (16, 32, 128)    B: meta.bkprmb's first 0x40 bytes (origin, cell size, dims)
//   C: per top cell uint4 (brick base, n, probe base, probe count)
//   D: per brick 8 u16 corner indices (relative to the cell's probe base), float4 (offset xyz, size)
//   E: per probe float3 position, u32 w, 7 float4 (the file's 28 halves; denormals to signed zero)
// (gpu_calc_block_create 0x80c5c5a0 holds the five buffers. C: the layout matches the Deku capture byte for byte.)
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "assets.h"
#include "gpu.h"
#include "pool.h"

namespace hr {

class Probes {
public:
    /// The map's files; per cell the level the game's streaming picks for the eye (f_82d03520; null: every cell level 0)
    /// at its finest file. A map without files is no error (empty()). False: a file did not parse (error says why)
    bool load(Device& dev, Pool& pool, Assets& assets, const std::string& map, const float* eye, std::string& error);
    void unload();
    ~Probes() { unload(); }
    bool empty() const { return !data_.buffer; }

    /// The pointer table (5 guest addresses: A, B, C, D, E); zeros when empty
    uint8_t table[0x40] = {};
    std::vector<std::string> notes;

private:
    Device* dev_ = nullptr;
    Pool* pool_ = nullptr;
    Buffer data_;          // (A at 0, B at 0x40, C at 0x80; D and E each from a granule boundary)
    uint64_t guest_ = 0;
};

}  // namespace hr
