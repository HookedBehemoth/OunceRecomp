// The cull occluder build through gsys::BuildGridOccluder / gsys::StageDepthGrid: cull_port.h.
#include "cull_port.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <memory>

#include "agl/agl_OcclusionDepth.h"
#include "gsys/gsys_Occluder.h"
#include "port_check.h"
#include "sead/sead_Frustum.h"

namespace hr {

namespace {

/// O's words the build writes (past the pointers), its depth cells, pyramid cells and levels: the port's O in block
/// 0x818's layout (`port`) against the engine's (`engine`), through hr::port_check under `prefix`
bool check_occluder_bytes(const std::string& prefix, const std::vector<uint8_t>& port, const std::vector<uint8_t>& engine, size_t cells_bytes,
                          size_t pyramid_bytes, size_t level_bytes, long long present, std::string& why) {
    struct Span {
        size_t at, n;
        const char* what;
    };
    const Span spans[] = {
        {0x10 + 8, 0x270 - 8, "the producer frustum"},
        {0x280 + 8, 0x270 - 8, "the current frustum"},
        {0x4f0 + 0x20, 0xb0 - 0x20, "the producer projection setup"},
        {0x5a0 + 0x20, 0xb0 - 0x20, "the current projection setup"},
        {0x670, 0x40, "O+0x670..+0x6b0"},
        {0x6d8, 8, "O+0x6d8..+0x6e0"},
    };
    if (engine.size() < 0x6e0 + cells_bytes) return why = "the engine occluder block is shorter than its cells", false;
    const uint8_t* e = engine.data();
    const uint8_t* p = port.data();
    bool all = true;
    for (const Span& s : spans) all &= port_check((prefix + ": " + s.what).c_str(), present, p + s.at, s.n, e + s.at, s.n);
    all &= port_check((prefix + ": the depth cells").c_str(), present, p + 0x6e0, cells_bytes, e + 0x6e0, cells_bytes);
    const size_t rest = engine.size() - 0x6e0 - cells_bytes;
    if (rest == pyramid_bytes + level_bytes) {
        const size_t at = 0x6e0 + cells_bytes;
        all &= port_check((prefix + ": the pyramid cells").c_str(), present, p + at, pyramid_bytes, e + at, pyramid_bytes);
        all &= port_check((prefix + ": the levels").c_str(), present, p + at + pyramid_bytes, level_bytes, e + at + pyramid_bytes, level_bytes);
    } else {
        std::fprintf(stderr, "hr: %s: the block's %zu bytes after the cells are not %zu bytes of pyramid cells and levels: not compared\n",
                     prefix.c_str(), rest, pyramid_bytes + level_bytes);
    }
    if (!all) why = "differs";
    return true;
}

/// The largest relative difference of a grid depth that counts as rounding (the engine's fused multiply-adds leave the
/// reprojected cells up to about 12 ulps off)
constexpr float kGridDepthRounding = 1e-5f;

/// Whether the engine's staged grid (`engine`, a DepthGridStaging) equals hr's up to rounding
bool depth_grid_agrees(const gsys::DepthGridStaging& grid, const gsys::DepthGridStaging& engine) {
    if (grid.width != engine.width || grid.height != engine.height || grid.invWidth != engine.invWidth || grid.invHeight != engine.invHeight)
        return false;
    const size_t n = std::min<size_t>((size_t)std::max(grid.width, 0) * (size_t)std::max(grid.height, 0), gsys::DepthGridMaxCells);
    for (size_t i = 0; i < n; i++)
        if (!(std::fabs(grid.cells[i] - engine.cells[i]) <= kGridDepthRounding * std::fabs(engine.cells[i]))) return false;
    return true;
}

}  // namespace

bool cull_port_occluder(const GridDepthInputs& in, const std::vector<uint8_t>* o_after, const std::vector<uint8_t>* m23, long long present,
                        std::string& why, BuiltOccluder& built) {
    if (in.grid_width < 0 || in.grid_height < 0 || in.samples.size() != (size_t)in.grid_width * in.grid_height * 8)
        return why = "the grid samples disagree with the grid size", false;

    auto o = std::make_unique<gsys::GridOccluder>();
    static_assert(sizeof(gsys::GridOccluder) == sizeof in.occluder_state);
    std::memcpy(o.get(), in.occluder_state, sizeof *o);
    const size_t gn = (size_t)in.grid_width * in.grid_height;
    std::vector<float> grid_abs(std::max<size_t>(gn, 1));
    std::vector<uint8_t> grid_neg(std::max<size_t>(gn, 1));
    o->pGridAbs = grid_abs.data();
    o->pGridNegative = grid_neg.data();

    const size_t W = (size_t)std::max(o->currentProj.nx, 0);
    const size_t H = (size_t)std::max(o->currentProj.ny, 0);
    std::vector<gsys::GridCell> cells(std::max<size_t>(W * H, 1));
    o->pCells = cells.data();

    std::vector<gsys::GridPyramidCell> pyramid(std::max<uint32_t>(o->pyramidCount, 1u));
    o->pPyramid = pyramid.data();

    std::vector<gsys::GridPyramidLevel> levels(std::max<size_t>(std::max<size_t>(o->levelCapacity, in.levels.size() / 6), 1));
    std::memcpy(levels.data(), in.levels.data(), in.levels.size() / 6 * 6);
    o->pLevels = levels.data();

    std::vector<gsys::GridDebugRect> rects(std::max<uint32_t>(o->rectCount, 1u));
    o->pRects = rects.data();

    std::vector<gsys::GridProjEntry> pc(std::max<uint32_t>(o->producerProj.columnCount, 1));
    std::vector<gsys::GridProjEntry> pr(std::max<uint32_t>(o->producerProj.rowCount, 1));
    std::vector<gsys::GridProjEntry> cc(std::max<uint32_t>(o->currentProj.columnCount, 1));
    std::vector<gsys::GridProjEntry> cr(std::max<uint32_t>(o->currentProj.rowCount, 1));
    o->producerProj.pColumns = pc.data();
    o->producerProj.pRows = pr.data();
    o->currentProj.pColumns = cc.data();
    o->currentProj.pRows = cr.data();

    auto dbx = std::make_unique<agl::DepthBufferEx>();
    dbx->flags10 = in.state;
    dbx->gridSampleCount = (uint32_t)(in.samples.size() / sizeof(agl::DepthGridSample));
    dbx->pGridSamples = reinterpret_cast<agl::DepthGridSample*>(const_cast<uint8_t*>(in.samples.data()));
    dbx->gridView.nearZ = in.near_z;
    dbx->gridView.farZ = in.far_z;
    dbx->gridView.aspect = in.aspect;
    dbx->gridView.fovy = in.fovy;
    std::memcpy(&dbx->gridView.offset, in.offset_arg, sizeof dbx->gridView.offset);
    std::memcpy(&dbx->gridView.projection, in.projection_arg, sizeof dbx->gridView.projection);
    std::memcpy(&dbx->gridView.view, in.view_rows, sizeof dbx->gridView.view);
    std::memcpy(&dbx->camera, in.camera_frustum, sizeof dbx->camera);
    dbx->gridX = (uint32_t)in.grid_width;
    dbx->gridY = (uint32_t)in.grid_height;

    gsys::BuildGridOccluder(*dbx, *o);

    // (O in block 0x818's layout: its 0x6e0 bytes (the pointers are the port's), the depth cells, the pyramid cells, the levels)
    const size_t cb = W * H * sizeof(gsys::GridCell);
    const size_t pb = (size_t)o->pyramidCount * sizeof(gsys::GridPyramidCell);
    const size_t lb = (size_t)o->levelCount * sizeof(gsys::GridPyramidLevel);
    std::vector<uint8_t> bytes(0x6e0 + cb + pb + lb);
    std::memcpy(bytes.data(), o.get(), 0x6e0);
    std::memcpy(bytes.data() + 0x6e0, cells.data(), cb);
    std::memcpy(bytes.data() + 0x6e0 + cb, pyramid.data(), pb);
    std::memcpy(bytes.data() + 0x6e0 + cb + pb, levels.data(), lb);

    char item[160];
    bool all = true;
    if (o_after && o_after->size() >= 0x6e0) {
        std::string w;
        std::snprintf(item, sizeof item, "cull occluder view %u", in.view);
        if (!check_occluder_bytes(item, bytes, *o_after, cb, pb, lb, present, w)) return why = w, false;
        all = w.empty();
    }

    gsys::StageDepthGrid(*o, built.grid);
    if (m23) {
        const gsys::DepthGridStaging* st = &built.grid;
        const size_t n = 0x20 + sizeof(float) * std::min<size_t>((size_t)std::max(st->width, 0) * (size_t)std::max(st->height, 0), gsys::DepthGridMaxCells);
        if (m23->size() >= n) {
            std::snprintf(item, sizeof item, "cull depth grid view %u: the staging header", in.view);
            all &= port_check(item, present, st, 0x10, m23->data(), 0x10);
            std::snprintf(item, sizeof item, "cull depth grid view %u: the staging cells", in.view);
            all &= port_check(item, present, st->cells, n - 0x20, m23->data() + 0x20, n - 0x20);
            auto engine = std::make_unique<gsys::DepthGridStaging>();
            std::memcpy(engine.get(), m23->data(), std::min(m23->size(), sizeof *engine));
            built.grid_agrees = depth_grid_agrees(*st, *engine);
        } else {
            std::fprintf(stderr, "hr: cull depth grid view %u: the m23 block is %zu bytes, the grid needs %zu: not compared\n", in.view, m23->size(), n);
        }
    }
    if (!all) why = "differs";
    built.o = std::move(bytes);
    return true;
}

std::map<uint32_t, BuiltOccluder> cull_port_occluders(const std::map<uint32_t, GridDepthInputs>& in, const std::map<uint32_t, GridDepthOut>& out,
                                                             const std::map<uint32_t, std::vector<uint8_t>>& m23, long long present) {
    std::string line;
    std::map<uint32_t, BuiltOccluder> built;
    for (const auto& [v, gi] : in) {
        std::string why;
        const auto o = out.find(v);
        const bool checked = o != out.end() && o->second.occluder == gi.occluder;
        const bool ran = cull_port_occluder(gi, checked ? &o->second.o_after : nullptr, m23.count(v) ? &m23.at(v) : nullptr, present, why, built[v]);
        if (!ran) built.erase(v);
        line += " view " + std::to_string(v) + ": " + (!ran ? "not run (" + why + ")" : !checked ? "built (no O after the build to check)" : why.empty() ? "equal" : why) + ";";
    }
    std::fprintf(stderr, "hr port check: cull occluder build at present %lld:%s\n", present, line.c_str());
    std::string modes;
    for (const auto& [v, o] : out)
        if (o.o_after.size() > 0x6de) modes += " view " + std::to_string(v) + ": " + std::to_string(o.o_after[0x6de]) + ";";
    std::fprintf(stderr, "hr: occluder projection mode b[O+0x6de] at present %lld:%s\n", present, modes.c_str());
    return built;
}

}  // namespace hr
