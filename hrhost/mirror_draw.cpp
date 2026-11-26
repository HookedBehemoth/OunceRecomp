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
#include "hr/map.h"
#include "hr/mirror.h"
#include "hr/model.h"
#include "hr/renderer.h"
#include "hr/scene_inputs.h"
#include "hr/select.h"

namespace hrhost {
namespace {

struct Job {
    int kind = 0;   // (0 load a model's file, 1 draw a frame)
    std::string name;
    int64_t present = 0;
    // (a frame: the mirror's draw set and main camera as they were when it was asked for, at the fence)
    std::vector<hr::MirrorDrawItem> set;
    std::vector<hr::MirrorHeld> held;   // (the shown groups' models the draw tests leave out)
    bool have_camera = false;
    hr::MirrorCamera camera;
};

struct State {
    hr::Device* dev = nullptr;
    hr::Assets* assets = nullptr;
    hr::Mirror* mirror = nullptr;
    void (*log)(const char*) = nullptr;
    hr::Renderer renderer;
    hr::TextureCache textures;
    std::map<std::string, std::unique_ptr<hr::GpuModel>> models;   // (by the resource's file; null: could not be loaded)
    std::mutex lock;
    std::condition_variable wake;
    std::deque<Job> jobs;
    uint64_t loaded = 0, failed = 0;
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

void draw(const Job& job) {
    const std::string& out_dir = job.name;
    const int64_t present = job.present;
    const std::vector<hr::MirrorDrawItem>& set = job.set;
    const hr::MirrorCamera& cam = job.camera;
    if (!job.have_camera || !cam.has_view || !cam.has_projection) {
        logf("hr mirror draw at present %lld: no main camera handed over yet; nothing drawn", (long long)present);
        return;
    }
    std::vector<hr::Instance> inst;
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
            if (d.instanced && k < d.rows.size())
                in.view_cull = hr::instance_world_sphere(in.model->sphere, d.rows[k].data(), d.scales[k].data(), in.sphere);
            // (the actor-info words as model_unit_actor_info_flags 0x80511b90 wrote them: Q+0x88, +0x20, +0x24)
            if (d.has_info) {
                in.unit_flags = d.info_flags | 0x801u;
                in.lod_display = d.display_radius;
                in.lod_half_diag = d.half_diagonal, in.lod_half_diag_set = d.half_diagonal > 0;
            }
            // (the shape block's world offset, as model_world_matrix_set 0x802ce300 makes it: an instanced unit ([mu+0x48])
            // takes the identity, so no offset; else, with h[mu+0x2fc] bit 7 (model_instance_setup: no material entry with
            // flag 0x200, hr/map.h world_offset_zero), i = fcvtzs(t x C) with C = [mu+0x2dc] = 0.1 (the constructor
            // f_811c9fe0's 0x3dcccccd; no other writer) and the offset i x (1 / C); the rows keep t - offset)
            if (!d.instanced && !hr::world_offset_zero(in.model->any_bake_cast_ao, in.model->any_priority_vr, in.unit_flags)) {
                const float T[3] = {w[3], w[7], w[11]};
                hr::world_offset_split(false, T, in.world_offset);
            }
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
         "models loaded %llu, failed %llu; camera eye %g %g %g; nld %s; out %s",
         (long long)present, set.size(), (unsigned long long)placements, (unsigned long long)missing, miss.c_str(), fs.draws,
         fs.translucent, (unsigned long long)g->loaded, (unsigned long long)g->failed, cam.eye[0],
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
        else draw(j);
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
    j.have_camera = g->mirror->main_camera(j.camera);
    push(std::move(j));
}

}  // namespace hrhost
