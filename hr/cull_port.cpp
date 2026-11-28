// The cull occluder build through gsys::BuildGridOccluder / gsys::StageDepthGrid: cull_port.h.
#include "cull_port.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <memory>

#include "gsys/gsys_Occluder.h"
#include "port_check.h"
#include "sead/sead_Frustum.h"

namespace hr {

bool cull_port_occluder(const GridDepthInputs& in, const std::vector<uint8_t>* o_after, const std::vector<uint8_t>* m23, long long present,
                        std::string& why) {
    if (!o_after || o_after->size() < 0x6e0) return why = "no engine occluder after the build (the check value)", false;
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

    sead::Frustum camera{};
    std::memcpy(&camera, in.camera_frustum, sizeof camera);

    gsys::GridDepthBuffer dbx{};
    dbx.state = in.state;
    dbx.pGrid = reinterpret_cast<const gsys::GridDepthSample*>(in.samples.data());
    dbx.nearZ = in.near_z;
    dbx.farZ = in.far_z;
    dbx.aspect = in.aspect;
    dbx.fovy = in.fovy;
    std::memcpy(&dbx.offset, in.offset_arg, sizeof dbx.offset);
    std::memcpy(&dbx.projection, in.projection_arg, sizeof dbx.projection);
    std::memcpy(&dbx.view, in.view_rows, sizeof dbx.view);
    dbx.pCamera = &camera;
    dbx.gridWidth = in.grid_width;
    dbx.gridHeight = in.grid_height;

    gsys::BuildGridOccluder(dbx, *o);

    char item[160];
    const uint8_t* e = o_after->data();
    const uint8_t* p = reinterpret_cast<const uint8_t*>(o.get());
    bool all = true;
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
    for (const Span& s : spans) {
        std::snprintf(item, sizeof item, "cull occluder view %u: %s", in.view, s.what);
        all &= port_check(item, present, p + s.at, s.n, e + s.at, s.n);
    }

    const size_t cb = W * H * sizeof(gsys::GridCell);
    if (o_after->size() < 0x6e0 + cb) return why = "the engine occluder block is shorter than its cells", false;
    std::snprintf(item, sizeof item, "cull occluder view %u: the %zu x %zu depth cells", in.view, W, H);
    all &= port_check(item, present, cells.data(), cb, e + 0x6e0, cb);

    const size_t rest = o_after->size() - 0x6e0 - cb;
    const size_t pb = (size_t)o->pyramidCount * sizeof(gsys::GridPyramidCell);
    const size_t lb = (size_t)o->levelCount * sizeof(gsys::GridPyramidLevel);
    if (rest == pb + lb) {
        std::snprintf(item, sizeof item, "cull occluder view %u: the pyramid cells", in.view);
        all &= port_check(item, present, pyramid.data(), pb, e + 0x6e0 + cb, pb);
        std::snprintf(item, sizeof item, "cull occluder view %u: the levels", in.view);
        all &= port_check(item, present, levels.data(), lb, e + 0x6e0 + cb + pb, lb);
    } else {
        std::fprintf(stderr, "hr: cull occluder view %u: the block's %zu bytes after the cells are not %u pyramid cells and %u levels: not compared\n",
                     in.view, rest, o->pyramidCount, (unsigned)o->levelCount);
    }

    if (m23) {
        auto st = std::make_unique<gsys::DepthGridStaging>();
        gsys::StageDepthGrid(*o, *st);
        const size_t n = 0x20 + sizeof(float) * std::min<size_t>((size_t)std::max(st->width, 0) * (size_t)std::max(st->height, 0), 0x900);
        if (m23->size() >= n) {
            std::snprintf(item, sizeof item, "cull depth grid view %u: the staging header", in.view);
            all &= port_check(item, present, st.get(), 0x10, m23->data(), 0x10);
            std::snprintf(item, sizeof item, "cull depth grid view %u: the staging cells", in.view);
            all &= port_check(item, present, st->cells, n - 0x20, m23->data() + 0x20, n - 0x20);
        } else {
            std::fprintf(stderr, "hr: cull depth grid view %u: the m23 block is %zu bytes, the grid needs %zu: not compared\n", in.view, m23->size(), n);
        }
    }
    if (!all) why = "differs";
    return true;
}

void cull_port_occluders(const std::map<uint32_t, GridDepthInputs>& in, const std::map<uint32_t, GridDepthOut>& out,
                         const std::map<uint32_t, std::vector<uint8_t>>& m23, long long present) {
    std::string line;
    for (const auto& [v, gi] : in) {
        std::string why;
        const auto o = out.find(v);
        if (o == out.end() || o->second.occluder != gi.occluder) {
            line += " view " + std::to_string(v) + ": not run (no O after the build " + (o == out.end() ? "handed over" : "with this O") + ");";
            continue;
        }
        const bool ran = cull_port_occluder(gi, &o->second.o_after, m23.count(v) ? &m23.at(v) : nullptr, present, why);
        line += " view " + std::to_string(v) + ": " + (ran ? (why.empty() ? "equal" : why) : "not run (" + why + ")") + ";";
    }
    std::fprintf(stderr, "hr port check: cull occluder build at present %lld:%s\n", present, line.c_str());
    std::string modes;
    for (const auto& [v, o] : out)
        if (o.o_after.size() > 0x6de) modes += " view " + std::to_string(v) + ": " + std::to_string(o.o_after[0x6de]) + ";";
    std::fprintf(stderr, "hr: occluder projection mode b[O+0x6de] at present %lld:%s\n", present, modes.c_str());
}

}  // namespace hr
