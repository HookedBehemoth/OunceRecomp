// A zoo scene (scene.h).
#include "scene.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#include "render/byml.h"
#include "render/romfs.h"

namespace zoo {

namespace {

/// R = Rz Ry Rx (radians), then the scale per axis; the translation in the last column. (STOPGAP(euler-order) for rotations about more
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

/// "Work/Actor/X.engine__actor__ActorParam.gyml" or "?Component/ModelInfo/X....bgyml" -> the pack member
/// "Actor/X.engine__actor__ActorParam.bgyml" / "Component/ModelInfo/X....bgyml"
std::string pack_member(std::string ref) {
    if (!ref.empty() && ref[0] == '?') ref.erase(0, 1);
    if (ref.rfind("Work/", 0) == 0) ref.erase(0, 5);
    if (ref.size() > 5 && ref.compare(ref.size() - 5, 5, ".gyml") == 0 && (ref.size() < 6 || ref[ref.size() - 6] != 'b'))
        ref.insert(ref.size() - 4, "b");
    return ref;
}

/// An actor's model from its actor pack: (ModelProjectName, FmdbName) of the ModelInfo the ActorParam (or a $parent
/// within the pack) names; false: no pack, no ModelInfoRef, or no names (why says which)
bool model_info(const hr::Romfs& romfs, const std::string& actor, std::string& project, std::string& fmdb, std::string& why) {
    std::vector<uint8_t> pack;
    if (!romfs.read("Pack/Actor/" + actor + ".pack.zs", pack, nullptr)) return why = "no actor pack", false;
    std::vector<hr::SarcEntry> es;
    if (!hr::sarc_entries(pack, es)) return why = "the actor pack is not a SARC", false;
    auto member = [&](const std::string& name, hr::BymlNode& out) {
        for (const hr::SarcEntry& e : es)
            if (e.name == name) return hr::byml_read(std::vector<uint8_t>(pack.begin() + e.offset, pack.begin() + e.offset + e.size), out);
        return false;
    };
    // (the ActorParam chain: the first file naming Components.ModelInfoRef)
    std::string param = "Actor/" + actor + ".engine__actor__ActorParam.bgyml", ref;
    for (int depth = 0; depth < 8 && !param.empty() && ref.empty(); depth++) {
        hr::BymlNode ap;
        if (!member(param, ap)) break;
        if (const hr::BymlNode* c = ap.get("Components"))
            if (const hr::BymlNode* r = c->get("ModelInfoRef")) ref = r->str;
        const hr::BymlNode* par = ap.get("$parent");
        param = par ? pack_member(par->str) : std::string();
    }
    if (ref.empty()) return why = "no ModelInfoRef", false;
    // (the ModelInfo chain: a field the file lacks from its $parent)
    std::string mi = pack_member(ref);
    for (int depth = 0; depth < 8 && !mi.empty() && (project.empty() || fmdb.empty()); depth++) {
        hr::BymlNode m;
        if (!member(mi, m)) break;
        if (const hr::BymlNode* v = m.get("ModelProjectName"); v && project.empty()) project = v->str;
        if (const hr::BymlNode* v = m.get("FmdbName"); v && fmdb.empty()) fmdb = v->str;
        const hr::BymlNode* par = m.get("$parent");
        mi = par ? pack_member(par->str) : std::string();
    }
    if (project.empty() || fmdb.empty()) return why = "ModelInfo without ModelProjectName / FmdbName", false;
    return true;
}

}  // namespace

std::string scene_path(const std::string& name) {
    for (const std::string& p : {"games/oot/zoo/" + name + ".toml", "games/oot/zoo/samples/" + name + ".toml"})
        if (std::filesystem::exists(p)) return p;
    return "";
}

namespace {
uint32_t murmur3_32(const std::string& s, uint32_t h = 0) {
    const uint32_t c1 = 0xcc9e2d51, c2 = 0x1b873593;
    const size_t n = s.size();
    auto mix = [&](uint32_t k) {
        k *= c1, k = (k << 15) | (k >> 17), k *= c2;
        return k;
    };
    for (size_t i = 0; i + 4 <= n; i += 4) {
        uint32_t k;
        std::memcpy(&k, s.data() + i, 4);
        h ^= mix(k), h = (h << 13) | (h >> 19), h = h * 5 + 0xe6546b64;
    }
    uint32_t k = 0;
    for (size_t i = n & ~size_t(3); i < n; i++) k |= (uint32_t)(uint8_t)s[i] << (8 * (i & 3));
    if (n & 3) h ^= mix(k);
    h ^= (uint32_t)n, h ^= h >> 16, h *= 0x85ebca6b, h ^= h >> 13, h *= 0xc2b2ae35, h ^= h >> 16;
    return h;
}

/// An ActorInfo row's pre-actor fields, as the row parser f_805cb760 stores them (row offsets), with the row
/// constructor's defaults for absent keys (f_81206b70 0x81206c3c..0x81206c60)
struct PreActorRow {
    bool use = false;                // (+0xe6 UsePreActorRenderer -> info+0xbc bit 15)
    std::string project, fmdb;       // (ModelProjectName, FmdbName -> info+0xa0 / +0xa8)
    int apply_scale = 1;             // (+0x80 ApplyScaleType: 1 ScaleMaxLimit10)
    float display = 1000;            // (+0xa8 DisplayRadius)
    int display_type = 1;            // (+0xac DisplayRadiusDistanceType: 1 EuclideanXZ)
    float load = 1100;               // (+0xb4 LoadRadius)
    int load_type = 1;               // (+0xb8 LoadRadiusDistanceType)
    float unload_offset = 100;       // (+0xdc UnloadRadiusOffset)
};

/// An enum field's index: the parser murmur3_32s the name and finds it in the enum's hash table (in index order);
/// -1: not a name of it
int enum_index(const std::string& name, const uint32_t* table, int n) {
    const uint32_t h = murmur3_32(name);
    for (int i = 0; i < n; i++)
        if (table[i] == h) return i;
    return -1;
}
// (ApplyScaleType, f_805cd0f0's table 0x83f8ff80: ScaleMaxLimit100, ScaleMaxLimit10, ScaleMaxLimit2, ScaleMax,
// ScaleLength, AddMax, AddLength, AddXY, Ignore)
const uint32_t kApplyScale[9] = {0x7dba619d, 0xd8658a45, 0x652bca08, 0x883a98d0, 0x80c0cfc6, 0x09eb6149, 0x580c2e8e, 0xc316435e, 0xff55df4a};
// (the distance types, f_805cc520's table 0x83f90000: Euclidean, Manhattan, Chebyshev, each XYZ, XZ, XY, YZ)
const uint32_t kDistanceType[12] = {0x6d18fa3a, 0xed2373ff, 0x73b09323, 0x00419d24, 0x0c0a6383, 0x13e8cff7,
                                    0x2038dec2, 0x089ca771, 0x2e8c230a, 0x5611614c, 0xde564c03, 0xddf09357};

/// actor_display_radius_scale: R0 by the placement's scale s and the row's ApplyScaleType (pre-actor.md step 2, item 3;
/// info+0xbc bit 0 and slot+0x10 are taken as clear / NaN, STOPGAP(preactor-slot-state))
float display_radius_scale(float r0, int apply, const float s[3]) {
    const float mx = std::max(std::max(s[0], s[1]), s[2]), len = std::sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
    switch (apply) {
    case 0: return r0 * std::min(mx, 100.0f);
    case 1: return r0 * std::min(mx, 10.0f);
    case 2: return r0 * std::min(mx, 2.0f);
    case 4: return r0 * len;
    case 5: return r0 + mx;
    case 6: return r0 + len;
    case 7: return r0 + s[0] + s[1];
    case 8: return r0;
    default: return r0 * mx;
    }
}

/// actor_point_distance_test 0x8036d850: the type through the table 0x83f10410 ({0, 1, 2, 3}, above 2: 0); type 1
/// the XZ distance, the others XYZ, squared against R^2
bool point_distance_test(float r, const float p[3], const float q[3], int type) {
    const int t = type < 0 || type > 2 ? 0 : type;
    const float dx = p[0] - q[0], dy = p[1] - q[1], dz = p[2] - q[2];
    const float d2 = t == 1 ? dx * dx + dz * dz : dx * dx + dy * dy + dz * dz;
    return d2 <= r * r;
}

/// "Work/<dir>/<file>.<type>.gyml" (optionally "?<member>") -> romfs "<dir>/<file>.<type>.bgyml"
std::string work_to_romfs(const std::string& w) {
    std::string p = w.substr(0, w.find('?'));
    if (p.compare(0, 5, "Work/") == 0) p = p.substr(5);
    if (p.size() > 5 && p.compare(p.size() - 5, 5, ".gyml") == 0) p = p.substr(0, p.size() - 5) + ".bgyml";
    return p;
}
/// The first file of the $parent chain (from rel) whose root sets key; null: none
const hr::BymlNode* chain_get(const hr::Romfs& romfs, std::string rel, const std::string& key, std::deque<hr::BymlNode>& keep) {
    for (int depth = 0; depth < 8 && !rel.empty(); depth++) {
        std::vector<uint8_t> b;
        hr::BymlNode n;
        if (!romfs.read(rel, b, nullptr) || !hr::byml_read(b, n)) return nullptr;
        keep.push_back(std::move(n));
        const hr::BymlNode& r = keep.back();
        if (const hr::BymlNode* v = r.get(key)) return v;
        const hr::BymlNode* parent = r.get("$parent");
        rel = parent ? work_to_romfs(parent->str) : std::string();
    }
    return nullptr;
}
/// The SSAO parameters (SceneDesc::ssao) of the map `base`: the ModelSceneShadowParam the EnvSetParam's Shadow names, its
/// SSAO struct (agl::SSAOParam's fields, the visitor f_83502460: IsEnable, SsaoType, AoFar, the Alchemy* and Scalable*
/// fields, BlurNum)
void read_ssao(const hr::Romfs& romfs, const std::string& base, hr::SceneInputs::Ssao& o, std::string& why) {
    std::deque<hr::BymlNode> keep;
    const hr::BymlNode* es = chain_get(romfs, "Banc/GameBancParam/" + base + ".game__banc__GameBancParam.bgyml", "EnvSetName", keep);
    if (!es || es->str.empty()) return void(why = "no GameBancParam EnvSetName");
    const hr::BymlNode* shadow = chain_get(romfs, "gsys/EnvSetParam/" + es->str + ".gsys__EnvSetParam.bgyml", "Shadow", keep);
    if (!shadow) return void(why = "EnvSetParam " + es->str + ": no Shadow");
    // (the SSAO struct, field by field: the struct's own "$parent" ("<file>?SSAO") first, then, where a file's SSAO is
    // absent or null (HyruleField_Adult), the file's $parent)
    std::vector<const hr::BymlNode*> chain;
    for (std::string rel = work_to_romfs(shadow->str); !rel.empty() && chain.size() < 8 && keep.size() < 32;) {
        std::vector<uint8_t> b;
        hr::BymlNode n;
        if (!romfs.read(rel, b, nullptr) || !hr::byml_read(b, n)) break;
        keep.push_back(std::move(n));
        const hr::BymlNode& r = keep.back();
        const hr::BymlNode* s = r.get("SSAO");
        const hr::BymlNode* par = nullptr;
        if (s && s->type == 0xC1) chain.push_back(s), par = s->get("$parent");
        else par = r.get("$parent");
        rel = par && !par->str.empty() ? work_to_romfs(par->str) : std::string();
    }
    if (chain.empty()) return void(why = "ModelSceneShadowParam " + shadow->str + ": no SSAO");
    auto num = [&](const char* k, double d) {
        for (const hr::BymlNode* c : chain)
            if (const hr::BymlNode* v = c->get(k)) return v->num;
        return d;
    };
    const bool enable = num("IsEnable", 0) != 0;
    const int type = (int)num("SsaoType", 0);
    o.radius = (float)num("AlchemyRadius", 0), o.max_radius = (float)num("AlchemyMaxRadius", 0), o.bias = (float)num("AlchemyBias", 0);
    o.detect_intensity = (float)num("AlchemyDetectionIntensity", 0), o.density = (float)num("AlchemyDensity", 0);
    o.ao_far = (float)num("AoFar", 0), o.sample_pairs = (uint32_t)num("AlchemySamplePairNum", 0);
    o.mip_bias = (uint32_t)num("ScalableMipBias", 0), o.num_mip_depth = (uint32_t)num("ScalableNumMipDepth", 0);
    o.use_mip_depth = num("ScalableUseMipDepth", 0) != 0, o.use_falloff = num("ScalableUseFalloff", 0) != 0;
    o.power_exponent = (float)num("ScalablePowerExponent", 1), o.blur_num = (uint32_t)num("BlurNum", 0);
    if (!enable) return void(why = "SSAO IsEnable false");
    if (type != 2) return void(why = "SsaoType " + std::to_string(type) + " (only 2, Alchemy, is the traced chain)");
    if (o.use_mip_depth || o.use_falloff) return void(why = "ScalableUseMipDepth / UseFalloff set: another ssao_compute_detect variation (not loaded)");
    if (o.sample_pairs == 0 || o.radius <= 0) return void(why = "SSAO with no samples or radius");
    o.on = true;
}
/// The projection shadow B (SceneDesc::ProjShadow) of the map `base`
void read_proj_shadow(const hr::Romfs& romfs, const std::string& base, SceneDesc::ProjShadow& ps) {
    std::deque<hr::BymlNode> keep;   // (the files read: the nodes returned point into them; a deque keeps them in place)
    const hr::BymlNode* es = chain_get(romfs, "Banc/GameBancParam/" + base + ".game__banc__GameBancParam.bgyml", "EnvSetName", keep);
    if (!es || es->str.empty()) return void(ps.why = "no GameBancParam EnvSetName");
    ps.env_set = es->str;
    const std::string set = "gsys/EnvSetParam/" + ps.env_set + ".gsys__EnvSetParam.bgyml";
    const hr::BymlNode* tex = chain_get(romfs, set, "ProjShadowB", keep);
    if (!tex || tex->str.empty()) return void(ps.why = "EnvSetParam " + ps.env_set + ": no ProjShadowB");
    {   // ("Work/Env/ShadowLeaves/output/textures/KokiriForest_shadow_leaves.ftxb": the store's name is the file's)
        std::string t = tex->str.substr(tex->str.rfind('/') + 1);
        ps.texture = t.substr(0, t.find('.'));
    }
    const hr::BymlNode* shadow = chain_get(romfs, set, "Shadow", keep);
    if (!shadow) return void(ps.why = "EnvSetParam " + ps.env_set + ": no Shadow");
    const hr::BymlNode* list = chain_get(romfs, work_to_romfs(shadow->str), "ProjectionShadow", keep);
    if (!list || list->items.size() < 2) return void(ps.why = "ModelSceneShadowParam: no ProjectionShadow[1]");
    const hr::BymlNode& e = list->items[1];
    auto num = [](const hr::BymlNode* n, float d) { return n ? (float)n->num : d; };
    if (const hr::BymlNode* v = e.get("ProjName")) ps.projector = v->str;
    if (ps.projector.empty()) return void(ps.why = "ProjectionShadow[1] has no projector");
    ps.density = num(e.get("Density"), 1), ps.bias_rotate = num(e.get("BiasRotate"), 0);
    if (const hr::BymlNode* v = e.get("Repeat")) ps.repeat = v->num != 0;
    if (const hr::BymlNode* v = e.get("BiasScale")) ps.bias_scale[0] = num(v->get("X"), 1), ps.bias_scale[1] = num(v->get("Y"), 1);
    if (const hr::BymlNode* v = e.get("BiasTrans")) ps.bias_trans[0] = num(v->get("X"), 0), ps.bias_trans[1] = num(v->get("Y"), 0);
    // (the projector: an agl ProjectorParam named so, listed by one of the set's EnvObj files (agl EnvObjMgrParam))
    const hr::BymlNode* objs = chain_get(romfs, set, "EnvObj", keep);
    const hr::BymlNode* proj = nullptr;
    for (size_t i = 0; objs && i < objs->items.size() && !proj; i++) {
        const hr::BymlNode* files = chain_get(romfs, work_to_romfs(objs->items[i].str), "EnvObj", keep);
        for (size_t k = 0; files && k < files->items.size() && !proj; k++) {
            std::vector<uint8_t> b;
            hr::BymlNode n;
            if (!romfs.read(work_to_romfs(files->items[k].str), b, nullptr) || !hr::byml_read(b, n)) continue;
            const hr::BymlNode* name = n.get("Name");
            if (name && name->str == ps.projector) keep.push_back(std::move(n)), proj = &keep.back();
        }
    }
    if (!proj) return void(ps.why = "no ProjectorParam " + ps.projector + " in the set's EnvObj lists");
    if (const hr::BymlNode* v = proj->get("Enable"); v && v->num == 0) return void(ps.why = "ProjectorParam " + ps.projector + " disabled");
    auto vec = [&](const char* key, float out[3]) {
        if (const hr::BymlNode* v = proj->get(key)) out[0] = num(v->get("X"), out[0]), out[1] = num(v->get("Y"), out[1]), out[2] = num(v->get("Z"), out[2]);
    };
    vec("ViewPos", ps.pos), vec("ViewAt", ps.at), vec("ViewUp", ps.up);
    ps.fovy_deg = num(proj->get("Fovy"), 0), ps.aspect = num(proj->get("Aspect"), 1);
    ps.near = num(proj->get("Near"), 1), ps.far = num(proj->get("Far"), 10000);
    ps.type = (int)num(proj->get("ProjType"), 0);
    if (ps.type != 0) return void(ps.why = "ProjectorParam " + ps.projector + ": ProjType " + std::to_string(ps.type) + " (only 0, perspective, is read)");
    ps.on = true;
}
}  // namespace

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
            else if (k == "fovy_deg" && !num.empty()) S.fovy_deg = num[0];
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
        if (table == "world_offset") {
            S.world_offset[k] = str;
            continue;
        }
        if (table == "placement") {
            if (k.size() == 6 && k.compare(0, 5, "point") == 0 && k[5] >= '0' && k[5] <= '6' && copy(num, S.judge_point[k[5] - '0'], 3))
                S.judge_have |= 1u << (k[5] - '0');
            continue;
        }
        if (table == "shape_seed") {
            if (!num.empty()) S.shape_seed[k] = num[0];
            continue;
        }
        if (table == "vfx") {
            if (k == "wind") S.have_vfx_wind = copy(num, S.vfx_wind, 3);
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
    // (an actor's model: its pack's ModelInfo, else by file name (Model/<anything>.<actor>.bfres.zs, ASSUMED); cached by actor)
    std::vector<std::string> models;
    for (const auto& e : std::filesystem::directory_iterator(romfs.root() + "/Model")) models.push_back(e.path().filename().string());
    std::sort(models.begin(), models.end());
    std::map<std::string, std::string> found;
    auto model_of = [&](const std::string& actor) -> std::string {
        if (const auto it = found.find(actor); it != found.end()) return it->second;
        std::string& m = found[actor];
        std::string project, fmdb, why;
        if (model_info(romfs, actor, project, fmdb, why)) {
            const std::string f = project + "." + fmdb + ".bfres.zs";
            if (std::binary_search(models.begin(), models.end(), f)) return out.by_model_info++, m = "Model/" + f;
            out.notes.push_back("actor " + actor + ": ModelInfo names " + f + ", not in Model/");
        }
        const std::string tail = "." + actor + ".bfres.zs";
        for (const std::string& f : models)
            if (f.size() > tail.size() && f.compare(f.size() - tail.size(), tail.size(), tail) == 0) return out.by_file_name++, m = "Model/" + f;
        if (std::binary_search(models.begin(), models.end(), actor + ".bfres.zs")) return out.by_file_name++, m = "Model/" + actor + ".bfres.zs";
        return m;
    };
    // (the base map's bancs: GameBancParam's Banc.Main "Work/Banc/Scene/<folder>/<file>.bcett.json", else <base>/<base>)
    if (!out.base.empty()) {
        out.banc_main = out.base + "/" + out.base;
        std::vector<uint8_t> gb;
        hr::BymlNode g;
        if (romfs.read("Banc/GameBancParam/" + out.base + ".game__banc__GameBancParam.bgyml", gb, nullptr) && hr::byml_read(gb, g))
            if (const hr::BymlNode* banc = g.get("Banc"))
                if (const hr::BymlNode* m = banc->get("Main"); m && !m->str.empty()) {
                    std::string p = m->str;
                    p = p.substr(0, p.find('.'));
                    const size_t b = p.rfind('/'), a = b == std::string::npos ? std::string::npos : p.rfind('/', b - 1);
                    if (a != std::string::npos) out.banc_main = p.substr(a + 1);
                }
        // (the static depth shadow's gate: the first file of the $parent chain that sets it; the terrain scene the same)
        std::string file = out.base;
        bool have_shadow = false, have_terrain = false, have_category = false, have_auto = false;
        for (int depth = 0; depth < 8 && !file.empty() && !(have_shadow && have_terrain && have_category && have_auto && out.static_aabb_have == 3); depth++) {
            std::vector<uint8_t> pb;
            hr::BymlNode pg;
            if (!romfs.read("Banc/GameBancParam/" + file + ".game__banc__GameBancParam.bgyml", pb, nullptr) || !hr::byml_read(pb, pg)) break;
            if (const hr::BymlNode* ss = pg.get("SceneShadowSetting")) {
                if (const hr::BymlNode* v = ss->get("IsEnableStaticDepthShadow"); v && !have_shadow) out.static_depth_shadow = v->num != 0, have_shadow = true;
                if (const hr::BymlNode* v = ss->get("IsEnableAutoCalcSDShadowAABB"); v && !have_auto) out.static_aabb_auto = v->num != 0, have_auto = true;
                const char* const box[2] = {"ManualStaticDepthShadowAABBMin", "ManualStaticDepthShadowAABBMax"};
                for (int k = 0; k < 2; k++)
                    if (const hr::BymlNode* v = ss->get(box[k]); v && !(out.static_aabb_have & (1 << k))) {
                        out.static_aabb_have |= 1 << k;
                        const char* const axes[3] = {"X", "Y", "Z"};
                        for (int i = 0; i < 3; i++)
                            if (const hr::BymlNode* c = v->get(axes[i])) out.static_aabb[k][i] = (float)c->num;
                    }
            }
            if (const hr::BymlNode* v = pg.get("TerrainSceneName"); v && !have_terrain) {
                have_terrain = true;
                if (!v->str.empty()) {
                    TerrainRef t;
                    t.scene = v->str, t.from = "GameBancParam";
                    out.terrain.push_back(t);
                }
            }
            if (const hr::BymlNode* v = pg.get("TerrainSceneCategoryForBake"); v && !have_category)
                out.terrain_bake_category = (uint32_t)v->num, have_category = true;
            if (const hr::BymlNode* v = pg.get("RenderingMode"); v && out.rendering_mode < 0) {
                // (the enum's name hashes in index order, g_83f38bb0 (seven words; f_80f5d470 searches them by the sorted
                // index list at +0x1c and returns the index))
                static const uint32_t kModes[7] = {0x6622bd46, 0x0741f1b1, 0x373335c7, 0x90aa4ae1, 0xb9cf1b40, 0x1412c3bb, 0x4e46d704};
                for (int k = 0; k < 7; k++)
                    if ((uint32_t)v->num == kModes[k]) out.rendering_mode = k;
            }
            const hr::BymlNode* parent = pg.get("$parent");   // ("Work/Banc/GameBancParam/<file>.game__banc__GameBancParam.gyml")
            file.clear();
            if (parent && !parent->str.empty()) {
                const std::string& q = parent->str;
                const size_t a = q.rfind('/') + 1, b = q.find('.', a);
                file = q.substr(a, b == std::string::npos ? std::string::npos : b - a);
            }
        }
        read_proj_shadow(romfs, out.base, out.proj_shadow_b);
        read_ssao(romfs, out.base, out.ssao, out.ssao_why);
        if (!S.banc_files.empty() && S.banc_files != out.banc_main)
            out.notes.push_back("the capture's banc_files " + S.banc_files + " differ from GameBancParam's " + out.banc_main);
    }
    // (the kept actors, Static then Dynamic (Rotate in radians); a map without a Dynamic banc is no error)
    // (the actors whose RSDB GameActorInfo row has IsFarActor or IsForceEnableStaticDepthShadow true (row parser
    // actor_info_row_parse f_805ca930: +0x73, +0x74; the parser reads keys only GameActorInfo has (HorseType, MaxLife,
    // MainRigidBodyLayer, IsBakeCaster), so the row is GameActorInfo's; f_80511b90 copies them into the model unit's
    // flags +0x88 as 0x100000 and 0x2000). f_805134c0 (0x80514960) clears such an actor's dynamic depth shadow bits when
    // the static depth shadow is on)
    std::set<std::string> static_shadow_actors;
    std::map<std::string, uint32_t> unit_flags;   // (the GameActorInfo rows: the unit's +0x88 bits they give)
    if (!out.base.empty() && std::filesystem::is_directory(romfs.root() + "/RSDB"))
        for (const auto& e : std::filesystem::directory_iterator(romfs.root() + "/RSDB")) {
            const std::string f = e.path().filename().string();
            if (f.rfind("GameActorInfo.Product.", 0) != 0 || f.find(".rstbl.byml.zs") == std::string::npos) continue;
            std::vector<uint8_t> b;
            hr::BymlNode rows;
            if (!romfs.read("RSDB/" + f, b, nullptr) || !hr::byml_read(b, rows)) {
                out.notes.push_back("RSDB/" + f + ": not read");
                break;
            }
            for (const hr::BymlNode& row : rows.items) {
                const hr::BymlNode* id = row.get("__RowId");
                const hr::BymlNode* far = row.get("IsFarActor");
                const hr::BymlNode* fs = row.get("IsForceEnableStaticDepthShadow");
                if (id && ((far && far->num != 0) || (fs && fs->num != 0))) static_shadow_actors.insert(id->str);
                // (model_unit_actor_info_flags: IsBakeCaster (+0x6e) 0x80000, IsFarActor (+0x73) 0x100000,
                // IsForceEnableStaticDepthShadow (+0x74) 0x2000)
                const hr::BymlNode* bake = row.get("IsBakeCaster");
                if (id)
                    unit_flags[id->str] = (bake && bake->num != 0 ? 0x80000u : 0) | (far && far->num != 0 ? 0x100000u : 0) |
                                          (fs && fs->num != 0 ? 0x2000u : 0);
            }
            break;
        }
    // (the ActorInfo rows' pre-actor fields (RSDB ActorInfo.Product.*.rstbl.byml.zs, the rows actor_info_fill
    // 0x805d3de0 keeps at info+0xc8))
    std::map<std::string, PreActorRow> preactor_rows;
    if (!out.base.empty() && std::filesystem::is_directory(romfs.root() + "/RSDB"))
        for (const auto& e : std::filesystem::directory_iterator(romfs.root() + "/RSDB")) {
            const std::string f = e.path().filename().string();
            if (f.rfind("ActorInfo.Product.", 0) != 0 || f.find(".rstbl.byml.zs") == std::string::npos) continue;
            std::vector<uint8_t> b;
            hr::BymlNode rows;
            if (!romfs.read("RSDB/" + f, b, nullptr) || !hr::byml_read(b, rows)) return error = "RSDB/" + f + ": not read", false;
            for (const hr::BymlNode& row : rows.items) {
                const hr::BymlNode* id = row.get("__RowId");
                const hr::BymlNode* use = row.get("UsePreActorRenderer");
                if (!id || !use || use->num == 0) continue;
                PreActorRow& r = preactor_rows[id->str];
                r.use = true;
                if (const hr::BymlNode* v = row.get("ModelProjectName")) r.project = v->str;
                if (const hr::BymlNode* v = row.get("FmdbName")) r.fmdb = v->str;
                if (const hr::BymlNode* v = row.get("DisplayRadius")) r.display = (float)v->num;
                if (const hr::BymlNode* v = row.get("LoadRadius")) r.load = (float)v->num;
                if (const hr::BymlNode* v = row.get("UnloadRadiusOffset")) r.unload_offset = (float)v->num;
                const std::pair<const char*, int*> enums[3] = {
                    {"ApplyScaleType", &r.apply_scale}, {"DisplayRadiusDistanceType", &r.display_type}, {"LoadRadiusDistanceType", &r.load_type}};
                for (const auto& [key, dst] : enums)
                    if (const hr::BymlNode* v = row.get(key)) {
                        const bool scale = dst == &r.apply_scale;
                        *dst = scale ? enum_index(v->str, kApplyScale, 9) : enum_index(v->str, kDistanceType, 12);
                        if (*dst < 0) return error = "RSDB/" + f + ": " + id->str + ": " + key + " " + v->str + " unknown", false;
                    }
            }
            break;
        }
    // (the judge's reference points: the sample's [placement]; else the camera's look-at point, env 0x230,
    // STOPGAP(judge-point-look-at): the HF capture's point 0 equals it bit for bit, the player standing still)
    uint32_t judge_have = S.judge_have;
    float judge_point[7][3];
    std::memcpy(judge_point, S.judge_point, sizeof judge_point);
    if (!judge_have && S.have_look_at) judge_have = 1, std::copy(S.look_at, S.look_at + 3, judge_point[0]);
    out.preactor_rule = judge_have != 0;
    std::set<std::string> preactor_noted;
    std::map<std::string, uint32_t> no_model;
    for (const char* kind : {"_Static", "_Dynamic"}) {
        if (out.base.empty()) break;
        const bool dynamic = kind[1] == 'D';
        std::vector<uint8_t> b;
        const std::string rel = "Banc/" + out.banc_main + kind + ".bcett.byml.zs";
        hr::BymlNode root;
        if (dynamic && !std::filesystem::exists(romfs.root() + "/" + rel)) continue;
        if (!romfs.read(rel, b, &error) || !hr::byml_read(b, root)) return error = rel + ": " + (error.empty() ? "not a BYML file" : error), false;
        const auto it = root.dict.find("Actors");
        if (it != root.dict.end())
            for (const hr::BymlNode& a : it->second.items) {
                const auto g = a.dict.find("Gyaml");
                if (g == a.dict.end()) continue;
                const std::string name = g->second.str;
                float t[3] = {0, 0, 0}, r[3] = {0, 0, 0}, s[3] = {1, 1, 1};
                auto vec = [&](const char* key, float v[3]) {
                    const auto f = a.dict.find(key);
                    if (f != a.dict.end())
                        for (size_t i = 0; i < 3 && i < f->second.items.size(); i++) v[i] = (float)f->second.items[i].num;
                };
                vec("Translate", t), vec("Rotate", r), vec("Scale", s);
                // (an actor that places a terrain scene: its name is a TerrainArc folder, and its pack (or the romfs) holds
                // TerrainArc/<name>.tscb (C: the Deku Tree's InsideTheDekuTree_0N packs). Rotation and scale are not applied
                // (the Deku actors have none))
                if (std::filesystem::is_directory(romfs.root() + "/TerrainArc/" + name) &&
                    std::none_of(out.terrain.begin(), out.terrain.end(), [&](const TerrainRef& x) { return x.scene == name && x.from == "GameBancParam"; })) {
                    TerrainRef tr;
                    tr.scene = name, tr.from = std::string("banc") + kind;
                    std::copy(t, t + 3, tr.offset);
                    std::vector<uint8_t> pack;
                    std::vector<hr::SarcEntry> es;
                    if (romfs.read("Pack/Actor/" + name + ".pack.zs", pack, nullptr) && hr::sarc_entries(pack, es))
                        for (const hr::SarcEntry& e : es)
                            if (e.name == "TerrainArc/" + name + ".tscb") tr.pack = "Pack/Actor/" + name + ".pack.zs";
                    if (!tr.pack.empty() || std::filesystem::exists(romfs.root() + "/TerrainArc/" + name + ".tscb")) out.terrain.push_back(tr);
                }
                const bool kept = std::find(out.keep.begin(), out.keep.end(), name) != out.keep.end() ||
                                  std::find(out.keep.begin(), out.keep.end(), "*") != out.keep.end();
                if (!kept && name != "VolumeFogArea") continue;
                // (Presence {FlagName, IsNegation}: the actor exists while the flag is set (unset with IsNegation), e.g.
                // HyruleField's drawbridge, Land_HrlField_DrawBridge_A_01 (down) without IsHyruleFieldBridgeClose and _A_02
                // (up) with it. The flags: the description's `flags`, Sequence_IsChildhood from a _Child map's name, the rest
                // unset (STOPGAP(save-flags): a new save's, as the samples' newgame route; no flag values are captured))
                if (const hr::BymlNode* pr = a.get("Presence")) {
                    const hr::BymlNode* f = pr->get("FlagName");
                    const hr::BymlNode* neg = pr->get("IsNegation");
                    if (f && !f->str.empty()) {
                        const bool child = out.base.size() > 6 && out.base.compare(out.base.size() - 6, 6, "_Child") == 0;
                        const bool set = std::find(out.flags.begin(), out.flags.end(), f->str) != out.flags.end() ||
                                         (f->str == "Sequence_IsChildhood" && child);
                        if (set == (neg && neg->num != 0)) {
                            out.absent++;
                            continue;
                        }
                    }
                }
                if (name == "VolumeFogArea") {   // (the fog's area records, not a model)
                    SceneDesc::FogArea fa;
                    const hr::BymlNode* dyn = a.get("Dynamic");
                    const hr::BymlNode* fp = dyn ? dyn->get("FogParams") : nullptr;
                    fa.params = fp && !fp->str.empty() ? fp->str : "Default";
                    std::copy(t, t + 3, fa.t), std::copy(r, r + 3, fa.r), std::copy(s, s + 3, fa.s);
                    out.fog_areas.push_back(fa);
                    continue;
                }
                if (!kept) continue;
                Placed p;
                p.actor = name, p.model = model_of(name);
                if (const hr::BymlNode* h = a.get("Hash"); h && h->type == 0xD5) p.hash = h->u64;
                if (const hr::BymlNode* b = a.get("Bakeable")) p.bakeable = b->num != 0;
                p.static_shadow_actor = static_shadow_actors.count(name) != 0;
                if (const auto u = unit_flags.find(name); u != unit_flags.end()) p.unit_flags = u->second;
                srt(s, r, t, p.world);
                // (a pre-actor placement (pre-actor.md "Recipe: the pre-actor placements"): eligible (slot+0x98 bit 13) with
                // UsePreActorRenderer and a ModelProjectName; STOPGAP(preactor-slot-state): its PreActorRenderInfo taken as
                // loaded, info+0xbc bits 0 and 18 clear, slot+0x10 NaN, no early-out flags or Reference parent. A row
                // without ModelProjectName (the strings at row +0x58 / +0x78 decide, U) stays a plain placement)
                if (const auto pr = preactor_rows.find(name); out.preactor_rule && pr != preactor_rows.end() && !pr->second.project.empty()) {
                    const PreActorRow& row = pr->second;
                    // (the gather, actor_grid_slots_gather 0x8036d354..0x8036d438: point 0 against LoadRadius +
                    // UnloadRadiusOffset (-1 unless both >= 0), scaled; an unset point 0 gathers nothing)
                    const float r0 = row.load >= 0 && row.unload_offset >= 0 ? row.load + row.unload_offset : -1;
                    const bool gathered = (judge_have & 1) && r0 >= 0 &&
                                          point_distance_test(display_radius_scale(r0, row.apply_scale, s), judge_point[0], t, row.load_type);
                    // (the display test, actor_display_judge 0x8036e940: displayed when DisplayRadius < 0, else when any set
                    // point is within the scaled DisplayRadius)
                    bool shown = row.display < 0;
                    for (int k = 0; k < 7 && !shown; k++)
                        shown = (judge_have >> k & 1) &&
                                point_distance_test(display_radius_scale(row.display, row.apply_scale, s), judge_point[k], t, row.display_type);
                    if (!gathered) {
                        out.preactor_not_gathered++;
                        continue;
                    }
                    if (!shown) {
                        out.preactor_hidden++;
                        continue;
                    }
                    out.preactor_shown++;
                    p.preactor = true;
                    // (the type's model: the compose job's Model/<ModelProjectName>.<FmdbName>.bfres (f_809727c0))
                    const std::string f = "Model/" + row.project + "." + row.fmdb + ".bfres.zs";
                    if (std::filesystem::exists(romfs.root() + "/" + f)) {
                        if (!p.model.empty() && p.model != f && preactor_noted.insert(name).second)
                            out.notes.push_back("pre-actor " + name + ": the row's " + f + ", ModelInfo's " + p.model);
                        p.model = f;
                    }
                }
                if (p.model.empty() && name.rfind("EftLoc_", 0) == 0) {
                    // (an effect locator: the vfx emitter sets of its effect file (created through the ELink, elink_container_create 0x80460e50))
                    out.effects.push_back(p);
                } else if (p.model.empty()) {
                    out.without_model++;
                    if (no_model[name]++ == 0 && !out.sample) out.notes.push_back("kept actor " + name + ": no model file");
                } else {
                    out.placed.push_back(p);
                    (dynamic ? out.from_dynamic : out.from_static)++;
                }
            }
    }
    if (out.sample && !no_model.empty()) {   // (a whole map: one line of the actors without a model)
        std::string list;
        for (const auto& [n, c] : no_model) list += (list.empty() ? "" : ", ") + n + (c > 1 ? " x" + std::to_string(c) : "");
        out.notes.push_back(std::to_string(no_model.size()) + " kinds of kept actors without a model (" + std::to_string(out.without_model) + "): " + list);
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
