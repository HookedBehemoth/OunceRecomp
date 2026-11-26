// hr drawing what the model mirror holds (mirror_draw.h). One worker thread owns hr's renderer: it loads each model
// the mirror names as the name arrives, and draws a frame when asked. The game's threads only queue work.
#include "mirror_draw.h"

#include <cmath>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "hr/assets.h"
#include "hr/gpu.h"
#include "hr/mirror.h"
#include "hr/model.h"
#include "hr/renderer.h"
#include "hr/scene_inputs.h"
#include "hr/select.h"

namespace hrhost {
namespace {

struct Job {
    int kind = 0;   // (0 load a model by name, 1 draw a frame)
    std::string name;
    int64_t present = 0;
};

struct State {
    hr::Device* dev = nullptr;
    hr::Assets* assets = nullptr;
    hr::Mirror* mirror = nullptr;
    void (*log)(const char*) = nullptr;
    hr::Renderer renderer;
    hr::TextureCache textures;
    // (the RomFS's model files by model name (STOPGAP(mirror-model-file)); names in more than one file map to "")
    std::map<std::string, std::string> files;
    std::map<std::string, std::unique_ptr<hr::GpuModel>> models;   // (by model name; null: could not be loaded)
    std::mutex lock;
    std::condition_variable wake;
    std::deque<Job> jobs;
    uint64_t loaded = 0, failed = 0, unfiled = 0;
};
State* g = nullptr;

void logf(const char* fmt, ...) {
    char line[1024];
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

/// STOPGAP(mirror-model-file): the model file is found by the model's name among the RomFS's Model/<file>.<model>.bfres.zs
/// names, not from the resource the game created the model from (its file is not read yet)
void index_files(const std::string& romfs) {
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(romfs + "/Model", ec)) {
        const std::string f = e.path().filename().string();
        const size_t end = f.rfind(".bfres.zs");
        if (end == std::string::npos || f.find(".anim.") != std::string::npos) continue;
        const size_t dot = f.find('.');
        if (dot == std::string::npos || dot >= end) continue;
        const std::string model = f.substr(dot + 1, end - dot - 1);
        auto [it, fresh] = g->files.emplace(model, "Model/" + f);
        if (!fresh) it->second.clear();
    }
}

void load(const std::string& name) {
    if (g->models.count(name)) return;
    auto& slot = g->models[name];
    const auto f = g->files.find(name);
    if (f == g->files.end() || f->second.empty()) {
        g->unfiled++;
        return;
    }
    auto m = std::make_unique<hr::GpuModel>();
    m->textures = &g->textures;
    m->depth_slots = {hr::SLOT_ZPREPASS, hr::SLOT_DEPTHSHADOW};
    hr::LoadStats ls;
    std::string error;
    if (!m->load(*g->dev, g->renderer.pool(), g->renderer.programs(), *g->assets, f->second, hr::SLOT_MATERIAL, ls, error)) {
        g->failed++;
        logf("hr mirror draw: %s (%s): not loaded: %s", name.c_str(), f->second.c_str(), error.c_str());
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

void draw(const std::string& out_dir, int64_t present) {
    const std::vector<hr::MirrorDrawItem> set = g->mirror->draw_set();
    hr::MirrorCamera cam;
    if (!g->mirror->main_camera(cam) || !cam.has_view || !cam.has_projection) {
        logf("hr mirror draw at present %lld: no main camera handed over yet; nothing drawn", (long long)present);
        return;
    }
    std::vector<hr::Instance> inst;
    uint64_t placements = 0, missing = 0;
    std::map<std::string, uint32_t> missing_names;
    for (const hr::MirrorDrawItem& d : set) {
        placements += d.worlds.size();
        if (!g->models.count(d.name)) load(d.name);   // (named before the worker started, or by a later group)
        const auto it = g->models.find(d.name);
        if (it == g->models.end() || !it->second) {
            missing += d.worlds.size(), missing_names[d.name] += (uint32_t)d.worlds.size();
            continue;
        }
        for (const auto& w : d.worlds) {
            hr::Instance in;
            in.model = it->second.get();
            std::memcpy(in.world, w.data(), sizeof in.world);
            in.template_matrices = d.instanced;
            // (the shape block's world offset stays zero: STOPGAP(mirror-world-offset). The cell split of model_world_matrix_set
            // (hr/map.h world_offset_split) took the nld from 21 % to 38 % of pixels beyond rounding in mirror_draw_4; not
            // understood yet)
            inst.push_back(in);
        }
    }
    hr::BlankScene scene;
    const hr::TargetDesc& t = g->renderer.target();
    std::memcpy(scene.camera.eye, cam.eye, sizeof cam.eye);
    std::memcpy(scene.camera.target, cam.at, sizeof cam.at);
    std::memcpy(scene.camera.up, cam.up, sizeof cam.up);
    scene.camera.fovy = cam.fovy, scene.camera.near = cam.near_, scene.camera.far = cam.far_;
    scene.have_view_record = true;
    std::memcpy(scene.view_record.view, cam.view, sizeof cam.view);
    scene.view_record.near = cam.near_, scene.view_record.far = cam.far_, scene.view_record.fovy = cam.fovy;
    scene.view_record.aspect = cam.aspect;
    // STOPGAP(mirror-draw-env): the environment (sun, ambient, palette) is BlankScene's with a fixed sun; the shadow passes run
    // so that the prepass and the linear depth (nld) are drawn. The sun does not reach the depth targets
    const float sun[3] = {0.3f, -0.9f, 0.3f};
    const float n = std::sqrt(sun[0] * sun[0] + sun[1] * sun[1] + sun[2] * sun[2]);
    for (int k = 0; k < 3; k++) scene.sun_travel[k] = sun[k] / n;
    scene.prepare_shadow((float)t.width / (float)t.height);
    hr::FrameStats fs;
    std::vector<hr::DrawRecord> recs;
    std::string error;
    std::error_code ec;
    std::filesystem::create_directories(out_dir + "/bloom", ec);
    // (the verifier's trace of every draw and dispatch: verify.py inputs aligns hr's passes and draws with the game's)
    const bool traced = g->renderer.trace_begin(out_dir);
    const bool rendered = g->renderer.render(inst, scene, fs, error, &recs);
    if (traced) g->renderer.trace_end();
    if (!rendered) {
        logf("hr mirror draw at present %lld: render failed: %s", (long long)present, error.c_str());
        return;
    }
    hr::PostImage nld;
    const bool wrote = g->renderer.read_shadow(1, nld, error) && write_image(nld, out_dir + "/bloom/nld.bin");
    if (FILE* f = std::fopen((out_dir + "/draws.tsv").c_str(), "w")) {
        std::fprintf(f, "model\tlabel\tinstance\ttranslucent\ttx\tty\ttz\n");
        for (const hr::DrawRecord& r : recs)
            std::fprintf(f, "%s\t%s\t%u\t%d\t%.4f\t%.4f\t%.4f\n", r.model.c_str(), r.label.c_str(), r.instance, r.translucent ? 1 : 0,
                         r.world[3], r.world[7], r.world[11]);
        std::fclose(f);
    }
    std::string miss;
    for (const auto& [name, k] : missing_names)
        if (miss.size() < 600) miss += " " + name + "x" + std::to_string(k);
    logf("hr mirror draw at present %lld: %zu models, %llu placements (%llu without a loaded model:%s); %u draws (%u translucent); "
         "models loaded %llu, failed %llu, without a file %llu; camera eye %g %g %g; nld %s; out %s",
         (long long)present, set.size(), (unsigned long long)placements, (unsigned long long)missing, miss.c_str(), fs.draws,
         fs.translucent, (unsigned long long)g->loaded, (unsigned long long)g->failed, (unsigned long long)g->unfiled, cam.eye[0],
         cam.eye[1], cam.eye[2], wrote ? "written" : error.c_str(), out_dir.c_str());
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
        else draw(j.name, j.present);
    }
}

}  // namespace

bool mirror_draw_start(hr::Device& dev, hr::Assets& assets, hr::Mirror& mirror, void (*log)(const char*), std::string& error) {
    auto* s = new State;
    s->dev = &dev, s->assets = &assets, s->mirror = &mirror, s->log = log;
    hr::TargetDesc t;
    t.width = 1920, t.height = 1080;   // (the game's scene targets at its 1080p mode: the nld target of the HF captures)
    if (!s->renderer.create(dev, t, error)) return delete s, false;
    // (the passes' own programs: the post chain's and those its passes load with it, as the zoo loads them)
    if (!s->renderer.load_post(assets, error)) return false;
    g = s;
    index_files(assets.romfs->root());
    logf("hr mirror draw: up; %zu model names in the RomFS's model files", g->files.size());
    std::thread(worker).detach();
    return true;
}

void mirror_draw_model(const std::string& name) { push({0, name, 0}); }

void mirror_draw_frame(const std::string& out_dir, int64_t present) { push({1, out_dir, present}); }

}  // namespace hrhost
