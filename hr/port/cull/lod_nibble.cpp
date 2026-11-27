// The per-view LOD nibble (cull_instance_lod_nibble_store 0x835b2190); the overview is in cull/lod_nibble.h.
#include "port/cull/lod_nibble.h"

namespace hr::port::cull {

/// The nibble of view v in parity p sits at bit 16p + 4v of Instance::lod_nibbles. The store happens only when the
/// nibble differs, and then also sets InstanceFlag::kLodChanged, so the consumers can tell a changed LOD. (0x835b2190..
/// 0x835b21e8)
void cull_instance_lod_nibble_store(Instance& inst, uint8_t lod, uint32_t view, uint32_t parity) {
    const uint32_t sh = ((parity & 1) << 4) + (view << 2);                // ubfiz; add
    const uint32_t m = 0xfu << (sh & 31);
    const uint32_t v = (uint32_t)(lod & 0xf) << (sh & 31);
    const uint32_t w = inst.lod_nibbles;
    if ((m & w) != v) {
        inst.lod_nibbles = (w & ~m) | v;
        inst.flags = (uint16_t)(inst.flags | InstanceFlag::kLodChanged);
    }
}

}  // namespace hr::port::cull
