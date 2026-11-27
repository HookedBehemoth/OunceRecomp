// submesh_boxes_world_update 0x800acd20 (header: hr/port/submesh_boxes_world_update.h). Block names (B<n>) are the
// function's basic blocks as `tools/re/re --game games/oot fn 0x800acd20` prints them.
#include "port/submesh_boxes_world_update.h"

#include <cmath>

namespace hr::port::ccs {

void submesh_boxes_world_update(const ShapeEntry& entry, const MatrixBuffer& mb, int32_t lod) {
    // B0, B1
    WorldBox* boxes = entry.q40;
    if (!boxes) return;
    const ShapeRes* res = entry.q00;
    if (res->b5a != 0) return;
    // B3..B12: the box offset of the LOD, the sum of the earlier LODs' counts (w12, 32 bits)
    const ShapeLod* lods = res->q18;
    uint32_t off = 0;
    if (lod >= 1)
        for (int32_t j = 0; j < lod; j++) off += lods[j].h34;
    // B13
    const uint32_t n = lods[(int64_t)lod].h34;                          // smaddl x8, w2, w10, x8
    if (n == 0) return;
    // B14
    const float* m = mb.q20 + 16 * (uint32_t)res->h54;
    WorldBox* out = boxes + (uint32_t)off;                              // mov w13, w12 (zero-extended)
    const ShapeBox* src = res->q38 + (int64_t)(int32_t)(off + (uint32_t)lod);   // add w12, w12, w2; smaddl (signed)
    // B15..B20 (B18 two boxes an iteration, B20 the odd one: the same operations)
    for (uint32_t j = 0; j < n; j++) {
        const ShapeBox& b = src[j];
        float c[4], e[4];
        for (int i = 0; i < 4; i++) {
            float v = m[i] * b.c[0];                                    // fmul v5, v1(col0), v0.s[0]
            v = std::fma(m[4 + i], b.c[1], v);                          // fmla v5, v2(col1), v0.s[1]
            v = std::fma(m[8 + i], b.c[2], v);                          // fmla v5, v3(col2), v0.s[0] (z)
            c[i] = v + m[12 + i];                                       // fadd v0, v5, v4(col3)
            float x = std::fabs(m[i]) * b.e[0];                         // fabs v1; fmul v1, v1, v4.s[0] (ex)
            const float y = std::fabs(m[4 + i]) * b.e[1];               // fabs v2; fmul v2, v2, v4.s[0] (ey)
            x = x + y;                                                  // fadd v1, v1, v2
            const float z = std::fabs(m[8 + i]) * b.e[2];               // fabs v2, v3; fmul v2, v2, v4.s[1] (ez)
            e[i] = z + x;                                               // fadd v1, v2, v1
        }
        for (int i = 0; i < 4; i++) {
            out[j].lo[i] = c[i] - e[i];                                 // fsub v2, v0, v1
            out[j].hi[i] = c[i] + e[i];                                 // fadd v0, v0, v1
        }
    }
}

}  // namespace hr::port::ccs
