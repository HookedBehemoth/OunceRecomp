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
#include <map>
#include <memory>
#include <set>

#include <fcntl.h>
#include <signal.h>
#include <unistd.h>
#include <fstream>
#include <string>
#include <vector>

#include "captured.h"
#include "png.h"
#include "scene.h"
#include "sheet.h"
#include "hr/ambient.h"
#include "hr/assets.h"
#include "hr/byml.h"
#include "hr/bake.h"
#include "hr/probes.h"
#include "hr/gpu.h"
#include "hr/model.h"
#include "hr/palette.h"
#include "hr/renderer.h"
#include "hr/scene_inputs.h"
#include "hr/sky.h"
#include "hr/terrain.h"
#include "hr/foliage.h"
#include "hr/select.h"
#include "hr/translate.h"
#include "hr/vfx.h"
#include "hr/vfx_stopgap.h"

namespace {

using clk = std::chrono::steady_clock;
double ms_since(clk::time_point t) { return std::chrono::duration<double, std::milli>(clk::now() - t).count(); }

// (--no-bloom: the tonemap's cBloom reads black, as before the bloom chain; --standin also turns it off, as the stand-in
// tonemap has none)
bool g_bloom = true;
// (--dump-bloom, scene mode: the scene colour, the bloom mask and the four levels after the frame as texdump files
// (<out>/bloom/*.bin, the bridge's HSTEX1 layout: work/handover/tools/bloom_ref.py reads them))
bool g_dump_bloom = false;
// (--trace, scene mode: the second frame's draws and dispatches as <out>/trace.tsv, trace.bin and trace_names.tsv
// (Renderer::trace_begin), for tools/verify/verify.py inputs)
bool g_trace = false;
// (--no-bake, scene mode: the base map's baked AO and SH lightmaps (romfs Bake/Scene, hr/bake.h) not loaded: c4
// +0x84 / +0x88 stay 0 and gsys_user2 holds zeros)
bool g_bake = true;
// (--no-probes, scene mode: the map's baked light probes (romfs Bake/Probe/Scene, hr/probes.h) not loaded: gsys_user5
// and 879's ProbeReference hold five null pointers)
bool g_probes = true;
// (--no-dof: the depth of field (pass_dof: dof_mipmap, dof_final) not run)
bool g_dof = true;
// (--no-smaa: SMAA (pass_smaa 0x80270da0) not run; the present copy reads the tonemap's target)
bool g_smaa = true;
// (--dump-depth, scene mode: the frame's depth as <out>/scene_<name>_depth.f32 (width x height float32, rows from the top
// as presented): work/handover/tools/game_only_mask.py compares it with the capture's depth)
bool g_dump_depth = false;
// (--no-shadows, scene mode: the sun's shadow passes (depth prepass, cascades, mask) not run; gsys_shadow_prepass reads
// the neutral white)
bool g_shadows = true;
// (--static-shadow, scene mode: the static depth shadow (the two maps drawn at load, the mask's variation 51) where
// GameBancParam enables it, with the Bakeable actors out of the cascades. On by default, as the game does
// (--no-static-shadow is a debug switch only). Open: with it on, the Kokiri tunnel (Bakeable, so out of the cascades)
// takes the full sun, which the game's frame does not; the cause is to be traced in the game's code, not worked around)
bool g_static_shadow = true;
// (--bakeable-cascades, scene mode: the banc's Bakeable actors and the terrain also cast into the sun cascades when the
// map has the static depth shadow; the game leaves them out (C by the Kokiri captures). The rule is I: Bakeable was
// followed from its parsers (f_805d7660, f_83b12ea0: placement +0x70 bit 0), but no reader was found on the way to the
// cascade lists (f_805134c0, f_805100d0, f_8051f560, cull_cpu_shapes))
bool g_bakeable_cascade_skip = true;
// (--no-projection-shadow, scene mode: no projection shadow B (gsys_projection1 neutral, c3 m6.y 0): Kokiri's leaf
// shadow off)
bool g_proj_shadow = true;
// (--no-volume-fog, scene mode: the volume fog's froxel chain (f_802b22a0) and composite (f_802a7380) not run)
bool g_volume_fog = true;
// (--no-terrain, scene mode: the map's terrain (hr/terrain.h) not drawn)
bool g_terrain = true;
// (--no-foliage, scene mode: the map's foliage (hr/foliage.h) not run)
bool g_foliage = true;
// (--tie-mark, scene mode: the foliage tie mark (Renderer::set_tie_mark) run and written to <out>/scene_NAME_ties.png:
// the pixels where two passing foliage fragments differ in colour, i.e. where the foliage lists' order decides the pixel.
// A diagnostic only: the checks are exact)
bool g_tie_mark = false;
// (--no-env-cube, scene mode: the env cube (pass_env_cube_compute 0x80295060) not run: the probe cube black, user1
// +0x80.. zero)
bool g_env_cube = true;
// (--scene-only PREFIX, repeatable, scene mode: only the placed actors whose name starts with one of them (an A/B test))
std::vector<std::string> g_scene_only;

bool write_post(hr::Renderer& r, int which, const std::string& path, std::string& error) {
    hr::PostImage im;
    // (100+: read_shadow's; 200+: read_fog's volumes, written as 2D images of height x depth rows; 300+: read_water's)
    if (which >= 300 ? !r.read_water(which - 300, im, error) : which >= 200 ? !r.read_fog(which - 200, im, error) : which >= 100 ? !r.read_shadow(which - 100, im, error) : !r.read_post(which, im, error))
        return false;
    std::vector<uint8_t> h(96, 0);
    std::memcpy(h.data(), "HSTEX1", 6);
    const uint32_t w[14] = {(uint32_t)im.format, 0, (uint32_t)VK_IMAGE_TYPE_2D, im.width, im.height, 1, 1, 1, 0, 0, 0, 1, 0, 0};
    std::memcpy(h.data() + 8, w, sizeof w);
    const uint64_t lv[2] = {96, im.bytes.size()};
    std::memcpy(h.data() + 80, lv, sizeof lv);
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return error = path + ": not written", false;
    const bool ok = std::fwrite(h.data(), 1, h.size(), f) == h.size() && std::fwrite(im.bytes.data(), 1, im.bytes.size(), f) == im.bytes.size();
    return std::fclose(f) == 0 && ok ? true : (error = path + ": not written", false);
}

/// The tonemap's parameters from the scene: the palette's white balance, k and p, the bloom's palette fields
hr::Tonemap tonemap_of(const hr::BlankScene& s) {
    hr::Tonemap tm;
    std::copy(s.tonemap_m, s.tonemap_m + 12, tm.m), tm.k = s.exposure_k, tm.p = s.bloom_p;
    tm.bloom = g_bloom, tm.bloom_threshold = s.bloom_threshold, tm.bloom_intensity = s.bloom_intensity, tm.bloom_clamp = s.bloom_clamp;
    // (the depth of field's near and far: the camera's (the capture's 0.1 and 25000 with its camera))
    tm.dof = g_dof;
    tm.smaa = g_smaa;
    if (!s.captured_camera) tm.dof_near = s.camera.near, tm.dof_far = s.camera.far;
    return tm;
}

// (the items until a zoo description format exists: static, non-skinned, opaque Model/model models; the last two meshlet
// shapes)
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
    "Model/Land_CrumblingGanonCastle_Rubble_A.Land_CrumblingGanonCastle_Rubble_A_05.bfres.zs",  // (a rock: meshlets, mask 0x11061)
    "Model/Land_DampeGrave_Building_A.Land_DampeGrave_Room_A_03.bfres.zs",   // (cliffs: two meshlet shapes, colours)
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
bool contact_sheet(const std::string& path, uint32_t w, uint32_t h, const std::vector<std::vector<uint8_t>>& frames, const uint8_t bg[3]) {
    if (frames.empty()) return true;
    const uint32_t cols = std::min<uint32_t>(3, (uint32_t)frames.size()), rows = ((uint32_t)frames.size() + cols - 1) / cols;
    const uint32_t tw = w / 2, th = h / 2, W = cols * tw, H = rows * th;
    std::vector<uint8_t> sheet((size_t)W * H * 4, 255);   // (empty cells: the frames' background colour)
    for (size_t i = 0; i < sheet.size(); i += 4) std::memcpy(&sheet[i], bg, 3);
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
    tm = tonemap_of(scene);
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

/// Whether the frame shows the model: "" yes, else why not (fragments, coverage; the projection check's verdict `proj`)
std::string seen_check(const hr::Presented& shot, const hr::FrameStats& fs, const std::string& proj, double cover, double cover_box) {
    if (!proj.empty()) return "projection check: " + proj;
    if (!fs.fs_invocations) return "no fragment shader invocations";
    if (shot.covered_pixels < kCoverPixelsMin) return std::to_string(shot.covered_pixels) + " pixels covered";
    if (cover_box < kCoverOfBoxMin) return "coverage " + std::to_string(cover_box) + " of the projected box, below " + std::to_string(kCoverOfBoxMin);
    if (cover > kCoverMax) return "coverage " + std::to_string(cover) + " of the frame, above " + std::to_string(kCoverMax);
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
    std::fprintf(stderr, "usage: zoo [--validate] [--standin] [--romfs DIR] [--store DIR] [--goldens DIR] [--out DIR] [--slot N] [--sun I] [--sun-dir X,Y,Z] [--palette NAME] [--world NAME] [--no-xlu] [--skip-shape NAME ...] [--sweep [N|all] [--sweep-filter TEXT] [--sweep-limit N] [--seconds S] [--png]] [--sheet NAME --sheet-filter PREFIX ... [--sheet-every N]] [--sheets] [--sheet-grid CxR] [--sheet-zoom F] [--scene NAME [--scene-limit N] [--scene-only PREFIX ...] [--dump-draws] [--captured-env] [--captured-systex DIR] [--captured-shape FILE] [--captured-material FILE] [--captured-storage FILE] [--isolate FILE] [--drawset FILE] [--dump-bloom] [--trace] [--no-bake] [--no-probes] [--dump-depth] [--tie-mark]] [--no-bloom] [--no-dof] [--no-smaa] [--no-shadows] [--static-shadow | --no-static-shadow] [--bakeable-cascades] [--no-projection-shadow] [--no-volume-fog] [--no-terrain] [--no-foliage] [--cache DIR | --no-cache] [romfs path ...]\n");
    return 2;
}

}  // namespace


/// Counts by class, with up to 3 examples each
struct Tally {
    std::map<std::string, std::pair<uint32_t, std::vector<std::string>>> by;
    void add(const std::string& cls, const std::string& example, uint32_t n = 1) {
        auto& e = by[cls];
        e.first += n;
        if (e.second.size() < 3) e.second.push_back(example);
    }
    void print(const char* title, size_t limit = SIZE_MAX) const {
        std::printf("%s\n", title);
        std::vector<std::pair<uint32_t, std::string>> order;
        for (const auto& [k, v] : by) order.emplace_back(v.first, k);
        std::sort(order.rbegin(), order.rend());
        if (order.size() > limit) order.resize(limit);
        for (const auto& [n, k] : order) {
            std::string ex;
            for (const std::string& e : by.at(k).second) ex += (ex.empty() ? "" : ", ") + e;
            std::printf("  %7u  %-60s e.g. %s\n", n, k.substr(0, 60).c_str(), ex.c_str());
        }
    }
};

/// The sweep (--sweep, docs/graphics/zoo.md): every model file of romfs/Model (but animation and skeleton-only files),
/// one at a time: loaded, framed by its box, rendered and presented twice (the two frames compared), checked as an item
/// is, unloaded. No goldens. One row a model goes to <out>/sweep.tsv as it finishes; the summary is read back from
/// that file, so a run resumed after a crash (--sweep-after) counts the whole sweep.
namespace sweepns {

const char* g_tsv_path = nullptr;
char g_current[512];           // (the model being swept: a crash's row names it)
std::vector<std::string> g_argv;
std::vector<char*>* g_crash_args = nullptr;   // (the arguments a crash restarts with, made before each model)

/// A fatal signal in a model: its row (class "crash") is appended and the zoo starts again on the next model
/// (--sweep-after), the crash-equivalent of catch and continue. Only async-signal-safe calls
void on_fatal(int sig) {
    if (g_tsv_path && g_current[0]) {
        const int fd = open(g_tsv_path, O_WRONLY | O_APPEND);
        if (fd >= 0) {
            char line[700];
            int n = 0;
            for (const char* p = g_current; *p && n < 600; p++) line[n++] = *p;
            const char* mid = "\tcrash\tsignal ";
            for (const char* p = mid; *p; p++) line[n++] = *p;
            if (sig >= 10) line[n++] = (char)('0' + sig / 10);
            line[n++] = (char)('0' + sig % 10);
            line[n++] = '\n';
            (void)!write(fd, line, (size_t)n);
            close(fd);
        }
        if (g_crash_args) execv("/proc/self/exe", g_crash_args->data());
    }
    _exit(128 + sig);
}

/// The class a shape-skip reason is counted under (LoadStats::skipped keys)
std::string skip_class(const std::string& why) {
    if (why.rfind("meshlet", 0) == 0) return "meshlet shape";
    if (why.rfind("no program for the slot", 0) == 0) return "program not found";
    if (why.rfind("no shader archive", 0) == 0) return "program not found (no archive)";
    if (why.rfind("no shader assign", 0) == 0) return "program not found (no shader assign)";
    if (why.rfind("program not drawable", 0) == 0) return "translation failure";
    if (why.rfind("vertex format not taken", 0) == 0) return "unhandled vertex format";
    return why;
}

std::string clean(std::string s) {
    for (char& c : s)
        if (c == '\t' || c == '\n' || c == ';' || c == '=') c = ' ';
    return s;
}

double rss_mb() {
    long pages = 0, rss = 0;
    if (FILE* f = std::fopen("/proc/self/statm", "r")) {
        if (std::fscanf(f, "%ld %ld", &pages, &rss) != 2) rss = 0;
        std::fclose(f);
    }
    return rss * (double)sysconf(_SC_PAGESIZE) / (1 << 20);
}

struct Row {
    std::string model, cls, detail;
    uint32_t shapes = 0, drawn = 0, textures_missing = 0;
    std::map<std::string, uint32_t> skipped;   // (full reason -> shapes)
    std::string flags, missing_textures;   // (missing_textures: the names, comma separated)
    double ms = 0, coverage = 0, rss = 0;
};

void write_row(FILE* f, const Row& r) {
    std::string sk;
    for (const auto& [why, n] : r.skipped) sk += (sk.empty() ? "" : "; ") + clean(why) + "=" + std::to_string(n);
    std::fprintf(f, "%s\t%s\t%s\t%u\t%u\t%u\t%s\t%s\t%.1f\t%.4f\t%.0f\t%s\n", r.model.c_str(), r.cls.c_str(), clean(r.detail).c_str(), r.shapes,
                 r.drawn, r.textures_missing, sk.c_str(), r.flags.c_str(), r.ms, r.coverage, r.rss, clean(r.missing_textures).c_str());
    std::fflush(f);
}

const char* const kHeader = "model\tclass\tdetail\tshapes\tdrawn\ttextures_missing\tskipped\tflags\tms\tcoverage\trss_mb\tmissing_textures\n";

std::vector<std::string> split(const std::string& s, const std::string& sep) {
    std::vector<std::string> out;
    size_t a = 0;
    for (size_t b; (b = s.find(sep, a)) != std::string::npos; a = b + sep.size()) out.push_back(s.substr(a, b - a));
    out.push_back(s.substr(a));
    return out;
}

/// The summary from the whole TSV: models by class, models by flag, shapes by class, the top full reasons
void summary(const std::string& path) {
    std::ifstream in(path);
    std::string line;
    std::getline(in, line);   // (the header)
    Tally classes, flags, shape_classes, reasons, textures;
    size_t models = 0, shapes = 0, drawn = 0;
    double ms = 0, rss_max = 0;
    while (std::getline(in, line)) {
        const std::vector<std::string> c = split(line, "\t");
        if (c.size() < 3) continue;
        models++;
        const std::string cls = c[1] == "crash" ? "crash-equivalent (" + c[2] + ")" : c[1];
        classes.add(cls, c[0]);
        if (c.size() < 11) continue;
        shapes += std::stoul(c[3]), drawn += std::stoul(c[4]), ms += std::stod(c[8]), rss_max = std::max(rss_max, std::stod(c[10]));
        if (std::stoul(c[4])) shape_classes.add("drawn", c[0], (uint32_t)std::stoul(c[4]));
        if (!c[6].empty())
            for (const std::string& e : split(c[6], "; ")) {
                const size_t eq = e.rfind('=');
                const uint32_t n = (uint32_t)std::stoul(e.substr(eq + 1));
                shape_classes.add(skip_class(e.substr(0, eq)), c[0], n);
                reasons.add(e.substr(0, eq), c[0], n);
            }
        if (!c[7].empty())
            for (const std::string& f : split(c[7], ",")) flags.add(f, c[0]);
        if (c.size() >= 12 && !c[11].empty())
            for (const std::string& t : split(c[11], ",")) textures.add(t, c[0]);
    }
    std::printf("sweep: %zu models, %zu shapes, %zu drawn; %.0f s in the models; peak RSS %.0f MB\n", models, shapes, drawn, ms / 1000, rss_max);
    classes.print("models by class (the first that applies):");
    flags.print("models with (any number of these):");
    shape_classes.print("shapes by class:");
    reasons.print("top shape reasons:", 20);
    textures.print("top missing textures (models):", 20);
}

}  // namespace sweepns

int sweep(hr::Device& dev, hr::Renderer& renderer, hr::Assets& assets, hr::BlankScene& scene, const hr::TargetDesc& target, int slot,
          size_t limit, double seconds, const std::string& filter, const std::string& after, bool png, bool no_xlu, const std::string& outdir) {
    using namespace sweepns;
    std::vector<std::string> files;
    for (const auto& e : std::filesystem::directory_iterator(assets.romfs->root() + "/Model")) {
        const std::string n = e.path().filename().string();
        if (n.size() < 9 || n.compare(n.size() - 9, 9, ".bfres.zs") || n.find(".anim.") != std::string::npos ||
            n.find("_Animation") != std::string::npos || n.find(".Skeleton.") != std::string::npos)
            continue;
        if (!filter.empty() && n.find(filter) == std::string::npos) continue;
        // (the Foliage.Foliage* files are the foliage draws' material carriers (a dummy cube under a mesh shading model,
        // their draw methods): drawn through the scene's foliage (hr/foliage.h), not counted here)
        if (n.rfind("Foliage.Foliage", 0) == 0) continue;
        files.push_back("Model/" + n);
    }
    std::sort(files.begin(), files.end());
    if (!after.empty()) {   // (resumed after a crash: the models after `after`)
        auto it = std::find_if(files.begin(), files.end(), [&](const std::string& f) { return item_name(f) == after; });
        files.erase(files.begin(), it == files.end() ? it : it + 1);
    }
    if (files.size() > limit) files.resize(limit);

    static std::string tsv;
    tsv = outdir + "/sweep.tsv";
    FILE* out = std::fopen(tsv.c_str(), after.empty() ? "w" : "a");
    if (!out) return std::fprintf(stderr, "zoo: %s not writable\n", tsv.c_str()), 1;
    if (after.empty()) std::fputs(kHeader, out), std::fflush(out);
    g_tsv_path = tsv.c_str();
    struct sigaction sa{};
    sa.sa_handler = on_fatal, sa.sa_flags = SA_NODEFER | SA_RESETHAND;
    for (int s : {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT}) sigaction(s, &sa, nullptr);

    const uint64_t base_allocs = dev.allocations();
    const uint32_t base_images = renderer.pool().images_in_use(), base_storage = renderer.pool().storage_in_use();
    const auto t0 = clk::now();
    size_t done = 0;
    uint64_t arena_peak = 0;   // (the most arena one frame took this run, and whose)
    std::string arena_peak_model;
    for (const std::string& rel : files) {
        if (ms_since(t0) > seconds * 1000) break;
        Row row;
        row.model = item_name(rel);
        std::snprintf(g_current, sizeof g_current, "%s", row.model.c_str());
        {   // (the arguments a crash restarts with: these, the resume point replaced by this model)
            static std::vector<std::string> a;
            a.clear();
            for (size_t i = 0; i < g_argv.size(); i++) {
                if (g_argv[i] == "--sweep-after" || g_argv[i] == "--sweep-limit") { i++; continue; }
                a.push_back(g_argv[i]);
                if (g_argv[i] == "--sweep" && i + 1 < g_argv.size() && g_argv[i + 1][0] != '-') i++;   // (its count: replaced below)
            }
            a.push_back("--sweep-after"), a.push_back(row.model);
            if (limit != SIZE_MAX) a.push_back("--sweep-limit"), a.push_back(std::to_string(files.size() - done - 1));
            static std::vector<char*> ptrs;
            ptrs.clear();
            for (std::string& s : a) ptrs.push_back(s.data());
            ptrs.push_back(nullptr);
            g_crash_args = &ptrs;
        }
        if (const char* c = std::getenv("ZOO_SWEEP_CRASH"); c && row.model == c) raise(SIGSEGV);   // (a test of the restart)
        const auto tm0 = clk::now();
        const uint32_t verr0 = dev.validation_errors, vwarn0 = dev.validation_warnings;
        dev.validation_last.clear();
        hr::LoadStats ls;
        std::string error;
        std::vector<std::string> flags;
        try {
            hr::GpuModel model;
            model.no_xlu = no_xlu;
            model.depth_slots = {hr::SLOT_ZPREPASS, hr::SLOT_DEPTHSHADOW};   // (the prepass, as in a scene)
            if (!model.load(dev, renderer.pool(), renderer.programs(), assets, rel, slot, ls, error)) {
                row.cls = "load failed", row.detail = error;
            } else if (model.draws.empty()) {
                // (nothing drawn: the class of the reason most shapes were skipped for)
                std::map<std::string, uint32_t> by;
                for (const auto& [why, n] : ls.skipped) by[skip_class(why)] += n;
                std::string top;
                uint32_t topn = 0;
                for (const auto& [k, n] : by)
                    if (n > topn) top = k, topn = n;
                row.cls = top.empty() ? "nothing drawable (no shapes)" : top;
                for (const auto& [why, n] : ls.skipped_detail)
                    if (skip_class(why) == top) { row.detail = why; break; }
            } else {
                // (the framing rule: the default view; when the model is not seen from it (a ceiling from above, a
                // plane from its back), the other views in a fixed order, and the one that covers the most pixels; ties
                // keep the earlier view, so the choice is deterministic)
                hr::FrameStats fs;
                hr::Presented shot[2];
                hr::Tonemap tm;
                tm = tonemap_of(scene);
                bool ok = true;
                std::string seen, proj;
                int best_view = -1;
                uint64_t best_cover = 0;
                const float aspect = (float)target.width / (float)target.height;
                for (int v = 0; v < hr::kFrameViews && ok; v++) {
                    scene.camera = hr::frame_box(model.box_lo, model.box_hi, aspect, 0.8f, v);
                    for (int f = 0; f < 2 && ok; f++) ok = renderer.render({&model}, scene, fs, error) && renderer.present(tm, shot[f], error);
                    if (fs.arena_bytes > arena_peak) arena_peak = fs.arena_bytes, arena_peak_model = row.model;
                    if (!ok) break;
                    const double cover = (double)shot[1].covered_pixels / ((double)target.width * target.height);
                    const double area = projected_box_area(scene.camera, model, target);
                    proj = projection_check(renderer, scene, model, target);
                    seen = seen_check(shot[1], fs, proj, cover, area > 0 ? shot[1].covered_pixels / area : 0);
                    if (seen.empty()) {   // (seen from this view: keep it)
                        best_view = v;
                        break;
                    }
                    if (v == 0 || shot[1].covered_pixels > best_cover) best_cover = shot[1].covered_pixels, best_view = v;
                    if (v == hr::kFrameViews - 1 && best_view != v) {   // (none is seen: render the best again for the row)
                        scene.camera = hr::frame_box(model.box_lo, model.box_hi, aspect, 0.8f, best_view);
                        for (int f = 0; f < 2 && ok; f++) ok = renderer.render({&model}, scene, fs, error) && renderer.present(tm, shot[f], error);
                        if (!ok) break;
                        const double c2 = (double)shot[1].covered_pixels / ((double)target.width * target.height);
                        const double a2 = projected_box_area(scene.camera, model, target);
                        proj = projection_check(renderer, scene, model, target);
                        seen = seen_check(shot[1], fs, proj, c2, a2 > 0 ? shot[1].covered_pixels / a2 : 0);
                    }
                }
                if (!ok) {
                    row.cls = "render failed", row.detail = error;
                } else {
                    const hr::Presented& s = shot[1];
                    row.coverage = (double)s.covered_pixels / ((double)target.width * target.height);
                    if (best_view > 0) flags.push_back("view " + std::to_string(best_view));
                    size_t differ = 0;
                    for (size_t i = 0; i < s.rgba.size(); i++) differ += s.rgba[i] != shot[0].rgba[i];
                    std::set<uint32_t> colours;
                    for (size_t i = 0; i < s.covered.size() && colours.size() < 2; i++)
                        if (s.covered[i]) colours.insert((uint32_t)s.rgba[4 * i] | s.rgba[4 * i + 1] << 8 | s.rgba[4 * i + 2] << 16);
                    if (differ) flags.push_back("non-deterministic");
                    if (!seen.empty()) flags.push_back(s.covered_pixels == 0 || !fs.fs_invocations ? "zero coverage" : "not seen");
                    if (colours.size() < 2 && s.covered_pixels) flags.push_back("flat colour");
                    if (differ) row.cls = "non-deterministic", row.detail = std::to_string(differ) + " bytes differ between the two frames";
                    else if (!seen.empty() && (s.covered_pixels == 0 || !fs.fs_invocations)) row.cls = "zero coverage", row.detail = seen;
                    else if (!seen.empty()) row.cls = "not seen", row.detail = seen;
                    else if (colours.size() < 2) row.cls = "flat colour";
                    if (png) {
                        std::vector<uint8_t> view = s.rgba;   // (DISPLAY ONLY: opaque)
                        for (size_t i = 3; i < view.size(); i += 4) view[i] = 255;
                        zoo::png_write(outdir + "/sweep_" + row.model + ".png", target.width, target.height, view);
                    }
                }
            }
            model.unload();
        } catch (const std::exception& e) {
            row.cls = "crash", row.detail = std::string("exception: ") + e.what();
        } catch (...) {
            row.cls = "crash", row.detail = "exception";
        }
        // (the model-level flags, then the class when none of the above gave one)
        if (ls.textures_missing) flags.push_back("missing texture");
        for (const auto& [why, n] : ls.skipped) {
            const std::string c = skip_class(why);
            if (std::find(flags.begin(), flags.end(), c) == flags.end()) flags.push_back(c);
        }
        if (dev.validation_errors != verr0 || dev.validation_warnings != vwarn0) flags.push_back("validation message");
        const bool leak = dev.allocations() != base_allocs || renderer.pool().images_in_use() != base_images ||
                          renderer.pool().storage_in_use() != base_storage;
        if (leak) flags.push_back("leak");
        if (row.cls.empty()) {
            if (dev.validation_errors != verr0 || dev.validation_warnings != vwarn0) row.cls = "validation message", row.detail = dev.validation_last;
            else if (leak) row.cls = "leak";
            else if (ls.textures_missing) row.cls = "missing texture", row.detail = std::to_string(ls.textures_missing) + " textures";
            else if (!ls.skipped.empty()) {
                row.cls = "partial", row.detail = ls.skipped_detail.begin()->first;
            } else row.cls = "ok";
        }
        for (const std::string& f : flags) row.flags += (row.flags.empty() ? "" : ",") + f;
        row.shapes = ls.shapes, row.drawn = ls.draws, row.textures_missing = ls.textures_missing, row.skipped = ls.skipped_detail;
        for (const std::string& t : ls.missing_textures) row.missing_textures += (row.missing_textures.empty() ? "" : ",") + t;
        row.ms = ms_since(tm0), row.rss = rss_mb();
        write_row(out, row);
        if (row.cls == "render failed" && row.detail.find("submission failed") != std::string::npos) {
            // (the device is lost, most likely a GPU page fault in this model's draws: every later submission fails, and
            // a hung GPU takes the desktop's compositor through the reset with it. Stop; --sweep-after skips it)
            std::fprintf(stderr, "sweep: the device was lost at %s; stopping (resume with --sweep-after %s)\n", row.model.c_str(),
                         row.model.c_str());
            done++;
            break;
        }
        if (renderer.programs().size() > 512) renderer.programs().clear(dev);   // (bounded: the disk cache keeps them)
        done++;
        if (done % 200 == 0) std::fprintf(stderr, "sweep: %zu of %zu, %.0f s, RSS %.0f MB\n", done, files.size(), ms_since(t0) / 1000, row.rss);
    }
    g_current[0] = 0;
    std::fclose(out);
    std::printf("sweep: %zu models this run in %.0f s; peak arena %.1f MB (%s)\n", done, ms_since(t0) / 1000, arena_peak / 1048576.0,
                arena_peak_model.c_str());
    summary(tsv);
    return 0;
}

/// The zoo's sheets (--sheet NAME --sheet-filter TEXT..., --sheets): every model file whose name starts with one of the
/// filters, rendered at the target's size with a tight framing (frame_points: the model's sampled positions fill
/// `fill` of the frame), and tiled 1:1 into pages <out>/sheets/NAME_NN.png of cols x rows cells, each with its name
/// under it; a model that fails a check keeps its cell, with the failure class in red. Each cell is also
/// <out>/sheets/NAME/<model>.png. `every`: only every Nth matching model, up to `limit`
struct SheetSet {
    std::string name;
    std::vector<std::string> prefixes;
    size_t every = 1, limit = SIZE_MAX;
};
const std::vector<SheetSet>& standard_sheets() {
    static const std::vector<SheetSet> k = {{"humanoids", {"Npc_", "Player"}},
                                            {"creatures", {"Enemy_", "Horse", "Animal_"}},
                                            {"items", {"Item_", "Weapon", "Armor"}},
                                            {"objects", {"Obj_", "Land_"}, 0, 150}};   // (every: 0 = spread `limit` over the matches)
    return k;
}

int sheet(hr::Device& dev, hr::Renderer& renderer, hr::Assets& assets, hr::BlankScene& scene, const hr::TargetDesc& target, int slot,
          const SheetSet& set, uint32_t cols, uint32_t rows, float zoom, const std::string& outdir) {
    std::vector<std::string> files;
    for (const auto& e : std::filesystem::directory_iterator(assets.romfs->root() + "/Model")) {
        const std::string n = e.path().filename().string();
        if (n.size() < 9 || n.compare(n.size() - 9, 9, ".bfres.zs") || n.find(".anim.") != std::string::npos ||
            n.find("_Animation") != std::string::npos || n.find(".Skeleton.") != std::string::npos)
            continue;
        bool want = false;
        for (const std::string& f : set.prefixes) want |= n.rfind(f, 0) == 0;
        if (want) files.push_back("Model/" + n);
    }
    std::sort(files.begin(), files.end());
    size_t every = set.every;
    if (every == 0) every = std::max<size_t>(1, (files.size() + set.limit - 1) / std::max<size_t>(set.limit, 1));
    {
        std::vector<std::string> kept;
        for (size_t i = 0; i < files.size() && kept.size() < set.limit; i += every) kept.push_back(files[i]);
        files.swap(kept);
    }
    const std::string dir = outdir + "/sheets/" + set.name;
    std::filesystem::create_directories(dir);
    const auto t0 = clk::now();
    const float aspect = (float)target.width / (float)target.height;
    uint8_t bg[4] = {5, 5, 8, 255};   // (the presented clear colour; taken from the first frame's uncovered pixel)
    bool have_bg = false;
    std::vector<zoo::SheetCell> cells;
    int pages = 0;
    std::map<std::string, uint32_t> classes;
    const uint32_t per = cols * rows;
    for (size_t fi = 0; fi < files.size(); fi++) {
        const std::string& rel = files[fi];
        std::string name = item_name(rel);
        if (const size_t dot = name.find('.'); dot != std::string::npos) name = name.substr(dot + 1);
        zoo::SheetCell cell;
        std::string cls, error;
        hr::LoadStats ls;
        hr::GpuModel model;
        model.depth_slots = {hr::SLOT_ZPREPASS, hr::SLOT_DEPTHSHADOW};   // (the prepass, as in a scene)
        std::vector<uint8_t> frame;
        if (!model.load(dev, renderer.pool(), renderer.programs(), assets, rel, slot, ls, error)) {
            cls = "load failed";
        } else if (model.draws.empty()) {
            std::map<std::string, uint32_t> by;
            for (const auto& [why, n] : ls.skipped) by[sweepns::skip_class(why)] += n;
            uint32_t top = 0;
            for (const auto& [k, n] : by)
                if (n > top) cls = k, top = n;
            if (cls.empty()) cls = "no shapes";
        } else {
            scene.camera = model.points.empty() ? hr::frame_box(model.box_lo, model.box_hi, aspect)
                                                : hr::frame_points(model.points.data(), model.points.size() / 3, aspect, 0.9f, 1.0f);
            hr::FrameStats fs;
            hr::Presented shot[2];
            hr::Tonemap tm;
            tm = tonemap_of(scene);
            bool ok = true;
            // (the framing refined on the frame itself, twice: the covered pixels' bounds moved to the middle and scaled to
            // 90% of the frame in the limiting dimension (the sampled points' perspective bound is loose); then --sheet-zoom)
            for (int pass = 0; pass < 3 && ok; pass++) {
                ok = renderer.render({&model}, scene, fs, error) && renderer.present(tm, shot[0], error);
                if (!ok) break;
                int x0 = INT32_MAX, x1 = -1, y0 = INT32_MAX, y1 = -1;
                for (uint32_t y = 0; y < target.height; y++)
                    for (uint32_t x = 0; x < target.width; x++)
                        if (shot[0].covered[(size_t)y * target.width + x])
                            x0 = std::min(x0, (int)x), x1 = std::max(x1, (int)x + 1), y0 = std::min(y0, (int)y), y1 = std::max(y1, (int)y + 1);
                if (x1 < 0) break;
                hr::Camera& c = scene.camera;
                float fwd[3], right[3], up[3];
                for (int k = 0; k < 3; k++) fwd[k] = c.target[k] - c.eye[k];
                const float dist = std::sqrt(fwd[0] * fwd[0] + fwd[1] * fwd[1] + fwd[2] * fwd[2]);
                for (float& f : fwd) f /= dist;
                right[0] = fwd[1] * c.up[2] - fwd[2] * c.up[1], right[1] = fwd[2] * c.up[0] - fwd[0] * c.up[2], right[2] = fwd[0] * c.up[1] - fwd[1] * c.up[0];
                const float rl = std::sqrt(right[0] * right[0] + right[1] * right[1] + right[2] * right[2]);
                for (float& f : right) f /= rl;
                up[0] = right[1] * fwd[2] - right[2] * fwd[1], up[1] = right[2] * fwd[0] - right[0] * fwd[2], up[2] = right[0] * fwd[1] - right[1] * fwd[0];
                const float per_px = 2 * dist * std::tan(c.fovy / 2) / (float)target.height;   // (world units a pixel at the target)
                const float dx = ((x0 + x1) / 2.0f - target.width / 2.0f) * per_px, dy = (target.height / 2.0f - (y0 + y1) / 2.0f) * per_px;
                float scale = std::min(0.9f * target.width / (float)(x1 - x0), 0.9f * target.height / (float)(y1 - y0));
                if (pass == 2) scale = zoom;   // (the last pass: only the zoom)
                else scale = std::clamp(scale, 0.25f, 8.0f);
                const float nd = dist / scale;
                for (int k = 0; k < 3; k++) {
                    c.target[k] += right[k] * dx + up[k] * dy;
                    c.eye[k] = c.target[k] - fwd[k] * nd;
                }
                c.near = std::max(c.near * nd / dist, 1e-4f), c.far = c.far * nd / dist + dist;
                if (pass == 1 && zoom == 1.0f) break;
            }
            for (int f = 0; f < 2 && ok; f++) ok = renderer.render({&model}, scene, fs, error) && renderer.present(tm, shot[f], error);
            if (!ok) {
                cls = "render failed";
            } else {
                const hr::Presented& s = shot[1];
                frame = s.rgba;
                if (!have_bg)
                    for (size_t i = 0; i < s.covered.size(); i++)
                        if (!s.covered[i]) {
                            std::memcpy(bg, &s.rgba[4 * i], 3), have_bg = true;
                            break;
                        }
                std::set<uint32_t> colours;
                for (size_t i = 0; i < s.covered.size() && colours.size() < 2; i++)
                    if (s.covered[i]) colours.insert((uint32_t)s.rgba[4 * i] | s.rgba[4 * i + 1] << 8 | s.rgba[4 * i + 2] << 16);
                if (s.rgba != shot[0].rgba) cls = "non-deterministic";
                else if (!fs.fs_invocations || s.covered_pixels < kCoverPixelsMin) cls = "zero coverage";
                else if (colours.size() < 2) cls = "flat colour";
                else if (ls.textures_missing) cls = "missing texture";
                else if (!ls.skipped.empty()) cls = "partial";
            }
        }
        model.unload();
        if (cls.empty()) cls = "ok";
        classes[cls]++;
        if (frame.empty()) {
            frame.resize((size_t)target.width * target.height * 4);
            for (size_t i = 0; i < frame.size(); i += 4) std::memcpy(&frame[i], bg, 3), frame[i + 3] = 255;
        }
        for (size_t i = 3; i < frame.size(); i += 4) frame[i] = 255;   // (DISPLAY ONLY: opaque)
        zoo::png_write(dir + "/" + name + ".png", target.width, target.height, frame);
        cell.rgba = std::move(frame);
        cell.label = cls == "ok" ? name : name + " - " + cls;
        cell.failed = cls != "ok";
        cells.push_back(std::move(cell));
        if (cells.size() == per || fi + 1 == files.size()) {
            const int n = zoo::write_pages(outdir + "/sheets/" + set.name, target.width, target.height, cols, rows, cells, bg, pages + 1);
            if (!n) return std::fprintf(stderr, "zoo: sheet %s: a page was not written\n", set.name.c_str()), 1;
            pages += n;
            cells.clear();
        }
        if (cls == "render failed" && error.find("submission failed") != std::string::npos) {
            std::fprintf(stderr, "sheet %s: the device was lost at %s; stopping\n", set.name.c_str(), name.c_str());
            return 1;
        }
        if (renderer.programs().size() > 512) renderer.programs().clear(dev);
    }
    std::string by;
    for (const auto& [k, n] : classes) by += (by.empty() ? "" : ", ") + k + " " + std::to_string(n);
    std::printf("sheet %s: %zu models (every %zu), %d pages of %ux%u at %ux%u, %.0f s; %s\n", set.name.c_str(), files.size(), every, pages, cols, rows,
                target.width, target.height, ms_since(t0) / 1000, by.c_str());
    return 0;
}

/// --dump-draws: what each draw of the scene's frame bound, as text (one "draw" line, then its world, blocks (hex),
/// textures and storage buffers), for work/handover/tools/zoo_vs_game.py
void write_draw_dump(const std::string& path, const std::vector<hr::DrawRecord>& recs) {
    FILE* f = std::fopen(path.c_str(), "w");
    if (!f) return;
    for (size_t i = 0; i < recs.size(); i++) {
        const hr::DrawRecord& r = recs[i];
        std::fprintf(f, "draw %zu inst %u model %s label %s program %u vs %016llx fs %016llx xlu %d state %s\n", i, r.instance, r.model.c_str(),
                     r.label.c_str(), r.program, (unsigned long long)r.vs_key, (unsigned long long)r.fs_key, r.translucent, r.state.c_str());
        std::fprintf(f, "world");
        for (float w : r.world) std::fprintf(f, " %.9g", w);
        std::fprintf(f, "\n");
        for (const auto& b : r.blocks) {
            std::fprintf(f, "block %d c%u %s %zu ", b.stage, b.bank, b.name.c_str(), b.bytes.size());
            for (uint8_t c : b.bytes) std::fprintf(f, "%02x", c);
            std::fprintf(f, "\n");
        }
        for (const auto& t : r.textures) std::fprintf(f, "tex %d %u %s %s\n", t.stage, t.location, t.sampler.c_str(), t.desc.c_str());
        for (const auto& [st, n] : r.storage) std::fprintf(f, "storage %d %s\n", st, n.c_str());
    }
    std::fclose(f);
}

/// --scene NAME: the in-game zoo's scene (games/oot/zoo/NAME.toml, as make_zoo.py builds it into the Sage Room) placed
/// as the game places it, seen through the Sage Room capture's camera (blocks_sage, present 1500), in one frame; the
/// frame is compared with <goldens>/scene_NAME.png like an item's
int run_scene(hr::Device& dev, hr::Renderer& renderer, hr::Assets& assets, hr::BlankScene& scene, const hr::TargetDesc& target, int slot,
              zoo::SceneDesc& desc, size_t limit, bool dump, bool flat_normals, bool no_xlu, const std::vector<std::string>& skip_shapes,
              const std::string& outdir, const std::string& goldens) {
    const std::string& name = desc.name;
    std::string error;
    for (const std::string& n : desc.notes) std::printf("    note: %s\n", n.c_str());
    if (!g_scene_only.empty())
        desc.placed.erase(std::remove_if(desc.placed.begin(), desc.placed.end(), [](const zoo::Placed& p) {
            return std::none_of(g_scene_only.begin(), g_scene_only.end(), [&](const std::string& o) { return p.actor.rfind(o, 0) == 0; });
        }), desc.placed.end());
    if (desc.placed.size() > limit) desc.placed.resize(limit);
    hr::TextureCache textures;   // (before the models: they release into it)
    // (the projection shadows A and B: the EnvSetParam's ProjShadowA / ProjShadowB texture through its
    // ModelSceneShadowParam entry's projector, bound as gsys_projection0 / 1 with c3 m5 and m6; clamped unless the entry
    // repeats (the item's sampler wrap, f_80cf8f30: 1 with Repeat, else 7))
    for (int item = 0; item < 2; item++) {
        const zoo::SceneDesc::ProjShadow& ps = item ? desc.proj_shadow_b : desc.proj_shadow_a;
        const char* const what = item ? "B" : "A";
        const std::string slot = item ? "gsys_projection1" : "gsys_projection0";
        if (!g_proj_shadow || !ps.on) {
            if (!ps.why.empty() || !g_proj_shadow)
                std::printf("scene %s: projection shadow %s off: %s\n", name.c_str(), what, !g_proj_shadow ? "--no-projection-shadow" : ps.why.c_str());
            continue;
        }
        if (scene.systex_handles.count(slot)) continue;
        // (tau = BiasTrans + 0.5 + the scroll s + the swing w. Item 0's BiasTrans is the wind scroll T, which
        // scene_env_wm_apply 0x803dc858 stores each frame, and its AnimTransVel is set to 0: the sample's captured
        // item0_bias_w. STOPGAP(proj-anim-state): s, ρ and the swing are history from the item's construction (dt =
        // item+0x5cc x [mod+0x230], U); without a sample they are 0 and item 0's T is the file's BiasTrans)
        float tau[2] = {ps.bias_trans[0] + 0.5f, ps.bias_trans[1] + 0.5f};
        float weight = std::clamp(ps.density, 0.0f, 1.0f);
        if (item == 0) {
            if (desc.sample && desc.s.have_proj_a) tau[0] = desc.s.proj_a_bias_w[0], tau[1] = desc.s.proj_a_bias_w[1];
            // (STOPGAP(proj-a-weight): w0 = sat(Density) x sat(item 0 +0x5c4), +0x5c4 from scene_env_wm_apply (wm+0xb70 x
            // (1 - wm+0xaec)), whose palette source is not proven: the sample's captured m6.x; 0 without a sample)
            weight = desc.sample && desc.s.have_proj_a ? desc.s.proj_a_weight : 0.0f;
        }
        float* world = item ? scene.proj_b_world : scene.proj_a_world;
        const hr::TextureCache::Entry& e = textures.acquire(dev, renderer.pool(), assets, ps.texture);   // (held for the scene, never released)
        if (e.id < 0) {
            std::printf("scene %s: projection shadow %s off: texture %s: %s\n", name.c_str(), what, ps.texture.c_str(), e.why.c_str());
            continue;
        }
        if (!hr::projector_tex_rows(ps.pos, ps.at, ps.up, ps.fovy_deg, ps.aspect, ps.bias_rotate, ps.bias_scale, tau, world)) {
            std::printf("scene %s: projection shadow %s off: projector %s is degenerate\n", name.c_str(), what, ps.projector.c_str());
            continue;
        }
        // (the filter: min 3 (linear, mipmap nearest), mag 1 (linear), as the HF capture binds both items' samplers (all 807
        // bindings of each at p1500 of verify_hf_probe_P1). STOPGAP(proj-sampler-filter): the writer of the filter is untraced)
        VkSamplerCreateInfo ci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        ci.magFilter = ci.minFilter = VK_FILTER_LINEAR, ci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        ci.addressModeU = ci.addressModeV = ci.addressModeW = ps.repeat ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        ci.minLod = 0, ci.maxLod = 16;
        const int sid = renderer.pool().add_sampler(ci);
        if (sid < 0) {
            std::printf("scene %s: projection shadow %s off: no sampler\n", name.c_str(), what);
            continue;
        }
        scene.systex_handles[slot] = hr::Pool::handle(e.id, (uint32_t)sid);
        (item ? scene.proj_b_on : scene.proj_a_on) = true;
        (item ? scene.proj_b_weight : scene.proj_a_weight) = weight;
        std::printf("scene %s: projection shadow %s: %s through projector %s (EnvSet %s), %s, tau (%g, %g), weight %g\n", name.c_str(), what,
                    ps.texture.c_str(), ps.projector.c_str(), ps.env_set.c_str(), e.desc.c_str(), tau[0], tau[1], weight);
    }
    // (system slot 26, gsys_user2: the scene height map, GameBancParam HeightMapParam FtxbName (scene_height_map_load
    // 0x80843bd0; view_system_slots_env_write 0x803503c0 binds it at 0x8035054c), with sampler 405 as the HF capture
    // binds it: min 5 (linear, mipmap linear), mag 1 (linear), wrap 5 / 5 / 5 (clamp to border), border 0. Without a
    // name the slot keeps its dummy (system_texture))
    if (!desc.banc_main.empty() && !scene.systex_handles.count("gsys_user2")) {
        std::string ftxb, why;
        if (!hr::height_map_name(*assets.romfs, desc.banc_main.substr(desc.banc_main.rfind('/') + 1), ftxb, why))
            return std::fprintf(stderr, "scene %s: the height map: %s\n", name.c_str(), why.c_str()), 1;
        if (ftxb.empty())
            std::printf("scene %s: height map (gsys_user2) off: %s\n", name.c_str(), why.c_str());
        else {
            const hr::TextureCache::Entry& e = textures.acquire(dev, renderer.pool(), assets, ftxb);   // (held for the scene, never released)
            if (e.id < 0) return std::fprintf(stderr, "scene %s: the height map %s: %s\n", name.c_str(), ftxb.c_str(), e.why.c_str()), 1;
            VkSamplerCreateInfo ci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
            ci.magFilter = ci.minFilter = VK_FILTER_LINEAR, ci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
            ci.addressModeU = ci.addressModeV = ci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
            ci.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
            ci.minLod = 0, ci.maxLod = 16;
            const int sid = renderer.pool().add_sampler(ci);
            if (sid < 0) return std::fprintf(stderr, "scene %s: the height map: no sampler\n", name.c_str()), 1;
            scene.systex_handles["gsys_user2"] = hr::Pool::handle(e.id, (uint32_t)sid);
            std::printf("scene %s: height map (gsys_user2): %s, %s\n", name.c_str(), ftxb.c_str(), e.desc.c_str());
        }
    }
    // (the height map's words, env 0x390 / 0x3a0 (scene_env_height_map_params_b 0x8048f4e0, every frame from
    // scene_env_procedural_update), for every draw that binds the environment; the volume fog's +0x1d0 / +0x1e0 copy them)
    if (!desc.banc_main.empty()) {
        std::string hwhy;
        if (!hr::volume_fog_height_map(*assets.romfs, desc.banc_main.substr(desc.banc_main.rfind('/') + 1), desc.s.fog_height_map_layer, scene.fog_height_map, hwhy))
            std::printf("scene %s: the height map's words: %s\n", name.c_str(), hwhy.c_str());
    }
    // (SSAO: the ModelSceneShadowParam's SSAO struct; the renderer runs the game's chain when it is on)
    scene.ssao = desc.ssao;
    scene.ss.on = desc.ss_shadow;
    if (desc.ssao.on)
        std::printf("scene %s: SSAO: radius %g, max %g, bias %g, detect %g, density %g, %u pairs, far %g, blur %u\n", name.c_str(), desc.ssao.radius,
                    desc.ssao.max_radius, desc.ssao.bias, desc.ssao.detect_intensity, desc.ssao.density, desc.ssao.sample_pairs, desc.ssao.ao_far,
                    desc.ssao.blur_num);
    else
        std::printf("scene %s: SSAO off: %s\n", name.c_str(), desc.ssao_why.c_str());
    std::map<std::string, std::unique_ptr<hr::GpuModel>> models;
    std::vector<hr::Instance> inst;
    std::map<std::string, uint32_t> counts;
    const auto t0 = clk::now();
    {
        uint32_t far = 0, bak = 0;
        for (const zoo::Placed& p : desc.placed) far += p.static_shadow_actor, bak += p.bakeable;
        std::printf("scene %s: %u placed with GameActorInfo IsFarActor / IsForceEnableStaticDepthShadow, %u Bakeable\n", name.c_str(), far, bak);
    }
    std::set<std::string> offset_mismatch;
    std::map<std::string, uint32_t> offset_modes;
    for (const zoo::Placed& p : desc.placed) {
        auto& m = models[p.model];
        if (!m) {
            m = std::make_unique<hr::GpuModel>();
            m->flat_normals = flat_normals, m->no_xlu = no_xlu, m->skip_shapes = skip_shapes, m->textures = &textures;
            // (the prepass's, the cascades'. The prepass is drawn with or without the sun's shadow: the colour pass tests
            // against its depth (model.cpp, render_job_record); the depthshadow draws only with it)
            m->depth_slots = {hr::SLOT_ZPREPASS, hr::SLOT_DEPTHSHADOW};
            hr::LoadStats ls;
            if (!m->load(dev, renderer.pool(), renderer.programs(), assets, p.model, slot, ls, error))
                return std::fprintf(stderr, "zoo: %s: %s\n", p.model.c_str(), error.c_str()), 1;
            std::printf("scene %s: %s: %u of %u shapes drawn, textures %u (%u missing)%s\n", name.c_str(), item_name(p.model).c_str(), ls.draws, ls.shapes,
                        ls.textures, ls.textures_missing, skipped_text(ls).c_str());
            for (const std::string& n : ls.notes)
                if (n.find(": program ") != std::string::npos || n.find("texture ") == 0 || n.find("(--skip-shape)") != std::string::npos)
                    std::printf("    note: %s\n", n.c_str());
        }
        hr::Instance in;
        in.model = m.get();
        std::memcpy(in.world, p.world, sizeof in.world);
        // (out of the cascades while the static depth shadow is on (renderer.cpp's depth pass): the IsFarActor /
        // IsForceEnableStaticDepthShadow actors (C by the code: f_805134c0 0x80514960), and the banc's Bakeable actors
        // (I: by the Kokiri capture's cascades; the code that reads Bakeable for this is not traced))
        in.static_cascade_skip = p.static_shadow_actor || (p.bakeable && g_bakeable_cascade_skip);
        // (the shape block's world offset: zero, the cell split or the full translation (hr/map.h world_offset_zero,
        // world_offset_split). STOPGAP(world-offset-full): the full path's selecting byte [[model+0x48]+0x70] bit 0 has no
        // traced writer, so the mode is the capture's per-actor one (sample [world_offset]). The unit flags come from the
        // actor's (banc Gyaml's) GameActorInfo row; a unit without a row gets only bits 0 and 0x800
        // (model_unit_actor_info_flags 0x80511c70 -> 0x80511ce0), none of the three)
        {
            // (the capture's mode: the instance's (h<banc Hash>), else its actor's when all its captured instances agree)
            char hkey[24];
            std::snprintf(hkey, sizeof hkey, "h%016llx", (unsigned long long)p.hash);
            auto cap = p.hash ? desc.s.world_offset.find(hkey) : desc.s.world_offset.end();
            if (cap == desc.s.world_offset.end()) cap = desc.s.world_offset.find(p.actor);
            const std::string* captured = cap == desc.s.world_offset.end() ? nullptr : &cap->second;
            const bool flag = hr::world_offset_zero(m->any_bake_cast_ao, m->any_priority_vr, p.unit_flags);
            const std::string mode = flag ? "zero" : captured && *captured == "full" ? "full" : "cell";
            if (!flag && !captured && desc.sample) offset_modes["cell (no captured mode: the full path not known)"]++;
            if (captured && *captured != mode) offset_mismatch.insert(p.actor + ": the capture's " + *captured + ", the code's " + mode);
            const float T[3] = {p.world[3], p.world[7], p.world[11]};
            if (mode != "zero") hr::world_offset_split(mode == "full", T, in.world_offset);
            offset_modes[mode]++;
        }
        in.shape_seed = p.shape_seed;
        in.unit_flags = p.unit_flags | 0x801u;
        in.lod_display = p.lod_display, in.lod_half_diag = p.lod_half_diag, in.lod_half_diag_set = p.lod_half_diag_set;
        in.lod_start_coef = p.lod_start_coef, in.lod_max_level_scale = p.lod_max_level_scale;
        // (the main view's per-instance cull, for a pre-actor placement: an instance record of its type's instanced model
        // (pre-actor.md step 4). Its world sphere from the model's sphere through the placement's 3x4 and scale (the
        // record's +0x30 rows, Placed::rows, and +0x60 scale; STOPGAP(preactor-info-scale): the ActorInfo scale info+0xb0..+0xb8 taken as 1,
        // and the rows are srt_matrix's, the slot 3x4's rounding not reproduced). Its draw bit: set iff (slot+0x98 & 0x800f83) == 0x800
        // (actor_preactor_render_update 0x83b0b914..0x83b0b958, 0x83b0bb88): bit 11 is set with bit 13 (the placement is
        // eligible), and STOPGAP(preactor-slot-state) has bits 0, 1, 7, 8, 9, 10 and 23 clear and no Reference link, so it is
        // set. A plain placement (an actor's own model) is not culled per instance)
        if (p.preactor) {
            in.view_cull = hr::instance_world_sphere(m->sphere, p.rows, p.scale, in.sphere);
            // (an instanced type's model: the template's matrix buffer (STOPGAP(preactor-single-instanced)))
            in.template_matrices = !p.preactor_single;
            const uint32_t slot98 = 0x2000 | 0x800 | 0x1000;   // (bits 13, 11 and 12: eligible and displayed)
            in.draw_bit = (slot98 & 0x800f83) == 0x800;
        }
        inst.push_back(in);
        counts[p.actor]++;
    }
    for (const auto& [a, n] : counts) std::printf("scene %s: %u x %s\n", name.c_str(), n, a.c_str());
    for (const auto& [k, n] : offset_modes) std::printf("scene %s: world offset: %u %s\n", name.c_str(), n, k.c_str());
    for (const std::string& x : offset_mismatch) std::printf("scene %s: world offset: %s\n", name.c_str(), x.c_str());
    // (the terrain: the map's TerrainArc scenes, tiles chosen for the scene's eye; one more instance at the identity)
    hr::GpuModel terrain;
    if (g_terrain && !desc.terrain.empty()) {
        std::vector<hr::TerrainScene> ts;
        for (const zoo::TerrainRef& r : desc.terrain) {
            // (--scene-only also picks terrain scenes, by the scene's name)
            if (!g_scene_only.empty() &&
                std::none_of(g_scene_only.begin(), g_scene_only.end(), [&](const std::string& o) { return r.scene.rfind(o, 0) == 0; }))
                continue;
            hr::TerrainScene t;
            t.scene = r.scene, t.pack = r.pack;
            std::copy(r.offset, r.offset + 3, t.offset);
            ts.push_back(t);
            std::printf("scene %s: terrain %s from %s%s at (%.3f, %.3f, %.3f)\n", name.c_str(), r.scene.c_str(), r.from.c_str(),
                        r.pack.empty() ? "" : (" (" + r.pack + ")").c_str(), r.offset[0], r.offset[1], r.offset[2]);
        }
        hr::TerrainOptions to;
        to.bake_variants = hr::terrain_bake_variants(desc.terrain_bake_category);
        if (!scene.eye(to.eye)) std::printf("scene %s: terrain: the scene has no eye; tiles chosen for the origin\n", name.c_str());
        to.depth_passes = true;   // (the prepass with or without the sun's shadow, as for the models)
        // (the main view's visibility test with the sample's view record; its projection has no offset (no skew terms))
        if (hr::SceneInputs::ViewRecord vr; scene.main_view(vr)) {
            const float no_offset[2] = {0, 0};
            to.frustum_test = true, to.frustum = hr::terrain_frustum(vr.view, vr.fovy, vr.aspect, vr.near, vr.far, no_offset);
        }
        if (g_env_cube) {   // (the env cube faces' terrain tests: near 0.1, far [G+0xf00] = 1000 (mirror_draw_30), no box pre-test)
            float ce[3], fv[12], fp[16];
            scene.cube_eye(ce);
            const float no_offset[2] = {0, 0};
            for (int f = 0; f < 6; f++) {
                hr::camera_matrices(hr::cube_face_camera(f, ce, 0.1f, 1000.0f), 1.0f, fv, fp);
                to.cube[f] = hr::terrain_frustum(fv, 1.5707964f, 1.0f, 0.1f, 1000.0f, no_offset), to.cube[f].box_test = false;
            }
            to.cube_test = true;
        }
        hr::TerrainStats ts_st;
        if (!hr::load_terrain(dev, renderer.pool(), renderer.programs(), assets, ts, to, terrain, ts_st, error))
            return std::fprintf(stderr, "zoo: terrain: %s\n", error.c_str()), 1;
        for (const std::string& n : ts_st.notes) std::printf("    terrain: %s\n", n.c_str());
        std::printf("scene %s: terrain: %u scenes, %u tiles (%u LOD 0, %u on the 16 grid; %u outside the frustum), %u tile textures\n", name.c_str(), ts_st.scenes,
                    ts_st.tiles, ts_st.lod0, ts_st.grid16, ts_st.culled, ts_st.textures);
        hr::Instance in;
        in.model = &terrain;
        in.static_cascade_skip = g_bakeable_cascade_skip;   // (the terrain is not in the game's Kokiri cascades either)
        inst.push_back(in);
    }
    // (the foliage: the banc's placement files through the game's draw list and Foliage programs (foliage.h). STOPGAP(foliage-blocks): the
    // blocks not derived yet from the sample's capture (load_captured_foliage))
    hr::Foliage foliage;
    if (g_foliage && !desc.banc_main.empty()) {
        if (!dev.caps.mesh) std::printf("scene %s: foliage: not drawn (the device has no mesh stage)\n", name.c_str());
        else {
            hr::FoliageOptions fo;
            std::vector<std::string> notes;
            if (desc.sample && !desc.s.run.empty()) {
                std::string why;
                if (!zoo::load_captured_foliage("work/oot/runs/" + desc.s.run, fo.ctx, fo.shoot_leaf, fo.shoot_branch, fo.moss_params, fo.forest_params, notes, why))
                    notes.push_back("no captured blocks: " + why);
                zoo::load_captured_foliage_leaf("work/oot/runs/" + desc.s.run, fo.node_pool, fo.leaf_a280, fo.leaf_4000, fo.flower_6000, notes);
            } else notes.push_back("no capture for the blocks not derived (not a sample): zeros");
            if (!foliage.load(dev, renderer.pool(), renderer.programs(), assets, desc.banc_main, fo, notes, error))
                return std::fprintf(stderr, "zoo: foliage: %s\n", error.c_str()), 1;
            for (const std::string& n : notes) std::printf("    foliage: %s\n", n.c_str());
            std::printf("scene %s: foliage: %zu kinds\n", name.c_str(), foliage.kinds.size());
            if (!foliage.empty()) renderer.set_foliage(&foliage);
        }
    }
    // (the base map's baked lighting: per kept actor its c4 words by the banc's Hash, the records in gsys_user2)
    hr::Bake bake;
    scene.bake_words.clear(), scene.bake_records.clear();
    if (g_bake && !desc.base.empty()) {
        hr::Bake::Stream st;
        st.base = desc.base, st.texture_lod = desc.bake_texture_lod, st.have_ref = desc.bake_ref_have;
        st.min[0] = desc.world_aabb_min[0], st.min[1] = desc.world_aabb_min[2], st.max[0] = desc.world_aabb_max[0], st.max[1] = desc.world_aabb_max[2];
        st.ref[0] = desc.bake_ref[0], st.ref[1] = desc.bake_ref[2];
        // (STOPGAP(bake-ref-player): a description without a sample has no player position; the camera's eye stands in)
        if (float eye[3]; !st.have_ref && scene.eye(eye)) st.have_ref = true, st.ref[0] = eye[0], st.ref[1] = eye[2];
        if (!bake.load(dev, renderer.pool(), assets, st, error)) return std::fprintf(stderr, "zoo: bake: %s\n", error.c_str()), 1;
        for (const std::string& n : bake.notes) std::printf("    bake: %s\n", n.c_str());
        uint32_t bound = 0, reset = 0;
        for (size_t i = 0; i < desc.placed.size(); i++) {
            uint32_t w84 = 0, w88 = 0;
            if (desc.placed[i].hash && bake.words(desc.placed[i].hash, w84, w88)) {
                scene.bake_words[(uint32_t)i] = {w84, w88}, bound++;
                std::printf("scene %s: %s baked (c4 +0x84 %08x, +0x88 %08x)\n", name.c_str(), desc.placed[i].actor.c_str(), w84, w88);
            } else if (!desc.placed[i].preactor) {
                // (a model unit with no bound entry: shape_bake_words_reset 0x83b0dc10's (0, 0x02000000, 0x02000000, 0).
                // A pre-actor instance's record is not written on a miss (f_83b0ea10; I: zeros for a fresh record))
                scene.bake_words[(uint32_t)i] = {0x02000000u, 0x02000000u}, reset++;
            }
        }
        std::printf("scene %s: bake: %u placements bound, %u with the reset words\n", name.c_str(), bound, reset);
        scene.bake_records = bake.records;
    }
    // (the map's light probes: the pointer table in gsys_user5 and 879's ProbeReference)
    hr::Probes probes;
    std::memset(scene.probe_table, 0, sizeof scene.probe_table);
    if (g_probes && !desc.base.empty()) {
        float eye[3];
        const bool has_eye = scene.eye(eye);
        if (!probes.load(dev, renderer.pool(), assets, desc.base, has_eye ? eye : nullptr, error))
            return std::fprintf(stderr, "zoo: probes: %s\n", error.c_str()), 1;
        for (const std::string& n : probes.notes) std::printf("    probes: %s\n", n.c_str());
        std::memcpy(scene.probe_table, probes.table, sizeof probes.table);
    }
    const double load_ms = ms_since(t0);
    hr::FrameStats fs;
    hr::Presented shot[2];
    hr::Tonemap tm;
    tm = tonemap_of(scene);
    std::vector<hr::DrawRecord> recs;
    bool ok = true;
    const auto t1 = clk::now();
    std::vector<uint8_t> ties[2], tiec[2];   // (per frame the tie mark's counts and colour ties, when it ran (--tie-mark))
    renderer.set_tie_mark(g_tie_mark);
    for (int f = 0; f < 2 && ok; f++) {
        if (g_trace && f == 1 && !renderer.trace_begin(outdir)) return std::printf("scene %s: FAIL the trace: %s/trace.tsv not written\n", name.c_str(), outdir.c_str()), 1;
        ok = renderer.render(inst, scene, fs, error, dump && f == 1 ? &recs : nullptr) && renderer.present(tm, shot[f], error);
        if (f == 1) renderer.trace_end();
        if (ok && renderer.tie_mark_ran()) ties[f] = renderer.tie_mark(), tiec[f] = renderer.tie_colour();
    }
    renderer.set_tie_mark(false);
    const double render_ms = ms_since(t1);
    for (const std::string& l : renderer.indirect_report()) std::printf("scene %s: indirect %s\n", name.c_str(), l.c_str());
    if (!foliage.empty()) {   // (the heads as the last frame's draw list left them)
        std::vector<std::pair<std::string, std::vector<uint32_t>>> heads;
        foliage.heads(heads);
        for (const auto& [n, w] : heads) {
            if (std::all_of(w.begin(), w.end(), [](uint32_t v) { return v == 0; })) continue;
            std::string t;
            for (uint32_t v : w) t += " " + std::to_string(v);
            std::printf("scene %s: foliage head %s:%s\n", name.c_str(), n.c_str(), t.c_str());
        }
        std::printf("scene %s: foliage: %u mesh draws, %u task steps in the last frame\n", name.c_str(), fs.foliage_draws, fs.foliage_tasks);
        if (const char* path = std::getenv("ZOO_FOLIAGE_DUMP")) {   // (a debugging aid: the fixed buffer as the last frame left it)
            if (FILE* f = std::fopen(path, "wb")) std::fwrite(foliage.fixed.map, 1, foliage.fixed.size, f), std::fclose(f);
            for (const auto& k : foliage.kinds)
                std::printf("scene %s: foliage dump %s: %s list %#x header %#x task headers %#x %#x %#x %#x pools %#x %#x %#x %#x\n", name.c_str(), path,
                            k->name.c_str(), foliage.list_at[k->type], foliage.header_at[k->type], k->task_header[0], k->task_header[1], k->task_header[2],
                            k->task_header[3], k->task_pool[0], k->task_pool[1], k->task_pool[2], k->task_pool[3]);
            for (const auto& b : foliage.bufs) std::printf("scene %s: foliage dump buffer %s at %#x (%#x bytes)\n", name.c_str(), b.name.c_str(), b.off, b.bytes);
        }
    }
    renderer.set_foliage(nullptr);
    {
        std::string why;
        if (scene.volume_fog_on && !renderer.fog_ready(why)) std::printf("scene %s: volume fog not run: %s\n", name.c_str(), why.c_str());
        else if (ok && renderer.fog_ran())
            std::printf("scene %s: volume fog: froxel chain (879, 881, 882, 889), water depth and pre-pass pair cleared, composite run\n", name.c_str());
        if (ok && renderer.sun_clear_ran()) std::printf("scene %s: sun occlusion clear (pass_sun_occlusion_clear, 82a3a0b9) run\n", name.c_str());
    }
    if (g_smaa && ok) std::printf("scene %s: SMAA edge list %u entries, weight pass %u groups\n", name.c_str(), renderer.smaa_edges(), renderer.smaa_groups());
    models.clear();
    terrain.unload();
    foliage.unload();
    bake.unload();
    probes.unload();
    scene.bake_words.clear(), scene.bake_records.clear();
    std::memset(scene.probe_table, 0, sizeof scene.probe_table);
    if (!ok) return std::printf("scene %s: FAIL render: %s\n", name.c_str(), error.c_str()), 1;
    if (renderer.sky_ran()) {
        const float* r = renderer.sky_record();
        std::printf("zoo: sky: LUT baked, sky_analyze's SH: L0 (%.9g, %.9g, %.9g) L1y (%.9g, %.9g, %.9g) L1z (%.9g, %.9g, %.9g) L1x (%.9g, %.9g, %.9g)\n", r[0], r[1],
                    r[2], r[4], r[5], r[6], r[8], r[9], r[10], r[12], r[13], r[14]);
    } else {
        std::string why;
        std::printf("zoo: sky: not run (%s)\n", !renderer.sky_ready(why) ? why.c_str() : "the scene has no sky");
    }
    if (std::string why; !renderer.probe_ready(why)) std::printf("zoo: probe light: not loaded (%s)\n", why.c_str());
    else std::printf("zoo: probe light: light_probe_interpolator over %u points\n", renderer.probe_points());
    if (renderer.cube_ran()) {
        const float* r = renderer.cube_record();
        const uint32_t* n = renderer.cube_face_draws();
        std::printf("zoo: env cube: six faces (draws %u %u %u %u %u %u), mips, copy, analyze: gsys_user1 +0x80 (%.9g, %.9g, %.9g) lum %.9g\n", n[0], n[1],
                    n[2], n[3], n[4], n[5], r[0], r[1], r[2], r[3]);
        const uint32_t *k = renderer.cube_face_kept(), *c = renderer.cube_face_culled();
        std::printf("zoo: env cube: cull, instances kept / culled per face: %u/%u %u/%u %u/%u %u/%u %u/%u %u/%u\n", k[0], c[0], k[1], c[1], k[2], c[2],
                    k[3], c[3], k[4], c[4], k[5], c[5]);
        const uint32_t* v = renderer.cube_face_vfx();
        std::printf("zoo: env cube: vfx draws per face: %u %u %u %u %u %u\n", v[0], v[1], v[2], v[3], v[4], v[5]);
    } else {
        std::string why;
        std::printf("zoo: env cube: not run (%s)\n", !renderer.cube_ready(why) ? why.c_str() : "the scene gives none");
    }
    const std::vector<uint8_t>& frame = shot[1].rgba;
    std::vector<uint8_t> view = frame;
    for (size_t i = 3; i < view.size(); i += 4) view[i] = 255;
    zoo::png_write(outdir + "/scene_" + name + ".png", target.width, target.height, view);
    if (dump) write_draw_dump(outdir + "/scene_" + name + "_draws.txt", recs);
    if (g_dump_depth)
        if (FILE* f = std::fopen((outdir + "/scene_" + name + "_depth.f32").c_str(), "wb")) {
            std::fwrite(shot[1].depth.data(), 4, shot[1].depth.size(), f);
            std::fclose(f);
        }
    if (g_dump_bloom) {
        std::filesystem::create_directories(outdir + "/bloom");
        static const char* const kPost[9] = {"scene", "mask", "level1", "level2", "level3", "level4", "smaa_edges", "smaa_weights", "smaa_out"};
        for (int k = 0; k < (g_smaa ? 9 : 6); k++)
            if (!write_post(renderer, k, outdir + "/bloom/" + kPost[k] + ".bin", error)) return std::printf("scene %s: FAIL %s\n", name.c_str(), error.c_str()), 1;
        if (renderer.cube_ran())   // (the env cube: the probe and raw cubes, HSTEX1 with 8 mips x 6 layers, layer-major)
            for (int which = 0; which < 2; which++) {
                hr::PostImage im;
                const std::string path = outdir + (which ? "/bloom/cube_raw.bin" : "/bloom/cube_probe.bin");
                if (!renderer.read_cube(which, im, error)) return std::fprintf(stderr, "zoo: %s\n", error.c_str()), 1;
                std::vector<uint8_t> h(96, 0);
                std::memcpy(h.data(), "HSTEX1", 6);
                const uint32_t w[14] = {(uint32_t)im.format, 0, (uint32_t)VK_IMAGE_TYPE_2D, im.width, im.height, 1, 8, 6, 0, 0, 4, 1, 0, 0};
                std::memcpy(h.data() + 8, w, sizeof w);
                const uint64_t lv[2] = {96, im.bytes.size()};
                std::memcpy(h.data() + 80, lv, sizeof lv);
                FILE* f = std::fopen(path.c_str(), "wb");
                if (!f || std::fwrite(h.data(), 1, h.size(), f) != h.size() || std::fwrite(im.bytes.data(), 1, im.bytes.size(), f) != im.bytes.size())
                    return std::fprintf(stderr, "zoo: %s: not written\n", path.c_str()), 1;
                std::fclose(f);
            }
        if (renderer.sky_ran() && !write_post(renderer, 9, outdir + "/bloom/sky_lut.bin", error))   // (the sky's in-scatter LUT, pass_sky_lut)
            return std::printf("scene %s: FAIL %s\n", name.c_str(), error.c_str()), 1;
        if (renderer.water_ran()) {   // (pass_closest_surface's targets: closest_surface_depth, closest_front_info / _depth, addition, merge)
            static const char* const kWater[5] = {"water_surface_depth", "water_front_info", "water_front_depth", "water_addition", "water_merge"};
            for (int k = 0; k < 5; k++)
                if (!write_post(renderer, 300 + k, outdir + "/bloom/" + kWater[k] + ".bin", error)) return std::printf("scene %s: FAIL %s\n", name.c_str(), error.c_str()), 1;
        }
        if (!write_post(renderer, 12, outdir + "/bloom/half_colour.bin", error))   // (gsys_color_buffer, the half-size colour copy)
            return std::printf("scene %s: FAIL %s\n", name.c_str(), error.c_str()), 1;
        if (renderer.fog_ran()) {   // (the fog pre-pass pair (DrawPass 3's vfx target), BeforeWater / AfterWater)
            std::printf("zoo: vfx drawn %u\n", renderer.vfx_drawn());
            for (int k = 0; k < 2; k++)
                if (!write_post(renderer, 10 + k, outdir + "/bloom/" + (k ? "fog_pre_after" : "fog_pre_before") + ".bin", error)) return std::printf("scene %s: FAIL %s\n", name.c_str(), error.c_str()), 1;
        }
        if (renderer.fog_ran()) {   // (the volume fog's volumes: set A, set B, the light probe, HalfInfo)
            static const char* const kFog[11] = {"fog_add_a", "fog_mul_a", "fog_shadow_a", "fog_add_b", "fog_mul_b", "fog_shadow_b",
                                                 "fog_probe", "fog_probe_raw", "fog_half_raw", "fog_half", "fog_noise"};
            for (int k = 0; k < 11; k++)
                if (!write_post(renderer, 200 + k, outdir + "/bloom/" + kFog[k] + ".bin", error)) return std::printf("scene %s: FAIL %s\n", name.c_str(), error.c_str()), 1;
        }
        if (renderer.cell_noise_ran() && !write_post(renderer, 211, outdir + "/bloom/cell_noise.bin", error))   // (noise generator 1, 64^3 R8)
            return std::printf("scene %s: FAIL %s\n", name.c_str(), error.c_str()), 1;
        if (scene.shadows)   // (the sun's shadow mask (RGBA8) and the linear depth (R32F))
            for (int k = 0; k < 2; k++)
                if (!write_post(renderer, 100 + k, outdir + "/bloom/" + (k ? "nld" : "shadow_mask") + ".bin", error))
                    return std::printf("scene %s: FAIL %s\n", name.c_str(), error.c_str()), 1;
        if (renderer.static_ran() && !write_post(renderer, 102, outdir + "/bloom/static_coarse.bin", error))   // (the static map, D32F)
            return std::printf("scene %s: FAIL %s\n", name.c_str(), error.c_str()), 1;
        if (scene.shadows)   // (the cascades, D16, one file a layer)
            for (int k = 0; k < hr::SunShadow::kCascades; k++)
                if (!write_post(renderer, 103 + k, outdir + "/bloom/cascade" + std::to_string(k) + ".bin", error))
                    return std::printf("scene %s: FAIL %s\n", name.c_str(), error.c_str()), 1;
    }
    std::string verdict;
    const std::string gpath = goldens + "/scene_" + name + ".png";
    std::vector<uint8_t> golden;
    uint32_t gw = 0, gh = 0;
    // (the checks are exact: the two frames, and the frame against the golden, must match in every byte. What made
    // them vary run to run is ordered by ZOO-ONLY passes: the foliage lists' atomic
    // appends sorted (list_sort.comp), the analyses' float atomic adds summed in subgroup order (slot_sum.comp))
    if (!ties[1].empty()) {   // (--tie-mark: where the foliage lists' order decides the pixel; not part of the checks)
        size_t n1 = 0, n2 = 0, nt = 0;
        for (size_t i = 0; i < ties[1].size(); i++) n1 += ties[1][i] >= 1, n2 += ties[1][i] >= 2, nt += tiec[1][i] != 0;
        std::printf("scene %s: foliage tie mark: %zu tie pixels (%.3f%% of the frame), %zu pixels with >= 2 passing foliage fragments, %zu with >= 1; "
                    "the frames' marks %s\n",
                    name.c_str(), nt, 100.0 * nt / ((double)target.width * target.height), n2, n1, ties[0] == ties[1] && tiec[0] == tiec[1] ? "agree" : "DIFFER");
        // (<out>/scene_NAME_ties.png: the tie pixels white, the other pixels with >= 2 passing fragments grey, with one dark grey)
        std::vector<uint8_t> vis(ties[1].size() * 4, 255);
        for (size_t i = 0; i < ties[1].size(); i++) vis[i * 4] = vis[i * 4 + 1] = vis[i * 4 + 2] = tiec[1][i] ? 255 : ties[1][i] >= 2 ? 128 : ties[1][i] ? 48 : 0;
        zoo::png_write(outdir + "/scene_" + name + "_ties.png", target.width, target.height, vis);
    }
    // (x against y: the pixels that differ in any byte; the first one)
    auto same = [&](const char* what, const std::vector<uint8_t>& x, const std::vector<uint8_t>& y) {
        if (x.size() != y.size()) return std::printf("scene %s: %s: sizes differ\n", name.c_str(), what), false;
        size_t over = 0, one = 0, first = SIZE_MAX;
        int worst = 0;
        for (size_t i = 0, p = 0; i < x.size(); i += 4, p++) {
            int m = 0;
            for (int c = 0; c < 4; c++) m = std::max(m, std::abs((int)x[i + c] - (int)y[i + c]));
            if (!m) continue;
            over++, one += m == 1, worst = std::max(worst, m);
            if (first == SIZE_MAX) first = p;
        }
        std::printf("scene %s: %s: %zu pixels differ", name.c_str(), what, over);
        if (over) std::printf(" (%zu by one level; worst %d levels; first at x %zu y %zu)", one, worst, first % target.width, first / target.width);
        std::printf("\n");
        return over == 0;
    };
    if (!same("the two frames", frame, shot[0].rgba)) {
        // (the first frame too, to see where they differ)
        std::vector<uint8_t> first = shot[0].rgba;
        for (size_t i = 3; i < first.size(); i += 4) first[i] = 255;
        zoo::png_write(outdir + "/scene_" + name + "_frame0.png", target.width, target.height, first);
        verdict = "FAIL (the two frames differ; _frame0.png written)";
    }
    else if (!std::filesystem::exists(gpath)) verdict = zoo::png_write(gpath, target.width, target.height, frame) ? "RECORDED" : "FAIL (golden not written)";
    else if (!zoo::png_read(gpath, gw, gh, golden) || gw != target.width || gh != target.height || !same("the golden", golden, frame)) {
        zoo::png_write(goldens + "/scene_" + name + ".new.png", target.width, target.height, frame);
        verdict = "FAIL (differs from the golden; .new.png written)";
    } else verdict = "ok";
    std::printf("scene %s: %016llx %s | %zu instances, %zu models, load %.0f ms, render+present x2 %.0f ms | draws %u (%u translucent, %u water), vs %llu, fs %llu, "
                "coverage %.1f%% | arena %.1f MB (%.1f MB shared)\n",
                name.c_str(), (unsigned long long)fnv(frame), verdict.c_str(), inst.size(), counts.size(), load_ms, render_ms, fs.draws, fs.translucent, fs.water,
                (unsigned long long)fs.vs_invocations, (unsigned long long)fs.fs_invocations,
                100.0 * shot[1].covered_pixels / ((double)target.width * target.height), fs.arena_bytes / 1048576.0, fs.arena_shared / 1048576.0);
    if (fs.view_tested)
        std::printf("scene %s: the main view's per-instance cull: %u instances tested, %u culled by the draw or view bit, %u by the near, side-plane or occluder test\n",
                    name.c_str(), fs.view_tested, fs.view_flag, fs.view_culled);
    if (fs.lod_ruled)
        std::printf("scene %s: the instance LOD: %u instances given a LOD, %u of them above LOD 0; %u meshlet draws above LOD 0\n", name.c_str(), fs.lod_ruled, fs.lod_above0, fs.meshlet_lod_above0);
    for (const auto& [model, t] : renderer.lod_tables())
        std::printf("scene %s: the LOD table of %s: T+0 %.9g, T+8 %.9g\n", name.c_str(), model.c_str(), t.first, t.second);
    if (const std::vector<uint8_t>& w = renderer.ss_shadow_words(); w.size() == 0xb0) {
        float f[44];
        uint32_t u[44];
        std::memcpy(f, w.data(), sizeof f), std::memcpy(u, w.data(), sizeof u);
        std::printf("scene %s: the screen-space shadow: context", name.c_str());
        for (int i = 0; i < 17; i++) i == 12 ? std::printf(" u%u", u[i]) : std::printf(" %.9g", f[i]);
        std::printf("; size u%u u%u", u[32], u[33]);
        for (int i = 34; i < 41; i++) std::printf(" %.9g", f[i]);
        std::printf("\n");
    }
    return verdict == "ok" || verdict == "RECORDED" ? 0 : 1;
}

int main(int argc, char** argv) {
    std::string romfs = "work/dump/romfs", store = "work/oot/game/prepared/tex", goldens = "work/zoo/goldens", outdir = "work/zoo/out",
                cache = "work/zoo/cache";
    bool validate = false, standin = false;
    float sun = -1, sun_dir[3] = {};
    bool have_sun_dir = false, flat_normals = false, do_sweep = false, sweep_png = false;
    size_t sweep_limit = SIZE_MAX;
    double sweep_seconds = 1e30;
    std::string sweep_filter, sweep_after;
    bool no_xlu = false;
    std::vector<std::string> skip_shapes;
    std::string sheet_name;
    std::vector<std::string> sheet_filters;
    size_t sheet_every = 1;
    float sheet_zoom = 1.0f;
    uint32_t sheet_cols = 6, sheet_rows = 6;
    bool all_sheets = false;
    std::string scene_name;
    size_t scene_limit = SIZE_MAX;
    bool dump_draws = false, palette_given = false, captured_env = false;
    std::string captured_systex, captured_shape, captured_material, captured_storage;
    std::string isolate;   // (--isolate FILE: verify.py inputs --isolate's words, over the traced frame's (needs --trace))
    std::string drawset;   // (--drawset FILE: verify.py drawset's game draws per trace pass, the traced frame's draw set (needs --trace))
    std::vector<std::string> vfx_dumps;   // (--vfx-dump <Effect file name>: the Vfx3 loader's view of it, no GPU)
    // (--vfx-blocks FILE, scene mode: the DrawPass 3 single-particle emitters' per-draw blocks (vfx.h
    // vfx_single_particle_blocks) of the esets the cull keeps, as hex, then exit before the GPU; --vfx-time T their emitter
    // time (default 1144.35: the HF capture's, for the block check work/handover/tools/vfx_blocks_cmp.py))
    std::string vfx_blocks;
    // (STOPGAP(vfx-time): every scene's emitter time is the HF capture's; the game's is the calc job's accumulated step
    // since the eset's creation (vfx.md "Recipe: CPU emission"), the creation frame per scene not traced)
    float vfx_time = 1144.35f;
    // (the default scene: Kokiri Forest at noon, a sun from the side (KokiriForest_Child's WorldParam, the captured
    // one). The Sage Room's own inputs (a sun straight down, no ambient) leave vertical faces black; the
    // self-test against its capture runs whatever these are)
    std::string palette_name = "KokiriForest_Noon", world_name = "KokiriForest_Child";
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
        else if (a == "--cache") cache = val();
        else if (a == "--no-cache") cache.clear();
        else if (a == "--flat-normals") flat_normals = true;
        else if (a == "--standin") standin = true, g_bloom = false;
        else if (a == "--no-bloom") g_bloom = false;
        else if (a == "--dump-bloom") g_dump_bloom = true;
        else if (a == "--trace") g_trace = true;
        else if (a == "--no-env-cube") g_env_cube = false;
        else if (a == "--no-bake") g_bake = false;
        else if (a == "--no-probes") g_probes = false;
        else if (a == "--no-dof") g_dof = false;
        else if (a == "--no-smaa") g_smaa = false;
        else if (a == "--no-shadows") g_shadows = false;
        else if (a == "--no-static-shadow") g_static_shadow = false;
        else if (a == "--static-shadow") g_static_shadow = true;
        else if (a == "--bakeable-cascades") g_bakeable_cascade_skip = false;
        else if (a == "--no-projection-shadow") g_proj_shadow = false;
        else if (a == "--no-volume-fog") g_volume_fog = false;
        else if (a == "--no-terrain") g_terrain = false;
        else if (a == "--no-foliage") g_foliage = false;
        else if (a == "--tie-mark") g_tie_mark = true;
        else if (a == "--dump-depth") g_dump_depth = true;
        else if (a == "--sun") sun = (float)std::atof(val().c_str());
        else if (a == "--sun-dir") {
            if (std::sscanf(val().c_str(), "%f,%f,%f", &sun_dir[0], &sun_dir[1], &sun_dir[2]) != 3) return usage();
            have_sun_dir = true;
        }
        else if (a == "--slot") slot = std::atoi(val().c_str());
        else if (a == "--sweep") {
            do_sweep = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                const std::string n = val();
                sweep_limit = n == "all" ? SIZE_MAX : (size_t)std::atoll(n.c_str());
            }
        }
        else if (a == "--sweep-filter") do_sweep = true, sweep_filter = val();
        else if (a == "--sweep-limit") do_sweep = true, sweep_limit = (size_t)std::atoll(val().c_str());
        else if (a == "--sweep-after") do_sweep = true, sweep_after = val();
        else if (a == "--no-xlu") no_xlu = true;
        else if (a == "--skip-shape") skip_shapes.push_back(val());
        else if (a == "--palette") palette_name = val(), palette_given = true;
        else if (a == "--world") world_name = val(), palette_given = true;
        else if (a == "--seconds") sweep_seconds = std::atof(val().c_str());
        else if (a == "--png") sweep_png = true;
        else if (a == "--sheet") sheet_name = val();
        else if (a == "--sheet-filter") sheet_filters.push_back(val());
        else if (a == "--sheet-every") sheet_every = (size_t)std::max(1ll, std::atoll(val().c_str()));
        else if (a == "--sheet-zoom") sheet_zoom = (float)std::atof(val().c_str());
        else if (a == "--sheet-grid") {
            if (std::sscanf(val().c_str(), "%ux%u", &sheet_cols, &sheet_rows) != 2 || !sheet_cols || !sheet_rows) return usage();
        }
        else if (a == "--sheets") all_sheets = true;
        else if (a == "--scene") scene_name = val();
        else if (a == "--scene-limit") scene_limit = (size_t)std::atoll(val().c_str());
        else if (a == "--scene-only") g_scene_only.push_back(val());
        else if (a == "--dump-draws") dump_draws = true;
        else if (a == "--vfx-dump") vfx_dumps.push_back(val());
        else if (a == "--vfx-blocks") vfx_blocks = val();
        else if (a == "--vfx-time") vfx_time = std::strtof(val().c_str(), nullptr);
        else if (a == "--captured-env") captured_env = true;
        else if (a == "--captured-systex") captured_systex = val();
        else if (a == "--captured-shape") captured_shape = val();
        else if (a == "--captured-material") captured_material = val();
        else if (a == "--captured-storage") captured_storage = val();
        else if (a == "--isolate") isolate = val();
        else if (a == "--drawset") drawset = val();
        else if (a.rfind("--", 0) == 0) return usage();
        else items.push_back(a);
    }
    if (items.empty()) items.assign(std::begin(kItems), std::end(kItems));

    const auto t_all = clk::now();
    std::string error;
    auto t0 = clk::now();
    hr::Assets assets;
    assets.cache_dir = cache;
    hr::set_translation_cache(cache.empty() ? std::string() : cache + "/spirv");
    if (!assets.open(romfs, store, error)) return std::fprintf(stderr, "zoo: %s\n", error.c_str()), 1;
    if (!vfx_dumps.empty()) {
        for (const std::string& n : vfx_dumps) {
            hr::VfxFile f;
            if (!f.load(*assets.romfs, n, error)) return std::fprintf(stderr, "zoo: %s\n", error.c_str()), 1;
            hr::vfx_dump(f, stdout);
        }
        return 0;
    }
    const double open_ms = ms_since(t0);
    t0 = clk::now();
    hr::Device dev;
    if (!dev.create({validate}, error)) return std::fprintf(stderr, "zoo: %s\n", error.c_str()), 1;
    hr::Renderer renderer;
    hr::TargetDesc target;
    const bool sheets = all_sheets || !sheet_name.empty();
    if (sheets) target.width = 1280, target.height = 720;   // (the sheets' cells, shown 1:1)
    zoo::SceneDesc desc;
    struct SortedVfx {
        int pass;   // (0 DrawPass 5, 1 DrawPass 3: drawn in that order; 2 the env cube's DrawPass 5 twins)
        float key;
        int tie, made, order;
        hr::VfxDraw d;
    };
    std::vector<SortedVfx> vfx_draws;
    if (!scene_name.empty()) {
        // (the description: games/oot/zoo/<name>.toml or a sample, games/oot/zoo/samples/<name>.toml)
        const std::string path = zoo::scene_path(scene_name);
        if (path.empty()) return std::fprintf(stderr, "zoo: no scene %s (games/oot/zoo/ or games/oot/zoo/samples/)\n", scene_name.c_str()), 1;
        if (!zoo::load_scene(*assets.romfs, path, desc, error)) return std::fprintf(stderr, "zoo: %s\n", error.c_str()), 1;
        target.width = 1920, target.height = 1080;   // (the capture's render size, camera m2)
        if (desc.sample && desc.s.render_size[0]) target.width = desc.s.render_size[0], target.height = desc.s.render_size[1];
        // (the shadow mask's format and swizzle from the env set's ShadowPrePassParam (hr::ShadowPrePassParam); a map
        // without an env set keeps the aglshpp constructor's 0s: RG8, (G, 1, 1, R))
        {
            hr::ShadowPrePassParam spp;
            std::string why;
            if (!desc.proj_shadow_b.env_set.empty() && !hr::load_shadow_prepass_param(*assets.romfs, desc.proj_shadow_b.env_set, spp, why))
                return std::fprintf(stderr, "zoo: shadow pre-pass: %s\n", why.c_str()), 1;
            target.shadow_prepass_full = spp.full() ? 1 : 0;
            target.use_static_depth_shadow = spp.use_static_depth_shadow ? 1 : 0;
            std::printf("zoo: shadow pre-pass: env set '%s' -> %s: static depth shadow %d, decal AO %d, depth2normal %d, pre-comb SSAO %d: mask %s\n",
                        desc.proj_shadow_b.env_set.c_str(), spp.file.empty() ? "(none: the constructor's)" : spp.file.c_str(), spp.use_static_depth_shadow,
                        spp.use_decal_ao, spp.use_depth2_normal, spp.use_pre_comb_ssao, spp.full() ? "RGBA8 (G, A, B, R)" : "RG8 (G, 1, 1, R)");
        }
        // (the map's world (its GameBancParam WorldMgrName) and the palette it shows at the description's clock: SageRoom's
        // for zoo_static, as captured. STOPGAP(world-param-default): a chain without WorldMgrName (the boss stages) takes
        // WorldParam <base>; the game's default name g_84c9e618 is not read)
        if (!palette_given && !desc.base.empty()) {
            world_name = desc.world_param.empty() ? desc.base : desc.world_param;
            hr::Palette world;
            std::string how;
            if (!world.load_world_param(*assets.romfs, world_name, error) || !hr::world_palette(*assets.romfs, world, desc.hour, desc.minute, palette_name, how, error))
                return std::fprintf(stderr, "zoo: %s\n", error.c_str()), 1;
            std::printf("zoo: scene %s (%s): map %s, bancs Banc/%s_{Static,Dynamic}; palette %s from %s\n", desc.name.c_str(), path.c_str(),
                        desc.base.c_str(), desc.banc_main.c_str(), palette_name.c_str(), how.c_str());
        }
        std::printf("zoo: scene %s: %zu placed (%u Static, %u Dynamic, the rest the description's), %u kept actors without a model, %u absent by their Presence flag; "
                    "actor kinds whose model came from the actor pack's ModelInfo %u, by file name %u\n",
                    desc.name.c_str(), desc.placed.size(), desc.from_static, desc.from_dynamic, desc.without_model, desc.absent, desc.by_model_info,
                    desc.by_file_name);
        if (desc.preactor_rule)
            std::printf("zoo: scene %s: pre-actor placements: %u displayed, %u not gathered (point 0 beyond LoadRadius + UnloadRadiusOffset), "
                        "%u with a real actor (the presence judge; not gated), %u hidden by the precomputed culling (%zu active boxes), %u hidden (beyond DisplayRadius)\n",
                        desc.name.c_str(), desc.preactor_shown, desc.preactor_not_gathered, desc.preactor_real_actor, desc.preactor_pcc_hidden,
                        desc.pcc_boxes.size(), desc.preactor_hidden);
        // (the effect locators and their fog pre-pass emitters (DrawPass 3 / 5 / 22). The actor
        // creates every eset of its file (I: the ELink users of the HF fog actors (tools/dump/elink.py) call each eset of the
        // file under one "Always" container); the eset cull (vfx_eset_in_view, the gsys callback f_82bf1020) with the
        // sample's camera)
        hr::VfxCullView cv;
        if (desc.s.have_camera) {
            std::memcpy(cv.view, desc.s.view, sizeof cv.view);
            cv.near = desc.s.near, cv.far = desc.s.far, cv.aspect = desc.s.aspect;
            cv.tan_half_fovy = std::tan(desc.s.fovy_deg * 3.14159265f / 360.0f);
        }
        std::FILE* bf = vfx_blocks.empty() ? nullptr : std::fopen(vfx_blocks.c_str(), "w");
        if (!vfx_blocks.empty() && !bf) return std::fprintf(stderr, "zoo: cannot write %s\n", vfx_blocks.c_str()), 1;
        // (STOPGAP(vfx-wind): c14 +0x1c0 = [sys+0xea0] (vfx_particle_stream_write reads it through f_812ac530), set only by
        // f_832c4c40 at 0x832c7234 from the world manager's wind object ([[[g_84c9e898]]+0x578] vfunc +0x100 direction
        // x vfunc +0xf8 speed; the wind state is not modelled): the sample's [vfx] wind, else the unseeded HF capture's
        // (bits c09a7c11, 0, c02254cd, 0), the same in every HF emitter draw)
        float c14_1c0[4] = {};
        if (desc.s.have_vfx_wind) std::memcpy(c14_1c0, desc.s.vfx_wind, 12);
        else {
            const uint32_t w[4] = {0xc09a7c11u, 0, 0xc02254cdu, 0};
            std::memcpy(c14_1c0, w, sizeof w);
        }
        // (the esets the ELink users create (elink_container_create 0x80460e50, type 7 Asset): the banc's EftLoc_* actors as before (every eset of
        // their file), plus the Camera user's FieldEnvEffect / CloudSet trees (Effect/static) and the actor users
        // (Land_HrlField_ZoraRiverFar_A_01's Always). Each source names its esets (empty: all) and the eset matrix
        // M = B L (elink_asset_matrix_update 0x8013b4f0, L = Rz Ry Rx S, translation B3x3 pos + B_t; Matrix 4: identity
        // rotation, B's translation, scale 1)
        // (the asset params a call sets: Alpha (eset +0x32c, c14 +0x17c) and ShaderParam0..7 (the cloud draws' FS block
        // NnVfx3CustomShaderConstantBuffer2 +0x00..+0x1c; have_sp: set))
        struct VfxSource {
            zoo::Placed p;
            std::vector<std::string> only;
            float alpha = 1;
            bool have_sp = false;
            float sp[8] = {};
        };
        std::vector<VfxSource> vsrc;
        // (the ELink2 file's curves (vfx_elink_curve) at the clock: the global properties 時間 = the description's clock in
        // hours (noon when none), 曇りの遷移率 (the cloud rate) and 雨の遷移率 (the rain rate) 0, clear weather as
        // STOPGAP(vfx-camera-area) takes it)
        std::vector<uint8_t> belnk;
        const float tod = desc.hour < 0 ? 12.0f : (float)desc.hour + (float)desc.minute / 60.0f;
        auto curve = [&](uint32_t index, float x) {
            if (belnk.empty() && !assets.romfs->read("ELink2/elink2.Product.110.belnk.zs", belnk, &error))
                return std::fprintf(stderr, "zoo: %s\n", error.c_str()), std::exit(1), 0.0f;
            float y = 0;
            std::string cw;
            if (!hr::vfx_elink_curve(belnk, index, x, y, cw)) return std::fprintf(stderr, "zoo: ELink curve: %s\n", cw.c_str()), std::exit(1), 0.0f;
            return y;
        };
        // (the bancs' EftLoc_* actors: their users' Alpha (tools/dump/elink.py: a direct value; the others set none))
        for (const zoo::Placed& p : desc.effects) vsrc.push_back({p, {}, p.actor == "EftLoc_HrlField_Desert_00" ? 0.5f : 1.0f});
        auto add_eset = [&](const char* file, const char* eset, const float B[12], int mtx, const float pos[3], float rot_y) -> VfxSource& {
            VfxSource v;
            v.p.actor = file, v.only = {eset};
            float base[12];
            std::memcpy(base, B, sizeof base);
            if (mtx == 4)
                for (int r = 0; r < 3; r++)
                    for (int c = 0; c < 3; c++) base[4 * r + c] = r == c ? 1.0f : 0.0f;
            const float cy = std::cos(rot_y), sy = std::sin(rot_y);
            const float L[9] = {cy, 0, sy, 0, 1, 0, -sy, 0, cy};
            for (int r = 0; r < 3; r++) {
                for (int c = 0; c < 3; c++) v.p.world[4 * r + c] = base[4 * r] * L[c] + base[4 * r + 1] * L[3 + c] + base[4 * r + 2] * L[6 + c];
                v.p.world[4 * r + 3] = base[4 * r] * pos[0] + base[4 * r + 1] * pos[1] + base[4 * r + 2] * pos[2] + base[4 * r + 3];
            }
            vsrc.push_back(v);
            return vsrc.back();
        };
        {
            // (the Camera user, B = the camera's world matrix. The area values (環境エフェクトの種類 / 雲環境の種類) are
            // I, from the captures' draws (STOPGAP(vfx-camera-area): their writers are not traced): HyruleField / HyruleField,
            // KokiriForest / Kokiri, KakarikoVillage / FixedSun*; clear weather, dry land (rate -1), 天候 "Bluesky" (I))
            const std::string& bm = desc.banc_main;
            const float* B = desc.s.inv_view;
            const float z0[3] = {0, 0, 0};
            if (desc.s.have_camera && bm.rfind("HyruleField/", 0) == 0) {
                // (calls 343..372 (vfx-sim.md "Curve params", the HF path's table): Env_Fog_02 Alpha c63 (時間),
                // Env_Dust_Outside_01 Alpha 0.425 (a direct value); EmissionRate is no single-particle emitter's)
                for (const char* e : {"Env_Fog_00", "Env_Fog_01", "Env_Fog_02", "Env_Grass_00", "Env_Dust_Outside_Hyrle_00", "Env_Dust_Outside_01"}) {
                    VfxSource& v = add_eset("static", e, B, 0, z0, 0);
                    if (!std::strcmp(e, "Env_Fog_02")) v.alpha = curve(63, tod);
                    if (!std::strcmp(e, "Env_Dust_Outside_01")) v.alpha = 0.425f;
                }
                // (calls 334 / 335, the clouds: RotationY c44 / c56 (時間, radians; sincosf, math_sincosf 0x857513e0 in
                // elink_asset_matrix_update, the C library's: C by the seeded HF capture's eset matrices at 12:00), Alpha
                // c55 (雨の遷移率), ShaderParam0..7 = c45, c46, 0 (unset: the default), c47, c48, c49, c50 (曇りの遷移率), c59)
                const float c0[3] = {0, -500, 0}, c1[3] = {0, -50, 0};
                const float sp[8] = {curve(45, tod), curve(46, tod), 0, curve(47, tod), curve(48, tod), curve(49, tod), curve(50, 0), curve(59, tod)};
                for (int k = 0; k < 2; k++) {
                    VfxSource& v = k == 0 ? add_eset("static", "Env_CloudSetSky_00", B, 4, c0, curve(44, tod)) : add_eset("static", "Env_Basic_Cloud_Final_00", B, 4, c1, curve(56, tod));
                    v.alpha = curve(55, 0), v.have_sp = true;
                    std::memcpy(v.sp, sp, sizeof sp);
                }
            } else if (desc.s.have_camera && bm.rfind("KokiriForest/", 0) == 0) {
                const float d[3] = {0, 0, -3.5f}, fz[3] = {0, 0, -5};
                add_eset("static", "Env_Dust_Outside_Hyrle_00", B, 0, d, 0), add_eset("static", "Env_Dust_Outside_01", B, 0, z0, 0);
                add_eset("static", "Env_Fog_Kokiri_00", B, 0, fz, 0), add_eset("static", "Env_KokiriForest_Insect_OutdoorOnly", B, 0, z0, 0);
                add_eset("static", "Env_CloudSetSky_01", B, 0, z0, 0);
            } else if (desc.s.have_camera && bm.rfind("KakarikoVillage/", 0) == 0) {
                add_eset("static", "Env_Dust_Outside_Hyrle_00", B, 0, z0, 0), add_eset("static", "Env_Dust_Outside_01", B, 0, z0, 0);
            }
            // (actor users: Land_HrlField_ZoraRiverFar_A_01's Always -> Env_Hyrule_Fog_ZoraRiver_00 at (90, 67, -10), Ry -80
            // degrees, one per placed model)
            const float zr[3] = {90, 67, -10};
            for (const zoo::Placed& p : desc.placed)
                if (p.actor == "Land_HrlField_ZoraRiverFar_A_01") add_eset("Land_HrlField_ZoraRiverFar_A_01", "Env_Hyrule_Fog_ZoraRiver_00", p.world, 0, zr, -1.3962634f);
        }
        // (a seeded capture's Vfx3 seeds (determinism.c): a RandomType 1 module takes the eset's seed, MurmurHash3 of
        // "<eset>"; RandomType 0 its own, of "<eset>/<emitter>")
        auto vfx_module_seed = [&](const hr::VfxEset& es, const hr::VfxEmitter& e) {
            return hr::vfx_random_type(e) == 1 ? hr::vfx_name_seed(es.name, desc.s.seed) : hr::vfx_name_seed(es.name + "/" + e.name, desc.s.seed);
        };
        // (the emitter time (s11 BasicChannels/Time; c14 +0x16c = t - 1): in a seeded capture under input.fixed_step 60
        // (the calc step 1.0, vfx-sim.md "Inputs a code-only run needs"), present - c + 1, c the present of the eset's
        // last creation at or before the dumped present, or of its last emitter creation after that when the creation
        // spans two presents (C by the HF seeded capture, present 1500: +0x16c = 1071 for the esets created at 429, 1124
        // for 376, 1080 for 420; I for the spanning case, its one instance: 1149 for Env_HyruleField_Desert_Fog_00,
        // created at 350 with its last emitter at 351, all its emitters alike; the code that starts the eset's clock is
        // not read); else STOPGAP(vfx-time)'s)
        auto vfx_eset_time = [&](const std::string& eset) {
            const auto it = desc.s.eset_created.find(eset);
            if (!desc.s.have_seed || !desc.s.present || it == desc.s.eset_created.end()) return vfx_time;
            int c = -1;
            for (int v : it->second)
                if (v <= desc.s.present) c = std::max(c, v);
            if (c < 0) return vfx_time;
            int next = desc.s.present + 1;   // (the next creation of the eset bounds its emitters')
            for (int v : it->second)
                if (v > c) next = std::min(next, v);
            if (const auto em = desc.s.emitter_created.find(eset); em != desc.s.emitter_created.end())
                for (int v : em->second)
                    if (v >= c && v < next) c = std::max(c, v);
            return (float)(desc.s.present - c + 1);
        };
        for (const VfxSource& src : vsrc) {
            const zoo::Placed& p = src.p;
            hr::VfxFile f;
            std::string why;
            if (!f.load(*assets.romfs, p.actor, why)) {
                std::printf("zoo: vfx %s: %s\n", p.actor.c_str(), why.c_str());
                continue;
            }
            int n = 0, dp[3] = {}, closed = 0;
            for (const hr::VfxEset& es : f.esets)
                for (const hr::VfxEmitter& e : es.emitters) {
                    n++;
                    for (const hr::VfxRenderer& r : e.renderers)
                        if (r.draw_pass == 3 || r.draw_pass == 5 || r.draw_pass == 22) {
                            dp[r.draw_pass == 3 ? 0 : r.draw_pass == 5 ? 1 : 2]++;
                            const uint32_t ms = vfx_module_seed(es, e);
                            closed += hr::vfx_single_particle(e, desc.s.have_seed ? &ms : nullptr).ok;
                        }
                }
            std::printf("zoo: vfx %s at (%g, %g, %g): %zu esets, %d emitters; DrawPass 3: %d, 5: %d, 22: %d (%d single-particle)\n", p.actor.c_str(),
                        p.world[3], p.world[7], p.world[11], f.esets.size(), n, dp[0], dp[1], dp[2], closed);
            for (const hr::VfxEset& es : f.esets) {
                if (!src.only.empty() && std::find(src.only.begin(), src.only.end(), es.name) == src.only.end()) continue;
                int d3 = 0, d5 = 0;
                for (const hr::VfxEmitter& e : es.emitters)
                    for (const hr::VfxRenderer& r : e.renderers) d3 += r.draw_pass == 3, d5 += r.draw_pass == 5;
                if ((!d3 && !d5) || !desc.s.have_camera) continue;
                std::string cw;
                const bool in = hr::vfx_eset_in_view(es, p.world, cv, &cw);
                const hr::VfxChannel* so = es.find("EmitterSetRenderSettings/SortingOffset");
                // (vfx_gsys_eset_cull 0x82bf1020 returns "draw" before any test for the view methods 4, 5, 16 and 25
                // (0x82bf1034..0x82bf1044): the pair's method 5 list takes every eset with DrawPass 5 emitters; the method 3
                // list is tested)
                std::printf("zoo: vfx   eset %s: %d DrawPass 3 / %d DrawPass 5 emitters, %s (%s)%s; SortingOffset %g%s\n", es.name.c_str(), d3, d5,
                            in ? "drawn" : "culled", cw.c_str(), !in && d5 ? ", its DrawPass 5 drawn (method 5: no cull)" : "",
                            so ? so->f[0] : 0.0f, so ? (so->constant ? "" : " (not constant)") : " (absent)");
                if (!in && !d5) continue;
                // (the draw list's key, f_8027ce80 (0x8027cf04..0x8027cf30): dot(eset +0xa0 .xyz, c13 +0x60..+0x68) + c13 +0x6c
                // + [eset +0x50] (EmitterSetRenderSettings/SortingOffset, bound by vfx_eset_init 0x8126fe64) + eset +0x28,
                // then min(key, 0); f_8027ce10 sorts the list ascending (std::sort, f_812afcc0) and vfx_draw_method draws it.
                // eset +0xa0 is the eset matrix's fourth row (I: 0, 0, 0 for the zoo's affine matrices; a translation there
                // would order the HF capture's esets otherwise); c13 +0x6c is 0 (the view's row 3, column 2); eset +0x28:
                // writer not traced, 0)
                const float key = std::min(so ? so->f[0] : 0.0f, 0.0f);
                int order = 0;
                for (const hr::VfxEmitter& e : es.emitters) {
                    // (DrawPass 5 then DrawPass 3 into the pair (pass_fog_water 0x8028b110 draws vfx method 5 (the HF
                    // capture's rt 42) before method 3 (rt 44)); the --vfx-blocks dump has both)
                    for (const int want : {5, 3}) {
                        if (want == 3 && !in) continue;
                        bool is3 = false;
                        const hr::VfxRenderer* rd3 = nullptr;
                        for (const hr::VfxRenderer& r : e.renderers)
                            if (r.draw_pass == want) is3 = true, rd3 = &r;
                        if (!is3) continue;
                        hr::VfxDrawBlocks b;
                        std::string bw;
                        const uint32_t ms = vfx_module_seed(es, e);
                        if (!hr::vfx_single_particle_blocks(e, hr::vfx_single_particle(e, desc.s.have_seed ? &ms : nullptr), p.world, vfx_eset_time(es.name),
                                                            c14_1c0, b, bw, src.alpha)) {
                            if (bf) std::fprintf(bf, "skip %s/%s/%s %s\n", p.actor.c_str(), es.name.c_str(), e.name.c_str(), bw.c_str());
                            continue;
                        }
                        if (rd3) {   // (also with --vfx-blocks: the draws are built and checked, then dropped; nothing is submitted)
                            hr::VfxDraw d;
                            d.name = p.actor + "/" + es.name + "/" + e.name;
                            int vi = -1;
                            for (const auto& [vn, vv] : rd3->variations)
                                if (vn == "_0") vi = f.draw_variation(vv);
                            std::string sw;
                            const std::vector<hr::StageBinary> st = vi >= 0 ? f.draw_stages((uint32_t)vi, sw) : std::vector<hr::StageBinary>{};
                            for (const hr::StageBinary& x : st) {
                                if (x.nvn_stage == 0) d.vs_control.assign(x.control, x.control + x.control_size), d.vs_code.assign(x.code, x.code + x.code_size);
                                if (x.nvn_stage == 1) d.fs_control.assign(x.control, x.control + x.control_size), d.fs_code.assign(x.code, x.code + x.code_size);
                            }
                            if (const char* dir = std::getenv("ZOO_DUMP_STAGES"); dir && bf)   // (the dry run's stages, for stagetool)
                                for (int k = 0; k < 2; k++) {
                                    const std::vector<uint8_t>& c = k ? d.fs_control : d.vs_control;
                                    const std::vector<uint8_t>& x = k ? d.fs_code : d.vs_code;
                                    std::string fn = d.name;
                                    for (char& ch : fn) if (ch == '/') ch = '.';
                                    if (std::FILE* o = std::fopen((std::string(dir) + "/" + fn + (k ? ".fs" : ".vs") + ".bin").c_str(), "wb"))
                                        std::fwrite(c.data(), 1, std::min<size_t>(c.size(), 0xd8), o), std::fwrite(x.data(), 1, x.size(), o), std::fclose(o);
                                }
                            if (d.vs_code.empty() || d.fs_code.empty()) {
                                std::printf("zoo: vfx %s: no draw stages (%s)\n", d.name.c_str(), sw.c_str());
                                continue;
                            }
                            d.vs_in = f.draw_reflection((uint32_t)vi, 0, 0), d.vs_smp = f.draw_reflection((uint32_t)vi, 0, 2);
                            d.vs_cb = f.draw_reflection((uint32_t)vi, 0, 3), d.vs_ss = f.draw_reflection((uint32_t)vi, 0, 4);
                            d.fs_smp = f.draw_reflection((uint32_t)vi, 4, 2), d.fs_cb = f.draw_reflection((uint32_t)vi, 4, 3);
                            if (std::getenv("ZOO_VFX_REFL")) {   // (debug: the draw's reflected names and slots)
                                std::printf("zoo: vfx refl %s", d.name.c_str());
                                for (const auto* v : {&d.vs_in, &d.vs_smp, &d.vs_cb, &d.vs_ss, &d.fs_smp, &d.fs_cb}) {
                                    std::printf(" |");
                                    for (const auto& [n, L] : *v) std::printf(" %s=%d", n.c_str(), L);
                                }
                                std::printf("\n");
                            }
                            d.c14 = b.c14, d.instance = b.instance, d.records = b.records, d.live = b.live;
                            d.u7.assign((const uint8_t*)hr::kVfxU7Stopgap, (const uint8_t*)hr::kVfxU7Stopgap + sizeof hr::kVfxU7Stopgap);
                            // (NnVfx3CustomShaderConstantBuffer2 (u16, 0x40): ShaderParam0..7 at +0x00..+0x1c; STOPGAP(vfx-u16):
                            // +0x20..+0x3c the capture's (0, 0, 0, 1, 0, 0, 0, 0) in every cloud draw, their writer not read)
                            if (src.have_sp) {
                                const float rest[8] = {0, 0, 0, 1, 0, 0, 0, 0};
                                d.u16.resize(0x40);
                                std::memcpy(d.u16.data(), src.sp, 0x20), std::memcpy(d.u16.data() + 0x20, rest, 0x20);
                            }
                            for (size_t ti = 0; ti < rd3->textures.size(); ti++) {
                                hr::VfxDraw::Tex t;
                                t.sampler = rd3->textures[ti].first;
                                const auto it = f.textures.find(rd3->textures[ti].second);
                                if (it == f.textures.end()) continue;
                                t.stored = it->second;
                                if (ti < rd3->sampler.size())
                                    for (int k = 0; k < 3; k++) t.wrap[k] = rd3->sampler[ti][k] >= 0 ? rd3->sampler[ti][k] : 1;
                                if (ti < rd3->sampler.size()) t.filter = rd3->sampler[ti][3] >= 0 ? rd3->sampler[ti][3] : 0;
                                d.textures.push_back(t);
                            }
                            if (!rd3->mesh.empty()) {
                                hr::VfxMesh m;
                                std::string mw;
                                if (!f.mesh(rd3->mesh, m, mw)) {
                                    std::printf("zoo: vfx %s: %s\n", d.name.c_str(), mw.c_str());
                                    continue;
                                }
                                d.indices = m.indices, d.vertices = m.vertices;
                                // (the ranges the draw reads: every index below the vertex count, every stream whole
                                // vertices of 1..4 finite floats; ZOO_VFX_MESH: the ranges logged (with --vfx-blocks a check
                                // that submits nothing))
                                uint32_t mx = 0;
                                for (uint32_t ix : m.indices) mx = std::max(mx, ix);
                                if (std::getenv("ZOO_VFX_MESH")) {
                                    std::printf("zoo: vfx mesh %s: %zu indices (max %u), %u vertices, streams", d.name.c_str(), m.indices.size(), mx, (unsigned)m.vertices);
                                    for (const auto& [sn, sv] : m.streams) {
                                        float lo = 0, hi = 0;
                                        size_t bad = 0;
                                        for (size_t q = 0; q < sv.size(); q++) {
                                            if (!std::isfinite(sv[q])) bad++;
                                            else lo = q ? std::min(lo, sv[q]) : sv[q], hi = q ? std::max(hi, sv[q]) : sv[q];
                                        }
                                        std::printf(" %s:%zu (%g..%g, %zu not finite)", sn.c_str(), sv.size(), lo, hi, bad);
                                    }
                                    std::printf(" | the VS reads");
                                    for (const auto& [n, L] : d.vs_in) std::printf(" %s=%d%s", n.c_str(), L, m.streams.count(n) ? "" : " (no stream: the zero binding)");
                                    std::printf("\n");
                                }
                                if (!m.indices.empty() && mx >= m.vertices) {
                                    std::printf("zoo: vfx %s: index %u outside the mesh's %u vertices\n", d.name.c_str(), mx, (unsigned)m.vertices);
                                    continue;
                                }
                                d.streams = m.streams;
                                bool ok = d.streams["NnVfx3VertexAttrPosition0"].size() == 3ull * m.vertices;
                                for (const auto& [sn, sv] : d.streams) ok = ok && m.vertices && sv.size() % m.vertices == 0;
                                if (!ok) {
                                    std::printf("zoo: vfx %s: mesh streams not whole vertices (or no float3 position)\n", d.name.c_str());
                                    continue;
                                }
                            }
                            d.blend_type = rd3->blend_type, d.surface = rd3->surface, d.ztest = rd3->ztest, d.zfunc = rd3->zfunc, d.zwrite = rd3->zwrite;
                            d.blend_enabled = rd3->blend_enabled;
                            // (STOPGAP(vfx-tie): equal keys keep the game's list order, which is the order the esets entered
                            // the system's group lists (a0+0x20, ranges a0+0x38; their creation is not modelled): the HF
                            // capture's rt 44 order of the esets)
                            static const char* const kTie[] = {"Env_Hyrule_Fog_HyruleCastle_00", "Env_HyruleField_Desert_Fog_00", "Env_Hyrule_Fog_ZoraArea_SubPrt_00",
                                                               "Env_Hyrule_Fog_HyruleCastle_SubPrt_00", "Env_Hyrule_Fog_KokiriEntrance_00"};
                            int tie = 100;
                            for (int k = 0; k < 5; k++)
                                if (es.name == kTie[k]) tie = k;
                            // (a DrawPass 5 draw's env cube twin: the renderer's variation "_1" (scene_listener_draw's
                            // draw_method_dispatch passes variation 1; the HF capture's face 1 draws are each a DrawPass 5
                            // emitter's "_1" stages, and an emitter without one (Env_Hyrule_Fog_HyruleCastle_00's) draws
                            // none). Same blocks, textures and mesh)
                            if (want == 5) {
                                int ci = -1;
                                for (const auto& [vn, vv] : rd3->variations)
                                    if (vn == "_1") ci = f.draw_variation(vv);
                                std::string cw;
                                const std::vector<hr::StageBinary> cst = ci >= 0 ? f.draw_stages((uint32_t)ci, cw) : std::vector<hr::StageBinary>{};
                                hr::VfxDraw dc = d;
                                dc.vs_code.clear(), dc.fs_code.clear();
                                for (const hr::StageBinary& x : cst) {
                                    if (x.nvn_stage == 0) dc.vs_control.assign(x.control, x.control + x.control_size), dc.vs_code.assign(x.code, x.code + x.code_size);
                                    if (x.nvn_stage == 1) dc.fs_control.assign(x.control, x.control + x.control_size), dc.fs_code.assign(x.code, x.code + x.code_size);
                                }
                                if (!dc.vs_code.empty() && !dc.fs_code.empty()) {
                                    dc.vs_in = f.draw_reflection((uint32_t)ci, 0, 0), dc.vs_smp = f.draw_reflection((uint32_t)ci, 0, 2);
                                    dc.vs_cb = f.draw_reflection((uint32_t)ci, 0, 3), dc.vs_ss = f.draw_reflection((uint32_t)ci, 0, 4);
                                    dc.fs_smp = f.draw_reflection((uint32_t)ci, 4, 2), dc.fs_cb = f.draw_reflection((uint32_t)ci, 4, 3);
                                    dc.cube = true, dc.name += " (cube)";
                                    vfx_draws.push_back({2, key, tie, (int)vfx_draws.size(), order++, std::move(dc)});
                                }
                            }
                            vfx_draws.push_back({want == 5 ? 0 : 1, key, tie, (int)vfx_draws.size(), order++, std::move(d)});
                        }
                        if (!bf) continue;
                        auto hex = [&](const char* tag, const std::vector<uint8_t>& v, size_t n) {
                            std::fprintf(bf, " %s ", tag);
                            for (size_t i = 0; i < n && i < v.size(); i++) std::fprintf(bf, "%02x", v[i]);
                        };
                        std::fprintf(bf, "emitter %s/%s/%s", p.actor.c_str(), es.name.c_str(), e.name.c_str());
                        hex("c14", b.c14, b.c14.size()), hex("inst", b.instance, b.instance.size()), hex("rec0", b.records, e.stride);
                        std::fprintf(bf, "\n");
                    }
                }
            }
        }
        if (bf) {
            std::fclose(bf);
            std::printf("zoo: vfx blocks written to %s\n", vfx_blocks.c_str());
            return 0;
        }
    }
    if (!renderer.create(dev, target, error)) return std::fprintf(stderr, "zoo: %s\n", error.c_str()), 1;
    if (!renderer.load_post(assets, error)) return std::fprintf(stderr, "zoo: %s\n", error.c_str()), 1;
    if (!vfx_draws.empty() && !std::getenv("ZOO_NO_VFX")) {   // (ZOO_NO_VFX: an A/B test without the DrawPass 3 draw)
        // (the draw order: ascending key, then the stopgap tie order, then the eset's list order and the emitters' array
        // order (vfx_draw 0x81270d60 draws an eset's emitters by a0+0xf0[i]))
        std::stable_sort(vfx_draws.begin(), vfx_draws.end(), [](const SortedVfx& a, const SortedVfx& b) {
            if (a.pass != b.pass) return a.pass < b.pass;
            if (a.key != b.key) return a.key < b.key;
            if (a.tie != b.tie) return a.tie < b.tie;
            return a.made < b.made;
        });
        std::vector<hr::VfxDraw> ds;
        for (SortedVfx& v : vfx_draws) std::printf("zoo: vfx draw %zu: %s (key %g)\n", ds.size(), v.d.name.c_str(), v.key), ds.push_back(std::move(v.d));
        std::string vw;
        if (!renderer.set_vfx(std::move(ds), assets, vw)) std::printf("zoo: vfx: %s\n", vw.c_str());
    }
    const double device_ms = ms_since(t0);
    std::printf("zoo: assets %.0f ms, device + renderer %.0f ms (%s%s), target %ux%u\n", open_ms, device_ms, dev.props.deviceName,
                validate ? ", validation on" : "", target.width, target.height);
    std::filesystem::create_directories(goldens);
    std::filesystem::create_directories(outdir);
    std::vector<std::vector<uint8_t>> shown;
    uint8_t bg[3] = {0, 0, 0};
    bool have_bg = false;

    // (the scene values from the environment palette (palette_scene), after the self-test of the chain against the
    // Sage Room capture: a mismatch fails the run)
    {
        std::string report;
        const bool ok = hr::palette_selftest(*assets.romfs, report);
        std::printf("zoo: palette self-test (SageRoom vs its capture): %s, %s\n", ok ? "ok" : "FAIL", report.c_str());
        if (!ok) return 1;
    }
    hr::BlankScene scene;
    hr::PaletteScene scene_ps;
    hr::Palette scene_pal;   // (the scene's palette: the sky's frame fields read it)
    {
        hr::Palette pal;
        if (!pal.load(*assets.romfs, palette_name, error)) return std::fprintf(stderr, "zoo: %s\n", error.c_str()), 1;
        scene_pal = pal;
        const hr::PaletteScene ps = hr::palette_scene(pal);
        scene_ps = ps;
        scene.apply(ps);
        // (EV': a sample's captured adapted exposure (env 0x38c), a captured state input: the adaptation's history (the
        // GPU light sums' moving averages, palette-chain.md) is not run; else STOPGAP(ev-adapted)'s EV' = EV)
        if (desc.sample && !std::isnan(desc.s.exposure_value_adapted)) scene.ev_adapted = desc.s.exposure_value_adapted;
        hr::Palette world;   // (the main light's direction: the world's WorldParam)
        if (!world.load_world_param(*assets.romfs, world_name, error)) return std::fprintf(stderr, "zoo: %s\n", error.c_str()), 1;
        // (the clock: a sample's captured one, else the one the map loaded at (the zoo's fixed clock; no hour: noon, as
        // world_palette))
        const int64_t clock = desc.sample && desc.s.clock >= 0 ? desc.s.clock : desc.hour < 0 ? 43200 : desc.hour * 3600 + desc.minute * 60;
        hr::main_light_travel(world, clock, scene.sun_travel);
        scene.day_clock = (float)clock;   // (env 0x770: W+0x864, the clock in seconds)
        // (the volume fog: the palette's VolumeFog fields and the WorldParam's (scene mode only: the item sheets stay unfogged))
        scene.fog = hr::volume_fog_scene(pal, world);
        scene.volume_fog_on = g_volume_fog && !scene_name.empty() && scene.fog.enabled;
        if (!scene_name.empty()) {
            const hr::VolumeFogScene& vf = scene.fog;
            // (the run-time state: a sample's [volume_fog], else a first frame's (clock 0, frame 0, no wind, power 1))
            if (desc.s.have_fog_state) {
                hr::BlankScene::FogState& st = scene.fog_state;
                st.clock = desc.s.fog_clock, st.frame = desc.s.fog_frame, st.zpow = desc.s.fog_zpow, st.zpow_last = desc.s.fog_zpow_last;
                std::copy(desc.s.fog_wind, desc.s.fog_wind + 3, st.wind);
            }
            // (the VolumeFogArea actors of the map's bancs, their records sorted as volume_fog_update does)
            std::string fwhy;
            for (const zoo::SceneDesc::FogArea& fa : desc.fog_areas) {
                hr::VolumeFogRecord r;
                if (!hr::volume_fog_area(*assets.romfs, fa.params, fa.t, fa.r, fa.s, r, fwhy)) {
                    std::printf("zoo: volume fog area %s: left out: %s\n", fa.params.c_str(), fwhy.c_str());
                    continue;
                }
                scene.fog_areas.push_back(r);
            }
            hr::volume_fog_areas_sort(scene.fog_areas);
            std::string fmiss;
            for (const std::string& m : vf.missing) fmiss += (fmiss.empty() ? "" : ", ") + m;
            std::string areas;
            for (const hr::VolumeFogRecord& r : scene.fog_areas) areas += (areas.empty() ? "" : ", ") + r.name;
            std::printf("zoo: volume fog %s (palette %s): %g..%g m, slice power %g%s, main light x %g; clock %g, frame %u, wind (%g, %g, %g)%s; "
                        "fog1 %s, fog2 %s; %zu areas (%s); sky scatter fog %s%s%s\n",
                        scene.volume_fog_on ? "on" : vf.enabled ? "off (--no-volume-fog)" : "off (VolumeFogIsEnabled false)", palette_name.c_str(), vf.start,
                        vf.end, vf.constant_zpow ? vf.zpow : scene.fog_state.zpow, vf.constant_zpow ? " (constant)" : "", vf.main_light_scale,
                        scene.fog_state.clock, scene.fog_state.frame, scene.fog_state.wind[0], scene.fog_state.wind[1], scene.fog_state.wind[2],
                        desc.s.have_fog_state ? " (the sample's)" : " (a first frame's)", vf.global.set[0].flag[0] ? "on" : "off",
                        vf.global.set[1].flag[0] ? "on" : "off", scene.fog_areas.size(), areas.c_str(),
                        vf.scatter_fog ? "on in the palette" : "off (VolumeFogDisableScatterFog)", fmiss.empty() ? "" : "; defaulted: ", fmiss.c_str());
        }
        std::string wchain;
        for (const std::string& c : world.chain) wchain += (wchain.empty() ? "" : " <- ") + c;
        std::printf("zoo: world %s: the main light travels (%.6g, %.6g, %.6g)\n", wchain.c_str(), scene.sun_travel[0], scene.sun_travel[1],
                    scene.sun_travel[2]);
        std::string chain, missing;
        for (const std::string& c : pal.chain) chain += (chain.empty() ? "" : " <- ") + c;
        for (const std::string& m : ps.missing) missing += (missing.empty() ? "" : ", ") + m;
        std::printf("zoo: palette %s: EV %g%s, sun (%.3f, %.3f, %.3f) x %g, hemisphere sky (%.3g, %.3g, %.3g) ground (%.3g, %.3g, %.3g)%s%s\n",
                    chain.c_str(), ps.ev, ps.adaptation ? " (adapts in the game: EV' = EV here unless the sample gives it)" : "", ps.sun_color[0],
                    ps.sun_color[1], ps.sun_color[2], ps.sun_intensity, ps.sky_ambient[0], ps.sky_ambient[1], ps.sky_ambient[2],
                    ps.ground_ambient[0], ps.ground_ambient[1], ps.ground_ambient[2], missing.empty() ? "" : "; defaulted: ",
                    missing.c_str());
    }
    if (sun >= 0) scene.sun_intensity = sun;
    if (have_sun_dir) std::copy(sun_dir, sun_dir + 3, scene.sun_travel);
    {
        // (the ambient record's sky SH: sky_analyze (exposure_record_pass 0x80291ab0) runs on the GPU after the sky's LUT bake,
        // with this light block; without a sky (no SkyParam or skybin, or not a scene) the SH stays zero)
        float lb[16];
        hr::sky_light_block(scene_ps, scene.sun_travel, lb);
        std::copy(lb, lb + 16, scene.sky_in.light);
        std::printf("zoo: ambient: env 0x220/0x224 = %g/%g, 0x440 = 0x444 = 1, 0x460 = (%g, %g, %g, %g), 0x610 = %g; sky light block dir (%.4f, %.4f, "
                    "%.4f) adhoc %g att (%g, %g, %g) k %g fog (%g, %g, %g); cube mean (%.5f, %.5f, %.5f) lum %.5f (%s)\n",
                    scene.bounce[0], scene.bounce[1], scene.cube_ambient[0], scene.cube_ambient[1], scene.cube_ambient[2], scene.cube_ambient[3],
                    scene.cube_lod, lb[0], lb[1], lb[2], lb[4], lb[8], lb[9], lb[10], lb[11], lb[12], lb[13], lb[14], scene.cube_mean[0],
                    scene.cube_mean[1], scene.cube_mean[2], scene.cube_mean[3],
                    "zeros: cube_map_probe_analyze adds the env cube's on the GPU");
    }
    hr::SkyParam sky_param;
    hr::SkyLuts sky_luts;   // (the renderer reads the 3D part through scene.sky_in.volume)
    bool sky_have = false;
    if (!scene_name.empty()) {
        // (the agl sky object's files: the SkyParam the scene's EnvSetParam names (its $parent chain), and
        // the skybin the genv part list names for the EnvSetParam's Name. Read and checked here)
        const std::string& es = desc.proj_shadow_b.env_set;
        hr::SkyParam& sp = sky_param;
        hr::SkyLuts& luts = sky_luts;
        std::string why;
        if (es.empty()) std::printf("zoo: sky: no EnvSetName for the map\n");
        else if (!hr::load_sky_param(*assets.romfs, es, sp, why)) std::printf("zoo: sky: %s\n", why.c_str());
        else {
            std::printf("zoo: sky: %s -> %s: version %d flg %d, static rayleigh (%g, %g, %g) mie %g (WmGlobalParam %g), ground (%g, %g, %g, %g), radii %g/%g, "
                        "dynamic_modify_sun_color %d\n",
                        sp.envset.c_str(), sp.file.c_str(), sp.version, sp.flg, sp.static_rayleigh_scattering_coeff[0], sp.static_rayleigh_scattering_coeff[1],
                        sp.static_rayleigh_scattering_coeff[2], sp.static_mie_scattering_coeff, sp.wm_mie_scattering_coeff, sp.ground_color[0], sp.ground_color[1], sp.ground_color[2],
                        sp.ground_color[3], sp.radius_ground, sp.radius_atmosphere, (int)sp.dynamic_modify_sun_color);
            if (!hr::load_skybin(*assets.romfs, sp.name, luts, why)) std::printf("zoo: sky: skybin: %s\n", why.c_str());
            else {
                sky_have = true;
                // (each part's mean and its largest step between x neighbours over its mean step: a block-linear order read
                // wrong shows as steps far larger than the rest)
                for (int k = 0; k < 3; k++) {
                    const std::vector<uint16_t>& p = luts.part[k];
                    const auto half = [](uint16_t h) {
                        const int e = (h >> 10) & 31, m = h & 1023;
                        const float v = e == 0 ? std::ldexp((float)m, -24) : e == 31 ? (m ? NAN : INFINITY) : std::ldexp((float)(m | 1024), e - 25);
                        return h & 0x8000 ? -v : v;
                    };
                    const uint32_t W = hr::SkyLuts::kW[k], rows = hr::SkyLuts::kH[k] * hr::SkyLuts::kD[k];
                    double mean[4] = {}, step = 0, big = 0;
                    for (uint32_t y = 0; y < rows; y++)
                        for (uint32_t x = 0; x < W; x++)
                            for (int c = 0; c < 4; c++) {
                                const double v = half(p[4 * ((size_t)y * W + x) + c]);
                                mean[c] += v / ((double)W * rows);
                                if (x) {
                                    const double d = std::fabs(v - half(p[4 * ((size_t)y * W + x - 1) + c]));
                                    step += d, big = std::max(big, d);
                                }
                            }
                    step /= (double)(W - 1) * rows * 4;
                    std::printf("zoo: sky: %s part %d %ux%ux%u: mean (%.5g, %.5g, %.5g, %.5g), x step mean %.3g max %.3g\n", luts.file.c_str(), k, W,
                                hr::SkyLuts::kH[k], hr::SkyLuts::kD[k], mean[0], mean[1], mean[2], mean[3], step, big);
                }
            }
        }
    }
    if (!scene_name.empty()) {
        // (the camera: a sample's own (its [camera] table: the view the game frame was taken with; a test input), else
        // STOPGAP(capture-camera): the Sage Room capture's matrices and depth scalars)
        scene.captured_camera = !desc.sample, scene.captured_env = captured_env;
        if (desc.sample) {
            const zoo::SampleDesc& S = desc.s;
            scene.sample_camera = true;
            std::copy(S.view, S.view + 12, scene.sample_m0);
            std::copy(S.view_proj, S.view_proj + 16, scene.sample_m0 + 12);
            std::copy(S.proj, S.proj + 16, scene.sample_m0 + 28);
            std::copy(S.inv_view, S.inv_view + 12, scene.sample_m0 + 44);
            for (int k = 0; k < 3; k++)
                scene.camera.eye[k] = S.eye[k], scene.camera.target[k] = S.eye[k] + S.forward[k], scene.camera.up[k] = S.up[k];
            scene.camera.fovy = S.fovy_deg * (float)M_PI / 180, scene.camera.near = S.near, scene.camera.far = S.far;
            // (the main view's camera record for the per-instance cull: the sample's view rows, near, far, fovy, aspect)
            scene.have_view_record = true;
            std::copy(S.view, S.view + 12, scene.view_record.view);
            scene.view_record.near = S.near, scene.view_record.far = S.far, scene.view_record.fovy = S.fovy, scene.view_record.aspect = S.aspect;
            scene.sample_have_look_at = S.have_look_at;
            std::copy(S.look_at, S.look_at + 3, scene.sample_look_at);
            scene.sample_shadow_focus = S.shadow_focus;
            if (S.have_clocks) std::copy(S.clocks, S.clocks + 4, scene.clocks);
            scene.player_wind = S.player_wind;
            scene.have_model_lod = S.have_model_lod, scene.lod = S.model_lod;
            if (S.have_look_at) std::copy(S.look_at, S.look_at + 3, scene.player_wind.player_position);
            // (checks against the capture: the computed sun and EV are what the zoo renders with)
            if (S.have_sun) {
                double d = 0;
                for (int k = 0; k < 3; k++) d = std::max(d, std::fabs((double)scene.sun_travel[k] - S.sun_travel[k]));
                const bool bits = std::memcmp(scene.sun_travel, S.sun_travel, 12) == 0;
                std::printf("zoo: sample %s: the sun's travel (%.9g, %.9g, %.9g) vs the capture's (%.9g, %.9g, %.9g): %s (max |difference| %.2g)\n",
                            desc.name.c_str(), scene.sun_travel[0], scene.sun_travel[1], scene.sun_travel[2], S.sun_travel[0], S.sun_travel[1],
                            S.sun_travel[2], bits ? "equal bits" : "differs", d);
            }
            if (S.exposure_value >= 0)
                std::printf("zoo: sample %s: EV %g vs the capture's %g\n", desc.name.c_str(), scene.ev, S.exposure_value);
            if (std::fabs(S.aspect - (float)target.width / (float)target.height) > 1e-4f)
                std::printf("zoo: sample %s: WARNING the capture's aspect %g is not the target's %ux%u\n", desc.name.c_str(), S.aspect, target.width, target.height);
        }
        // (the static depth shadow's gate ([env+0xfa8+0x22d] == 1 and [env+0xe35] & 0x60 == 0; writers not found, so the
        // zoo uses GameBancParam's flag: STOPGAP(static-shadow-gate)): the Model FS's sun-mask fade-out and bake fade-in distances from
        // ModelSceneEnvParam Default (Bootup pack))
        float static_end = 20;
        // (ModelSceneEnvParam: Default.bgyml, the only file of the type (shadows.md STOPGAP(shadow-env-words)))
        std::vector<uint8_t> msep_bytes;
        hr::BymlNode root;
        const char* const member = "System/GameGraphics/ModelSceneEnvParam/Default.game__gfx__ModelSceneEnvParam.bgyml";
        if (!assets.sarc_member("Pack/Bootup.Nin_Ounce_NVN2.pack.zs", member, msep_bytes, error) || !hr::byml_read(msep_bytes, root))
            return std::fprintf(stderr, "zoo: %s: %s\n", member, error.empty() ? "not a BYML file" : error.c_str()), 1;
        auto msep = [&](const char* name, float& v) -> bool {
            const hr::BymlNode* n = root.get(name);
            if (n) v = (float)n->num;
            return n != nullptr;
        };
        {
            // (env 0x3c8 / 0x3cc, scene_env_procedural_update 0x80498364..0x804983a4: max(X - SsaoDistDampWidth, 0),
            // max(X, 0.01); X = [[scene+0xcf8]+0x528]: STOPGAP(static-fade-words), the captures' 25)
            float damp = 0;
            if (!msep("SsaoDistDampWidth", damp)) return std::fprintf(stderr, "zoo: %s: no SsaoDistDampWidth\n", member), 1;
            const float x = 25;
            scene.ssao_fade[0] = std::max(x - damp, 0.0f), scene.ssao_fade[1] = std::max(x, 0.01f);
            // (env 0x3d0 / 0x3d4: GameBancParam CloudShadowFadeInStart, 1 / CloudShadowFadeInRange (0x804985c8 / 0x804985d4))
            scene.cloud_fade[0] = desc.cloud_fade_start, scene.cloud_fade[1] = 1.0f / desc.cloud_fade_range;
            // (env 0x408 / 0x40c: [scene+0xe20] bits 41 / 40, STOPGAP(scene-e20-bits): a sample's captured words)
            if (desc.sample && desc.s.have_e20_bits) scene.e20_bit41 = desc.s.e20_bits[1], scene.e20_bit40 = desc.s.e20_bits[0];
        }
        {
            // (the light set: its files (hr::read_light_set) and the palette's intensities (BlankScene::apply_lights))
            hr::LightSet ls;
            std::string why;
            const std::string& es = desc.proj_shadow_b.env_set;
            if (es.empty() || !hr::read_light_set(*assets.romfs, es, ls, why)) {
                std::printf("zoo: light set: %s\n", es.empty() ? "no EnvSetName for the map" : why.c_str());
            } else {
                const std::string list = scene.apply_lights(ls, scene_ps);
                std::printf("zoo: light set %s (%s): %s\n", es.c_str(), ls.list.c_str(), list.c_str());
            }
            // (the caustics words: ModelSceneEnvParam's fields, the palette's intensities; the clock a sample's [env_words])
            hr::BlankScene::Caustics& c = scene.caustics;
            c.intensity = scene_ps.caustics_intensity, c.refl_intensity = scene_ps.caustics_refl_intensity;
            const auto vec = [&](const char* name, float* v, int n) {
                const hr::BymlNode* node = root.get(name);
                static const char* const xyzw[4] = {"X", "Y", "Z", "W"}, *rgba[4] = {"R", "G", "B", "A"};
                if (!node) return false;
                for (int k = 0; k < n; k++) {
                    const hr::BymlNode* m = node->get(n == 4 ? rgba[k] : xyzw[k]);
                    if (m) v[k] = (float)m->num;
                }
                return true;
            };
            c.have = vec("CausticsDir", c.dir, 3) && msep("CausticsFrameCycle", c.cycle) && msep("CausticsUVScale", c.uv_scale) &&
                     vec("CausticsColor", c.color, 4) && vec("CausticsReflectionDir", c.refl_dir, 3) &&
                     msep("CausticsReflectionFrameCycle", c.refl_cycle) && msep("CausticsReflectionUVScale", c.refl_uv_scale) &&
                     desc.sample && desc.s.have_env_words;
            if (desc.sample && desc.s.have_env_words) {
                const zoo::SampleDesc& S = desc.s;
                c.clock = S.caustics_clock;
                scene.have_env_words = true;
                std::copy(S.table_2d0, S.table_2d0 + 32, scene.table_2d0);
                std::copy(S.wm_a08, S.wm_a08 + 20, scene.wm_a08);
                std::copy(S.wm_b7c, S.wm_b7c + 3, scene.wm_b7c);
                std::copy(S.wm_9e0, S.wm_9e0 + 8, scene.wm_9e0);
            }
            std::printf("zoo: caustics: %s\n", c.have ? "on (the sample's clock)" : "not written (no sample [env_words] or a missing field)");
        }
        if (desc.static_depth_shadow) {
            const hr::BymlNode* start = root.get("BakeShadowStartDist");
            const hr::BymlNode* end = root.get("StaticDepthShadowEndDist");
            if (!start || !end) return std::fprintf(stderr, "zoo: %s: no BakeShadowStartDist / StaticDepthShadowEndDist\n", member), 1;
            const float s0 = std::max((float)start->num, 0.0f), e0 = std::max((float)end->num, 1e-7f);
            scene.shadow_fade[0] = scene.shadow_fade[2] = s0, scene.shadow_fade[1] = scene.shadow_fade[3] = e0;
            static_end = (float)end->num;
            std::printf("zoo: scene %s: static depth shadow on (GameBancParam): env 0x3e0..0x3ec = %g %g %g %g (the sun mask fades out, the bake in)\n",
                        desc.name.c_str(), s0, e0, s0, e0);
        }
        if (g_shadows) {   // (the sun's shadow, computed as the game does (shadows.h); checked against the capture's matrices)
            scene.prepare_shadow((float)target.width / (float)target.height);
            // (the rendering mode m (GameBancParam RenderingMode, shadows.md "The rendering mode"): scene_rendering_mode_apply
            // 0x80ea2840 sets the gate byte +0x4e0 to 0 for m 1, 4 and 6, else 1, and [scene+0xdc8] = (m == 1) ? 0 : 1, so env
            // 0x4cc = min(palette 0x39 (1, the class default), [scene+0xdc8]). STOPGAP(rendering-mode-links): the two
            // inferred links, the env object's vfunc +0x180 returning this index and [mod+8] being [L+0x168]. No file of the
            // chain setting it: the class defaults, cascades drawn and 1)
            if (const int m = desc.rendering_mode; m >= 0) {
                scene.shadow.cascades = m != 1 && m != 4 && m != 6;
                scene.shadow.strength = std::min(scene.shadow.strength, m == 1 ? 0.0f : 1.0f);
            }
            std::printf("zoo: sun shadow: RenderingMode %d: cascades %s, env 0x4cc %g\n", desc.rendering_mode,
                        scene.shadow.cascades ? "drawn" : "not drawn (the merge takes variation 36)", scene.shadow.strength);
            // (env 0x700..0x70c and 0x430..0x43c: the file's ShadowOffset* and LocalShadowOffset* words)
            const char* const off[4] = {"ShadowOffsetLightV", "ShadowOffsetLight", "ShadowOffsetPowNL", "ShadowOffsetDepthNrmWeight"};
            const char* const loc[4] = {"LocalShadowOffsetLightV", "LocalShadowOffsetLight", "LocalShadowOffsetPowNL", "LocalShadowOffsetDepthNrmWeight"};
            for (int i = 0; i < 4; i++)
                if (!msep(off[i], scene.shadow.offset_light[i]) || !msep(loc[i], scene.shadow.local_offset[i]))
                    return std::fprintf(stderr, "zoo: %s: no %s / %s\n", member, off[i], loc[i]), 1;
            if (!desc.sample) {
                float ve = 0, se = 0, pe[hr::SunShadow::kCascades] = {};
                hr::shadow_check_capture(scene.shadow, ve, se, pe);
                std::printf("zoo: sun shadow: focus %.4f, splits %.4f %.4f %.4f; vs the capture: view %.2g, splits %.2g, projections %.2g %.2g %.2g "
                            "(the fit script's tolerances 2e-5 / 1e-3 / 8e-3)\n",
                            scene.shadow_focus, scene.shadow.splits[0], scene.shadow.splits[1], scene.shadow.splits[2], ve, se, pe[0], pe[1], pe[2]);
            } else
                std::printf("zoo: sun shadow: focus %.4f, splits %.4f %.4f %.4f\n", scene.shadow_focus, scene.shadow.splits[0], scene.shadow.splits[1],
                            scene.shadow.splits[2]);
        }
        // (the static depth shadow: GameBancParam's box, the sun's travel; with the sun's shadow only)
        if (g_shadows && desc.static_depth_shadow) {
            const char* why = !g_static_shadow ? "off (--no-static-shadow)"
                              : desc.static_aabb_auto ? "off: IsEnableAutoCalcSDShadowAABB (the game's own box fit is not read)"
                              : desc.static_aabb_have != 3 ? "off: no ManualStaticDepthShadowAABBMin / Max"
                              : nullptr;
            if (!why && !hr::static_shadow_setup(scene.sun_travel, desc.static_aabb[0], desc.static_aabb[1], scene.statics))
                why = "off: a degenerate box or sun direction";
            if (!why) {
                scene.static_on = true;
                hr::StaticShadow& st = scene.statics;
                // (env 0x400 = StaticDepthShadowEndDist (C); 0x404 = 0x400 + [sobj+0xc24]: STOPGAP(static-fade-words), the
                // capture's 5 (its writer is untraced))
                st.blend[0] = static_end, st.blend[1] = static_end + 5;
                st.a_fade[0] = scene.ssao_fade[0], st.a_fade[1] = scene.ssao_fade[1];
                std::printf("zoo: scene %s: static depth shadow: box (%g %g %g)..(%g %g %g), fine %u^2, coarse %u^2; env 0x3c8 %g %g, 0x3f0 %g %g %g %g, 0x400 %g %g\n",
                            desc.name.c_str(), desc.static_aabb[0][0], desc.static_aabb[0][1], desc.static_aabb[0][2], desc.static_aabb[1][0],
                            desc.static_aabb[1][1], desc.static_aabb[1][2], hr::StaticShadow::kFine, hr::StaticShadow::kCoarse, st.a_fade[0], st.a_fade[1],
                            st.radius[0], st.radius[1], st.ramp[0], st.ramp[1], st.blend[0], st.blend[1]);
            } else
                std::printf("zoo: scene %s: static depth shadow %s\n", desc.name.c_str(), why);
        }
        // (the sky: its frame fields from the SkyParam, the palette and the main light; the blocks from
        // the camera the frame is drawn with (a sample's, else the Sage Room capture's: view, projection, eye, near, far))
        if (sky_have) {
            float view[12], proj[16], eye[3], nf[2];
            if (desc.sample) {
                const zoo::SampleDesc& S = desc.s;
                std::copy(S.view, S.view + 12, view), std::copy(S.proj, S.proj + 16, proj), std::copy(S.eye, S.eye + 3, eye);
                nf[0] = S.near, nf[1] = S.far;
            } else {
                hr::sage_capture_camera(view, proj, eye, nf);
            }
            hr::SkyFrame f;
            std::vector<std::string> miss;
            hr::sky_frame(sky_param, scene_pal, std::exp2(-scene.ev_adapted), scene.sun_travel, desc.rendering_mode, f, miss);
            hr::sky_dims_block(f, scene.sky_in.dims);
            hr::sky_atmosphere_block(f, eye[1], nf[0], nf[1], scene.sky_in.atmosphere);
            hr::sky_view_block(f, proj, view, nf[0], nf[1], 1.0f, 0, scene.sky_in.view);
            scene.sky_in.volume = &sky_luts.part[1];
            scene.sky_on = true;
            std::string m;
            for (const std::string& x : miss) m += (m.empty() ? "" : ", ") + x;
            std::printf("zoo: sky: on; eye y %g, near %g far %g; palette fields missing (0): %s\n", eye[1], nf[0], nf[1], m.empty() ? "none" : m.c_str());
            if (std::getenv("ZOO_SKY_BLOCKS"))
                for (const auto& [name, bytes, n] : {std::tuple<const char*, const uint8_t*, int>{"dims", scene.sky_in.dims, 0x90},
                                                     {"atmosphere", scene.sky_in.atmosphere, 0xf0},
                                                     {"view", scene.sky_in.view, 0xec}})
                    for (int o = 0; o < n; o += 16) {
                        std::printf("zoo: sky block %s +%#05x", name, o);
                        for (int k = 0; k < 4 && o + 4 * k < n; k++) {
                            uint32_t w;
                            std::memcpy(&w, bytes + o + 4 * k, 4);
                            std::printf(" %08x", w);
                        }
                        std::printf("\n");
                    }
        }
        // (the sky fog words (sky_fog_words): B14 with the sky [scene+0xc98] (its gate, bc0 bits 2 and 6 and the
        // set bytes, holds whenever the sky bakes), else B230. The volume fog object's bytes +0x1274 / +0x1275
        // (scene_env_wm_apply 0x803db968): +0x1274 = 1 on the path where the palette's VolumeFogIsEnabled (flag getter
        // f_803e7840 index 0x10, +0x24c) holds and wm+0xcf8 bit 4 is clear (0x803db18c..0x803db1a0; no writer of that bit:
        // clear); +0x1275 = 1 there when VolumeFogDisableScatterFog (index 0x11, +0x249) holds (0x803db1d0..0x803db1dc))
        if (!scene_name.empty()) {
            hr::SkyFrame f;
            float b74 = 0;
            if (sky_have) {
                float view[12], proj[16], eye[3], nf[2];
                if (desc.sample) std::copy(desc.s.eye, desc.s.eye + 3, eye);
                else hr::sage_capture_camera(view, proj, eye, nf);
                std::vector<std::string> miss;
                hr::sky_frame(sky_param, scene_pal, std::exp2(-scene.ev_adapted), scene.sun_travel, desc.rendering_mode, f, miss);
                b74 = hr::sky_set_b74(f, eye[1]);
            }
            const bool clear_alpha = scene.fog.enabled, clear_scatter = scene.fog.enabled && !scene.fog.scatter_fog;
            hr::sky_fog_words(sky_have ? &f : nullptr, b74, clear_alpha, clear_scatter, scene.sky_fog_item, scene.sky_fog_env);
            scene.sky_fog_on = true;
            std::printf("zoo: sky fog: %s; env 0x640..0x68c", sky_have ? "B14 (the sky)" : "B230 (no sky)");
            for (int k = 0; k < 20; k++) {
                uint32_t w;
                std::memcpy(&w, &scene.sky_fog_env[k], 4);
                std::printf(" %08x", w);
            }
            std::printf("; item +0x600..+0x64c");
            for (int k = 0; k < 20; k++) {
                uint32_t w;
                std::memcpy(&w, &scene.sky_fog_item[k], 4);
                std::printf(" %08x", w);
            }
            std::printf("\n");
        }
        // (the env cube: the face cameras' eye (I: the look-at point), near / far 0.1 / 10000 (the
        // captures' face camera blocks, entry +0x184 / +0x188: their writer is not found, STOPGAP(cube-near-far)); with a sky, the cube sky [ca0]'s
        // blocks: its fields (sky_frame_cube), its atmosphere block from the main view's eye y, near and far (B10's
        // sky_atmosphere_update call), one view block per face from the face camera (f_80279e10's sky_draw call: s2 =
        // scene+0xe74 = SkyCubeMapCoef x env 0x388, depth mode 0))
        if (g_env_cube) {
            hr::SceneInputs::EnvCube& C = scene.cube_in;
            scene.cube_eye(C.eye);
            scene.cube_on = true;
            // (the cube cull camera's near / far: mgr+0x10 = 0.1, mgr+0x14 = 45 when the graphics mode is 0, else 100
            // (f_80ea2d60); the mode from GameBancParam RenderingMode (hr/map.h, I: the link))
            C.cull_near = 0.1f, C.cull_far = desc.rendering_mode > 0 ? 100.0f : 45.0f;
            std::printf("zoo: env cube: RenderingMode %d -> cull near %g far %g\n", desc.rendering_mode, C.cull_near, C.cull_far);
            if (sky_have) {
                float view[12], proj[16], eye[3], nf[2];
                if (desc.sample) {
                    const zoo::SampleDesc& S = desc.s;
                    std::copy(S.view, S.view + 12, view), std::copy(S.proj, S.proj + 16, proj), std::copy(S.eye, S.eye + 3, eye);
                    nf[0] = S.near, nf[1] = S.far;
                } else {
                    hr::sage_capture_camera(view, proj, eye, nf);
                }
                hr::SkyFrame f, fc;
                std::vector<std::string> miss;
                hr::sky_frame(sky_param, scene_pal, std::exp2(-scene.ev_adapted), scene.sun_travel, desc.rendering_mode, f, miss);
                const float rec = std::exp2(-scene.ev);   // (scene+0xdb0: 2^-EV, scene+0xe20 bit 0x1000 clear as in the captures)
                hr::sky_frame_cube(f, rec, fc);
                hr::sky_atmosphere_block(fc, eye[1], nf[0], nf[1], C.sky_atmosphere);
                const float s2 = f.cube_coef * (rec / std::exp2(-scene.ev_adapted));
                // (f_80279e10 hands sky_draw the cube view's +0x60 camera: its matrices (+0x148, +0xa8) and near / far
                // (+0x1c8 / +0x1cc), the cull camera's (sead_persp_proj_inline_b from f_8035a410, the projection with
                // mgr+0x10 / +0x14), not the face camera's 0.1 / 10000)
                for (int face = 0; face < 6; face++) {
                    hr::Camera cam = hr::cube_face_camera(face, C.eye, C.cull_near, C.cull_far);
                    float fv[12], fp[16];
                    hr::camera_matrices(cam, 1.0f, fv, fp);
                    hr::sky_view_block(fc, fp, fv, C.cull_near, C.cull_far, s2, 0, C.sky_view[face]);
                }
                C.sky = true;
                std::printf("zoo: env cube: eye (%g, %g, %g), near %g far %g; cube sky: SkyCubeMapCoef %g -> s2 %g, CubeMapFogDensityScale %g\n", C.eye[0],
                            C.eye[1], C.eye[2], C.near, C.far, f.cube_coef, s2, f.cube_fog_density);
            } else
                std::printf("zoo: env cube: eye (%g, %g, %g), near %g far %g; no cube sky (no sky)\n", C.eye[0], C.eye[1], C.eye[2], C.near, C.far);
        }
        // (the substitution tests: the capture's system textures, c4 and c5 members in place of the zoo's)
        zoo::CapturedTextures systex;
        if (!captured_systex.empty()) {
            std::vector<std::string> notes;
            if (!systex.load(dev, renderer.pool(), assets, captured_systex, scene.systex_handles, notes, error))
                return std::fprintf(stderr, "zoo: --captured-systex: %s\n", error.c_str()), 1;
            for (const std::string& n : notes) std::printf("    captured system texture %s\n", n.c_str());
        }
        for (const std::string* path : {&captured_shape, &captured_material})
            if (!path->empty() && !zoo::load_captured_draws(*path, scene.captured_draws, error))
                return std::fprintf(stderr, "zoo: %s\n", error.c_str()), 1;
        scene.captured_shape = !captured_shape.empty(), scene.captured_material = !captured_material.empty();
        if (!scene.captured_draws.empty()) std::printf("zoo: captured blocks for %zu draws\n", scene.captured_draws.size());
        if (!captured_storage.empty()) {   // (lines "name hexbytes": work/handover/tools/captured_storage.py)
            std::ifstream in(captured_storage);
            std::string n, hex;
            while (in >> n >> hex) {
                std::vector<uint8_t>& b = scene.captured_storage[n];
                b.resize(hex.size() / 2);
                for (size_t i = 0; i < b.size(); i++) b[i] = (uint8_t)std::stoul(hex.substr(2 * i, 2), nullptr, 16);
                std::printf("zoo: captured storage %s, %zu bytes\n", n.c_str(), b.size());
            }
            if (scene.captured_storage.empty()) return std::fprintf(stderr, "zoo: --captured-storage: nothing read\n"), 1;
        }
        if (!isolate.empty()) {
            if (!g_trace) return std::fprintf(stderr, "zoo: --isolate needs --trace (its draws are keyed by trace number)\n"), 1;
            if (!renderer.isolate_load(isolate, error)) return std::fprintf(stderr, "zoo: --isolate: %s\n", error.c_str()), 1;
        }
        if (!drawset.empty()) {   // (sample input: the traced frame draws the game's draw set, Renderer::drawset_load)
            if (!g_trace) return std::fprintf(stderr, "zoo: --drawset needs --trace (its passes are the trace's)\n"), 1;
            if (!renderer.drawset_load(drawset, error)) return std::fprintf(stderr, "zoo: --drawset: %s\n", error.c_str()), 1;
        }
        const int rc = run_scene(dev, renderer, assets, scene, target, slot, desc, scene_limit, dump_draws, flat_normals, no_xlu, skip_shapes,
                                 outdir, goldens);
        systex.unload();
        renderer.destroy();
        const uint32_t verr = dev.validation_errors;
        dev.destroy();
        if (validate) std::printf("zoo: scene: validation errors %u\n", verr);
        return rc || (validate && verr) ? 1 : 0;
    }
    if (sheets) {
        std::vector<SheetSet> sets;
        if (all_sheets) sets = standard_sheets();
        if (!sheet_name.empty()) {
            if (sheet_filters.empty()) return std::fprintf(stderr, "zoo: --sheet %s needs --sheet-filter\n", sheet_name.c_str()), 2;
            sets.push_back({sheet_name, sheet_filters, sheet_every});
        }
        int rc = 0;
        for (const SheetSet& set : sets) {
            rc = sheet(dev, renderer, assets, scene, target, slot, set, sheet_cols, sheet_rows, sheet_zoom, outdir);
            if (rc) break;
        }
        renderer.destroy();
        const uint32_t verr = dev.validation_errors;
        dev.destroy();
        if (validate) std::printf("zoo: sheets: validation errors %u\n", dev.validation_errors);
        return rc || (validate && verr) ? 1 : 0;
    }
    if (do_sweep) {
        sweepns::g_argv.assign(argv, argv + argc);
        sweep(dev, renderer, assets, scene, target, slot, sweep_limit, sweep_seconds, sweep_filter, sweep_after, sweep_png, no_xlu, outdir);
        uint64_t hits = 0, misses = 0, binaries = 0;
        hr::translation_cache_stats(hits, misses, binaries);
        std::printf("sweep: translations %llu from the cache, %llu translated; shader objects from kept binaries %llu; total %.0f s%s\n",
                    (unsigned long long)hits, (unsigned long long)misses, (unsigned long long)binaries, ms_since(t_all) / 1000,
                    validate ? (", validation errors " + std::to_string(dev.validation_errors)).c_str() : "");
        renderer.destroy();
        dev.destroy();
        return 0;
    }
    int failed = 0;
    size_t standin_bytes = 0;
    int standin_max = 0;
    const uint64_t base_allocs = dev.allocations();
    const uint32_t base_images = renderer.pool().images_in_use(), base_storage = renderer.pool().storage_in_use();
    for (const std::string& rel : items) {
        const std::string name = item_name(rel);
        hr::LoadStats ls;
        t0 = clk::now();
        hr::GpuModel model;
        model.flat_normals = flat_normals, model.no_xlu = no_xlu, model.skip_shapes = skip_shapes;
        model.depth_slots = {hr::SLOT_ZPREPASS, hr::SLOT_DEPTHSHADOW};   // (the prepass, as in a scene)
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
        tm = tonemap_of(scene), tm.standin = standin;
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
        // (DISPLAY ONLY: the viewing copies are made opaque, the presented alpha being the scene's, which a window does not
        // show; the golden keeps the presented bytes as they are)
        std::vector<uint8_t> view = frame;
        for (size_t i = 3; i < view.size(); i += 4) view[i] = 255;
        zoo::png_write(outdir + "/" + name + ".png", target.width, target.height, view);
        shown.push_back(view);
        if (!have_bg)   // (the background: the first uncovered pixel)
            for (size_t i = 0; i < shot.covered.size(); i++)
                if (!shot.covered[i]) {
                    std::memcpy(bg, &view[4 * i], 3), have_bg = true;
                    break;
                }
        // (does the frame show the model: fragments ran, the coverage is in range; are its pixels more than one colour)
        const double cover = (double)shot.covered_pixels / ((double)target.width * target.height);
        const double box_area = projected_box_area(scene.camera, model, target);
        const double cover_box = box_area > 0 ? shot.covered_pixels / box_area : 0;
        std::set<uint32_t> colours;
        for (size_t i = 0; i < shot.covered.size() && colours.size() < 2; i++)
            if (shot.covered[i]) colours.insert((uint32_t)frame[4 * i] | frame[4 * i + 1] << 8 | frame[4 * i + 2] << 16);
        const bool flat = colours.size() < 2;
        const std::string shows = seen_check(shot, fs, proj, cover, cover_box);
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
        std::string standin_text;
        if (standin) {
            char b[96];
            std::snprintf(b, sizeof b, ", stand-in tonemap differs in %zu bytes (max %d)", shot.standin_differ, shot.standin_max);
            standin_text = b;
            standin_bytes += shot.standin_differ, standin_max = std::max(standin_max, shot.standin_max);
        }
        std::printf("%-48s %016llx %s | load %.1f ms (parse %.1f, archive %.1f, textures %.1f, translate %.1f) render+present %.1f ms | "
                    "draws %u/%u shapes, programs %u new %u cached, textures %u (%u missing) | vs %llu, clipped prims %llu, fs %llu, coverage %.1f%% (%.0f%% of its box)%s%s%s%s\n",
                    name.c_str(), (unsigned long long)hash, verdict.c_str(), load_ms, ls.parse_ms, ls.archive_ms, ls.textures_ms, ls.translate_ms,
                    render_ms, ls.draws, ls.shapes, ls.programs, ls.programs_cached, ls.textures, ls.textures_missing, (unsigned long long)fs.vs_invocations,
                    (unsigned long long)fs.clip_primitives, (unsigned long long)fs.fs_invocations, 100 * cover, 100 * cover_box, standin_text.c_str(), skipped_text(ls).c_str(), flat ? " | UNLIT/UNTEXTURED (one flat colour)" : "",
                    leak ? " | LEAK" : "");
        for (const std::string& n : ls.notes) std::printf("    note: %s\n", n.c_str());
        if (leak) failed++;
    }
    contact_sheet(outdir + "/contact.png", target.width, target.height, shown, bg);
    uint64_t hits = 0, misses = 0, binaries = 0;
    hr::translation_cache_stats(hits, misses, binaries);
    std::printf("zoo: translations: %llu from the cache, %llu translated; shader objects from kept driver binaries: %llu\n",
                (unsigned long long)hits, (unsigned long long)misses, (unsigned long long)binaries);
    if (standin) std::printf("zoo: stand-in tonemap cross-check: %zu colour bytes differ over all items, max %d\n", standin_bytes, standin_max);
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
