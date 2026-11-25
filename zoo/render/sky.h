// The agl sky object's files (docs/graphics/sky.md "The files"): its parameter file (agl SkyParam, the EnvSetParam's
// "Sky" member) and its three skybin LUTs (Env/GameScene.*.genvb.zs: the genv part list names the file per scene).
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
};

/// The SkyParam the EnvSetParam gsys/EnvSetParam/<envset>.gsys__EnvSetParam.bgyml names in "Sky" ("Work/agl/SkyParam/X.
/// agl__SkyParam.gyml" is the romfs file agl/SkyParam/X.agl__SkyParam.bgyml); false: missing (why says what)
bool load_sky_param(const Romfs& romfs, const std::string& envset, SkyParam& out, std::string& why);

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

}  // namespace hr
