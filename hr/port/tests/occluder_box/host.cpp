#include <cstdio>
#include <cstring>
#include <vector>
#include "port/ccs_submesh_runs.h"
#include "gen.h"
using namespace hr::port;
static Case C;
template <class T> static T rd(const u8* p, u32 off) { T v; memcpy(&v, p + off, sizeof v); return v; }
int main() {
    u32 n = 400000;
    std::vector<OccluderDepthCell> dc(MAXD); std::vector<OccluderPyramidCell> pc(MAXP); std::vector<OccluderLevel> lv(8);
    for (u32 i = 0; i < n; i++) {
        gen_case(&C, i);
        CcsOccluder o;
        o.w000 = rd<u32>(C.O, 0);
        o.w5c0 = rd<int32_t>(C.O, 0x5c0);
        o.f5c8 = rd<float>(C.O, 0x5c8);
        o.h5d0 = rd<u16>(C.O, 0x5d0); o.h5d2 = rd<u16>(C.O, 0x5d2);
        o.f5d4[0] = rd<float>(C.O, 0x5d4); o.f5d4[1] = rd<float>(C.O, 0x5d8);
        o.f5dc[0] = rd<float>(C.O, 0x5dc); o.f5dc[1] = rd<float>(C.O, 0x5e0);
        o.f6a0 = rd<float>(C.O, 0x6a0);
        o.w6b0 = rd<u32>(C.O, 0x6b0); o.w6c0 = rd<u32>(C.O, 0x6c0);
        o.b6da = C.O[0x6da]; o.b6df = C.O[0x6df];
        for (int r = 0; r < 3; r++) for (int k = 0; k < 4; k++) o.f328[r][k] = rd<float>(C.O, 0x328 + 0x10 * r + 4 * k);
        for (u32 j = 0; j < MAXD; j++) { dc[j].f00 = rd<float>(C.depth, 8 * j); dc[j].b07 = C.depth[8 * j + 7]; }
        for (u32 j = 0; j < MAXP; j++) { pc[j].f00 = rd<float>(C.pyr, 12 * j); pc[j].f04 = rd<float>(C.pyr, 12 * j + 4); pc[j].b08 = C.pyr[12 * j + 8]; }
        for (u32 j = 0; j < 8; j++) { lv[j].h00 = rd<u16>(C.lev, 6 * j); lv[j].h04 = rd<u16>(C.lev, 6 * j + 4); }
        o.q668 = dc.data(); o.q6b8 = pc.data(); o.q6c8 = lv.data();
        CullBox b;
        for (int k = 0; k < 4; k++) { b.min[k] = C.box[k]; b.max[k] = C.box[4 + k]; }
        bool occ = ccs_submesh_occluded(o, b);
        printf("%d %d\n", occ, occ);
    }
}
namespace hr::port {
void hook_ccs_buffer_address(const void*, uint64_t*) {}
void hook_ccs_draw_elements_instanced(uint64_t, uint32_t, uint32_t, const uint64_t*, uint32_t, uint32_t, uint32_t, uint32_t) {}
}
