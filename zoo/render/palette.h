// The environment palettes (game::wm::ResEnvPalette, romfs/Pack/EnvPalette.pack: BYML files, a field the file lacks
// read from its `$parent`) and the scene values the game computes from one (docs/graphics/palette-chain.md): the
// tonemap's white-balance matrix, the exposure words, the sun's colour and intensity, the hemisphere ambient.
#pragma once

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
};

/// A BYML file whose root is a dictionary of strings (e.g. System/Gfx/UnifyTex.*.byml), as a map; false: not one
bool byml_string_map(const std::vector<uint8_t>& data, std::map<std::string, std::string>& out);

/// What the game derives from a palette for a still scene (palette-chain.md; C (bytes) for both captures unless noted)
struct PaletteScene {
    float tonemap_m[12] = {};          // (hdr_compose c3 rows 0..2, w = 0: the white balance, WhiteBalanceTemperature / Tint)
    float ev = 0, ev_adapted = 0;      // (ExposureValue; EV' = EV: the zoo has no adaptation pass)
    float sun_color[3] = {};           // (Planckian white at BgDifTemperature (Y = 1) when BgDifUseTemperature, else BgDifColor)
    float sun_intensity = 0;           // (BgDifIntensity; the CPU multiplies it by 2^-EV')
    float sky_ambient[3] = {}, ground_ambient[3] = {};   // (HemiLightColorTop / Bottom x HemiLightIntensity (x 2^-EV' with
                                                          // HemiLightIsEnableExposureLink: I))
    bool adaptation = false;           // (the palette adapts its exposure (ExposureBakeLightCorrect or ShadowCorrect != 0):
                                       // EV' = EV is then an approximation)
    float bloom_threshold = 0, bloom_intensity = 0, bloom_clamp = 0;   // (BloomThreshold, BloomIntensity,
                                       // BloomClampedLuminance: the bloom mask's RegisterUBO, post-chain.md 12)
    std::vector<std::string> missing;  // (fields neither the palette nor its parents have: defaults used)
};
PaletteScene palette_scene(const Palette& p);

/// The main light's travel direction, env m5 (docs/graphics/sun-direction.md, C for both captures): from the world's
/// WorldParam, A = MainLightAzimuth, E = MainLightElevation, Emin = MainLightMinElevation (default -90), degrees:
/// -normalize(sin A cos E, max(sin E, sin Emin), cos A cos E), in float32. `missing` as for palette_scene
void main_light_travel(const Palette& world_param, float out[3], std::vector<std::string>* missing = nullptr);

/// The palette a world shows at a clock (hour:minute; hour < 0: noon): with a BasePalette_Bluesky time table
/// (ResEnvPaletteTimeTable in Pack/EnvPalette.pack) the entry in force, the last whose Hour:Min is not after the clock
/// (before the first: the last, from the day before), with no blending (I: the zoo has no transition); else the
/// DefaultEnvPalette. The Cloudy table and the weather are not read (GUESS: blue sky). how says which rule applied
bool world_palette(const Romfs& romfs, const Palette& world, int hour, int minute, std::string& palette, std::string& how, std::string& error);

/// The white-balance matrix (UE4 WhiteBalance, f_80355d20), row-major 3x3
void white_balance(double temperature, double tint, double m[9]);
/// The Planckian-locus white at `temperature` as linear sRGB with luminance 1
void planckian_rgb(double temperature, double rgb[3]);

}  // namespace hr
