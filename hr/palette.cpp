// The environment palettes and what the game derives from them (palette.h).
#include "palette.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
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

namespace {
/// x mod 86400 in [0, 86400) (the day-window helpers' mod)
int64_t day_mod(int64_t x) { return ((x % 86400) + 86400) % 86400; }

/// palette-chain.md "Recipe: the time-of-day sun", step 3: the rotations of f_803d32a0 0x803d35e8..0x803d39f4 (the
/// game's +-0 terms left out: bit-exact)
void orbit_rx(float h, float v[3]) {
    const float s = sinf(h), c = cosf(h);
    const float A = 1.0f + -(s * (s + s)), B = s * (c + c);
    const float y = std::fma(-B, v[2], A * v[1]), z = std::fma(v[2], A, v[1] * B);
    v[1] = y, v[2] = z;
}
void orbit_ry(float h, float v[3]) {
    const float s = sinf(h), c = cosf(h);
    const float B = s * (c + c), C = std::fma(s + s, s, -1.0f);
    const float x = std::fma(v[2], B, -C * v[0]), z = std::fma(v[2], -C, -B * v[0]);
    v[0] = x, v[2] = z;
}

/// A WorldParam number the solar sun needs: fatal when the chain lacks it (the WorldParam constructor's defaults are
/// not read)
float solar_field(const Palette& w, const char* k) {
    const auto it = w.fields.find(k);
    if (it == w.fields.end() || it->second.kind != Palette::Value::Number) {
        std::fprintf(stderr, "zoo: %s: IsSolarMotion without %s (the WorldParam default is not read)\n", w.name.c_str(), k);
        std::exit(1);
    }
    return (float)it->second.num;
}

/// The time-of-day sun's travel (palette-chain.md "Recipe: the time-of-day sun (IsSolarMotion)": scene_env_wm_input_build
/// 0x803eb6f8..0x803eb980, f_803d32a0, f_803cd500, scene_env_sun_dir_time 0x803cd750, f_803ccfd0), t the clock in seconds
void solar_travel(const Palette& w, int64_t t, float out[3]) {
    const float k = 0.01745329424738884f;   // (g_83e6038c = 0x3c8efa36)
    const float pi = 3.14159274101257324f, half_pi = 1.57079637050628662f, q = 0.785398185253143311f;   // (0x40490fdb, 0x3fc90fdb, g_83e604c0)
    // (1. the inputs, wm +0x894.. +0x8a8)
    const float az = solar_field(w, "SunRiseAzimuth") * k, el = solar_field(w, "SunElevation") * k;
    const float emin = solar_field(w, "MainLightMinElevation") * k, m = solar_field(w, "SunMotionModify");
    // (2. the day window, f_803d32a0: SunriseMin's default 0 (palette-chain.md); the WmGlobalParam Default's
    // MoonRiseOffsetMin and MoonSetOffsetMin, both 0)
    const auto it = w.fields.find("SunriseMin");
    const int64_t rise_min = it != w.fields.end() && it->second.kind == Palette::Value::Number ? (int64_t)it->second.num : 0;
    int64_t rise = (int64_t)solar_field(w, "SunriseHoure") * 3600 + rise_min * 60;
    const int64_t set = (int64_t)solar_field(w, "SunsetHoure") * 3600 + (int64_t)solar_field(w, "SunsetMin") * 60;
    rise -= rise == set;
    const int64_t cd0 = day_mod(rise), D = day_mod(set - rise), cd8 = day_mod(set), cdc = day_mod(rise - set);
    // (6.1: the moon (f_803cd150) inside the moon window: not decoded)
    if (day_mod(t - cd8) < cdc) {
        std::fprintf(stderr, "zoo: %s: the clock %lld is in the moon window (f_803cd150, not decoded)\n", w.name.c_str(), (long long)t);
        std::exit(1);
    }
    // (3. the orbit: the axis wm+0x38 and the base wm+0x50)
    float axis[3] = {0, 0, -1}, base[3] = {0, 0, -1};
    orbit_rx(std::fma(el, 0.5f, q), axis), orbit_ry(std::fma(az, -0.5f, -q), axis);
    orbit_rx(0.0f, base), orbit_ry(az * -0.5f, base);
    // (4. the day fraction, f_803cd500)
    float f;
    const int64_t d = day_mod(t - cd0);
    if (d < D) {
        f = std::min(std::max((float)d / (float)D, 0.0f), 1.0f);
    } else {
        const int64_t N = day_mod(cd0 - (cd0 + D));
        const float g = std::min(std::max((float)day_mod(t - cd0 - D) / (float)N, 0.0f), 1.0f);
        const float r = (float)N / (float)D;
        f = g < 0.5f ? std::fma(r, g, 1.0f) : r * (g - 1.0f);
    }
    // (5. the direction, output a2 (wm+0xb08): x from the clamped fraction; the warp, then the base rotated by theta
    // about the axis)
    const float x = std::min(std::max(f, 0.0f), 1.0f) * pi;
    float th = x;
    if (x < half_pi) th = atanf(tanf(x) * m);
    else if (x > half_pi && std::fabs(x - half_pi) > 0x1p-23f) th = pi - atanf(tanf(pi - x) * m);
    const float h = th * -0.5f, sn = sinf(h), cs = cosf(h);
    const float qx = axis[0] * sn, qy = axis[1] * sn, qz = axis[2] * sn;
    const float X2 = qx + qx, Y2 = qy + qy, W2 = cs + cs;
    const float xy = X2 * qy, xz = qz * X2, yz = Y2 * qz, zw = qz * W2, xw = qx * W2, yw = qy * W2;
    const float nx = -(qx * X2), nz = (qz * qz) * -2.0f, oy = std::fma(-Y2, qy, 1.0f);
    const float m00 = oy + nz, m01 = xy - zw, m02 = xz + yw;
    const float m10 = zw + xy, m11 = (nx + 1.0f) + nz, m12 = yz - xw;
    const float m20 = xz - yw, m21 = yz + xw, m22 = oy + nx;
    float v[3] = {std::fma(base[2], m02, std::fma(m00, base[0], base[1] * m01)),
                  std::fma(base[2], m12, std::fma(m11, base[1], m10 * base[0])),
                  std::fma(base[2], m22, std::fma(base[1], m21, m20 * base[0]))};
    // (6. the main light, f_803ccfd0: the clamp to MainLightMinElevation, then -normalize)
    const float ymin = sinf(emin);
    if (v[1] < ymin) v[1] = ymin;
    const float l = sqrtf(std::fma(v[2], v[2], std::fma(v[1], v[1], v[0] * v[0])));
    if (std::isinf(l)) {
        std::fprintf(stderr, "zoo: %s: an infinite sun vector (g_83e60ccc's rescale is not read)\n", w.name.c_str());
        std::exit(1);
    }
    if (l <= 9.09494702e-13f) {   // (g_83e604ac)
        out[0] = out[1] = out[2] = 0;
        return;
    }
    const float inv = 1.0f / l;
    for (int i = 0; i < 3; i++) out[i] = -(inv * v[i]);
}
}  // namespace

void main_light_travel(const Palette& w, int64_t clock, float out[3], std::vector<std::string>* missing) {
    if (w.flag("IsSolarMotion", false, nullptr)) return solar_travel(w, clock, out);
    // (the fixed light: scene_env_wm_input_build 0x803eb4d4..0x803eb53c builds (sin A cos E, sin E, cos A cos E), A and
    // E the fields x g_83e6038c; scene_env_wm_update 0x803ce888..0x803ce980 stores its negation at wm+0xb38 as it is:
    // no MainLightMinElevation clamp (that is the solar path's, f_803ccfd0) and no normalisation)
    const float k = 0.01745329424738884f;   // (g_83e6038c = 0x3c8efa36)
    const float A = (float)w.number("MainLightAzimuth", 0, missing) * k, E = (float)w.number("MainLightElevation", 90, missing) * k;
    const float cE = cosf(E), sE = sinf(E), sA = sinf(A), cA = cosf(A);
    out[0] = -(sA * cE), out[1] = -sE, out[2] = -(cA * cE);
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
    // (scene_white_balance_update f_80355d20 (from f_831f25a0 at 0x831f2a94), its constants: the daylight locus x_D in 1/T' (T' = T x 1.4388/1.438), the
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
    // (the sun's colour (env m2[0], f_803da7d0 at 0x803de514's colour temperature path): the locus point at Y = 1, to linear sRGB with the XYZ -> sRGB matrix that reproduces the bytes
    // (Lindbloom's D65 one; the white balance's own differs in the 4th digit))
    double u, v, x, y;
    planck_uv(T, u, v);
    uv_to_xy(u, v, x, y);
    const double X = x / y, Z = (1 - x - y) / y;
    static const double m[9] = {3.2404542, -1.5371385, -0.4985314, -0.9692660, 1.8760108, 0.0415560, 0.0556434, -0.2040259, 1.0572252};
    for (int r = 0; r < 3; r++) rgb[r] = m[3 * r] * X + m[3 * r + 1] + m[3 * r + 2] * Z;
}

void volume_fog_set_pack(const VolumeFogSet& q, uint8_t out[0x70]) {
    // (f_803b1a20, by its stores: the flags word, then the six rows; the w words written 0)
    const uint8_t* f = q.flag;
    uint32_t bits = (uint32_t)f[0] | (uint32_t)f[1] << 1 | (uint32_t)f[2] << 2 | (uint32_t)f[3] << 3;
    bits = (bits & 0xf) | ((f[4] & 1) ? 0x10u : 0u);
    bits = (f[5] ? bits | 0x20u : bits) | (uint32_t)f[6] << 6;
    float o[28] = {};
    std::memcpy(o, &bits, 4);
    const float an = q.q(0x30);
    o[4] = an < -0.99f ? -0.99f : (an <= 0.99f ? an : 0.99f);
    o[5] = ::powf(10.0f, -q.q(0x34));
    o[6] = q.q(0x4c), o[7] = q.q(0x50);
    const float ke = ::powf(10.0f, -q.q(0x8));
    o[8] = q.q(0xc) * ke, o[9] = q.q(0x10) * ke, o[10] = q.q(0x14) * ke;
    const float km = ::powf(10.0f, -q.q(0x1c));
    o[12] = q.q(0x20) * km, o[13] = q.q(0x24) * km, o[14] = q.q(0x28) * km;
    const float ka = ::powf(10.0f, -q.q(0x38));
    for (int k = 0; k < 3; k++) {   // (c >= 0: 1 - min(c, 1); else 1)
        const float c = q.q(0x3c + 4 * k);
        o[16 + k] = (0.0f <= c ? 1.0f - (c <= 1.0f ? c : 1.0f) : 1.0f) * ka;
    }
    o[20] = q.q(0x58), o[21] = q.q(0x5c), o[22] = q.q(0x60), o[23] = q.q(0x54);
    o[24] = q.q(0x64), o[25] = q.q(0x68), o[26] = q.q(0x6c), o[27] = q.q(0x70);
    std::memcpy(out, o, 0x70);
}

void volume_fog_record_pack(const VolumeFogRecord& p, uint8_t out[0x1a0]) {
    const uint32_t head[4] = {(uint32_t)p.noise_on | (uint32_t)p.own_noise << 1 | (uint32_t)p.blend_mix << 2, p.shape, 0, 0};
    std::memcpy(out, head, 16);
    std::memcpy(out + 0x10, p.m, 48), std::memcpy(out + 0x40, p.inv, 48);
    const float w[4] = {::powf(p.volume, 0.333333343f), p.gradient, p.wind_scale, p.light_scale};   // (g_83e60564 = 1/3)
    std::memcpy(out + 0x70, w, 16);
    if (p.noise_on & 1 || p.own_noise & 1) {   // (P74..: rows (n1 scale, n1 strength), (n1 velocity, n1 cutoff), (n2 ...))
        const float* n = p.noise;
        const float r[16] = {n[0], n[1], n[2], n[6], n[3], n[4], n[5], n[7], n[8], n[9], n[10], n[14], n[11], n[12], n[13], n[15]};
        std::memcpy(out + 0x80, r, 64);
    }
    volume_fog_set_pack(p.set[0], out + 0xc0);
    volume_fog_set_pack(p.set[1], out + 0x130);
}

bool mtx34_inverse(const float m[12], float o[12]) {
    // (f_8035d5a0 0x8035d5a0, its fused multiply-adds as written: fnmsub d = n m - a, fmadd d = a + n m, fnmadd -(a + n m))
    const float s20 = std::fma(m[10], m[5], -(m[6] * m[9]));
    const float s19 = std::fma(m[8], m[6], -(m[4] * m[10]));
    const float s18 = std::fma(m[4], m[9], -(m[8] * m[5]));
    float det = s20 * m[0];
    det = std::fma(s19, m[1], det);
    det = std::fma(s18, m[2], det);
    if (det == 0.0f) return false;
    const float r = 1.0f / det;
    const float a22 = std::fma(m[2], m[9], -(m[1] * m[10]));
    const float a23 = std::fma(m[1], m[6], -(m[2] * m[5]));
    const float a3 = std::fma(m[10], m[0], -(m[2] * m[8]));
    const float a1 = std::fma(m[8], m[1], -(m[9] * m[0]));
    const float a4 = std::fma(m[2], m[4], -(m[6] * m[0]));
    const float a2 = std::fma(m[5], m[0], -(m[4] * m[1]));
    o[0] = r * s20, o[4] = r * s19, o[8] = r * s18;
    o[1] = r * a22, o[5] = r * a3, o[9] = r * a1;
    o[2] = r * a23, o[6] = r * a4, o[10] = r * a2;
    o[3] = -std::fma(m[11], o[2], std::fma(m[7], o[1], m[3] * o[0]));
    o[7] = -std::fma(m[11], o[6], std::fma(m[7], o[5], m[3] * o[4]));
    o[11] = -std::fma(m[11], o[10], std::fma(m[7], o[9], m[3] * o[8]));
    return true;
}

namespace {
/// f_803da300: a palette layer set (VolumeFogParams1 / 2) over the class defaults (ctor f_80b43a60, palette.h)
void palette_fog_set(const Palette& p, int i, VolumeFogSet& q, std::vector<std::string>* miss) {
    const std::string F = "VolumeFogParams" + std::to_string(i + 1) + ".";
    auto num = [&](const char* k, float d) { return (float)p.number(F + k, d, miss); };
    auto col = [&](const char* k, uint32_t at, const float d[4]) {
        float c[4];
        if (!p.color4(F + k, c, miss)) std::memcpy(c, d, 16);
        for (int j = 0; j < 4; j++) q.q(at + 4 * j) = c[j];
    };
    static const float kOne[4] = {1, 1, 1, 1}, kAbs[4] = {0, 0, 0, 1};
    q.flag[2] = p.flag(F + "EnableProjectionShadow", true, miss);
    q.flag[4] = 1;
    q.flag[5] = p.flag(F + "UseHeightMap", false, miss);
    q.flag[6] = p.flag("VolumeFogParams1.CutoffAtHeightMapMin", false, miss);   // (index 0 for both sets: mov w2, wzr 0x803da3c8)
    q.q(0x4c) = num("EHFFalloff", 0.5f), q.q(0x50) = num("EHFYOffset", 100);
    q.q(0x54) = num("NoiseStrength", 0);
    q.q(0x58) = num("NearDensity", 1), q.q(0x5c) = num("NearFadeStart", 3), q.q(0x60) = num("NearFadeEnd", 4);
    q.q(0x64) = num("FarDensity", 1), q.q(0x68) = num("FarFadeStart", 30), q.q(0x6c) = num("FarFadeEnd", 100);
    q.q(0x70) = 1;   // (value 0x7b: the getter's default)
    q.q(0x1c) = num("MieDensity", 7), col("MieColor", 0x20, kOne);
    q.q(0x30) = num("MieAnisotropy", 0.4f), q.q(0x34) = num("RayleighDensity", 7);
    q.q(0x38) = num("AbsorptionDensity", 7), col("AbsorptionColor", 0x3c, kAbs);
    q.q(0x8) = num("EmissionDensity", 7), col("EmissionColor", 0xc, kOne);
}
}  // namespace

namespace {
// (the WorldParam's part (scene_env_wm_apply's fog words and the global record's noise) into s)
void volume_fog_world(const Palette& w, VolumeFogScene& s) {
    std::vector<std::string>* miss = &s.missing;
    auto num = [&](const Palette& from, const std::string& k, double dflt) { return (float)from.number(k, dflt, miss); };
    // (scene_env_wm_apply: fog +0x1258 start, +0x125c end, +0x1268 / +0x126c the constant z power; the WorldParam defaults
    // not read from its ctor (STOPGAP(worldparam-defaults)): no sample's chain lacks End but the Deku Tree's (200 there, C by its capture))
    s.start = num(w, "VolumeFogStartDistance", 1), s.end = num(w, "VolumeFogEndDistance", 200);
    s.constant_zpow = w.flag("VolumeFogEnableConstantZPow", false, miss), s.zpow = num(w, "VolumeFogConstantZPow", 1);
    static const char* const kXyz[3] = {"X", "Y", "Z"};
    // (at most 1: the volumes are made at full size, and the programs bound their writes by the scaled size)
    for (int k = 0; k < 3; k++) s.res_scale[k] = std::clamp(num(w, std::string("VolumeFogResScaleConsole.") + kXyz[k], 1), 0.0f, 1.0f);
    // (the global record P (scene_env_wm_apply 0x803db428..0x803db8f8): identity boxes, volume 0, shape 0, gradient 0,
    // light scale 1; +0x70 VolumeFogEnableNoise (+0x171); the noise words from the WorldParam's VolumeFogNoiseParams, a field
    // at a time up the $parent chain, over the class defaults (ctor f_80de7c30: scales 1, Noise1Strength 1, cutoffs 0.5,
    // velocities 0, Noise2Strength 0, WindScale 0))
    VolumeFogRecord& g = s.global;
    g.noise_on = w.flag("VolumeFogEnableNoise", false, miss);
    const std::string N = "VolumeFogNoiseParams.";
    for (int k = 0; k < 3; k++) {
        g.noise[k] = num(w, N + "Noise1Scale." + kXyz[k], 1), g.noise[3 + k] = num(w, N + "Noise1Velocity." + kXyz[k], 0);
        g.noise[8 + k] = num(w, N + "Noise2Scale." + kXyz[k], 1), g.noise[11 + k] = num(w, N + "Noise2Velocity." + kXyz[k], 0);
    }
    g.noise[6] = num(w, N + "Noise1Strength", 1), g.noise[7] = num(w, N + "Noise1Cutoff", 0.5);
    g.noise[14] = num(w, N + "Noise2Strength", 0), g.noise[15] = num(w, N + "Noise2Cutoff", 0.5);
    g.wind_scale = num(w, N + "WindScale", 0);
}
}  // namespace

VolumeFogScene volume_fog_scene(const Palette& p, const Palette& w) {
    VolumeFogScene s;
    std::vector<std::string>* miss = &s.missing;
    auto num = [&](const Palette& from, const std::string& k, double dflt) { return (float)from.number(k, dflt, miss); };
    s.enabled = p.flag("VolumeFogIsEnabled", false, miss);
    volume_fog_world(w, s);
    s.main_light_scale = num(p, "VolumeFogMainLightScale", 1);
    s.light_params[0] = num(p, "VolumeFogProbeBakeLightScale", 1), s.light_params[1] = num(p, "VolumeFogProbeSkyLightScale", 0);
    s.light_params[2] = num(p, "VolumeFogProbeBounceLightScale", 0), s.light_params[3] = num(p, "VolumeFogDynamicLightScale", 1);
    // (the two sets: the stack defaults with Q0 = palette flag 0x18 / 0x19 (VolumeFogEnableFog1 / 2), f_803da300 filling
    // the rest only when set. The getter takes the nearest palette of the chain that has the VolumeFogParams dictionary,
    // whole; the zoo merges per key: the same for every sample palette (no parent has the dictionaries). The override
    // tables (wm_apply a4+0x448 / +0x578) are taken as inactive (I))
    for (int i = 0; i < 2; i++) {
        VolumeFogSet& q = s.global.set[i];
        q.flag[0] = p.flag("VolumeFogEnableFog" + std::to_string(i + 1), false, miss);
        if (q.flag[0]) palette_fog_set(p, i, q, miss);
    }
    // (VolumeFogDisableScatterFog: flag getter f_803e7840 index 0x11 (+0x249); with VolumeFogIsEnabled it sets the volume fog
    // object's byte +0x1275, which clears env 0x668 (scene_env_wm_apply 0x803db1d0, scene_env_procedural_update 0x804987b4))
    s.scatter_fog = !p.flag("VolumeFogDisableScatterFog", false, miss);
    return s;
}

VolumeFogScene volume_fog_scene(const VolumeFogPalette& p, const Palette& w) {
    VolumeFogScene s;
    s.enabled = p.enabled;
    volume_fog_world(w, s);
    s.main_light_scale = p.main_light_scale;
    std::copy(p.light_params, p.light_params + 4, s.light_params);
    for (int i = 0; i < 2; i++) {
        s.global.set[i] = p.set[i];
        s.global.set[i].flag[0] = p.fog_on[i];
    }
    s.scatter_fog = !p.disable_scatter;
    return s;
}

void volume_fog_areas_sort(std::vector<VolumeFogRecord>& areas) {
    auto key = [](const VolumeFogRecord& a, const VolumeFogRecord& b) {   // (> 0: b before a)
        if (a.volume != b.volume) return b.volume - a.volume;
        if (a.m[3] != b.m[3]) return b.m[3] - a.m[3];
        if (a.m[7] != b.m[7]) return b.m[7] - a.m[7];
        return b.m[11] - a.m[11];
    };
    std::stable_sort(areas.begin(), areas.end(), [&](const VolumeFogRecord& a, const VolumeFogRecord& b) { return key(a, b) < 0; });
    if (areas.size() > 32) areas.resize(32);
}

bool volume_fog_area(const Romfs& romfs, const std::string& params, const float t[3], const float r[3], const float sc[3], VolumeFogRecord& P,
                     std::string& why) {
    P = VolumeFogRecord();
    P.name = params;
    Palette a;
    // ("Default", the blackboard's FogParams default, is only in Pack/Actor/VolumeFogArea.pack: an empty dictionary)
    const bool ok = params == "Default" || load_chain(params, [&](const std::string& cur, std::vector<uint8_t>& out, std::string& err) {
        const std::string rel = "System/GameGraphics/VolumeFogAreaParam/" + cur + ".game__gfx__VolumeFogAreaParam.bgyml";
        if (romfs.read(rel, out, &err)) return true;
        return err = rel + ": " + err, false;
    }, a.chain, a.fields, why);
    if (!ok) return false;
    // (the box: the actor's rotation x the scale per column, its translation (f_80df8100 0x80df82d0..0x80df8350: [actor
    // matrix] x scale, read from the actor's +0x1f0 object +0x31c.. / +0x34c..). The actor matrix's maker is not read (I):
    // R = Rz (Ry Rx) of the banc's Rotate, float sines and products ((a0 b0 + a1 b1) + a2 b2) reproduces the Kokiri and Deku
    // Tree boxes bit for bit and HF's but 7 of 171 words (1 ulp); srt_matrix's double form (map.cpp) leaves signed zeros there)
    {
        const float sx = std::sin(r[0]), cx = std::cos(r[0]), sy = std::sin(r[1]), cy = std::cos(r[1]), sz = std::sin(r[2]), cz = std::cos(r[2]);
        const float Rx[9] = {1, 0, 0, 0, cx, -sx, 0, sx, cx}, Ry[9] = {cy, 0, sy, 0, 1, 0, -sy, 0, cy}, Rz[9] = {cz, -sz, 0, sz, cz, 0, 0, 0, 1};
        auto mul = [](const float* A, const float* B, float* C) {
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++) C[3 * i + j] = A[3 * i] * B[j] + A[3 * i + 1] * B[3 + j] + A[3 * i + 2] * B[6 + j];
        };
        float T[9], R[9];
        mul(Ry, Rx, T), mul(Rz, T, R);
        for (int row = 0; row < 3; row++) {
            for (int c = 0; c < 3; c++) P.m[4 * row + c] = sc[c] * R[3 * row + c];
            P.m[4 * row + 3] = t[row];
        }
    }
    if (!mtx34_inverse(P.m, P.inv)) return why = params + ": a singular box", false;
    P.volume = sc[1] * sc[0] * sc[2];   // (fmul s0, s9, s8; fmul s0, s0, s10: sy sx, then sz)
    auto num = [&](const std::string& k, float d) { return (float)a.number(k, d, nullptr); };
    auto flag = [&](const std::string& k, bool d) { return a.flag(k, d, nullptr); };
    // (the area param (ctor f_80e31310): ShapeType an enum by its hash table 0x83f28350 (0x803b1009, 0xe5e9b0db, 0xf7cd962c),
    // clamped to 0..2; ShapeGradientWidth 0, MainLightScale 1, EnableFog1 true, EnableFog2 / IsBlendTypeMix /
    // OverwriteNoiseParam false)
    const uint32_t kShape[3] = {0x803b1009u, 0xe5e9b0dbu, 0xf7cd962cu};
    const uint32_t st = (uint32_t)a.number("ShapeType", 0x803b1009u, nullptr);
    P.shape = 0;
    for (uint32_t k = 0; k < 3; k++)
        if (st == kShape[k]) P.shape = k;
    P.gradient = num("ShapeGradientWidth", 0), P.light_scale = num("MainLightScale", 1);
    P.blend_mix = flag("IsBlendTypeMix", false), P.own_noise = flag("OverwriteNoiseParam", false);
    P.wind_scale = 1;   // (P+0xb4: 1 (0x80df822c) unless the area's own noise replaces it)
    if (P.own_noise) {   // (f_80df8100 0x80df878c..: the area's NoiseParams, the noise class defaults under them)
        static const char* const kXyz[3] = {"X", "Y", "Z"};
        const std::string N = "NoiseParams.";
        for (int k = 0; k < 3; k++) {
            P.noise[k] = num(N + "Noise1Scale." + kXyz[k], 1), P.noise[3 + k] = num(N + "Noise1Velocity." + kXyz[k], 0);
            P.noise[8 + k] = num(N + "Noise2Scale." + kXyz[k], 1), P.noise[11 + k] = num(N + "Noise2Velocity." + kXyz[k], 0);
        }
        P.noise[6] = num(N + "Noise1Strength", 1), P.noise[7] = num(N + "Noise1Cutoff", 0.5f);
        P.noise[14] = num(N + "Noise2Strength", 0), P.noise[15] = num(N + "Noise2Cutoff", 0.5f);
        P.wind_scale = num(N + "WindScale", 0);
    }
    // (the sets: Q0 = EnableFog1 / EnableFog2, then f_80df8aa0 from Fog1Params / Fog2Params when on, over the common
    // param's defaults (ctor f_80db8770): rates rgba (absorption 0, emission (1, 1, 1, 0), Mie (1, 1, 1, 0)), a rate's
    // density 7 - 8 x its A, Rayleigh 7 - 8 x RayleighScatterRate (0), anisotropy 0.4, near (1, 3, 4), far (1, 30, 100),
    // NoiseStrength 0, the height fog off (falloff 0.5, Y offset 0))
    for (int i = 0; i < 2; i++) {
        VolumeFogSet& q = P.set[i];
        q.flag[0] = flag(i == 0 ? "EnableFog1" : "EnableFog2", i == 0);
        if (!q.flag[0]) continue;
        const std::string F = i == 0 ? "Fog1Params." : "Fog2Params.";
        auto rate = [&](const char* k, const float d[4], float out[4]) {
            if (!a.color4(F + k, out, nullptr)) std::memcpy(out, d, 16);
        };
        static const float kZero[4] = {0, 0, 0, 0}, kWhite0[4] = {1, 1, 1, 0};
        const bool ehd = flag(F + "EnableHeightDecreasingDensity", false);
        q.flag[4] = ehd;
        if (ehd) {   // (Q5 UseHeightMap, Q4c HeightFalloff, Q50 = UseHeightMap ? HeightYOffset : the actor's Y (+0x4c) + it)
            const bool hm = flag(F + "UseHeightMap", false);
            q.flag[5] = hm;
            q.q(0x4c) = num(F + "HeightFalloff", 0.5f);
            const float yo = num(F + "HeightYOffset", 0);
            q.q(0x50) = hm ? yo : P.m[7] + yo;
        }
        q.q(0x54) = num(F + "NoiseStrength", 0);
        q.q(0x58) = num(F + "NearDensity", 1), q.q(0x5c) = num(F + "NearFadeStart", 3), q.q(0x60) = num(F + "NearFadeEnd", 4);
        q.q(0x64) = num(F + "FarDensity", 1), q.q(0x68) = num(F + "FarFadeStart", 30), q.q(0x6c) = num(F + "FarFadeEnd", 100);
        float c[4];
        rate("MieScatterRate", kWhite0, c);
        q.q(0x1c) = std::fma(c[3], -8.0f, 7.0f);
        for (int k = 0; k < 4; k++) q.q(0x20 + 4 * k) = c[k];
        q.q(0x30) = num(F + "MieScatterAnisotropy", 0.4f);
        q.q(0x34) = std::fma(num(F + "RayleighScatterRate", 0), -8.0f, 7.0f);
        rate("AbsorptionRate", kZero, c);
        q.q(0x38) = std::fma(c[3], -8.0f, 7.0f);
        for (int k = 0; k < 4; k++) q.q(0x3c + 4 * k) = c[k];
        rate("EmissionRate", kWhite0, c);
        q.q(0x8) = std::fma(c[3], -8.0f, 7.0f);
        for (int k = 0; k < 4; k++) q.q(0xc + 4 * k) = c[k];
    }
    return true;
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
    s.ev_adapted = s.ev;   // (STOPGAP(ev-adapted): EV' = EV (scene_env_value_adjusted f_803d94b0 index 0xd): exact without adaptation; else the settled value needs the GPU's light sum)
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
    {   // (the colours' alpha x the same scale: env 0x49c / 0x4ac, palette colour 0x72 / 0x73 rgba x s)
        float t4[4] = {}, b4[4] = {};
        p.color4("HemiLightColorTop", t4, nullptr), p.color4("HemiLightColorBottom", b4, nullptr);
        s.hemi_alpha[0] = t4[3] * hemi, s.hemi_alpha[1] = b4[3] * hemi;
    }
    s.bloom_threshold = (float)p.number("BloomThreshold", 0, miss);
    s.bloom_intensity = (float)p.number("BloomIntensity", 0, miss);
    s.bloom_clamp = (float)p.number("BloomClampedLuminance", 10, miss);
    // (the ambient probe's values; defaults (STOPGAP(palette-defaults)): the captures' words where a palette lacks them (InsideTheDekuTree: env
    // 0x220 = 0x224 = 1, light block +0x10 = 1))
    s.bounce_directional = (float)p.number("DirectionalLightBounceScale", 1, miss);
    s.bounce_sky = (float)p.number("SkyLightBounceScale", 1, miss);
    p.color4("CubeMapAmbientColor", s.cube_ambient, miss);
    s.sky_adhoc = (float)p.number("SkyLightAdhocScale", 1, miss);
    s.af_grd = (float)p.number("AfParam_attenuationForGrd", 1, miss);
    s.af_sky = (float)p.number("AfParam_attenuationForSky", 1, miss);
    p.color4("FogColor", s.fog_color, miss);
    // (STOPGAP(palette-defaults): 0 where the chain lacks them, the HF capture's words)
    s.rain_exposure = (float)p.number("RainExposureRate", 0, miss);
    s.humidity_wet = (float)p.number("HumidityWetRatio", 0, miss);
    // (absent: the light object's own Intensity, not a default; so not listed as missing)
    s.caustics_intensity = (float)p.number("CausticsIntensity", 0, miss);
    s.caustics_refl_intensity = (float)p.number("CausticsReflectionIntensity", 0, miss);
    s.chara_light = (float)p.number("CharaLightIntensity", NAN);
    s.sub_chara_light = (float)p.number("SubCharaLightIntensity", NAN);
    s.field_obj_light = (float)p.number("FieldObjCharaLightIntensity", NAN);
    s.add_spec_light = (float)p.number("AddSpecLightIntensity", NAN);
    return s;
}

}  // namespace hr
