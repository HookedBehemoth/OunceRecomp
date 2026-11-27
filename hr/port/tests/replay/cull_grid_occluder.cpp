// The replay adapter of cull_grid_occluder 0x80822260 (hr/port/cull/occluder_build.h): x0 = DBX + 0x1c0's base
// (the port's GridDepthBuffer read from it at the engine's offsets, as hr/port/tests/occluder_build/host.cpp does),
// x1 = O, the GridOccluder in place. The hooks take the engine's recorded calls (hr/port/tests/replay/host.h).
#include <cmath>

#include "port/cull/occluder_build.h"
#include "tests/replay/host.h"

using namespace hr::port::cull::grid;
using replay::at;

namespace hr::port::cull::grid {

/// mtx34_inverse 0x8035d5a0 (out, in): out is the stack frustum's inverse view (engine sp+0xe0, the port's local
/// Frustum's +0xd8)
bool mtx34_inverse(float out[3][4], const float in[3][4]) {
    const replay::Call* c = replay::next("mtx34_inverse");
    if (!c) return false;
    replay::expect_in(*c, 0, out, 0x30);
    replay::expect_in(*c, 1, in, 0x30);
    replay::apply(*c, {{c->x[0], out, 0x30}});
    return (c->rx[0] & 0xff) != 0;
}

/// frustum_from_projection 0x80360a60 (s0..s3, x0 F, x1 projection, x2 offset): F is the stack frustum (engine sp+8,
/// the port's local); its bytes at the call are compared over [+8, +0x26a) (the vtable word and the padding the port
/// does not model)
void frustum_from_projection(float near_z, float far_z, float fovy, float aspect, Frustum& f, const void* projection,
                             const void* offset) {
    const replay::Call* c = replay::next("frustum_from_projection");
    if (!c) return;
    replay::expect(*c, "s0 (near)", (uint32_t)c->d[0], replay::bits(near_z));
    replay::expect(*c, "s1 (far)", (uint32_t)c->d[1], replay::bits(far_z));
    replay::expect(*c, "s2 (fovy)", (uint32_t)c->d[2], replay::bits(fovy));
    replay::expect(*c, "s3 (aspect)", (uint32_t)c->d[3], replay::bits(aspect));
    for (const auto& [r, b] : c->ins)
        if (r == 0 && b.size() == sizeof f &&
            std::memcmp(b.data() + kFrustumCopyBegin, reinterpret_cast<const uint8_t*>(&f) + kFrustumCopyBegin,
                        kFrustumCopyEnd - kFrustumCopyBegin) != 0)
            replay::differ(*c, "the frustum's bytes [+8, +0x26a) at the call differ");
    replay::expect(*c, "x1 (projection)", c->x[1], (uint64_t)projection);
    replay::expect(*c, "x2 (offset)", c->x[2], (uint64_t)offset);
    replay::apply(*c, {{c->x[0], &f, sizeof f}});
    if (replay::mutate("near")) f.near_z = std::nextafter(f.near_z, 1e30f);   // (the producer frustum's near, 1 ulp)
}

uint64_t os_get_system_tick() {
    const replay::Call* c = replay::next("os_get_system_tick");
    return c ? c->rx[0] : 0;
}
int64_t os_ticks_to_microseconds(int64_t ticks) {
    const replay::Call* c = replay::next("os_ticks_to_microseconds");
    if (!c) return 0;
    replay::expect(*c, "x0 (ticks)", c->x[0], (uint64_t)ticks);
    return (int64_t)c->rx[0];
}

}  // namespace hr::port::cull::grid

void replay::run() {
    const uint64_t d = regs.x[0];
    GridDepthBuffer dbx;
    dbx.state = at<uint16_t>(d + 0x10);
    dbx.grid = reinterpret_cast<const GridSample*>(at<uint64_t>(d + 0x2cd8));
    dbx.near_z = at<float>(d + 0x2ce0);
    dbx.far_z = at<float>(d + 0x2ce4);
    dbx.aspect = at<float>(d + 0x2ce8);
    dbx.offset_arg = reinterpret_cast<const void*>(d + 0x2cf0);
    dbx.fovy = at<float>(d + 0x2d18);
    std::memcpy(dbx.view, reinterpret_cast<const void*>(d + 0x2d20), sizeof dbx.view);
    dbx.projection_arg = reinterpret_cast<const void*>(d + 0x2d80);
    dbx.camera = reinterpret_cast<const Frustum*>(d + 0x2f50);
    dbx.grid_width = at<int32_t>(d + 0x37bc);
    dbx.grid_height = at<int32_t>(d + 0x37c0);
    cull_grid_occluder(dbx, *reinterpret_cast<GridOccluder*>(regs.x[1]));
}
