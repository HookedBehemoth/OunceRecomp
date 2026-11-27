#include <cstdio>
#include <cstring>
#include <vector>
#include "port/render/cull_cpu_shapes.h"
#include "gen.h"
using namespace hr::port;
using namespace hr::port::cull;
using hr::port::render::SubmeshOccluder;
static Case C;
template <class T> static T rd(const u8* p, u32 off) { T v; memcpy(&v, p + off, sizeof v); return v; }
int main() {
    u32 n = 400000;
    std::vector<OccluderDepthCell> dc(MAXD); std::vector<OccluderPyramidCell> pc(MAXP); std::vector<OccluderLevel> lv(8);
    for (u32 i = 0; i < n; i++) {
        gen_case(&C, i);
        SubmeshOccluder o;
        o.flags = rd<u32>(C.O, 0);
        o.depth_row_stride = rd<int32_t>(C.O, 0x5c0);
        o.depth_floor = rd<float>(C.O, 0x5c8);
        o.grid_nx_minus_1 = rd<u16>(C.O, 0x5d0); o.grid_ny_minus_1 = rd<u16>(C.O, 0x5d2);
        o.projection_scale[0] = rd<float>(C.O, 0x5d4); o.projection_scale[1] = rd<float>(C.O, 0x5d8);
        o.projection_offset[0] = rd<float>(C.O, 0x5dc); o.projection_offset[1] = rd<float>(C.O, 0x5e0);
        o.skip_depth = rd<float>(C.O, 0x6a0);
        o.pyramid_cell_count = rd<u32>(C.O, 0x6b0); o.level_count = rd<u32>(C.O, 0x6c0);
        o.top_level = C.O[0x6da]; o.corner_points = C.O[0x6df];
        for (int r = 0; r < 3; r++) for (int k = 0; k < 4; k++) o.view_rows[r][k] = rd<float>(C.O, 0x328 + 0x10 * r + 4 * k);
        for (u32 j = 0; j < MAXD; j++) { dc[j].far_depth = rd<float>(C.depth, 8 * j); dc[j].bits = C.depth[8 * j + 7]; }
        for (u32 j = 0; j < MAXP; j++) { pc[j].far_depth = rd<float>(C.pyr, 12 * j); pc[j].near_depth = rd<float>(C.pyr, 12 * j + 4); pc[j].undecided = C.pyr[12 * j + 8]; }
        for (u32 j = 0; j < 8; j++) { lv[j].row_stride = rd<u16>(C.lev, 6 * j); lv[j].first_cell = rd<u16>(C.lev, 6 * j + 4); }
        o.depth_cells = dc.data(); o.pyramid_cells = pc.data(); o.levels = lv.data();
        CullBox b;
        for (int k = 0; k < 4; k++) { b.min[k] = C.box[k]; b.max[k] = C.box[4 + k]; }
        bool occ = hr::port::render::shape_submesh_occluded(o, b);
        printf("%d %d\n", occ, occ);
    }
}
// (render/cull_cpu_shapes.cpp's other functions and their hooks drop out: link with -ffunction-sections
// -fdata-sections -fuse-ld=lld -Wl,--gc-sections)
