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
    // (the scene target: the game's HDR colour, RGBA16F; the tonemap's target RGBA16F; the presented image the window's
    // sRGB RGBA8 (blocks-sky-exposure.md: NVN format 43, sRGB, I))
    VkFormat color = VK_FORMAT_R16G16B16A16_SFLOAT, depth = VK_FORMAT_D32_SFLOAT, tonemapped = VK_FORMAT_R16G16B16A16_SFLOAT;
    VkFormat present = VK_FORMAT_R8G8B8A8_SRGB;
    float clear[4] = {0.02f, 0.02f, 0.03f, 1.0f};
};

struct FrameStats {
    uint64_t vs_invocations = 0, clip_primitives = 0, fs_invocations = 0;   // (pipeline statistics of the last frame)
    uint32_t draws = 0, translucent = 0;
    uint64_t arena_bytes = 0;   // (the frame's arena use, of Renderer::arena_capacity())
    uint64_t arena_shared = 0;  // (the bytes the frame's identical uniform blocks and storage buffers did not take again)
};

/// The tonemap's parameters (blocks-sky-exposure.md, the zoo's pin): the colour matrix rows, the bloom exponent, the
/// exposure scale (hdr_compose's HdrComposeParam: cColorTransformRow0..2, cBaseParam .y p, .z k)
struct Tonemap {
    float m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    float p = 1, k = 1;
    bool standin = false;   // (also run the stand-in, shaders/tonemap.comp, and compare: the zoo's --standin)
};

/// The presented frame: the game's tonemap and present programs' RGBA8 (sRGB-encoded) rows; per pixel whether a draw
/// wrote its depth (the coverage); and the stand-in tonemap's frame (shaders/tonemap.comp), for a cross-check
struct Presented {
    std::vector<uint8_t> rgba;
    std::vector<uint8_t> covered;   // (1: the depth differs from the cleared depth)
    std::vector<float> depth;
    size_t covered_pixels = 0;
    std::vector<uint8_t> standin;
    size_t standin_differ = 0;   // (colour bytes where the stand-in differs from the game's programs)
    int standin_max = 0;         // (the largest difference)
};

/// A model placed in the world: its draws' world matrices and skeleton palette are this matrix times the model's own
/// (bind pose, model world = identity)
struct Instance {
    const GpuModel* model = nullptr;
    float world[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};   // (3x4 rows)
};

/// What a frame's draws bound, per draw (the zoo's --dump-draws): for a numeric comparison with a capture's block dump
struct DrawRecord {
    std::string model, label;
    uint32_t instance = 0, program = 0;
    uint64_t vs_key = 0, fs_key = 0;
    bool translucent = false;
    float world[12] = {};
    struct Block {
        int stage = 0;       // (0 vertex, 1 fragment)
        uint32_t bank = 0;   // (c3 + location)
        std::string name;
        std::vector<uint8_t> bytes;
    };
    std::vector<Block> blocks;
    struct Tex {
        int stage = 0;
        uint32_t location = 0;
        std::string sampler, desc;   // (desc: the material texture's, or "system <neutral>" / "neutral <kind>")
    };
    std::vector<Tex> textures;
    std::vector<std::pair<int, std::string>> storage;   // (stage, name)
    std::string state;   // (cull, depth, blend)
};

class Renderer {
public:
    bool create(Device& dev, const TargetDesc& t, std::string& error);
    /// The game's own tonemap and present programs from the agl archives (blocks-sky-exposure.md, sharcb.md): AglShader's
    /// hdr_compose variation 1920 (code keys 7429ff0f03692b43 / 73320e720a317817) and agl_common's texture copy
    /// (f2f1fee734612e86 / 8a0f095aef5b62f2), translated; checked by their code keys
    bool load_post(Assets& assets, std::string& error);
    void destroy();
    Pool& pool() { return pool_; }
    ProgramCache& programs() { return programs_; }

    /// One frame of the models' draws: the opaque ones, then the translucent ones back to front from the scene's eye
    bool render(const std::vector<const GpuModel*>& models, SceneInputs& scene, FrameStats& st, std::string& error);
    /// The same for placed models (a scene); dump: when given, what each draw bound
    bool render(const std::vector<Instance>& instances, SceneInputs& scene, FrameStats& st, std::string& error,
                std::vector<DrawRecord>* dump = nullptr);
    /// The last frame through the game's tonemap and present programs into the presented image, read back
    bool present(const Tonemap& tm, Presented& out, std::string& error);
    const TargetDesc& target() const { return t_; }

private:
    Device* dev_ = nullptr;
    Pool pool_;
    ProgramCache programs_;
    uint32_t frame_ = 0;
    float clear_depth_ = 1.0f;
    TargetDesc t_;
    Image color_, depth_, tonemapped_, present_, standin_;
    // (gsys_color_buffer, which the renderer makes itself: the opaque draws' colour at half size, copied before the
    // translucent ones (the game's is the previous frame's whole scene at 960x540, render_buffer_color; texdump2_sage))
    Image half_;
    int half_id_ = -1;
    VkImageView color_view_ = VK_NULL_HANDLE, depth_view_ = VK_NULL_HANDLE, tonemapped_view_ = VK_NULL_HANDLE, present_view_ = VK_NULL_HANDLE;
    Buffer arena_, readback_, depth_readback_, standin_readback_, quad_;
    uint64_t arena_guest_ = 0;   // (the arena's guest range in the window table: storage buffers live in it)
    Image neutral_[(int)Neutral::Count], neutral3d_[(int)Neutral::Count];
    int neutral_id_[(int)Neutral::Count] = {};
    VkQueryPool query_ = VK_NULL_HANDLE;
    VkShaderEXT tonemap_ = VK_NULL_HANDLE;   // (the stand-in)
    Program post_tonemap_, post_present_;
    int color_id_ = -1, tonemapped_id_ = -1, standin_id_ = -1, clamp_sampler_ = 0;
    bool targets_fresh_ = true;
};

}  // namespace hr
