#include <cstdio>
#include <cstring>
#include "port/cull/cascade_box.h"
#include "port/cull/frustum_aabb.h"
#include "port/render/cull_cpu_shapes.h"
#include "gen2.h"
using namespace hr::port::cull;
using namespace hr::port::render;
static Leaf L;
template <class T> static T rd(const u8* p, u32 off) { T v; memcpy(&v, p + off, sizeof v); return v; }
namespace hr::port::cull {
uint32_t call_cascade_box_function(uint64_t, const SunShadow&, const float*, uint32_t, uint32_t) { return 0xdeadbeef; }
}
int main() {
    static CullBox boxes[68]; static ShapeLodMesh meshes[6]; static SunShadow F[2]; static ShadowCascadePlanes R[4];
    for (u32 i = 0; i < 300000; i++) {
        gen_leaf(&L, i);
        CullVolume v;
        for (int k = 0; k < 4; k++) { v.min[k] = rd<float>(L.V, 4 * k); v.max[k] = rd<float>(L.V, 0x10 + 4 * k); }
        for (int p = 0; p < 6; p++) {
            for (int k = 0; k < 4; k++) v.planes[p].normal[k] = rd<float>(L.V, 0x20 + 0x20 * p + 4 * k);
            v.planes[p].d = rd<float>(L.V, 0x30 + 0x20 * p);
        }
        v.plane_count = rd<int32_t>(L.V, 0xe0); v.test_box = rd<u32>(L.V, 0xe4);
        const u8* raw = (const u8*)L.boxes - 128;
        for (int b = 0; b < 68; b++) for (int k = 0; k < 4; k++) {
            boxes[b].min[k] = rd<float>(raw, 32 * b + 4 * k); boxes[b].max[k] = rd<float>(raw, 32 * b + 16 + 4 * k);
        }
        u32 h = 0;
        for (int b = 0; b < 64; b++) h = h * 2 + (cull_frustum_aabb(v, boxes[4 + b]) ? 1 : 0);
        printf("%08x ", h);
        for (int l = 0; l < 6; l++) meshes[l].submesh_count = rd<u16>(L.meshes, 0x38 * l + 0x34);
        ShapeFshp S; S.lod_meshes = meshes; S.lod_count = L.S[0x5b];
        ShapeCullEntry e; e.fshp = &S; e.world_boxes = boxes + 4;
        SubmeshCursor c; c.next = L.cur[0]; c.unk_04 = L.cur[1]; c.start = L.cur[2]; c.count = L.cur[3]; c.unk_10 = L.cur[4];
        bool r = cull_submesh_next_visible(e, c, v, L.lod);
        printf("%08x %08x %08x %08x %08x %08x ", r ? 1 : 0, (u32)c.next, (u32)c.unk_04, (u32)c.start, (u32)c.count, (u32)c.unk_10);
        for (int q = 0; q < 4; q++) {
            R[q].plane_count = rd<int32_t>(L.R[q], 0x490);
            for (int j = 0; j < 24; j++) for (int k = 0; k < 4; k++) R[q].planes[j][k] = rd<float>(L.R[q], 0x494 + 0x10 * j + 4 * k);
        }
        for (int f = 0; f < 2; f++) {
            F[f].box_test_fn = rd<u64>(L.F[f], 0x1c0); F[f].box_test_adj = rd<int64_t>(L.F[f], 0x1c8);
            F[f].box_test_this = nullptr; F[f].box_test_vfn = (F[f].box_test_adj & 1) ? L.vt[F[f].box_test_fn / 8] : 0;
            F[f].cascade_count = rd<int32_t>(L.F[f], 0x250); F[f].planes_count = rd<u32>(L.F[f], 0x388); F[f].cascade_planes = R;
        }
        ShadowContext a; a.shadow_count = rd<u32>(L.A, 0x278); a.shadows = F;
        for (int k = 0; k < 16; k++) a.cascade_skip_limit[k] = rd<float>(L.A, 0x2a8 + 8 * k);
        printf("%08x\n", cascade_box_test(a, L.t, L.view, L.cbox, L.a3, L.mask));
    }
}
