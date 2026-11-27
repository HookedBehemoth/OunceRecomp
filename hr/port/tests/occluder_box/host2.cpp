#include <cstdio>
#include <cstring>
#include "port/cull_submesh_next_visible.h"
#include "port/cascade_box_test.h"
#include "gen2.h"
using namespace hr::port;
static Leaf L;
template <class T> static T rd(const u8* p, u32 off) { T v; memcpy(&v, p + off, sizeof v); return v; }
namespace hr::port {
uint32_t hook_cascade_box_fn(uint64_t, const CcsShadow&, const float*, uint32_t, uint32_t) { return 0xdeadbeef; }
}
int main() {
    static CullBox boxes[68]; static CcsMesh meshes[6]; static CcsShadow F[2]; static CcsCascadeRecord R[4];
    for (u32 i = 0; i < 300000; i++) {
        gen_leaf(&L, i);
        CullVolume v;
        for (int k = 0; k < 4; k++) { v.min[k] = rd<float>(L.V, 4 * k); v.max[k] = rd<float>(L.V, 0x10 + 4 * k); }
        for (int p = 0; p < 6; p++) {
            for (int k = 0; k < 4; k++) v.planes[p].p[k] = rd<float>(L.V, 0x20 + 0x20 * p + 4 * k);
            v.planes[p].d = rd<float>(L.V, 0x30 + 0x20 * p);
        }
        v.we0 = rd<int32_t>(L.V, 0xe0); v.we4 = rd<u32>(L.V, 0xe4);
        const u8* raw = (const u8*)L.boxes - 128;
        for (int b = 0; b < 68; b++) for (int k = 0; k < 4; k++) {
            boxes[b].min[k] = rd<float>(raw, 32 * b + 4 * k); boxes[b].max[k] = rd<float>(raw, 32 * b + 16 + 4 * k);
        }
        u32 h = 0;
        for (int b = 0; b < 64; b++) h = h * 2 + (cull_frustum_aabb(v, boxes[4 + b]) ? 1 : 0);
        printf("%08x ", h);
        for (int l = 0; l < 6; l++) meshes[l].h34 = rd<u16>(L.meshes, 0x38 * l + 0x34);
        CcsFshp S; S.q18 = meshes; S.b5b = L.S[0x5b];
        CcsShapeEntry e; e.q00 = &S; e.q40 = boxes + 4;
        CullSubmeshCursor c; c.w00 = L.cur[0]; c.w04 = L.cur[1]; c.w08 = L.cur[2]; c.w0c = L.cur[3]; c.w10 = L.cur[4];
        bool r = cull_submesh_next_visible(e, c, v, L.lod);
        printf("%08x %08x %08x %08x %08x %08x ", r ? 1 : 0, (u32)c.w00, (u32)c.w04, (u32)c.w08, (u32)c.w0c, (u32)c.w10);
        for (int q = 0; q < 4; q++) {
            R[q].w490 = rd<int32_t>(L.R[q], 0x490);
            for (int j = 0; j < 24; j++) for (int k = 0; k < 4; k++) R[q].f494[j][k] = rd<float>(L.R[q], 0x494 + 0x10 * j + 4 * k);
        }
        for (int f = 0; f < 2; f++) {
            F[f].q1c0 = rd<u64>(L.F[f], 0x1c0); F[f].q1c8 = rd<int64_t>(L.F[f], 0x1c8);
            F[f].adj1c8 = nullptr; F[f].vt1c0 = (F[f].q1c8 & 1) ? L.vt[F[f].q1c0 / 8] : 0;
            F[f].w250 = rd<int32_t>(L.F[f], 0x250); F[f].w388 = rd<u32>(L.F[f], 0x388); F[f].q390 = R;
        }
        CcsShadowSet a; a.wd58 = rd<u32>(L.A, 0x278); a.qd60 = F;
        for (int k = 0; k < 16; k++) a.fd88[k] = rd<float>(L.A, 0x2a8 + 8 * k);
        printf("%08x\n", cascade_box_test(a, L.t, L.view, L.cbox, L.a3, L.mask));
    }
}
