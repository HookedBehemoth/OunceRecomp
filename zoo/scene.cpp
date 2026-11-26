// A zoo scene (scene.h): the description's and the sample's TOML; the map itself is hr/map.cpp's.
#include "scene.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace zoo {

namespace {


std::string trim(std::string s) {
    const size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
/// The numbers of "[a, b, c]"
std::vector<float> numbers(const std::string& v) {
    std::vector<float> out;
    std::string t;
    for (char c : v) {
        if (c == '[' || c == ']' || c == ',' || c == ' ') {
            if (!t.empty()) out.push_back(std::strtof(t.c_str(), nullptr)), t.clear();
        } else t += c;
    }
    if (!t.empty()) out.push_back(std::strtof(t.c_str(), nullptr));
    return out;
}
std::vector<std::string> strings(const std::string& v) {
    std::vector<std::string> out;
    size_t a = 0;
    while ((a = v.find('"', a)) != std::string::npos) {
        const size_t b = v.find('"', a + 1);
        if (b == std::string::npos) break;
        out.push_back(v.substr(a + 1, b - a - 1));
        a = b + 1;
    }
    return out;
}
/// "{ count = [..], step = [..] }": the value after `key =`
std::string inline_field(const std::string& v, const std::string& key) {
    const size_t k = v.find(key);
    if (k == std::string::npos) return "";
    const size_t a = v.find('[', k), b = v.find(']', a);
    return a == std::string::npos || b == std::string::npos ? "" : v.substr(a, b - a + 1);
}

}  // namespace

std::string scene_path(const std::string& name) {
    for (const std::string& p : {"games/oot/zoo/" + name + ".toml", "games/oot/zoo/samples/" + name + ".toml"})
        if (std::filesystem::exists(p)) return p;
    return "";
}

bool load_scene(const hr::Romfs& romfs, const std::string& path, SceneDesc& out, std::string& error) {
    std::ifstream in(path);
    if (!in) return error = "no scene " + path, false;
    out.name = std::filesystem::path(path).stem().string();
    out.path = path;
    // (the TOML subset make_zoo.py's descriptions use: top-level keys, then [[actor]] tables of name, translate, rotate
    // (degrees), scale and grid = { count, step }; params / fields do not move the model and are ignored. A sample's
    // [capture], [camera] and [environment] tables: sample_from_run.py's keys)
    struct Actor {
        std::string name;
        std::vector<float> t{0, 0, 0}, r{0, 0, 0}, s{1, 1, 1}, count{1, 1, 1}, step{0, 0, 0};
    };
    std::vector<Actor> actors;
    std::string line, table;
    SampleDesc& S = out.s;
    auto copy = [](const std::vector<float>& v, float* dst, size_t n) {
        if (v.size() != n) return false;
        std::copy(v.begin(), v.end(), dst);
        return true;
    };
    bool have[6] = {};
    std::string timed;
    while (std::getline(in, line)) {
        if (const size_t h = line.find('#'); h != std::string::npos && line.find('"') > h) line.resize(h);
        line = trim(line);
        if (line.empty()) continue;
        if (line == "[[actor]]") { actors.emplace_back(), table = "actor"; continue; }
        if (line.front() == '[') {
            table = trim(line.substr(1, line.find(']') - 1));
            out.sample |= table == "capture" || table == "camera" || table == "environment";
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        const std::string str = strings(v).empty() ? "" : strings(v)[0];
        const std::vector<float> num = numbers(v);
        if (table.empty()) {
            if (k == "base") out.base = str;
            else if (k == "start") out.start = str;
            else if (k == "keep") out.keep = strings(v);
            else if (k == "flags") out.flags = strings(v);
            else if (k == "hour" && !num.empty()) out.hour = (int)num[0];
            continue;
        }
        if (table == "capture") {
            if (k == "run") S.run = str;
            else if (k == "frame") S.frame = str;
            else if (k == "banc_files") S.banc_files = str;
            else if (k == "render_size" && num.size() == 2) S.render_size[0] = (uint32_t)num[0], S.render_size[1] = (uint32_t)num[1];
            else if (k == "present" && !num.empty()) S.present = (int)num[0];
            else if (k == "seed" && !str.empty()) S.seed = (uint32_t)std::strtoul(str.c_str(), nullptr, 0), S.have_seed = true;
            else if (k == "timed_inputs" && !str.empty()) timed = (std::filesystem::path(path).parent_path() / str).string();
            continue;
        }
        if (table == "camera") {
            if (k == "eye") have[0] = copy(num, S.eye, 3);
            else if (k == "forward") have[1] = copy(num, S.forward, 3);
            else if (k == "up") have[2] = copy(num, S.up, 3);
            else if (k == "fovy_deg" && !num.empty()) S.fovy_deg = num[0], S.fovy = (float)(std::strtod(v.c_str(), nullptr) * M_PI / 180.0);
            else if (k == "near" && !num.empty()) S.near = num[0];
            else if (k == "far" && !num.empty()) S.far = num[0];
            else if (k == "aspect" && !num.empty()) S.aspect = num[0];
            else if (k == "view") have[3] = copy(num, S.view, 12);
            else if (k == "inv_view") have[4] = copy(num, S.inv_view, 12);
            else if (k == "proj") have[5] = copy(num, S.proj, 16);
            else if (k == "view_proj") copy(num, S.view_proj, 16);
            else if (k == "look_at") S.have_look_at = copy(num, S.look_at, 3);
            else if (k == "shadow_focus" && !num.empty()) S.shadow_focus = num[0];
            else if (k == "clocks" && num.size() == 4) S.have_clocks = true, std::copy(num.begin(), num.end(), S.clocks);
            continue;
        }
        if (table == "environment") {
            if (k == "sun_travel") S.have_sun = copy(num, S.sun_travel, 3);
            else if (k == "exposure_value" && !num.empty()) S.exposure_value = num[0];
            else if (k == "exposure_value_adapted" && !num.empty()) S.exposure_value_adapted = num[0];
            else if (k == "clock" && !num.empty()) S.clock = (int64_t)num[0];
            else if (k == "scene_e20_bits") S.have_e20_bits = copy(num, S.e20_bits, 2);
            continue;
        }
        if (table == "player_wind") {
            hr::PlayerWind& w = S.player_wind;
            w.have = true;
            if (k == "player_param" && !num.empty()) w.player_param = num[0];
            else if (k == "b68") copy(num, w.b68, 8);
            else if (k == "wind_speed" && !num.empty()) w.wind_speed = num[0];
            else if (k == "wind_direction") copy(num, w.wind_direction, 3);
            else if (k == "eb4" && !num.empty()) w.eb4 = num[0];
            else if (k == "wind_clock" && !num.empty()) w.wind_clock = num[0];
            else if (k == "g2ac" && !num.empty()) w.g2ac = num[0];
            continue;
        }
        if (table == "model_lod") {
            hr::ModelLod& L = S.model_lod;
            S.have_model_lod = true;
            if (k == "scene" && num.size() == 8) {
                L.e20 = (uint32_t)num[0], L.e30 = (uint32_t)num[1], L.e36 = (uint32_t)num[2];
                L.d84 = num[3], L.d88 = num[4], L.d8c = num[5], L.d90 = num[6], L.max_level_dist_scale = num[7];
            } else if (k != "scene" && num.size() == 5) {
                hr::ModelLod::Row& r = L.rows[k];
                r.q38 = (int32_t)num[0], r.q3c = (int32_t)num[1], r.q84 = (int32_t)num[2], r.kind = (int32_t)num[3];
                r.q88_bit5 = num[4] != 0;
            } else {
                return error = path + ": [model_lod] " + k + ": wrong number of values", false;
            }
            continue;
        }
        if (table == "projection") {
            if (k == "item0_bias_w" && num.size() == 2) S.have_proj_a = true, std::copy(num.begin(), num.end(), S.proj_a_bias_w);
            else if (k == "weight0" && !num.empty()) S.proj_a_weight = num[0];
            continue;
        }
        if (table == "world_offset") {
            S.world_offset[k] = str;
            continue;
        }
        if (table == "placement") {
            if (k.size() == 6 && k.compare(0, 5, "point") == 0 && k[5] >= '0' && k[5] <= '6' && copy(num, S.judge_point[k[5] - '0'], 3))
                S.judge_have |= 1u << (k[5] - '0');
            else if (k == "player") S.have_player = copy(num, S.player, 3);
            continue;
        }
        if (table == "vfx") {
            if (k == "wind") S.have_vfx_wind = copy(num, S.vfx_wind, 3);
            continue;
        }
        if (table == "env_words") {
            S.have_env_words = true;
            if (k == "caustics_clock" && !num.empty()) S.caustics_clock = num[0];
            else if (k == "table_2d0") copy(num, S.table_2d0, 32);
            else if (k == "wm_a08") copy(num, S.wm_a08, 20);
            else if (k == "wm_b7c" && num.size() >= 3) std::copy(num.begin(), num.begin() + 3, S.wm_b7c);
            else if (k == "wm_9e0") copy(num, S.wm_9e0, 8);
            else if (k == "shadow_strength" && !num.empty()) S.have_shadow_strength = true, S.shadow_strength = num[0];
            continue;
        }
        if (table == "shadow") {
            if (k == "dynamic_depth_shadow" && (v == "true" || v == "false")) S.have_shadow_gate = true, S.dynamic_depth_shadow = v == "true";
            continue;
        }
        if (table == "volume_fog") {
            S.have_fog_state = true;
            if (k == "clock" && !num.empty()) S.fog_clock = num[0];
            else if (k == "frame" && !num.empty()) S.fog_frame = (uint32_t)num[0];
            else if (k == "wind") copy(num, S.fog_wind, 3);
            else if (k == "z_power" && !num.empty()) S.fog_zpow = num[0];
            else if (k == "z_power_last" && !num.empty()) S.fog_zpow_last = num[0];
            else if (k == "height_map_layer" && !num.empty()) S.fog_height_map_layer = (int)num[0];
            continue;
        }
        if (table != "actor" || actors.empty()) continue;
        Actor& a = actors.back();
        if (k == "name") a.name = str;
        else if (k == "translate") a.t = num;
        else if (k == "rotate") a.r = num;
        else if (k == "scale") a.s = num;
        else if (k == "grid") a.count = numbers(inline_field(v, "count")), a.step = numbers(inline_field(v, "step"));
    }
    // (the timed inputs (sample_from_run.py's sidecar: kind, name, present, value, tab-separated): the eset creations)
    if (!timed.empty()) {
        std::ifstream tf(timed);
        if (!tf) return error = path + ": no timed inputs file " + timed, false;
        std::string tl;
        while (std::getline(tf, tl)) {
            if (tl.empty() || tl[0] == '#') continue;
            std::vector<std::string> col;
            std::stringstream ss(tl);
            for (std::string c; std::getline(ss, c, '\t');) col.push_back(c);
            if (col.size() >= 3 && col[0] == "eset") S.eset_created[col[1]].push_back(std::atoi(col[2].c_str()));
            if (col.size() >= 3 && col[0] == "emitter" && col[1].find('/') != std::string::npos)
                S.emitter_created[col[1].substr(0, col[1].find('/'))].push_back(std::atoi(col[2].c_str()));
        }
    }
    S.have_camera = have[0] && have[1] && have[2] && have[3] && have[4] && have[5] && S.fovy_deg > 0 && S.near > 0 && S.far > S.near;
    if (out.sample && !S.have_camera) return error = path + ": a sample without a whole [camera] (eye, forward, up, fovy_deg, near, far, view, inv_view, proj)", false;
    hr::MapQuery q;
    q.base = out.base, q.keep = out.keep, q.flags = out.flags, q.whole_map = out.sample;
    // (the judge's reference points: the sample's [placement]; else the camera's look-at point, env 0x230,
    // STOPGAP(judge-point-look-at): the HF capture's point 0 equals it bit for bit, the player standing still)
    q.judge_have = S.judge_have;
    std::memcpy(q.judge_point, S.judge_point, sizeof q.judge_point);
    if (!q.judge_have && S.have_look_at) q.judge_have = 1, std::copy(S.look_at, S.look_at + 3, q.judge_point[0]);
    // (the precomputed culling's base positions: the camera's eye; the player position M+0xac, the sample's
    // [placement] player, else the look-at point, STOPGAP(judge-point-look-at) as for point 0)
    if (S.have_camera) q.pcc_have = true, std::copy(S.eye, S.eye + 3, q.pcc_eye);
    if (S.have_player) q.pcc_player_have = true, std::copy(S.player, S.player + 3, q.pcc_player);
    else if (S.have_look_at) q.pcc_player_have = true, std::copy(S.look_at, S.look_at + 3, q.pcc_player);
    for (const Actor& a : actors) {
        if (a.t.size() != 3 || a.r.size() != 3 || a.s.size() != 3 || a.count.size() != 3 || a.step.size() != 3)
            return error = "actor " + a.name + ": a vector without three numbers", false;
        hr::MapQuery::Extra x;
        x.name = a.name;
        const float r[3] = {a.r[0] * (float)M_PI / 180, a.r[1] * (float)M_PI / 180, a.r[2] * (float)M_PI / 180};
        for (int i = 0; i < (int)a.count[0]; i++)
            for (int j = 0; j < (int)a.count[1]; j++)
                for (int k = 0; k < (int)a.count[2]; k++) {
                    // (make_zoo.py's positions: translate + (i dx, j dy, k dz), in float32 as the banc holds them)
                    const float t[3] = {a.t[0] + i * a.step[0], a.t[1] + j * a.step[1], a.t[2] + k * a.step[2]};
                    std::array<float, 12> w;
                    hr::srt_matrix(a.s.data(), r, t, w.data());
                    x.world.push_back(w);
                }
        q.extra.push_back(std::move(x));
    }
    if (!hr::load_map(romfs, q, out, error)) return false;
    // (the cross-check of the capture's bancs against the map's; first, as it has always been printed)
    if (!out.base.empty() && !S.banc_files.empty() && S.banc_files != out.banc_main)
        out.notes.insert(out.notes.begin(), "the capture's banc_files " + S.banc_files + " differ from GameBancParam's " + out.banc_main);
    return true;
}

}  // namespace zoo
