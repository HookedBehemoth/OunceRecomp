// The agl sky object's files: its parameter file (agl SkyParam, the EnvSetParam's "Sky" member, bound at env set entry
// +0x388 by f_80a75350 and copied field by field by sky_param_list_apply f_80f04250) and its three skybin LUTs (Env/GameScene.*.genvb.zs: the genv part list names the file per scene).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "romfs.h"

namespace hr {

/// The agl SkyParam file's values (agl/SkyParam/<name>.agl__SkyParam.bgyml), by the bgyml keys. The game copies all 48 into
/// the sky object's "sky" parameter list (sky_lut_set_construct 0x80cfc060) by crc32 of the snake_case name
/// (f_80f04250); the value offsets in the sky object are the comments
struct SkyParam {
    std::string envset, file, name;                     // (the EnvSetParam read, the SkyParam file read, the EnvSetParam's Name)
    int version = 0, flg = 0;                           // (flg +0xb10)
    float static_rayleigh_base_height = 0;
    float static_rayleigh_scattering_coeff[3] = {};     // +0x5f0
    float static_mie_base_height = 0;
    float static_mie_scattering_coeff = 0;              // +0x638
    float static_mie_symmetrical_prop = 0;
    float dynamic_rayleigh_amplifier = 0;               // +0x678 (per frame: palette value 0x3c, scene_env_wm_apply)
    float dynamic_mie_symmetrical_prop = 0;             // +0x698 (per frame: value 0x3d)
    float dynamic_mie_amplifier = 0;                    // +0x6b8 (per frame: value 0x3e)
    float dynamic_color[4] = {};                        // +0x6f0 (per frame: value 0x3b)
    float dynamic_color_intensity = 0;                  // +0x718 (per frame: value 0x3b's intensity)
    bool dynamic_modify_sun_color = false;              // +0x740
    float scatter_fog_near = 0, scatter_fog_far = 0, scatter_fog_density = 0, scatter_fog_atten = 0, scatter_fog_horz = 0;   // +0x860..
    float adhoc_fog_near = 0, adhoc_fog_far = 0, adhoc_fog_atten_grd = 0, adhoc_fog_atten_sky = 0, adhoc_fog_atten_minscale_sky = 0;
    float adhoc_fog_color[4] = {};
    float render_sun_intensity = 0, render_sun_size = 0, render_sun_lerp = 0;
    float ground_color[4] = {};                         // +0xa48
    float radius_ground = 0, radius_atmosphere = 0;     // +0xa70, +0xa90
    float altitude_offset = 0;                          // +0xab0
    float postfx_view_dir_y_offset = 0, postfx_zenith_angle_scale = 0;   // +0xad0, +0xaf0
    float rayleigh_base_height = 0, mie_base_height = 0, mie_scattering_coeff = 0, mie_symmetrical_prop = 0;
    float rayleigh_amplifier_rendering = 0, mie_symmetrical_prop_rendering = 0, mie_amplifier_rendering = 0;
    float sun_color[4] = {};
    // (the WmGlobalParam (GameParameter/WmGlobalParam/Default.game__wm__WmGlobalParam.bgyml, $parent followed)
    // Mie_scatteringCoeff that sky_static_param_from_wm 0x83470d00 stores into both skies' +0x638 as max(0, v)
    // (scene_env_value_get index 0x41, sky.md "Recipe: WmGlobalParam writes the static fields of both skies"). The
    // file's static_mie_scattering_coeff never reaches a block. STOPGAP(wm-global-defaults): no file of the chain sets
    // it, and the struct's constructor is not found: 0.0018, the watch run's value)
    float wm_mie_scattering_coeff = 0;
};

/// The SkyParam the EnvSetParam gsys/EnvSetParam/<envset>.gsys__EnvSetParam.bgyml names in "Sky" ("Work/agl/SkyParam/X.
/// agl__SkyParam.gyml" is the romfs file agl/SkyParam/X.agl__SkyParam.bgyml); false: missing (why says what)
bool load_sky_param(const Romfs& romfs, const std::string& envset, SkyParam& out, std::string& why);

/// The four aglshpp parameters that choose the shadow mask's format and view swizzle (docs/graphics/shadows.md
/// "The shadow mask's target and view swizzle"): pass_shadow_prepass 0x8065e180 ORs is_useStaticDepthShadow, is_useDecalAo,
/// is_useDepth2Normal and is_usePreCombSsao (M+0x308, +0x348, +0x448, +0x568, bit 0); agl_shpp_params_ctor 0x80cfaed0
/// sets all four to 0. The values are the ShadowPrePassParam file's that the EnvSetParam
/// gsys/EnvSetParam/<envset>.gsys__EnvSetParam.bgyml names in "ShadowPrePass" (its $parent chain), each key through the
/// file's own $parent chain; a key no file sets keeps the constructor's 0
struct ShadowPrePassParam {
    std::string file;   // (the ShadowPrePassParam file; empty: the env set names none, the constructor's values)
    bool use_static_depth_shadow = false, use_decal_ao = false, use_depth2_normal = false, use_pre_comb_ssao = false;
    /// The mask's format and swizzle: RGBA8 (G, A, B, R) when any is set, else RG8 (G, 1, 1, R)
    bool full() const { return use_static_depth_shadow || use_decal_ao || use_depth2_normal || use_pre_comb_ssao; }
};

/// The env set's ShadowPrePassParam; false: a file of the chain is unreadable (why says what)
bool load_shadow_prepass_param(const Romfs& romfs, const std::string& envset, ShadowPrePassParam& out, std::string& why);

/// The skybin's three LUTs as RGBA16F texels made linear (row-major, the 3D one slice-major): the sky object's +0x238
/// (256x64, 2D), +0x330 (256x32x16, 3D: the bake's slot 4) and +0x428 (64x64, 2D)
struct SkyLuts {
    std::string file;                  // (the genv part's file)
    std::vector<uint16_t> part[3];     // (4 halves a texel)
    static constexpr uint32_t kW[3] = {256, 256, 64}, kH[3] = {64, 32, 64}, kD[3] = {1, 16, 1};
};

/// The skybin of the genv part list's entry named scene (Env/GameScene.Nin_Ounce_NVN2.genvb.zs, member
/// gamescene.bgenv: an AAMP "genv"), deswizzled; false: no such entry or a file of another size (why says what)
bool load_skybin(const Romfs& romfs, const std::string& scene, SkyLuts& out, std::string& why);

class Palette;

/// The sky object's per-frame fields that `scene_env_wm_apply` (0x803dba08..0x803dbf14, gate scene+0xe20 bit 1 and
/// [scene+0xc98] set) stores from the palette, the WorldParam's light and the SkyParam file, plus the file's own (+0x5f0, +0x638, +0xa48..+0xaf0). Names: the sky offsets
struct SkyFrame {
    float rayleigh[3] = {}, mie = 0;           // +0x5f0 static_rayleigh_scattering_coeff (file), +0x638 static_mie_scattering_coeff (WmGlobalParam)
    float p678 = 0, p698 = 0, p6b8 = 0;        // (values 0x3c..0x3e: SkyRParam_rayleigh_amplifier >= 0, _mie_symmetrical in 0..1, _mie_amplifier >= 0)
    float travel[3] = {};                      // +0x6c0 the main light's travel (env m5)
    float color[4] = {}, p718 = 0;             // +0x6f0 (value 0x3b's rgb, 1), +0x718 its intensity x 2^-EV'
    float arbitrary[7][4] = {};                // +0x760, +0x788, ... +0x850 (values 0x6b..0x71)
    float p860 = 0;                            // (wm +0xb5c)
    float p880 = 0, p8a0 = 0, p8c0 = 0, p8e0 = 0, p900 = 0;   // (values 0x43..0x47: SfParam_near, _far, _density, _attenuation, _horizontal)
    float p920 = 0, p940 = 0;                  // (values 0x4d, 0x4e: FogStart, FogEnd)
    float p960 = 0, p980 = 0, p9a0 = 0.3f;     // (values 0x4f, 0x50: AfParam_attenuationForGrd >= 0, _ForSky >= 0.5; 0.3)
    float fog[4] = {};                         // +0x9c0 FogColor rgba
    float sun_intensity = 0, sun_size = 0, sun_lerp = 0;   // +0x9e8, +0xa08, +0xa28 (file)
    float ground[4] = {};                      // +0xa48 (scene_rendering_mode_apply: (0, 0, 0, mode 1 or 6 ? 1 : 0))
    float rg = 0, rt = 0;                      // +0xa70, +0xa90 radius_ground, radius_atmosphere (file)
    float altitude = 0, pad0 = 0, pad1 = 0;    // +0xab0 (file), +0xad0, +0xaf0 (file)
    bool modify_sun_color = false;             // +0x740 (file)
    float set478 = 1;                          // (the view set's +0x478: 1.0 from sky_lut_set_setup)
    float cube_coef = 0;                       // (SkyCubeMapCoef, value 0xf: scene+0xe74 = it x wm +0x6c0 / +0x6bc, scene_env_wm_apply 0x803dbf3c)
    float cube_fog_density = 0.001f;           // (scene+0xdbc = max(CubeMapFogDensityScale (value 0x53), 0.001), 0x803db138)
    float opposition = 0;                      // (scene+0xde8 = value 0x81 SfParam_oppositionscale (palette +0x178), 0x803dbf50)
};
/// The palette's part of the frame fields, before sky_frame's clamps: by field name (sky_values from a Palette) or by the
/// game's getters (the in-game mirror, docs/graphics/injection.md "The environment contract": values 0x3c..0x3e, 0xf,
/// 0x43..0x47, 0x4d..0x50, 0x53, 0x81; colours 0x3b (rgb, a = the intensity), 0x4c, 0x6b..0x71; W+0xb5c)
struct SkyValues {
    float v3c = 0, v3d = 0, v3e = 0;   // (SkyRParam_rayleigh_amplifier, _mie_symmetrical, _mie_amplifier)
    float sun[4] = {};                 // (colour 0x3b: SkySunColor rgb and SkySunColorIntensity, or BgDifColor / BgDifIntensity
                                       // with SkySunColorNoUse)
    float arbitrary[7][4] = {};        // (colours 0x6b..0x71)
    float p860 = 0;                    // (W+0xb5c)
    float sf_near = 0, sf_far = 15000, sf_density = 0.85f, sf_attenuation = 0, sf_horizontal = 0;   // (values 0x43..0x47)
    float fog_start = 0, fog_end = 0, af_grd = 0, af_sky = 0;   // (values 0x4d, 0x4e, 0x4f, 0x50)
    float fog[4] = {};                 // (colour 0x4c FogColor)
    float cube_coef = 0, cube_fog_density = 0, opposition = 3;   // (values 0xf, 0x53, 0x81)
};
/// The values by field name from a palette (its getters' defaults are not read: the defaults noted in sky_frame)
void sky_values(const Palette& pal, SkyValues& out, std::vector<std::string>& missing);
/// The frame fields from the SkyParam, the values, 2^-EV' and the main light's travel
void sky_frame(const SkyParam& sp, const SkyValues& v, float exp2_neg_ev, const float travel[3], int rendering_mode, SkyFrame& out);
/// The frame fields from the SkyParam, the scene's palette (2^-EV' = exp2(-EV')) and the main light's travel; the palette
/// fields neither the palette nor its parents have go to missing (their getters' defaults are not read: 0)
/// rendering_mode: the rendering mode byte [[g_84c9e740]]+0x2e5 (the ground colour's alpha, scene_rendering_mode_apply)
void sky_frame(const SkyParam& sp, const Palette& pal, float exp2_neg_ev, const float travel[3], int rendering_mode, SkyFrame& out,
               std::vector<std::string>& missing);

/// The cube sky [scene+0xca0]'s fields as `scene_env_procedural_update` 0x80494700 B6-B10 copies them from [scene+0xc98]
/// (for [scene+0xca0]'s atmosphere block, sky_atmosphere_update 0x80499fc0 from +0x32c): the travel normalised, the colour times +0x718 with +0x718 = +0x6fc (1), the amplifiers and fog
/// parameters clamped, the fog's alpha x scene+0xdb0 (exp2_ev_record) x scene+0xdbc
void sky_frame_cube(const SkyFrame& main, float exp2_ev_record, SkyFrame& out);
/// The sky's view set 0 word +0xb74 (`sky_atmosphere_block_write` 0x8049a148..0x8049a190): -sqrt(sat(1 - (Rg / (Rg + (y +
/// altitude_offset) / 1000))^2)), y the eye's height
float sky_set_b74(const SkyFrame& f, float eye_y);
/// The sky fog words of `scene_env_procedural_update` 0x80494700: the procedural item's
/// +0x600..+0x64c (env 0x7f0..0x83c) from B14 (0x80494a78..0x80494b9c: f = the sky [scene+0xc98]'s frame fields, b74 its
/// view set 0's +0xb74) or B230 (0x80495a80..0x80495ad4, f null: the sky's gate 0x80494a50..0x80494a74 failed), then their
/// copy to env 0x640..0x68c (0x804986b8..0x80498748) and the two clears after it: env 0x68c = 0 when the volume fog object's
/// byte +0x1274 is 1 (0x804987a4..0x804987b0), env 0x668 = 0 when its byte +0x1275 is 1 (0x804987b4..0x804987c0, 0x80498b70)
void sky_fog_words(const SkyFrame* f, float b74, bool clear_alpha, bool clear_scatter, float item[20], float env[20]);
/// `sky_dims_block_write` 0x808462f0 (the sky's c3 at sky +0xb18): 0x90 bytes, the LUT sizes, the sample counts
/// (sky +0x1e8..+0x1f4) and the radii
void sky_dims_block(const SkyFrame& f, uint8_t out[0x90]);
/// `sky_atmosphere_block_write` 0x8049a0c0 (the set's c4 at set +0x480): 0xf0 bytes from the frame fields, the eye's y
/// and the camera's near / far, in float32 with the code's fused multiply-adds
void sky_atmosphere_block(const SkyFrame& f, float eye_y, float near, float far, uint8_t out[0xf0]);
/// `sky_draw` 0x802a5e20's view block (0xec bytes, 0x802a6130..0x802a63cc): the inverse projection (f_802a5b60), the
/// inverse view (cofactors), the fog and sun words; proj the camera's 4x4 (cam +0x1a8), view its 3x4 (cam +0x108), both
/// row-major; s2 sky_draw's third float (1.0 from pass_scene_pipeline); depth_mode the device's (0: minus_w)
void sky_view_block(const SkyFrame& f, const float proj[16], const float view[12], float near, float far, float s2, int depth_mode, uint8_t out[0xec]);
/// `math_mtx44_inverse` 0x802a5b60: the general 4x4 inverse (row-major), instruction by instruction with the code's fused
/// multiply-adds; false (out untouched): a zero determinant
bool mtx44_inverse(const float m[16], float out[16]);

}  // namespace hr
