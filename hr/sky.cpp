// The agl sky object's files (sky.h).
#include "sky.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "byml.h"
#include "palette.h"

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
    // (WmGlobalParam's Mie_scatteringCoeff (env_palette_value_get resolves index 0x41 in the game__wm__WmGlobalParam file,
    // following the parent chain while the field's override bit +0x8d7 is clear))
    out.wm_mie_scattering_coeff = 0.0018f;   // (STOPGAP(wm-global-defaults): the struct's default, untraced)
    for (std::string rel = "GameParameter/WmGlobalParam/Default.game__wm__WmGlobalParam.bgyml"; !rel.empty();) {
        BymlNode w;
        if (!bgyml(romfs, rel, w, why)) return false;
        if (const BymlNode* v = w.get("Mie_scatteringCoeff"); v && v->type >= 0xD0) {
            out.wm_mie_scattering_coeff = (float)v->num;
            break;
        }
        const BymlNode* parent = w.get("$parent");
        rel = parent && parent->type == 0xA0 ? work_path(parent->str) : std::string();
    }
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

bool load_shadow_prepass_param(const Romfs& romfs, const std::string& envset, ShadowPrePassParam& out, std::string& why) {
    out = ShadowPrePassParam{};
    const std::string es_rel = "gsys/EnvSetParam/" + envset + ".gsys__EnvSetParam.bgyml";
    std::string nwhy;
    const std::string spp = chain_str(romfs, es_rel, "ShadowPrePass", nwhy);
    if (spp.empty()) return true;   // (no ShadowPrePass in the chain: the constructor's values)
    const std::string path = work_path(spp);
    if (path.empty()) return why = es_rel + ": ShadowPrePass " + spp + " is not a Work/...gyml path", false;
    out.file = path;
    const auto flag = [&](const char* key, bool& v) {
        for (std::string rel = path; !rel.empty();) {
            BymlNode n;
            if (!bgyml(romfs, rel, n, why)) return false;
            if (const BymlNode* f = n.get(key); f && f->type == 0xD0) return v = f->num != 0, true;
            const BymlNode* parent = n.get("$parent");
            rel = parent && parent->type == 0xA0 ? work_path(parent->str) : std::string();
        }
        return true;   // (no file sets it: the constructor's 0)
    };
    return flag("IsUseStaticDepthShadow", out.use_static_depth_shadow) && flag("IsUseDecalAo", out.use_decal_ao) &&
           flag("IsUseDepth2Normal", out.use_depth2_normal) && flag("IsUsePreCombSsao", out.use_pre_comb_ssao);
}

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

void sky_values(const Palette& pal, SkyValues& v, std::vector<std::string>& missing) {
    v = SkyValues{};
    const auto num = [&](const char* k) { return (float)pal.number(k, 0, &missing); };
    const auto col = [&](const char* k, float out[4]) {
        if (!pal.color4(k, out, &missing)) out[0] = out[1] = out[2] = out[3] = 0;
    };
    v.v3c = num("SkyRParam_rayleigh_amplifier"), v.v3d = num("SkyRParam_mie_symmetrical"), v.v3e = num("SkyRParam_mie_amplifier");
    // (colour 0x3b, env_palette_color_get f_803e3ca0: SkySunColor rgb (+0x204) and s3 = SkySunColorIntensity (+0x214,
    // 0x803e4e64); BgDifColor / BgDifIntensity with SkySunColorNoUse)
    float c[4];
    const bool nouse = pal.flag("SkySunColorNoUse", false, &missing);
    col(nouse ? "BgDifColor" : "SkySunColor", c);
    v.sun[0] = c[0], v.sun[1] = c[1], v.sun[2] = c[2], v.sun[3] = num(nouse ? "BgDifIntensity" : "SkySunColorIntensity");
    static const char* const kArb[7] = {"SkyArbitraryColorHour0", "SkyArbitraryColorHour6", "SkyArbitraryColorHour12", "SkyArbitraryColorZenithA",
                                        "SkyArbitraryColorZenithB", "SkyArbitraryColorZenithC", "SkyArbitraryColorZenithD"};
    for (int k = 0; k < 7; k++) col(kArb[k], v.arbitrary[k]);
    // (+0x860 = wm +0xb5c: scene_env_wm_update stores 0 at 0x803ce96c, then the clock's blend (0x803cfc28, f_83445180 over
    // the palette's time window), which the zoo's fixed clock does not run: I)
    v.p860 = 0;
    // (SfParam_far and _density absent from a palette chain (STOPGAP(palette-defaults)): palette.cpp's defaults 15000 / 0.85 (volume_fog_scene; the
    // struct's constructor is not read, I))
    v.sf_near = num("SfParam_near"), v.sf_far = (float)pal.number("SfParam_far", 15000, &missing);
    v.sf_density = (float)pal.number("SfParam_density", 0.85, &missing);
    v.sf_attenuation = num("SfParam_attenuation"), v.sf_horizontal = num("SfParam_horizontal");
    // ([scene+0x9f0] +0x118 / +0x138: values 0x4d / 0x4e (f_80478a60 cases 77 / 78: palette +0x128 FogStart, +0x124 FogEnd),
    // their blend paths 0x803daf..0x803db10c not taken for a still scene: I)
    v.fog_start = num("FogStart"), v.fog_end = num("FogEnd");
    v.af_grd = num("AfParam_attenuationForGrd"), v.af_sky = num("AfParam_attenuationForSky");
    col("FogColor", v.fog);
    v.cube_coef = num("SkyCubeMapCoef");                                        // (value 0xf, palette +0x1ec)
    v.cube_fog_density = (float)pal.number("CubeMapFogDensityScale", 0, &missing);   // (value 0x53 +0xb0)
    // (scene+0xde8: scene_env_value_get(wm+0x60, 0x81) stored at 0x803dbf50; env_palette_value_get case 0x81 = +0x178,
    // SfParam_oppositionscale (block_layouts.json env_palette_fields)). STOPGAP(palette-defaults): 3 when no palette of the chain has
    // the field: the ResEnvPalette constructor's default is not traced (as SfParam_far / _density's above); 3 is what
    // env 0x64c holds in the three captures whose palettes lack it (KokiriForest_Noon, InsideTheDekuTree, SageRoom)
    v.opposition = (float)pal.number("SfParam_oppositionscale", 3, &missing);
}

void sky_frame(const SkyParam& sp, const SkyValues& v, float exp2_neg_ev, const float travel[3], int rendering_mode, SkyFrame& f) {
    f = SkyFrame{};
    std::copy(sp.static_rayleigh_scattering_coeff, sp.static_rayleigh_scattering_coeff + 3, f.rayleigh);
    // (+0x638: sky_static_param_from_wm 0x83470d00 stores max(0, WmGlobalParam Mie_scatteringCoeff) over the file's value)
    f.mie = std::max(0.0f, sp.wm_mie_scattering_coeff);
    // (scene_env_wm_apply: +0x678 = max(0, v3c), +0x698 = clamp(v3d, 0, 1), +0x6b8 = max(0, v3e); the debug overrides at
    // [x20+0x10d8] / [x20+0x10dc] are NaN outside the debug menu)
    f.p678 = std::max(0.0f, v.v3c);
    f.p698 = std::min(std::max(v.v3d, 0.0f), 1.0f);
    f.p6b8 = std::max(0.0f, v.v3e);
    std::copy(travel, travel + 3, f.travel);
    // (+0x6fc = 1, +0x718 = the intensity x wm +0x6bc (2^-EV'))
    f.color[0] = v.sun[0], f.color[1] = v.sun[1], f.color[2] = v.sun[2], f.color[3] = 1;
    f.p718 = v.sun[3] * exp2_neg_ev;
    for (int k = 0; k < 7; k++) std::copy(v.arbitrary[k], v.arbitrary[k] + 4, f.arbitrary[k]);
    f.p860 = v.p860;
    // (values 0x43..0x47; +0x8c0 is 0 when wm +0xcf8 bit 0 is set: that flag's writer is not read, clear here)
    f.p880 = v.sf_near, f.p8a0 = v.sf_far;
    f.p8c0 = std::max(0.0f, v.sf_density);
    f.p8e0 = std::max(0.0f, v.sf_attenuation), f.p900 = std::max(0.0f, v.sf_horizontal);
    f.p920 = v.fog_start, f.p940 = v.fog_end;
    f.p960 = std::max(0.0f, v.af_grd), f.p980 = std::max(0.5f, v.af_sky), f.p9a0 = 0.3f;
    std::copy(v.fog, v.fog + 4, f.fog);
    f.sun_intensity = sp.render_sun_intensity, f.sun_size = sp.render_sun_size, f.sun_lerp = sp.render_sun_lerp;
    // (+0xa48..+0xa54: scene_rendering_mode_apply 0x80ea2840 overwrites the file's ground_color with (0, 0, 0, 1.0 when the
    // rendering mode is 1 or 6, else 0) (0x80ea29c4..0x80ea29cc); the file's value never reaches the draw)
    f.ground[0] = f.ground[1] = f.ground[2] = 0, f.ground[3] = rendering_mode == 1 || rendering_mode == 6 ? 1.0f : 0.0f;
    f.rg = sp.radius_ground, f.rt = sp.radius_atmosphere;
    f.altitude = sp.altitude_offset, f.pad0 = sp.postfx_view_dir_y_offset, f.pad1 = sp.postfx_zenith_angle_scale;
    f.modify_sun_color = sp.dynamic_modify_sun_color;
    f.set478 = 1;
    f.cube_coef = v.cube_coef;
    f.cube_fog_density = std::max(v.cube_fog_density, 0.001f);   // (scene+0xdbc = max(value 0x53, 0.001), 0x803db138)
    f.opposition = v.opposition;
}

void sky_frame(const SkyParam& sp, const Palette& pal, float exp2_neg_ev, const float travel[3], int rendering_mode, SkyFrame& f,
               std::vector<std::string>& missing) {
    SkyValues v;
    sky_values(pal, v, missing);
    sky_frame(sp, v, exp2_neg_ev, travel, rendering_mode, f);
}

float sky_set_b74(const SkyFrame& f, float y) {
    // (0x8049a138..0x8049a17c: a = y + altitude_offset; +0xb70 = Rg + a / 1000; s = 1 - (Rg / +0xb70)^2 (fmsub); clamped
    // to 0..1 (fcsel gt / mi); +0xb74 = -sqrt(s))
    const float a = y + f.altitude;
    const float r = f.rg + a / 1000.0f;
    const float q = f.rg / r;
    float s = std::fma(-q, q, 1.0f);
    s = s > 1.0f ? 1.0f : s;
    s = s < 0.0f ? 0.0f : s;
    return -std::sqrt(s);
}

void sky_fog_words(const SkyFrame* f, float b74, bool clear_alpha, bool clear_scatter, float item[20], float env[20]) {
    const auto bits = [](uint32_t u) {
        float x;
        std::memcpy(&x, &u, 4);
        return x;
    };
    if (f) {
        // (B14: P = the sky's fields; eps = 0x35a00000 for the fmaxnm's (0x80494b04); g_83e61200 = 0x3f7fffec)
        const float eps = bits(0x35a00000u), cap = bits(0x3f7fffecu);
        const float sf = 1.0f / (f->p8a0 - f->p880), af = 1.0f / (f->p940 - f->p920);
        const float atten = std::fmax(f->p8e0 < 0 ? 0.0f : f->p8e0, eps), horz = f->p900 < 0 ? 0.0f : f->p900, dens = f->p8c0 < 0 ? 0.0f : f->p8c0;
        const float grd = std::fmax(f->p960 < 0 ? 0.0f : f->p960, eps), sky = std::fmax(f->p980 < 0.5f ? 0.5f : f->p980, eps);
        const float mins = f->p9a0 < 0 ? 0.0f : f->p9a0;
        // (+0x628: [scene+0xe34] bit 17 clear ? 1 : 0 (0x80494b48..0x80494b60); no writer of the bit exists: 1)
        const float v[20] = {sf,  f->p880 * sf, f->p860, f->opposition, atten, horz, dens, b74, af, f->p920 * af, 1, 1, grd,
                             0,   // (+0x634: B14 does not write it; B230's 0 (the 64-bit store at 0x80495acc) or the item's zero)
                             sky, 1.0f - (mins > cap ? cap : mins), f->fog[0], f->fog[1], f->fog[2], f->fog[3]};
        std::memcpy(item, v, sizeof v);
    } else {
        const float v[20] = {bits(0x3a03126fu), bits(0x3851b718u), 0, 0, 1, 1, 0, 0, 1, 0, 0, 0, 1, 0, 1, 0, 1, 0, 1, 0};
        std::memcpy(item, v, sizeof v);
    }
    // (the copy, 8 bytes a step: env 0x640 <- +0x600, 0x648 <- +0x608, 0x650 <- +0x620, 0x658 <- +0x628, 0x660 <- +0x610,
    // 0x668 <- +0x618, 0x670 <- +0x630, 0x678 <- +0x638, 0x680 <- +0x640, 0x688 <- +0x648)
    static const int from[10] = {0, 2, 8, 10, 4, 6, 12, 14, 16, 18};
    for (int k = 0; k < 10; k++) env[2 * k] = item[from[k]], env[2 * k + 1] = item[from[k] + 1];
    if (clear_alpha) env[19] = 0;
    if (clear_scatter) env[10] = 0;
}

void sky_frame_cube(const SkyFrame& m, float exp2_ev_record, SkyFrame& f) {
    // (the SkyParam binding writes [c98] only (sky.md "The cube sky does not get the SkyParam file"): [ca0] keeps
    // sky_lut_set_construct's values for the file's fields, and B6-B10 copy only the derived ones below plus the arbitrary
    // colours, +0xab0 / +0xad0 / +0xaf0 and +0x860, which m holds as [c98] has them. sky_static_param_from_wm 0x83470d00
    // gives [ca0] the same +0x638 as [c98] and copies [c98]'s +0x5f0..+0x5f8 (0x83470fd0..0x83470fe8);
    // scene_rendering_mode_apply 0x80ea2840 gives it the same +0xa48..+0xa54 (0x80ea29d4..0x80ea29dc). The rest of the
    // file's fields keep the constructor's: the sun +0x9e8 100, +0xa08 1, +0xa28 1 and the radii +0xa70 6360, +0xa90 6420
    // (sky_lut_set_construct 0x80cfc8a8, 0x80cfc8e8, 0x80cfc924, 0x80cfc9b4, 0x80cfc9f0))
    f = m;
    f.sun_intensity = 100, f.sun_size = 1, f.sun_lerp = 1, f.rg = 6360, f.rt = 6420;
    f.modify_sun_color = false;   // (+0x740 = 0, sky_lut_set_construct 0x80cfc478; atmosphere +0x78)
    const float l = std::sqrt(m.travel[0] * m.travel[0] + m.travel[1] * m.travel[1] + m.travel[2] * m.travel[2]);
    if (l > 0 && !std::isinf(l))   // (B6-B8: normalised unless its length is below g_83e604ac or infinite (B229 / B254 not followed: kept))
        for (int k = 0; k < 3; k++) f.travel[k] = m.travel[k] * (1 / l);
    for (int k = 0; k < 3; k++) f.color[k] = m.p718 * m.color[k];   // (B10: +0x6f0.. = [c98] colour x +0x718)
    f.color[3] = 1, f.p718 = m.color[3];                             // (+0x6fc = 1; +0x718 = [c98] +0x6fc)
    f.p8c0 = std::max(m.p8c0, 0.0f), f.p8e0 = std::max(m.p8e0, 0.0f), f.p900 = std::max(m.p900, 0.0f);
    f.p960 = std::max(m.p960, 0.0f), f.p980 = std::max(m.p980, 0.5f), f.p9a0 = std::max(m.p9a0, 0.0f);
    f.fog[3] = exp2_ev_record * m.cube_fog_density * m.fog[3];        // (+0x9cc = scene+0xdb0 x scene+0xdbc x [c98] +0x9cc)
    f.p678 = std::max(m.p678, 0.0f), f.p6b8 = std::max(m.p6b8, 0.0f);
    f.p698 = std::max(std::min(m.p698, 1.0f), 0.0f);
}

namespace {
void put(uint8_t* out, uint32_t off, std::initializer_list<float> v) {
    for (float x : v) std::memcpy(out + off, &x, 4), off += 4;
}
}  // namespace

void sky_dims_block(const SkyFrame& f, uint8_t out[0x90]) {
    std::memset(out, 0, 0x90);
    // (the sizes from texdata_model_procedural's arg block: the LUTs 256x64, 64x64, the set's 256x256, 64x64; the sample
    // counts sky +0x1f0 = 32, +0x1ec = 32, +0x1f4 = 8, +0x1e8 = 16)
    const auto size = [&](uint32_t off, float w, float h) { put(out, off, {w, h, 1 / w, 1 / h}); };
    size(0x00, 256, 64), size(0x10, 64, 64), size(0x20, 256, 256), size(0x30, 64, 64);
    const auto count = [&](uint32_t off, float n) { put(out, off, {n, 1 / n, 1 / (n - 1), 1 / (0.5f * n - 1)}); };
    count(0x40, 32), count(0x50, 32), count(0x60, 8), count(0x70, 16);
    put(out, 0x80, {f.rg, f.rt});
}

void sky_atmosphere_block(const SkyFrame& f, float y, float n, float fa, uint8_t out[0xf0]) {
    std::memset(out, 0, 0xf0);
    const float Rg = f.rg, Rt = f.rt;
    const float h = (y + f.altitude) / ((Rt - Rg) * 1000.0f);
    const float s0 = std::fma(Rt, Rt, -(Rg * Rg));
    const float r = std::sqrt(std::fma(Rg, Rg, s0 * (h * h)));
    // (g_83e60430 = -0.001 at the top, g_83e6140c = 0.001 at or below the ground)
    const float e = h > 0 ? (h >= 1 ? -0.001f : 0.0f) : 0.001f;
    const float r1 = e + r;
    const float s = std::sqrt(std::fma(r1, r1, -(Rg * Rg)));
    const float H = std::sqrt(s0);
    put(out, 0x00, {f.rayleigh[0], f.rayleigh[1], f.rayleigh[2], f.mie});
    put(out, 0x10, {f.p698, f.p678, f.p6b8});
    float d[3] = {0, 0, 0};
    {
        const float l = std::sqrt(std::fma(f.travel[2], f.travel[2], std::fma(f.travel[0], f.travel[0], f.travel[1] * f.travel[1])));
        if (l > 9.09494702e-13f) {   // (g_83e604ac)
            const float inv = 1 / l;
            for (int k = 0; k < 3; k++) d[k] = -(f.travel[k] * inv);
        }
    }
    put(out, 0x20, {d[0], d[1], d[2], f.p718});
    put(out, 0x30, {f.color[0] * f.p718, f.color[1] * f.p718, f.color[2] * f.p718, h});
    put(out, 0x40, {Rt - r1, s + H, r1 - Rg, s});
    put(out, 0x50, {n, fa, fa - n, 1 / ((fa - n) * 0.001f)});
    const float a = f.ground[3];
    put(out, 0x60, {f.ground[0], f.ground[1], f.ground[2], a < 0 ? 1.0f : 1 - std::min(a, 1.0f)});
    put(out, 0x70, {f.p860});
    const int32_t byte3 = 0, mod = f.modify_sun_color ? 1 : 0;   // (the set's byte +3: cleared by texdata_model_procedural)
    std::memcpy(out + 0x74, &byte3, 4), std::memcpy(out + 0x78, &mod, 4);
    for (int k = 0; k < 7; k++) std::memcpy(out + 0x80 + 0x10 * k, f.arbitrary[k], 16);
}

namespace {
/// f_802a5b60: the general 4x4 inverse (row-major) by cofactors, transcribed instruction by instruction (registers as
/// names; the fused multiply-adds as the code has them); false (out untouched): a zero determinant
bool inverse4(const float m[16], float out[16]) {
    float s0, s1, s2, s3, s4, s5, s6, s7, s8, s9, s10, s11, s12, s13, s14, s15, s16, s17, s18, s19, s20, s21, s22, s23, s24, s25, s26, s27, s28, s29,
        s30, s31, sp8, sp12;
    s4 = m[4]; s5 = m[5];
    s22 = m[10]; s25 = m[11];
    s6 = m[6]; s17 = m[7];
    s27 = s22 * s5;
    s19 = m[8]; s20 = m[9];
    s24 = m[12]; s21 = m[13];
    s30 = s20 * s17;
    s26 = m[14]; s23 = m[15];
    s28 = s19 * s6;
    s16 = s20 * s4;
    s29 = s25 * s4;
    s0 = m[2]; s2 = m[3];
    s18 = s19 * s5;
    s31 = s25 * s6;
    s8 = s19 * s17;
    s9 = s22 * s4;
    s10 = s22 * s17;
    s1 = m[0]; s3 = m[1];
    s11 = s25 * s5;
    s12 = s20 * s6;
    s14 = s24 * s27;
    s13 = s24 * s30;
    s7 = s24 * s10;
    s14 = std::fma(s21, s28, s14);
    s13 = std::fma(s21, s29, s13);
    s7 = std::fma(s26, s29, s7);
    s14 = std::fma(s26, s16, s14);
    s13 = std::fma(s23, s18, s13);
    s7 = std::fma(s23, s28, s7);
    s14 = s14 * s2;
    s13 = std::fma(s13, s0, s14);
    s14 = s31 * s24;
    s14 = std::fma(s26, s8, s14);
    s14 = std::fma(s23, s9, s14);
    s13 = std::fma(s14, s3, s13);
    s14 = s21 * s10;
    s14 = std::fma(s26, s11, s14);
    s14 = std::fma(s23, s12, s14);
    s13 = std::fma(s14, s1, s13);
    s14 = s24 * s12;
    s14 = std::fma(s21, s9, s14);
    s14 = std::fma(s26, s18, s14);
    s14 = s14 * s2;
    s7 = std::fma(s7, s3, s14);
    s14 = s21 * s31;
    s14 = std::fma(s26, s30, s14);
    s14 = std::fma(s23, s27, s14);
    s7 = std::fma(s14, s1, s7);
    s14 = s11 * s24;
    s14 = std::fma(s21, s8, s14);
    s14 = std::fma(s23, s16, s14);
    s7 = std::fma(s14, s0, s7);
    s13 = s7 - s13;
    if (s13 == 0) return false;
    sp12 = s13;
    s13 = s26 * s20;
    s14 = s26 * s19;
    s27 = s12 - s27;
    s12 = s21 * s25;
    s29 = s8 - s29;
    s8 = s24 * s25;
    s25 = s26 * s25;
    s15 = s21 * s19;
    s31 = s10 - s31;
    s10 = s21 * s6;
    s7 = s26 * s4;
    s30 = s11 - s30;
    s11 = s24 * s17;
    s28 = s9 - s28;
    s9 = s23 * s5;
    s13 = std::fma(s21, s22, -s13);
    s14 = std::fma(s24, s22, -s14);
    s22 = std::fma(s23, s22, -s25);
    s25 = std::fma(s23, s20, -s12);
    s8 = std::fma(s23, s19, -s8);
    s15 = std::fma(s24, s20, -s15);
    s10 = std::fma(s26, s5, -s10);
    s7 = std::fma(s24, s6, -s7);
    s26 = s26 * s17;
    s24 = s24 * s5;
    s11 = std::fma(s23, s4, -s11);
    s23 = std::fma(s23, s6, -s26);
    s26 = std::fma(s21, s17, -s9);
    s21 = std::fma(s21, s4, -s24);
    s19 = s13 * s17;
    s20 = s14 * s17;
    s12 = s14 * s2;
    s17 = s15 * s17;
    s19 = std::fma(s25, s6, s19);
    s20 = std::fma(s8, s6, s20);
    s12 = std::fma(s8, s0, s12);
    s6 = s15 * s6;
    s17 = std::fma(s8, s5, s17);
    s24 = std::fma(s22, s5, -s19);
    s19 = s13 * s2;
    s20 = std::fma(-s4, s22, s20);
    s17 = std::fma(s25, s4, -s17);
    s4 = std::fma(s13, s4, s6);
    s6 = s7 * s3;
    s19 = std::fma(s25, s0, s19);
    s4 = std::fma(-s5, s14, s4);
    s5 = s15 * s0;
    s6 = std::fma(s10, s1, s6);
    s9 = std::fma(-s3, s22, s19);
    s19 = s10 * s2;
    s22 = std::fma(s22, s1, -s12);
    s12 = s7 * s2;
    s5 = std::fma(s13, s1, s5);
    s13 = sp12;
    s6 = std::fma(s21, s0, s6);
    s19 = std::fma(s26, s0, s19);
    s12 = std::fma(s11, s0, s12);
    s5 = std::fma(s14, s3, -s5);
    s19 = std::fma(s23, s3, s19);
    sp8 = s19;
    s23 = std::fma(-s1, s23, s12);
    s12 = s27 * s2;
    s19 = s28 * s2;
    s12 = std::fma(s30, s0, s12);
    s12 = std::fma(s31, s3, s12);
    s19 = std::fma(s29, s0, s19);
    s29 = s29 * s3;
    s19 = std::fma(-s1, s31, s19);
    s31 = s15 * s2;
    s29 = std::fma(s30, s1, s29);
    s31 = std::fma(s8, s3, s31);
    s25 = std::fma(-s1, s25, s31);
    s31 = s11 * s3;
    s3 = s28 * s3;
    s26 = std::fma(s26, s1, s31);
    s1 = std::fma(s27, s1, s3);
    s3 = s18 - s16;
    s0 = std::fma(s3, s0, s1);
    s1 = 1.0f;
    s7 = std::fma(s21, s2, -s26);
    s2 = std::fma(s3, s2, -s29);
    s1 = s1 / s13;
    s3 = s1 * s24;
    s16 = s1 * s9;
    s2 = s1 * s2;
    s0 = -(s0 * s1);
    out[0] = s3; out[1] = s16;
    s3 = sp8;
    s16 = s1 * s12;
    s3 = s1 * s3;
    out[2] = s3; out[3] = s16;
    s3 = s1 * s20;
    s16 = s1 * s22;
    out[4] = s3; out[5] = s16;
    s3 = s1 * s23;
    s16 = s1 * s19;
    out[6] = s3; out[7] = s16;
    s3 = s1 * s17;
    s16 = s1 * s25;
    out[8] = s3; out[9] = s16;
    s3 = s1 * s7;
    out[10] = s3; out[11] = s2;
    s2 = s1 * s4;
    s3 = s1 * s5;
    out[12] = s2; out[13] = s3;
    s2 = -(s6 * s1);
    out[14] = s2; out[15] = s0;
    return true;
}
}  // namespace

bool mtx44_inverse(const float m[16], float out[16]) { return inverse4(m, out); }

void sky_view_block(const SkyFrame& f, const float P[16], const float V[12], float n, float fa, float s2, int depth_mode, uint8_t out[0xec]) {
    std::memset(out, 0, 0xec);
    float ip[16] = {};
    if (inverse4(P, ip)) std::memcpy(out, ip, 64);
    // (0x802a613c..0x802a6230: the 3x4 inverse by cofactors, in this order of operations)
    const float m00 = V[0], m01 = V[1], m02 = V[2], m03 = V[3], m10 = V[4], m11 = V[5], m12 = V[6], m13 = V[7], m20 = V[8], m21 = V[9], m22 = V[10],
                m23 = V[11];
    const float c00 = std::fma(m11, m22, -(m12 * m21));
    const float c01 = std::fma(m12, m20, -(m22 * m10));
    const float c02 = std::fma(m10, m21, -(m11 * m20));
    const float det = std::fma(m02, c02, std::fma(m00, c00, m01 * c01));
    float ty = 0;
    if (det != 0) {
        const float inv = 1 / det;
        const float r01 = -(std::fma(m01, m22, -(m02 * m21)) * inv), r02 = std::fma(m01, m12, -(m02 * m11)) * inv;
        const float r10 = -(std::fma(m10, m22, -(m20 * m12)) * inv), r11 = std::fma(m00, m22, -(m02 * m20)) * inv;
        const float r12 = -(std::fma(m00, m12, -(m02 * m10)) * inv);
        const float r21 = -(std::fma(m00, m21, -(m01 * m20)) * inv), r22 = std::fma(m00, m11, -(m01 * m10)) * inv;
        const float r00 = c00 * inv, r20 = c02 * inv;
        const float tx = std::fma(-r02, m23, std::fma(-r00, m03, -(m13 * r01)));
        ty = std::fma(-r12, m23, std::fma(-r10, m03, -(m13 * r11)));
        const float tz = std::fma(-r22, m23, std::fma(-r20, m03, -(m13 * r21)));
        put(out, 0x40, {r00, r01, r02, tx, r10, r11, r12, 0, r20, r21, r22, tz});
    }
    put(out, 0x5c, {f.altitude + ty});
    const float fn = fa - n, sf = f.p8a0 - f.p880, fg = f.p940 - f.p920;
    const float isf = 1 / sf, ifg = 1 / fg;
    put(out, 0x70, {isf, f.p880 * isf, f.p880 / fn, fn / sf});
    put(out, 0x80, {f.p8e0, f.p900, f.p8c0, 0});
    put(out, 0x90, {ifg, f.p920 * ifg, f.p920 / fn, fn / fg});
    const bool fog = f.fog[3] > 0;
    put(out, 0xa0, {fog ? f.p960 : 0, fog ? f.p980 : 0, fog ? f.p9a0 : 1, f.fog[3]});
    put(out, 0xb0, {f.fog[0], f.fog[1], f.fog[2], 1});
    // (g_83e6140c = 0.001, g_83e61234 = 1e-4, g_83e60bb4 = -1e-4)
    const float sz = std::fmax(f.sun_size, 0.001f);
    const float k = f.sun_lerp / (sz * 1e-4f);
    put(out, 0xc0, {f.sun_intensity / std::fmax(f.p718, 0.001f), f.sun_size, k, std::fma(sz, -1e-4f, 1.0f) * k});
    put(out, 0xd0, {s2, f.set478, 0.4f, f.pad0, f.pad1});
    // (0x802a6384..0x802a63c8: the depth mode [[g_84ca5858]] and the projection's sign)
    const float a = depth_mode < 2 ? 1.0f : 0.0f, b = depth_mode == 0 ? -1.0f : 0.0f;
    const float sel = P[14] < -0.5f ? P[11] : P[10];
    if (sel > 0) put(out, 0xe4, {b, a});
    else put(out, 0xe4, {a, b});
}

}  // namespace hr
