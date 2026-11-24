// The renderer: models' draws into an offscreen colour + depth target of the game's opaque-pass formats (B10G11R11
// HDR colour, D32 depth; work/assets/native/engine-frame.md pass 8), bound the way the translated programs read
// (docs/direct/shader-contract.md): per stage an address table of its constant buffers (driver banks c0 / c2 with the
// storage-buffer table and the texture handles, c1 the program's constants, c3 + L the uniform block at location L
// through the program's own location table), the vertex formats and the generics in the push data. Presenting blits
// the colour target into an RGBA8 image and reads it back. Synchronous: each frame is submitted and waited for.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "assets.h"
#include "gpu.h"
#include "model.h"
#include "pool.h"
#include "scene_inputs.h"

namespace hr {

struct TargetDesc {
    uint32_t width = 640, height = 360;
    // (the scene target: the game's HDR colour, RGBA16F (blocks-sky-exposure.md); the presented image: RGBA8 holding sRGB-
    // encoded values, as the game's sRGB window holds them)
    VkFormat color = VK_FORMAT_R16G16B16A16_SFLOAT, depth = VK_FORMAT_D32_SFLOAT;
    VkFormat present = VK_FORMAT_R8G8B8A8_UNORM;
    float clear[4] = {0.02f, 0.02f, 0.03f, 1.0f};
};

struct FrameStats {
    uint64_t vs_invocations = 0, clip_primitives = 0, fs_invocations = 0;   // (pipeline statistics of the last frame)
    uint32_t draws = 0;
};

/// The tonemap's parameters (blocks-sky-exposure.md, the zoo's pin): the colour matrix rows, the bloom exponent, the
/// exposure scale
struct Tonemap {
    float m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    float p = 1, k = 0.125f;
};

/// The presented frame: RGBA8 rows, and per pixel whether a draw wrote its depth (the coverage)
struct Presented {
    std::vector<uint8_t> rgba;
    std::vector<uint8_t> covered;   // (1: the depth differs from the cleared depth)
    std::vector<float> depth;
    size_t covered_pixels = 0;
};

class Renderer {
public:
    bool create(Device& dev, const TargetDesc& t, std::string& error);
    void destroy();
    Pool& pool() { return pool_; }
    ProgramCache& programs() { return programs_; }

    /// One frame of the models' draws
    bool render(const std::vector<const GpuModel*>& models, SceneInputs& scene, FrameStats& st, std::string& error);
    /// The last frame tonemapped into the presented image (the stand-in tonemap, shaders/tonemap.comp) and read back
    bool present(const Tonemap& tm, Presented& out, std::string& error);
    const TargetDesc& target() const { return t_; }

private:
    Device* dev_ = nullptr;
    Pool pool_;
    ProgramCache programs_;
    uint32_t frame_ = 0;
    float clear_depth_ = 1.0f;
    TargetDesc t_;
    Image color_, depth_, present_;
    VkImageView color_view_ = VK_NULL_HANDLE, depth_view_ = VK_NULL_HANDLE;
    Buffer arena_, readback_, depth_readback_;
    uint64_t arena_guest_ = 0;   // (the arena's guest range in the window table: storage buffers live in it)
    Image neutral_[(int)Neutral::Count], neutral3d_[(int)Neutral::Count];
    int neutral_id_[(int)Neutral::Count] = {};
    VkQueryPool query_ = VK_NULL_HANDLE;
    VkShaderEXT tonemap_ = VK_NULL_HANDLE;
    int color_id_ = -1, present_id_ = -1;   // (the scene target as a texture, the presented image as a storage image)
    bool targets_fresh_ = true;
};

}  // namespace hr
