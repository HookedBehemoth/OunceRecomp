// The next run of visible submeshes (header: hr/port/cull_submesh_next_visible.h).
#include "port/cull_submesh_next_visible.h"

namespace hr::port {

namespace {

/// 0x800a8238..0x800a82d0 / 0x800a8338..0x800a83b4: true when box i passes V
bool box_passes(const CullBox& b, const CullVolume& v) {
    if (v.we4 != 0 && cull_volume_box_outside(v, b)) return false;
    const int32_t n = v.we0;
    if (n < 1) return true;
    for (int32_t k = 0; k < n; k++)
        if (cull_volume_plane_outside(v.planes[k], b)) return false;
    return true;
}

}  // namespace

bool cull_submesh_next_visible(const CcsShapeEntry& entry, CullSubmeshCursor& c, const CullVolume& v, int32_t lod) {
    const CcsFshp& S = *entry.q00;
    if (lod >= (int32_t)S.b5b) return false;                               // 0x800a8124..0x800a8160
    const CcsMesh* meshes = S.q18;
    uint32_t base = 0;                                                     // w10 (0x800a8134..0x800a81f4)
    for (int32_t l = 0; l < lod; l++) base = base + meshes[l].h34;
    const CullBox* boxes = entry.q40 + base;                               // 0x800a81f8..0x800a81fc
    const int32_t n = meshes[lod].h34;                                     // w9
    int32_t first = c.w00;                                                 // w10
    c.w08 = first;
    int32_t next;                                                          // w11
    if (first >= n) {                                                      // 0x800a82f0
        next = (int32_t)((uint32_t)first + 1);                             // wraps at INT_MAX (header: listed)
        c.w00 = next;
        c.w0c = (int32_t)((uint32_t)next - (uint32_t)first);
        return false;
    }
    int32_t i = first;                                                     // x11
    for (;;) {
        if (box_passes(boxes[i], v)) break;                                // 0x800a8238..0x800a82d0
        i = i + 1;                                                         // 0x800a8228
        c.w08 = i;
        if (i == n) {                                                      // 0x800a83bc
            next = n + 1;
            c.w00 = next;
            c.w0c = next - n;
            return false;
        }
    }
    first = i;                                                             // 0x800a82d4
    next = i + 1;
    c.w00 = next;
    while (next < n) {                                                     // 0x800a8308..0x800a83b8
        if (!box_passes(boxes[next], v)) break;
        next = next + 1;
        c.w00 = next;
    }
    c.w0c = next - first;                                                  // 0x800a83d8
    return true;
}

}  // namespace hr::port
