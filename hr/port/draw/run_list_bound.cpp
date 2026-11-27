// draw_run_list_bound 0x835b4c50 (the whole span 0x835b4c50..0x835b4c68); the overview is in draw/run_list_bound.h.
#include "port/draw/run_list_bound.h"

namespace hr::port::draw {

int32_t draw_run_list_bound(int32_t lod_count, int32_t submesh_count) {
    int32_t half = (int32_t)((uint32_t)submesh_count + 1);                  // 0x835b4c50
    half = (int32_t)((uint32_t)half + ((uint32_t)half >> 31)) >> 1;
    return (lod_count > 1 ? submesh_count : half) + 1;                      // csel gt
}

}  // namespace hr::port::draw
