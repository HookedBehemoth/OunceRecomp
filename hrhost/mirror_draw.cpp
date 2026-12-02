// hr drawing what the model mirror holds (mirror_draw.h). One worker thread owns hr's renderer: it loads each model
// the mirror names as the name arrives, and draws a frame when asked. The game's threads only queue work.
#include "mirror_draw.h"

#include <array>
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <climits>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <unordered_map>
#include <memory>
#include <set>
#include <bit>
#include <tuple>
#include <mutex>
#include <thread>
#include <chrono>
#include <vector>

#include "hr/ambient.h"
#include "hr/cull_port.h"
#include "hr/occlusion_inputs.h"
#include "hr/shadow_port.h"
#include "hr/rendering_mode_port.h"
#include "hr/env_port.h"
#include "hr/foliage_ctx_port.h"
#include "hr/local_shadow_draw.h"
#include "hr/local_shadow_port.h"
#include "hr/submesh_runs.h"
#include "hr/assets.h"
#include "hr/gpu.h"
#include "hr/map.h"
#include "hr/mirror.h"
#include "hr/probes.h"
#include "game/game_PreActorBakes.h"
#include "hr/bake.h"
#include "hr/hidden_boxes_port.h"
#include "hr/foliage.h"
#include "captured.h"
#include "hr/model.h"
#include "hr/renderer.h"
#include "hr/scene_inputs.h"
#include "hr/shadow_port.h"
#include "hr/select.h"
#include "hr/sky.h"
#include "hr/skeleton.h"
#include "hr/terrain.h"
#include "hr/bfres.h"
#include "hr/compare.h"
#include "tera/tera_NormalMap.h"
#include "hr/port_check.h"
#include "hr/view_camera_port.h"
#include "hr/water_port.h"
#include "hrhost/engine_blocks.h"

namespace hrhost {
namespace {

/// The draw's program reads the per-model probe light (storage gsys_user6)
bool reads_probe_light(const hr::Draw& d) {
    for (size_t j = 0; j < d.info.storage.size() && j < d.model->storage_buffers.size(); j++)
        if (d.model->storage_buffers[j] == "gsys_user6" && std::any_of(d.info.storage[j].begin(), d.info.storage[j].end(), [](int32_t L) { return L >= 0; })) return true;
    return false;
}

struct Job {
    int kind = 0;   // (0 load a model's file, 1 draw a frame, 2 compare a present)
    std::string name;
    int64_t present = 0;
    // (a frame: the mirror's draw set and main camera as they were when it was asked for, at the fence)
    std::vector<hr::MirrorDrawItem> set;
    std::vector<hr::MirrorHeld> held;   // (the shown groups' models the draw tests leave out)
    // (the skeleton cross-check: the engine's bone worlds at the fence and the calls' state of those models)
    std::map<uint64_t, std::map<uint32_t, std::array<float, 12>>> bone_worlds;
    std::map<uint64_t, hr::MirrorCallState> calls;
    std::map<uint64_t, std::map<uint32_t, std::array<float, 16>>> bone_records;
    bool have_camera = false;
    hr::MirrorCamera camera;
    std::vector<hr::MirrorTerrainScene> terrain;   // (the tera scenes the game loaded, at the fence)
    std::string env_set;                           // (the Main scene's active env set, at the fence)
    hr::MirrorEnv env;                             // (the frame's environment, at the fence)
    hr::MirrorLighting lighting;                   // (the models' lighting inputs, at the fence)
    hr::MirrorFoliage foliage;                     // (the foliage's inputs, at the fence)
    hr::GuestObjects frame_objects;                // (the registration objects' copy (EB_GUEST_DELTA), at the fence)
    std::vector<hr::GuestDeltaStats> frame_stats;  // (the last presents' deltas)
};

struct State {
    hr::Device* dev = nullptr;
    hr::Assets* assets = nullptr;
    hr::Mirror* mirror = nullptr;
    void (*log)(const char*) = nullptr;
    hr::Renderer renderer;
    hr::TextureCache textures;
    std::map<std::string, std::unique_ptr<hr::GpuModel>> models;   // (by the resource's file; null: could not be loaded)
    hr::GpuModel terrain;   // (the terrain scenes' tiles for the last drawn frame's eye)
    // (the sky's files for the Main scene's env set (load_sky_param, load_skybin), loaded once per set)
    std::string sky_set;
    // (the WorldParam the WorldMgr selected (wm_world_param_select's name), loaded once per name)
    // (the light probes of the folder the bake streaming requested, loaded once per folder)
    std::string probe_folder;
    hr::Probes probes;
    // (the map's bake files, hr's own streaming for the game's reference position: one step each present; started again when the base
    // changes)
    std::string bake_base;
    bool bake_have = false;
    // (the precomputed culling of the stage, hidden_boxes_port.h)
    hr::HiddenBoxes hidden_boxes;
    hr::HiddenBoxes::Capacities hidden_capacities;
    std::string hidden_stage;
    hr::Bake bake;
    hr::MapDesc bake_desc;
    // (the foliage of the map's banc, loaded once per banc)
    std::string foliage_banc;
    hr::Foliage foliage;
    std::string light_set_name;   // (the env set's light set, read once per set)
    bool light_set_have = false;
    hr::LightSet light_set;
    std::string world_name;
    bool world_have = false;
    hr::Palette world;
    bool sky_have = false;
    hr::SkyParam sky_param;
    hr::SkyLuts sky_luts;
    std::mutex lock;
    std::condition_variable wake;
    std::deque<Job> jobs;
    uint64_t loaded = 0, failed = 0;
};
State* g = nullptr;

// (the comparator's state: the game's targets per present as they arrive, hr's frames per present as the worker
// finishes them; compared on the worker once both are complete)
struct CmpFrame {
    std::string out_dir;
    std::map<std::string, hr::cmp::Target> targets;
    std::vector<hr::cmp::Draw> draws;
    std::shared_ptr<const Job> job;   // (the frame's state: drawn again with the game's inputs substituted)
};
/// A game record: a target, or an input of a requested pass (att "in"), with its pass's step and last program
struct GameRec {
    uint32_t step = 0;
    uint64_t program = 0;
    uint32_t layer = 0;
    bool input = false;
    hr::cmp::Target t;
};
struct Cmp {
    std::mutex lock;
    int64_t present = -1, every = 0;
    std::string out_dir;
    std::map<int64_t, std::vector<GameRec>> game;
    std::set<int64_t> game_done, compared;
    std::map<int64_t, CmpFrame> ours;
    uint64_t hash_mismatch = 0;
};
Cmp g_cmp;

bool cmp_selected(int64_t present) {
    std::lock_guard<std::mutex> l(g_cmp.lock);
    if (g_cmp.present < 0 || present < g_cmp.present) return false;
    return present == g_cmp.present || (g_cmp.every > 0 && (present - g_cmp.present) % g_cmp.every == 0);
}

/// Which present's engine block the compared frame drew with, as the lag behind the fence's present: none. Each block is
/// sent tagged with the present its writers ran in (c3: model_mirror.c c3_block reads the copy one B693 later, tagged
/// with the B693's present), and the compared frame's draws hold that present's copy: the clocks dynres_a advanced and
/// job_scheduler's B693 stored at the fence's present (run clkdiag2: t 489 at present 1100, drawn 489). The lag of 2
/// this held for c3 and the view slots matched the comparator's former read of the draws' uniform blocks at the list's
/// replay, before that frame's B693 had written the copy (it then held the copy's contents of two presents back);
/// vk_fence.cpp now reads them at the submission.
constexpr long long engine_block_lag(uint32_t) { return 0; }
/// The main view's camera slot: its render jobs' draw context view index b[ctx+0x63] (read per job, mirror_rjr_cull)
constexpr int kMainCameraSlot = 0;
/// The first shadow cascade's camera slot (slots 5, 6, 7: tera_view_mask_build's shadow cameras)
constexpr int kFirstCascadeSlot = 5;
void (*g_quit)(int) = nullptr;   // (hr_host_args::quit)
void logf(const char* fmt, ...);
/// (after the compared present's report: the run ends when the host was given a quit and hr.compare_every is 0)
/// The compared present's missing hand-overs (filled by the scene build, read by the report: "INPUTS INCOMPLETE")
std::mutex g_gaps_lock;
std::map<long long, std::string> g_gaps;
std::string input_gaps(long long present) {
    std::lock_guard<std::mutex> l(g_gaps_lock);
    const auto it = g_gaps.find(present);
    return it == g_gaps.end() ? std::string() : it->second;
}
void cmp_done_quit() {
    int64_t every = 0;
    {
        std::lock_guard<std::mutex> l(g_cmp.lock);
        every = g_cmp.every;
    }
    if (g_quit && every == 0) g_quit(0);
}
void logf(const char* fmt, ...) {
    char line[4096];
    std::va_list a;
    va_start(a, fmt);
    std::vsnprintf(line, sizeof line, fmt, a);
    va_end(a);
    if (g && g->log) g->log(line);
}

void push(Job j) {
    if (!g) return;
    {
        std::lock_guard<std::mutex> l(g->lock);
        g->jobs.push_back(std::move(j));
    }
    g->wake.notify_one();
}

/// A model's resource file (Model/<file>.<model>.bfres.zs, as the game loaded it: hr::Mirror::resource_model)
void load(const std::string& file) {
    if (file.empty() || g->models.count(file)) return;
    auto& slot = g->models[file];
    auto m = std::make_unique<hr::GpuModel>();
    m->textures = &g->textures;
    m->depth_slots = {hr::SLOT_ZPREPASS, hr::SLOT_DEPTHSHADOW};
    hr::LoadStats ls;
    std::string error;
    if (!m->load(*g->dev, g->renderer.pool(), g->renderer.programs(), *g->assets, file, hr::SLOT_MATERIAL, ls, error)) {
        g->failed++;
        logf("hr mirror draw: %s: not loaded: %s", file.c_str(), error.c_str());
        return;
    }
    g->loaded++;
    slot = std::move(m);
}

bool write_image(const hr::PostImage& im, const std::string& path) {
    std::vector<uint8_t> h(96, 0);
    std::memcpy(h.data(), "HSTEX1", 6);
    const uint32_t w[14] = {(uint32_t)im.format, 0, (uint32_t)VK_IMAGE_TYPE_2D, im.width, im.height, 1, 1, 1, 0, 0, 0, 1, 0, 0};
    std::memcpy(h.data() + 8, w, sizeof w);
    const uint64_t lv[2] = {96, im.bytes.size()};
    std::memcpy(h.data() + 80, lv, sizeof lv);
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(h.data(), 1, h.size(), f) == h.size() && std::fwrite(im.bytes.data(), 1, im.bytes.size(), f) == im.bytes.size();
    return std::fclose(f) == 0 && ok;
}

void draw(const Job& job, CmpFrame* subst_out = nullptr);

/// The game's input images of one requested pass's handle location (records "in <program> s<stage> c<bank>+<offset>[
/// layer <k>]", vk_fence.cpp), its layers in order
struct GameInput {
    uint64_t program = 0;
    uint32_t step = 0;
    int stage = 0;
    uint32_t bank = 0, offset = 0;
    uint32_t format = 0, width = 0, height = 0;
    std::map<uint32_t, std::vector<uint8_t>> layers;
    int id = -1;   // (hr's upload)
    std::string text() const {
        char b[96];
        std::snprintf(b, sizeof b, "s%d c%u+%#x %ux%u format %u x%zu", stage, bank, offset, width, height, format, layers.size());
        return b;
    }
};

/// A compare line in a table cell: the class and the numbers (matched / game-only / hr-only / another index count,
/// differing read words, the image)
std::string cmp_condense(const std::string& line) {
    const size_t c = line.find(": ");
    const std::string t = c == std::string::npos ? line : line.substr(c + 2);
    std::string out;
    if (t.rfind("DIVERGES (", 0) == 0) out = t.substr(10, t.find(')') - 10);
    else if (t.rfind("hr rendering", 0) == 0 || t.rfind("image", 0) == 0) out = "equal";
    else return t.substr(0, 80);
    unsigned m = 0, go = 0, ho = 0, ic = 0, wd = 0, wdd = 0;
    if (const size_t k = t.find(" draws: "); k != std::string::npos)
        std::sscanf(t.c_str() + k, " draws: %u matched (%*u with another world), %u game-only, %u hr-only", &m, &go, &ho);
    if (const size_t k = t.find("; ", t.find("by another program")); k != std::string::npos && t.find("by another program") != std::string::npos)
        std::sscanf(t.c_str() + k, "; %u with another index count", &ic);
    if (const size_t k = t.find(" read words, "); k != std::string::npos) std::sscanf(t.c_str() + k, " read words, %u differ in %u draws", &wd, &wdd);
    char b[160];
    if (t.find(" draws: ") != std::string::npos) {
        std::snprintf(b, sizeof b, "; %u matched, %u game-only, %u hr-only, %u index count; %u words differ", m, go, ho, ic, wd);
        out += b;
    }
    if (const size_t k = t.find("image "); k != std::string::npos) {
        const std::string im = t.substr(k + 6);
        if (im.rfind("equal", 0) == 0) out += "; image equal";
        else if (const size_t p = im.find('('), q = im.find("%)"); p != std::string::npos && q != std::string::npos) out += "; image " + im.substr(p + 1, q - p);
    }
    return out;
}

/// The substituted mode (compare.md "Substitution"): the frame drawn again, each compared pass sampling the game's
/// images where the game handed them over (hr.compare_inputs), then every target compared, past the first divergence.
/// Per target: the inputs its pass read and what became of each. lines: the report's section
void cmp_substituted(int64_t present, const std::vector<std::string>& order, const std::map<std::string, hr::cmp::Target>& game,
                     const std::map<std::string, std::pair<uint32_t, uint64_t>>& where, std::vector<GameInput>& inputs, const CmpFrame& ours,
                     const hr::cmp::Reads* reads, std::vector<std::string>& lines, std::map<std::string, std::pair<std::string, std::string>>& table) {
    using Sub = hr::Renderer::InputSub;
    std::vector<Sub> subs;
    std::map<std::string, std::vector<std::string>> notes;   // (per target)
    std::map<std::string, std::vector<size_t>> target_subs;  // (per target: its subs' indices)
    for (const std::string& name : order) {
        const hr::cmp::Target& G = game.at(name);
        const auto [step, program] = where.at(name);
        // (the pass's inputs: those of its program at the first step at or after the target's (the pass's last step))
        uint32_t at = UINT32_MAX;
        for (const GameInput& in : inputs)
            if (in.program == program && in.step >= step) at = std::min(at, in.step);
        std::vector<GameInput*> mine;
        for (GameInput& in : inputs)
            if (in.program == program && in.step == at) mine.push_back(&in);
        if (mine.empty()) {
            notes[name].push_back("none handed over (the pass sampled prepared assets only, or its program was not requested)");
            continue;
        }
        const uint32_t pass = G.have_draws ? hr::cmp::aligned_pass(G, ours.draws) : 0;
        if (!pass) {
            notes[name].push_back(std::to_string(mine.size()) + " inputs handed over, no hr rendering draws the pass's key pairs at its extent: none substituted");
            // (hr's draws of the extent sharing one key with the pass: the same pass drawn by another variation)
            std::set<uint64_t> vs, fs;
            for (const hr::cmp::Draw& d : G.draws) vs.insert(d.keys[0]), fs.insert(d.keys[1]);
            const std::string extent = std::to_string(G.image.width) + "x" + std::to_string(G.image.height);
            std::set<std::string> seen;
            for (const hr::cmp::Draw& d : ours.draws) {
                if (!d.pass || d.extent != extent || (!vs.count(d.keys[0]) && !fs.count(d.keys[1]))) continue;
                char b[160];
                std::snprintf(b, sizeof b, "hr's rendering %u draws keys %016llx/%016llx (the same %s key)", d.pass, (unsigned long long)d.keys[0],
                              (unsigned long long)d.keys[1], vs.count(d.keys[0]) ? "VS" : "FS");
                if (seen.size() < 4 && seen.insert(b).second) notes[name].push_back(b);
            }
            continue;
        }
        for (GameInput* in : mine) {
            if (in->bank != 2 || in->offset < 0x20 || (in->offset - 0x20) % 8) {
                notes[name].push_back(in->text() + ": not substituted (a handle outside c2's sampler table)");
                continue;
            }
            const uint32_t L = (in->offset - 0x20) / 8;
            std::set<uint32_t> from;
            for (const hr::cmp::Draw& d : ours.draws)
                if (d.pass == pass)
                    for (const hr::cmp::Draw::Tex& t : d.textures)
                        if (t.stage == in->stage && t.location == L) from.insert(t.handle & 0xfffff);
            if (from.empty()) {
                notes[name].push_back(in->text() + ": not substituted (hr's rendering " + std::to_string(pass) + " binds nothing there)");
                continue;
            }
            if (in->id < 0) {
                std::vector<uint8_t> texels;
                for (const auto& [k, b] : in->layers) texels.insert(texels.end(), b.begin(), b.end());
                std::string why;
                in->id = g->renderer.upload_input(in->format, in->width, in->height, (uint32_t)in->layers.size(), texels, why);
                if (in->id < 0) {
                    notes[name].push_back(in->text() + ": not substituted (" + why + ")");
                    continue;
                }
            }
            std::string ids;
            for (uint32_t f : from) ids += " #" + std::to_string(f) + (g->renderer.pool().name(f).empty() ? "" : " (" + g->renderer.pool().name(f) + ")");
            notes[name].push_back(in->text() + ": for hr's image" + ids);
            // (every draw of the rendering that reads one of those images, at any location)
            for (const hr::cmp::Draw& d : ours.draws) {
                if (d.pass != pass) continue;
                for (const hr::cmp::Draw::Tex& t : d.textures) {
                    if (!from.count(t.handle & 0xfffff)) continue;
                    bool have = false;
                    for (const Sub& u : subs) have |= u.vs == d.keys[0] && u.fs == d.keys[1] && u.extent == d.extent && u.from == (t.handle & 0xfffff);
                    if (have) continue;
                    target_subs[name].push_back(subs.size());
                    subs.push_back({d.keys[0], d.keys[1], d.extent, t.handle & 0xfffff, (uint32_t)in->id, 0});
                }
            }
        }
    }
    g->renderer.set_input_subs(subs);
    CmpFrame sf;
    draw(*ours.job, &sf);
    const std::vector<Sub> applied = g->renderer.input_subs();
    g->renderer.clear_inputs();
    const hr::cmp::Report r = hr::cmp::compare_frame(order, game, sf.targets, sf.draws, reads, true);
    // (HR_CMP_SUB_WRITE=<target>[,<target>...]: each target's game image and hr's substituted one to
    // compare_<present>/game_<t>.cmp and hrsub_<t>.cmp, for passes past the first divergence; a diagnostic)
    if (const char* wl = std::getenv("HR_CMP_SUB_WRITE"); wl && *wl) {
        const std::string dir = (g_cmp.out_dir.empty() ? ours.out_dir : g_cmp.out_dir) + "/compare_" + std::to_string(present);
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        std::stringstream ss(wl);
        for (std::string wt; std::getline(ss, wt, ',');)
            if (game.count(wt) && sf.targets.count(wt)) {
                std::string error;
                hr::cmp::write_target(dir + "/game_" + wt + ".cmp", game.at(wt), error);
                hr::cmp::write_target(dir + "/hrsub_" + wt + ".cmp", sf.targets.at(wt), error);
            }
    }
    lines.push_back("substituted mode: " + std::to_string(subs.size()) + " handle substitutions over " + std::to_string(inputs.size()) +
                    " handed-over inputs; hr's frame drawn again: " + std::to_string(sf.targets.size()) + " targets, " + std::to_string(sf.draws.size()) + " draws");
    for (const std::string& l : r.lines) {
        lines.push_back(l);
        const std::string name = l.substr(0, l.find(':'));
        if (!game.count(name)) continue;
        uint64_t hits = 0;
        if (const auto ts = target_subs.find(name); ts != target_subs.end())
            for (size_t k : ts->second) hits += applied.size() > k ? applied[k].hits : 0;
        for (const std::string& n : notes[name]) lines.push_back("    input " + n);
        if (target_subs.count(name)) lines.push_back("    substituted handles bound: " + std::to_string(hits));
        // (the table: the substituted result and what the pass's inputs became)
        size_t handed = 0, subbed = 0;
        for (const std::string& n : notes[name]) {
            const bool sub = n.find(": for hr's image") != std::string::npos;
            handed += sub || n.find(": not substituted") != std::string::npos, subbed += sub;
        }
        // (a pass whose substitution keys another pass shares (the cascades: one VS / FS pair) counts the bound handles
        // under the first such pass)
        std::string what;
        if (target_subs.count(name)) what = std::to_string(subbed) + " of " + std::to_string(handed) + " inputs, " + std::to_string(hits) + " handles bound";
        else if (!notes[name].empty()) what = notes[name][0].substr(0, notes[name][0].find(" ("));
        table[name] = {cmp_condense(l), what};
    }
    lines.push_back("substituted mode, the full lists per diverging target:");
    lines.insert(lines.end(), r.full.begin(), r.full.end());
    for (size_t k = 0; k < r.lines.size(); k++) logf("hr compare at present %lld: substituted: %s", (long long)present, r.lines[k].c_str());
}

/// The comparison of `present` once the game's targets and hr's frame are both complete (on the worker)
void cmp_try(int64_t present) {
    std::vector<GameRec> gl;
    CmpFrame ours;
    std::string out_dir;
    {
        std::lock_guard<std::mutex> l(g_cmp.lock);
        if (!g_cmp.game_done.count(present) || !g_cmp.ours.count(present) || g_cmp.compared.count(present)) return;
        g_cmp.compared.insert(present);
        gl = std::move(g_cmp.game[present]), ours = std::move(g_cmp.ours[present]);
        g_cmp.game.erase(present), g_cmp.ours.erase(present);
        out_dir = g_cmp.out_dir.empty() ? ours.out_dir : g_cmp.out_dir;
    }
    std::stable_sort(gl.begin(), gl.end(), [](const GameRec& a, const GameRec& b) { return a.step < b.step; });
    std::vector<std::string> order;
    std::map<std::string, hr::cmp::Target> game;
    std::map<std::string, std::pair<uint32_t, uint64_t>> where;   // (per target: its step and program)
    std::vector<GameInput> inputs;
    std::set<uint64_t> keys;
    for (GameRec& rec : gl) {
        if (rec.input) {   // (an input record: grouped by its pass and handle location, its layers in order)
            unsigned long long prog = 0;
            int stage = 0;
            unsigned bank = 0, off = 0;
            if (std::sscanf(rec.t.name.c_str(), "in %llx s%d c%u+%x", &prog, &stage, &bank, &off) != 4) continue;
            GameInput* in = nullptr;
            for (GameInput& x : inputs)
                if (x.program == rec.program && x.step == rec.step && x.stage == stage && x.bank == bank && x.offset == off) in = &x;
            if (!in) {
                inputs.push_back({rec.program, rec.step, stage, bank, off, rec.t.image.format, rec.t.image.width, rec.t.image.height, {}, -1});
                in = &inputs.back();
            }
            in->layers[rec.layer] = std::move(rec.t.image.bytes);
            continue;
        }
        if (game.count(rec.t.name)) continue;   // (a name twice: its first)
        order.push_back(rec.t.name);
        where[rec.t.name] = {rec.step, rec.program};
        for (const hr::cmp::Draw& d : rec.t.draws) keys.insert(d.keys[0]), keys.insert(d.keys[1]);
        game[rec.t.name] = std::move(rec.t);
    }
    // (the words each stage reads: work/verify/reads.txt of the repository the run is in)
    std::error_code aec;
    const std::string abs_out = std::filesystem::absolute(out_dir, aec).string();   // (a run's folder is the game's working directory)
    const size_t wr = abs_out.find("/work/oot/runs/");
    const std::string reads_path = (wr == std::string::npos ? std::string(".") : abs_out.substr(0, wr)) + "/work/verify/reads.txt";
    hr::cmp::Reads reads;
    std::string error;
    const bool have_reads = hr::cmp::load_reads(reads_path, std::vector<uint64_t>(keys.begin(), keys.end()), reads, error);
    if (!have_reads) logf("hr compare at present %lld: block words not compared: %s", (long long)present, error.c_str());
    const hr::cmp::Report r = hr::cmp::compare_frame(order, game, ours.targets, ours.draws, have_reads ? &reads : nullptr);
    logf("hr compare at present %lld: %zu game targets, %zu game inputs, %zu hr targets, %zu hr draws", (long long)present, game.size(),
         inputs.size(), ours.targets.size(), ours.draws.size());
    for (const std::string& line : r.lines) logf("hr compare at present %lld: %s", (long long)present, line.c_str());
    if (!r.diverged) logf("hr compare at present %lld: no divergence", (long long)present);
    // (the substituted mode, when the game handed over inputs)
    std::vector<std::string> sub_lines;
    std::map<std::string, std::pair<std::string, std::string>> sub_table;
    if (!inputs.empty() && ours.job) cmp_substituted(present, order, game, where, inputs, ours, have_reads ? &reads : nullptr, sub_lines, sub_table);
    // (the table: every pass in order, unsubstituted (hr's own frame compared past the first divergence) and substituted)
    std::vector<std::string> table;
    {   // (also without inputs handed over: the unsubstituted column past the first divergence; substituted "not compared")
        const hr::cmp::Report all = hr::cmp::compare_frame(order, game, ours.targets, ours.draws, have_reads ? &reads : nullptr, true);
        // (its detail too, every pass's ranking: report_all.txt, so a stage without handed-over inputs has them)
        {
            const std::string adir = out_dir + "/compare_" + std::to_string(present);
            std::error_code aec;
            std::filesystem::create_directories(adir, aec);
            if (FILE* f = std::fopen((adir + "/report_all.txt").c_str(), "w")) {
                if (const std::string g = input_gaps(present); !g.empty()) std::fprintf(f, "INPUTS INCOMPLETE (hr drew from partial hand-overs): %s\n", g.c_str());
                for (const std::string& line : all.lines) std::fprintf(f, "%s\n", line.c_str());
                for (const std::string& line : all.full) std::fprintf(f, "%s\n", line.c_str());
                std::fclose(f);
            }
        }
        std::map<std::string, std::string> plain;
        for (const std::string& l : all.lines) plain[l.substr(0, l.find(':'))] = cmp_condense(l);
        table.push_back("| pass | unsubstituted | substituted | inputs |");
        table.push_back("| --- | --- | --- | --- |");
        for (const std::string& name : order) {
            const auto st = sub_table.find(name);
            table.push_back("| " + name + " | " + (plain.count(name) ? plain[name] : "not compared") + " | " +
                            (st != sub_table.end() ? st->second.first : "not compared") + " | " + (st != sub_table.end() ? st->second.second : "") + " |");
        }
    }
    if (!r.diverged && sub_lines.empty() && table.empty()) return cmp_done_quit();
    // (it fired: the report and the diverging pair, hr's side with the draws of its aligned rendering)
    const std::string dir = out_dir + "/compare_" + std::to_string(present);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const std::string gaps = input_gaps(present);
    if (!gaps.empty()) {
        logf("hr compare at present %lld: INPUTS INCOMPLETE: %s", (long long)present, gaps.c_str());
        table.insert(table.begin(), "INPUTS INCOMPLETE (hr drew from partial hand-overs): " + gaps + "\n");
    }
    if (FILE* f = std::fopen((dir + "/report.txt").c_str(), "w")) {
        if (!gaps.empty()) std::fprintf(f, "INPUTS INCOMPLETE (hr drew from partial hand-overs): %s\n", gaps.c_str());
        for (const std::string& line : r.lines) std::fprintf(f, "%s\n", line.c_str());
        for (const std::string& line : r.full) std::fprintf(f, "%s\n", line.c_str());
        if (r.diverged) std::fprintf(f, "first divergence: %s (%s)\n", r.target.c_str(), r.klass.c_str());
        if (!sub_lines.empty()) std::fprintf(f, "\n");
        for (const std::string& line : sub_lines) std::fprintf(f, "%s\n", line.c_str());
        std::fclose(f);
    }
    if (!table.empty())
        if (FILE* f = std::fopen((dir + "/table.md").c_str(), "w")) {
            for (const std::string& line : table) std::fprintf(f, "%s\n", line.c_str());
            std::fclose(f);
        }
    if (!r.diverged) return cmp_done_quit();
    bool ok = hr::cmp::write_target(dir + "/game_" + r.target + ".cmp", game[r.target], error);
    if (ours.targets.count(r.target)) {
        hr::cmp::Target z = std::move(ours.targets[r.target]);
        z.have_draws = r.pass != 0;
        for (hr::cmp::Draw& d : ours.draws)
            if (r.pass && d.pass == r.pass) z.draws.push_back(std::move(d));
        ok = hr::cmp::write_target(dir + "/hr_" + r.target + ".cmp", z, error) && ok;
    }
    logf("hr compare at present %lld: first divergence %s (%s); %s %s", (long long)present, r.target.c_str(), r.klass.c_str(),
         ok ? "written to" : ("not all written (" + error + "):").c_str(), dir.c_str());
    cmp_done_quit();
}

/// An RGBA8 PNG with stored (uncompressed) deflate blocks: no zlib in the game's process (about 4 bytes a pixel)
bool write_png(const std::string& path, uint32_t w, uint32_t h, const std::vector<uint8_t>& rgba) {
    if (rgba.size() < (size_t)w * h * 4) return false;
    static uint32_t crc_table[256];
    if (!crc_table[1])
        for (uint32_t n = 0; n < 256; n++) {
            uint32_t c = n;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            crc_table[n] = c;
        }
    std::vector<uint8_t> out = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    auto be32 = [](std::vector<uint8_t>& o, uint32_t v) {
        for (int i = 3; i >= 0; i--) o.push_back((uint8_t)(v >> (8 * i)));
    };
    auto chunk = [&](const char* type, const std::vector<uint8_t>& data) {
        be32(out, (uint32_t)data.size());
        const size_t at = out.size();
        out.insert(out.end(), type, type + 4);
        out.insert(out.end(), data.begin(), data.end());
        uint32_t c = 0xffffffffu;
        for (size_t i = at; i < out.size(); i++) c = crc_table[(c ^ out[i]) & 0xff] ^ (c >> 8);
        be32(out, c ^ 0xffffffffu);
    };
    std::vector<uint8_t> ihdr;
    be32(ihdr, w), be32(ihdr, h);
    ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0});
    chunk("IHDR", ihdr);
    // (the rows with filter byte 0, in stored blocks of at most 65535 bytes, zlib header 0x78 0x01, Adler-32 at the end)
    std::vector<uint8_t> raw;
    raw.reserve((size_t)h * (w * 4 + 1));
    for (uint32_t y = 0; y < h; y++) {
        raw.push_back(0);
        raw.insert(raw.end(), rgba.begin() + (size_t)y * w * 4, rgba.begin() + (size_t)(y + 1) * w * 4);
    }
    std::vector<uint8_t> z = {0x78, 0x01};
    for (size_t at = 0; at < raw.size() || at == 0;) {
        const size_t n = std::min<size_t>(65535, raw.size() - at);
        z.push_back(at + n == raw.size() ? 1 : 0);
        z.push_back((uint8_t)n), z.push_back((uint8_t)(n >> 8)), z.push_back((uint8_t)~n), z.push_back((uint8_t)(~n >> 8));
        z.insert(z.end(), raw.begin() + at, raw.begin() + at + n);
        at += n;
        if (n == 0) break;
    }
    uint32_t a = 1, b = 0;
    for (uint8_t v : raw) a = (a + v) % 65521, b = (b + a) % 65521;
    be32(z, b << 16 | a);
    chunk("IDAT", z);
    chunk("IEND", {});
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(out.data(), 1, out.size(), f) == out.size();
    return std::fclose(f) == 0 && ok;
}

/// The pre-actor manager hands instances to every unit of its types, also to a unit without an instance set ([model+0x48]
/// is 0). It places those instances only with a set (libs game_PreActorList.cpp FillGroup), and the engine draws a unit
/// without one as any other: once, at its own world with the 10-unit offset split (libs gsys_ShapeCull.cpp
/// UpdateModelBlocks). Such items of the draw set become units here. (A unit whose set is not known stays instanced.)
void units_of_handed_instances(Job& job, long long present) {
    uint32_t units = 0, no_world = 0, dropped = 0;
    std::map<std::string, uint32_t> names;
    for (hr::MirrorDrawItem& d : job.set) {
        if (!d.instanced) continue;
        const auto f = job.lighting.shape_flags.find(d.id);
        if (f == job.lighting.shape_flags.end() || f->second.has_instance_set) continue;
        if (!d.has_unit_world) {
            no_world++;
            continue;
        }
        const std::array<float, 12>& w = d.unit_world;
        dropped += (uint32_t)d.worlds.size() - 1;
        const float T[3] = {w[3], w[7], w[11]};
        float cell[3];
        hr::world_offset_split(false, T, cell);
        char t[160];
        std::snprintf(t, sizeof t, "%s (%.2f %.2f %.2f)", d.name.c_str(), T[0] - cell[0], T[1] - cell[1], T[2] - cell[2]);
        names[t]++;
        d.instanced = false;
        d.worlds.assign(1, w);
        d.rows.clear(), d.scales.clear(), d.records.clear();
        units++;
    }
    std::string list;
    for (const auto& [n, k] : names) list += " " + n + (k > 1 ? " x" + std::to_string(k) : "");
    logf("hr mirror draw at present %lld: instances handed to a unit without an instance set: %u units drawn at their own world "
         "(%u further instances not drawn), %u without a world (left instanced); translation less the split:%s",
         present, units, dropped, no_world, list.c_str());
}

/// The skeleton cross-check, two ways. "pass": hr's world pass (hr/skeleton.h) on the engine's own records at the fence,
/// against the engine's bone worlds (checks the port). "handover": the same pass on the locals the calls and the pose
/// writers handed over (a bone neither touched: its resource bind pose), against the same worlds
using Posed = std::map<uint64_t, std::pair<const hr::ModelRes*, std::vector<std::array<float, 12>>>>;
void check_skeletons(const Job& job, Posed& posed) {
    struct Tally {
        uint64_t models = 0, bones = 0, exact = 0, near = 0;
        float worst_d = 0;
        std::string worst;
    } pass, hand;
    uint64_t skipped = 0;
    std::string lines;
    auto compare = [](const std::vector<std::array<float, 12>>& W, const std::map<uint32_t, std::array<float, 12>>& E, Tally& t,
                      const std::string& name, uint32_t& mexact, float& md) {
        t.models++;
        mexact = 0, md = 0;
        for (const auto& [b, e] : E) {
            if (b >= W.size()) continue;
            t.bones++;
            float dmax = 0;
            bool same = true;
            for (int i = 0; i < 12; i++) {
                dmax = std::max(dmax, std::fabs(W[b][i] - e[i]));
                same = same && std::memcmp(&W[b][i], &e[i], 4) == 0;
            }
            t.exact += same, mexact += same, t.near += dmax <= 1e-3f;
            md = std::max(md, dmax);
        }
        if (md > t.worst_d) t.worst_d = md, t.worst = name;
    };
    for (const hr::MirrorDrawItem& d : job.set) {
        const auto ew = job.bone_worlds.find(d.id);
        const auto er = job.bone_records.find(d.id);
        const auto cs = job.calls.find(d.id);
        if (ew == job.bone_worlds.end() || cs == job.calls.end() || d.instanced || !cs->second.has_world) continue;
        const auto gm = g->models.find(d.file);
        if (gm == g->models.end() || !gm->second) continue;
        const hr::Bfres& res = gm->second->res();
        const hr::ModelRes* mr = nullptr;
        for (const hr::ModelRes& m : res.models)
            if (m.name == d.name) mr = &m;
        if (!mr && !res.models.empty()) mr = &res.models[0];
        if (!mr || mr->skeleton.bones.size() < 2) continue;
        const hr::MirrorCallState& c = cs->second;
        // (the root matrix model_world_matrix_set hands the pass: columns times the scale, the translation less the offset)
        float root[12];
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) root[4 * i + j] = c.world[4 * i + j] * c.world_scale[j];
        float off[3] = {0, 0, 0};
        const float T[3] = {c.world[3], c.world[7], c.world[11]};
        if (!hr::world_offset_zero(gm->second->any_bake_cast_ao, gm->second->any_priority_vr, d.has_info ? d.info_flags : 0))
            hr::world_offset_split(false, T, off);
        for (int i = 0; i < 3; i++) root[4 * i + 3] = T[i] - off[i];
        const auto& bs = mr->skeleton.bones;
        const int mode = (int)(mr->skeleton.flags >> 8 & 3);
        // (pass: the engine's records)
        uint32_t pexact = 0;
        float pd = -1;
        if (er != job.bone_records.end() && er->second.size() >= bs.size()) {
            std::vector<hr::BoneLocal> local(bs.size());
            for (const auto& [b, r] : er->second) {
                if (b >= bs.size()) continue;
                std::memcpy(&local[b].flags, &r[0], 4);
                std::copy(r.begin() + 1, r.begin() + 13, local[b].rows);
                std::copy(r.begin() + 13, r.begin() + 16, local[b].scale);
            }
            std::vector<std::array<float, 12>> W;
            if (hr::skeleton_world(mr->skeleton, mode, root, local, W)) compare(W, ew->second, pass, d.name, pexact, pd);
        }
        // (handover: a bone the calls or pose writers set, else the resource's bind pose (I: the record's initial value))
        std::vector<hr::BoneLocal> local(bs.size());
        uint32_t from_calls = 0;
        for (size_t b = 0; b < bs.size(); b++) {
            hr::BoneLocal& L = local[b];
            const hr::Bone& bn = bs[b];
            const auto it = c.bones.find((uint32_t)b);
            if (it != c.bones.end() && it->second.has_matrix) {
                std::copy(it->second.matrix, it->second.matrix + 12, L.rows);
                if (it->second.has_scale) std::copy(it->second.scale, it->second.scale + 3, L.scale);
                // (a setter alone keeps the record's other bits, bit 23 among them, and clears 24-27)
                L.flags = it->second.has_flags ? it->second.flags : (bn.flags & 0xf0ffffffu);
                from_calls++;
                continue;
            }
            const float x = bn.rotation[0], y = bn.rotation[1], z = bn.rotation[2], w = bn.rotation[3];
            float m[9];
            if (bn.euler()) {
                const float cx = std::cos(x), sx = std::sin(x), cy = std::cos(y), sy = std::sin(y), cz = std::cos(z), sz = std::sin(z);
                const float e[9] = {cy * cz, sx * sy * cz - cx * sz, cx * sy * cz + sx * sz, cy * sz, sx * sy * sz + cx * cz, cx * sy * sz - sx * cz,
                                    -sy, sx * cy, cx * cy};
                std::copy(e, e + 9, m);
            } else {
                const float q[9] = {1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w), 2 * (x * y + z * w), 1 - 2 * (x * x + z * z),
                                    2 * (y * z - x * w), 2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)};
                std::copy(q, q + 9, m);
            }
            for (int i = 0; i < 3; i++) {
                for (int j = 0; j < 3; j++) L.rows[4 * i + j] = m[3 * i + j];
                L.rows[4 * i + 3] = bn.translation[i];
            }
            std::copy(bn.scale, bn.scale + 3, L.scale);
            L.flags = bn.flags;   // (the FSKL bone flags' bits 23-27: segment scale compensate, scale one, rotate / translate zero (I))
        }
        std::vector<std::array<float, 12>> W;
        if (!hr::skeleton_world(mr->skeleton, mode, root, local, W)) {
            skipped++;
            continue;
        }
        uint32_t hexact = 0;
        float hd = 0;
        compare(W, ew->second, hand, d.name, hexact, hd);
        posed[d.id] = {mr, W};
        if (d.name == "Npc_Navi" && hexact < W.size()) {   // (the handover's differing bones of a Navi: for the watch run)
            std::string bl;
            for (const auto& [b, e] : ew->second)
                if (b < W.size() && std::memcmp(W[b].data(), e.data(), 48) != 0) bl += " " + std::to_string(b);
            logf("hr mirror skeleton check: Npc_Navi %#llx: handover differs at bones%s", (unsigned long long)d.id, bl.c_str());
        }
        if (d.name.rfind("Player", 0) == 0 || lines.size() < 900 || (pd > 1e-3f && lines.size() < 2000)) {
            char l[256];
            std::snprintf(l, sizeof l, " %s(mode %d, %zu bones, %u from calls; pass %u exact, max %g; handover %u exact, max %g)", d.name.c_str(),
                          mode, bs.size(), from_calls, pexact, pd, hexact, hd);
            lines += l;
        }
    }
    logf("hr mirror skeleton check at present %lld: pass on the engine's records: %llu models, %llu bones: %llu bit-exact, %llu within 1e-3, worst %s %g; "
         "on the handover: %llu models (%llu not ported), %llu bones: %llu bit-exact, %llu within 1e-3, worst %s %g;%s",
         (long long)job.present, (unsigned long long)pass.models, (unsigned long long)pass.bones, (unsigned long long)pass.exact,
         (unsigned long long)pass.near, pass.worst.c_str(), pass.worst_d, (unsigned long long)hand.models, (unsigned long long)skipped,
         (unsigned long long)hand.bones, (unsigned long long)hand.exact, (unsigned long long)hand.near, hand.worst.c_str(), hand.worst_d,
         lines.c_str());
}

/// tera_ground_select's entry snapshot (model_mirror.c's EB_TERA_SELECT_IN: the field stream in the order its comment
/// lists) into SelectInputs; false with why when the block is short
static bool parse_tera_select_inputs(const std::vector<uint8_t>& blk, hr::SceneInputs::TerrainSelection::SelectInputs& in, std::string& why) {
    using SI = hr::SceneInputs::TerrainSelection::SelectInputs;
    const uint8_t* p = blk.data();
    const uint8_t* end = p + blk.size();
    bool ok = true;
    auto get = [&](void* d, size_t n) {
        if (!ok || p + n > end) return ok = false, std::memset(d, 0, n), void();
        std::memcpy(d, p, n), p += n;
    };
    auto u8 = [&] { uint8_t v; get(&v, 1); return v; };
    auto u32 = [&] { uint32_t v; get(&v, 4); return v; };
    auto u64 = [&] { uint64_t v; get(&v, 8); return v; };
    auto bytes = [&](std::vector<uint8_t>& v) {
        const uint32_t n = u32();
        if (!ok || p + n > end) return ok = false, void();
        v.assign(p, p + n), p += n;
    };
    u64(), u64(), u64();   // (S, T, ctx)
    in.stage_index = u32(), in.frame_parity = u32();
    in.stage_flags = u8(), in.descriptor_id = u8();
    bytes(in.extra_ids);
    get(&in.record_count, 4), get(&in.record_capacity, 4), in.records_guest = u64();
    get(&in.seam_z_count, 4), get(&in.seam_z_capacity, 4), in.seam_z_guest = u64();
    get(&in.seam_x_count, 4), get(&in.seam_x_capacity, 4), in.seam_x_guest = u64();
    in.pool_capacity = u32(), in.pool_guest = u64(), in.seam_pool_capacity = u32(), in.seam_pool_guest = u64();
    bytes(in.pool_flags);
    get(in.buffers[0], 0x88), get(in.buffers[1], 0x88);
    in.buffer_memory_address[0] = u64(), in.buffer_memory_address[1] = u64();
    in.buffer_alignment[0] = u32(), in.buffer_alignment[1] = u32();
    in.work_page_capacity = u32(), in.work_bucket_count = u32();
    get(&in.work_list_capacity[0], 4), get(&in.work_list_capacity[1], 4);
    get(in.lod_ranges, 0x88);
    in.residency_flags = u8();
    const uint32_t nw = u32();
    if (ok && p + (size_t)nw * 8 <= end) in.bitset.resize(nw), get(in.bitset.data(), (size_t)nw * 8);
    else ok = false;
    bytes(in.list_a_slots), bytes(in.list_b_slots);
    in.scene_flags = u32(), in.max_level = u8();
    get(&in.root_x, 4), get(&in.root_z, 4), get(&in.root_size, 4), get(&in.world_scale, 4), get(&in.offset_x, 4), get(&in.offset_z, 4);
    auto desc = [&](SI::Descriptor& d) {
        uint8_t b[5];
        get(b, 5);
        d.id = b[0], d.slot = b[1], std::memcpy(&d.texels, b + 2, 2), d.border = b[4];
    };
    const uint32_t nd = u32();
    for (uint32_t i = 0; ok && i < nd; i++) desc(in.descriptors.emplace_back());
    desc(in.default_descriptor);
    get(in.view, 0x30), get(in.eye, 12), in.resolution = u32(), in.record_base = u32();
    in.root = u64();
    const uint32_t nn = u32();
    for (uint32_t i = 0; ok && i < nn; i++) {
        SI::Node& n = in.nodes.emplace_back();
        n.guest = u64(), n.parent = u64();
        for (auto& c : n.children) c = u64();
        n.bits = u8(), get(&n.id, 2), n.resource_mask = u32();
        for (int j = 0, c = std::popcount(n.resource_mask); ok && j < c; j++) {
            SI::Resource& r = n.resources.emplace_back();
            r.guest = u64(), r.flags = u32(), r.state = u32(), r.data = u8() != 0;
            get(&r.height_lo, 2), get(&r.height_hi, 2);
            r.bounds = u8() != 0;
            if (!r.bounds) continue;
            get(r.bounds_head, sizeof r.bounds_head);
            const uint32_t levels = u32();
            r.texels.resize(levels ? levels : 1);
            for (uint32_t k = 1; ok && k < levels; k++) bytes(r.texels[k]);
        }
    }
    get(&in.offset_y, 4);   // (T+0x34, appended last)
    if (!ok) return why = "the block ends early (" + std::to_string(blk.size()) + " bytes)", in = SI{}, false;
    if (p != end) return why = std::to_string(end - p) + " bytes left over", in = SI{}, false;
    in.given = true;
    return true;
}

/// N0's check (docs/graphics/seam/takeover.md): the registration objects' copy (EB_GUEST_DELTA, kept at every present)
/// against the compared present's snapshot (0x22100) for the registration tags: each snapshot object must be in the
/// copy with the same bytes, the copy must hold nothing the snapshot lacks, and the records must count the same. With
/// the last presents' deltas (objects and bytes taken, sent, gone), which must stay level across presents
void frame_objects_check(const Job& job, const hr::GuestObjects& snap, int64_t present) {
    const hr::GuestObjects& fo = job.frame_objects;
    std::map<uint16_t, std::array<size_t, 4>> by_tag;   // (same, differ, missing, extra)
    std::map<uint16_t, std::array<size_t, 2>> records;  // (snapshot, copy)
    std::string first;
    for (const auto& [a, r] : snap.ranges) {
        if (!hr::registration_tag(r.tag)) continue;
        if (a >= hr::GuestObjects::kRecordBase) {
            records[uint16_t(r.tag)][0]++;
            continue;
        }
        const hr::GuestObjects::Range* c = fo.exact(a, r.bytes.size(), r.tag);
        const int k = !c ? 2 : c->ok != r.ok || c->bytes != r.bytes ? 1 : 0;
        by_tag[uint16_t(r.tag)][k]++;
        if (k && first.size() < 600) {
            char t[96];
            std::snprintf(t, sizeof t, " [tag %u %#llx %zu: %s]", unsigned(r.tag), (unsigned long long)a, r.bytes.size(), k == 1 ? "differs" : "missing");
            first += t;
        }
    }
    for (const auto& [a, r] : fo.ranges) {
        if (a >= hr::GuestObjects::kRecordBase) {
            records[uint16_t(r.tag)][1]++;
            continue;
        }
        if (snap.exact(a, r.bytes.size(), r.tag)) continue;
        by_tag[uint16_t(r.tag)][3]++;
        if (first.size() < 600) {
            char t[96];
            std::snprintf(t, sizeof t, " [tag %u %#llx %zu: only in the copy]", unsigned(r.tag), (unsigned long long)a, r.bytes.size());
            first += t;
        }
    }
    size_t tot[4] = {};
    std::string tl, rl, hl;
    for (const auto& [t, c] : by_tag) {
        for (int i = 0; i < 4; i++) tot[i] += c[i];
        if (c[1] || c[2] || c[3]) tl += " " + std::to_string(t) + ":" + std::to_string(c[0]) + "/" + std::to_string(c[1]) + "/" + std::to_string(c[2]) + "/" + std::to_string(c[3]);
    }
    for (const auto& [t, c] : records) rl += " " + std::to_string(t) + ":" + std::to_string(c[0]) + "/" + std::to_string(c[1]);
    for (const hr::GuestDeltaStats& s : job.frame_stats) {
        char t[160];
        std::snprintf(t, sizeof t, " [%lld%s: %u objects %llu bytes, sent %u (%llu bytes), %u gone, %u records, %u dropped; held %zu / %llu]",
                      (long long)s.head.present, s.ok ? "" : " MALFORMED", s.head.objects, (unsigned long long)s.head.bytes, s.head.changed,
                      (unsigned long long)s.head.changed_bytes, s.head.gone, s.head.records, s.head.dropped, s.held, (unsigned long long)s.held_bytes);
        hl += t;
    }
    logf("hr mirror draw at present %lld: registration objects (EB_GUEST_DELTA, the copy of present %lld) against the snapshot: %zu same, %zu "
         "differ, %zu missing, %zu only in the copy%s; by tag (same / differ / missing / extra, the tags with a difference):%s; records "
         "(snapshot / copy):%s; first:%s; the last presents:%s",
         (long long)present, fo.present, tot[0], tot[1], tot[2], tot[3], tot[1] || tot[2] || tot[3] ? " MISMATCH" : "", tl.c_str(), rl.c_str(),
         first.empty() ? " none" : first.c_str(), hl.c_str());
}

void draw(const Job& job, CmpFrame* subst_out) {
    const std::string& out_dir = job.name;
    const int64_t present = job.present;
    const std::vector<hr::MirrorDrawItem>& set = job.set;
    if (const char* pa = std::getenv("HR_PROBE_AT"); pa && *pa) {   // (a diagnostic: the set's items placed near x,y,z, and the held)
        float q[3] = {};
        std::sscanf(pa, "%f,%f,%f", &q[0], &q[1], &q[2]);
        for (const hr::MirrorDrawItem& d : set)
            for (size_t k = 0; k < d.worlds.size(); k++) {
                const auto& w = d.worlds[k];
                const float dx = w[3] - q[0], dy = w[7] - q[1], dz = w[11] - q[2];
                if (dx * dx + dy * dy + dz * dz < 100.0f)
                    logf("hr probe: %s %#llx %s inst %zu at %g %g %g (lod have %d)", d.name.c_str(), (unsigned long long)d.id, d.file.c_str(), k, w[3], w[7], w[11], (int)d.lod.have);
            }
        std::map<std::string, int> ht;
        for (const hr::MirrorHeld& h : job.held) ht[std::string(h.test) + " " + h.name]++;
        for (const auto& [n, k] : ht) logf("hr probe: held %s x%d", n.c_str(), k);
    }
    const hr::MirrorCamera& cam = job.camera;
    if (!job.have_camera || !cam.has_view || !cam.has_projection) {
        logf("hr mirror draw at present %lld: no main camera handed over yet; nothing drawn", (long long)present);
        return;
    }
    // (the posed skeletons: hr's world pass on the handed-over locals, for the models the fence read)
    Posed posed;
    check_skeletons(job, posed);
    uint64_t posed_drawn = 0;
    std::vector<hr::Instance> inst;
    std::unordered_map<uint64_t, uint32_t> inst_of_unit;   // (a model unit's first hr instance)
    // (the models' lighting as game logic wrote it (MirrorLighting): a unit's shape param 6 = {slot, 0, 0, 0} and the slot's
    // point; its bake param n = [[g_84ca75f0]+0x120] = {0, c4 +0x84, c4 +0x88, 0}; a pre-actor instance's two words by
    // its record (f_83b0dcd0, written at index n of the instance's buffer))
    const hr::MirrorLighting& lit = job.lighting;
    std::map<uint32_t, std::pair<uint32_t, uint32_t>> bake_words;
    // (the shapes its animations and game logic hide, and the textures its animations put in place of its own)
    size_t hidden_shapes = 0, pattern_textures = 0, pattern_missing = 0;
    const auto animated_look = [&](hr::Instance& in, uint64_t unit) {
        const auto a = lit.animated.find(unit);
        if (a == lit.animated.end() || !in.model || in.model->res().models.empty()) return;
        const auto shown = [](const uint32_t* bits, uint32_t count, uint32_t i) { return i >= count || (bits[i / 32] >> i % 32 & 1); };
        const auto& shapes = in.model->res().models[0].shapes;
        for (size_t k = 0; k < shapes.size(); k++)
            if (!shown(a->second.material_bits, 128, shapes[k].material) || !shown(a->second.bone_bits, 256, shapes[k].bone)) {
                in.hidden_shapes.resize(shapes.size());
                in.hidden_shapes[k] = 1, hidden_shapes++;
            }
        for (const auto& [at, name] : a->second.textures) {
            hr::LoadStats ls;
            const int id = const_cast<hr::GpuModel*>(in.model)->texture(*g->assets, name, ls);
            if (id < 0) {
                if (pattern_missing++ < 8) logf("hr mirror draw at present %lld: no texture %s for an animation's pattern", (long long)present, name.c_str());
                continue;
            }
            in.textures[at] = id, pattern_textures++;
        }
    };
    std::vector<uint32_t> instance_probe_slot;   // (per instance index: its record's probe slot; 0: none)
    std::map<uint32_t, gsys::BakeKey> bake_keys;   // (per instance index: its bake entry's key)
    std::map<uint32_t, hr::MaterialParams> material_params;   // (per instance index: its unit's material parameter setter calls)
    uint32_t lit_slot = 0, lit_point = 0, lit_unit_bake = 0, lit_inst_bake = 0, lit_units = 0;
    // (the main view's cascade mask inputs per model unit (engine block 0x20400 | view 0, model_mirror.c
    // mirror_cascade_mask, handed over when the next present starts: this present's, else the latest before it): R+0x1b,
    // R+0x10, and per shape index e+5, T and the shape entry's sphere (x, y, z, r))
    struct CascadeMaskIn {
        uint8_t r1b = 0;
        uint32_t r10 = 0;
        std::map<uint16_t, std::array<uint8_t, 2>> e5t;
        std::map<uint16_t, std::array<float, 4>> sphere;
    };
    std::unordered_map<uint64_t, CascadeMaskIn> cmask, cmask_other[4];   // (cmask: view 0's; cmask_other: views 1..3, logged)
    long long cmask_at = -1;
    std::string cmask_views;
    for (uint32_t view = 1; view < 4; view++)
        if (const auto bb = lit.engine_blocks.find(0x20400 | view); bb != lit.engine_blocks.end() && !bb->second.empty()) {
            const std::vector<uint8_t>& v = bb->second.rbegin()->second;
            for (size_t o = 0; o + 40 <= v.size(); o += 40) {
                uint64_t model = 0;
                uint16_t idx = 0;
                std::memcpy(&model, v.data() + o, 8), std::memcpy(&idx, v.data() + o + 8, 2);
                CascadeMaskIn& c = cmask_other[view][model];
                c.r1b = v[o + 11], std::memcpy(&c.r10, v.data() + o + 12, 4);
                c.e5t[idx] = {v[o + 16], v[o + 17]};
            }
            cmask_views += " view " + std::to_string(view) + ": " + std::to_string(v.size() / 40) + " shapes";
        }
    if (const auto bb = lit.engine_blocks.find(0x20400); bb != lit.engine_blocks.end() && !std::getenv("HR_CASCADE_MASK_OFF")) {
        auto it = bb->second.upper_bound(present);
        if (it != bb->second.begin()) {
            --it;
            cmask_at = it->first;
            const std::vector<uint8_t>& v = it->second;
            for (size_t o = 0; o + 40 <= v.size(); o += 40) {
                uint64_t model = 0;
                uint16_t idx = 0;
                std::memcpy(&model, v.data() + o, 8), std::memcpy(&idx, v.data() + o + 8, 2);
                CascadeMaskIn& c = cmask[model];
                c.r1b = v[o + 11], std::memcpy(&c.r10, v.data() + o + 12, 4);
                c.e5t[idx] = {v[o + 16], v[o + 17]};
                std::array<float, 4> s;
                std::memcpy(s.data(), v.data() + o + 20, 12), std::memcpy(&s[3], v.data() + o + 32, 4);
                c.sphere[idx] = s;
            }
        }
    }
    // (the per-view records VR of view 0 per model (engine block 0x20900, model_mirror.c mirror_ccs_view_record): the
    // latest present at or before this one)
    struct ViewRecordIn {
        uint8_t r1b = 0, e74 = 0;
        uint64_t r10 = 0;
        uint32_t r18 = 0;
        uint16_t h10 = 0;
    };
    std::unordered_map<uint64_t, ViewRecordIn> vrecs;
    long long vrecs_at = -1;
    if (const auto bb = lit.engine_blocks.find(0x20900); bb != lit.engine_blocks.end()) {
        auto it = bb->second.upper_bound(present);
        if (it != bb->second.begin()) {
            --it, vrecs_at = it->first;
            const std::vector<uint8_t>& v = it->second;
            {
                std::map<int, int> hist;
                for (size_t o = 0; o + 32 <= v.size(); o += 32) hist[v[o + 8]]++;
                std::string h;
                for (const auto& [k, n] : hist) h += " view " + std::to_string(k) + ": " + std::to_string(n);
                logf("hr mirror draw at present %lld: view records by the view entry's index h[[sp+0x120]]:%s", (long long)present, h.c_str());
            }
            for (size_t o = 0; o + 32 <= v.size(); o += 32) {
                if (v[o + 8] != 0) continue;
                uint64_t model = 0;
                std::memcpy(&model, v.data() + o, 8);
                ViewRecordIn& r = vrecs[model];
                r.r1b = v[o + 9], r.e74 = v[o + 10];
                std::memcpy(&r.r10, v.data() + o + 16, 8), std::memcpy(&r.r18, v.data() + o + 24, 4), std::memcpy(&r.h10, v.data() + o + 28, 2);
            }
        }
    }
    // (the variant bytes e+5 of every shape item of every model that reached 0x800a0058 in view 0 (engine block 0x20c00,
    // model_mirror.c mirror_ccs_view_record), the models whose cache is reused included)
    std::unordered_map<uint64_t, std::map<uint16_t, uint8_t>> e5s;
    struct ShapeLoop { uint8_t e4 = 0; uint16_t si_1e = 0; uint32_t e8 = 0; };
    std::unordered_map<uint64_t, std::map<uint16_t, ShapeLoop>> shape_loop;   // (the shape loop's inputs, same block)
    if (const auto bb = lit.engine_blocks.find(0x20c00); bb != lit.engine_blocks.end()) {
        auto it = bb->second.upper_bound(present);
        if (it != bb->second.begin()) {
            const std::vector<uint8_t>& v = (--it)->second;
            for (size_t o = 0; o + 24 <= v.size(); o += 24) {
                if (v[o + 10] != 0) continue;
                uint64_t model = 0;
                uint16_t sh = 0;
                std::memcpy(&model, v.data() + o, 8), std::memcpy(&sh, v.data() + o + 8, 2);
                e5s[model][sh] = v[o + 11];
                ShapeLoop& L = shape_loop[model][sh];
                L.e4 = v[o + 12], std::memcpy(&L.si_1e, v.data() + o + 14, 2), std::memcpy(&L.e8, v.data() + o + 16, 4);
            }
        }
    }
    {
        size_t n = 0, cmp = 0, bad = 0;
        for (const auto& [m, e] : e5s) {
            n += e.size();
            if (const auto cm = cmask.find(m); cm != cmask.end())
                for (const auto& [idx, et] : cm->second.e5t)
                    if (const auto f = e.find(idx); f != e.end()) cmp++, bad += f->second != et[0];
        }
        logf("hr mirror draw at present %lld: e+5 handed over for %zu models, %zu shapes; against the cascade mask records: %zu compared, %zu differ",
             (long long)present, e5s.size(), n, cmp, bad);
    }
    // (the cull inputs handed over per present (model_mirror.c; layouts there): the view loop's index inputs (block
    // 0x21500, by model), the instances' (0x21300, by record I), the instanced drawer's index inputs (0x21400, by model),
    // and the check value of view 0's instance records (0x21310, by I))
    auto latest = [&](uint32_t bank) -> const std::vector<uint8_t>* {
        const auto bb = lit.engine_blocks.find(bank);
        if (bb == lit.engine_blocks.end()) return nullptr;
        auto it = bb->second.upper_bound(present);
        return it == bb->second.begin() ? nullptr : &(--it)->second;
    };
    struct ViewIndexIn { uint32_t F, p2c; uint8_t v0; };
    std::unordered_map<uint64_t, ViewIndexIn> view_index_in;
    if (const auto* v = latest(0x21500))
        for (size_t o = 0; o + 24 <= v->size(); o += 24) {
            uint64_t m;
            ViewIndexIn x;
            std::memcpy(&m, v->data() + o, 8), std::memcpy(&x.F, v->data() + o + 8, 4), std::memcpy(&x.p2c, v->data() + o + 12, 4);
            x.v0 = (*v)[o + 16];
            view_index_in[m] = x;
        }
    std::unordered_map<uint64_t, const uint8_t*> inst_in;
    if (const auto* v = latest(0x21300))
        for (size_t o = 0; o + 48 <= v->size(); o += 48) {
            uint64_t I;
            std::memcpy(&I, v->data() + o, 8);
            inst_in[I] = v->data() + o;
        }
    std::unordered_map<uint64_t, std::pair<uint32_t, uint8_t>> inst_chk;
    if (const auto* v = latest(0x21310))
        for (size_t o = 0; o + 16 <= v->size(); o += 16) {
            uint64_t I;
            uint32_t m;
            std::memcpy(&I, v->data() + o, 8), std::memcpy(&m, v->data() + o + 8, 4);
            inst_chk[I] = {m, (*v)[o + 12]};
        }
    std::unordered_map<uint64_t, std::vector<hr::Instance::DrawerInputs>> drawer_in;
    if (const auto* v = latest(0x21400))
        for (size_t o = 0; o + 40 <= v->size(); o += 40) {
            const uint8_t* r = v->data() + o;
            uint64_t m;
            hr::Instance::DrawerInputs x;
            std::memcpy(&m, r + 8, 8), std::memcpy(&x.shape, r + 16, 2), x.pass = r[18], x.camera = r[19];
            std::memcpy(&x.draw_flags, r + 20, 4), std::memcpy(&x.path_flags, r + 24, 4), std::memcpy(&x.ctx_flags, r + 28, 4);
            x.queue = r[32], x.list0 = r[33];
            auto& d = drawer_in[m];
            bool dup = false;
            for (const auto& y : d)
                dup |= y.shape == x.shape && y.pass == x.pass && y.camera == x.camera && y.draw_flags == x.draw_flags && y.path_flags == x.path_flags &&
                       y.ctx_flags == x.ctx_flags && y.queue == x.queue && y.list0 == x.list0;
            if (!dup) d.push_back(x);
        }
    logf("hr mirror draw at present %lld: cull inputs handed over: view loop index inputs for %zu models, %zu instances (%zu check values), "
         "drawer index inputs for %zu models", (long long)present, view_index_in.size(), inst_in.size(), inst_chk.size(), drawer_in.size());
    size_t inst_matched = 0;
    auto lighting_of = [&](hr::Instance& in, uint64_t unit, bool instanced, uint64_t record) {
        if (const auto vi = view_index_in.find(unit); vi != view_index_in.end())
            in.view_index_given = true, in.view_index_F = vi->second.F, in.view_index_pass_2c = vi->second.p2c, in.view_index_view0_flags = vi->second.v0;
        if (const auto di = drawer_in.find(unit); di != drawer_in.end()) in.drawer_inputs = di->second;
        if (instanced && record) {
            in.inst_record = record;
            if (const auto ii = inst_in.find(record); ii != inst_in.end()) {
                const uint8_t* r = ii->second;
                in.inst_given = true;
                std::memcpy(in.inst_sphere, r + 16, 16), std::memcpy(&in.inst_6c, r + 32, 4), std::memcpy(&in.inst_70, r + 36, 4);
                std::memcpy(&in.inst_80, r + 40, 4), std::memcpy(&in.inst_86, r + 44, 2), std::memcpy(&in.inst_84, r + 46, 2);
            }
            inst_matched += in.inst_given;
            if (const auto ic = inst_chk.find(record); ic != inst_chk.end())
                in.inst_vis_given = true, in.inst_vis0 = ic->second.first, in.inst_lod0 = ic->second.second;
        }
        if (const auto vr = vrecs.find(unit); vr != vrecs.end()) {
            in.view_record_given = true, in.vr_1b = vr->second.r1b, in.vr_entry_74 = vr->second.e74;
            in.vr_10 = vr->second.r10, in.vr_18 = vr->second.r18, in.model_h10 = vr->second.h10;
        }
        if (const auto e5 = e5s.find(unit); e5 != e5s.end()) {
            in.cascade_e5_given = true;
            for (const auto& [idx, e] : e5->second) {
                if (idx >= 4096) continue;
                if (in.cascade_e5.size() <= idx) in.cascade_e5.resize(idx + 1, 0), in.cascade_t.resize(idx + 1, 0);
                in.cascade_e5[idx] = e;
            }
        }
        if (const auto sl = shape_loop.find(unit); sl != shape_loop.end()) {
            in.shape_loop_given = true;
            for (const auto& [idx, L] : sl->second) {
                if (idx >= 4096) continue;
                if (in.shape_e4.size() <= idx) in.shape_e4.resize(idx + 1, 0), in.shape_si_1e.resize(idx + 1, 0), in.shape_e8.resize(idx + 1, 0);
                in.shape_e4[idx] = L.e4, in.shape_si_1e[idx] = L.si_1e, in.shape_e8[idx] = L.e8;
            }
        }
        if (const auto cm = cmask.find(unit); cm != cmask.end()) {
            in.cascade_mask_given = true, in.cascade_r1b = cm->second.r1b, in.cascade_r10 = cm->second.r10;
            for (const auto& [idx, et] : cm->second.e5t) {
                if (idx >= 4096) continue;
                if (in.cascade_e5.size() <= idx) in.cascade_e5.resize(idx + 1, 0), in.cascade_t.resize(idx + 1, 0);
                in.cascade_e5[idx] = et[0], in.cascade_t[idx] = et[1];
            }
        }
        if (const auto cf = lit.cull_flags.find(unit); cf != lit.cull_flags.end()) in.cull_flags = cf->second, in.cull_flags_given = true;
        if (const auto sf = lit.shape_flags.find(unit); sf != lit.shape_flags.end()) {   // (h[unit+0x2fc], w[SI+0x54] by shape index)
            in.unit_2fc = sf->second.unit_2fc, in.shape_flags_given = true;
            in.has_instance_set = sf->second.has_instance_set;
            for (const auto& [idx, w] : sf->second.path_flags) {
                if (idx >= 4096) continue;
                if (in.path_flags.size() <= idx) in.path_flags.resize(idx + 1, ~0u), in.instanced_items.resize(idx + 1, 0);
                in.path_flags[idx] = w;
                in.instanced_items[idx] = sf->second.instanced_items.count(idx) ? 1 : 0;
            }
        }
        const auto u = lit.shape_params.find(unit);
        if (u != lit.shape_params.end()) lit_units++;
        if (u != lit.shape_params.end())
            if (const auto p6 = u->second.find(6); p6 != u->second.end() && p6->second[0]) {
                in.probe_given = true, in.probe_slot = p6->second[0], lit_slot++;
                if (const auto pt = lit.probe_points.find(in.probe_slot); pt != lit.probe_points.end())
                    std::copy(pt->second.begin(), pt->second.end(), in.probe_point), lit_point++;
                else in.probe_given = false;   // (a slot no point was stamped for this run: none)
            }
        const uint32_t idx = (uint32_t)inst.size();
        if (const auto mp = lit.material_params.find(unit); mp != lit.material_params.end()) material_params[idx] = mp->second;
        // (c4 +0x34: a pre-actor instance's stored seed, else its unit's last s0. The instance's only when the model
        // has an instance set at its cull ([model+0x48], engine-read at cull_cpu_shapes 0x8009bb80): without one
        // shape_block_lod_seed_write writes the unit's shape copies (0x800aa028), as for Land_LonLon_FenceCloth_B_*,
        // whose units the pre-actor manager hands instances for)
        const auto sfl = lit.shape_flags.find(unit);
        const bool has_set = sfl == lit.shape_flags.end() || sfl->second.has_instance_set;
        if (const auto sd = lit.instance_seed.find(record); instanced && has_set && sd != lit.instance_seed.end()) in.shape_seed = sd->second;
        else if (const auto su = lit.unit_seed.find(unit); su != lit.unit_seed.end()) in.shape_seed = su->second;
        instance_probe_slot.resize(idx + 1, 0);
        // (a pre-actor's record has a probe slot of its own)
        if (const auto ip = lit.instance_probe.find(record); instanced && ip != lit.instance_probe.end() && ip->second) {
            instance_probe_slot[idx] = ip->second;
            if (const auto pt = lit.probe_points.find(ip->second); pt != lit.probe_points.end()) {
                in.probe_given = true, in.probe_slot = ip->second;
                std::copy(pt->second.begin(), pt->second.end(), in.probe_point);
            }
        }
        const auto& key_map = instanced ? lit.instance_bake_key : lit.unit_bake_key;
        if (const auto k = key_map.find(instanced ? record : unit); k != key_map.end()) bake_keys[idx] = {k->second.first, k->second.second};
        if (instanced) {
            if (const auto b = lit.instance_bake.find(record); b != lit.instance_bake.end())
                bake_words[idx] = {b->second.w0, b->second.w1}, lit_inst_bake++;
        } else if (u != lit.shape_params.end()) {
            for (const auto& [n, w] : u->second)
                if (n != 6 && n != 7 && (w[1] == 0x02000000u || w[1] >> 30 == 2) && (w[2] == 0x02000000u || w[2] >> 30 == 2)) {
                    bake_words[idx] = {w[1], w[2]}, lit_unit_bake++;
                    break;
                }
        }
    };
    uint64_t placements = 0, missing = 0;
    std::map<std::string, uint32_t> missing_names;
    for (const hr::MirrorDrawItem& d : set) {
        placements += d.worlds.size();
        load(d.file);   // (a model whose resource was named before the worker started)
        const auto it = g->models.find(d.file);
        if (d.file.empty() || it == g->models.end() || !it->second) {
            missing += d.worlds.size(), missing_names[d.name.empty() ? "?" : d.name] += (uint32_t)d.worlds.size();
            continue;
        }
        for (size_t k = 0; k < d.worlds.size(); k++) {
            const auto& w = d.worlds[k];
            hr::Instance in;
            in.model = it->second.get();
            std::memcpy(in.world, w.data(), sizeof in.world);
            in.template_matrices = d.instanced;
            // (an instance of a pre-actor type: the main view's per-instance cull on its world sphere, as the zoo does it
            // (cull_instances_view); the draw bit is the handed-over flag bit 0, which draw_set has applied)
            // (the model sphere: the engine's [model+0x60] at the model's last cull_cpu_shapes call
            // (MirrorLighting::model_spheres, engine-computed), else hr's from its shapes (GpuModel::sphere,
            // STOPGAP(model-sphere): every shape, where cull_cpu_shapes unions the model's shape list [model+0x30]))
            if (d.instanced && k < d.rows.size()) {
                static const bool engine_sphere = std::getenv("HR_ENGINE_MODEL_SPHERE") != nullptr;   // (off by default: under test)
                const auto ms = engine_sphere ? lit.model_spheres.find(d.id) : lit.model_spheres.end();
                in.view_cull = hr::instance_world_sphere(ms != lit.model_spheres.end() ? ms->second.data() : in.model->sphere, d.rows[k].data(),
                                                         d.scales[k].data(), in.sphere);
            }
            // (the actor-info words as model_unit_actor_info_flags 0x80511b90 wrote them: Q+0x88, +0x20, +0x24)
            if (d.has_info) {
                in.unit_flags = d.info_flags | 0x801u;
                in.lod_display = d.display_radius;
                in.lod_half_diag = d.half_diagonal, in.lod_half_diag_set = d.half_diagonal > 0;
            }
            // (the unit's Q+0x40 / +0x44 as model_lod_table_write found them (MirrorUnitLod): the instance LOD choice's
            // start distance coefficient and max level distance scale)
            if (d.lod.have) in.lod_start_coef = d.lod.q40, in.lod_max_level_scale = d.lod.q44;
            // (the shape block's world offset, with h[mu+0x2fc] bit 7 (model_instance_setup: no material entry with flag 0x200,
            // hr/map.h world_offset_zero). A unit's: as model_world_matrix_set 0x802ce300 makes it, i = fcvtzs(t x C) with
            // C = [mu+0x2dc] = 0.1 (the constructor f_811c9fe0's 0x3dcccccd; no other writer) and the offset i x (1 / C). An
            // instance of a pre-actor type: actor_preactor_render_update calls model_world_matrix_set_full 0x80828170 with
            // w3 = h[mu+0x2fc] bit 7 (0x83b0bce0..0x83b0bcf4), which puts the instance's whole translation in the offset
            // (blocks-camera.md "Recipe: the shape block's world offset"). The rows keep t - offset)
            if (!hr::world_offset_zero(in.model->any_bake_cast_ao, in.model->any_priority_vr, in.unit_flags)) {
                const float T[3] = {w[3], w[7], w[11]};
                hr::world_offset_split(d.instanced, T, in.world_offset);
            }
            // (a posed model: its palette and its shapes' worlds from the bone worlds; a shape without skin weights is
            // placed by its bone's world; a skinned one by the palette alone, its shape block's world the identity (the
            // game's skinned draws in mirror_draw_14 carry only the world offset: (0, 150, 30) for Player_Child))
            if (const auto pz = posed.find(d.id); !d.instanced && pz != posed.end()) {
                const hr::ModelRes& mr = *pz->second.first;
                const auto& W = pz->second.second;
                // (skeleton_palette_block_write runs once per unit only when h[unit+0x2fc] & 0x1a00 == 0: otherwise the
                // palette block keeps what it was last written, the palette this model had then; none kept yet: computed,
                // STOPGAP(palette-skip-first))
                static std::unordered_map<uint64_t, std::vector<float>> last_palette;
                const bool skip = in.shape_flags_given && (in.unit_2fc & 0x1a00) != 0;
                if (const auto lp = last_palette.find(d.id); skip && lp != last_palette.end()) in.palette = lp->second;
                else hr::skeleton_palette(mr.skeleton, W, in.palette), last_palette[d.id] = in.palette;
                static const float ident[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
                in.shape_world.assign(12 * mr.shapes.size(), 0);
                for (size_t s = 0; s < mr.shapes.size(); s++) {
                    const hr::Shape& sh = mr.shapes[s];
                    const float* src = !sh.skin_count && sh.bone < W.size() ? W[sh.bone].data() : ident;
                    std::copy(src, src + 12, in.shape_world.begin() + 12 * s);
                }
                posed_drawn++;
            }
            lighting_of(in, d.id, d.instanced, d.instanced && k < d.records.size() ? d.records[k] : 0);
            animated_look(in, d.id);
            inst_of_unit.emplace(d.id, (uint32_t)inst.size());
            inst.push_back(in);
        }
    }
    logf("hr mirror draw at present %lld: %zu hidden shapes left out; %zu pattern textures taken, %zu not found", (long long)present, hidden_shapes,
         pattern_textures, pattern_missing);
    {
        size_t vis = 0, vis_on = 0;
        for (const hr::Instance& x : inst)
            if (x.inst_given && x.inst_vis_given) vis++, vis_on += x.inst_vis0 != 0;
        logf("hr mirror draw at present %lld: instance cull inputs taken by %zu instances; %zu with the check value (%zu visible in view 0)",
             (long long)present, inst_matched, vis, vis_on);
    }
    logf("hr mirror draw at present %lld: lighting handed over: %zu units with shape params (%llu writes), %zu probe points "
         "(%llu stamps), %zu instance bakes (%llu writes); %u instances of a unit with params, %u with a probe slot, %u with "
         "its point, %u unit bake words, %u instance bake words; stream positions bake %s (%.6g, %.6g, %.6g), probes %s (%.6g, %.6g, %.6g)",
         (long long)present, lit.shape_params.size(), (unsigned long long)lit.shape_param_calls, lit.probe_points.size(),
         (unsigned long long)lit.probe_point_calls, lit.instance_bake.size(), (unsigned long long)lit.instance_bake_calls,
         lit_units, lit_slot, lit_point, lit_unit_bake, lit_inst_bake, lit.have_position[0] ? "taken" : "none", lit.position[0][0],
         lit.position[0][1], lit.position[0][2], lit.have_position[1] ? "taken" : "none", lit.position[1][0], lit.position[1][1],
         lit.position[1][2]);
    // (the per-material parameters game logic set (MirrorLighting::material_params): logged for the player's models)
    {
        size_t p88 = 0, flag = 0, flag88 = 0;   // (p_world_wind_affect_ratio, param 88: model_component_calc's by-name writes)
        std::map<uint64_t, std::string> names;
        for (const hr::MirrorDrawItem& d : set) names[d.id] = d.name;
        std::string with;
        for (const auto& [unit, by] : lit.material_params) {
            bool has = false;
            for (const auto& [mp, v] : by) has |= mp.second == 88;
            p88 += has;
            if (has) {
                const auto n = names.find(unit);
                char t[160];
                std::snprintf(t, sizeof t, " %#llx:%s", (unsigned long long)unit, n == names.end() ? "(not in the set)" : n->second.c_str());
                if (with.size() < 4000) with += t;
            }
        }
        if (std::getenv("HR_PROBE_AT")) logf("hr mirror draw at present %lld: param 88 units:%s", (long long)present, with.c_str());
        for (const hr::MirrorDrawItem& d : set)
            if (d.name.find("FlagEmblem") != std::string::npos) {
                flag++;
                if (const auto m = lit.material_params.find(d.id); m != lit.material_params.end())
                    for (const auto& [mp, v] : m->second) flag88 += mp.second == 88;
            }
        logf("hr mirror draw at present %lld: material params: %zu units (%llu writes), %zu with param 88; FlagEmblem draws %zu, param-88 entries %zu",
             (long long)present, lit.material_params.size(), (unsigned long long)lit.material_param_calls, p88, flag, flag88);
    }
    for (const hr::MirrorDrawItem& d : set) {
        if (d.name.find("Player") == std::string::npos && d.name.find("FlagEmblem") == std::string::npos) continue;
        const auto mp = lit.material_params.find(d.id);
        if (mp == lit.material_params.end()) {
            logf("hr mirror draw: material params of %s %#llx: none", d.name.c_str(), (unsigned long long)d.id);
            continue;
        }
        for (const auto& [k, v] : mp->second) {
            std::string hex;
            float f[4] = {};
            std::memcpy(f, v.data(), std::min<size_t>(v.size(), 16));
            char buf[160];
            std::snprintf(buf, sizeof buf, "(%g, %g, %g, %g)", f[0], f[1], f[2], f[3]);
            for (uint8_t c : v) {
                char h[4];
                std::snprintf(h, sizeof h, "%02x", c);
                hex += h;
            }
            logf("hr mirror draw: material param of %s %#llx: material %u param %u: %s %s", d.name.c_str(), (unsigned long long)d.id, k.first,
                 k.second, hex.c_str(), buf);
        }
    }
    {
        const hr::MirrorFoliage& fo = job.foliage;
        std::string fl;
        for (uint8_t c : fo.flags) {
            char h[4];
            std::snprintf(h, sizeof h, "%02x", c);
            fl += h;
        }
        logf("hr mirror draw at present %lld: foliage: scene %s (\"%s\" \"%s\" \"%s\", bits %#x); %llu frames; wind %g %g %g %g %g %g %g %g; "
             "step %g; flags %s", (long long)present, fo.have_scene ? "taken" : "none", fo.names[0].c_str(), fo.names[1].c_str(),
             fo.names[2].c_str(), fo.kind_bits, (unsigned long long)fo.frames, fo.wind[0], fo.wind[1], fo.wind[2], fo.wind[3], fo.wind[4],
             fo.wind[5], fo.wind[6], fo.wind[7], fo.step, fl.c_str());
    }
    logf("hr mirror draw at present %lld: %llu posed models drawn with their handed-over pose", (long long)present,
         (unsigned long long)posed_drawn);
    // (the terrain: the tera scenes the game loaded (tera_scene_load_tscb's name: TerrainArc/<scene>), their tiles chosen
    // for the LOD centre the scene's view 0 took in its last update (the centre setter f_80b0df00); without one, the
    // main camera's eye. A scene stands where its actor does (tera_scene_game_setup: the scene's offset). Its baked
    // light files are the ones its component names
    if (!job.terrain.empty()) {
        std::vector<hr::TerrainScene> ts;
        std::string names, scales;
        float centre[3];
        std::memcpy(centre, cam.eye, sizeof centre);
        const char* centre_from = "the camera's eye (no centre taken)";
        for (const hr::MirrorTerrainScene& m : job.terrain) {
            std::string s = m.path;
            if (const size_t k = s.rfind('/'); k != std::string::npos) s = s.substr(k + 1);
            if (const size_t k = s.find('.'); k != std::string::npos) s = s.substr(0, k);
            if (s.empty()) continue;
            hr::TerrainScene t;
            t.scene = s;
            std::copy(m.offset.begin(), m.offset.end(), t.offset);
            if (m.placed) t.bake_variant = m.bake_variant;
            ts.push_back(t);
            names += " " + s;
            for (const auto& [v, f] : m.lod_scale) scales += " " + s + "/" + std::to_string(v) + "=" + std::to_string(f);
            if (const auto c = m.centre.find(0); c != m.centre.end() && ts.size() == 1)
                std::memcpy(centre, c->second.data(), sizeof centre), centre_from = "the centre view 0 took";
        }
        hr::TerrainOptions to;
        std::memcpy(to.eye, centre, sizeof to.eye);
        logf("hr mirror draw at present %lld: terrain LOD centre %.6g %.6g %.6g from %s (camera eye %.6g %.6g %.6g)", (long long)present,
             centre[0], centre[1], centre[2], centre_from, cam.eye[0], cam.eye[1], cam.eye[2]);
        to.depth_passes = true;
        // (the main view's visibility test with the handed-over camera's frustum)
        to.frustum_test = true;
        to.frustum = hr::terrain_frustum(cam.view, cam.fovy, cam.aspect, cam.near_, cam.far_, cam.offset);
        hr::TerrainStats st;
        std::string terr_error;
        if (!hr::load_terrain(*g->dev, g->renderer.pool(), g->renderer.programs(), *g->assets, ts, to, g->terrain, st, terr_error))
            logf("hr mirror draw at present %lld: terrain:%s not loaded: %s", (long long)present, names.c_str(), terr_error.c_str());
        else {
            for (const std::string& n : st.notes) logf("hr mirror draw: terrain: %s", n.c_str());
            logf("hr mirror draw at present %lld: terrain:%s: %u scenes, %u tiles (%u LOD 0, %u on the 16 grid; %u outside the frustum), %u tile textures; "
                 "LOD scales:%s",
                 (long long)present, names.c_str(), st.scenes, st.tiles, st.lod0, st.grid16, st.culled, st.textures, scales.empty() ? " none" : scales.c_str());
            hr::Instance in;
            in.model = &g->terrain;
            in.static_cascade_skip = true;   // (as the zoo without --bakeable-cascades: the terrain is not in the game's cascades)
            inst.push_back(in);
        }
    }
    hr::BlankScene scene;
    scene.frame_objs = &job.frame_objects;   // (N5: the cull's objects at every present)
    scene.material_params = material_params;   // (the c5 writer's game-logic parameters, MirrorLighting::material_params)
    logf("hr mirror draw at present %lld: seeds: %zu units, %zu instance records; clocks %s (%g/%g %g/%g %g/%g %g/%g)", (long long)present,
         lit.unit_seed.size(), lit.instance_seed.size(), lit.have_clocks ? "handed over" : "none", lit.clocks[1], lit.clocks[0], lit.clocks[3],
         lit.clocks[2], lit.clocks[5], lit.clocks[4], lit.clocks[7], lit.clocks[6]);
    // (the held block of this present, else the latest before it; null: none)
    auto engine_block_at = [&](uint32_t bank, long long& at) -> const std::vector<uint8_t>* {
        const auto bb = lit.engine_blocks.find(bank);
        if (bb == lit.engine_blocks.end()) return nullptr;
        auto it = bb->second.upper_bound(present);
        if (it == bb->second.begin()) return nullptr;
        --it;
        at = it->first;
        return &it->second;
    };
    // (the terrain's Ground stage per hr layer (SceneInputs::TerrainSelection, drawn by hr/terrain_records.h), from the
    // engine blocks of model_mirror.c's terrain hand-over (layouts there): the stage 0x22200 | slot (its nodes and extra
    // slots read as input; its records, seams and post block the check values of hr's selection), the pass inputs
    // 0x21100 | pass byte, the ports' inputs (mask call, select entry, binds). hr computes the selection and the record
    // mask (hr/terrain_port.h, N7); the engine's mask 0x24000 | ... is their check value, taken when it agrees with the
    // stage. Layers as pass_cull: depth (camera 0, pass 2), colour (camera 0, pass 0), cascades 0..2 (cameras 5..7, pass
    // 8))
    {
        // (cube: pass 7, the env cube face's: its mask 0x22d00 | slot << 4 | tera view and mask inputs 0x22c00 | ...,
        // the camera in the mask)
        struct Want { int layer; uint32_t camera, pass; bool cube = false; };
        const Want wants[] = {{hr::SceneInputs::kPassCullDepth, 0, hr::SLOT_ZPREPASS}, {hr::SceneInputs::kPassCullColour, 0, hr::SLOT_MATERIAL},
                              {0, 5, hr::SLOT_DEPTHSHADOW}, {1, 6, hr::SLOT_DEPTHSHADOW}, {2, 7, hr::SLOT_DEPTHSHADOW},
                              {hr::SceneInputs::kPassCullCube, 0, hr::SLOT_CUBEMAP, true}};
        std::string tl;
        for (const Want& w : wants) {
            long long at_pass = 0, at_mask = 0, at_stage = 0;
            const std::vector<uint8_t>* pb = engine_block_at(0x21100 | w.pass, at_pass);
            if (!pb || pb->size() < 48) continue;
            uint32_t tv = 0, pcam = 0;
            std::memcpy(&tv, pb->data(), 4), std::memcpy(&pcam, pb->data() + 4, 4);
            // (one selection per stage slot of the present: several stages share a tera view (Death Mountain: two), so the
            // stage 0x22200 | slot, its mask 0x24000 | slot << 8 | camera << 4 | tera view and mask inputs 0x25000 | ...)
            for (uint32_t slot = 0; slot < 8; slot++) {
            const std::vector<uint8_t>* sb = engine_block_at(0x22200 | slot, at_stage);
            if (!sb || at_stage != present) continue;   // (a stage block of another present is a wrong input)
            const uint32_t ct = slot << 8 | (w.camera & 0xf) << 4 | (tv & 0xf);
            const uint32_t mask_key = w.cube ? 0x22d00 | slot << 4 | (tv & 0xf) : 0x24000 | ct;
            const uint32_t mask_in_key = w.cube ? 0x22c00 | slot << 4 | (tv & 0xf) : 0x25000 | ct;
            if (sb->size() < 40 + 0x1cc) continue;
            uint32_t sh[8], mh[6] = {};
            std::memcpy(sh, sb->data() + 8, 32);
            const uint32_t n = sh[0], nz = sh[1], nx = sh[2], nn = sh[3], ne = sh[4];
            const size_t need = 40 + 0x1cc + (size_t)n * 0x88 + (size_t)(nz + nx) * 0x28 + (size_t)nn * 28 + ne;
            if (sb->size() < need) {
                tl += " [layer " + std::to_string(w.layer) + ": stage block short]";
                continue;
            }
            // (the engine's mask, the check value: of the same present and stage)
            const std::vector<uint8_t>* mb = engine_block_at(mask_key, at_mask);
            if (mb && at_mask != at_stage) mb = nullptr;
            if (mb && mb->size() >= 32) std::memcpy(mh, mb->data() + 8, 24);
            if (mb && (mb->size() < 32 || std::memcmp(sb->data(), mb->data(), 8) != 0 || mh[3] != n || mb->size() < 32 + mh[4])) {
                tl += " [layer " + std::to_string(w.layer) + ": stage and engine mask disagree: no check mask]";
                mb = nullptr;
            }
            hr::SceneInputs::TerrainSelection sel;
            sel.present = at_stage;
            const uint8_t* q = sb->data() + 40;
            std::memcpy(sel.post, q, sizeof sel.post), q += 0x1cc;
            sel.records.resize(n);
            for (uint32_t i = 0; i < n; i++, q += 0x88) std::memcpy(&sel.records[i].guest, q, 8), std::memcpy(sel.records[i].bytes, q + 8, 0x80);
            sel.seams_z.resize(nz), sel.seams_x.resize(nx);
            for (uint32_t i = 0; i < nz; i++, q += 0x28) std::memcpy(sel.seams_z[i].bytes, q + 8, 0x20);
            for (uint32_t i = 0; i < nx; i++, q += 0x28) std::memcpy(sel.seams_x[i].bytes, q + 8, 0x20);
            sel.nodes.resize(nn);
            for (uint32_t i = 0; i < nn; i++, q += 28) {
                auto& nd = sel.nodes[i];
                uint32_t ready = 0;
                std::memcpy(&nd.guest, q, 8), std::memcpy(&nd.parent, q + 8, 8), nd.bits = q[16];
                std::memcpy(&nd.resource_mask, q + 20, 4), std::memcpy(&ready, q + 24, 4);
                for (int j = 0, c = std::popcount(nd.resource_mask); j < c; j++) nd.ready.push_back((uint8_t)(ready >> j & 1));
            }
            sel.extra_slots.assign(q, q + ne);
            sel.record_block_size = sh[5], sel.seam_block_size = sh[6];
            if (mb) {
                sel.engine_mask_given = true;
                sel.mask.assign((mh[4] + 7) / 8, 0);
                std::memcpy(sel.mask.data(), mb->data() + 32, mh[4]);
            }
            const uint8_t* p8 = pb->data();
            sel.pass = (uint8_t)w.pass, sel.scene_flags_21 = p8[8], sel.cascades_disabled = p8[9] & 1;
            sel.pass_drawn = at_pass == present;
            std::memcpy(&sel.resolution, p8 + 12, 4), std::memcpy(sel.mesh_index_count, p8 + 16, 24);
            uint32_t gate_on = 0, gate_zero = 0;
            std::memcpy(&gate_on, p8 + 40, 4), std::memcpy(&gate_zero, p8 + 44, 4);
            char t[400];
            std::snprintf(t, sizeof t, " [layer %d: pass %u camera %u tera view %u (presents %lld / %lld): %u records, %u + %u seams, %u nodes, %u extra; "
                          "engine mask %s; scene +0x21 %#x, cascades disabled %u, resolution %u (default vfunc %u), draws gated on %u / off %u; "
                          "stage slot %u]",
                          w.layer, w.pass, w.camera, tv, at_stage, at_pass, n, nz, nx, nn, ne, sel.engine_mask_given ? "given" : "absent",
                          sel.scene_flags_21, (unsigned)sel.cascades_disabled, sel.resolution, (unsigned)p8[10], gate_on, gate_zero, slot);
            tl += t;
            // (the ports' inputs (model_mirror.c's EB_TERA_MASK_IN / EB_TERA_SELECT_IN, layouts there): the mask call's
            // arguments 0x25000 | slot << 8 | camera << 4 | tera view (pass 7: 0x22c00 | slot << 4 | tera view) from the
            // stage's present, the select's entry snapshot 0x21d00 | k whose S is the stage block's, from the same present)
            long long at_mi = 0;
            const std::vector<uint8_t>* mi = engine_block_at(mask_in_key, at_mi);
            if (mi && at_mi == at_stage && mi->size() >= 48 + 0x270 + 4 && std::memcmp(mi->data() + 40, sb->data(), 8) == 0) {
                auto& in = sel.mask_in;
                const uint8_t* r = mi->data();
                const uint8_t* end = r + mi->size();
                uint32_t h[4];
                std::memcpy(h, r, 16), std::memcpy(&in.far_override, r + 16, 4);
                in.tera_view = h[0], in.camera_index = h[1], in.mask_records = h[2], in.deformable_group = h[3];
                in.cascade_pass = r[20] != 0, in.occluder = r[21] != 0;
                uint64_t x5 = 0, main_o = 0;
                std::memcpy(&x5, r + 24, 8), std::memcpy(&main_o, r + 32, 8);
                bool ok = true;
                if (r[21] && !r[22]) {
                    std::snprintf(t, sizeof t, " [layer %d: the mask call's occluder %#llx is not the main view's O %#llx: mask inputs not taken]",
                                  w.layer, (unsigned long long)x5, (unsigned long long)main_o);
                    tl += t, ok = false;
                }
                const uint8_t* c = r + 48;
                std::memcpy(in.camera, c, 0x270), c += 0x270;
                uint32_t nd = 0;
                std::memcpy(&nd, c, 4), c += 4;
                if (c + (size_t)nd * 16 > end) ok = false;
                for (uint32_t i = 0; ok && i < nd; i++, c += 16) {
                    hr::SceneInputs::TerrainSelection::MaskInputs::Deformable d;
                    d.group = c[0], std::memcpy(&d.height_lo, c + 4, 4), std::memcpy(&d.height_hi, c + 8, 4), std::memcpy(&d.flags, c + 12, 4);
                    in.deformables.push_back(d);
                }
                if (ok && r[23]) {
                    uint32_t nv = 0;
                    if (c + 12 > end) ok = false;
                    else {
                        in.cascade_enabled_4e0 = c[0], in.cascade_enabled_a40 = c[1], in.cascade_flags_19f8 = c[2];
                        std::memcpy(&in.cascade_view_mask, c + 4, 4), std::memcpy(&nv, c + 8, 4), c += 12;
                    }
                    for (uint32_t v = 0; ok && v < nv; v++) {
                        uint32_t nc = 0;
                        if (c + 4 > end) { ok = false; break; }
                        std::memcpy(&nc, c, 4), c += 4;
                        if (c + (size_t)nc * (4 + 24 * 16) > end) { ok = false; break; }
                        auto& cv = in.cascade_views.emplace_back();
                        cv.cascades.resize(nc);
                        for (uint32_t k = 0; k < nc; k++, c += 4 + 24 * 16)
                            std::memcpy(&cv.cascades[k].plane_count, c, 4), std::memcpy(cv.cascades[k].planes, c + 4, 24 * 16);
                    }
                }
                in.given = ok;
            }
            uint64_t stage_s = 0;
            std::memcpy(&stage_s, sb->data(), 8);
            for (uint32_t k = 0; k < 16 && !sel.select_in.given; k++) {
                long long at_si = 0;
                const std::vector<uint8_t>* si = engine_block_at(0x21d00 | k, at_si);
                if (!si || at_si != at_stage || si->size() < 8) continue;
                uint64_t s0 = 0;
                std::memcpy(&s0, si->data(), 8);
                if (s0 != stage_s) continue;
                if (si->size() >= 16) {   // (the stage's TeraScene T and its tscb load's name)
                    std::memcpy(&sel.scene_guest, si->data() + 8, 8);
                    for (const hr::MirrorTerrainScene& m : job.terrain)
                        if (m.id == sel.scene_guest) sel.scene_path = m.path;
                }
                std::string why;
                if (!parse_tera_select_inputs(*si, sel.select_in, why)) {
                    std::snprintf(t, sizeof t, " [layer %d: select inputs block 0x%x: %s]", w.layer, 0x21d00 | k, why.c_str());
                    tl += t;
                }
            }
            // (the drawer's texture slot inputs 0x22e00 | pass (model_mirror.c mirror_tera_binds, layout there): this
            // stage's records, from the compared present)
            {
                long long at_b = 0;
                const std::vector<uint8_t>* bb = engine_block_at(0x22e00 | w.pass, at_b);
                for (size_t o = 0; bb && at_b == present && o + 76 <= bb->size();) {
                    const uint8_t* r = bb->data() + o;
                    uint32_t ns = 0;
                    std::memcpy(&ns, r + 72, 4);
                    if (ns > 32 || o + 76 + 8 * (size_t)ns > bb->size()) break;
                    uint64_t S = 0;
                    std::memcpy(&S, r + 16, 8);
                    if (S == stage_s) {
                        hr::SceneInputs::TerrainSelection::Binds b;
                        std::memcpy(&b.unit, r, 8), std::memcpy(&b.program, r + 8, 8), std::memcpy(&b.m, r + 28, 4), std::memcpy(b.words, r + 32, 36);
                        b.kind_c40 = r[68], b.kind_c48 = r[69], b.kind_c38 = r[70];
                        for (uint32_t i = 0; i < ns; i++) {
                            auto& sm = b.samplers.emplace_back();
                            std::memcpy(&sm.location, r + 76 + 8 * i, 4), sm.texture_slot = r[76 + 8 * i + 4];
                        }
                        sel.binds.push_back(std::move(b));
                    }
                    o += 76 + 8 * (size_t)ns;
                }
            }
            std::snprintf(t, sizeof t, " [layer %d port inputs: mask %s, select %s (%zu nodes); scene %#llx \"%s\"; %zu binds records]", w.layer,
                          sel.mask_in.given ? "given" : "absent", sel.select_in.given ? "given" : "absent", sel.select_in.nodes.size(),
                          (unsigned long long)sel.scene_guest, sel.scene_path.c_str(), sel.binds.size());
            tl += t;
            scene.terrain_selections[w.layer].push_back(std::move(sel));
            }
        }
        if (!tl.empty()) logf("hr mirror draw at present %lld: terrain selection handed over:%s", (long long)present, tl.c_str());
    }
    // (the engine-computed c3 / c6 (MirrorLighting::engine_blocks): the ones engine_block_lag presents before this
    // one; every present held is logged with c3 m3 (+0x140) and c6 +0x2a8 (the wind clock))
    // (the render jobs' draw flags and camera cull volumes (engine blocks 0x40000000 | pass byte << 16 | k << 8 | w21,
    // model_mirror.c mirror_rjr_cull) of the fence's present: logged, and each hr layer takes the job of its camera slot
    // and pass byte, below)
    {
        std::string jl;
        for (const auto& [bank, by] : lit.engine_blocks) {
            if (bank < 0x40000000u) continue;
            if (const char* d = std::getenv("HR_ENGINE_BLOCK_DUMP"); d && *d)   // (a diagnostic: every held job volume)
                for (const auto& [pr, bb] : by) {
                    char fn[512];
                    std::snprintf(fn, sizeof fn, "%s/c%x_%lld.bin", d, bank, pr);
                    if (FILE* f = std::fopen(fn, "wb")) std::fwrite(bb.data(), 1, bb.size(), f), std::fclose(f);
                }
            const auto it = by.find(present);
            if (it == by.end() || it->second.size() < 0xf8) continue;
            const uint8_t* b = it->second.data();
            hr::PassCull pc;
            pc.w21 = bank & 0xff;
            std::memcpy(&pc.volume.min, b, 16), std::memcpy(&pc.volume.max, b + 0x10, 16);
            for (int k = 0; k < 6; k++) std::memcpy(&pc.volume.planes[k].normal, b + 0x20 + 0x20 * k, 16), std::memcpy(&pc.volume.planes[k].d, b + 0x30 + 0x20 * k, 4);
            std::memcpy(&pc.volume.planeCount, b + 0xe0, 4), std::memcpy(&pc.volume.testBox, b + 0xe4, 4);
            uint64_t key = 0, P = 0, pflags = 0;
            uint32_t kw[3] = {0, 0, 0};
            std::memcpy(&key, b + 0xe8, 8), std::memcpy(&P, b + 0xf0, 8);
            if (it->second.size() >= 0x118) std::memcpy(kw, b + 0xf8, 12), std::memcpy(&pflags, b + 0x104, 8);
            const uint32_t pass_byte = (bank >> 16) & 0xff;
            if (it->second.size() >= 0x118 + 0x178 + hr::PassCull::kJobInputsSize)   // (the context setup's inputs)
                pc.job_inputs.assign(b + 0x118 + 0x178, b + 0x118 + 0x178 + hr::PassCull::kJobInputsSize);
            char t[200];
            // (at the compared present the draw context's 0x178 bytes follow (DrawContext, as the
            // context setup 0x80085560..0x80085ba8 leaves it; model_mirror.c s_rjr_ctx): "ctx" marks them)
            std::snprintf(t, sizeof t, " [k %u pass %#x w21 %#x view slot %u word %#llx planes %d box %d%s]", (bank >> 8) & 0xff, pass_byte, bank & 0xff, kw[0],
                          (unsigned long long)pflags, pc.volume.planeCount, (int)pc.volume.testBox, it->second.size() >= 0x118 + 0x178 ? " ctx" : "");
            if (jl.size() < 3000) jl += t;
            if (((bank >> 8) & 0xff) == 0) {
                std::string pl;
                for (int k = 0; k < 6; k++) {
                    char u[96];
                    std::snprintf(u, sizeof u, " (%g %g %g %g | %g)", pc.volume.planes[k].normal.x, pc.volume.planes[k].normal.y, pc.volume.planes[k].normal.z, pc.volume.planes[k].normal.w, pc.volume.planes[k].d);
                    pl += u;
                }
                logf("hr mirror draw at present %lld: job k 0 w21 %#x volume min %g %g %g max %g %g %g planes%s", (long long)present, pc.w21, pc.volume.min.x, pc.volume.min.y,
                     pc.volume.min.z, pc.volume.max.x, pc.volume.max.y, pc.volume.max.z, pl.c_str());
            }
            scene.job_culls[bank] = pc;   // (N8's check values, by key)
            const int slot = (int)((bank >> 8) & 0xff);
            // (each hr layer takes its own render job, by the job's camera slot k (its draw context's view index +0x63) and
            // pass byte (+0x39, PassSlot): slot 0 pass 2 (SLOT_ZPREPASS) the depth prepass, pass 0 (SLOT_MATERIAL) the
            // colour pass, pass 7 (SLOT_CUBEMAP) the cube faces; slots 5, 6, 7 pass 8 (SLOT_DEPTHSHADOW) the cascade
            // layers 0, 1, 2 (the cascade's camera record k = 5 + i))
            if (!std::getenv("HR_PASS_CULL_OFF") && slot == kMainCameraSlot) {
                if (pass_byte == hr::SLOT_ZPREPASS) scene.pass_culls[hr::SceneInputs::kPassCullDepth] = pc;
                if (pass_byte == hr::SLOT_MATERIAL) scene.pass_culls[hr::SceneInputs::kPassCullColour] = pc;
                if (pass_byte == hr::SLOT_CUBEMAP) scene.pass_culls[hr::SceneInputs::kPassCullCube] = pc;
            }
            if (!std::getenv("HR_PASS_CULL_OFF") && !std::getenv("HR_CASCADE_CULL_OFF") && pass_byte == hr::SLOT_DEPTHSHADOW && slot >= kFirstCascadeSlot && slot < kFirstCascadeSlot + 3) {   // (HR_CASCADE_CULL_OFF: an A/B)
                const int layer = slot - kFirstCascadeSlot;
                scene.pass_culls[layer] = pc;
            }
        }
        std::string hp;
        for (const auto& [bank, by] : lit.engine_blocks)
            if (bank >= 0x40000000u && hp.size() < 600) {
                char t[48];
                std::snprintf(t, sizeof t, " %#x:", bank);
                hp += t;
                for (const auto& [pr, bb] : by) hp += " " + std::to_string(pr);
            }
        {
            std::string cl;
            for (const auto& [layer, p] : scene.pass_culls) {
                char t[64];
                std::snprintf(t, sizeof t, " [layer %d w21 %#x]", layer, p.w21);
                cl += t;
            }
            logf("hr mirror draw at present %lld: pass culls:%s", (long long)present, cl.c_str());
        }
        logf("hr mirror draw at present %lld: render jobs' culls:%s; held:%s", (long long)present, jl.empty() ? " none" : jl.c_str(), hp.c_str());
    }
    {   // (the m23 grid at depth_grid_camera_write (engine block 0x23300 | view, model_mirror.c mirror_grid_m23): a check
        // value, at the present and tied to that present's occluder build only)
        std::string gl;
        for (uint32_t v = 0; v < 0x100; v++) {
            const auto it = lit.engine_blocks.find(EB_GRID_M23 | v);
            if (it == lit.engine_blocks.end()) continue;
            const auto b = it->second.find(present);
            if (b == it->second.end() || b->second.size() != 32 + 0x2420) {
                gl += " [view " + std::to_string(v) + ": none at the present]";
                continue;
            }
            uint32_t tied = 0;
            std::memcpy(&tied, b->second.data() + 28, 4);
            if (tied) scene.engine_grid_m23[v].assign(b->second.begin() + 32, b->second.end());
            gl += " [view " + std::to_string(v) + (tied ? ": tied to the build]" : ": NOT TIED to the build, not taken]");
        }
        logf("hr mirror draw at present %lld: m23 grids at depth_grid_camera_write (check values):%s", (long long)present, gl.empty() ? " none" : gl.c_str());
        // (the foliage's AglOcclusionDepthData (engine block 0x21b00: R's cpu bytes as vegetation_mesh_placement found them)
        // at +0x1550 against view 0's m23 grid of the same present: whether the 0x23300 block is the data the dispatches bind)
        const auto fs = lit.engine_blocks.find(0x21b00);
        const auto mg = lit.engine_blocks.find(EB_GRID_M23);
        if (fs != lit.engine_blocks.end() && mg != lit.engine_blocks.end()) {
            std::string fl;
            for (const auto& [pr, fb] : fs->second) {
                const auto g = mg->second.find(pr);
                if (g == mg->second.end() || fb.size() < 0x48 + 0x90 || g->second.size() != 32 + 0x2420) continue;
                uint32_t n = 0;
                std::memcpy(&n, fb.data() + 0x34, 4);
                if (n < 0x1550 + 0x2420 || fb.size() < 0x48 + 0x90 + (size_t)n) {
                    fl += " [present " + std::to_string(pr) + ": the block's bytes are " + std::to_string(n) + "]";
                    continue;
                }
                const uint8_t* a = fb.data() + 0x48 + 0x90 + 0x1550;
                const uint8_t* m = g->second.data() + 32;
                size_t diff = 0, first = ~size_t(0);
                for (size_t w = 0; w < 0x2420; w += 4)
                    if (std::memcmp(a + w, m + w, 4)) diff++, first = std::min(first, w);
                fl += " [present " + std::to_string(pr) + ": " + std::to_string(diff) + " words differ" + (diff ? " (first +" + std::to_string(first) + ")" : "") + "]";
            }
            logf("hr mirror draw at present %lld: AglOcclusionDepthData +0x1550 against the m23 grid (0x23300, view 0):%s", (long long)present,
                 fl.empty() ? " no common present" : fl.c_str());
        }
    }
    {   // (the view slots' own context copies (engine block 0x23200 | k, model_mirror.c mirror_view_slot_c3): check values,
        // the newest at or before the present)
        std::string vl;
        for (uint32_t k = 0; k < 0x40; k++) {
            long long at = -1;
            const std::vector<uint8_t>* b = engine_block_at(EB_VIEW_SLOT_C3 | k, at);
            if (!b) continue;
            scene.engine_view_slot_c3[k] = *b;
            vl += " [slot " + std::to_string(k) + ": present " + std::to_string(at) + ", " + std::to_string(b->size()) + " bytes]";
        }
        logf("hr mirror draw at present %lld: view slots' own c3 (check values):%s", (long long)present, vl.empty() ? " none" : vl.c_str());
    }
    {   // (the other views' c3 (engine block 0x21a00 | b[E+8], model_mirror.c c3_block), with the main view's lag)
        std::string vl;
        for (const auto& [bank, by] : lit.engine_blocks) {
            if (bank < 0x21a01 || bank > 0x21aff) continue;
            const long long want = present - engine_block_lag(3);
            const auto it = by.find(want);
            if (it != by.end()) scene.engine_c3_view[bank & 0xff] = it->second;
            char t[96];
            std::snprintf(t, sizeof t, " [view %u: %zu presents held, %s]", bank & 0xff, by.size(),
                          it != by.end() ? (std::to_string(it->second.size()) + " bytes taken").c_str() : "none at the lag");
            vl += t;
        }
        if (!vl.empty()) logf("hr mirror draw at present %lld: other views' c3:%s", (long long)present, vl.c_str());
    }
    // (every received id against the registry (hrhost/engine_blocks.h): an id no entry holds is named loudly and not taken)
    for (const auto& [bank, by] : lit.engine_blocks)
        if (!eb_find(bank)) logf("hr mirror draw at present %lld: ENGINE BLOCK %#x IS NOT IN THE REGISTRY (hrhost/engine_blocks.h): not taken", (long long)present, bank);
    for (const auto& [bank, by] : lit.engine_blocks) {
        if (bank != 3 && bank != 6) continue;   // (the c-blocks below 0x10000 by their ids)
        std::string sl;
        for (const auto& [pr, b] : by) {
            float v = 0;
            const size_t o = bank == 3 ? 0x140 : bank == 6 ? 0x2a8 - 0x1f0 : 0x6a0;
            if (b.size() >= o + 4) std::memcpy(&v, b.data() + o, 4);
            char t[64];
            std::snprintf(t, sizeof t, " %lld:%.6g", pr, v);
            sl += t;
        }
        logf("hr mirror draw at present %lld: engine c%u held (present:%s):%s", (long long)present, bank, bank == 3 ? "m3.x" : "c6 +0x2a8",
             sl.c_str());
        const long long want = present - engine_block_lag(bank);
        if (const auto it = by.find(want); it != by.end()) {
            if (bank == 3) scene.engine_c3 = it->second;
            else if (bank == 6) scene.engine_c6 = it->second;   // (with EB_ENV_UPDATE_IN, below: the check value)
        }
        if (const char* d = std::getenv("HR_ENGINE_BLOCK_DUMP"); d && *d) {   // (a diagnostic: every held block to <dir>/c<bank>_<present>.bin)
            for (const auto& [pr, bb] : by) {
                char fn[512];
                std::snprintf(fn, sizeof fn, "%s/c%u_%lld.bin", d, bank, pr);
                if (FILE* f = std::fopen(fn, "wb")) std::fwrite(bb.data(), 1, bb.size(), f), std::fclose(f);
            }
        }
    }
    // (N3: scene_env_procedural_update's inputs at block 6's lag (EB_ENV_UPDATE_IN, model_mirror.c mirror_env_*): hr runs
    // libs gsys::UpdateSceneEnv on them every present (BlankScene::environment, hr/env_port.h); block 6 of the same
    // present is then its check value, and the item without a handover)
    if (const auto eb = lit.engine_blocks.find(EB_ENV_UPDATE_IN); eb != lit.engine_blocks.end()) {
        const long long want = present - engine_block_lag(6);
        if (const auto it = eb->second.find(want); it != eb->second.end()) {
            std::string why;
            scene.env_handover = hr::env_handover_from_block(it->second.data(), it->second.size(), want, why);
            if (!scene.env_handover)
                logf("hr mirror draw at present %lld: env update hand-over of present %lld NOT TAKEN (%s): the engine's item (block 6)", (long long)present, want, why.c_str());
        } else
            logf("hr mirror draw at present %lld: no env update hand-over of present %lld: the engine's item (block 6)", (long long)present, want);
    }
    // (N2: the main view's c3 camera members from hr's camera (hr/view_camera_port.h): the record from job.camera with the
    // engine record's registration fields (EB_VIEW_CAMERA_IN at this present), the members written by libs; they replace
    // engine_c3's. Checked against the engine's record and block 3, word by word)
    {
        long long at = -1;
        const std::vector<uint8_t>* b = engine_block_at(EB_VIEW_CAMERA_IN, at);
        hr::ViewCameraInputs in;
        if (!b || !in.parse(b->data(), b->size()) || !job.have_camera || !job.camera.has_view || !job.camera.has_projection)
            logf("hr mirror draw at present %lld: c3 camera members: NOT TAKEN (%s): the engine's", (long long)present,
                 !b ? "no EB_VIEW_CAMERA_IN" : !job.have_camera ? "no camera" : "malformed");
        else {
            agl::ViewCamera view;
            hr::view_camera_record(job.camera, in, view);
            scene.view_camera_c3 = hr::view_camera_c3(view, in, scene.engine_c3.empty() ? size_t(0x3500) : scene.engine_c3.size());
            std::string summary;
            const std::string bad = hr::view_camera_check(view, in.engine_view, scene.view_camera_c3, scene.engine_c3, summary);
            logf("hr mirror draw at present %lld: c3 camera members from hr's camera (inputs of present %lld, block 3 %s): %s; %s%s", (long long)present, at,
                 scene.engine_c3.empty() ? "none" : "held", bad.empty() ? "within tolerance" : "DIFFER", summary.c_str(), bad.c_str());
        }
    }
    {
        // (the model setup ports' inputs per live unit (engine block 0x21f00, model_mirror.c model_setup_rec, mirrored here))
        {
            struct Rec {
                uint64_t unit;
                uint8_t init_seen, view_lists, unk_1b, has_instancing;
                int32_t inst_count;
                uint8_t inst_flags, inst_unk6, setup_seen, record_bit9_set;
                uint32_t setup_190, scene_hash;
                uint16_t n_records, n_shapes;
                char scene_name[64];
                uint16_t record_flags[64];
                uint8_t entry_0d[128];
            };
            long long at = -1;
            if (const std::vector<uint8_t>* b = engine_block_at(0x21f00, at); b) {
                const bool ok = b->size() % sizeof(Rec) == 0;
                const size_t n = ok ? b->size() / sizeof(Rec) : 0;
                scene.model_setup_in.clear();
                uint32_t matched = 0, inited = 0, setup = 0;
                std::map<std::string, uint32_t> scenes;
                for (size_t i = 0; i < n; i++) {
                    Rec r;
                    std::memcpy(&r, b->data() + i * sizeof r, sizeof r);
                    hr::SceneInputs::ModelSetupInputs& m = scene.model_setup_in.emplace_back();
                    const auto u = inst_of_unit.find(r.unit);
                    m.instance = u != inst_of_unit.end() ? u->second : ~0u;
                    m.present = at;
                    m.unit = r.unit, m.init_seen = r.init_seen, m.view_lists = r.view_lists, m.unk_1b = r.unk_1b, m.has_instancing = r.has_instancing;
                    m.inst_count = r.inst_count, m.inst_flags = r.inst_flags, m.inst_unk6 = r.inst_unk6;
                    m.setup_seen = r.setup_seen, m.setup_190 = r.setup_190, m.record_bit9_set = r.record_bit9_set;
                    m.record_flags.assign(r.record_flags, r.record_flags + std::min<uint16_t>(r.n_records, 64));
                    m.scene_hash = r.scene_hash, m.scene_name.assign(r.scene_name, strnlen(r.scene_name, sizeof r.scene_name));
                    m.entry_0d.assign(r.entry_0d, r.entry_0d + std::min<uint16_t>(r.n_shapes, 128));
                    matched += m.instance != ~0u, inited += m.init_seen, setup += m.setup_seen;
                    if (m.setup_seen) scenes[m.scene_name]++;
                }
                scene.model_setup_given = ok;
                std::string sc;
                for (const auto& [name, c] : scenes) sc += " " + (name.empty() ? std::string("(none)") : name) + " x" + std::to_string(c);
                logf("hr mirror draw at present %lld: model setup inputs %s (present %lld): %zu units, %u with an hr instance, %u with their init record, %u "
                     "with the setup's fragment; scenes:%s", (long long)present, ok ? "handed over" : "malformed", at, n, matched, inited, setup, sc.c_str());
            }
        }
        // (the cascade setup's inputs per unit (engine blocks 0x23000 as at the setup, 0x23100 re-read at the compared
        // present; model_mirror.c struct mc_rec, mirrored here) into ModelSetupInputs::cascade / cascade_now)
        {
            using McRec = mc_rec;   // (hrhost/engine_blocks.h)
            auto fill = [](const McRec& r, hr::SceneInputs::ModelSetupInputs::CascadeSetup& c) {
                c.given = r.given != 0, c.view_count = r.view_count, c.env_cascades = r.env_cascades != 0;
                c.q_unk_20 = r.q_unk_20, c.q_flags_8a = r.q_flags_8a, c.q_flags = r.q_flags;
                std::memcpy(c.q_min_extent, r.q_min_extent, 16), std::memcpy(c.q_min_ratio, r.q_min_ratio, 16), std::memcpy(c.box, r.box, 24);
                c.info_flags = r.info_flags, c.sphere_override = r.sphere_override != 0;
                std::memcpy(c.override_sphere, r.override_sphere, 16);
                c.shape_spheres.clear();
                for (uint32_t k = 0; k < r.n_shape && k < kMcShape; k++) c.shape_spheres.insert(c.shape_spheres.end(), r.shape_spheres[k], r.shape_spheres[k] + 4);
                c.set_flags = r.set_flags;
                const uint32_t nm = std::min<uint32_t>(r.n_mat, kMcMat), nv = std::min<uint32_t>(r.view_count, kMcView);
                c.materials.assign(nm, {}), c.views.assign(size_t(nm) * r.view_count, {}), c.view_params.assign(size_t(nm) * r.view_count, 0.f);
                for (uint32_t k = 0; k < nm; k++) {
                    auto& m = c.materials[k];
                    m.state = r.mat[k].state, m.flags = r.mat[k].flags, m.pass_bits = r.mat[k].pass_bits, m.pass_flags = r.mat[k].pass_flags;
                    m.state_class = r.mat[k].state_class, m.cascade_mask = r.mat[k].cascade_mask, m.view_flag0 = r.mat[k].view_flag0, m.res_15b = r.mat[k].res_15b;
                    m.view_flag0_given = r.vf0_seen >> k & 1, m.view_params_given = r.vp_seen >> k & 1;
                    for (uint32_t v = 0; v < nv; v++) {
                        auto& w = c.views[size_t(k) * r.view_count + v];
                        w.flags = r.view[k][v].flags, w.pass_bits = r.view[k][v].pass_bits, w.draw_flags = r.view[k][v].draw_flags, w.cast_bits = r.view[k][v].cast_bits;
                        c.view_params[size_t(k) * r.view_count + v] = r.view_param[k][v];
                    }
                }
                c.item_22.assign(r.item_22, r.item_22 + std::min<uint32_t>(r.n_item, kMcItem));
                c.cascade_mask_any = r.set_30;
                c.setup_output_given = r.fin_seen != 0;
                c.setup_output.assign(c.setup_output_given ? size_t(nm) * r.view_count : 0, {});
                for (uint32_t k = 0; c.setup_output_given && k < nm; k++)
                    for (uint32_t v = 0; v < nv; v++) {
                        auto& w = c.setup_output[size_t(k) * r.view_count + v];
                        w.draw_flags = r.fin[k][v].e4, w.cast_bits = r.fin[k][v].e5, w.pass_bits = r.fin[k][v].e8;
                    }
            };
            long long at0 = -1, at1 = -1;
            const std::vector<uint8_t>* b0 = engine_block_at(0x23000, at0);
            const std::vector<uint8_t>* b1 = engine_block_at(0x23100, at1);
            if (b0 && b1 && b0->size() % sizeof(McRec) == 0 && b1->size() == b0->size()) {
                std::map<uint64_t, size_t> of_unit;
                for (size_t i = 0; i < scene.model_setup_in.size(); i++) of_unit[scene.model_setup_in[i].unit] = i;
                const size_t n = b0->size() / sizeof(McRec);
                uint32_t matched = 0, changed = 0, capped = 0, fin_given = 0, fin_differs = 0;
                std::map<std::string, uint32_t> fields;   // (per field: in how many units / materials it changed)
                uint32_t over[4] = {}, most[4] = {};      // (units over each cap (kMcMat, kMcView, kMcShape, kMcItem); the largest count)
                std::string ch;
                for (size_t i = 0; i < n; i++) {
                    McRec r0, r1;
                    std::memcpy(&r0, b0->data() + i * sizeof r0, sizeof r0), std::memcpy(&r1, b1->data() + i * sizeof r1, sizeof r1);
                    capped += r0.n_mat > kMcMat || r0.view_count > kMcView || r0.n_shape > kMcShape || r0.n_item > kMcItem;
                    over[0] += r0.n_mat > kMcMat, over[1] += r0.view_count > kMcView, over[2] += r0.n_shape > kMcShape, over[3] += r0.n_item > kMcItem;
                    most[0] = std::max<uint32_t>(most[0], r0.n_mat), most[1] = std::max<uint32_t>(most[1], r0.view_count);
                    most[2] = std::max<uint32_t>(most[2], r0.n_shape), most[3] = std::max<uint32_t>(most[3], r0.n_item);
                    const auto it = of_unit.find(r0.unit);
                    if (it == of_unit.end()) continue;
                    auto& m = scene.model_setup_in[it->second];
                    fill(r0, m.cascade), fill(r1, m.cascade_now);
                    matched++;
                    if (r1.fin_seen) {   // (the setup's output against the entries read at the send: rebuilt by the cull if they differ)
                        fin_given++;
                        bool d = false;
                        for (uint32_t k = 0; k < std::min<uint32_t>(r1.n_mat, kMcMat); k++)
                            for (uint32_t v = 0; v < std::min<uint32_t>(r1.view_count, kMcView); v++)
                                d |= r1.fin[k][v].e4 != r1.view[k][v].draw_flags || r1.fin[k][v].e5 != r1.view[k][v].cast_bits || r1.fin[k][v].e8 != r1.view[k][v].pass_bits;
                        fin_differs += d;
                    }
                    if (std::memcmp(&r0, &r1, sizeof r0) != 0) {
                        changed++;
#define MC_F(f) if (std::memcmp(&r0.f, &r1.f, sizeof r0.f)) fields[#f]++;
                        MC_F(env) MC_F(view_count) MC_F(env_cascades) MC_F(q_unk_20) MC_F(q_flags_8a) MC_F(set_flags) MC_F(set_30) MC_F(sphere_override)
                        MC_F(view_stride) MC_F(q_flags) MC_F(info_flags) MC_F(q_min_extent) MC_F(q_min_ratio) MC_F(override_sphere) MC_F(n_mat)
                        MC_F(n_shape) MC_F(shape_spheres) MC_F(item_22)
#undef MC_F
                        for (int k = 0; k < kMcMat; k++) {
                            if (r0.mat[k].state != r1.mat[k].state) fields["mat.state"]++;
                            if (r0.mat[k].flags != r1.mat[k].flags) fields["mat.flags"]++;
                            if (r0.mat[k].pass_bits != r1.mat[k].pass_bits) fields["mat.pass_bits"]++;
                            if (r0.mat[k].pass_flags != r1.mat[k].pass_flags) fields["mat.pass_flags"]++;
                            if (r0.mat[k].state_class != r1.mat[k].state_class || r0.mat[k].cascade_mask != r1.mat[k].cascade_mask) fields["mat.class/cascade_mask"]++;
                            if (r0.mat[k].res_15b != r1.mat[k].res_15b) fields["mat.res_15b"]++;
                            if (std::memcmp(r0.view[k], r1.view[k], sizeof r0.view[k])) fields["view entries"]++;
                        }
                        if (ch.size() < 600) ch += " " + (m.scene_name.empty() ? std::to_string(r0.unit) : m.scene_name);
                    }
                }
                std::string fl;
                for (const auto& [f, c] : fields) fl += " " + f + " " + std::to_string(c);
                logf("hr mirror draw at present %lld: cascade setup inputs (present %lld): %zu units, %u matched to setup records, %u with "
                     "inputs changed since the setup (fields:%s):%s; %u over the record's caps", (long long)present, at0, n, matched, changed, fl.c_str(), ch.c_str(), capped);
                logf("hr mirror draw at present %lld: cascade setup caps: units over materials %d: %u (most %u), views %d: %u (most %u), shapes %d: %u "
                     "(most %u), items %d: %u (most %u)%s; the setup's own view entries (f_80513080's exit) given for %u units, differing from the entries at the send in %u",
                     (long long)present, kMcMat, over[0], most[0], kMcView, over[1], most[1], kMcShape, over[2], most[2], kMcItem, over[3], most[3],
                     over[0] || over[1] || over[2] || over[3] ? ": CAPS HIT, those units' arrays cut" : "", fin_given, fin_differs);
            }
        }
        // (the guest objects the cull / shadow / effects ports read (engine block 0x22100, model_mirror.c snap_obj; hr/
        // guest_objects.h), and cull_grid_occluder's inputs per view (0x22000 | view): logged with their counts)
        {
            long long at = -1;
            if (const std::vector<uint8_t>* b = engine_block_at(0x22100, at); b) {
                scene.guest_objs = hr::GuestObjects{};
                scene.guest_objs.present = at;
                const bool ok = scene.guest_objs.parse(b->data(), b->size());
                if (const char* d = std::getenv("HR_ENGINE_BLOCK_DUMP"); d && *d) {   // (a diagnostic: the block to <dir>/guest_objects_<present>.bin,
                    char fn[512];                                                     // for checking a snapshot replay's reads against it)
                    std::snprintf(fn, sizeof fn, "%s/guest_objects_%lld.bin", d, at);
                    if (FILE* f = std::fopen(fn, "wb")) std::fwrite(b->data(), 1, b->size(), f), std::fclose(f);
                }
                size_t unread = 0;
                std::map<uint16_t, std::array<size_t, 3>> by_tag;   // (objects, bytes, unreadable)
                for (const auto& [a, r] : scene.guest_objs.ranges) {
                    auto& t = by_tag[(uint16_t)r.tag];
                    t[0]++, t[1] += r.bytes.size(), t[2] += !r.ok;
                    unread += !r.ok;
                }
                std::string tl;
                for (const auto& [t, c] : by_tag)
                    tl += " " + std::to_string(t) + ":" + std::to_string(c[0]) + "/" + std::to_string(c[1]) + (c[2] ? "/" + std::to_string(c[2]) + "u" : "");
                logf("hr mirror draw at present %lld: guest objects %s (present %lld): %zu ranges, %zu unreadable, %zu bytes; by tag (objects / bytes / unreadable):%s",
                     (long long)present, ok ? "handed over" : "malformed", at, scene.guest_objs.ranges.size(), unread, b->size(), tl.c_str());
                frame_objects_check(job, scene.guest_objs, present);
            }
            scene.grid_depth_in.clear();
            std::string gl;
            for (uint32_t v = 0; v < 16; v++) {
                long long gat = -1;
                const std::vector<uint8_t>* b = engine_block_at(0x22000 | v, gat);
                if (!b) continue;
                hr::GridDepthInputs g;
                const bool ok = g.parse(b->data(), b->size());
                char t[200];
                std::snprintf(t, sizeof t, " [view %u%s: state %#x grid %dx%d, %zu levels, near %g far %g, O %#llx]", v, ok ? "" : " malformed", g.state, g.grid_width,
                              g.grid_height, g.levels.size() / 6, g.near_z, g.far_z, (unsigned long long)g.occluder);
                gl += t;
                if (ok) scene.grid_depth_in[v] = std::move(g);
            }
            // (O after the build per view, EB_GRID_DEPTH_OUT 0x22f00 | view: {u64 O, u32 view, u32 0}, then 0x818's layout)
            scene.grid_depth_out.clear();
            for (uint32_t v = 0; v < 16; v++) {
                long long oat = -1;
                const std::vector<uint8_t>* b = engine_block_at(0x22f00 | v, oat);
                if (!b || oat != present || b->size() < 16 + 0x6e0) continue;
                hr::GridDepthOut& o = scene.grid_depth_out[v];
                std::memcpy(&o.occluder, b->data(), 8);
                o.o_after.assign(b->begin() + 16, b->end());
                char t[96];
                std::snprintf(t, sizeof t, " [view %u: O %#llx, %zu bytes]", v, (unsigned long long)o.occluder, o.o_after.size());
                gl += t;
            }
            if (!gl.empty()) logf("hr mirror draw at present %lld: grid depth inputs (and outputs):%s", (long long)present, gl.c_str());
            // (the compared present's completeness: a per-present block (one at present - 1 or - 2) with none at the
            // present, the guest objects empty or absent, a terrain pass drawn at the present without a stage block at it,
            // no model path flags at all: logged loudly and put at
            // the top of the report (input_gaps))
            {
                std::string gaps;
                char t[160];
                for (const auto& [bank, by] : lit.engine_blocks) {
                    if (by.count(present) || bank == 0x22100) continue;
                    if (!by.count(present - 1) && !by.count(present - 2)) continue;
                    if (engine_block_lag(bank) && by.count(present - engine_block_lag(bank))) continue;
                    if (bank >= 0x40000000u) continue;   // (a job record: sent when its pass ran; pass 7's cube faces run on some presents only)
                    if (bank == 0x21107) continue;       // (the terrain's pass 7 inputs: sent when a cube face drew terrain, likewise)
                    std::snprintf(t, sizeof t, " block %#x (last at %lld)", bank, by.rbegin()->first);
                    gaps += t;
                }
                {
                    long long at = -1;
                    const std::vector<uint8_t>* gb = engine_block_at(0x22100, at);
                    if (!gb || at != present || gb->empty()) gaps += " guest objects 0x22100 (" + std::string(!gb ? "none" : at != present ? "another present's" : "empty") + ")";
                }
                bool stage_at = false;
                for (uint32_t slot = 0; slot < 8; slot++) {
                    long long at = -1;
                    if (engine_block_at(0x22200 | slot, at) && at == present) stage_at = true;
                }
                for (uint32_t pass : {0u, 2u}) {
                    long long at = -1;
                    if (engine_block_at(0x21100 | pass, at) && at == present && !stage_at) {
                        std::snprintf(t, sizeof t, " terrain pass %u drawn but no stage block 0x22200 | slot at the present", pass);
                        gaps += t;
                    }
                }
                if (lit.shape_flags.empty()) gaps += " no model path flags (none of the shape flag hand-overs came: the play just started?)";
                if (!gaps.empty()) {
                    logf("hr mirror draw at present %lld: INPUTS INCOMPLETE:%s", (long long)present, gaps.c_str());
                    std::lock_guard<std::mutex> l(g_gaps_lock);
                    g_gaps[present] = gaps.substr(1);
                }
            }
            // (the normal map pass's block values (model_mirror.c EB_TERA_NORMALMAP 0x22300, each call: stage load) against
            // terrain/normalmap_draw's tera_normalmap_blocks from the same call's s, output and input widths: the check
            // names which input is off (the slot words and the buffer are logged))
            if (const auto bb = lit.engine_blocks.find(0x22300); bb != lit.engine_blocks.end())
                for (const auto& [at, b] : bb->second) {
                    if (b.size() < 196) continue;
                    float sv;
                    uint16_t ow, iw;
                    uint32_t outw, bc, n;
                    int32_t slot[6];
                    std::memcpy(&sv, b.data(), 4), std::memcpy(&ow, b.data() + 4, 2), std::memcpy(&iw, b.data() + 8, 2);
                    std::memcpy(&outw, b.data() + 12, 4), std::memcpy(&bc, b.data() + 16, 4), std::memcpy(slot, b.data() + 20, 24);
                    std::memcpy(&n, b.data() + 192, 4);
                    const tera::NormalMapBlocks pb = tera::CalcNormalMapBlocks(sv, ow, iw);
                    float e4[4];
                    std::memcpy(e4, b.data() + 96 + 64, 16);
                    logf("hr mirror draw: tera normalmap of present %lld: s %g output w %u (levels byte %u, format byte %u) input w %u out_w %u; "
                         "%u blocks, slots %d %d %d %d %d %d; block 4 engine (%g %g %g %g) port (%g %g %g %g); buffer %u bytes",
                         at, sv, ow, b[6], b[7], iw, outw, bc, slot[0], slot[1], slot[2], slot[3], slot[4], slot[5], e4[0], e4[1], e4[2], e4[3],
                         pb.block[4][0], pb.block[4][1], pb.block[4][2], pb.block[4][3], n);
                    char item[64];
                    std::snprintf(item, sizeof item, "tera_normalmap_blocks (present %lld)", at);
                    hr::port_check(item, present, &pb, sizeof pb, b.data() + 96, 96);
                }
        }
        // (the water list port's inputs, view 0 (engine block 0x21e00, model_mirror.c mirror_water_list_inputs; its
        // structs water_in_head / water_in_item mirrored here): SceneInputs::WaterListInputs. An item's instance is its
        // [item+0xb8]'s, as the list above maps it; a model item's world rows are its listed block's rows 0-2 (the
        // vfunc +0x78 result the call copies in, unported); the listed blocks and the table are the check values)
        {
            struct Head {
                uint8_t obj_flags, pad[3];
                uint32_t view, view_count;
                int32_t capacity, item_count;
                uint32_t items_given;
                float planes[16], columns[16], near_distance, far_distance;
            };
            struct ItemRec {
                uint64_t item, unit18, model, instance;
                uint32_t slot, shape;
                int32_t fog_type;
                float caustics;
                uint16_t flags;
                uint8_t model_has_set, pad;
                uint32_t model_view_mask, model_view_result, pad2;
                float world[12], sphere[4], model_sphere[4], inst_sphere[4], inst_matrix[12], inst_scale[3];
                uint32_t inst_view_mask;
                uint16_t inst_flags, pad3[15];
            };
            static_assert(sizeof(ItemRec) == 0x100);
            long long at = -1;
            if (const std::vector<uint8_t>* b = engine_block_at(0x21e00, at); b && b->size() >= sizeof(Head)) {
                hr::SceneInputs::WaterListInputs& w = scene.water_list_in;
                w = {};
                w.present = at;
                Head h;
                std::memcpy(&h, b->data(), sizeof h);
                size_t o = sizeof h;
                bool ok = o + (size_t)h.items_given * sizeof(ItemRec) + 8 <= b->size() && h.items_given <= 0x60;
                std::map<uint64_t, size_t> of_item;
                struct BodyRec {
                    uint64_t item;
                    int32_t kind;
                    uint32_t has_actor;
                    float box[6], matrix[12], actor_translation[3], actor_rows[9], actor_box[6];
                };
                std::vector<BodyRec> bodies;
                long long bodies_at = -1;
                if (const std::vector<uint8_t>* bb = engine_block_at(0x24900, bodies_at)) {
                    bodies.resize(bb->size() / sizeof(BodyRec));
                    std::memcpy(bodies.data(), bb->data(), bodies.size() * sizeof(BodyRec));
                }
                for (uint32_t i = 0; ok && i < h.items_given; i++, o += sizeof(ItemRec)) {
                    ItemRec r;
                    std::memcpy(&r, b->data() + o, sizeof r);
                    hr::SceneInputs::WaterListInputs::Item& it = w.items.emplace_back();
                    const auto u = r.model ? inst_of_unit.find(r.model) : inst_of_unit.end();
                    it.instance = u != inst_of_unit.end() ? u->second : ~0u;
                    it.unit = r.unit18, it.slot = r.slot, it.shape = r.shape, it.fog_type = r.fog_type, it.caustics = r.caustics, it.flags = r.flags;
                    std::memcpy(it.world, r.world, sizeof it.world), std::memcpy(it.sphere, r.sphere, sizeof it.sphere);
                    it.model_view_mask = r.model_view_mask, it.model_view_result = r.model_view_result, it.model_has_set = r.model_has_set != 0;
                    std::memcpy(it.model_sphere, r.model_sphere, 16), std::memcpy(it.inst_sphere, r.inst_sphere, 16);
                    std::memcpy(it.inst_matrix, r.inst_matrix, 48), std::memcpy(it.inst_scale, r.inst_scale, 12);
                    it.inst_view_mask = r.inst_view_mask, it.inst_flags = r.inst_flags;
                    of_item[r.item] = i;
                    for (const BodyRec& br : bodies)
                        if (br.item == r.item) {
                            auto& bd = it.body;
                            it.has_body = true;
                            bd.kind = br.kind, bd.has_actor = br.has_actor != 0;
                            std::memcpy(bd.box, br.box, sizeof bd.box), std::memcpy(bd.matrix, br.matrix, sizeof bd.matrix);
                            std::memcpy(bd.actor_translation, br.actor_translation, sizeof bd.actor_translation);
                            std::memcpy(bd.actor_rows, br.actor_rows, sizeof bd.actor_rows);
                            std::memcpy(bd.actor_box, br.actor_box, sizeof bd.actor_box);
                        }
                }
                uint32_t listed = 0, tn = 0, model_rows = 0;
                if (ok) std::memcpy(&listed, b->data() + o, 4), o += 4;
                ok = ok && listed <= 0x60 && o + (size_t)listed * 0x78 + 4 <= b->size();
                for (uint32_t k = 0; ok && k < listed; k++, o += 0x78) {
                    uint64_t item = 0;
                    std::memcpy(&item, b->data() + o, 8);
                    w.blocks.emplace_back(b->data() + o + 8, b->data() + o + 0x78);
                    if (const auto f = of_item.find(item); f != of_item.end() && (w.items[f->second].flags & 8))
                        std::memcpy(w.items[f->second].model_world, b->data() + o + 8, 48), model_rows++;
                }
                if (ok) std::memcpy(&tn, b->data() + o, 4), o += 4;
                ok = ok && o + tn == b->size();
                if (ok) w.table.assign(b->data() + o, b->data() + o + tn);
                w.obj_flags = h.obj_flags, w.view = h.view, w.view_count = h.view_count, w.capacity = h.capacity;
                std::memcpy(w.side_planes, h.planes, 64), std::memcpy(w.view_columns, h.columns, 64);
                w.near_distance = h.near_distance, w.far_distance = h.far_distance;
                scene.water_list_in_given = ok;
                if (!ok) w = {};
                logf("hr mirror draw at present %lld: water list port inputs %s (present %lld): obj flags %#x, view %u of %u, capacity %d, %d items (%u given), "
                     "%u listed (%u model rows from their blocks: CIRCULAR, the port's output fed back until vfunc +0x78 is ported), table %u bytes", (long long)present, ok ? "handed over" : "malformed", at, h.obj_flags, h.view,
                     h.view_count, h.capacity, h.item_count, h.items_given, listed, model_rows, tn);
            }
        }
        // (the plain items' primitives from agl::PrimitiveShape (hr::water_primitive_build): shape 0 the surface quad
        // (water_primitive), 0xb and 0xd the box passes' (water_box_primitive). They matched the engine's (once handed over
        // as engine block 0x21900 | shape: HF child and Water Temple, the cylinder's vertices within 1 half-float ulp))
        for (const uint32_t shape : {0u, 0xbu, 0xdu})
            hr::water_primitive_build(shape, shape ? scene.water_box_prims[shape] : scene.water_prim);
        // (the local depth shadow pass's inputs (engine block 0x21700, model_mirror.c mirror_local_shadow; game state))
        {
            long long at5 = -1;
            if (const std::vector<uint8_t>* lb = engine_block_at(0x21700, at5); lb && !lb->empty()) {
                hr::SceneInputs::LocalShadowInputs& ls = scene.local_shadow_in;
                ls = {};
                const uint8_t* d = lb->data();
                size_t o = 0, n = lb->size();
                bool ok = true;
                auto take = [&](void* v, size_t k) { if (o + k > n) { ok = false; std::memset(v, 0, k); return; } std::memcpy(v, d + o, k); o += k; };
                take(&ls.renderer_state, 1), take(&ls.renderer_variant, 4), take(&ls.call_flags, 4), take(&ls.rotation, 4);
                take(&ls.graphics_9cc, 4), take(&ls.view_slot, 1), take(&ls.light_count, 4), take(&ls.wind_on, 1);
                take(ls.wind_bias, 8), take(&ls.pass_list_count, 4), take(ls.default_bias, 8), take(&ls.wind_mode, 1);
                take(&ls.mode, 4), take(&ls.flags, 4), take(&ls.lights_per_list_index, 4);
                take(&ls.variation_count, 4), take(&ls.option_count, 4), take(ls.option_strides, 32);
                take(ls.inv_view, 0x30), take(ls.view, 0x30), take(&ls.near_z, 4), take(&ls.far_z, 4), take(&ls.fovy, 4), take(&ls.aspect, 4);
                take(ls.proj_slots, 32), take(ls.target_info, sizeof ls.target_info);
                uint32_t nl = 0, np = 0, nc = 0;
                take(&nl, 4);
                for (uint32_t i = 0; ok && i < nl; i++) {
                    hr::SceneInputs::LocalShadowInputs::Light L;
                    take(&L.index, 4), take(&L.guest, 8);
                    L.bytes.resize(0x770);
                    take(L.bytes.data(), 0x770);
                    ls.lights.push_back(std::move(L));
                }
                take(&np, 4);
                for (uint32_t i = 0; ok && i < np; i++) {
                    hr::SceneInputs::LocalShadowInputs::PassListEntry e;
                    take(&e.view, 8), take(&e.view_slot, 1), take(&e.view_flags, 1), take(&e.view_element_flags, 2), take(e.view_bias, 8);
                    take(&e.queue, 8), take(&e.required_mask, 4), take(&e.present_mask, 4), take(&e.registered_mask, 4);
                    take(&e.record_count, 4), take(&e.key_record_limit, 4), take(&e.key_record_count, 4);
                    ls.pass_list.push_back(e);
                }
                take(&nc, 4);
                uint32_t matched = 0;
                for (uint32_t i = 0; ok && i < nc; i++) {
                    uint64_t m = 0;
                    take(&m, 8);
                    const auto u = m ? inst_of_unit.find(m) : inst_of_unit.end();
                    ls.caster_models.push_back(m), ls.caster_instances.push_back(u != inst_of_unit.end() ? u->second : ~0u);
                    matched += u != inst_of_unit.end();
                }
                if (ok) ls.present = at5;
                else ls = {};
                std::string t;
                for (const auto& L : ls.lights) {
                    uint32_t fl = 0;
                    int32_t type = 0;
                    std::memcpy(&fl, L.bytes.data() + 0x4f8, 4), std::memcpy(&type, L.bytes.data() + 0x6e8, 4);
                    char c[96];
                    std::snprintf(c, sizeof c, " [light %d type %#x flags %#x]", L.index, type, fl);
                    if (t.size() < 1200) t += c;
                }
                logf("hr mirror draw at present %lld: local depth shadow inputs %s (present %lld): renderer %u, M mode %d flags %#x, %zu lights%s, %zu pass list entries, %zu caster models (%u with an hr instance), target %ux%u",
                     (long long)present, ok ? "handed over" : "malformed", at5, ls.renderer_state, ls.mode, ls.flags, ls.lights.size(), t.c_str(), ls.pass_list.size(),
                     ls.caster_models.size(), matched, (unsigned)(ls.target_info[0][0x40] | ls.target_info[0][0x41] << 8), (unsigned)(ls.target_info[0][0x42] | ls.target_info[0][0x43] << 8));
            }
            // (N11: hr's local shadow lists, libs gsys::SubmitModelShadowLists on the hand-over EB_LOCAL_SHADOW_LISTS_IN
            // (model_mirror.c mirror_lsl_*), checked against the pass's inputs above when they are of the same present)
            long long at_lsl = -1;
            scene.local_shadow_lists = {};
            if (const std::vector<uint8_t>* lb = engine_block_at(EB_LOCAL_SHADOW_LISTS_IN, at_lsl); lb && !lb->empty()) {
                const hr::LocalShadowListsRun run = hr::local_shadow_lists_run(lb->data(), lb->size(), at_lsl, scene.local_shadow());
                if (run.ran) {
                    scene.local_shadow_lists = run.lists;
                    size_t items = 0;
                    for (const auto& v : run.lists.views) items += v.items.size();
                    logf("hr mirror draw at present %lld: local shadow lists from hr (present %lld): %zu light views, %zu records, %zu casters' records, %zu casters' models; %s",
                         (long long)present, at_lsl, run.lists.views.size(), items, run.lists.caster_items.size(), run.lists.caster_models.size(), run.log.c_str());
                } else {
                    logf("hr mirror draw at present %lld: local shadow lists: NOT FROM HR (present %lld: %s)", (long long)present, at_lsl, run.why.c_str());
                }
            }
        }
        // (the foliage placement's state (engine block 0x21b00, model_mirror.c mirror_foliage_state; game state))
        {
            long long at7 = -1;
            if (const std::vector<uint8_t>* fb = engine_block_at(0x21b00, at7); fb && fb->size() >= 0x48 + 0x90 + 0x100) {
                const uint8_t* d = fb->data();
                hr::SceneInputs::FoliageStateInputs& fs = scene.foliage_state_in;
                uint32_t n = 0;
                std::memcpy(&fs.mode_word, d, 4), std::memcpy(&fs.occlusion_index, d + 4, 4), std::memcpy(&fs.occlusion_record, d + 0x10, 8);
                std::memcpy(&fs.fluid_gate, d + 0x20, 4), std::memcpy(&fs.fluid_texture_id, d + 0x24, 4), std::memcpy(&fs.fluid_texture, d + 0x28, 8);
                std::memcpy(&fs.fluid_sampler_id, d + 0x30, 4), std::memcpy(&n, d + 0x34, 4);
                const bool ok = fb->size() == 0x48 + 0x90 + (size_t)n + 0x100;
                if (ok) {
                    fs.present = at7;
                    fs.occlusion_block.assign(d + 0x48, d + 0x48 + 0x90);
                    fs.occlusion_bytes.assign(d + 0xd8, d + 0xd8 + n);
                    fs.fluid_texture_bytes.assign(d + 0xd8 + n, d + 0xd8 + n + 0x100);
                }
                logf("hr mirror draw at present %lld: foliage state %s (present %lld): mode word %#x, occlusion depth data record %u (%#llx, %u bytes), "
                     "fluid gate %u texture %#llx id %d sampler %d", (long long)present, ok ? "handed over" : "malformed", at7, fs.mode_word,
                     fs.occlusion_index, (unsigned long long)fs.occlusion_record, n, fs.fluid_gate, (unsigned long long)fs.fluid_texture,
                     (int)fs.fluid_texture_id, (int)(int16_t)fs.fluid_sampler_id);
            }
            // (the foliage dispatches' state at cull_pass_calls_a (engine block 0x21b01, model_mirror.c
            // mirror_foliage_dispatch_*; struct fol_dispatch there, mirrored here))
            struct FolDispatch {
                uint64_t ctx, system, scene, stage_node;
                uint16_t system_flags;
                uint8_t system_141, system_30;
                uint32_t scene_state, grass_cut_off, special_mode, mode_word;
                uint8_t proj_shadow, gather_seen, gather_item, walk_seen, disable_vfoc_impostor, has_stage, pad[2];
                struct { uint8_t flags, pad[3]; uint32_t enabled, count; } units[2][2];
                struct { uint8_t loaded, pad[3]; uint32_t cells; } grids[6];
            };
            long long at8 = -1;
            if (const std::vector<uint8_t>* db = engine_block_at(0x21b01, at8); db && scene.foliage_state_in.present >= 0) {
                hr::SceneInputs::FoliageStateInputs& fs = scene.foliage_state_in;
                FolDispatch d{};
                const bool ok = db->size() == sizeof d;
                if (ok) {
                    std::memcpy(&d, db->data(), sizeof d);
                    fs.dispatch_given = true;
                    fs.system_flags = d.system_flags, fs.system_141 = d.system_141, fs.system_30 = d.system_30;
                    fs.scene_state = d.scene_state, fs.grass_cut_off = d.grass_cut_off, fs.proj_shadow = d.proj_shadow;
                    fs.gather_item = d.gather_item != 0, fs.special_mode = d.special_mode, fs.has_stage = d.has_stage != 0;
                    fs.disable_vfoc_impostor = d.disable_vfoc_impostor;
                    for (int s = 0; s < 2; s++)
                        for (int k = 0; k < 2; k++)
                            fs.units[s][k] = {d.units[s][k].flags, d.units[s][k].enabled, d.units[s][k].count};
                    for (int u = 0; u < 6; u++) fs.grids[u] = {d.grids[u].loaded, d.grids[u].cells};
                }
                std::string u;
                for (int s = 0; s < 2; s++)
                    for (int k = 0; k < 2; k++) u += " " + std::to_string(d.units[s][k].flags) + "/" + std::to_string(d.units[s][k].enabled) + "/" + std::to_string(d.units[s][k].count);
                std::string g;
                for (int i = 0; i < 6; i++) g += " " + std::to_string(d.grids[i].loaded) + "/" + std::to_string(d.grids[i].cells);
                logf("hr mirror draw at present %lld: foliage dispatch state %s (present %lld, %zu bytes): C %#llx (mode word %#x; the placement's %#x), "
                     "F flags %#x +0x141 %u +0x30 %u, scene state %#x grass-cut off %u, proj shadow %u, gather %s, special %#x, stage %u "
                     "(walk %s: node %#llx DisableVfocImpostor %u), units (flags/enabled/count)%s, grids (loaded/cells)%s",
                     (long long)present, ok ? "handed over" : "malformed", at8, db->size(), (unsigned long long)d.ctx, d.mode_word, fs.mode_word,
                     d.system_flags, d.system_141, d.system_30, d.scene_state, d.grass_cut_off, d.proj_shadow,
                     !d.gather_seen ? "not popped" : d.gather_item ? "an item" : "empty", d.special_mode, d.has_stage,
                     d.walk_seen ? "reached" : "not reached", (unsigned long long)d.stage_node, d.disable_vfoc_impostor, u.c_str(), g.c_str());
            }
        }
        // (the effect system's per-frame state (engine block 0x21800, model_mirror.c mirror_vfx_state; game state))
        {
            long long at6 = -1;
            if (const std::vector<uint8_t>* vb = engine_block_at(0x21800, at6); vb && !vb->empty()) {
                using VS = hr::SceneInputs::VfxStateInputs;
                VS& vs = scene.vfx_state_in;
                vs = {};
                const uint8_t* d = vb->data();
                size_t o = 0, n = vb->size();
                bool ok = true;
                auto take = [&](void* v, size_t k) { if (o + k > n) { ok = false; std::memset(v, 0, k); return; } std::memcpy(v, d + o, k); o += k; };
                auto bytes = [&](std::vector<uint8_t>& v, size_t k) { v.resize(k); take(v.data(), k); };
                auto word = [](const std::vector<uint8_t>& v, size_t at) { int32_t w = 0; if (at + 4 <= v.size()) std::memcpy(&w, v.data() + at, 4); return w; };
                take(&vs.eset_group_mask, 8), take(&vs.manager_flags, 4), take(&vs.method_enable, 4), take(&vs.selector_1404, 4), take(&vs.selector_1408, 4);
                uint32_t ng = 0, nes = 0, nem = 0, nre = 0;
                take(&ng, 4);
                for (uint32_t g = 0; ok && g < ng; g++) {
                    VS::Group G;
                    take(&G.begin, 4), take(&G.end, 4);
                    for (int32_t i = G.begin; ok && i < G.end; i++) {
                        VS::Eset E;
                        take(&E.guest, 8);
                        if (E.guest) {
                            nes++;
                            bytes(E.bytes, 0x380), take(&E.sort_offset, 4), take(&E.owner_ready, 1);
                            int32_t ne = word(E.bytes, 0x20);
                            if (ne < 0 || ne > 64) ne = 0;
                            for (int32_t k = 0; ok && k < ne; k++) {
                                VS::Emitter M;
                                take(&M.guest, 8);
                                if (M.guest) {
                                    nem++;
                                    bytes(M.bytes, 0xd8), take(&M.owner_ready, 1);
                                    int32_t nr = word(M.bytes, 0x58);
                                    if (nr < 0 || nr > 16) nr = 0;
                                    for (int32_t q = 0; ok && q < nr; q++) {
                                        VS::Renderer R;
                                        take(&R.guest, 8);
                                        if (R.guest) nre++, bytes(R.bytes, 0x220), take(&R.mesh_ready, 4), take(&R.sort_enabled, 4);
                                        M.renderers.push_back(std::move(R));
                                    }
                                }
                                E.emitters.push_back(std::move(M));
                            }
                        }
                        G.esets.push_back(std::move(E));
                    }
                    vs.groups.push_back(std::move(G));
                }
                ok = ok && o == n;
                if (ok) vs.present = at6;
                else vs = {};
                logf("hr mirror draw at present %lld: effect state %s (present %lld): %u groups, %u emitter sets, %u emitters, %u renderers; group mask %#llx, flags %#x, methods %#x",
                     (long long)present, ok ? "handed over" : "malformed", at6, ng, nes, nem, nre, (unsigned long long)vs.eset_group_mask, vs.manager_flags, vs.method_enable);
            }
        }
        std::string views;
        for (const auto& [bank, by] : lit.engine_blocks)
            if (bank >= 0x20000 && bank < 0x20100) views += " " + std::to_string(bank & 0xff);
        logf("hr mirror draw at present %lld: water-volume lists held for views:%s", (long long)present, views.empty() ? " none" : views.c_str());
    }
    // (the env cube's frame: hr's SetupFrame on the engine block of this present; the faces' cameras and eye)
    hr::EnvCubeFrameRun cube_frame;
    {
        const auto eb = lit.engine_blocks.find(EB_ENV_CUBE_FRAME_IN);
        const auto it = eb != lit.engine_blocks.end() ? eb->second.find(present) : decltype(eb->second.end()){};
        if (eb == lit.engine_blocks.end() || it == eb->second.end())
            cube_frame.why = "no env cube frame hand-over of this present";
        else
            cube_frame = hr::env_cube_frame_run(it->second.data(), it->second.size(), present, scene.guest_objects());
    }
    // (the depth of field's numbers from the game's settings (EB_DOF_IN), through libs)
    hr::DofRun dof;
    {
        long long at = -1;
        if (const std::vector<uint8_t>* b = engine_block_at(EB_DOF_IN, at)) {
            dof = hr::dof_run(*b, cam.near_, cam.far_);
            logf("hr mirror draw at present %lld: depth of field of present %lld: %s; draws %d near %d level %g scale %g offset %g edge depth %g",
                 (long long)present, at, dof.ran ? "ran" : dof.why.c_str(), (int)dof.draws, (int)dof.near_blur, dof.level[0], dof.scale[0],
                 dof.offset[0], dof.range[2]);
        } else logf("hr mirror draw at present %lld: depth of field: no settings", (long long)present);
    }
    // (the screen-space shadow's settings o = [scene+0xc08] +0x318..+0x333 (engine block 0x20100, model_mirror.c
    // ss_shadow_block; engine-computed): on (bit 0), ray, samples, thickness, bias, start / end. The fade words (the
    // merge's Dynamic block +0x10..+0x24) are not in o: hr's defaults, STOPGAP(ss-shadow-params))
    {
        long long at = -1;
        if (const std::vector<uint8_t>* b = engine_block_at(0x20100, at); b && b->size() >= 0x1c) {
            const uint8_t* o = b->data();
            uint32_t on = 0;
            std::memcpy(&on, o, 4);
            hr::BlankScene::SsShadow& ss = scene.ss;
            ss.on = on & 1;
            std::memcpy(&ss.ray, o + 4, 4), std::memcpy(&ss.samples, o + 8, 4), std::memcpy(&ss.thickness, o + 12, 4), std::memcpy(&ss.bias, o + 16, 4);
            std::memcpy(&ss.start, o + 20, 4), std::memcpy(&ss.end, o + 24, 4);
            logf("hr mirror draw at present %lld: screen-space shadow of present %lld: on %d ray %g samples %u thickness %g bias %g start %g end %g",
                 (long long)present, at, (int)ss.on, ss.ray, ss.samples, ss.thickness, ss.bias, ss.start, ss.end);
        }
    }
    if (lit.have_player_wind) {   // (the procedural struct's player and wind words, MirrorLighting::player_wind)
        hr::PlayerWind& pw = scene.player_wind;
        const float* w = lit.player_wind;
        pw.have = true;
        std::copy(w, w + 3, pw.player_position), pw.player_param = w[3], pw.g2ac = w[4];
        std::copy(w + 5, w + 13, pw.b68), pw.wind_speed = w[13], std::copy(w + 14, w + 17, pw.wind_direction);
        pw.eb4 = w[17], pw.wind_clock = w[18];
    }
    if (lit.have_clocks) {   // (c3 m3: the scene's clocks as game logic holds them, view_block_clocks_write)
        scene.have_clock_scene = true;
        gsys::SceneClocks& c = scene.clock_scene;
        c.flags = lit.clock_w3b14, c.flags3b18 = lit.clock_w3b18, c.timeScale = lit.clock_f3b3c, c.frameStep = lit.clock_f3b40;
        for (int i = 0; i < 4; i++) c.clocks[i].period = lit.clocks[2 * i], c.clocks[i].time = lit.clocks[2 * i + 1];
    }
    // (the instance LOD choice f_836b82e0's inputs (docs/graphics/foliage.md "Recipe: the spruce trees' crowns"): the
    // owner's words and each model's Q words as model_lod_table_write found them (MirrorUnitLod, MirrorLodOwner;
    // STOPGAP(lod-table) for the words without a found writer, and ModelLodParam MaxLevelDistScale 1). hr's rows are per
    // model name: the units of one model with different words are counted. A model whose units gave no words draws LOD 0)
    {
        const hr::MirrorLodOwner o = g->mirror->lod_owner();
        uint32_t rows = 0, differ = 0, units = 0;
        if (o.have) {
            scene.have_model_lod = true;
            hr::ModelLod& L = scene.lod;
            L.e20 = o.e20, L.e30 = o.e30, L.e36 = o.e36, L.d84 = o.d84, L.d88 = o.d88, L.d8c = o.d8c, L.d90 = o.d90;
            L.have_screen = true, L.s1510 = o.s1510, L.s1514 = o.s1514;
            std::copy(o.s1518, o.s1518 + 4, L.s1518);
            for (const hr::MirrorDrawItem& d : set) {
                if (!d.lod.have) continue;
                const auto it = g->models.find(d.file);
                if (it == g->models.end() || !it->second) continue;
                units++;
                hr::ModelLod::Row r;
                r.q38 = d.lod.q38, r.q3c = d.lod.q3c, r.q84 = d.lod.q84, r.kind = d.lod.kind, r.q88_bit5 = d.lod.q88 >> 5 & 1;
                const auto [row, fresh] = L.rows.emplace(it->second->name, r);
                if (fresh) rows++;
                else if (row->second.q38 != r.q38 || row->second.q3c != r.q3c || row->second.q84 != r.q84 || row->second.kind != r.kind ||
                         row->second.q88_bit5 != r.q88_bit5)
                    differ++;
            }
        }
        static int64_t lod_logged = -1;
        if (present - lod_logged >= 300 || lod_logged < 0) {
            lod_logged = present;
            logf("hr mirror draw at present %lld: LOD owner %s %#llx (vtable %#llx, %u owners, %llu writes): e20 %#x e30 %#x e36 %#x "
                 "d84 %g d88 %g d8c %g d90 %g s1510 %g s1514 %g s1518 %g %g %g %g; %u model rows from %u units, %u units differ from their model's row",
                 (long long)present, o.have ? "taken" : "none", (unsigned long long)o.owner, (unsigned long long)o.vtable, o.owners_seen,
                 (unsigned long long)o.units, o.e20, o.e30, o.e36, o.d84, o.d88, o.d8c, o.d90, o.s1510, o.s1514,
                 o.s1518[0], o.s1518[1], o.s1518[2], o.s1518[3], rows, units, differ);
            for (const hr::MirrorDrawItem& d : set)
                if (d.lod.have && (d.name.find("Tree") != std::string::npos || d.name.find("LonLon") != std::string::npos))
                    logf("hr mirror draw: LOD words of %s %#llx: Q+0x34 %g +0x38 %d +0x3c %d +0x40 %g +0x44 %g +0x48 %g b+0x84 %d kind %u "
                         "+0x88 %#x (%llu writes, %llu coefficient stores)", d.name.c_str(), (unsigned long long)d.id, d.lod.q34, d.lod.q38, d.lod.q3c, d.lod.q40,
                         d.lod.q44, d.lod.q48, d.lod.q84, d.lod.kind, d.lod.q88, (unsigned long long)d.lod.writes,
                         (unsigned long long)d.lod.coef_writes);
        }
    }
    const hr::TargetDesc& t = g->renderer.target();
    // (the Main scene's env set now: its ShadowPrePassParam against the one the targets were made with)
    if (!job.env_set.empty()) {
        hr::ShadowPrePassParam spp;
        std::string why;
        if (!hr::load_shadow_prepass_param(*g->assets->romfs, job.env_set, spp, why))
            logf("hr mirror draw at present %lld: env set %s: no ShadowPrePassParam: %s", (long long)present, job.env_set.c_str(), why.c_str());
        else {
            const int full = spp.full() ? 1 : 0, sds = spp.use_static_depth_shadow ? 1 : 0;
            const int t_full = t.shadow_prepass_full != 0, t_sds = t.use_static_depth_shadow != 0;   // (-1: taken as 1)
            logf("hr mirror draw at present %lld: env set %s: shadow pre-pass full %d, static depth shadow %d%s", (long long)present,
                 job.env_set.c_str(), full, sds,
                 full == t_full && sds == t_sds ? " (as the targets)"
                                                                                    : " (the targets differ: STOPGAP(env-set-switch))");
        }
    }
    std::memcpy(scene.camera.eye, cam.eye, sizeof cam.eye);
    std::memcpy(scene.camera.target, cam.at, sizeof cam.at);
    std::memcpy(scene.camera.up, cam.up, sizeof cam.up);
    scene.camera.fovy = cam.fovy, scene.camera.near = cam.near_, scene.camera.far = cam.far_;
    // (the local shadows hr draws: the lights' cameras and blocks through libs, the casters from hr's lists)
    scene.local_shadow_draw_list.clear();
    if (const hr::SceneInputs::LocalShadowInputs* in = scene.local_shadow()) {
        float view[12], proj[16];
        hr::camera_matrices(scene.camera, cam.aspect, view, proj);
        std::memcpy(view, in->view, sizeof view);
        std::string note;
        scene.local_shadow_draw_list = hr::local_shadow_draws(*in, scene.local_shadow_lists, view, proj, g->renderer.target().width, g->renderer.target().height, note);
        size_t found = 0, wanted = 0;
        for (hr::SceneInputs::LocalShadowDraw& d : scene.local_shadow_draw_list)
            for (const auto& [unit, shape] : d.shapes) {
                wanted++;
                if (const auto u = inst_of_unit.find(unit); u != inst_of_unit.end()) d.casters.emplace_back(u->second, shape), found++;
            }
        logf("hr mirror draw at present %lld: local shadows to draw: %zu lights, %zu of %zu casters' shapes have an hr instance:%s", (long long)present,
             scene.local_shadow_draw_list.size(), found, wanted, note.c_str());
    }
    scene.have_view_record = true;
    std::memcpy(scene.view_record.view, cam.view, sizeof cam.view);
    scene.view_record.near = cam.near_, scene.view_record.far = cam.far_, scene.view_record.fovy = cam.fovy;
    scene.view_record.aspect = cam.aspect;
    // (the environment game logic left (MirrorEnv: the palette values by the game's own blended getters, EV / EV', the main
    // light); STOPGAP(mirror-draw-env): before the first handover, BlankScene's with a fixed sun. The sky, the env cube's
    // and the volume fog's inputs are not handed over yet)
    if (job.env.have) {
        const hr::PaletteScene ps = hr::mirror_palette_scene(job.env);
        scene.apply(ps);
        hr::mirror_sun_travel(job.env, scene.sun_travel);
        // (the light probes: the folder the bake streaming requested (f_80fd2c00), Bake/Probe/Scene/<map>, loaded once per
        // folder for the probe streaming's position; the pointer table into gsys_user5. The slots and points are the
        // game's (lighting_of above))
        if (!job.env.probe_folder.empty() && job.env.probe_folder != g->probe_folder) {
            g->probe_folder = job.env.probe_folder;
            g->probes.unload();
            const std::string pre = "Bake/Probe/Scene/";
            const std::string map = g->probe_folder.rfind(pre, 0) == 0 ? g->probe_folder.substr(pre.size()) : g->probe_folder;
            std::string why;
            // (the probe streaming's player position (0x80840638); before its first call, the camera's eye)
            float at[3];
            std::memcpy(at, lit.have_position[1] ? lit.position[1] : cam.eye, sizeof at);
            logf("hr mirror draw: probes %s for %s (%.6g, %.6g, %.6g)", map.c_str(), lit.have_position[1] ? "the probe streaming's position" : "the camera's eye (no position taken)", at[0], at[1], at[2]);
            if (!g->probes.load(*g->dev, g->renderer.pool(), *g->assets, map, at, why))
                logf("hr mirror draw: probes %s: %s", map.c_str(), why.c_str());
            else {
                std::string notes;
                for (const std::string& n : g->probes.notes) notes += "; " + n;
                logf("hr mirror draw: probes %s: %s%s", map.c_str(), g->probes.empty() ? "no files" : "loaded", notes.c_str());
            }
        }
        std::memcpy(scene.probe_table, g->probes.table, sizeof scene.probe_table);
        // (the bake files: hr's streaming (hr::Bake, the grid mode) for the game's reference position, the bake grid's
        // player position (0x8083fc9c); the map is the probe folder's (STOPGAP(bake-stream-base)); WorldAabbMin / Max and
        // IsEnableBakeTextureLOD from its GameBancParam chain (load_map). The words are the game's: they select records
        // by the game's slots, which hr's slot order (STOPGAP(bake-load-order)) must match)
        if (!g->probe_folder.empty() && lit.have_position[0]) {
            const std::string pre = "Bake/Probe/Scene/";
            const std::string base = g->probe_folder.rfind(pre, 0) == 0 ? g->probe_folder.substr(pre.size()) : g->probe_folder;
            std::string why;
            if (base != g->bake_base) {
                g->bake_desc = hr::MapDesc();
                hr::MapQuery q;
                q.base = base;
                if (!hr::load_map(*g->assets->romfs, q, g->bake_desc, why))
                    logf("hr mirror draw: bake %s: GameBancParam: %s (the constructor's box)", base.c_str(), why.c_str());
                g->bake_base = base;
                hr::Bake::Stream st;
                const hr::MapDesc& md = g->bake_desc;
                st.base = base, st.texture_lod = md.bake_texture_lod;
                st.min[0] = md.world_aabb_min[0], st.min[1] = md.world_aabb_min[2], st.max[0] = md.world_aabb_max[0], st.max[1] = md.world_aabb_max[2];
                g->bake_have = g->bake.start(*g->dev, g->renderer.pool(), *g->assets, st);
                for (const std::string& n : g->bake.notes) logf("hr mirror draw: bake %s: %s", base.c_str(), n.c_str());
                g->bake.notes.clear();
            }
            if (!g->bake.update(lit.position[0], why)) logf("hr mirror draw: bake %s: %s", base.c_str(), why.c_str());
            if (g->bake.changed) {
                std::string notes;
                for (const std::string& n : g->bake.notes) notes += "; " + n;
                logf("hr mirror draw at present %lld: bake %s for (%.6g, %.6g)%s", (long long)present, base.c_str(), lit.position[0][0],
                     lit.position[0][2], notes.c_str());
            }
            g->bake.notes.clear();
            if (g->bake_have) {
                // (the words: libs' bind of each model's key in hr's files; a model without a key keeps the game's words. The
                // game's words are the check: the place inside the slot and the data element must be the same, the slot
                // need not be. HR_BAKE_GAME_WORDS: the game's words are used)
                static const bool game_words = std::getenv("HR_BAKE_GAME_WORDS") != nullptr;
                std::map<uint32_t, std::pair<uint32_t, uint32_t>> own_words = bake_words;
                uint32_t bound = 0, unbound = 0, same = 0, other = 0;
                std::vector<hr::Bake::Option> options;
                for (const auto& [row, o] : lit.bake_options) {
                    if (options.size() <= row) options.resize(row + 1);
                    options[row] = {o.first, o.second};
                }
                g->bake.set_options(options);
                std::string option_text;
                for (size_t i = 0; i < options.size(); i++)
                    if (!options[i].name.empty()) option_text += " " + std::to_string(i) + ":" + options[i].name + (options[i].enabled ? "" : "(off)");
                std::map<std::tuple<uint64_t, uint32_t, const void*>, std::pair<uint32_t, uint32_t>> by_key;
                for (const auto& [i, key] : bake_keys) {
                    const auto [it, fresh] = by_key.try_emplace({key.guid, key.check, inst[i].model}, gsys::BakeWords::None, gsys::BakeWords::None);
                    if (fresh) g->bake.words(key, inst[i].model && !inst[i].model->res().models.empty() ? &inst[i].model->res().models[0] : nullptr, it->second.first, it->second.second);
                    const auto& w = it->second;
                    (w.first >> 30 == 2 || w.second >> 30 == 2 ? bound : unbound)++;
                    own_words[i] = w;
                    const auto game = bake_words.find(i);
                    if (game == bake_words.end()) continue;
                    auto place = [](uint32_t x) { return x >> 30 == 2 ? ((x & 0xfffffu) - 1) % 0x1600 | ((x & 0xfffffu) - 1) / 0x16000 << 16 : x; };
                    if (w.first == gsys::BakeWords::None && w.second == gsys::BakeWords::None && game->second.first >> 30 == 2 && inst[i].model) {
                        std::string mats;
                        if (!inst[i].model->res().models.empty())
                            for (const auto& m : inst[i].model->res().models[0].materials) {
                                mats += " " + m.name + "[";
                                for (const std::string& t : m.samplers) mats += t + " ";
                                mats += "]";
                            }
                        const float* w3 = inst[i].world;
                        bool scene_reads = false;
                        for (const auto& d : inst[i].model->draws) scene_reads |= reads_probe_light(d);
                        logf("hr mirror draw: probe: %s at %g %g %g: its program %s gsys_user6; unit slot %u%s, point %g %g %g; instance slot %u",
                             inst[i].model->name.c_str(), w3[3], w3[7], w3[11], scene_reads ? "reads" : "does not read", inst[i].probe_slot,
                             inst[i].probe_given ? "" : " (no point)", inst[i].probe_point[0], inst[i].probe_point[1], inst[i].probe_point[2],
                             i < instance_probe_slot.size() ? instance_probe_slot[i] : 0);
                        logf("hr mirror draw: bake: %s is bound in the game (%x %x), not in hr: %s; materials%s", inst[i].model->name.c_str(),
                             game->second.first, game->second.second, g->bake.describe(key).c_str(), mats.c_str());
                    }
                    (place(game->second.first) == place(w.first) && place(game->second.second) == place(w.second) ? same : other)++;
                }
                {
                    // (who reads the per-model probe light: with the unit's slot, with the record's, with neither)
                    std::map<std::string, std::array<uint32_t, 4>> readers;   // (by name: instances, unit slot, record slot, neither)
                    uint32_t both = 0, unlike = 0;
                    for (uint32_t i = 0; i < inst.size(); i++) {
                        if (!inst[i].model) continue;
                        bool reads = false;
                        for (const auto& d : inst[i].model->draws) reads |= reads_probe_light(d);
                        const uint32_t own = i < instance_probe_slot.size() ? instance_probe_slot[i] : 0;
                        if (own && inst[i].probe_given) both++, unlike += own != inst[i].probe_slot;
                        if (!reads) continue;
                        auto& r = readers[inst[i].model->name];
                        r[0]++, r[1] += inst[i].probe_given, r[2] += own != 0, r[3] += !inst[i].probe_given && !own;
                    }
                    std::string text;
                    for (const auto& [n, r] : readers)
                        text += " " + n + " " + std::to_string(r[0]) + "/" + std::to_string(r[1]) + "/" + std::to_string(r[2]) + "/" + std::to_string(r[3]) + ";";
                    logf("hr mirror draw at present %lld: probe light readers (instances/unit slot/record slot/neither):%s; record slots handed over %llu times for %zu instances; both %u, unlike %u",
                         (long long)present, text.c_str(), (unsigned long long)lit.instance_probe_calls, lit.instance_probe.size(), both, unlike);
                }
                logf("hr mirror draw at present %lld: bake keys handed over: %llu by unit, %llu by instance, %llu by placement; %llu erased; held: %zu units, %zu instances",
                     (long long)present, (unsigned long long)lit.bake_key_calls[0], (unsigned long long)lit.bake_key_calls[1],
                     (unsigned long long)lit.bake_key_calls[2], (unsigned long long)lit.bake_key_erased, lit.unit_bake_key.size(), lit.instance_bake_key.size());
                logf("hr mirror draw at present %lld: bake words from %zu keys: %u bound, %u unbound; against the game's: %u the same place, %u another; options%s",
                     (long long)present, bake_keys.size(), bound, unbound, same, other, option_text.c_str());
                scene.bake_words = game_words ? bake_words : own_words;
                scene.bake_records = g->bake.records;
                // (the cross-check: the game's words' slots against hr's records)
                std::map<uint32_t, uint32_t> slots;
                uint32_t beyond = 0;
                const size_t n_rec = g->bake.records.size() / 32;
                for (const auto& [i, w] : bake_words)
                    for (uint32_t x : {w.first, w.second})
                        if (x >> 30 == 2) {
                            const uint32_t r = x & 0x3fffffffu;
                            slots[(r - 1) / 0x1600 % 16]++;
                            if (r >= n_rec) beyond++;
                        }
                std::string sl;
                for (const auto& [k, c] : slots) sl += " " + std::to_string(k) + ":" + std::to_string(c);
                logf("hr mirror draw at present %lld: bake words %zu instances; the game's slots (slot:words)%s; %u words beyond hr's %zu records",
                     (long long)present, bake_words.size(), sl.c_str(), beyond, n_rec);
            }
        }
        // (the precomputed culling: libs' boxes and lists for the positions of the game's last finished update, against that
        // update's active boxes and lists. The drawn baked instances of hidden
        // placements are counted: a pre-actor's must be none)
        hr_host_hidden_boxes hidden_in;
        static hr_host_hidden_boxes_result hidden_game;
        if (mirror_hidden_boxes(hidden_in, hidden_game)) {
            const hr::HiddenBoxes::Capacities cap{hidden_in.candidates, hidden_in.active, hidden_in.kept, hidden_in.entries};
            if (g->hidden_stage != hidden_in.stage || !(cap == g->hidden_capacities)) {
                g->hidden_stage = hidden_in.stage, g->hidden_capacities = cap;
                g->hidden_boxes.start(*g->assets->romfs, hidden_in.stage, cap);
            }
            std::vector<std::array<float, 3>> positions{{hidden_in.eye[0], hidden_in.eye[1], hidden_in.eye[2]}};
            if (hidden_in.second_position) positions.push_back({hidden_in.eye[0], hidden_in.player[1], hidden_in.eye[2]});
            for (uint32_t i = 0; i < hidden_in.base_count; i++) positions.push_back({hidden_in.base[i][0], hidden_in.base[i][1], hidden_in.base[i][2]});
            g->hidden_boxes.step(positions, hidden_in.event_running != 0);
            const std::vector<uint64_t> active = g->hidden_boxes.active_boxes(), game(hidden_game.active, hidden_game.active + hidden_game.active_count);
            uint32_t same = 0, other = 0, game_only = 0;
            std::map<uint64_t, uint32_t> lists;
            for (const auto& x : g->hidden_boxes.lists()) lists[x.box] = (x.loaded ? x.count : 0x7fffffffu) | (x.active ? 0x80000000u : 0);
            for (uint32_t i = 0; i < hidden_game.list_count; i++) {
                const auto it = lists.find(hidden_game.list_box[i]);
                (it == lists.end() ? game_only : it->second == hidden_game.list_size[i] ? same : other)++;
            }
            logf("hr mirror draw at present %lld: hidden boxes of %s: %zu positions (second %u, %u base), event %u: active %zu, the game's %u: %s; lists %zu, the "
                 "game's %u: %u the same, %u another, %u only in the game; game state %u flags %x / %x; capacities %d %d %d %d",
                 (long long)present, hidden_in.stage, positions.size(), hidden_in.second_position, hidden_in.base_count, hidden_in.event_running,
                 active.size(), hidden_game.active_count, active == game ? "the same boxes in the same order" : "DIFFERENT", lists.size(),
                 hidden_game.list_count, same, other, game_only, hidden_game.state, hidden_in.flags48, hidden_game.flags4c, cap.candidates, cap.active,
                 cap.kept, cap.entries);
            std::set<uint64_t> hidden_keys;
            for (uint64_t id : g->hidden_boxes.hidden_placements()) hidden_keys.insert(game::MakeBakeKey(id, 0).guid);
            uint32_t keyed_drawn = 0, hidden_drawn = 0;
            for (const auto& [i, key] : bake_keys) {
                keyed_drawn++;
                if (!hidden_keys.count(key.guid)) continue;
                if (hidden_drawn++ < 20) logf("hr mirror draw: hidden boxes: %s is drawn, its placement is hidden", inst[i].model ? inst[i].model->name.c_str() : "?");
            }
            logf("hr mirror draw at present %lld: hidden boxes: %zu placements hidden; of %u drawn instances with a key %u are of a hidden placement",
                 (long long)present, hidden_keys.size(), keyed_drawn, hidden_drawn);
            for (const std::string& n : g->hidden_boxes.notes) logf("hr mirror draw: hidden boxes: %s", n.c_str());
            g->hidden_boxes.notes.clear();
        }
        // (the foliage: the map's banc's placement files (GameBancParam's Banc.Main, as the zoo; the names
        // foliage_scene_setup takes are logged for the cross-check), hr's own culling, LOD and draw lists. The blocks not
        // derived yet come from the capture of the sample with this map (STOPGAP(foliage-ctx), STOPGAP(foliage-blocks), as
        // in the zoo); the wind and the step rate are the game's (cull_frame_begin))
        constexpr bool kFoliage = true;
        if (kFoliage && !g->bake_desc.banc_main.empty() && g->bake_desc.banc_main != g->foliage_banc && g->dev->caps.mesh) {
            g->foliage_banc = g->bake_desc.banc_main;
            g->renderer.set_foliage(nullptr);
            g->foliage.unload();
            hr::FoliageOptions fo;
            std::vector<std::string> notes;
            std::string run;
            // (the repository: the output directory's part before /work/oot/runs/)
            const size_t wr = out_dir.find("/work/oot/runs/");
            const std::string repo = wr == std::string::npos ? std::string(".") : out_dir.substr(0, wr);
            std::error_code ec;
            for (const auto& e : std::filesystem::directory_iterator(repo + "/games/oot/zoo/samples", ec)) {
                if (e.path().extension() != ".toml") continue;
                std::ifstream in(e.path());
                std::string line, base, r;
                while (std::getline(in, line)) {
                    auto val = [&](const char* key) -> std::string {
                        if (line.rfind(key, 0) != 0) return "";
                        const size_t a = line.find('"'), b = a == std::string::npos ? a : line.find('"', a + 1);
                        return b == std::string::npos ? "" : line.substr(a + 1, b - a - 1);
                    };
                    if (auto v = val("base ="); !v.empty()) base = v;
                    if (auto v = val("run ="); !v.empty() && r.empty()) r = v;
                }
                if (base == g->bake_base && !r.empty()) run = r;
            }
            std::string why;
            // (the foliage manager's parameter blocks handed over by the game (engine blocks 0x20e00 | k, model_mirror.c
            // foliage_blocks_handover: {u32 manager offset, u32 size, bytes}): engine-computed (pure function), in place of
            // a capture's (STOPGAP(foliage-blocks)). The moss parameters are the 0x4800-byte block)
            uint32_t handed = 0;
            for (uint32_t k = 0; k < 16; k++) {
                long long at = 0;
                const std::vector<uint8_t>* b = engine_block_at(0x20e00 | k, at);
                if (!b || b->size() < 8) continue;
                uint32_t off = 0, size = 0;
                std::memcpy(&off, b->data(), 4), std::memcpy(&size, b->data() + 4, 4);
                std::vector<uint8_t> v(b->begin() + 8, b->end());
                std::vector<uint8_t>* to = off == 0x18 ? &fo.node_pool : off == 0xa8 ? &fo.shoot_branch : off == 0x130 ? &fo.shoot_leaf
                                         : off == 0x1b8 ? &fo.leaf_a280 : off == 0x250 ? &fo.leaf_4000 : off == 0x2d8 ? &fo.flower_6000
                                         : off == 0x4f8 ? &fo.forest_params : size == 0x4800 ? &fo.moss_params : nullptr;
                char nb[96];
                std::snprintf(nb, sizeof nb, "handed M+%#x (%#x bytes, present %lld)%s", off, size, at, to ? "" : ": not used");
                notes.push_back(nb);
                if (to) *to = std::move(v), handed++;
            }
            if (handed) notes.push_back("the parameter blocks from the game");
            else if (run.empty()) notes.push_back("no sample with this map: the blocks not derived are zeros");
            else if (!zoo::load_captured_foliage(repo + "/work/oot/runs/" + run, fo.shoot_leaf, fo.shoot_branch, fo.moss_params, fo.forest_params, notes, why))
                notes.push_back("no captured blocks: " + why);
            else zoo::load_captured_foliage_leaf(repo + "/work/oot/runs/" + run, fo.node_pool, fo.leaf_a280, fo.leaf_4000, fo.flower_6000, notes);
            const bool ok = g->foliage.load(*g->dev, g->renderer.pool(), g->renderer.programs(), *g->assets, g->foliage_banc, fo, notes, why);
            std::string nl;
            for (const std::string& n : notes) nl += "; " + n;
            logf("hr mirror draw: foliage %s (blocks from %s): %s, %zu kinds%s", g->foliage_banc.c_str(), run.empty() ? "none" : run.c_str(),
                 ok ? "loaded" : why.c_str(), g->foliage.kinds.size(), nl.c_str());
            if (ok && !g->foliage.empty()) g->renderer.set_foliage(&g->foliage);
        }
        // (UboCtx through libs: gsys::FoliageCullContext::UpdateCtxBlocks on vegetation_ctx_update's entry state (engine
        // block 0x23400 | view, model_mirror.c mirror_foliage_ctx_inputs; hr/foliage_ctx_port.cpp): view 0's copy 0, which
        // the main view's foliage draws bind; the cascades' copies differ only at Foliage::kCtxCopyWord, which hr sets. The
        // game's copies (engine block 0x20f00 | view << 4 | copy, mirror_foliage_ctx) are check values (hr::port_check))
        if (!g->foliage.empty()) {
            g->foliage.given.ctx.clear();
            long long at = 0;
            const std::vector<uint8_t>* in = engine_block_at(EB_FOLIAGE_CTX_IN, at);
            hr::FoliageCtxPort fc;
            std::string why;
            if (!in)
                logf("hr mirror draw at present %lld: INPUTS INCOMPLETE: foliage UboCtx: vegetation_ctx_update's inputs not handed over", (long long)present);
            else if (!hr::foliage_ctx_port_run(*in, fc, why))
                logf("hr mirror draw at present %lld: INPUTS INCOMPLETE: foliage UboCtx: %s", (long long)present, why.c_str());
            else {
                std::string inc;
                for (const std::string& m : fc.incomplete) inc += (inc.empty() ? "" : "; ") + m;
                for (size_t k = 0; k < fc.copies.size(); k++) {   // (check value: the game's copy k of the same present)
                    long long at2 = 0;
                    const std::vector<uint8_t>* c = engine_block_at(0x20f00 | (uint32_t)k, at2);
                    if (!c || at2 != at) continue;
                    const std::string item = "foliage UboCtx copy " + std::to_string(k);
                    hr::port_check(item.c_str(), at, fc.copies[k].data(), fc.copies[k].size(), c->data(), c->size());
                }
                if (!inc.empty()) logf("hr mirror draw at present %lld: INPUTS INCOMPLETE: foliage UboCtx: %s", (long long)present, inc.c_str());
                else if (!fc.copies.empty() && fc.copies[0].size() >= 0x700) g->foliage.given.ctx = fc.copies[0];
                logf("hr mirror draw at present %lld: foliage UboCtx through libs (present %lld): %zu copies%s", (long long)present, at,
                     fc.copies.size(), inc.empty() ? "; drives the draws" : "");
            }
        }
        // (the light set: the env set's files (read_light_set), once per set, and the handed intensities (apply_lights))
        if (!job.env_set.empty() && job.env_set != g->light_set_name) {
            g->light_set_name = job.env_set, g->light_set = hr::LightSet();
            std::string why;
            g->light_set_have = hr::read_light_set(*g->assets->romfs, job.env_set, g->light_set, why);
            logf("hr mirror draw: env set %s: light set %s", job.env_set.c_str(), g->light_set_have ? g->light_set.list.c_str() : why.c_str());
        }
        if (g->light_set_have)
            logf("hr mirror draw at present %lld: light set: %s (chara %g, sub %g, field obj %g, add spec %g)", (long long)present,
                 scene.apply_lights(g->light_set, ps).c_str(), ps.chara_light, ps.sub_chara_light, ps.field_obj_light, ps.add_spec_light);
        std::string missing;
        for (const std::string& m : ps.missing) missing += " " + m;
        logf("hr mirror draw at present %lld: environment (%llu applies): EV %.4f, EV' %.4f, weight %.3f, sun travel (%.4f, %.4f, %.4f), sun colour "
             "(%.4f, %.4f, %.4f) x %.4f, sky ambient (%.4f, %.4f, %.4f), white balance %.1f / %.2f%s%s",
             (long long)present, (unsigned long long)job.env.applies, ps.ev, ps.ev_adapted, job.env.weight, scene.sun_travel[0],
             scene.sun_travel[1], scene.sun_travel[2], ps.sun_color[0], ps.sun_color[1], ps.sun_color[2], ps.sun_intensity,
             ps.sky_ambient[0], ps.sky_ambient[1], ps.sky_ambient[2], job.env.value.count(0x2e) ? job.env.value.at(0x2e) : 0.0f,
             job.env.value.count(0x2f) ? job.env.value.at(0x2f) : 0.0f, missing.empty() ? "" : "; missing:", missing.c_str());
        // (the sky: the env set's SkyParam and skybin (files), its frame fields from the handed values (hr::sky_frame), the
        // blocks from the main camera; the sky light block for sky_analyze; the sky fog words (B14))
        if (!job.env_set.empty() && job.env_set != g->sky_set) {
            g->sky_set = job.env_set, g->sky_have = false;
            std::string why;
            if (!hr::load_sky_param(*g->assets->romfs, job.env_set, g->sky_param, why) ||
                !hr::load_skybin(*g->assets->romfs, g->sky_param.name, g->sky_luts, why))
                logf("hr mirror draw: env set %s: no sky: %s", job.env_set.c_str(), why.c_str());
            else
                g->sky_have = true, logf("hr mirror draw: env set %s: sky %s, skybin %s", job.env_set.c_str(), g->sky_param.file.c_str(),
                                         g->sky_luts.file.c_str());
        }
        float lb[16];
        hr::sky_light_block(ps, scene.sun_travel, lb);
        std::copy(lb, lb + 16, scene.sky_in.light);
        hr::SkyFrame f;
        float b74 = 0;
        if (g->sky_have) {
            hr::SkyValues sv;
            std::vector<std::string> miss;
            hr::mirror_sky_values(job.env, sv, miss);
            hr::sky_frame(g->sky_param, sv, job.env.exposure_adapted, scene.sun_travel, job.env.rendering_mode, f);
            // (scene_rendering_mode_apply 0x80ea2840 on the port (hr/rendering_mode_port.h), from the last call's hand-over
            // (EB_RENDERING_MODE; the engine calls it at a stage's setup, and its stores stand until the next call): both
            // skies' ground colour (+0xa48..+0xa54) and the cube cull far ([L+0x30f0]+0x14) come from it; the rendering
            // mode byte's rules above stay for the presents without a block. The check values: the engine's skies and cube
            // far at the compared present (EB_RENDERING_MODE_NOW))
            hr::RenderingModeRun rm;
            if (const auto bb = lit.engine_blocks.find(EB_RENDERING_MODE); bb != lit.engine_blocks.end() && !bb->second.empty()) {
                const auto last = std::prev(bb->second.end());
                rm = hr::rendering_mode_run(last->second);
                std::string now = "none";
                if (const auto nb = lit.engine_blocks.find(EB_RENDERING_MODE_NOW); nb != lit.engine_blocks.end())
                    if (const auto it = nb->second.find(present); it != nb->second.end() && it->second.size() == sizeof(rm_now)) {
                        rm_now w;
                        std::memcpy(&w, it->second.data(), sizeof w);
                        int eq = 0, of = 0;
                        for (int k = 0; k < 2; k++)
                            if (w.sky_have[k] && rm.sky_have[k]) of++, eq += std::memcmp(w.sky_ground[k], rm.sky_ground[k], 0x10) == 0;
                        if (w.cube_have && rm.cube_have) of++, eq += std::memcmp(&w.cube_far, &rm.cube_far, 4) == 0;
                        now = std::to_string(eq) + "/" + std::to_string(of) + " equal (mode now " + std::to_string(w.mode) + ")";
                    }
                logf("hr mirror draw at present %lld: scene_rendering_mode_apply port on the call at present %lld: %s; mode %d, regions %d/%d "
                     "equal%s, %d calls replayed; sky ground a %g / %g, cube far %g, cascades on %u, env dc8 %g; against the engine "
                     "now: %s;%s",
                     (long long)present, last->first, rm.ran ? "ran" : ("NOT RUN: " + rm.why).c_str(), rm.mode, rm.regions_equal,
                     rm.regions, rm.differ.c_str(), rm.calls, rm.sky_ground[0][3], rm.sky_ground[1][3], rm.cube_far, rm.cascades_on,
                     rm.env_dc8, now.c_str(), rm.hooks.c_str());
                if (rm.ran && rm.sky_have[0]) std::copy(rm.sky_ground[0], rm.sky_ground[0] + 4, f.ground);
            }
            float view[12], proj[16];
            hr::camera_matrices(scene.camera, cam.aspect, view, proj);
            hr::sky_dims_block(f, scene.sky_in.dims);
            hr::sky_atmosphere_block(f, cam.eye[1], cam.near_, cam.far_, scene.sky_in.atmosphere);
            hr::sky_view_block(f, proj, view, cam.near_, cam.far_, 1.0f, 0, scene.sky_in.view);
            scene.sky_in.volume = &g->sky_luts.part[1];
            scene.sky_on = true;
            b74 = hr::sky_set_b74(f, cam.eye[1]);
            // (the env cube, as the zoo builds it: the face cameras' eye (STOPGAP(cube-eye)), the cull camera's near / far
            // by the rendering mode (mgr+0x14: 45 in mode 0, else 100), the cube sky's blocks from sky_frame_cube with
            // 2^-EV (scene+0xdb0), its atmosphere block from the main view's eye y, near and far, one view block per face
            // with s2 = SkyCubeMapCoef x 2^-EV / 2^-EV')
            {
                hr::SceneInputs::EnvCube& C = scene.cube_in;
                if (cube_frame.ran && !cube_frame.cameras.empty()) cube_frame.cameras[0].eye(C.eye);
                else scene.cube_eye(C.eye);
                C.cull_near = 0.1f, C.cull_far = job.env.rendering_mode > 0 ? 100.0f : 45.0f;
                hr::SkyFrame fc;
                const float rec = std::exp2(-job.env.ev);
                hr::sky_frame_cube(f, rec, fc);
                if (rm.ran && rm.sky_have[1]) std::copy(rm.sky_ground[1], rm.sky_ground[1] + 4, fc.ground);   // ([S+0xca0])
                if (rm.ran && rm.cube_have) C.cull_far = rm.cube_far;
                hr::sky_atmosphere_block(fc, cam.eye[1], cam.near_, cam.far_, C.sky_atmosphere);
                const float s2 = f.cube_coef * (rec / job.env.exposure_adapted);
                for (int face = 0; face < 6; face++) {
                    const hr::Camera fcam = hr::cube_face_camera(face, C.eye, C.cull_near, C.cull_far);
                    float fv[12], fp[16];
                    hr::camera_matrices(fcam, 1.0f, fv, fp);
                    hr::sky_view_block(fc, fp, fv, C.cull_near, C.cull_far, s2, 0, C.sky_view[face]);
                }
                C.sky = true;
                scene.cube_on = true;
                logf("hr mirror draw at present %lld: env cube: eye (%.3f, %.3f, %.3f), cull %g..%g, s2 %.6f", (long long)present, C.eye[0],
                     C.eye[1], C.eye[2], C.cull_near, C.cull_far, s2);
            }
            std::string m;
            for (const std::string& x : miss) m += " " + x;
            logf("hr mirror draw at present %lld: sky on (rendering mode %d, sun %.4f x %.4g, clock blend %.4f)%s%s", (long long)present,
                 job.env.rendering_mode, f.color[0], f.p718, f.p860, m.empty() ? "" : "; missing:", m.c_str());
        }
        // (the volume fog: the palette part as the game's getters and env_volume_fog_set_fill gave it, the WorldParam's
        // part from the file the WorldMgr selected; the run-time state a first frame's (STOPGAP(mirror-fog-state)); no
        // VolumeFogArea records and no height map yet (STOPGAP(mirror-fog-areas)))
        // (the select's argument is the file's path, Work/WorldMgr/WorldParam/<name>.game__wm__WorldParam.gyml: hr's loader
        // takes the name)
        std::string wname = job.env.world_param;
        const std::string wpre = "Work/WorldMgr/WorldParam/", wsuf = ".game__wm__WorldParam.gyml";
        if (wname.rfind(wpre, 0) == 0) wname = wname.substr(wpre.size());
        if (wname.size() > wsuf.size() && wname.compare(wname.size() - wsuf.size(), wsuf.size(), wsuf) == 0) wname.resize(wname.size() - wsuf.size());
        if (!wname.empty() && wname != g->world_name) {
            g->world_name = wname, g->world = hr::Palette();
            std::string why;
            g->world_have = g->world.load_world_param(*g->assets->romfs, g->world_name, why);
            logf("hr mirror draw: WorldParam %s: %s", g->world_name.c_str(), g->world_have ? "loaded" : why.c_str());
        }
        if (g->world_have) {
            std::vector<std::string> fmiss;
            const hr::VolumeFogPalette fp = hr::mirror_fog_palette(job.env, fmiss);
            scene.fog = hr::volume_fog_scene(fp, g->world);
            scene.volume_fog_on = scene.fog.enabled;
            std::string m;
            for (const std::string& x : fmiss) m += " " + x;
            for (const std::string& x : scene.fog.missing) m += " " + x;
            logf("hr mirror draw at present %lld: volume fog %s (WorldParam %s): %g..%g m, main light x %g, fog1 %s, fog2 %s, scatter fog %s%s%s",
                 (long long)present, scene.volume_fog_on ? "on" : "off", g->world_name.c_str(), scene.fog.start, scene.fog.end,
                 scene.fog.main_light_scale, fp.fog_on[0] ? "on" : "off", fp.fog_on[1] ? "on" : "off", scene.fog.scatter_fog ? "on" : "off",
                 m.empty() ? "" : "; missing:", m.c_str());
        }
        // (the clear flags as the zoo's: env 0x660's alpha with VolumeFogIsEnabled, 0x668 also with VolumeFogDisableScatterFog)
        const bool clear_alpha = scene.fog.enabled, clear_scatter = scene.fog.enabled && !scene.fog.scatter_fog;
        hr::sky_fog_words(g->sky_have ? &f : nullptr, b74, clear_alpha, clear_scatter, scene.sky_fog_item, scene.sky_fog_env);
        scene.sky_fog_on = true;
    } else {
        const float sun[3] = {0.3f, -0.9f, 0.3f};
        const float n = std::sqrt(sun[0] * sun[0] + sun[1] * sun[1] + sun[2] * sun[2]);
        for (int k = 0; k < 3; k++) scene.sun_travel[k] = sun[k] / n;
        logf("hr mirror draw at present %lld: no environment handed over yet: a fixed sun (STOPGAP(mirror-draw-env))", (long long)present);
    }
    scene.prepare_shadow((float)t.width / (float)t.height);
    hr::FrameStats fs;
    std::vector<hr::DrawRecord> recs;
    std::string error;
    std::error_code ec;
    // (the comparator's present: the trace and the targets stay in memory, no files unless it fires)
    const bool cmp = subst_out || cmp_selected(present);
    if (!cmp) std::filesystem::create_directories(out_dir + "/bloom", ec);
    // (the verifier's trace of every draw and dispatch: verify.py inputs aligns hr's passes and draws with the game's)
    g->renderer.set_keep_prepass_depth(cmp);   // (the comparator's depth target: the prepass's depth, a copy)
    const bool traced = cmp ? g->renderer.trace_begin_memory() : g->renderer.trace_begin(out_dir);
    {
        uint32_t with_set = 0, with_item = 0, items = 0;
        for (const hr::Instance& in : inst) {
            with_set += in.has_instance_set;
            uint32_t n = 0;
            for (uint8_t v : in.instanced_items) n += v;
            with_item += n != 0, items += n;
        }
        logf("hr mirror draw at present %lld: instanced shape items: %u instances of a model with an instance set, %u with "
             "instanced items (%u items)", (long long)present, with_set, with_item, items);
        // (the view records: the drawn models without one (they did not reach cull_cpu_shapes 0x800a0058 in view 0), and
        // those whose record skips the cascade part)
        {
            std::map<std::string, uint32_t> none, skip;
            uint32_t with = 0;
            for (const hr::Instance& in : inst) {
                const std::string nm = in.model ? in.model->name : "?";
                if (!in.view_record_given) none[nm]++;
                else with++, (in.vr_entry_74 & 1 || in.vr_1b & 0x18) ? (void)skip[nm]++ : (void)0;
            }
            std::string a, b;
            for (const auto& [n, c] : none) if (a.size() < 1500) a += " " + n + (c > 1 ? " x" + std::to_string(c) : "");
            for (const auto& [n, c] : skip) if (b.size() < 1500) b += " " + n + (c > 1 ? " x" + std::to_string(c) : "");
            logf("hr mirror draw at present %lld: view records: %u instances with one; without:%s; skipping the cascade part:%s", (long long)present, with,
                 a.empty() ? " none" : a.c_str(), b.empty() ? " none" : b.c_str());
        }
        // (the cascade mask inputs: how many instances have them, T's histogram, and T against its formula)
        uint32_t given = 0, shapes = 0, bad = 0, hist[16] = {};
        for (const hr::Instance& in : inst) {
            if (!in.cascade_mask_given) continue;
            given++;
            const uint32_t mb = (in.cascade_r1b & 0x40) ? (in.cascade_r10 >> 5) & 0xf : 0;
            for (size_t s = 0; s < in.cascade_t.size(); s++) {
                if (!in.cascade_e5[s] && !in.cascade_t[s]) continue;
                shapes++, hist[in.cascade_t[s] & 0xf]++;
                bad += (mb & in.cascade_e5[s]) != in.cascade_t[s];
            }
        }
        std::string h;
        for (int t = 0; t < 16; t++)
            if (hist[t]) h += " T" + std::to_string(t) + ":" + std::to_string(hist[t]);
        logf("hr mirror draw at present %lld: cascade mask inputs of present %lld: %u instances, %u shapes with T or e+5,%s; %u with T != "
             "((R+0x10 >> 5) & 0xf if R+0x1b bit 6) & e+5 (a gate failed: R+0x1b bit 4, or e+5 & (0x20 | the model's bits) bit 5)", (long long)present, cmask_at, given, shapes, h.c_str(), bad);
    }
    // (the main view's sun shadow, computed by hr (hr/shadow_port.h) from its entry state: the ranges' inputs (engine
    // block 0x20600 | 0, model_mirror.c mirror_shadow_ranges), the split update's (0x20700), the focus (0x20800: the
    // smoothing's state is past frames'), the view update's, the light's, the bind's (the cull's caster boxes and the
    // module's set-up) and the words' blocks. Its results drive the draws: the cascade transforms, c3's m7 / m8 / m9 /
    // m25 and the cascade cull's record F. hr::port_check compares them with the engine's blocks of the same present:
    // 0x20500 (F at the cull, which also gives the module's set-up words) and engine-c3. The skip words and the cascade
    // cameras matched the engine's (0x20200, 0x20300 | k: HF child and DMT child, present 1500, 1-4 ulp) and are no longer handed over)
    scene.shadow_port.reset();
    scene.shadow_words_on = false;
    scene.sun_shadow_given = false;
    if (const auto rb = lit.engine_blocks.find(0x20600); rb != lit.engine_blocks.end() && !rb->second.empty()) {
        auto rit = rb->second.upper_bound(present);
        if (rit != rb->second.begin()) {
            --rit;
            const long long at = rit->first;
            auto sp = std::make_shared<hr::ShadowPort>();
            std::string why;
            auto block_of = [&](uint32_t id) -> const std::vector<uint8_t>* {   // (the same present's, else none)
                const auto bb = lit.engine_blocks.find(id);
                if (bb == lit.engine_blocks.end()) return nullptr;
                const auto it = bb->second.find(at);
                return it != bb->second.end() ? &it->second : nullptr;
            };
            const std::vector<uint8_t>* split = block_of(0x20700);
            const std::vector<uint8_t>* focus = block_of(0x20800);
            if (!split || !focus)
                logf("hr mirror draw at present %lld: INPUTS INCOMPLETE: the sun shadow's %s block of present %lld", (long long)present,
                     !split ? "split update" : "focus", at);
            hr::ShadowPortBlocks more;
            more.view_update = block_of(EB_SHADOW_VIEW_UPDATE), more.light = block_of(EB_SHADOW_LIGHT);
            more.bind = block_of(EB_SHADOW_BIND), more.words = block_of(EB_SHADOW_WORDS);
            if (more.bind && more.bind->size() >= 0x38 && at == present) {   // (E's views as handed over at this present)
                uint64_t E = 0;
                std::memcpy(&E, more.bind->data() + 0x30, 8);
                if (const uint8_t* eb = scene.guest_objs.find(E, 0x20, hr::GuestTag::kViewPassesObj)) {
                    uint32_t nv = 0;
                    uint64_t va = 0;
                    std::memcpy(&nv, eb + 0x10, 4), std::memcpy(&va, eb + 0x18, 8);
                    if (nv && nv <= 64)
                        if (const uint8_t* vb = scene.guest_objs.find(va, 0x480ull * nv, hr::GuestTag::kViewPassesObj))
                            more.e_views = vb, more.e_view_count = nv;
                }
            }
            if (hr::shadow_port_run(rit->second, split, focus, more, *sp, why)) {
                scene.shadow_port = sp;
                logf("hr mirror draw at present %lld: sun shadow (present %lld): %d cascades, %zu records, fit type %u, depth mode %u; "
                     "split update %s, focus %s, view update %s, bind %s, words %s%s%s",
                     (long long)present, at, sp->cascade_count, sp->planes.size(), (unsigned)sp->fit_type, sp->depth_mode,
                     sp->split_run ? "run" : "not run", sp->focus_run ? "run" : "not run", sp->view_update_run ? "run" : "not run",
                     sp->bind_run ? "run" : "not run", sp->words_run ? "run" : "not run", sp->bind_left.empty() ? "" : ": ", sp->bind_left.c_str());
                if (sp->bind_run && sp->words_run) {
                    // (hr's sun shadow takes the cascades' transforms and the words; scene_inputs.cpp writes the words into
                    // c3's m7, m8, m9 and m25)
                    const float* w = sp->words;   // (m25's order)
                    for (int k = 0; k < hr::SunShadow::kCascades && k < sp->cascade_count; k++) {
                        std::memcpy(scene.shadow.view_proj[k], sp->view_proj[k], sizeof sp->view_proj[k]);
                        std::memcpy(scene.shadow.proj[k], sp->proj[k], sizeof sp->proj[k]);
                        std::memcpy(scene.shadow.tex_from_view[k], w + 16 * k, 0x40);
                    }
                    std::memcpy(scene.shadow.splits, w + 0x110 / 4, 0x10);
                    scene.shadow_words_on = true;
                    static_assert(sizeof sp->words == sizeof scene.shadow_words);
                    std::memcpy(scene.shadow_words, w, sizeof scene.shadow_words);
                    scene.shadow_words_port_check(w, at);
                }
                // (the cascade cull's record F: hr's class functions, counts, planes and skip limits; the skip limits past
                // the split update's count and K+0xd58 without it are the module's set-up (registration): the engine's
                // 0x20500 block's. Without the view update, the class functions are the block's too)
                const std::vector<uint8_t>* fb = block_of(0x20500);
                const bool fb_ok = fb && fb->size() >= 0x80 + 8 * 0x184;
                hr::SceneInputs::SunShadowRecord& F = scene.sun_shadow_rec;
                static_assert(sizeof(hr::SceneInputs::SunShadowRecord::Planes) == 0x184);
                F = {};
                if (fb_ok) {
                    std::memcpy(&F.unk_2b0, fb->data() + 0x34, 4), std::memcpy(&F.shadow_count, fb->data() + 0x3c, 4);
                    std::memcpy(F.skip_limit, fb->data() + 0x40, 0x40);
                }
                uint64_t fns[6] = {};
                if (sp->view_update_run) std::memcpy(fns, sp->record_fns, sizeof fns);
                else if (fb_ok) std::memcpy(fns, fb->data(), sizeof fns);
                F.sphere_fn = fns[0], F.sphere_adj = (int64_t)fns[1], F.box_fn = fns[2], F.box_adj = (int64_t)fns[3];
                F.sphere_resolved = fns[4], F.box_resolved = fns[5];
                if (sp->split_run) {
                    for (int k = 0; k < sp->skip_count; k++) F.skip_limit[k] = sp->skip_limit[k];
                    F.shadow_count = sp->shadow_count;
                }
                const gsys::SunShadowCullSet& c = sp->cull;
                F.cascade_count = c.cascadeCount, F.planes_count = c.planesCount;
                F.records.assign(sp->planes.size(), {});
                for (size_t k = 0; k < sp->planes.size(); k++) {
                    F.records[k].plane_count = sp->planes[k].planeCount;
                    std::memcpy(F.records[k].planes, sp->planes[k].planes, sizeof F.records[k].planes);
                }
                scene.sun_shadow_given = !std::getenv("HR_SUN_SHADOW_RECORD_OFF");
                // (hr's against the engine's blocks)
                if (fb_ok) {
                    if (sp->view_update_run) hr::port_check("sun shadow F: class functions", at, fns, sizeof fns, fb->data(), sizeof fns);
                    hr::port_check("sun shadow F: cascade count", at, &F.cascade_count, 4, fb->data() + 0x30, 4);
                    hr::port_check("sun shadow F: record count", at, &F.planes_count, 4, fb->data() + 0x38, 4);
                    if (sp->split_run) {
                        hr::port_check("sun shadow F: K+0xd58", at, &F.shadow_count, 4, fb->data() + 0x3c, 4);
                        hr::port_check("sun shadow F: skip limits", at, sp->skip_limit, 4ull * sp->skip_count, fb->data() + 0x40, 4ull * sp->skip_count);
                    }
                    for (size_t k = 0; k < F.records.size() && k < 8; k++) {
                        const std::string item = "sun shadow F: record " + std::to_string(k) + "'s planes";
                        hr::port_check(item.c_str(), at, &F.records[k], 0x184, fb->data() + 0x80 + 0x184 * k, 0x184);
                    }
                }
            } else
                logf("hr mirror draw at present %lld: sun shadow on the ports: %s", (long long)present, why.c_str());
        }
    }
    // (the cull's occluder build on the ports, hr/cull_port.h: view 0's O is the main view's occluder [V+0x818], the
    // terrain mask's and the cull's. The engine's O after the build (0x22f00 | view) and m23 (0x23300 | view) are the
    // check values; the producer frustum's side planes differ by the engine's fma noise (the far plane 25000: its
    // cross products' cancelled terms), the cells it reprojects by a few ulps)
    if (!scene.grid_depth_in.empty()) {
        const std::map<uint32_t, hr::BuiltOccluder> built = hr::cull_port_occluders(scene.grid_depth_in, scene.grid_depth_out, scene.engine_grid_m23, present);
        if (const auto b0 = built.find(0); b0 != built.end()) {
            scene.engine_o818 = hr::parse_view_occluder(b0->second.o);
            if (b0->second.grid_agrees) scene.view_depth_grid = std::make_shared<gsys::DepthGridStaging>(b0->second.grid);
            logf("hr mirror draw at present %lld: c3 m23 from hr's occluder build: %s", (long long)present,
                 scene.view_depth_grid ? "taken (the engine's staging up to rounding)" : "NOT TAKEN (no engine staging of this build, or it differs)");
        }
        logf("hr mirror draw at present %lld: the main view's occluder from the port: %s", (long long)present,
             scene.engine_o818 ? "taken" : built.count(0) ? "NOT PARSED" : "not built");
    }
    // (the effects of the compared present on their port: the fog pre-pass draws pass_fog_water's calls, hr/renderer.h set_vfx_port)
    {
        std::string vwhy;
        if (!g->renderer.set_vfx_port(scene.guest_objects(), *g->assets, vwhy) && scene.guest_objects())
            logf("hr mirror draw at present %lld: effects port: %s", (long long)present, vwhy.c_str());
        if (!g->renderer.set_cluster(scene.guest_objects(), *g->assets, vwhy) && scene.guest_objects())
            logf("hr mirror draw at present %lld: light clusters: %s", (long long)present, vwhy.c_str());
        if (!g->renderer.set_local_shadows(scene.local_shadow_draws(), *g->assets, vwhy)) logf("hr mirror draw at present %lld: local shadows: %s", (long long)present, vwhy.c_str());
        if (!g->renderer.set_occlusion(scene.guest_objects(), *g->assets, vwhy) && scene.guest_objects())
            logf("hr mirror draw at present %lld: occlusion depth (hr): %s", (long long)present, vwhy.c_str());
        if (!g->renderer.set_camera_alpha(scene.guest_objects(), *g->assets, vwhy) && scene.guest_objects())
            logf("hr mirror draw at present %lld: camera alpha (hr): %s", (long long)present, vwhy.c_str());
        {   // (N11: hr's env cube face cameras: libs CubeManager::SetupFrame on env_cube_frame_setup's entry state of this
            // present (EB_ENV_CUBE_FRAME_IN, model_mirror.c mirror_env_cube_frame; hr/env_cube_port.h env_cube_frame_run),
            // checked against the gate's record of the same present; the port's faces below take its cameras)
            const hr::EnvCubeFrameRun& fr = cube_frame;
            g->renderer.set_env_cube_frame(fr);
            if (fr.ran)
                logf("hr mirror draw at present %lld: env cube face cameras from hr's SetupFrame: %zu; check: %s; calls: %s", (long long)present,
                     fr.cameras.size(), fr.check.c_str(), fr.log.c_str());
            else
                logf("hr mirror draw at present %lld: env cube face cameras: NOT FROM HR (%s): the mirrored ones", (long long)present, fr.why.c_str());
        }
        {   // (W6: the env cube capture on its port; its calls logged)
            const bool ok = g->renderer.set_env_cube_port(scene.guest_objects(), vwhy);
            if (scene.guest_objects()) {
                const hr::EnvCubeRun& er = g->renderer.env_cube_port();
                std::string miss;
                for (uint64_t a : er.missing) {
                    char b[24];
                    std::snprintf(b, sizeof b, " %#llx", (unsigned long long)a);
                    miss += b;
                }
                logf("hr mirror draw at present %lld: env cube port: %s; %zu ops, listener flags unmatched %u%s%s; calls: %s", (long long)present,
                     ok ? "ran" : vwhy.c_str(), er.ops.size(), er.listener_mismatch, miss.empty() ? "" : "; missing:", miss.c_str(), er.log.c_str());
                logf("hr mirror draw at present %lld: env cube port: %s", (long long)present, er.state.c_str());
            }
        }
        {   // (W3's inputs, hr/occlusion_inputs.h: logged)
            hr::OcclusionInputs oi;
            if (!hr::parse_occlusion(scene.guest_objects(), oi, vwhy)) logf("hr mirror draw at present %lld: occlusion depth: %s", (long long)present, vwhy.c_str());
            else
                logf("hr mirror draw at present %lld: occlusion depth: DBX grid %ux%u, b+0xd %#x, h+0x10 %#x, slot %u, mode %d; blocks view %zu work %zu slot %zu; "
                     "queries %s: flags %#x, %zu objects, %u views, view %u, colour %u; objects block %zu, view block %zu bytes",
                     (long long)present, oi.head.grid_x, oi.head.grid_y, oi.head.head[0xd], (unsigned)(oi.head.head[0x10] | oi.head.head[0x11] << 8), oi.head.head[0x14],
                     oi.head.viewport_mode, oi.view.size(), oi.work.size(), oi.slot.size(), oi.head.have_queries ? "taken" : "none", oi.head.q_flags,
                     oi.queries.size(), oi.head.q_views, oi.head.q_view, oi.head.q_colour, oi.objects.size(), oi.view_block.size());
        }
    }
    const bool rendered = g->renderer.render(inst, scene, fs, error, &recs);
    if (traced && (!cmp || !rendered)) g->renderer.trace_end();   // (the comparator's: after the post chain, below)
    if (!rendered) {
        logf("hr mirror draw at present %lld: render failed: %s", (long long)present, error.c_str());
        return;
    }
    if (g->renderer.cluster_dump("cluster_hr.bin"))   // (the check against the engine's, model_mirror.c's cluster_engine.bin)
        logf("hr mirror draw at present %lld: light clusters: hr's ClusterData in cluster_hr.bin", (long long)present);
    logf("hr mirror draw at present %lld: instance LOD: %u instances ruled, %u above LOD 0; foliage %u draws, %u task steps",
         (long long)present, fs.lod_ruled, fs.lod_above0, fs.foliage_draws, fs.foliage_tasks);
    if (cmp) {
        CmpFrame f;
        f.out_dir = out_dir;
        std::string tsv, bin, why;
        auto put = [&](const char* name, hr::PostImage& im) {
            hr::cmp::Target t;
            t.name = name, t.image.format = (uint32_t)im.format, t.image.width = im.width, t.image.height = im.height;
            t.image.bytes = std::move(im.bytes);
            f.targets[name] = std::move(t);
        };
        // (the targets in pass order, by targets.json's names; one hr lacks is listed as not compared. The scene's
        // before the post chain, as the file mode reads it)
        hr::PostImage im;
        if (g->renderer.sky_ran() && g->renderer.read_post(9, im, why)) put("sky_lut", im);
        {   // (W3: hr's occlusion depth, and its query counts logged in object order)
            std::vector<int64_t> counts;
            if (g->renderer.read_occlusion_depth(im, counts, why)) {
                put("occlusion_depth", im);
                std::string s;
                for (int64_t c : counts) s += " " + std::to_string(c);
                logf("hr mirror draw at present %lld: occlusion queries (hr):%s", (long long)present, s.c_str());
            }
        }
        {   // (W6: the raw cube's face the port's ops drew last: cube_face)
            const int face = g->renderer.env_cube_port_face();
            if (face >= 0 && g->renderer.read_cube_face(face, im, why)) put("cube_face", im);
            logf("hr mirror draw at present %lld: env cube (hr): port faces %u (last %d), face draws %u %u %u %u %u %u", (long long)present,
                 g->renderer.env_cube_port_faces(), face, g->renderer.cube_face_draws()[0], g->renderer.cube_face_draws()[1],
                 g->renderer.cube_face_draws()[2], g->renderer.cube_face_draws()[3], g->renderer.cube_face_draws()[4], g->renderer.cube_face_draws()[5]);
        }
        {   // (W4: hr's camera alpha targets, and the result block's first words logged)
            if (g->renderer.read_camera_alpha(0, im, why)) put("camera_alpha", im);
            if (g->renderer.read_camera_alpha(1, im, why)) put("camera_alpha_depth", im);
            const std::vector<uint32_t>& res = g->renderer.camera_alpha_results();
            if (!res.empty()) {
                std::string s;
                for (size_t k = 0; k < 64 && k < res.size(); k++) s += " " + std::to_string(res[k]);
                logf("hr mirror draw at present %lld: camera alpha results (hr, words 0..63):%s", (long long)present, s.c_str());
            }
        }
        if (g->renderer.read_prepass_depth(im, why)) {
            put("depth", im);
            hr::PostImage ids;   // (the prepass's draw ids: the comparator's pixel attribution)
            if (g->renderer.read_prepass_ids(ids, why)) {
                auto& v = f.targets["depth"].ids;
                v.resize(ids.bytes.size() / 4);
                std::memcpy(v.data(), ids.bytes.data(), v.size() * 4);
            }
        }
        if (g->renderer.read_shadow(1, im, why)) put("nld", im);
        static const char* const kWater[5] = {"water_surface_depth", "water_front_info", "water_front_depth", "water_addition", "water_merge"};
        if (g->renderer.water_ran())
            for (int k = 0; k < 5; k++)
                if (g->renderer.read_water(k, im, why)) put(kWater[k], im);
        for (int k = 0; k < hr::SunShadow::kCascades; k++)
            if (g->renderer.read_shadow(3 + k, im, why)) {
                put(("cascade" + std::to_string(k)).c_str(), im);
                hr::PostImage ids;   // (the cascade's draw ids: the comparator's pixel attribution)
                if (g->renderer.read_cascade_ids(k, ids, why)) {
                    auto& v = f.targets["cascade" + std::to_string(k)].ids;
                    v.resize(ids.bytes.size() / 4);
                    std::memcpy(v.data(), ids.bytes.data(), v.size() * 4);
                } else
                    logf("hr mirror draw: cascade %d: %s", k, why.c_str());
            }
        if (g->renderer.read_shadow(0, im, why)) put("shadow_mask", im);
        if (g->renderer.fog_ran() && g->renderer.read_post(10, im, why)) put("fog_pre_before", im);
        if (g->renderer.fog_ran() && g->renderer.read_post(11, im, why)) put("fog_pre_after", im);
        if (g->renderer.read_post(0, im, why)) put("scene", im);
        {   // (the post chain (the bloom's targets), traced too)
            hr::Tonemap tm;
            std::copy(scene.tonemap_m, scene.tonemap_m + 12, tm.m), tm.k = scene.exposure_k, tm.p = scene.bloom_p;
            tm.bloom_threshold = scene.bloom_threshold, tm.bloom_intensity = scene.bloom_intensity, tm.bloom_clamp = scene.bloom_clamp;
            tm.dof_near = cam.near_, tm.dof_far = cam.far_, tm.dof_run = dof;
            hr::Presented shot;
            if (!g->renderer.present(tm, shot, why)) logf("hr compare at present %lld: no post chain (%s)", (long long)present, why.c_str());
            else if (std::error_code dec; std::filesystem::create_directories(out_dir, dec), !write_png(out_dir + "/final.png", t.width, t.height, shot.rgba))   // (hr's presented frame, viewable)
                logf("hr compare at present %lld: %s/final.png not written", (long long)present, out_dir.c_str());
            else
                logf("hr compare at present %lld: hr's frame: %s/final.png", (long long)present, out_dir.c_str());
        }
        if (traced) g->renderer.trace_end();
        static const char* const kBloom[5] = {"bloom_mask", "bloom_level1", "bloom_level2", "bloom_level3", "bloom_level4"};
        for (int k = 0; k < 5; k++)
            if (g->renderer.read_post(1 + k, im, why)) put(kBloom[k], im);
        g->renderer.trace_take(tsv, bin);
        if (!traced || !hr::cmp::parse_trace(tsv, bin, f.draws, why))
            logf("hr compare at present %lld: no hr draws (%s)", (long long)present, traced ? why.c_str() : "the trace did not start");
        logf("hr compare at present %lld: hr frame kept: %zu targets, %zu draws, trace %zu + %zu bytes", (long long)present,
             f.targets.size(), f.draws.size(), tsv.size(), bin.size());
        if (subst_out) {   // (the substituted mode's frame: handed back, not compared here)
            *subst_out = std::move(f);
            return;
        }
        f.job = std::make_shared<Job>(job);
        {
            std::lock_guard<std::mutex> l(g_cmp.lock);
            g_cmp.ours[present] = std::move(f);
        }
        cmp_try(present);
        return;
    }
    hr::PostImage nld;
    const bool wrote = g->renderer.read_shadow(1, nld, error) && write_image(nld, out_dir + "/bloom/nld.bin");
    // (viewable images: the scene target (bloom/scene.bin; mirror_view.py makes its PNG) and hr's presented frame with the
    // palette's tonemap (white balance, bloom), final.png)
    std::string view_note = "final.png";
    {
        hr::PostImage sc;
        std::string why;
        if (!g->renderer.read_post(0, sc, why) || !write_image(sc, out_dir + "/bloom/scene.bin")) view_note = "no scene.bin (" + why + ")";
        hr::PostImage lut;   // (the sky's in-scatter LUT, pass_sky_lut: the verifier's sky_lut target)
        if (g->renderer.sky_ran() && (!g->renderer.read_post(9, lut, why) || !write_image(lut, out_dir + "/bloom/sky_lut.bin")))
            view_note += "; no sky_lut.bin (" + why + ")";
        if (g->renderer.cube_ran())   // (the env cube: the probe and raw cubes, HSTEX1 with 8 mips x 6 layers, as the zoo writes them)
            for (int which = 0; which < 2; which++) {
                hr::PostImage im;
                const std::string path = out_dir + (which ? "/bloom/cube_raw.bin" : "/bloom/cube_probe.bin");
                if (!g->renderer.read_cube(which, im, why)) {
                    view_note += "; no cube (" + why + ")";
                    break;
                }
                std::vector<uint8_t> h(96, 0);
                std::memcpy(h.data(), "HSTEX1", 6);
                const uint32_t w[14] = {(uint32_t)im.format, 0, (uint32_t)VK_IMAGE_TYPE_2D, im.width, im.height, 1, 8, 6, 0, 0, 4, 1, 0, 0};
                std::memcpy(h.data() + 8, w, sizeof w);
                const uint64_t lv[2] = {96, im.bytes.size()};
                std::memcpy(h.data() + 80, lv, sizeof lv);
                FILE* fo = std::fopen(path.c_str(), "wb");
                if (!fo || std::fwrite(h.data(), 1, h.size(), fo) != h.size() || std::fwrite(im.bytes.data(), 1, im.bytes.size(), fo) != im.bytes.size())
                    view_note += "; " + path + " not written";
                if (fo) std::fclose(fo);
            }
        if (g->renderer.fog_ran())   // (the fog pre-pass pair, BeforeWater / AfterWater: the verifier's fog_pre targets)
            for (int k = 0; k < 2; k++) {
                hr::PostImage fp;
                const std::string n = k ? "fog_pre_after" : "fog_pre_before";
                if (!g->renderer.read_post(10 + k, fp, why) || !write_image(fp, out_dir + "/bloom/" + n + ".bin")) view_note += "; no " + n + ".bin (" + why + ")";
            }
        hr::Tonemap tm;
        std::copy(scene.tonemap_m, scene.tonemap_m + 12, tm.m), tm.k = scene.exposure_k, tm.p = scene.bloom_p;
        tm.bloom_threshold = scene.bloom_threshold, tm.bloom_intensity = scene.bloom_intensity, tm.bloom_clamp = scene.bloom_clamp;
        tm.dof_near = cam.near_, tm.dof_far = cam.far_, tm.dof_run = dof;
        hr::Presented shot;
        if (!g->renderer.present(tm, shot, why) || !write_png(out_dir + "/final.png", t.width, t.height, shot.rgba))
            view_note += "; no final.png (" + why + ")";
    }
    if (FILE* f = std::fopen((out_dir + "/draws.tsv").c_str(), "w")) {
        std::fprintf(f, "model\tlabel\tinstance\ttranslucent\ttx\tty\ttz\tlod\tindices\n");
        for (const hr::DrawRecord& r : recs)
            std::fprintf(f, "%s\t%s\t%u\t%d\t%.4f\t%.4f\t%.4f\t%d\t%u\n", r.model.c_str(), r.label.c_str(), r.instance, r.translucent ? 1 : 0,
                         r.world[3], r.world[7], r.world[11], r.lod, r.index_count);
        std::fclose(f);
    }
    std::map<std::string, uint32_t> held_by_test;
    if (FILE* f = std::fopen((out_dir + "/held.tsv").c_str(), "w")) {
        std::fprintf(f, "mu\tname\ttest\n");
        for (const hr::MirrorHeld& h : job.held) {
            std::fprintf(f, "%#llx\t%s\t%s\n", (unsigned long long)h.id, h.name.c_str(), h.test);
            held_by_test[h.test]++;
        }
        std::fclose(f);
    }
    std::string held;
    for (const auto& [t, k] : held_by_test) held += " " + t + " " + std::to_string(k);
    logf("hr mirror draw at present %lld: left out by the draw tests:%s", (long long)present, held.empty() ? " none" : held.c_str());
    std::string miss;
    for (const auto& [name, k] : missing_names)
        if (miss.size() < 600) miss += " " + name + "x" + std::to_string(k);
    logf("hr mirror draw at present %lld: %zu models, %llu placements (%llu without a loaded model:%s); %u draws (%u translucent); "
         "models loaded %llu, failed %llu; camera eye %g %g %g; nld %s; images %s; out %s",
         (long long)present, set.size(), (unsigned long long)placements, (unsigned long long)missing, miss.c_str(), fs.draws,
         fs.translucent, (unsigned long long)g->loaded, (unsigned long long)g->failed, cam.eye[0],
         cam.eye[1], cam.eye[2], wrote ? "written" : error.c_str(), view_note.c_str(), out_dir.c_str());
}

/// A frame's engine blocks sent after its hand-over at the fence, added to the job: the main view's c3 and the view
/// slots' copies are complete only after the frame's layer step 1 (ubo_view_camera_write writes c3 m21 after the
/// fence) and model_mirror.c sends them one B693 later, tagged with their present (the view slots' copies,
/// EB_VIEW_SLOT_C3 | k, at the next frame's ubo_view_camera_write). Waits (at most 2 s) for block 3 at the job's present
/// and for each view slot bank that held the previous present's block to hold the job's (the gap check then counts them
/// as present), then adds every bank's blocks of presents up to the job's that the job does not hold
void take_late_blocks(Job& j) {
    auto blocks = g->mirror->engine_blocks();
    auto late_done = [&] {
        const auto it = blocks.find(3);
        if (it == blocks.end() || it->second.empty() || it->second.rbegin()->first < j.present) return false;
        for (const auto& [bank, by] : blocks)
            if (bank - EB_VIEW_SLOT_C3 < 0x40u && by.count(j.present - 1) && by.rbegin()->first < j.present) return false;
        return true;
    };
    for (int i = 0; i < 200 && !late_done(); i++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        blocks = g->mirror->engine_blocks();
    }
    uint32_t added = 0;
    for (auto& [bank, by] : blocks)
        for (auto& [pr, b] : by)
            if (pr <= j.present && !j.lighting.engine_blocks[bank].count(pr)) j.lighting.engine_blocks[bank][pr] = std::move(b), added++;
    logf("hr mirror draw at present %lld: %u engine blocks sent after the hand-over taken", (long long)j.present, added);
}

void worker() {
    for (;;) {
        Job j;
        {
            std::unique_lock<std::mutex> l(g->lock);
            g->wake.wait(l, [] { return !g->jobs.empty(); });
            j = std::move(g->jobs.front());
            g->jobs.pop_front();
        }
        if (j.kind == 0) load(j.name);
        else if (j.kind == 2) cmp_try(j.present);
        else {
            take_late_blocks(j);
            draw(j);
        }
    }
}

}  // namespace

bool mirror_draw_start(hr::Device& dev, hr::Assets& assets, hr::Mirror& mirror, void (*log)(const char*), std::string& error) {
    auto* s = new State;
    s->dev = &dev, s->assets = &assets, s->mirror = &mirror, s->log = log;
    hr::TargetDesc t;
    t.width = 1920, t.height = 1080;   // (the game's scene targets at its 1080p mode: the nld target of the HF captures)
    // (the shadow mask's format and the cascade 0 bias: made once, before game logic applies the stage's env set (the
    // boot's Master_Field has no ShadowPrePassParam: RG8; the stages' sets have one: RGBA8), so left at -1, taken as 1;
    // the draw checks the Main scene's set against them (STOPGAP(env-set-switch)))
    if (!s->renderer.create(dev, t, error)) return delete s, false;
    // (the passes' own programs: the post chain's and those its passes load with it, as the zoo loads them)
    if (!s->renderer.load_post(assets, error)) return false;
    g = s;
    logf("hr mirror draw: up");
    std::thread(worker).detach();
    return true;
}

void mirror_draw_model(const std::string& file) {
    Job j;
    j.kind = 0, j.name = file;
    push(std::move(j));
}

void mirror_draw_frame(const std::string& out_dir, int64_t present) {
    if (!g) return;
    Job j;
    j.kind = 1, j.name = out_dir, j.present = present;
    j.set = g->mirror->draw_set(&j.held);   // (now, on the fence's thread: the frame's state, whatever the worker still has queued)
    {
        const std::string md = g->mirror->membership_diff();   // (the hooks' group membership against the fence walk's)
        logf("hr mirror draw at present %lld: group membership %s", (long long)present, md.empty() ? "equals the fence walk" : md.c_str());
    }
    j.have_camera = g->mirror->main_camera(j.camera);
    j.bone_worlds = g->mirror->checked_bone_worlds();
    j.bone_records = g->mirror->checked_bone_records();
    j.terrain = g->mirror->terrain_scenes();
    j.env_set = g->mirror->main_env_set();
    j.env = g->mirror->env();
    j.lighting = g->mirror->lighting();
    units_of_handed_instances(j, present);
    j.foliage = g->mirror->foliage();
    j.frame_objects = g->mirror->frame_objects(&j.frame_stats);
    for (const auto& [id, w] : j.bone_worlds) {
        hr::MirrorCallState c;
        if (g->mirror->call_state(id, c)) j.calls[id] = std::move(c);
    }
    push(std::move(j));
}

void mirror_draw_set_quit(void (*quit)(int)) { g_quit = quit; }

void mirror_draw_cmp_config(int64_t present, int64_t every, const std::string& out_dir) {
    {
        std::lock_guard<std::mutex> l(g_cmp.lock);
        g_cmp.present = present, g_cmp.every = every, g_cmp.out_dir = out_dir;
    }
    if (present >= 0) logf("hr compare: on at present %lld, every %lld; diverging pairs to %s", (long long)present, (long long)every,
                           out_dir.empty() ? "the hr frame's directory" : out_dir.c_str());
}

void mirror_draw_cmp_game_target(const hr_cmp_target* t) {
    if (!t || t->size < sizeof(hr_cmp_target) || !cmp_selected(t->present)) return;
    hr::cmp::Target c;
    c.name = t->name ? t->name : "";
    c.image.format = t->format, c.image.width = t->width, c.image.height = t->height;
    if (t->texels) c.image.bytes.assign((const uint8_t*)t->texels, (const uint8_t*)t->texels + t->texel_bytes);
    const bool hash_ok = hr::cmp::hash(c.image.bytes) == t->hash;
    c.have_draws = t->ndraws > 0;
    for (uint32_t i = 0; i < t->ndraws; i++) {
        const hr_cmp_draw& d = t->draws[i];
        hr::cmp::Draw o;
        o.keys[0] = d.keys[0], o.keys[1] = d.keys[1];
        o.label = std::to_string(d.ls) + "/" + std::to_string(d.dn);
        o.count = d.count, o.instances = d.instances;
        for (uint32_t k = 0; k < d.nbindings; k++) {
            const hr_cmp_binding& b = d.bindings[k];
            if (b.kind != 0 || !b.bytes) continue;   // (the uniform banks: what the block words compare)
            o.blocks.push_back({b.stage, b.slot, std::vector<uint8_t>(b.bytes, b.bytes + b.size), b.address});
        }
        c.draws.push_back(std::move(o));
    }
    std::lock_guard<std::mutex> l(g_cmp.lock);
    if (!hash_ok && !g_cmp.hash_mismatch++)
        logf("hr compare at present %lld: %s: the engine's hash %016llx is not XXH64 of its texels (%016llx)", (long long)t->present,
             c.name.c_str(), (unsigned long long)t->hash, (unsigned long long)hr::cmp::hash(c.image.bytes));
    g_cmp.game[t->present].push_back({t->step, t->program, t->layer, std::strncmp(t->att, "in", 4) == 0, std::move(c)});
    // (presents hr draws no frame for would pile up: the latest four kept)
    while (g_cmp.game.size() > 4) {
        logf("hr compare: the game's targets of present %lld dropped (no hr frame for them)", (long long)g_cmp.game.begin()->first);
        g_cmp.game_done.erase(g_cmp.game.begin()->first);
        g_cmp.game.erase(g_cmp.game.begin());
    }
}

void mirror_draw_cmp_game_done(int64_t present) {
    size_t n = 0;
    {
        std::lock_guard<std::mutex> l(g_cmp.lock);
        n = g_cmp.game.count(present) ? g_cmp.game[present].size() : 0;
        g_cmp.game_done.insert(present);
    }
    logf("hr compare at present %lld: the game's %zu targets complete", (long long)present, n);
    Job j;
    j.kind = 2, j.present = present;
    push(std::move(j));
}

}  // namespace hrhost
