// The map loader (map.h).
#include "map.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <map>
#include <set>

#include "byml.h"
#include "romfs.h"

namespace hr {

void srt_matrix(const float s[3], const float r[3], const float t[3], float out[12]) {
    const double cx = std::cos(r[0]), sx = std::sin(r[0]), cy = std::cos(r[1]), sy = std::sin(r[1]), cz = std::cos(r[2]), sz = std::sin(r[2]);
    const double R[9] = {cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx, sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx, -sy, cy * sx, cy * cx};
    for (int row = 0; row < 3; row++) {
        for (int c = 0; c < 3; c++) out[4 * row + c] = (float)(R[3 * row + c] * s[c]);
        out[4 * row + 3] = t[row];
    }
}

void world_offset_split(bool full, const float t[3], float out[3]) {
    for (int r = 0; r < 3; r++) out[r] = full ? t[r] : (1.0f / 0.1f) * (float)(int32_t)(t[r] * 0.1f);
}

namespace {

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
bool model_info(const Romfs& romfs, const std::string& actor, std::string& project, std::string& fmdb, std::string& why) {
    std::vector<uint8_t> pack;
    if (!romfs.read("Pack/Actor/" + actor + ".pack.zs", pack, nullptr)) return why = "no actor pack", false;
    std::vector<SarcEntry> es;
    if (!sarc_entries(pack, es)) return why = "the actor pack is not a SARC", false;
    auto member = [&](const std::string& name, BymlNode& out) {
        for (const SarcEntry& e : es)
            if (e.name == name) return byml_read(std::vector<uint8_t>(pack.begin() + e.offset, pack.begin() + e.offset + e.size), out);
        return false;
    };
    // (the ActorParam chain: the first file naming Components.ModelInfoRef)
    std::string param = "Actor/" + actor + ".engine__actor__ActorParam.bgyml", ref;
    for (int depth = 0; depth < 8 && !param.empty() && ref.empty(); depth++) {
        BymlNode ap;
        if (!member(param, ap)) break;
        if (const BymlNode* c = ap.get("Components"))
            if (const BymlNode* r = c->get("ModelInfoRef")) ref = r->str;
        const BymlNode* par = ap.get("$parent");
        param = par ? pack_member(par->str) : std::string();
    }
    if (ref.empty()) return why = "no ModelInfoRef", false;
    // (the ModelInfo chain: a field the file lacks from its $parent)
    std::string mi = pack_member(ref);
    for (int depth = 0; depth < 8 && !mi.empty() && (project.empty() || fmdb.empty()); depth++) {
        BymlNode m;
        if (!member(mi, m)) break;
        if (const BymlNode* v = m.get("ModelProjectName"); v && project.empty()) project = v->str;
        if (const BymlNode* v = m.get("FmdbName"); v && fmdb.empty()) fmdb = v->str;
        const BymlNode* par = m.get("$parent");
        mi = par ? pack_member(par->str) : std::string();
    }
    if (project.empty() || fmdb.empty()) return why = "ModelInfo without ModelProjectName / FmdbName", false;
    return true;
}

}  // namespace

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
    bool single = false;             // (+0xe4 IsSinglePreActorRender -> info+0xbc bit 16)
    std::string project, fmdb;       // (ModelProjectName, FmdbName -> info+0xa0 / +0xa8)
    int apply_scale = 1;             // (+0x80 ApplyScaleType: 1 ScaleMaxLimit10)
    float display = 1000;            // (+0xa8 DisplayRadius)
    int display_type = 1;            // (+0xac DisplayRadiusDistanceType: 1 EuclideanXZ)
    float load = 1100;               // (+0xb4 LoadRadius)
    int load_type = 1;               // (+0xb8 LoadRadiusDistanceType)
    float unload_offset = 100;       // (+0xdc UnloadRadiusOffset)
    float calc = 900;                // (+0x88 CalcRadius)
    int calc_type = 1;               // (+0x8c CalcRadiusDistanceType)
    float create_offset = 1;         // (+0x94 CreateRadiusOffset)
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

// (the 35 Hashes pcc_bcul_parse 0x82be0e10 drops from every list (the compare tree 0x82be1230..0x82be1588), so they
// are never hidden)
const uint64_t kPccSkip[] = {
    0x0b540899e75c7f50, 0x26bde1f70b1507c7, 0x38d7859c8cdfd532, 0x3eaa6e92d881146c, 0x4259f12ec4080833, 0x42a98fa446a0626e,
    0x44fcb5f58bfc8cdd, 0x451eb0c209f8416b, 0x4540f9e12e2525b0, 0x57d63c31a8017fb8, 0x5b8ff90e8ea9ce19, 0x60dbd4c3c9daf7a0,
    0x7555bb5cd3bb3032, 0x789ec948c8db9520, 0x7e33df1d6ee28f26, 0x7fdccb196f146e8a, 0x86308fd0347ff324, 0x8afbb202ca27d066,
    0x8b2b77dcfebebe13, 0x8e7a7af8220dc5f5, 0x95d1a47768d727fb, 0x9872dd60f74177cf, 0xb291fca5625d69fe, 0xbff5762958c84414,
    0xcfab7bc90d9c8249, 0xd68d4d262340bf4e, 0xdbdb7123ffc211f9, 0xdfcf512b2caf19a6, 0xdff5b808cda490a0, 0xe7782f5fa5620bee,
    0xe8a6e818c97bf852, 0xe99e0ba2dc694700, 0xe9fddee5b982baea, 0xfc0faaf5ea14682f, 0xfe04dc2b58c53b37};

template <class T> bool read_le(const std::vector<uint8_t>& b, size_t at, T& v) {
    if (at + sizeof(T) > b.size()) return false;
    std::memcpy(&v, b.data() + at, sizeof(T));
    return true;
}

/// The precomputed culling's hidden set for the base positions (pre-actor.md "Recipe: precomputed culling"): the Hashes
/// in the list of every active box (a box is active when it contains a base position, cull_precomputed 0x82bde830;
/// 0x82bdf54c..0x82bdf5a4), minus the dropped ones. on: false when no box is active (M+0x1d0 == 0) or an active list
/// does not parse (I: its entry never loads, so the activation 0x82bdfcd0..0x82bdff2c never completes and M+0x4c bit 7
/// keeps the gate off). A scene without PreComputedCulling/<scene>/Boxes.bbox has no boxes. False: a file is missing or
/// malformed beyond the parsers' own checks (error says why)
bool pcc_hidden_set(const Romfs& romfs, const std::string& scene, const std::vector<std::array<float, 3>>& bases, std::set<uint64_t>& hidden,
                    std::vector<uint64_t>& active, bool& on, std::string& error) {
    hidden.clear(), active.clear(), on = false;
    const std::string rel = "PreComputedCulling/" + scene + "/Boxes.bbox.zs";
    if (!std::filesystem::exists(romfs.root() + "/" + rel)) return true;
    std::vector<uint8_t> b;
    if (!romfs.read(rel, b, &error)) return error = rel + ": " + error, false;
    uint32_t version = 0, count = 0;
    // (pcc_bbox_parse 0x80bfedf0: version 2 (0x80bfee4c), a count that is not 0 (it only sizes the pool), then 44-byte
    // records to the end of the file)
    if (!read_le(b, 0, version) || !read_le(b, 4, count) || version != 2 || count == 0)
        return error = rel + ": not a version 2 box file", false;
    for (size_t o = 8; o + 44 <= b.size(); o += 44) {
        // (a record: u64 id, the centre c, three floats read and dropped (0x80bfefd8..0x80bff000), the half-extents h)
        uint64_t id = 0;
        float f[9];
        read_le(b, o, id);
        std::memcpy(f, b.data() + o + 8, sizeof f);
        // (one box is patched in code: h.x + 12 (0x80bff098))
        if (id == 0x939c55348b5b2455ull) f[6] += 12;
        // (min = c - h, max = c + h (0x80bff0a0..0x80bff0c0))
        float mn[3], mx[3];
        for (int k = 0; k < 3; k++) mn[k] = f[k] - f[6 + k], mx[k] = f[k] + f[6 + k];
        // (the containment test 0x82bdf54c..0x82bdf5a4: all six compares inclusive)
        bool in = false;
        for (const auto& p : bases)
            in = in || (mn[0] <= p[0] && p[0] <= mx[0] && mn[1] <= p[1] && p[1] <= mx[1] && mn[2] <= p[2] && p[2] <= mx[2]);
        if (in) active.push_back(id);
    }
    for (size_t i = 0; i < active.size(); i++) {
        char name[17];
        std::snprintf(name, sizeof name, "%016llx", (unsigned long long)active[i]);
        const std::string lrel = std::string("PreComputedCulling/RuntimeId/") + name + ".bcul.zs";
        std::vector<uint8_t> l;
        if (!romfs.read(lrel, l, &error)) return error = lrel + ": " + error, false;
        // (pcc_bcul_parse: u32 version, rejected unless 2 (0x82be0ea8); u64 id and u32 stored, not checked; u32 count
        // (it only sizes the set); u64 Hashes to the end of the file. A duplicate Hash fails the parse. (A Hash below
        // 0x40 goes into a 64-bit mask instead of the set (0x82be1594): the same membership))
        uint32_t lv = 0;
        if (!read_le(l, 0, lv) || lv != 2 || l.size() < 20) {
            hidden.clear();
            return true;
        }
        std::set<uint64_t> set;
        for (size_t o = 20; o + 8 <= l.size(); o += 8) {
            uint64_t h = 0;
            read_le(l, o, h);
            if (std::find(std::begin(kPccSkip), std::end(kPccSkip), h) != std::end(kPccSkip)) continue;
            if (!set.insert(h).second) {
                hidden.clear();
                return true;
            }
        }
        if (i == 0) hidden = std::move(set);
        else
            for (auto it = hidden.begin(); it != hidden.end();) it = set.count(*it) ? std::next(it) : hidden.erase(it);
    }
    on = !active.empty();
    return true;
}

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

/// actor_presence_judge 0x800bca80 for a pre-actor type's slot (pre-actor.md "Recipe: the actor presence judge"): true
/// when its real actor exists. The slot is judged (slot+0x98 bit 6: no row sets NoUseIActorPresenceJudgeIfBanc).
/// STOPGAP(presence-gates): the mode word ([info+0]+0x58 against the world manager's mode), the time-of-day condition
/// (slot+0x14 bit 2) and the save table (slot+0x14 bit 3) taken as passing, J+0xe8 as not 1; and, under
/// STOPGAP(preactor-slot-state), slot+0x98 bits 2 and 23 and slot+0x9c bits 4, 6 and 12 clear, slot+0x10 NaN.
/// STOPGAP(presence-height): the vertical band H ([info+0]+0x64, its source U) is not tested
bool presence_judge(const PreActorRow& row, uint64_t hash, const float s[3], const float t[3], uint32_t have, const float (*point)[3]) {
    // (actor_presence_distance 0x800bcd80: info+0xbc bit 15 (a pre-actor type): R = CalcRadius + CreateRadiusOffset
    // when both are >= 0, else -1 (0x800bce0c..0x800bce64), with CalcRadiusDistanceType; R < 0: true)
    const float r = row.calc >= 0 && row.create_offset >= 0 ? row.create_offset + row.calc : -1;
    if (r < 0) return true;
    const float rs = display_radius_scale(r, row.apply_scale, s);
    // (the per-Hash offsets E (0x800bcf00..0x800bd0d4); bit 12 of slot+0x9c clear: 0 for any other Hash)
    float e = 0;
    switch (hash) {
    case 0x91d23958400ff1b9ull: case 0xb3b35910830a7a39ull: e = -2000; break;
    case 0x084605cd93612695ull: case 0x39d722343a4a5761ull: e = 220; break;
    case 0x3d26c2653580ccd7ull: e = 100; break;
    case 0xbdc498f0b697e4fdull: case 0xd96d392bfe06391full: case 0xe13465e8025641b1ull: case 0xeed3f3ccb08202abull:
    case 0x297d1f5578fa3632ull: case 0x38948616355060a4ull: case 0x6df24fd8024a31a9ull: case 0x6e921180739f3878ull: e = 120; break;
    default: break;
    }
    const float d = std::max(0.0f, rs + e);
    // (point 0 with D, then points 2..6 with D + 40; point 1 is not tested)
    for (int k = 0; k < 7; k++) {
        if (k == 1 || !(have >> k & 1)) continue;
        if (point_distance_test(k == 0 ? d : d + 40, point[k], t, row.calc_type)) return true;
    }
    return false;
}

/// "Work/<dir>/<file>.<type>.gyml" (optionally "?<member>") -> romfs "<dir>/<file>.<type>.bgyml"
std::string work_to_romfs(const std::string& w) {
    std::string p = w.substr(0, w.find('?'));
    if (p.compare(0, 5, "Work/") == 0) p = p.substr(5);
    if (p.size() > 5 && p.compare(p.size() - 5, 5, ".gyml") == 0) p = p.substr(0, p.size() - 5) + ".bgyml";
    return p;
}
/// The first file of the $parent chain (from rel) whose root sets key; null: none
const BymlNode* chain_get(const Romfs& romfs, std::string rel, const std::string& key, std::deque<BymlNode>& keep) {
    for (int depth = 0; depth < 8 && !rel.empty(); depth++) {
        std::vector<uint8_t> b;
        BymlNode n;
        if (!romfs.read(rel, b, nullptr) || !byml_read(b, n)) return nullptr;
        keep.push_back(std::move(n));
        const BymlNode& r = keep.back();
        if (const BymlNode* v = r.get(key)) return v;
        const BymlNode* parent = r.get("$parent");
        rel = parent ? work_to_romfs(parent->str) : std::string();
    }
    return nullptr;
}
/// The SSAO parameters (MapDesc::ssao) of the map `base`: the ModelSceneShadowParam the EnvSetParam's Shadow names, its
/// SSAO struct (agl::SSAOParam's fields, the visitor f_83502460: IsEnable, SsaoType, AoFar, the Alchemy* and Scalable*
/// fields, BlurNum)
void read_ssao(const Romfs& romfs, const std::string& base, SceneInputs::Ssao& o, std::string& why) {
    std::deque<BymlNode> keep;
    const BymlNode* es = chain_get(romfs, "Banc/GameBancParam/" + base + ".game__banc__GameBancParam.bgyml", "EnvSetName", keep);
    if (!es || es->str.empty()) return void(why = "no GameBancParam EnvSetName");
    const BymlNode* shadow = chain_get(romfs, "gsys/EnvSetParam/" + es->str + ".gsys__EnvSetParam.bgyml", "Shadow", keep);
    if (!shadow) return void(why = "EnvSetParam " + es->str + ": no Shadow");
    // (the SSAO struct, field by field: the struct's own "$parent" ("<file>?SSAO") first, then, where a file's SSAO is
    // absent or null (HyruleField_Adult), the file's $parent)
    std::vector<const BymlNode*> chain;
    for (std::string rel = work_to_romfs(shadow->str); !rel.empty() && chain.size() < 8 && keep.size() < 32;) {
        std::vector<uint8_t> b;
        BymlNode n;
        if (!romfs.read(rel, b, nullptr) || !byml_read(b, n)) break;
        keep.push_back(std::move(n));
        const BymlNode& r = keep.back();
        const BymlNode* s = r.get("SSAO");
        const BymlNode* par = nullptr;
        if (s && s->type == 0xC1) chain.push_back(s), par = s->get("$parent");
        else par = r.get("$parent");
        rel = par && !par->str.empty() ? work_to_romfs(par->str) : std::string();
    }
    if (chain.empty()) return void(why = "ModelSceneShadowParam " + shadow->str + ": no SSAO");
    auto num = [&](const char* k, double d) {
        for (const BymlNode* c : chain)
            if (const BymlNode* v = c->get(k)) return v->num;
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
/// The projection shadow item i (0: A, 1: B; MapDesc::ProjShadow) of the map `base`
void read_proj_shadow(const Romfs& romfs, const std::string& base, int item, MapDesc::ProjShadow& ps) {
    const std::string tex_key = item ? "ProjShadowB" : "ProjShadowA";
    std::deque<BymlNode> keep;   // (the files read: the nodes returned point into them; a deque keeps them in place)
    const BymlNode* es = chain_get(romfs, "Banc/GameBancParam/" + base + ".game__banc__GameBancParam.bgyml", "EnvSetName", keep);
    if (!es || es->str.empty()) return void(ps.why = "no GameBancParam EnvSetName");
    ps.env_set = es->str;
    const std::string set = "gsys/EnvSetParam/" + ps.env_set + ".gsys__EnvSetParam.bgyml";
    const BymlNode* tex = chain_get(romfs, set, tex_key, keep);
    if (!tex || tex->str.empty()) return void(ps.why = "EnvSetParam " + ps.env_set + ": no " + tex_key);
    {   // ("Work/Env/ShadowLeaves/output/textures/KokiriForest_shadow_leaves.ftxb": the store's name is the file's)
        std::string t = tex->str.substr(tex->str.rfind('/') + 1);
        ps.texture = t.substr(0, t.find('.'));
    }
    const BymlNode* shadow = chain_get(romfs, set, "Shadow", keep);
    if (!shadow) return void(ps.why = "EnvSetParam " + ps.env_set + ": no Shadow");
    const BymlNode* list = chain_get(romfs, work_to_romfs(shadow->str), "ProjectionShadow", keep);
    if (!list || list->items.size() <= (size_t)item) return void(ps.why = "ModelSceneShadowParam: no ProjectionShadow[" + std::to_string(item) + "]");
    const BymlNode& e = list->items[item];
    auto num = [](const BymlNode* n, float d) { return n ? (float)n->num : d; };
    if (const BymlNode* v = e.get("ProjName")) ps.projector = v->str;
    if (ps.projector.empty()) return void(ps.why = "ProjectionShadow[" + std::to_string(item) + "] has no projector");
    ps.density = num(e.get("Density"), 1), ps.bias_rotate = num(e.get("BiasRotate"), 0);
    if (const BymlNode* v = e.get("Repeat")) ps.repeat = v->num != 0;
    if (const BymlNode* v = e.get("BiasScale")) ps.bias_scale[0] = num(v->get("X"), 1), ps.bias_scale[1] = num(v->get("Y"), 1);
    if (const BymlNode* v = e.get("BiasTrans")) ps.bias_trans[0] = num(v->get("X"), 0), ps.bias_trans[1] = num(v->get("Y"), 0);
    // (the projector: an agl ProjectorParam named so, listed by one of the set's EnvObj files (agl EnvObjMgrParam))
    const BymlNode* objs = chain_get(romfs, set, "EnvObj", keep);
    const BymlNode* proj = nullptr;
    for (size_t i = 0; objs && i < objs->items.size() && !proj; i++) {
        const BymlNode* files = chain_get(romfs, work_to_romfs(objs->items[i].str), "EnvObj", keep);
        for (size_t k = 0; files && k < files->items.size() && !proj; k++) {
            std::vector<uint8_t> b;
            BymlNode n;
            if (!romfs.read(work_to_romfs(files->items[k].str), b, nullptr) || !byml_read(b, n)) continue;
            const BymlNode* name = n.get("Name");
            if (name && name->str == ps.projector) keep.push_back(std::move(n)), proj = &keep.back();
        }
    }
    if (!proj) return void(ps.why = "no ProjectorParam " + ps.projector + " in the set's EnvObj lists");
    if (const BymlNode* v = proj->get("Enable"); v && v->num == 0) return void(ps.why = "ProjectorParam " + ps.projector + " disabled");
    auto vec = [&](const char* key, float out[3]) {
        if (const BymlNode* v = proj->get(key)) out[0] = num(v->get("X"), out[0]), out[1] = num(v->get("Y"), out[1]), out[2] = num(v->get("Z"), out[2]);
    };
    vec("ViewPos", ps.pos), vec("ViewAt", ps.at), vec("ViewUp", ps.up);
    ps.fovy_deg = num(proj->get("Fovy"), 45), ps.aspect = num(proj->get("Aspect"), 1);
    ps.near = num(proj->get("Near"), 1), ps.far = num(proj->get("Far"), 10000);
    ps.type = (int)num(proj->get("ProjType"), 0);
    if (ps.type != 0) return void(ps.why = "ProjectorParam " + ps.projector + ": ProjType " + std::to_string(ps.type) + " (only 0, perspective, is read)");
    ps.on = true;
}
}  // namespace

bool read_light_set(const Romfs& romfs, const std::string& env_set, LightSet& out, std::string& why) {
    std::deque<BymlNode> keep;
    const BymlNode* objs = chain_get(romfs, "gsys/EnvSetParam/" + env_set + ".gsys__EnvSetParam.bgyml", "EnvObj", keep);
    if (!objs || objs->items.empty()) return why = "EnvSetParam " + env_set + ": no EnvObj list", false;
    out.list = work_to_romfs(objs->items[0].str);
    const BymlNode* files = chain_get(romfs, out.list, "EnvObj", keep);
    if (!files) return why = out.list + ": no EnvObj", false;
    static constexpr int kEntry[9] = {0, 1, 2, 3, 6, 4, 5, 7, 8};   // (object i -> entry +8 k: 4 -> +0x30, 5 -> +0x20, 6 -> +0x28)
    int i = 0;
    for (size_t k = 0; k < files->items.size() && i < 9; k++) {
        const std::string& p = files->items[k].str;
        if (p.find("/DirectionalLightParam/") == std::string::npos && p.find("/ProjectorParam/") == std::string::npos) continue;
        EnvLight& e = out.entry[kEntry[i++]];
        e.path = work_to_romfs(p);
        std::vector<uint8_t> b;
        BymlNode n;
        if (!romfs.read(e.path, b, nullptr) || !byml_read(b, n)) return why = "cannot read " + e.path, false;
        auto num = [](const BymlNode* v, float d) { return v ? (float)v->num : d; };
        if (const BymlNode* v = n.get("Name")) e.name = v->str;
        if (const BymlNode* v = n.get("DiffuseColor"))
            e.color[0] = num(v->get("R"), 1), e.color[1] = num(v->get("G"), 1), e.color[2] = num(v->get("B"), 1), e.color[3] = num(v->get("A"), 1);
        e.intensity = num(n.get("Intensity"), 0);
        if (const BymlNode* v = n.get("Direction"))
            e.direction[0] = num(v->get("X"), 0), e.direction[1] = num(v->get("Y"), -1), e.direction[2] = num(v->get("Z"), 0);
        if (const BymlNode* v = n.get("ViewCoordinate")) e.view_coordinate = v->num != 0;
        e.have = true;
    }
    return true;
}

bool load_map(const Romfs& romfs, const MapQuery& q, MapDesc& out, std::string& error) {
    out.base = q.base;
    if (q.pcc_player_have) out.bake_ref_have = true, std::copy(q.pcc_player, q.pcc_player + 3, out.bake_ref);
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
        BymlNode g;
        if (romfs.read("Banc/GameBancParam/" + out.base + ".game__banc__GameBancParam.bgyml", gb, nullptr) && byml_read(gb, g))
            if (const BymlNode* banc = g.get("Banc"))
                if (const BymlNode* m = banc->get("Main"); m && !m->str.empty()) {
                    std::string p = m->str;
                    p = p.substr(0, p.find('.'));
                    const size_t b = p.rfind('/'), a = b == std::string::npos ? std::string::npos : p.rfind('/', b - 1);
                    if (a != std::string::npos) out.banc_main = p.substr(a + 1);
                }
        // (the static depth shadow's gate: the first file of the $parent chain that sets it; the terrain scene the same)
        std::string file = out.base;
        bool have_shadow = false, have_ss = false, have_terrain = false, have_category = false, have_auto = false, have_bake_lod = false, have_cloud[2] = {};
        int have_aabb = 0;
        for (int depth = 0; depth < 8 && !file.empty() && !(have_shadow && have_terrain && have_category && have_auto && out.static_aabb_have == 3 && have_aabb == 3 && have_bake_lod &&
                                                       !out.world_param.empty()); depth++) {
            std::vector<uint8_t> pb;
            BymlNode pg;
            if (!romfs.read("Banc/GameBancParam/" + file + ".game__banc__GameBancParam.bgyml", pb, nullptr) || !byml_read(pb, pg)) break;
            if (const BymlNode* ss = pg.get("SceneShadowSetting")) {
                if (const BymlNode* v = ss->get("IsEnableStaticDepthShadow"); v && !have_shadow) out.static_depth_shadow = v->num != 0, have_shadow = true;
                if (const BymlNode* v = ss->get("IsEnableScreenSpaceShadow"); v && !have_ss) out.ss_shadow = v->num != 0, have_ss = true;
                if (const BymlNode* v = ss->get("IsEnableAutoCalcSDShadowAABB"); v && !have_auto) out.static_aabb_auto = v->num != 0, have_auto = true;
                if (const BymlNode* v = ss->get("CloudShadowFadeInStart"); v && !have_cloud[0]) out.cloud_fade_start = (float)v->num, have_cloud[0] = true;
                if (const BymlNode* v = ss->get("CloudShadowFadeInRange"); v && !have_cloud[1]) out.cloud_fade_range = (float)v->num, have_cloud[1] = true;
                const char* const box[2] = {"ManualStaticDepthShadowAABBMin", "ManualStaticDepthShadowAABBMax"};
                for (int k = 0; k < 2; k++)
                    if (const BymlNode* v = ss->get(box[k]); v && !(out.static_aabb_have & (1 << k))) {
                        out.static_aabb_have |= 1 << k;
                        const char* const axes[3] = {"X", "Y", "Z"};
                        for (int i = 0; i < 3; i++)
                            if (const BymlNode* c = v->get(axes[i])) out.static_aabb[k][i] = (float)c->num;
                    }
            }
            if (const BymlNode* v = pg.get("TerrainSceneName"); v && !have_terrain) {
                have_terrain = true;
                if (!v->str.empty()) {
                    TerrainRef t;
                    t.scene = v->str, t.from = "GameBancParam";
                    // (the game's loader f_80a06fa0 formats TerrainArc/<name>.tscb and loads it through the resource
                    // system: the actor pack's member first (DeathMountainTrail_02, GoronCity_02, KakarikoVillage_02 are
                    // pack-only), else the romfs file)
                    std::vector<uint8_t> pack;
                    std::vector<SarcEntry> es;
                    if (romfs.read("Pack/Actor/" + t.scene + ".pack.zs", pack, nullptr) && sarc_entries(pack, es))
                        for (const SarcEntry& e : es)
                            if (e.name == "TerrainArc/" + t.scene + ".tscb") t.pack = "Pack/Actor/" + t.scene + ".pack.zs";
                    out.terrain.push_back(t);
                }
            }
            if (const BymlNode* v = pg.get("TerrainSceneCategoryForBake"); v && !have_category)
                out.terrain_bake_category = (uint32_t)v->num, have_category = true;
            for (int k = 0; k < 2; k++)
                if (const BymlNode* v = pg.get(k ? "WorldAabbMax" : "WorldAabbMin"); v && !(have_aabb & (1 << k))) {
                    have_aabb |= 1 << k;
                    const char* const axes[3] = {"X", "Y", "Z"};
                    for (int i = 0; i < 3; i++)
                        if (const BymlNode* c = v->get(axes[i])) (k ? out.world_aabb_max : out.world_aabb_min)[i] = (int)c->num;
                }
            if (const BymlNode* v = pg.get("IsEnableBakeTextureLOD"); v && !have_bake_lod) out.bake_texture_lod = v->num != 0, have_bake_lod = true;
            if (const BymlNode* v = pg.get("RenderingMode"); v && out.rendering_mode < 0) {
                // (the enum's name hashes in index order, g_83f38bb0 (seven words; f_80f5d470 searches them by the sorted
                // index list at +0x1c and returns the index))
                static const uint32_t kModes[7] = {0x6622bd46, 0x0741f1b1, 0x373335c7, 0x90aa4ae1, 0xb9cf1b40, 0x1412c3bb, 0x4e46d704};
                for (int k = 0; k < 7; k++)
                    if ((uint32_t)v->num == kModes[k]) out.rendering_mode = k;
            }
            if (const BymlNode* v = pg.get("WorldMgrName"); v && !v->str.empty() && out.world_param.empty()) {
                const size_t a = v->str.rfind('/') + 1, b = v->str.find('.', a);
                out.world_param = v->str.substr(a, b == std::string::npos ? std::string::npos : b - a);
            }
            const BymlNode* parent = pg.get("$parent");   // ("Work/Banc/GameBancParam/<file>.game__banc__GameBancParam.gyml")
            file.clear();
            if (parent && !parent->str.empty()) {
                const std::string& ps = parent->str;
                const size_t a = ps.rfind('/') + 1, b = ps.find('.', a);
                file = ps.substr(a, b == std::string::npos ? std::string::npos : b - a);
            }
        }
        read_proj_shadow(romfs, out.base, 0, out.proj_shadow_a);
        read_proj_shadow(romfs, out.base, 1, out.proj_shadow_b);
        read_ssao(romfs, out.base, out.ssao, out.ssao_why);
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
            BymlNode rows;
            if (!romfs.read("RSDB/" + f, b, nullptr) || !byml_read(b, rows)) {
                out.notes.push_back("RSDB/" + f + ": not read");
                break;
            }
            for (const BymlNode& row : rows.items) {
                const BymlNode* id = row.get("__RowId");
                const BymlNode* far = row.get("IsFarActor");
                const BymlNode* fs = row.get("IsForceEnableStaticDepthShadow");
                if (id && ((far && far->num != 0) || (fs && fs->num != 0))) static_shadow_actors.insert(id->str);
                // (model_unit_actor_info_flags: IsBakeCaster (+0x6e) 0x80000, IsFarActor (+0x73) 0x100000,
                // IsForceEnableStaticDepthShadow (+0x74) 0x2000, IsInvalidShapeLod (+0x78, the parser's key at 0x83dfb8dd) 0x20000000)
                const BymlNode* bake = row.get("IsBakeCaster");
                const BymlNode* nolod = row.get("IsInvalidShapeLod");
                if (id)
                    unit_flags[id->str] = (bake && bake->num != 0 ? 0x80000u : 0) | (far && far->num != 0 ? 0x100000u : 0) |
                                          (fs && fs->num != 0 ? 0x2000u : 0) | (nolod && nolod->num != 0 ? 0x20000000u : 0);
            }
            break;
        }
    // (the ActorInfo rows' pre-actor fields (RSDB ActorInfo.Product.*.rstbl.byml.zs, the rows actor_info_fill
    // 0x805d3de0 keeps at info+0xc8))
    std::map<std::string, PreActorRow> preactor_rows;
    // (every row's LOD inputs (Placed::lod_display, lod_half_diag): DisplayRadius at row +0xa8 (the row constructor's default
    // 1000 when absent), ModelAabbMax / Min at +0xbc / +0xc8 (the parser f_805cb760); the half diagonal as
    // model_unit_actor_info_flags computes it (0x80511c1c..0x80511c58): each half extent, then x² + y² + z² with fused
    // adds, its root when > 0)
    struct LodRow {
        float display = 1000, half_diag = 0;
        bool half_diag_set = false;
    };
    std::map<std::string, LodRow> lod_rows;
    if (!out.base.empty() && std::filesystem::is_directory(romfs.root() + "/RSDB"))
        for (const auto& e : std::filesystem::directory_iterator(romfs.root() + "/RSDB")) {
            const std::string f = e.path().filename().string();
            if (f.rfind("ActorInfo.Product.", 0) != 0 || f.find(".rstbl.byml.zs") == std::string::npos) continue;
            std::vector<uint8_t> b;
            BymlNode rows;
            if (!romfs.read("RSDB/" + f, b, nullptr) || !byml_read(b, rows)) return error = "RSDB/" + f + ": not read", false;
            for (const BymlNode& row : rows.items) {
                const BymlNode* id = row.get("__RowId");
                if (id) {
                    LodRow& lr = lod_rows[id->str];
                    if (const BymlNode* v = row.get("DisplayRadius")) lr.display = (float)v->num;
                    const BymlNode* mx = row.get("ModelAabbMax");
                    const BymlNode* mn = row.get("ModelAabbMin");
                    auto at = [](const BymlNode* n, const char* k) {
                        const BymlNode* v = n ? n->get(k) : nullptr;
                        return v ? (float)v->num : 0.0f;
                    };
                    const float hx = (at(mx, "X") - at(mn, "X")) * 0.5f, hy = (at(mx, "Y") - at(mn, "Y")) * 0.5f, hz = (at(mx, "Z") - at(mn, "Z")) * 0.5f;
                    const float sq = std::fma(hz, hz, std::fma(hy, hy, hx * hx));
                    if (sq > 0) lr.half_diag = std::sqrt(sq), lr.half_diag_set = true;
                }
                const BymlNode* use = row.get("UsePreActorRenderer");
                if (!id || !use || use->num == 0) continue;
                PreActorRow& r = preactor_rows[id->str];
                r.use = true;
                if (const BymlNode* v = row.get("ModelProjectName")) r.project = v->str;
                if (const BymlNode* v = row.get("FmdbName")) r.fmdb = v->str;
                if (const BymlNode* v = row.get("IsSinglePreActorRender")) r.single = v->num != 0;
                if (const BymlNode* v = row.get("DisplayRadius")) r.display = (float)v->num;
                if (const BymlNode* v = row.get("LoadRadius")) r.load = (float)v->num;
                if (const BymlNode* v = row.get("UnloadRadiusOffset")) r.unload_offset = (float)v->num;
                if (const BymlNode* v = row.get("CalcRadius")) r.calc = (float)v->num;
                if (const BymlNode* v = row.get("CreateRadiusOffset")) r.create_offset = (float)v->num;
                const std::pair<const char*, int*> enums[4] = {
                    {"ApplyScaleType", &r.apply_scale}, {"DisplayRadiusDistanceType", &r.display_type}, {"LoadRadiusDistanceType", &r.load_type}, {"CalcRadiusDistanceType", &r.calc_type}};
                for (const auto& [key, dst] : enums)
                    if (const BymlNode* v = row.get(key)) {
                        const bool scale = dst == &r.apply_scale;
                        *dst = scale ? enum_index(v->str, kApplyScale, 9) : enum_index(v->str, kDistanceType, 12);
                        if (*dst < 0) return error = "RSDB/" + f + ": " + id->str + ": " + key + " " + v->str + " unknown", false;
                    }
            }
            break;
        }
    // (the judge's reference points P_k: the host's (MapQuery))
    const uint32_t judge_have = q.judge_have;
    const auto& judge_point = q.judge_point;
    out.preactor_rule = judge_have != 0;
    // (the precomputed culling gate (pre-actor.md "Recipe: precomputed culling"), actor_display_judge 0x8036e9d8..0x8036eab8:
    // a placement whose Hash is in the list of every active box is not displayed. The base positions
    // (0x82bded84..0x82bdf4bc), in order: the camera's eye e; (e.x, p.y, e.z) with p the player position M+0xac
    // (0x82bdf3d0..0x82bdf434: not in a CrumblingGanonCastle scene, neither e.x nor p.x the NaN marker 0x7fc00000);
    // the judge's points 2..6 that are set (pcc_base_pos_add 0x82be02d0).
    // STOPGAP(pcc-gate-state): no event runs (so neither the second base position's event test nor the two event
    // names that switch the feature off apply), the gate's state words are on (M+0x48 & 0x1003 == 0x1003, M+0x4c bit 6,
    // M+0x50 == 5) and every active box's list is loaded (a settled frame: M+0x4c bit 7 clear).
    // STOPGAP(pcc-player-base-tests): the two tests before the second base position (the game flag 0xdca9ed78 and the
    // player component's bytes +0x9bc / +0x9bd) taken as passing)
    std::set<uint64_t> pcc_hidden;
    bool pcc_on = false;
    if (q.pcc_have && !out.base.empty()) {
        std::vector<std::array<float, 3>> bases{{q.pcc_eye[0], q.pcc_eye[1], q.pcc_eye[2]}};
        auto nan_marker = [](float v) {
            uint32_t u;
            std::memcpy(&u, &v, 4);
            return u == 0x7fc00000u;
        };
        if (q.pcc_player_have && out.base.rfind("CrumblingGanonCastle", 0) != 0 && !nan_marker(q.pcc_eye[0]) && !nan_marker(q.pcc_player[0]))
            bases.push_back({q.pcc_eye[0], q.pcc_player[1], q.pcc_eye[2]});
        for (int k = 2; k < 7; k++)
            if (judge_have >> k & 1) bases.push_back({judge_point[k][0], judge_point[k][1], judge_point[k][2]});
        if (!pcc_hidden_set(romfs, out.base, bases, pcc_hidden, out.pcc_boxes, pcc_on, error)) return false;
    }
    std::set<std::string> preactor_noted;
    std::map<std::string, uint32_t> no_model;
    for (const char* kind : {"_Static", "_Dynamic"}) {
        if (out.base.empty()) break;
        const bool dynamic = kind[1] == 'D';
        std::vector<uint8_t> b;
        const std::string rel = "Banc/" + out.banc_main + kind + ".bcett.byml.zs";
        BymlNode root;
        if (dynamic && !std::filesystem::exists(romfs.root() + "/" + rel)) continue;
        if (!romfs.read(rel, b, &error) || !byml_read(b, root)) return error = rel + ": " + (error.empty() ? "not a BYML file" : error), false;
        const auto it = root.dict.find("Actors");
        if (it != root.dict.end())
            for (const BymlNode& a : it->second.items) {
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
                    std::vector<SarcEntry> es;
                    if (romfs.read("Pack/Actor/" + name + ".pack.zs", pack, nullptr) && sarc_entries(pack, es))
                        for (const SarcEntry& e : es)
                            if (e.name == "TerrainArc/" + name + ".tscb") tr.pack = "Pack/Actor/" + name + ".pack.zs";
                    if (!tr.pack.empty() || std::filesystem::exists(romfs.root() + "/TerrainArc/" + name + ".tscb")) out.terrain.push_back(tr);
                }
                const bool kept = std::find(q.keep.begin(), q.keep.end(), name) != q.keep.end() ||
                                  std::find(q.keep.begin(), q.keep.end(), "*") != q.keep.end();
                if (!kept && name != "VolumeFogArea") continue;
                // (Presence {FlagName, IsNegation}: the actor exists while the flag is set (unset with IsNegation), e.g.
                // HyruleField's drawbridge, Land_HrlField_DrawBridge_A_01 (down) without IsHyruleFieldBridgeClose and _A_02
                // (up) with it. The flags: the host's (MapQuery::flags), Sequence_IsChildhood from a _Child map's name, the rest
                // unset (STOPGAP(save-flags): a new save's, as the zoo samples' newgame route; no flag values are captured))
                if (const BymlNode* pr = a.get("Presence")) {
                    const BymlNode* f = pr->get("FlagName");
                    const BymlNode* neg = pr->get("IsNegation");
                    if (f && !f->str.empty()) {
                        const bool child = out.base.size() > 6 && out.base.compare(out.base.size() - 6, 6, "_Child") == 0;
                        const bool set = std::find(q.flags.begin(), q.flags.end(), f->str) != q.flags.end() ||
                                         (f->str == "Sequence_IsChildhood" && child);
                        if (set == (neg && neg->num != 0)) {
                            out.absent++;
                            continue;
                        }
                    }
                }
                if (name == "VolumeFogArea") {   // (the fog's area records, not a model)
                    MapDesc::FogArea fa;
                    const BymlNode* dyn = a.get("Dynamic");
                    const BymlNode* fp = dyn ? dyn->get("FogParams") : nullptr;
                    fa.params = fp && !fp->str.empty() ? fp->str : "Default";
                    std::copy(t, t + 3, fa.t), std::copy(r, r + 3, fa.r), std::copy(s, s + 3, fa.s);
                    out.fog_areas.push_back(fa);
                    continue;
                }
                if (!kept) continue;
                Placed p;
                p.actor = name, p.model = model_of(name);
                if (const BymlNode* h = a.get("Hash"); h && h->type == 0xD5) p.hash = h->u64;
                if (p.hash) p.shape_seed = (float)murmur3_32(std::to_string(p.hash)) * 0x1p-32f;
                if (const BymlNode* b = a.get("Bakeable")) p.bakeable = b->num != 0;
                p.static_shadow_actor = static_shadow_actors.count(name) != 0;
                if (const auto u = unit_flags.find(name); u != unit_flags.end()) p.unit_flags = u->second;
                if (const auto l = lod_rows.find(name); l != lod_rows.end())
                    p.lod_display = l->second.display, p.lod_half_diag = l->second.half_diag, p.lod_half_diag_set = l->second.half_diag_set;
                if (const BymlNode* dyn = a.get("Dynamic")) {
                    if (const BymlNode* c = dyn->get("GameModelController_LodStartDistCoef"); c && c->type == 0xD2) p.lod_start_coef = (float)c->num;
                    if (const BymlNode* c = dyn->get("GameModelController_LodMaxLevelDistScale"); c && c->type == 0xD2) p.lod_max_level_scale = (float)c->num;
                }
                srt_matrix(s, r, t, p.world);
                std::copy(s, s + 3, p.scale);
                {
                    const float one[3] = {1, 1, 1};
                    srt_matrix(one, r, t, p.rows);
                }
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
                    // (a gathered slot whose real actor exists is not gated by the precomputed culling (pre-actor.md "Real
                    // actors are not gated by their own Hash"): the create pass actor_slot_create_update 0x800b6c20 walks the
                    // gathered slots (I) and creates the actor when actor_presence_judge 0x800bca80 passes. Such a slot stays
                    // in the pre-actor display test: in verify_hf_batch15, 42 placements inside their presence radius are
                    // instances in the game's walk, so creation does not take a slot out of the pre-actor set there
                    // (STOPGAP(real-actor-draw): which of the actor and the pre-actor instance draws it is open))
                    const bool real_actor = presence_judge(row, p.hash, s, t, judge_have, judge_point);
                    if (real_actor) out.preactor_real_actor++;
                    if (!real_actor && pcc_on && pcc_hidden.count(p.hash)) {
                        out.preactor_pcc_hidden++;
                        continue;
                    }
                    if (!shown) {
                        out.preactor_hidden++;
                        continue;
                    }
                    out.preactor_shown++;
                    p.preactor = true;
                    p.preactor_single = row.single;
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
                    if (no_model[name]++ == 0 && !q.whole_map) out.notes.push_back("kept actor " + name + ": no model file");
                } else {
                    out.placed.push_back(p);
                    (dynamic ? out.from_dynamic : out.from_static)++;
                }
            }
    }
    if (q.whole_map && !no_model.empty()) {   // (a whole map: one line of the actors without a model)
        std::string list;
        for (const auto& [n, c] : no_model) list += (list.empty() ? "" : ", ") + n + (c > 1 ? " x" + std::to_string(c) : "");
        out.notes.push_back(std::to_string(no_model.size()) + " kinds of kept actors without a model (" + std::to_string(out.without_model) + "): " + list);
    }
    for (const MapQuery::Extra& a : q.extra) {
        const std::string model = model_of(a.name);
        if (model.empty()) {
            out.notes.push_back("actor " + a.name + ": no model file");
            continue;
        }
        for (const std::array<float, 12>& w : a.world) {
            Placed p;
            p.actor = a.name, p.model = model;
            std::copy(w.begin(), w.end(), p.world);
            out.placed.push_back(p);
        }
    }
    return true;
}

}  // namespace hr
