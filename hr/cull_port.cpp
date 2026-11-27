// The cull on the ports: cull_port.h.
#include "cull_port.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <memory>

#include "palette.h"
#include "port/cull/depth_grid.h"
#include "port/cull/occluder_build.h"
#include "port_check.h"

namespace hr {
namespace {
/// The engine's O after the build (block 0x818), for the frustum_from_projection hook; null: none
const uint8_t* g_o_after = nullptr;
bool g_frustum_missing = false;
}  // namespace
}  // namespace hr

namespace hr::port::cull::grid {

/// mtx34_inverse 0x8035d5a0 as hr/palette.h ports it (instruction by instruction)
bool mtx34_inverse(float out[3][4], const float in[3][4]) { return hr::mtx34_inverse(&in[0][0], &out[0][0]); }

/// frustum_from_projection 0x80360a60: not ported. Its frustum is the one the occluder keeps (O+0x10 after the build:
/// cull_grid_occluder copies the stack frustum's [+8, +0x26a) there unchanged), from the engine's O (block 0x818)
void frustum_from_projection(float, float, float, float, Frustum& f, const void*, const void*) {
    if (!hr::g_o_after) {
        hr::g_frustum_missing = true;
        return;
    }
    std::memcpy(reinterpret_cast<uint8_t*>(&f) + kFrustumCopyBegin, hr::g_o_after + offsetof(GridOccluder, producer) + kFrustumCopyBegin,
                kFrustumCopyEnd - kFrustumCopyBegin);
}

/// The ticks: only the stats' time (O+0x6f8) reads them; it is not checked
// (depth_grid_camera_write's hooks (the uniform block write into the guest): hr does not call it, the staging is
// compared instead; its translation unit needs them linked)
uint32_t grid_block_alignment(uint64_t, DepthGridBlock&) { return 0; }
void grid_block_reserve(uint64_t, DepthGridBlock&, uint32_t) {}
void grid_memcpy_to_guest(uint64_t, const void*, uint64_t) {}
uint32_t grid_pool_get_flags(uint64_t) { return 0; }
void grid_pool_flush_mapped_range(uint64_t, uint64_t, uint64_t) {}

uint64_t os_get_system_tick() { return 0; }
int64_t os_ticks_to_microseconds(int64_t) { return 0; }

}  // namespace hr::port::cull::grid

namespace hr {

namespace g = port::cull::grid;

bool cull_port_occluder(const GridDepthInputs& in, const std::vector<uint8_t>* o_after, const std::vector<uint8_t>* c3, long long present,
                        std::string& why) {
    if (!o_after || o_after->size() < 0x6e0) return why = "no engine occluder (its producer frustum is the hook's output)", false;
    if (in.grid_width < 0 || in.grid_height < 0 || in.samples.size() != (size_t)in.grid_width * in.grid_height * 8)
        return why = "the grid samples disagree with the grid size", false;

    // (O as before the build, its arrays host-side: the guest pointers replaced)
    auto o = std::make_unique<g::GridOccluder>();
    static_assert(sizeof(g::GridOccluder) == sizeof in.occluder_state);
    std::memcpy(o.get(), in.occluder_state, sizeof *o);
    const size_t gn = (size_t)in.grid_width * in.grid_height;
    std::vector<float> grid_abs(std::max<size_t>(gn, 1));
    std::vector<uint8_t> grid_neg(std::max<size_t>(gn, 1));
    o->grid_abs = grid_abs.data(), o->grid_negative = grid_neg.data();
    const size_t W = (size_t)std::max(o->current_proj.nx, 0), H = (size_t)std::max(o->current_proj.ny, 0);
    std::vector<g::Cell> cells(std::max<size_t>(W * H, 1));
    o->cells = cells.data();
    std::vector<g::PyramidCell> pyramid(std::max<uint32_t>(o->pyramid_count, 1u));
    o->pyramid = pyramid.data();
    std::vector<g::Level> levels(std::max<size_t>(std::max<size_t>(o->level_capacity, in.levels.size() / 6), 1));
    std::memcpy(levels.data(), in.levels.data(), in.levels.size() / 6 * 6);
    o->levels = levels.data();
    std::vector<g::DebugRect> rects(std::max<uint32_t>(o->rect_count, 1u));
    o->rects = rects.data();
    std::vector<g::ProjEntry> pc(std::max<uint32_t>(o->producer_proj.column_count, 1)), pr(std::max<uint32_t>(o->producer_proj.row_count, 1));
    std::vector<g::ProjEntry> cc(std::max<uint32_t>(o->current_proj.column_count, 1)), cr(std::max<uint32_t>(o->current_proj.row_count, 1));
    o->producer_proj.columns = pc.data(), o->producer_proj.rows = pr.data();
    o->current_proj.columns = cc.data(), o->current_proj.rows = cr.data();

    g::Frustum camera;
    std::memcpy(&camera, in.camera_frustum, sizeof camera);
    g::GridDepthBuffer dbx;
    dbx.state = in.state;
    dbx.grid = reinterpret_cast<const g::GridSample*>(in.samples.data());
    dbx.near_z = in.near_z, dbx.far_z = in.far_z, dbx.aspect = in.aspect, dbx.fovy = in.fovy;
    dbx.offset_arg = in.offset_arg, dbx.projection_arg = in.projection_arg;
    std::memcpy(dbx.view, in.view_rows, sizeof dbx.view);
    dbx.camera = &camera;
    dbx.grid_width = in.grid_width, dbx.grid_height = in.grid_height;

    g_o_after = o_after->data(), g_frustum_missing = false;
    g::cull_grid_occluder(dbx, *o);
    g_o_after = nullptr;
    if (g_frustum_missing) return why = "frustum_from_projection had no frustum", false;

    char item[160];
    const uint8_t* e = o_after->data();
    const uint8_t* p = reinterpret_cast<const uint8_t*>(o.get());
    bool all = true;
    // (O's words the build writes, pointers and the timing left out: the frustums (without their vtables), the two
    // projection setups' scalars, +0x670..+0x6b0 (thresholds, stats, depth range, cell flags), +0x6d8..+0x6e0)
    struct Span {
        size_t at, n;
        const char* what;
    };
    const Span spans[] = {
        {0x10 + 8, 0x270 - 8, "the producer frustum"},        {0x280 + 8, 0x270 - 8, "the current frustum"},
        {0x4f0 + 0x20, 0xb0 - 0x20, "the producer projection setup"}, {0x5a0 + 0x20, 0xb0 - 0x20, "the current projection setup"},
        {0x670, 0x40, "O+0x670..+0x6b0"},                    {0x6d8, 8, "O+0x6d8..+0x6e0"},
    };
    for (const Span& s : spans) {
        std::snprintf(item, sizeof item, "cull occluder view %u: %s", in.view, s.what);
        all &= port_check(item, present, p + s.at, s.n, e + s.at, s.n);
    }
    // (the cells, then the pyramid cells and the levels as the block appends them)
    const size_t cb = W * H * sizeof(g::Cell);
    if (o_after->size() < 0x6e0 + cb) return why = "the engine occluder block is shorter than its cells", false;
    std::snprintf(item, sizeof item, "cull occluder view %u: the %zu x %zu depth cells", in.view, W, H);
    all &= port_check(item, present, cells.data(), cb, e + 0x6e0, cb);
    const size_t rest = o_after->size() - 0x6e0 - cb, pb = (size_t)o->pyramid_count * sizeof(g::PyramidCell), lb = (size_t)o->level_count * sizeof(g::Level);
    if (rest == pb + lb) {
        std::snprintf(item, sizeof item, "cull occluder view %u: the pyramid cells", in.view);
        all &= port_check(item, present, pyramid.data(), pb, e + 0x6e0 + cb, pb);
        std::snprintf(item, sizeof item, "cull occluder view %u: the levels", in.view);
        all &= port_check(item, present, levels.data(), lb, e + 0x6e0 + cb + pb, lb);
    } else {
        std::fprintf(stderr, "hr: cull occluder view %u: the block's %zu bytes after the cells are not %u pyramid cells and %u levels: not compared\n",
                     in.view, rest, o->pyramid_count, (unsigned)o->level_count);
    }
    // (the staging grid the shaders read: c3 +0xc10)
    if (c3) {
        auto st = std::make_unique<g::DepthGridStaging>();
        g::depth_grid_stage(*o, *st);
        constexpr size_t kAt = 0xc10;
        const size_t n = 0x20 + sizeof(float) * std::min<size_t>((size_t)std::max(st->width, 0) * (size_t)std::max(st->height, 0), 0x900);
        if (c3->size() >= kAt + n) {
            // (+0x10..+0x1f are not written by the fill: the header's 16 bytes, then the cells)
            std::snprintf(item, sizeof item, "cull depth grid view %u: c3 +0xc10 header", in.view);
            all &= port_check(item, present, st.get(), 0x10, c3->data() + kAt, 0x10);
            std::snprintf(item, sizeof item, "cull depth grid view %u: c3 +0xc30 cells", in.view);
            all &= port_check(item, present, st->cells, n - 0x20, c3->data() + kAt + 0x20, n - 0x20);
        } else {
            std::fprintf(stderr, "hr: cull depth grid view %u: c3 is %zu bytes, the grid needs %zu at +0xc10: not compared\n", in.view, c3->size(), kAt + n);
        }
    }
    if (!all) why = "differs";
    return true;
}

void cull_port_occluders(const std::map<uint32_t, GridDepthInputs>& in, const std::map<uint32_t, GridDepthOut>& out,
                         uint32_t main_view, const std::vector<uint8_t>* c3, long long present) {
    std::string line;
    for (const auto& [v, gi] : in) {
        std::string why;
        // (the check value: the same call's O after the build (0x22f00 | view) with gi's O; c3 for the main view only)
        const auto o = out.find(v);
        if (o == out.end() || o->second.occluder != gi.occluder) {
            line += " view " + std::to_string(v) + ": not run (no O after the build " + (o == out.end() ? "handed over" : "with this O") + ");";
            continue;
        }
        const bool ran = cull_port_occluder(gi, &o->second.o_after, v == main_view ? c3 : nullptr, present, why);
        line += " view " + std::to_string(v) + ": " + (ran ? (why.empty() ? "equal" : why) : "not run (" + why + ")") + ";";
    }
    std::fprintf(stderr, "hr port check: cull occluder build at present %lld:%s\n", present, line.c_str());
}

}  // namespace hr
