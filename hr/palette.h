// The environment palettes (game::wm::ResEnvPalette, romfs/Pack/EnvPalette.pack: BYML files, a field the file lacks
// read from its `$parent`) and the scene values the game computes from one (scene_env_wm_apply 0x803da7d0 at 0x803dd08c): the
// tonemap's white-balance matrix, the exposure words, the sun's colour and intensity, the hemisphere ambient.
#pragma once

#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace hr {

class Romfs;

class Palette {
public:
    struct Value {
        enum Kind { Number, Bool, String, Color, Other } kind = Other;
        double num = 0;
        bool b = false;
        std::string str;
        float rgba[4] = {};
    };
    /// The palette `name` (e.g. "SageRoom", "KokiriForest_Night") with its parents' fields under its own; false: not in
    /// the pack, or unreadable (error says why)
    bool load(const Romfs& romfs, const std::string& name, std::string& error);
    /// The world's WorldParam (romfs WorldMgr/WorldParam/<name>.game__wm__WorldParam.bgyml, e.g. "SageRoom") with its
    /// parents' fields, read the same way
    bool load_world_param(const Romfs& romfs, const std::string& name, std::string& error);
    std::string name;
    std::vector<std::string> chain;   // (the palette, then its parents)
    std::map<std::string, Value> fields;

    /// A field's value; `missing` gets the name when the palette (and its parents) lack it, and the default is given
    double number(const std::string& field, double dflt, std::vector<std::string>* missing = nullptr) const;
    bool flag(const std::string& field, bool dflt, std::vector<std::string>* missing = nullptr) const;
    void color(const std::string& field, float out[3], std::vector<std::string>* missing = nullptr) const;
    /// A colour with its alpha; false (out untouched, the name in missing): the palette lacks it
    bool color4(const std::string& field, float out[4], std::vector<std::string>* missing = nullptr) const;
};

/// A BYML file whose root is a dictionary of strings (e.g. System/Gfx/UnifyTex.*.byml), as a map; false: not one
bool byml_string_map(const std::vector<uint8_t>& data, std::map<std::string, std::string>& out);

/// What the game derives from a palette for a still scene (scene_env_wm_update f_803ce120, scene_env_wm_apply
/// f_803da7d0, scene_white_balance_update f_80355d20, exposure_env_set f_803e16a0; C (bytes) for both captures unless noted)
struct PaletteScene {
    float tonemap_m[12] = {};          // (hdr_compose c3 rows 0..2, w = 0: the white balance, WhiteBalanceTemperature / Tint)
    float ev = 0, ev_adapted = 0;      // (ExposureValue; STOPGAP(ev-adapted): EV' = EV, the zoo has no adaptation pass)
    float sun_color[3] = {};           // (Planckian white at BgDifTemperature (Y = 1) when BgDifUseTemperature, else BgDifColor)
    float sun_intensity = 0;           // (BgDifIntensity; the CPU multiplies it by 2^-EV')
    float hemi_alpha[2] = {};   // (HemiLightColorTop / Bottom alpha x the same scale: env 0x49c / 0x4ac)
    float sky_ambient[3] = {}, ground_ambient[3] = {};   // (HemiLightColorTop / Bottom x HemiLightIntensity (x 2^-EV' with
                                                          // HemiLightIsEnableExposureLink: I))
    bool adaptation = false;           // (the palette adapts its exposure (ExposureBakeLightCorrect or ShadowCorrect != 0):
                                       // EV' = EV is then an approximation)
    float bloom_threshold = 0, bloom_intensity = 0, bloom_clamp = 0;   // (BloomThreshold, BloomIntensity,
                                       // BloomClampedLuminance: the bloom mask's RegisterUBO)
    // (the ambient probe's inputs (scene_env_procedural_update f_80494700 at 0x804982c4 / 0x804982cc): env 0x220 DirectionalLightBounceScale and 0x224 SkyLightBounceScale (
    // palette values 0xc / 0xd), env 0x460 CubeMapAmbientColor (colour 0x52); sky_analyze's
    // light block (ambient.h): SkyLightAdhocScale (value 0xe), AfParam_attenuationForGrd / ForSky (values 0x4f / 0x50), FogColor rgba
    // (colour 0x4c). The indices are C, from the getters' switches (docs/graphics/injection.md "The environment contract"))
    float bounce_directional = 1, bounce_sky = 1;
    float cube_ambient[4] = {1, 1, 1, 1};
    float sky_adhoc = 1, af_grd = 1, af_sky = 1;
    float fog_color[4] = {};
    // (the wet words (blocks-environment.md "Recipe: the wet, cloud-fade and caustics words"): value 0x5e RainExposureRate
    // (ResEnvPalette +0x160) and 0x7e HumidityWetRatio (+0x150), which scene_env_wm_apply stores at scene+0xdcc / +0xdd0)
    float rain_exposure = 0, humidity_wet = 0;
    // (the light set's palette intensities (STOPGAP(light-palette-intensity), I: by the captured words, each replaces its
    // light object's Intensity: env 0x540 = FieldObjCharaLightIntensity (dir_chara_field_obj; HF 0.5, Deku 1), 0x560 =
    // SubCharaLightIntensity (dir_chara_sub; HF 0, Deku 0.05), 0x470 = AddSpecLightIntensity (dir_add_spec; 0.4); the
    // writer is not traced). NaN: the chain lacks the field, the object's own Intensity stands)
    // (the caustics intensities: palette values 0x37 CausticsIntensity and 0x38 CausticsReflectionIntensity, which
    // scene_env_wm_apply stores at scene+0xe78 / +0xe7c (env 0x4c0 / 0x4e0: CausticsColor x them; HF 1e6 / 150000, Kokiri
    // 150000 / 1, Deku 130 / 300 as captured))
    float caustics_intensity = 0, caustics_refl_intensity = 0;
    float chara_light = NAN, sub_chara_light = NAN, field_obj_light = NAN, add_spec_light = NAN;
    std::vector<std::string> missing;  // (fields neither the palette nor its parents have: defaults used)
};
PaletteScene palette_scene(const Palette& p);

/// A fog layer's 0x74-byte set, as the game fills it before volume_fog_set_pack: Q0..Q6 bytes
/// (Q0 the layer on, Q2 EnableProjectionShadow, Q4 the exponential height fog on, Q5 UseHeightMap, Q6
/// CutoffAtHeightMapMin), then floats by byte offset (q(0x8) EmissionDensity, q(0xc..0x18) the emission rgba, q(0x1c)
/// MieDensity, q(0x20..0x2c) the Mie rgba, q(0x30) MieAnisotropy, q(0x34) RayleighDensity, q(0x38) AbsorptionDensity,
/// q(0x3c..0x48) the absorption rgba, q(0x4c) / q(0x50) the height falloff / Y offset, q(0x54) NoiseStrength,
/// q(0x58..0x60) near density / fade start / end, q(0x64..0x6c) far, q(0x70) 1). The defaults: scene_env_wm_apply's stack
/// set (0x803db428..0x803db538) = the area component's (f_80df8100 0x80df81f4..) = the palette class's
struct VolumeFogSet {
    uint8_t flag[8] = {0, 1, 1, 1, 1, 0, 0, 0};
    float v[27] = {7, 1, 1, 1, 1, 7, 1, 1, 1, 1, 0.4f, 7, 7, 0, 0, 0, 1, 0.5f, 100, 0, 1, 3, 4, 1, 30, 100, 1};
    float& q(uint32_t off) { return v[(off - 8) / 4]; }
    float q(uint32_t off) const { return v[(off - 8) / 4]; }
};
/// `f_803b1a20` 0x803b1a20 (volume_fog_set_pack): the set as the shaders' 0x70-byte layer (cIntParams, cParams1,
/// cEmissionColor, cScatterRate, cAbsorptionRate, cNear / cFarFogParams)
void volume_fog_set_pack(const VolumeFogSet& s, uint8_t out[0x70]);

/// A fog record P (0x1a0 bytes: the global one, fog +0xc90, and each VolumeFogArea's): two 3x4 matrices (the box and its
/// inverse; identity for the global), +0x60 the volume (the sort key), +0x64 the shape, +0x68 the gradient width, +0x6c
/// the main light scale, the bytes +0x70 (noise on) / +0x71 (own noise) / +0x72 (blend mix), the noise words +0x74..+0xb4
/// (Noise1Scale xyz, Noise1Velocity xyz, Noise1Strength, Noise1Cutoff, Noise2Scale, Noise2Velocity, Noise2Strength,
/// Noise2Cutoff, WindScale), the two sets +0xb8 / +0x12c
struct VolumeFogRecord {
    float m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}, inv[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    float volume = 0, gradient = 0, light_scale = 1, wind_scale = 1;
    uint32_t shape = 0;
    uint8_t noise_on = 0, own_noise = 0, blend_mix = 0;
    float noise[16] = {};   // (P+0x74..+0xb0)
    VolumeFogSet set[2];
    std::string name;       // (an area's FogParams)
};
/// `volume_fog_record_pack` 0x803b1910: P as the 0x1a0-byte record (SceneContext +0x210, the areas from +0x5e0). The noise
/// rows +0x80..+0xbf are written only with P+0x70 or +0x71 set: out keeps its bytes there otherwise
void volume_fog_record_pack(const VolumeFogRecord& p, uint8_t out[0x1a0]);

/// The volume fog's inputs from a palette (VolumeFog*, the sky-fog fields) and the world's WorldParam: what
/// scene_env_wm_apply 0x803da7d0 stores in the fog object (+0x1258.. the distances, the light words; +0xc90 the global
/// record P), for volume_fog_update 0x80491580 to write the froxel chain's SceneContext
struct VolumeFogScene {
    bool enabled = false;          // (VolumeFogIsEnabled)
    float start = 1, end = 200;    // (WorldParam VolumeFogStartDistance / EndDistance: fog +0x1258 / +0x125c)
    bool constant_zpow = false;    // (WorldParam VolumeFogEnableConstantZPow: fog +0x1268)
    float zpow = 1;                // (VolumeFogConstantZPow: fog +0x126c, the slice power when constant_zpow)
    float main_light_scale = 1;    // (palette value 0x12, VolumeFogMainLightScale: fog +0x1288)
    float light_params[4] = {1, 0, 0, 1};   // (values 0x13..0x16: ProbeBakeLightScale, ProbeSkyLightScale, ProbeBounceLightScale,
                                            // DynamicLightScale (I: named by value): fog +0x128c..+0x1298)
    float res_scale[3] = {1, 1, 1};
    VolumeFogRecord global;        // (P: identity boxes, VolumeFogEnableNoise, VolumeFogNoiseParams, the palette's two sets)
    bool scatter_fog = false;      // (!VolumeFogDisableScatterFog (sky_fog_words: env 0x668 cleared when set))
    std::vector<std::string> missing;
};
VolumeFogScene volume_fog_scene(const Palette& palette, const Palette& world);
/// The palette's part of the volume fog, by the game's getters (the in-game mirror, docs/graphics/injection.md "The
/// environment contract"): flags 0x10 VolumeFogIsEnabled, 0x11 VolumeFogDisableScatterFog, 0x18 / 0x19
/// VolumeFogEnableFog1 / 2; values 0x12 VolumeFogMainLightScale, 0x13..0x16 the probe and dynamic light scales; the two
/// sets as env_volume_fog_set_fill 0x803da300 fills them over the apply's stack defaults
struct VolumeFogPalette {
    bool enabled = false, disable_scatter = false, fog_on[2] = {};
    float main_light_scale = 1, light_params[4] = {1, 0, 0, 1};
    VolumeFogSet set[2];
};
VolumeFogScene volume_fog_scene(const VolumeFogPalette& palette, const Palette& world);

/// A VolumeFogArea actor's record (the component f_80df8100, its sets by f_80df8aa0): the box = the actor's rotation x
/// scale with its translation, the inverse by f_8035d5a0, the volume sx sy sz; the VolumeFogAreaParam
/// (romfs System/GameGraphics/VolumeFogAreaParam/<params>) fields over the class defaults (ctors f_80e31310, the common
/// params f_80db8770, the noise f_80de7c30). false: the param file is unreadable (why)
bool volume_fog_area(const Romfs& romfs, const std::string& params, const float t[3], const float r[3], const float s[3], VolumeFogRecord& out,
                     std::string& why);
/// The area records in volume_fog_update's order (0x80491788): descending by the volume, then translation x, y, z; at
/// most 32 kept
void volume_fog_areas_sort(std::vector<VolumeFogRecord>& areas);
/// `mtx34_inverse` 0x8035d5a0: the 3x4 affine inverse, instruction by instruction; false: singular
bool mtx34_inverse(const float m[12], float out[12]);

/// The main light's travel direction, env m5 (scene_env_wm_update's wm+0xb38), from the world's WorldParam. Without
/// IsSolarMotion, the fixed light (scene_env_wm_input_build 0x803eb4d4..0x803eb53c, scene_env_wm_update 0x803ce888..):
/// -(sin A cos E, sin E, cos A cos E), A = MainLightAzimuth, E = MainLightElevation; with it, the time-of-day sun at the
/// clock `clock` (seconds; palette-chain.md "Recipe: the time-of-day sun (IsSolarMotion)"; fatal in the moon window, not
/// decoded). Float32 with glibc's sinf / cosf / tanf / atanf as the game. `missing` as for palette_scene
void main_light_travel(const Palette& world_param, int64_t clock, float out[3], std::vector<std::string>* missing = nullptr);

/// The palette a world shows at a clock (hour:minute; hour < 0: noon): with a BasePalette_Bluesky time table
/// (ResEnvPaletteTimeTable in Pack/EnvPalette.pack) the entry in force, the last whose Hour:Min is not after the clock
/// (before the first: the last, from the day before), with no blending (I: the zoo has no transition); else the
/// DefaultEnvPalette. STOPGAP(weather): the Cloudy table and the weather are not read (blue sky). how says which rule applied
bool world_palette(const Romfs& romfs, const Palette& world, int hour, int minute, std::string& palette, std::string& how, std::string& error);

/// The white-balance matrix (UE4 WhiteBalance, f_80355d20), row-major 3x3
void white_balance(double temperature, double tint, double m[9]);
/// The Planckian-locus white at `temperature` as linear sRGB with luminance 1
void planckian_rgb(double temperature, double rgb[3]);

}  // namespace hr
