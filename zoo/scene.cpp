// A zoo scene (scene.h).
#include "scene.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include "render/romfs.h"

namespace zoo {

namespace {

/// The BYML nodes the bancs use: dictionaries, arrays, strings and numbers (tools/dump/byml.py)
struct Node {
    uint8_t type = 0;
    double num = 0;
    std::string str;
    std::vector<Node> items;
    std::map<std::string, Node> dict;
};

class Byml {
public:
    explicit Byml(const std::vector<uint8_t>& d) : d_(d) {}
    bool root(Node& out) {
        if (d_.size() < 16 || d_[0] != 'Y' || d_[1] != 'B') return false;
        if (!strtab(u32(4), keys_) || !strtab(u32(8), strs_)) return false;
        return node(at(u32(12)), u32(12), out, 0);
    }

private:
    const std::vector<uint8_t>& d_;
    std::vector<std::string> keys_, strs_;
    bool ok(uint64_t o, uint64_t n) const { return o + n <= d_.size(); }
    uint8_t at(uint64_t o) const { return ok(o, 1) ? d_[o] : 0; }
    uint32_t u32(uint64_t o) const {
        uint32_t v = 0;
        if (ok(o, 4)) std::memcpy(&v, d_.data() + o, 4);
        return v;
    }
    bool strtab(uint32_t off, std::vector<std::string>& out) const {
        if (!off) return true;
        if (at(off) != 0xC2) return false;
        const uint32_t n = u32(off) >> 8;
        for (uint32_t i = 0; i < n; i++) {
            const uint64_t s = off + u32(off + 4 + 4ull * i);
            uint64_t e = s;
            while (e < d_.size() && d_[e]) e++;
            if (e >= d_.size()) return false;
            out.emplace_back((const char*)d_.data() + s, e - s);
        }
        return true;
    }
    bool node(uint8_t t, uint32_t v, Node& out, int depth) const {
        if (depth > 32) return false;
        out.type = t;
        switch (t) {
        case 0xA0: out.str = v < strs_.size() ? strs_[v] : ""; return true;
        case 0xD0: out.num = v != 0; return true;
        case 0xD1: out.num = (int32_t)v; return true;
        case 0xD3: out.num = v; return true;
        case 0xD2: {
            float f;
            std::memcpy(&f, &v, 4);
            out.num = f;
            return true;
        }
        case 0xD6: {
            double x = 0;
            if (ok(v, 8)) std::memcpy(&x, d_.data() + v, 8);
            out.num = x;
            return true;
        }
        case 0xC0: {
            if (at(v) != 0xC0) return false;
            const uint32_t n = u32(v) >> 8;
            const uint64_t vals = v + 4 + ((n + 3) & ~3u);
            if (!ok(v + 4, n) || !ok(vals, 4ull * n)) return false;
            out.items.resize(n);
            for (uint32_t i = 0; i < n; i++)
                if (!node(at(v + 4 + i), u32(vals + 4ull * i), out.items[i], depth + 1)) return false;
            return true;
        }
        case 0xC1: {
            if (at(v) != 0xC1) return false;
            const uint32_t n = u32(v) >> 8;
            if (!ok(v + 4, 8ull * n)) return false;
            for (uint32_t i = 0; i < n; i++) {
                const uint64_t e = v + 4 + 8ull * i;
                const uint32_t k = u32(e) & 0xFFFFFF;
                if (k >= keys_.size()) return false;
                if (!node(at(e + 3), u32(e + 4), out.dict[keys_[k]], depth + 1)) return false;
            }
            return true;
        }
        default: return true;   // (other kinds (64-bit integers, binary): kept as their type only)
        }
    }
};

/// R = Rz Ry Rx (radians), then the scale per axis; the translation in the last column. (GUESS for rotations about more
/// than one axis: the scenes so far rotate about y only, which the capture's shape blocks confirm: Ry(+45 deg) =
/// [[c 0 s] [0 1 0] [-s 0 c]])
void srt(const float s[3], const float r[3], const float t[3], float out[12]) {
    const double cx = std::cos(r[0]), sx = std::sin(r[0]), cy = std::cos(r[1]), sy = std::sin(r[1]), cz = std::cos(r[2]), sz = std::sin(r[2]);
    const double R[9] = {cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx, sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx, -sy, cy * sx, cy * cx};
    for (int row = 0; row < 3; row++) {
        for (int c = 0; c < 3; c++) out[4 * row + c] = (float)(R[3 * row + c] * s[c]);
        out[4 * row + 3] = t[row];
    }
}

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

bool load_scene(const hr::Romfs& romfs, const std::string& path, SceneDesc& out, std::string& error) {
    std::ifstream in(path);
    if (!in) return error = "no scene " + path, false;
    out.name = std::filesystem::path(path).stem().string();
    // (the TOML subset make_zoo.py's descriptions use: top-level keys, then [[actor]] tables of name, translate, rotate
    // (degrees), scale and grid = { count, step }; params / fields do not move the model and are ignored)
    struct Actor {
        std::string name;
        std::vector<float> t{0, 0, 0}, r{0, 0, 0}, s{1, 1, 1}, count{1, 1, 1}, step{0, 0, 0};
    };
    std::vector<Actor> actors;
    std::string line;
    while (std::getline(in, line)) {
        if (const size_t h = line.find('#'); h != std::string::npos && line.find('"') > h) line.resize(h);
        line = trim(line);
        if (line.empty()) continue;
        if (line == "[[actor]]") { actors.emplace_back(); continue; }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        if (actors.empty()) {
            if (k == "base") out.base = strings(v).empty() ? "" : strings(v)[0];
            else if (k == "start") out.start = strings(v).empty() ? "" : strings(v)[0];
            else if (k == "keep") out.keep = strings(v);
            continue;
        }
        Actor& a = actors.back();
        if (k == "name") a.name = strings(v).empty() ? "" : strings(v)[0];
        else if (k == "translate") a.t = numbers(v);
        else if (k == "rotate") a.r = numbers(v);
        else if (k == "scale") a.s = numbers(v);
        else if (k == "grid") a.count = numbers(inline_field(v, "count")), a.step = numbers(inline_field(v, "step"));
    }
    // (model files by actor: Model/<anything>.<actor>.bfres.zs, ASSUMED: the actor pack's model info is not read)
    std::vector<std::string> models;
    for (const auto& e : std::filesystem::directory_iterator(romfs.root() + "/Model")) models.push_back(e.path().filename().string());
    std::sort(models.begin(), models.end());
    auto model_of = [&](const std::string& actor) -> std::string {
        const std::string tail = "." + actor + ".bfres.zs";
        for (const std::string& m : models)
            if (m.size() > tail.size() && m.compare(m.size() - tail.size(), tail.size(), tail) == 0) return "Model/" + m;
        if (std::find(models.begin(), models.end(), actor + ".bfres.zs") != models.end()) return "Model/" + actor + ".bfres.zs";
        return "";
    };
    // (the base map's kept actors, from its Static banc (Rotate in radians))
    if (!out.base.empty()) {
        std::vector<uint8_t> b;
        const std::string rel = "Banc/" + out.base + "/" + out.base + "_Static.bcett.byml.zs";
        Node root;
        if (!romfs.read(rel, b, &error) || !Byml(b).root(root)) return error = rel + ": " + (error.empty() ? "not a BYML file" : error), false;
        const auto it = root.dict.find("Actors");
        if (it != root.dict.end())
            for (const Node& a : it->second.items) {
                const auto g = a.dict.find("Gyaml");
                if (g == a.dict.end()) continue;
                const std::string name = g->second.str;
                if (std::find(out.keep.begin(), out.keep.end(), name) == out.keep.end() && std::find(out.keep.begin(), out.keep.end(), "*") == out.keep.end())
                    continue;
                float t[3] = {0, 0, 0}, r[3] = {0, 0, 0}, s[3] = {1, 1, 1};
                auto vec = [&](const char* key, float v[3]) {
                    const auto f = a.dict.find(key);
                    if (f != a.dict.end())
                        for (size_t i = 0; i < 3 && i < f->second.items.size(); i++) v[i] = (float)f->second.items[i].num;
                };
                vec("Translate", t), vec("Rotate", r), vec("Scale", s);
                Placed p;
                p.actor = name, p.model = model_of(name);
                srt(s, r, t, p.world);
                if (p.model.empty()) out.notes.push_back("kept actor " + name + ": no model file");
                else out.placed.push_back(p);
            }
    }
    for (const Actor& a : actors) {
        if (a.t.size() != 3 || a.r.size() != 3 || a.s.size() != 3 || a.count.size() != 3 || a.step.size() != 3)
            return error = "actor " + a.name + ": a vector without three numbers", false;
        const std::string model = model_of(a.name);
        if (model.empty()) {
            out.notes.push_back("actor " + a.name + ": no model file");
            continue;
        }
        const float r[3] = {a.r[0] * (float)M_PI / 180, a.r[1] * (float)M_PI / 180, a.r[2] * (float)M_PI / 180};
        for (int i = 0; i < (int)a.count[0]; i++)
            for (int j = 0; j < (int)a.count[1]; j++)
                for (int k = 0; k < (int)a.count[2]; k++) {
                    // (make_zoo.py's positions: translate + (i dx, j dy, k dz), in float32 as the banc holds them)
                    const float t[3] = {a.t[0] + i * a.step[0], a.t[1] + j * a.step[1], a.t[2] + k * a.step[2]};
                    Placed p;
                    p.actor = a.name, p.model = model;
                    srt(a.s.data(), r, t, p.world);
                    out.placed.push_back(p);
                }
    }
    return true;
}

}  // namespace zoo
