// The zoo (docs/graphics/zoo.md): for each item, load its model, render and present two frames offscreen, hash the
// presented frame and compare it byte for byte with the item's golden (the first run records it; a mismatch writes the
// new frame and a diff beside it and fails), unload everything, next. Run from the repository root:
//   build/zoo/zoo/zoo [--validate] [--romfs DIR] [--store DIR] [--goldens DIR] [--out DIR] [romfs/Model path ...]
// Each item's frame is also written to <out>/<item>.png, and all of them to <out>/contact.png. An item fails, and no
// golden is recorded, when the frame does not show its model: no fragment ran, or its coverage (the pixels whose depth
// a draw wrote) is below kCoverOfBoxMin of the model's projected box or above kCoverMax of the frame, or the projection
// check fails. A covered area of one flat colour is flagged unlit.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "png.h"
#include "render/assets.h"
#include "render/gpu.h"
#include "render/model.h"
#include "render/renderer.h"
#include "render/scene_inputs.h"
#include "render/select.h"

namespace {

using clk = std::chrono::steady_clock;
double ms_since(clk::time_point t) { return std::chrono::duration<double, std::milli>(clk::now() - t).count(); }

// (the items until a zoo description format exists: static, non-skinned, non-meshlet, opaque Model/model models)
const char* const kItems[] = {
    "Model/Land_Kokiri_Interior_A.Land_Kokiri_Interior_A_46.bfres.zs",       // (a clay tablet: static, one bone)
    "Model/Land_LonLon_FieldProp_A.Land_LonLon_FieldProp_A_08.bfres.zs",     // (a wooden crate)
    "Model/Land_Graveyard_Building_A.Land_Graveyard_FlagStone_A_04.bfres.zs",  // (a paving slab)
    "Model/Land_SpiritTemple_ModuleWall_C.Land_SpiritTemple_ModuleWall_C_01.bfres.zs",  // (a wall module)
    "Model/Land_Goron_Prop_A.Land_Goron_Prop_A_70.bfres.zs",                 // (a rope: thin)
    "Model/Land_kokiri_LowTree_A.Land_kokiri_LowTreeStem_A_02.bfres.zs",     // (a tree stem: thin)
    "Model/Npc_Hylia_MU_Talon.Npc_Hylia_MU_Talon.bfres.zs",                  // (Talon: a skinned character)
    "Model/Npc_Goron_GOU_Darunia.Npc_Goron_GOU_Darunia.bfres.zs",            // (Darunia: skinned)
    "Model/Npc_Navi.Npc_Navi.bfres.zs",                                      // (Navi: skinned, alpha-test (mask) wings)
};

// (the coverage bounds: at least this share of the model's projected box and kCoverPixelsMin pixels (a diagonal rope
// covers ~2% of its box; an empty frame 0), at most this share of the frame. The projection check also requires the
// silhouette inside the projected box and spanning it along one axis)
constexpr double kCoverOfBoxMin = 0.01, kCoverMax = 0.60;
constexpr size_t kCoverPixelsMin = 64;

/// The pixels of the frame the model's box covers when projected (its 8 corners' bounding rectangle, clipped)
double projected_box_area(const hr::Camera& c, const hr::GpuModel& m, const hr::TargetDesc& t) {
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (int i = 0; i < 8; i++) {
        const float p[3] = {i & 1 ? m.box_hi[0] : m.box_lo[0], i & 2 ? m.box_hi[1] : m.box_lo[1], i & 4 ? m.box_hi[2] : m.box_lo[2]};
        float x, y, z;
        hr::project_point(c, t.width, t.height, p, x, y, z);
        x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
    }
    x0 = std::max(x0, 0.0f), y0 = std::max(y0, 0.0f), x1 = std::min(x1, (float)t.width), y1 = std::min(y1, (float)t.height);
    return x1 > x0 && y1 > y0 ? (double)(x1 - x0) * (y1 - y0) : 0.0;
}

/// Every frame side by side, in rows of up to 3, at half size (nearest)
bool contact_sheet(const std::string& path, uint32_t w, uint32_t h, const std::vector<std::vector<uint8_t>>& frames) {
    if (frames.empty()) return true;
    const uint32_t cols = std::min<uint32_t>(3, (uint32_t)frames.size()), rows = ((uint32_t)frames.size() + cols - 1) / cols;
    const uint32_t tw = w / 2, th = h / 2, W = cols * tw, H = rows * th;
    std::vector<uint8_t> sheet((size_t)W * H * 4, 255);
    for (size_t i = 0; i < frames.size(); i++)
        for (uint32_t y = 0; y < th; y++)
            for (uint32_t x = 0; x < tw; x++)
                std::memcpy(&sheet[(((size_t)(i / cols) * th + y) * W + (i % cols) * tw + x) * 4], &frames[i][((size_t)(2 * y) * w + 2 * x) * 4], 4);
    return zoo::png_write(path, W, H, sheet);
}

/// The projection check: the model drawn off centre, its covered pixels' bounds and depths against the box's 8 corners
/// projected on the CPU through the same matrices. A flipped y, a transposed matrix or another depth range moves the
/// silhouette outside the projected box. "" passes
std::string projection_check(hr::Renderer& r, hr::BlankScene& scene, const hr::GpuModel& m, const hr::TargetDesc& t) {
    hr::BlankScene shifted = scene;
    hr::Camera& c = shifted.camera;
    // (the camera moved along its right and up axes by a third of the view's half extent at the target: the model lands
    // down and to the left)
    float fwd[3], right[3], up[3] = {0, 1, 0};
    for (int k = 0; k < 3; k++) fwd[k] = c.target[k] - c.eye[k];
    const float dist = std::sqrt(fwd[0] * fwd[0] + fwd[1] * fwd[1] + fwd[2] * fwd[2]);
    right[0] = fwd[1] * up[2] - fwd[2] * up[1], right[1] = fwd[2] * up[0] - fwd[0] * up[2], right[2] = fwd[0] * up[1] - fwd[1] * up[0];
    const float rl = std::sqrt(right[0] * right[0] + right[1] * right[1] + right[2] * right[2]);
    const float half = dist * std::tan(c.fovy / 2) / 3;
    for (int k = 0; k < 3; k++) {
        const float d = right[k] / rl * half * (float)t.width / t.height + up[k] * half;
        c.eye[k] += d, c.target[k] += d;
    }
    hr::FrameStats fs;
    hr::Presented shot;
    std::string err;
    hr::Tonemap tm;
    tm.k = scene.exposure_k;
    if (!r.render({&m}, shifted, fs, err) || !r.render({&m}, shifted, fs, err) || !r.present(tm, shot, err)) return err;
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
    for (int i = 0; i < 8; i++) {
        const float p[3] = {i & 1 ? m.box_hi[0] : m.box_lo[0], i & 2 ? m.box_hi[1] : m.box_lo[1], i & 4 ? m.box_hi[2] : m.box_lo[2]};
        float x, y, z;
        hr::project_point(c, t.width, t.height, p, x, y, z);
        x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y), z0 = std::min(z0, z), z1 = std::max(z1, z);
    }
    float cx0 = 1e9f, cx1 = -1e9f, cy0 = 1e9f, cy1 = -1e9f, cz0 = 1e9f, cz1 = -1e9f;
    for (uint32_t y = 0; y < t.height; y++)
        for (uint32_t x = 0; x < t.width; x++)
            if (const size_t i = (size_t)y * t.width + x; shot.covered[i]) {
                cx0 = std::min(cx0, (float)x), cx1 = std::max(cx1, x + 1.0f), cy0 = std::min(cy0, (float)y), cy1 = std::max(cy1, y + 1.0f);
                cz0 = std::min(cz0, shot.depth[i]), cz1 = std::max(cz1, shot.depth[i]);
            }
    char b[256];
    const float tol = 2, ztol = 1e-4f;
    if (cx0 > cx1) return "nothing covered";
    if (cx0 < x0 - tol || cx1 > x1 + tol || cy0 < y0 - tol || cy1 > y1 + tol || cz0 < z0 - ztol || cz1 > z1 + ztol ||
        std::max((cx1 - cx0) / (x1 - x0), (cy1 - cy0) / (y1 - y0)) < 0.6f) {   // (it spans the box along one axis at least: thin
                                                                               // diagonal models fill one)
        std::snprintf(b, sizeof b, "covered x %.0f..%.0f y %.0f..%.0f z %.4f..%.4f, the box projects to x %.0f..%.0f y %.0f..%.0f z %.4f..%.4f",
                      cx0, cx1, cy0, cy1, cz0, cz1, x0, x1, y0, y1, z0, z1);
        return b;
    }
    return "";
}

uint64_t fnv(const std::vector<uint8_t>& b) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (uint8_t c : b) h = (h ^ c) * 0x100000001b3ull;
    return h;
}

std::string skipped_text(const hr::LoadStats& ls) {
    std::string t;
    for (const auto& [why, n] : ls.skipped) t += (t.empty() ? " | skipped: " : ", ") + std::to_string(n) + " " + why;
    return t;
}

std::string item_name(const std::string& rel) {
    std::string n = std::filesystem::path(rel).filename().string();
    if (const size_t k = n.find(".bfres"); k != std::string::npos) n.resize(k);
    return n;
}

int usage() {
    std::fprintf(stderr, "usage: zoo [--validate] [--romfs DIR] [--store DIR] [--goldens DIR] [--out DIR] [--slot N] [--sun I] [--sun-dir X,Y,Z] [romfs path ...]\n");
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    std::string romfs = "work/dump/romfs", store = "work/oot/game/prepared/tex", goldens = "work/zoo/goldens", outdir = "work/zoo/out";
    bool validate = false;
    float sun = -1, sun_dir[3] = {};
    bool have_sun_dir = false, flat_normals = false;
    int slot = hr::SLOT_MATERIAL;
    std::vector<std::string> items;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        auto val = [&]() -> std::string { return i + 1 < argc ? argv[++i] : std::string(); };
        if (a == "--validate") validate = true;
        else if (a == "--romfs") romfs = val();
        else if (a == "--store") store = val();
        else if (a == "--goldens") goldens = val();
        else if (a == "--out") outdir = val();
        else if (a == "--flat-normals") flat_normals = true;
        else if (a == "--sun") sun = (float)std::atof(val().c_str());
        else if (a == "--sun-dir") {
            if (std::sscanf(val().c_str(), "%f,%f,%f", &sun_dir[0], &sun_dir[1], &sun_dir[2]) != 3) return usage();
            have_sun_dir = true;
        }
        else if (a == "--slot") slot = std::atoi(val().c_str());
        else if (a.rfind("--", 0) == 0) return usage();
        else items.push_back(a);
    }
    if (items.empty()) items.assign(std::begin(kItems), std::end(kItems));

    const auto t_all = clk::now();
    std::string error;
    auto t0 = clk::now();
    hr::Assets assets;
    if (!assets.open(romfs, store, error)) return std::fprintf(stderr, "zoo: %s\n", error.c_str()), 1;
    const double open_ms = ms_since(t0);
    t0 = clk::now();
    hr::Device dev;
    if (!dev.create({validate}, error)) return std::fprintf(stderr, "zoo: %s\n", error.c_str()), 1;
    hr::Renderer renderer;
    hr::TargetDesc target;
    if (!renderer.create(dev, target, error)) return std::fprintf(stderr, "zoo: %s\n", error.c_str()), 1;
    const double device_ms = ms_since(t0);
    std::printf("zoo: assets %.0f ms, device + renderer %.0f ms (%s%s), target %ux%u\n", open_ms, device_ms, dev.props.deviceName,
                validate ? ", validation on" : "", target.width, target.height);
    std::filesystem::create_directories(goldens);
    std::filesystem::create_directories(outdir);
    std::vector<std::vector<uint8_t>> shown;

    hr::BlankScene scene;
    if (sun >= 0) scene.sun_intensity = sun;
    if (have_sun_dir) std::copy(sun_dir, sun_dir + 3, scene.sun_travel);
    int failed = 0;
    const uint64_t base_allocs = dev.allocations();
    const uint32_t base_images = renderer.pool().images_in_use(), base_storage = renderer.pool().storage_in_use();
    for (const std::string& rel : items) {
        const std::string name = item_name(rel);
        hr::LoadStats ls;
        t0 = clk::now();
        hr::GpuModel model;
        model.flat_normals = flat_normals;
        if (!model.load(dev, renderer.pool(), renderer.programs(), assets, rel, slot, ls, error)) {
            std::printf("%-48s FAIL load: %s\n", name.c_str(), error.c_str());
            failed++;
            continue;
        }
        const double load_ms = ms_since(t0);
        t0 = clk::now();
        // (the camera: the model's box from a fixed direction; the shapes are drawn with an identity world matrix, so the
        // box is the world box)
        scene.camera = hr::frame_box(model.box_lo, model.box_hi, (float)target.width / (float)target.height);
        hr::FrameStats fs;
        hr::Presented shot;
        bool ok = true;
        for (int f = 0; f < 2 && ok; f++) ok = renderer.render({&model}, scene, fs, error);
        hr::Tonemap tm;
        tm.k = scene.exposure_k;
        ok = ok && renderer.present(tm, shot, error);
        const std::vector<uint8_t>& frame = shot.rgba;
        const std::string proj = ok ? projection_check(renderer, scene, model, target) : std::string();
        const double render_ms = ms_since(t0);
        model.unload();
        const uint64_t allocs = dev.allocations();
        const bool leak = allocs != base_allocs || renderer.pool().images_in_use() != base_images ||
                          renderer.pool().storage_in_use() != base_storage;
        if (!ok) {
            std::printf("%-48s FAIL render: %s\n", name.c_str(), error.c_str());
            failed++;
            continue;
        }
        const uint64_t hash = fnv(frame);
        zoo::png_write(outdir + "/" + name + ".png", target.width, target.height, frame);
        shown.push_back(frame);
        // (does the frame show the model: fragments ran, the coverage is in range; are its pixels more than one colour)
        const double cover = (double)shot.covered_pixels / ((double)target.width * target.height);
        const double box_area = projected_box_area(scene.camera, model, target);
        const double cover_box = box_area > 0 ? shot.covered_pixels / box_area : 0;
        std::set<uint32_t> colours;
        for (size_t i = 0; i < shot.covered.size() && colours.size() < 2; i++)
            if (shot.covered[i]) colours.insert((uint32_t)frame[4 * i] | frame[4 * i + 1] << 8 | frame[4 * i + 2] << 16);
        const bool flat = colours.size() < 2;
        std::string shows;
        if (!proj.empty()) shows = "projection check: " + proj;
        else if (!fs.fs_invocations) shows = "no fragment shader invocations";
        else if (shot.covered_pixels < kCoverPixelsMin) shows = std::to_string(shot.covered_pixels) + " pixels covered";
        else if (cover_box < kCoverOfBoxMin) shows = "coverage " + std::to_string(cover_box) + " of the projected box, below " + std::to_string(kCoverOfBoxMin);
        else if (cover > kCoverMax) shows = "coverage " + std::to_string(cover) + " of the frame, above " + std::to_string(kCoverMax);
        const std::string gpath = goldens + "/" + name + ".png";
        std::string verdict;
        uint32_t gw = 0, gh = 0;
        std::vector<uint8_t> golden;
        if (!shows.empty()) {
            verdict = "FAIL (the model is not seen: " + shows + "; no golden recorded)";
            failed++;
        } else if (!std::filesystem::exists(gpath)) {
            verdict = zoo::png_write(gpath, target.width, target.height, frame) ? "RECORDED" : "FAIL (golden not written)";
            if (verdict[0] == 'F') failed++;
        } else if (!zoo::png_read(gpath, gw, gh, golden) || gw != target.width || gh != target.height) {
            verdict = "FAIL (golden unreadable or another size)";
            failed++;
        } else if (golden != frame) {
            std::vector<uint8_t> diff(frame.size());
            size_t px = 0;
            for (size_t i = 0; i < frame.size(); i += 4) {
                bool d = false;
                for (int c = 0; c < 3; c++) {
                    const int v = std::abs((int)frame[i + c] - (int)golden[i + c]);
                    diff[i + c] = (uint8_t)std::min(255, v * 16);
                    d |= v != 0 || frame[i + 3] != golden[i + 3];
                }
                diff[i + 3] = 255;
                px += d;
            }
            zoo::png_write(goldens + "/" + name + ".new.png", target.width, target.height, frame);
            zoo::png_write(goldens + "/" + name + ".diff.png", target.width, target.height, diff);
            verdict = "FAIL (" + std::to_string(px) + " pixels differ; .new.png and .diff.png written)";
            failed++;
        } else {
            verdict = "ok";
        }
        std::printf("%-48s %016llx %s | load %.1f ms (parse %.1f, archive %.1f, textures %.1f, translate %.1f) render+present %.1f ms | "
                    "draws %u/%u shapes, programs %u new %u cached, textures %u (%u missing) | vs %llu, clipped prims %llu, fs %llu, coverage %.1f%% (%.0f%% of its box)%s%s%s\n",
                    name.c_str(), (unsigned long long)hash, verdict.c_str(), load_ms, ls.parse_ms, ls.archive_ms, ls.textures_ms, ls.translate_ms,
                    render_ms, ls.draws, ls.shapes, ls.programs, ls.programs_cached, ls.textures, ls.textures_missing, (unsigned long long)fs.vs_invocations,
                    (unsigned long long)fs.clip_primitives, (unsigned long long)fs.fs_invocations, 100 * cover, 100 * cover_box, skipped_text(ls).c_str(), flat ? " | UNLIT/UNTEXTURED (one flat colour)" : "",
                    leak ? " | LEAK" : "");
        for (const std::string& n : ls.notes) std::printf("    note: %s\n", n.c_str());
        if (leak) failed++;
    }
    contact_sheet(outdir + "/contact.png", target.width, target.height, shown);
    renderer.destroy();
    const uint32_t verr = dev.validation_errors, vwarn = dev.validation_warnings;
    dev.destroy();
    const uint32_t verr_end = dev.validation_errors;
    std::printf("zoo: %zu items, %d failed, total %.0f ms%s\n", items.size(), failed, ms_since(t_all),
                validate ? (", validation: " + std::to_string(verr_end) + " errors (" + std::to_string(verr_end - verr) +
                            " at teardown), " + std::to_string(vwarn) + " warnings").c_str()
                         : "");
    return failed || (validate && dev.validation_errors) ? 1 : 0;
}
