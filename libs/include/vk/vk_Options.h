#pragma once

#include <cstdint>
#include <string>

/// What the host asks of the renderer: handed over by the host, which reads its settings (libs/src/ounce/ounce_RxBackend.cpp).
/// The renderer's diagnoses (debug.*) are not here: each is read once where it is used.
namespace vk {

/// What may change while the game runs; taken at the next present
struct PictureOptions {
    bool isVsync = false;        ///< presented in step with the display; else as fast as the game paces itself
    float minAnisotropy = 1;     ///< the least anisotropic filtering of the textures (1: the game's)
    float mipBias = 0;           ///< added to the textures' mip level
};

/// Which present the shots' numbers count from
enum class ShotOrigin : uint8_t {
    FirstPresent,
    InPlay,     ///< the first present after Link is in play (gpu_shots_anchor)
    Scenario,   ///< the scenario's anchor command (gpu_shots_anchor)
};

/// Pictures of the presented frame: every `interval` presents a 1280x720 PNG of what is shown, <folder>/vk_<present>.png
struct ShotOptions {
    std::string folder;
    int interval = 0;              ///< (0: none)
    ShotOrigin origin = ShotOrigin::FirstPresent;
    int64_t flickerFrom = 0;       ///< from this present on, each one's brightness map in the folder's flicker.txt (0: none)
    int64_t flickerPresents = 0;   ///< how many presents it maps
};

/// The frames whose pass targets are hashed and handed over for the comparison (vk_fence.h)
struct CompareOptions {
    int64_t frame = -1;      ///< the first (-1: none)
    int64_t interval = 0;    ///< and every so many presents after it (0: that frame only)
};

struct RendererOptions {
    PictureOptions picture;
    ShotOptions shots;
    CompareOptions compare;
    int64_t statsAfterSeconds = 0;   ///< the memory's and the images' lines logged then (0: never)
    std::string shaderDumpFolder;    ///< the game's shaders as they are set, into this folder (empty: none)
};

/// Before the renderer starts, once. Without it every option is at its default
void SetOptions(RendererOptions options);
/// The options of the start; `picture` as it was then (GetPictureOptions for now's)
const RendererOptions& GetOptions();

/// From any thread, at any time
void SetPictureOptions(const PictureOptions& options);
PictureOptions GetPictureOptions();

}  // namespace vk
