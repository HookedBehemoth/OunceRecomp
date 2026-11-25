// The environment palettes and what the game derives from them (palette.h, docs/graphics/palette-chain.md).
#include "palette.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>

#include "byml.h"
#include "romfs.h"

namespace hr {

namespace {

/// A minimal BYML reader (v2-v7, little endian; tools/dump/byml.py): the root dictionary's scalars, strings and
/// colour dictionaries ({R, G, B, A})
class Byml {
public:
    explicit Byml(const std::vector<uint8_t>& d) : d_(d) {}
    bool root(std::map<std::string, Palette::Value>& out) {
        if (d_.size() < 16 || d_[0] != 'Y' || d_[1] != 'B') return false;
        if (!strtab(u32(4), keys_) || !strtab(u32(8), strs_)) return false;
        const uint32_t r = u32(12);
        if (!r || at(r) != 0xC1) return false;
        return flatten(r, "", out, 0);
    }

private:
    /// A dictionary's entries into out; a nested dictionary that is not a colour as "Parent.Child" (e.g.
    /// VolumeFogParams1.MieDensity, VolumeFogNoiseParams.Noise1Velocity.Y), so a $parent's nested fields merge one by one
    bool flatten(uint32_t off, const std::string& prefix, std::map<std::string, Palette::Value>& out, int depth) const {
        std::map<std::string, std::pair<uint8_t, uint32_t>> e;
        if (depth > 8 || !dict(off, e)) return false;
        for (const auto& [k, tv] : e) {
            Palette::Value v = value(tv.first, tv.second);
            if (tv.first == 0xC1 && v.kind != Palette::Value::Color && at(tv.second) == 0xC1) {
                if (!flatten(tv.second, prefix + k + ".", out, depth + 1)) return false;
                continue;
            }
            out[prefix + k] = v;
        }
        return true;
    }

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
    bool dict(uint32_t off, std::map<std::string, std::pair<uint8_t, uint32_t>>& out) const {
        const uint32_t n = u32(off) >> 8;
        if (!ok(off + 4, 8ull * n)) return false;
        for (uint32_t i = 0; i < n; i++) {
            const uint64_t e = off + 4 + 8ull * i;
            const uint32_t k = u32(e) & 0xFFFFFF;
            if (k >= keys_.size()) return false;
            out[keys_[k]] = {at(e + 3), u32(e + 4)};
        }
        return true;
    }
    Palette::Value value(uint8_t t, uint32_t v) const {
        Palette::Value r;
        float f;
        switch (t) {
        case 0xA0: r.kind = Palette::Value::String, r.str = v < strs_.size() ? strs_[v] : ""; break;
        case 0xD0: r.kind = Palette::Value::Bool, r.b = v != 0; break;
        case 0xD1: r.kind = Palette::Value::Number, r.num = (int32_t)v; break;
        case 0xD3: r.kind = Palette::Value::Number, r.num = v; break;
        case 0xD2: std::memcpy(&f, &v, 4), r.kind = Palette::Value::Number, r.num = f; break;
        case 0xC1: {   // (a colour: {R, G, B, A} floats)
            std::map<std::string, std::pair<uint8_t, uint32_t>> e;
            if (!dict(v, e)) break;
            static const char* const kC[4] = {"R", "G", "B", "A"};
            int got = 0;
            for (int c = 0; c < 4; c++)
                if (auto it = e.find(kC[c]); it != e.end() && it->second.first == 0xD2) std::memcpy(&r.rgba[c], &it->second.second, 4), got++;
            if (got == 4 && e.size() == 4) r.kind = Palette::Value::Color;
            break;
        }
        default: break;
        }
        return r;
    }
};

/// "Work/.../Name.game__wm__ResEnvPalette.gyml" -> "Name"
std::string base_name(const std::string& path) {
    std::string s = path.substr(path.rfind('/') == std::string::npos ? 0 : path.rfind('/') + 1);
    return s.substr(0, s.find('.'));
}

/// Krystek's rational fit of the Planckian locus in CIE 1960 (u, v), as UE4 and the game have it
void planck_uv(double T, double& u, double& v) {
    u = (0.860117757 + 1.54118254e-4 * T + 1.28641212e-7 * T * T) / (1 + 8.42420235e-4 * T + 7.08145163e-7 * T * T);
    v = (0.317398726 + 4.22806245e-5 * T + 4.20481691e-8 * T * T) / (1 - 2.89741816e-5 * T + 1.61456053e-7 * T * T);
}
void uv_to_xy(double u, double v, double& x, double& y) {
    x = 3 * u / (2 * u - 8 * v + 4), y = 2 * v / (2 * u - 8 * v + 4);
}
void mul3(const double a[9], const double b[9], double o[9]) {
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++) o[3 * r + c] = a[3 * r] * b[c] + a[3 * r + 1] * b[3 + c] + a[3 * r + 2] * b[6 + c];
}
void inv3(const double m[9], double o[9]) {
    const double a = m[0], b = m[1], c = m[2], d = m[3], e = m[4], f = m[5], g = m[6], h = m[7], i = m[8];
    const double det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    const double r[9] = {e * i - f * h, c * h - b * i, b * f - c * e, f * g - d * i, a * i - c * g, c * d - a * f, d * h - e * g, b * g - a * h, a * e - b * d};
    for (int k = 0; k < 9; k++) o[k] = r[k] / det;
}
}  // namespace

namespace {
/// A BYML file's root fields and its $parent chain, the files fetched by name; the palette's fields over its parents'
bool load_chain(const std::string& want, const std::function<bool(const std::string&, std::vector<uint8_t>&, std::string&)>& fetch,
                std::vector<std::string>& chain, std::map<std::string, Palette::Value>& fields, std::string& error) {
    chain.clear(), fields.clear();
    std::vector<std::map<std::string, Palette::Value>> levels;   // (the file first, then its parents)
    std::string cur = want;
    while (!cur.empty()) {
        if (chain.size() > 16) return error = want + ": a $parent loop", false;
        std::vector<uint8_t> b;
        if (!fetch(cur, b, error)) return false;
        std::map<std::string, Palette::Value> f;
        if (!Byml(b).root(f)) return error = cur + ": not a BYML dictionary", false;
        chain.push_back(cur);
        auto par = f.find("$parent");
        cur = par != f.end() && par->second.kind == Palette::Value::String ? base_name(par->second.str) : std::string();
        if (par != f.end()) f.erase(par);
        levels.push_back(std::move(f));
    }
    for (auto it = levels.rbegin(); it != levels.rend(); ++it)
        for (auto& [k, v] : *it) fields[k] = v;
    return true;
}
}  // namespace

bool Palette::load(const Romfs& romfs, const std::string& want, std::string& error) {
    std::vector<uint8_t> pack;
    if (!romfs.read("Pack/EnvPalette.pack.zs", pack, &error)) return false;
    std::vector<SarcEntry> es;
    if (!sarc_entries(pack, es)) return error = "Pack/EnvPalette.pack.zs is not a SARC", false;
    name = want;
    return load_chain(want, [&](const std::string& cur, std::vector<uint8_t>& out, std::string& err) {
        for (const SarcEntry& e : es)
            if (e.name.find("ResEnvPalette/") != std::string::npos && base_name(e.name) == cur && e.name.find(".game__wm__ResEnvPalette.") != std::string::npos) {
                out.assign(pack.begin() + e.offset, pack.begin() + e.offset + e.size);
                return true;
            }
        return err = "palette " + cur + ": not in Pack/EnvPalette.pack", false;
    }, chain, fields, error);
}

bool Palette::load_world_param(const Romfs& romfs, const std::string& want, std::string& error) {
    name = want;
    // (loose in the romfs, else in the Bootup pack: MainField, HyruleField_Child's / _Adult's $parent, is only there)
    std::vector<uint8_t> pack;
    std::vector<SarcEntry> es;
    return load_chain(want, [&](const std::string& cur, std::vector<uint8_t>& out, std::string& err) {
        const std::string rel = "WorldMgr/WorldParam/" + cur + ".game__wm__WorldParam.bgyml";
        if (romfs.read(rel, out, &err)) return true;
        const char* const bootup = "Pack/Bootup.Nin_Ounce_NVN2.pack.zs";
        if (pack.empty() && (!romfs.read(bootup, pack, &err) || !sarc_entries(pack, es))) return err = rel + ": not loose, and " + bootup + " unreadable", false;
        for (const SarcEntry& e : es)
            if (e.name == rel) return out.assign(pack.begin() + e.offset, pack.begin() + e.offset + e.size), true;
        return err = rel + ": neither loose nor in " + bootup, false;
    }, chain, fields, error);
}

bool world_palette(const Romfs& romfs, const Palette& world, int hour, int minute, std::string& palette, std::string& how, std::string& error) {
    const auto str = [&](const char* k) {
        const auto it = world.fields.find(k);
        return it != world.fields.end() && it->second.kind == Palette::Value::String ? base_name(it->second.str) : std::string();
    };
    const std::string table = str("BasePalette_Bluesky");
    if (table.empty()) {
        palette = str("DefaultEnvPalette");
        how = "the WorldParam's DefaultEnvPalette";
        return !palette.empty() || (error = world.name + ": neither BasePalette_Bluesky nor DefaultEnvPalette", false);
    }
    std::vector<uint8_t> pack;
    if (!romfs.read("Pack/EnvPalette.pack.zs", pack, &error)) return false;
    std::vector<SarcEntry> es;
    if (!sarc_entries(pack, es)) return error = "Pack/EnvPalette.pack.zs is not a SARC", false;
    const std::string want = "WorldMgr/ResEnvPaletteTimeTable/" + table + ".game__wm__ResEnvPaletteTimeTable.bgyml";
    BymlNode root;
    bool got = false;
    for (const SarcEntry& e : es)
        if (e.name == want) got = byml_read(std::vector<uint8_t>(pack.begin() + e.offset, pack.begin() + e.offset + e.size), root);
    if (!got) return error = want + ": not in Pack/EnvPalette.pack", false;
    const BymlNode* arr = root.get("TimeTableArray");
    if (!arr || arr->items.empty()) return error = want + ": no TimeTableArray", false;
    if (hour < 0) hour = 12, minute = 0;
    const int now = 60 * hour + minute;
    const BymlNode* pick = &arr->items.back();   // (before the first entry: the day before's last)
    int pick_at = -1;
    for (const BymlNode& e : arr->items) {
        const BymlNode *h = e.get("Hour"), *m = e.get("Min");
        const int at = 60 * (h ? (int)h->num : 0) + (m ? (int)m->num : 0);
        if (at <= now && at >= pick_at) pick = &e, pick_at = at;
    }
    const BymlNode* p = pick->get("EnvPalette");
    if (!p || p->str.empty()) return error = want + ": an entry without EnvPalette", false;
    palette = base_name(p->str);
    char b[160];
    std::snprintf(b, sizeof b, "the time table %s at %02d:%02d (entry %s)", table.c_str(), hour, minute,
                  pick->get("Name") ? pick->get("Name")->str.c_str() : "?");
    how = b;
    return true;
}

bool byml_string_map(const std::vector<uint8_t>& data, std::map<std::string, std::string>& out) {
    std::map<std::string, Palette::Value> f;
    if (!Byml(data).root(f)) return false;
    for (const auto& [k, v] : f)
        if (v.kind == Palette::Value::String) out[k] = v.str;
    return true;
}

void main_light_travel(const Palette& w, float out[3], std::vector<std::string>* missing) {
    const float k = 0.01745329424738884f;   // (float32 pi / 180, as the code has it)
    const float A = (float)w.number("MainLightAzimuth", 0, missing) * k, E = (float)w.number("MainLightElevation", 90, missing) * k;
    const float Emin = (float)w.number("MainLightMinElevation", -90, nullptr) * k;   // (default -pi/2: neither capture sets it)
    const float v[3] = {std::sin(A) * std::cos(E), std::max(std::sin(E), std::sin(Emin)), std::cos(A) * std::cos(E)};
    const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    for (int i = 0; i < 3; i++) out[i] = -v[i] / l;
}

double Palette::number(const std::string& f, double dflt, std::vector<std::string>* missing) const {
    auto it = fields.find(f);
    if (it != fields.end() && it->second.kind == Value::Number) return it->second.num;
    if (missing) missing->push_back(f);
    return dflt;
}
bool Palette::flag(const std::string& f, bool dflt, std::vector<std::string>* missing) const {
    auto it = fields.find(f);
    if (it != fields.end() && it->second.kind == Value::Bool) return it->second.b;
    if (missing) missing->push_back(f);
    return dflt;
}
void Palette::color(const std::string& f, float out[3], std::vector<std::string>* missing) const {
    auto it = fields.find(f);
    if (it != fields.end() && it->second.kind == Value::Color) {
        std::memcpy(out, it->second.rgba, 12);
        return;
    }
    if (missing) missing->push_back(f);
    out[0] = out[1] = out[2] = 0;
}
bool Palette::color4(const std::string& f, float out[4], std::vector<std::string>* missing) const {
    auto it = fields.find(f);
    if (it != fields.end() && it->second.kind == Value::Color) {
        std::memcpy(out, it->second.rgba, 16);
        return true;
    }
    if (missing) missing->push_back(f);
    return false;
}

void white_balance(double T, double tint, double m[9]) {
    // (palette-chain.md 1, the constants of f_80355d20: the daylight locus x_D in 1/T' (T' = T x 1.4388/1.438), the
    // Planckian (u, v), the tint along the isotherm, Bradford to D65)
    const double Tp = T * 1.4388 / 1.438, i = 1 / Tp;
    const bool hi = Tp > 7000;
    const double A = hi ? 2.0064e9 : 4.607e9, B = hi ? 1.9018e6 : 2.9678e6, C = hi ? 247.48 : 99.11, D = hi ? 0.23704 : 0.244063;
    const double xd = ((-A * i + B) * i + C) * i + D, yd = -3 * xd * xd + 2.87 * xd - 0.275;
    double u, v;
    planck_uv(T, u, v);
    const double n = std::hypot(u, v), du = n > 0 ? u / n : 0, dv = n > 0 ? v / n : 0, t = tint * 0.05;
    double xp, yp, xi, yi;
    uv_to_xy(u, v, xp, yp);
    uv_to_xy(u - dv * t, v + du * t, xi, yi);
    double x = T < 4000 ? xp : xd, y = T < 4000 ? yp : yd;
    x += xi - xp, y += yi - yp;
    y = std::max(y, 1e-6);
    const double src[3] = {x / y, 1, (1 - x - y) / y};
    static const double brad[9] = {0.8951, 0.2664, -0.1614, -0.7502, 1.7135, 0.0367, 0.0389, -0.0685, 1.0296};
    static const double s2x[9] = {0.4124564, 0.3575761, 0.1804375, 0.2126729, 0.7151522, 0.0721750, 0.0193339, 0.1191920, 0.9503041};
    static const double x2s[9] = {3.2409699, -1.5373832, -0.4986108, -0.9692436, 1.8759675, 0.0415551, 0.0556301, -0.2039770, 1.0569715};
    static const double d65[3] = {0.941379, 1.040436, 1.089767};
    double lms[3], scale[9] = {}, ib[9], a[9], b[9], c[9];
    for (int r = 0; r < 3; r++) lms[r] = brad[3 * r] * src[0] + brad[3 * r + 1] * src[1] + brad[3 * r + 2] * src[2];
    for (int k = 0; k < 3; k++) scale[4 * k] = d65[k] / lms[k];
    inv3(brad, ib);
    mul3(x2s, ib, a), mul3(a, scale, b), mul3(b, brad, c), mul3(c, s2x, m);
}

void planckian_rgb(double T, double rgb[3]) {
    // (palette-chain.md 3: the locus point at Y = 1, to linear sRGB with the XYZ -> sRGB matrix that reproduces the bytes
    // (Lindbloom's D65 one; the white balance's own differs in the 4th digit))
    double u, v, x, y;
    planck_uv(T, u, v);
    uv_to_xy(u, v, x, y);
    const double X = x / y, Z = (1 - x - y) / y;
    static const double m[9] = {3.2404542, -1.5371385, -0.4985314, -0.9692660, 1.8760108, 0.0415560, 0.0556434, -0.2040259, 1.0572252};
    for (int r = 0; r < 3; r++) rgb[r] = m[3 * r] * X + m[3 * r + 1] + m[3 * r + 2] * Z;
}

VolumeFogScene volume_fog_scene(const Palette& p, const Palette& w) {
    VolumeFogScene s;
    std::vector<std::string>* miss = &s.missing;
    auto num = [&](const Palette& from, const std::string& k, double dflt) { return (float)from.number(k, dflt, miss); };
    s.enabled = p.flag("VolumeFogIsEnabled", false, miss);
    s.start = num(w, "VolumeFogStartDistance", 1), s.end = num(w, "VolumeFogEndDistance", 200), s.zpow = num(w, "VolumeFogConstantZPow", 1);
    s.main_light_scale = num(p, "VolumeFogMainLightScale", 1);
    s.light_params[0] = num(p, "VolumeFogProbeBakeLightScale", 1), s.light_params[1] = num(p, "VolumeFogProbeSkyLightScale", 0);
    s.light_params[2] = num(p, "VolumeFogProbeBounceLightScale", 0), s.light_params[3] = num(p, "VolumeFogDynamicLightScale", 1);
    static const char* const kXyz[3] = {"X", "Y", "Z"};
    // (at most 1: the volumes are made at full size, and the programs bound their writes by the scaled size)
    for (int k = 0; k < 3; k++) s.res_scale[k] = std::clamp(num(w, std::string("VolumeFogResScaleConsole.") + kXyz[k], 1), 0.0f, 1.0f);
    const std::string N = "VolumeFogNoiseParams.";
    s.shape[2] = num(w, N + "WindScale", 0.75);
    for (int k = 0; k < 3; k++) {
        s.noise1_scale[k] = num(w, N + "Noise1Scale." + kXyz[k], 1), s.noise2_scale[k] = num(w, N + "Noise2Scale." + kXyz[k], 1);
        s.noise1_velocity[k] = num(w, N + "Noise1Velocity." + kXyz[k], 0), s.noise2_velocity[k] = num(w, N + "Noise2Velocity." + kXyz[k], 0);
    }
    s.noise1_scale[3] = num(w, N + "Noise1Strength", 1), s.noise2_scale[3] = num(w, N + "Noise2Strength", 0.5);
    s.noise1_velocity[3] = num(w, N + "Noise1Cutoff", 0.5), s.noise2_velocity[3] = num(w, N + "Noise2Cutoff", 0.5);
    for (int i = 0; i < 2; i++) {
        VolumeFogScene::Fog& f = s.fog[i];
        const std::string F = "VolumeFogParams" + std::to_string(i + 1) + ".";
        auto col = [&](const char* k, float out[3], float dflt) {
            auto it = p.fields.find(F + k);
            if (it != p.fields.end() && it->second.kind == Palette::Value::Color) std::memcpy(out, it->second.rgba, 12);
            else out[0] = out[1] = out[2] = dflt, miss->push_back(F + k);
        };
        // (cIntParams: bits 0, 1, 3, 4 set in both captures (I: the layer's enable flags), bit 2 EnableProjectionShadow, bit 5
        // UseHeightMap (C, 0x1b / 0x1f / 0x3f). The zoo has no height map: bit 5 stays clear)
        const bool on = p.flag("VolumeFogEnableFog" + std::to_string(i + 1), true, miss);
        f.use_height_map = p.flag(F + "UseHeightMap", false, miss);
        f.flags = on ? 0x1bu | (p.flag(F + "EnableProjectionShadow", false, miss) ? 4u : 0u) : 0u;
        f.params1[0] = num(p, F + "MieAnisotropy", 0), f.params1[1] = std::pow(10.0f, -num(p, F + "RayleighDensity", 7));
        f.params1[2] = num(p, F + "EHFFalloff", 0), f.params1[3] = num(p, F + "EHFYOffset", 0);
        float c[3];
        const float ke = std::pow(10.0f, -num(p, F + "EmissionDensity", 7)), km = std::pow(10.0f, -num(p, F + "MieDensity", 7)),
                    ka = std::pow(10.0f, -num(p, F + "AbsorptionDensity", 7));
        col("EmissionColor", c, 0);
        for (int k = 0; k < 3; k++) f.emission[k] = c[k] * ke;
        col("MieColor", c, 1);
        for (int k = 0; k < 3; k++) f.scatter[k] = c[k] * km;
        col("AbsorptionColor", c, 0);
        for (int k = 0; k < 3; k++) f.absorption[k] = (1 - c[k]) * ka;
        const float nf[4] = {num(p, F + "NearDensity", 1), num(p, F + "NearFadeStart", 1), num(p, F + "NearFadeEnd", 10), num(p, F + "NoiseStrength", 0)};
        const float ff[4] = {num(p, F + "FarDensity", 1), num(p, F + "FarFadeStart", 30), num(p, F + "FarFadeEnd", 100), 1};
        std::memcpy(f.near_params, nf, sizeof nf), std::memcpy(f.far_params, ff, sizeof ff);
    }
    // (the sky fog words, env +0x640.. (blocks-environment.md; both captures): 1/SfParam_far, SfParam_near/SfParam_far (I),
    // 0, 3 (I: constant); 1/(FogEnd - FogStart), FogStart/(FogEnd - FogStart), 1, 1 (I); SfParam_attenuation,
    // SfParam_horizontal, the scatter density (0 here), +0x66c (? -0.006 in both captures: 0); AfParam_attenuationForGrd, 0,
    // AfParam_attenuationForSky, 0.7 (I: constant); FogColor.rgb, +0x68c (0 in both))
    const float far = num(p, "SfParam_far", 15000), fs = num(p, "FogStart", 0), fe = num(p, "FogEnd", 600);
    float fc[3];
    p.color("FogColor", fc, miss);
    const float sky[20] = {1 / far, num(p, "SfParam_near", 0) / far, 0, 3, 1 / std::max(fe - fs, 1e-6f), fs / std::max(fe - fs, 1e-6f), 1, 1,
                           num(p, "SfParam_attenuation", 15), num(p, "SfParam_horizontal", 2.4), 0, 0, num(p, "AfParam_attenuationForGrd", 1), 0,
                           num(p, "AfParam_attenuationForSky", 1), 0.7f, fc[0], fc[1], fc[2], 0};
    std::memcpy(s.sky_fog, sky, sizeof sky);
    s.scatter_fog = !p.flag("VolumeFogDisableScatterFog", false, miss);
    s.scatter_density = num(p, "SfParam_density", 0.85);
    return s;
}

PaletteScene palette_scene(const Palette& p) {
    PaletteScene s;
    std::vector<std::string>* miss = &s.missing;
    double m[9];
    white_balance(p.number("WhiteBalanceTemperature", 6500, miss), p.number("WhiteBalanceTint", 0, miss), m);
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++) s.tonemap_m[4 * r + c] = (float)m[3 * r + c];
    s.ev = (float)p.number("ExposureValue", 0, miss);
    s.adaptation = p.number("ExposureBakeLightCorrect", 0, miss) != 0 || p.number("ExposureShadowCorrect", 0, miss) != 0;
    s.ev_adapted = s.ev;   // (EV' = EV: exact without adaptation; else the settled value needs the GPU's light sum)
    if (p.flag("BgDifUseTemperature", false, miss)) {
        double rgb[3];
        planckian_rgb(p.number("BgDifTemperature", 6500, miss), rgb);
        for (int k = 0; k < 3; k++) s.sun_color[k] = (float)rgb[k];
    } else {
        p.color("BgDifColor", s.sun_color, miss);
    }
    s.sun_intensity = (float)p.number("BgDifIntensity", 0, miss);
    float top[3], bottom[3];
    p.color("HemiLightColorTop", top, miss), p.color("HemiLightColorBottom", bottom, miss);
    float hemi = (float)p.number("HemiLightIntensity", 0, miss);
    if (p.flag("HemiLightIsEnableExposureLink", false, miss)) hemi *= std::exp2(-s.ev_adapted);   // (I: by the field's name)
    for (int k = 0; k < 3; k++) s.sky_ambient[k] = top[k] * hemi, s.ground_ambient[k] = bottom[k] * hemi;
    s.bloom_threshold = (float)p.number("BloomThreshold", 0, miss);
    s.bloom_intensity = (float)p.number("BloomIntensity", 0, miss);
    s.bloom_clamp = (float)p.number("BloomClampedLuminance", 10, miss);
    // (the ambient probe's values; defaults: the captures' words where a palette lacks them (InsideTheDekuTree: env
    // 0x220 = 0x224 = 1, light block +0x10 = 1))
    s.bounce_directional = (float)p.number("DirectionalLightBounceScale", 1, miss);
    s.bounce_sky = (float)p.number("SkyLightBounceScale", 1, miss);
    p.color4("CubeMapAmbientColor", s.cube_ambient, miss);
    s.sky_adhoc = (float)p.number("SkyLightAdhocScale", 1, miss);
    s.af_grd = (float)p.number("AfParam_attenuationForGrd", 1, miss);
    s.af_sky = (float)p.number("AfParam_attenuationForSky", 1, miss);
    p.color4("FogColor", s.fog_color, miss);
    return s;
}

}  // namespace hr
