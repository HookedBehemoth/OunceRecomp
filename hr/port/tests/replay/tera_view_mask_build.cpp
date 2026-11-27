// The replay adapter of tera_view_mask_build 0x8043d720 (hr/port/terrain/view_mask.h): the arguments from the entry
// registers and the two stack words as hr/port/tests/terrain_view_mask/host.cpp reads them; the mask (x0) written in
// place. The occluder (x5) is read into hr::port::cull::Occluder as the port takes it (its cell arrays copied: the
// port only reads them); the cascade system from [[[g_84eb0cf8]+0x68]+0x138] in the image at its base address. The
// engine's mutex calls on the deformable list (os_lock_mutex / os_unlock_mutex) have no port counterpart (the port
// takes no lock): their writes, if any, show as engine-only bytes.
#include <vector>

#include "port/terrain/view_mask.h"
#include "tests/replay/host.h"

using namespace hr::port::terrain;
using hr::port::cull::Occluder;
using replay::at;

namespace {

struct HostOccluder {
    Occluder o;
    TeraMaskOccluder mo;
    std::vector<hr::port::cull::OccluderDepthCell> depth;
    std::vector<hr::port::cull::OccluderPyramidCell> pyramid;
    std::vector<hr::port::cull::OccluderLevel> levels;
    explicit HostOccluder(uint64_t a) {
        o.flags = at<uint32_t>(a);
        o.projection = reinterpret_cast<const void*>(a + 0x5a0);
        o.depth_row_stride = at<int32_t>(a + 0x5c0);
        const int32_t rows = at<int32_t>(a + 0x5c4);   // (the cell rows: the current projection setup's ny)
        o.depth_floor = at<float>(a + 0x5c8);
        o.grid_nx_minus_1 = at<uint16_t>(a + 0x5d0);
        o.grid_ny_minus_1 = at<uint16_t>(a + 0x5d2);
        for (int k = 0; k < 2; k++) {
            o.projection_scale[k] = at<float>(a + 0x5d4 + 4 * k);
            o.projection_offset[k] = at<float>(a + 0x5dc + 4 * k);
        }
        const uint64_t pd = at<uint64_t>(a + 0x668), pp = at<uint64_t>(a + 0x6b8), pl = at<uint64_t>(a + 0x6c8);
        const uint64_t nd = o.depth_row_stride > 0 && rows > 0 ? (uint64_t)o.depth_row_stride * (uint64_t)rows : 0;
        for (uint64_t i = 0; i < nd; i++) depth.push_back({at<float>(pd + 8 * i), at<uint8_t>(pd + 8 * i + 7)});
        o.pyramid_cell_count = at<uint32_t>(a + 0x6b0);
        for (uint64_t i = 0; i < o.pyramid_cell_count; i++)
            pyramid.push_back({at<float>(pp + 12 * i), at<float>(pp + 12 * i + 4), at<uint8_t>(pp + 12 * i + 8)});
        o.level_count = at<uint32_t>(a + 0x6c0);
        for (uint64_t i = 0; i < o.level_count; i++) levels.push_back({at<uint16_t>(pl + 6 * i), at<uint16_t>(pl + 6 * i + 4)});
        o.depth_cells = depth.data();
        o.pyramid_cells = pyramid.data();
        o.levels = levels.data();
        o.skip_depth = at<float>(a + 0x6a0);
        o.top_level = at<uint8_t>(a + 0x6da);
        o.projection_mode = (hr::port::cull::OccluderProjection)at<uint8_t>(a + 0x6de);
        mo.grid = &o;
        std::memcpy(mo.to_view, reinterpret_cast<const void*>(a + 0x328), sizeof mo.to_view);
        mo.box_corners = at<uint8_t>(a + 0x6df);
    }
};

}  // namespace

void replay::run() {
    const uint64_t* x = regs.x;
    HostOccluder* ho = x[5] ? new HostOccluder(x[5]) : nullptr;
    TeraViewMaskArgs a{};
    a.deformables = reinterpret_cast<const TeraDeformableList*>(x[1] + 0x2d58);
    a.tera_view = (uint32_t)x[2];
    a.camera_index = (uint32_t)x[3];
    a.camera = reinterpret_cast<const TeraMaskCamera*>(x[4]);
    a.occluder = ho ? &ho->mo : nullptr;
    a.record_count = at<int32_t>(x[6]);
    a.records = reinterpret_cast<TeraRecord* const*>(at<uint64_t>(x[6] + 8));
    a.mask_records = (uint32_t)x[7];
    a.far_override = f32(regs.q[0][0]);
    a.cascade_pass = (at<uint8_t>(regs.sp) & 1) != 0;
    a.deformable_group = at<uint32_t>(regs.sp + 8);
    const uint64_t g = at<uint64_t>(0x84eb0cf8);   // (the image at its base address: the global as at the snapshot)
    const uint64_t g68 = g ? at<uint64_t>(g + 0x68) : 0;
    a.cascades = g68 ? reinterpret_cast<const TeraCascadeSystem*>(at<uint64_t>(g68 + 0x138)) : nullptr;
    tera_view_mask_build(reinterpret_cast<uint64_t*>(x[0]), a);
    delete ho;
}
