// The agl sky object's files (sky.h).
#include "sky.h"

#include <cstring>

#include "byml.h"

namespace hr {

namespace {

uint32_t crc32(const char* s) {
    uint32_t c = 0xffffffffu;
    for (; *s; s++) {
        c ^= (uint8_t)*s;
        for (int k = 0; k < 8; k++) c = c & 1 ? (c >> 1) ^ 0xedb88320u : c >> 1;
    }
    return ~c;
}

bool bgyml(const Romfs& romfs, const std::string& rel, BymlNode& root, std::string& why) {
    std::vector<uint8_t> raw;
    if (!romfs.read(rel, raw, &why)) return why = rel + ": " + why, false;
    if (!byml_read(raw, root) || root.type != 0xC1) return why = rel + ": not a BYML dictionary", false;
    return true;
}

/// A "Work/<path>.gyml" reference as its romfs file "<path>.bgyml"; empty: not one
std::string work_path(const std::string& w) {
    const std::string pre = "Work/", ext = ".gyml";
    if (w.compare(0, pre.size(), pre) != 0 || w.size() < pre.size() + ext.size() || w.compare(w.size() - ext.size(), ext.size(), ext) != 0) return {};
    return w.substr(pre.size(), w.size() - pre.size() - ext.size()) + ".bgyml";
}

/// A string member of a gyml, its own or its $parent chain's; empty: none
std::string chain_str(const Romfs& romfs, std::string rel, const std::string& key, std::string& why) {
    for (int depth = 0; depth < 8 && !rel.empty(); depth++) {
        BymlNode n;
        if (!bgyml(romfs, rel, n, why)) return {};
        if (const BymlNode* v = n.get(key); v && v->type == 0xA0) return v->str;
        const BymlNode* parent = n.get("$parent");
        rel = parent && parent->type == 0xA0 ? work_path(parent->str) : std::string();
    }
    why = "no " + key;
    return {};
}

}  // namespace

bool load_sky_param(const Romfs& romfs, const std::string& envset, SkyParam& out, std::string& why) {
    // (f_80a705e0 +0x2738: the env set binds its EnvSetParam's "Sky" path (f_80a75350) to the binding at entry +0x388, whose
    // apply (f_80f04250, the agl__SkyParam adapter's slot) copies every field into the sky's parameter list by name hash)
    const std::string es_rel = "gsys/EnvSetParam/" + envset + ".gsys__EnvSetParam.bgyml";
    const std::string sky = chain_str(romfs, es_rel, "Sky", why);
    if (sky.empty()) return why = es_rel + ": " + why, false;
    const std::string path = work_path(sky);
    if (path.empty()) return why = es_rel + ": Sky " + sky + " is not a Work/...gyml path", false;
    BymlNode p;
    if (!bgyml(romfs, path, p, why)) return false;
    out = SkyParam{};
    out.envset = es_rel, out.file = path;
    std::string nwhy;
    out.name = chain_str(romfs, es_rel, "Name", nwhy);
    std::string missing;
    const auto num = [&](const char* key, float& v) {
        const BymlNode* n = p.get(key);
        if (!n || n->type < 0xD0) missing += std::string(missing.empty() ? "" : ", ") + key;
        else v = (float)n->num;
    };
    const auto vec = [&](const char* key, const char* const* comp, int count, float* v) {
        const BymlNode* n = p.get(key);
        if (!n || n->type != 0xC1) return void(missing += std::string(missing.empty() ? "" : ", ") + key);
        for (int k = 0; k < count; k++) {
            const BymlNode* c = n->get(comp[k]);
            if (!c || c->type < 0xD0) missing += std::string(missing.empty() ? "" : ", ") + key + "." + comp[k];
            else v[k] = (float)c->num;
        }
    };
    static const char* const kXyz[3] = {"X", "Y", "Z"};
    static const char* const kRgba[4] = {"R", "G", "B", "A"};
    float ver = 0, flg = 0;
    num("Version", ver), num("Flg", flg);
    out.version = (int)ver, out.flg = (int)flg;
    num("StaticRayleighBaseHeight", out.static_rayleigh_base_height);
    vec("StaticRayleighScatteringCoeff", kXyz, 3, out.static_rayleigh_scattering_coeff);
    num("StaticMieBaseHeight", out.static_mie_base_height);
    num("StaticMieScatteringCoeff", out.static_mie_scattering_coeff);
    num("StaticMieSymmetricalProp", out.static_mie_symmetrical_prop);
    num("DynamicRayleighAmplifier", out.dynamic_rayleigh_amplifier);
    num("DynamicMieSymmetricalProp", out.dynamic_mie_symmetrical_prop);
    num("DynamicMieAmplifier", out.dynamic_mie_amplifier);
    vec("DynamicColor", kRgba, 4, out.dynamic_color);
    num("DynamicColorIntensity", out.dynamic_color_intensity);
    // (absent in NoSky: the reflected struct's default, not read here; the main sky's file has it)
    if (const BymlNode* n = p.get("DynamicModifySunColor")) out.dynamic_modify_sun_color = n->num != 0;
    num("ScatterFogNear", out.scatter_fog_near), num("ScatterFogFar", out.scatter_fog_far), num("ScatterFogDensity", out.scatter_fog_density);
    num("ScatterFogAtten", out.scatter_fog_atten), num("ScatterFogHorz", out.scatter_fog_horz);
    num("AdhocFogNear", out.adhoc_fog_near), num("AdhocFogFar", out.adhoc_fog_far), num("AdhocFogAttenGrd", out.adhoc_fog_atten_grd);
    num("AdhocFogAttenSky", out.adhoc_fog_atten_sky), num("AdhocFogAttenMinscaleSky", out.adhoc_fog_atten_minscale_sky);
    vec("AdhocFogColor", kRgba, 4, out.adhoc_fog_color);
    num("RenderSunIntensity", out.render_sun_intensity), num("RenderSunSize", out.render_sun_size), num("RenderSunLerp", out.render_sun_lerp);
    vec("GroundColor", kRgba, 4, out.ground_color);
    num("RadiusGround", out.radius_ground), num("RadiusAtmosphere", out.radius_atmosphere), num("AltitudeOffset", out.altitude_offset);
    num("PostfxViewDirYOffset", out.postfx_view_dir_y_offset), num("PostfxZenithAngleScale", out.postfx_zenith_angle_scale);
    num("RayleighBaseHeight", out.rayleigh_base_height), num("MieBaseHeight", out.mie_base_height);
    num("MieScatteringCoeff", out.mie_scattering_coeff), num("MieSymmetricalProp", out.mie_symmetrical_prop);
    num("RayleighAmplifierRendering", out.rayleigh_amplifier_rendering), num("MieSymmetricalPropRendering", out.mie_symmetrical_prop_rendering);
    num("MieAmplifierRendering", out.mie_amplifier_rendering);
    vec("SunColor", kRgba, 4, out.sun_color);
    if (!missing.empty()) return why = path + ": no " + missing, false;
    return true;
}

namespace {

// (an AAMP v2 parameter archive: header 0x30 bytes, the type name, then the root list; lists {u32 name crc, u16 lists / 4,
// u16 list count, u16 objects / 4, u16 object count}, objects {u32 crc, u16 params / 4, u16 count}, params {u32 crc,
// u32 data / 4 (24 bits) | type << 24}, each offset from its own record)
struct Aamp {
    const std::vector<uint8_t>& b;
    template <class T> bool at(size_t o, T& v) const {
        if (o + sizeof(T) > b.size()) return false;
        std::memcpy(&v, b.data() + o, sizeof(T));
        return true;
    }
    /// A string parameter of the object at o by name crc; empty: none
    std::string str(size_t obj, uint32_t crc) const {
        uint32_t ocrc;
        uint16_t po, pc;
        if (!at(obj, ocrc) || !at(obj + 4, po) || !at(obj + 6, pc)) return {};
        for (uint32_t i = 0; i < pc; i++) {
            const size_t q = obj + 4ull * po + 8ull * i;
            uint32_t pcrc, w;
            if (!at(q, pcrc) || !at(q + 4, w)) return {};
            const uint32_t t = w >> 24;
            if (pcrc != crc || (t != 7 && t != 8 && t != 15 && t != 19)) continue;
            const size_t d = q + 4ull * (w & 0xffffff);
            if (d >= b.size()) return {};
            const void* z = std::memchr(b.data() + d, 0, b.size() - d);
            return z ? std::string((const char*)b.data() + d, (const char*)z) : std::string();
        }
        return {};
    }
    /// Every list's objects and child lists, depth first: f(list offset, its objects, its child lists)
    template <class F> void walk(size_t list, int depth, F&& f) const {
        uint32_t crc;
        uint16_t lo, lc, oo, oc;
        if (depth > 8 || !at(list, crc) || !at(list + 4, lo) || !at(list + 6, lc) || !at(list + 8, oo) || !at(list + 10, oc)) return;
        f(list, list + 4ull * oo, (uint32_t)oc, list + 4ull * lo, (uint32_t)lc);
        for (uint32_t i = 0; i < lc; i++) walk(list + 4ull * lo + 12ull * i, depth + 1, f);
    }
};

// (the Tegra X1 block-linear layout the NVN driver picks when no packaged layout is given, runtime/nvn_layout.c: the
// block height from the height x 1.5 in GOB rows (2D; a 3D texture keeps one GOB and takes the block depth from depth x
// 1.5), then shrunk while half of it covers the level. The sky's textures are made without one (sky_lut_set_setup ->
// f_8093b0d0 -> f_8093b340 / f_809e9140: nvnTextureBuilderSet{Width,Height,Depth,Format,Target,Levels,...}, no
// SetPackagedTextureLayout))
unsigned pick_tile(uint32_t gobs) { return gobs >= 16 ? 4 : gobs >= 8 ? 3 : gobs >= 4 ? 2 : gobs >= 2 ? 1 : 0; }
unsigned adj_tile(unsigned shift, uint32_t unit, uint32_t dim) {
    if (!shift) return 0;
    uint32_t x = unit << (shift - 1);
    if (x >= dim) while (--shift) { x >>= 1; if (x < dim) break; }
    return shift;
}

/// One RGBA16F texture's level 0 (w x h x d, d > 1: 3D) made linear from n bytes; false: n is not its storage size
bool deswizzle(const uint8_t* src, size_t n, uint32_t w, uint32_t h, uint32_t d, std::vector<uint16_t>& out) {
    const uint32_t bpb = 8, wb = w * bpb;
    unsigned th = 0, td = 0;
    if (d > 1) td = adj_tile(pick_tile(d + d / 2), 1, d);
    else th = adj_tile(pick_tile((h + h / 2) / 8), 8, h);
    const uint64_t gx = (wb + 63) / 64, by = ((h + 7) / 8 + (1u << th) - 1) >> th, block = 512ull << (th + td);
    const uint64_t size = gx * by * ((d + (1u << td) - 1) >> td) * block;
    if (size != n || (uint64_t)wb * h * d != n) return false;
    out.assign((size_t)w * h * d * 4, 0);
    uint8_t* o = (uint8_t*)out.data();
    for (uint32_t s = 0; s < d; s++) {
        const uint8_t* slice = src + (s >> td) * by * gx * block + (s & ((1u << td) - 1)) * (512ull << th);
        for (uint32_t y = 0; y < h; y++, o += wb) {
            // (a GOB is 64 bytes x 8 rows in 16-byte pieces: x bit 5 -> 256, y bit 2 -> 128, x bit 4 -> 64, y bit 1 -> 32,
            // y bit 0 -> 16)
            const uint8_t* row = slice + (y >> (3 + th)) * gx * block + ((y >> 3) & ((1u << th) - 1)) * 512 + ((y & 7) >> 2) * 128 +
                                 ((y & 3) >> 1) * 32 + (y & 1) * 16;
            for (uint32_t x = 0; x < wb; x += 16) std::memcpy(o + x, row + (x >> 6) * block + ((x & 63) >> 5) * 256 + ((x & 31) >> 4) * 64, 16);
        }
    }
    return true;
}

}  // namespace

bool load_skybin(const Romfs& romfs, const std::string& scene, SkyLuts& out, std::string& why) {
    const std::string rel = "Env/GameScene.Nin_Ounce_NVN2.genvb.zs";
    std::vector<uint8_t> sarc;
    std::vector<SarcEntry> entries;
    if (!romfs.read(rel, sarc, &why)) return why = rel + ": " + why, false;
    if (!sarc_entries(sarc, entries)) return why = rel + ": not a SARC", false;
    const auto member = [&](const std::string& name, std::vector<uint8_t>& v) {
        for (const SarcEntry& e : entries)
            if (e.name == name) return v.assign(sarc.begin() + e.offset, sarc.begin() + e.offset + e.size), true;
        return false;
    };
    std::vector<uint8_t> genv;
    if (!member("gamescene.bgenv", genv) || genv.size() < 0x34 || std::memcmp(genv.data(), "AAMP", 4) != 0)
        return why = rel + ": no gamescene.bgenv", false;
    // (the root list after the header and the type name ("genv"); each scene's list has an object with "name" and a child
    // list whose object names the "file")
    const Aamp a{genv};
    const void* z = std::memchr(genv.data() + 0x30, 0, genv.size() - 0x30);
    if (!z) return why = "gamescene.bgenv: no type name", false;
    const size_t root = ((size_t)((const uint8_t*)z - genv.data()) + 4) & ~(size_t)3;
    const uint32_t kName = crc32("name"), kFile = crc32("file");
    std::string file;
    a.walk(root, 0, [&](size_t, size_t objs, uint32_t oc, size_t lists, uint32_t lc) {
        if (!file.empty()) return;
        bool named = false;
        for (uint32_t i = 0; i < oc && !named; i++) named = a.str(objs + 8ull * i, kName) == scene;
        if (!named) return;
        for (uint32_t i = 0; i < lc && file.empty(); i++) {
            uint16_t oo, n;
            const size_t l = lists + 12ull * i;
            if (!a.at(l + 8, oo) || !a.at(l + 10, n)) continue;
            for (uint32_t j = 0; j < n && file.empty(); j++) file = a.str(l + 4ull * oo + 8ull * j, kFile);
        }
    });
    if (file.empty()) return why = "gamescene.bgenv: no entry named " + scene + " with a file", false;
    if (file.compare(0, 2, "./") == 0) file = file.substr(2);
    std::vector<uint8_t> bin;
    if (!member(file, bin)) return why = rel + ": no member " + file + " (gamescene.bgenv's file for " + scene + ")", false;
    // (sky_lut_scene_load 0x80845d80: the three parts in order, each the storage size of its texture, only when they add
    // up to the file's size; sky_lut_copy memcpys them into +0x238, +0x330, +0x428)
    size_t at = 0, sizes[3];
    for (int k = 0; k < 3; k++) sizes[k] = (size_t)SkyLuts::kW[k] * SkyLuts::kH[k] * SkyLuts::kD[k] * 8;
    if (sizes[0] + sizes[1] + sizes[2] != bin.size()) return why = file + ": " + std::to_string(bin.size()) + " bytes, not the three LUTs' storage", false;
    out.file = file;
    for (int k = 0; k < 3; k++) {
        if (!deswizzle(bin.data() + at, sizes[k], SkyLuts::kW[k], SkyLuts::kH[k], SkyLuts::kD[k], out.part[k]))
            return why = file + ": part " + std::to_string(k) + " is not its texture's block-linear storage", false;
        at += sizes[k];
    }
    return true;
}

}  // namespace hr
