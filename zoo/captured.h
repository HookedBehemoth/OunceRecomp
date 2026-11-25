// Substitution inputs from a capture of the game (the zoo's --scene A/B switches): the system textures a debug.texdump
// capture holds (--captured-systex DIR: DIR/systex.tsv from work/handover/tools/systex_map.py, the img<id>.bin files the
// renderer's texdump wrote), and the game's per-draw c4 / c5 bytes matched to the zoo's draws (--captured-shape,
// --captured-material: a file from work/handover/tools/captured_blocks.py). Nothing here is part of the renderer
// library: a capture is a test input, not a scene input the zoo computes.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "render/assets.h"
#include "render/gpu.h"
#include "render/pool.h"
#include "render/scene_inputs.h"

namespace zoo {

class CapturedTextures {
public:
    /// Every sampler name of DIR/systex.tsv (its first row) as an image in the pools with the captured sampler state:
    /// handles by sampler name. A row naming an asset ("asset:NAME") loads NAME from the prepared store
    bool load(hr::Device& dev, hr::Pool& pool, hr::Assets& assets, const std::string& dir, std::map<std::string, uint32_t>& handles,
              std::vector<std::string>& notes, std::string& error);
    void unload();
    ~CapturedTextures() { unload(); }

private:
    hr::Device* dev_ = nullptr;
    hr::Pool* pool_ = nullptr;
    struct Tex {
        hr::Image image, flat;   // (flat: a 1x1 2D twin a 3D image's id holds for its 2D views)
        int id = -1;
    };
    std::vector<Tex> tex_;
    std::map<std::string, int> by_file_;   // (an image file loaded once, shared by sampler names)
};

/// STOPGAP until the zoo renders the sky LUT pass (sky.md): the main view's sky LUT (LUT set 1, 256x256 RGBA16F) from a
/// capture run's texdump (work/oot/runs/<run>): the image the run's first sky_analyze dispatch (499dbfd0721d2858)
/// samples, found by its drawlog line in log.txt, as RGBA floats (row 0 first). image: its texdump id
bool load_capture_sky_lut(const std::string& run_dir, std::vector<float>& rgba, int& width, int& height, int& image, std::string& error);

/// The captured_blocks.py file: per line "inst label c4hex c5hex"
bool load_captured_draws(const std::string& path, std::map<std::pair<uint32_t, std::string>, hr::BlankScene::CapturedDraw>& out,
                         std::string& error);

/// STOPGAP until the foliage's blocks are derived (foliage.md 10): from a capture run's blockdump (work/oot/runs/<run>:
/// blockdump.tsv / .bin) the foliage draw list's uniform buffers (the first dispatch binding a 0x180-byte u1, UboBindless:
/// its u0 UboCtx, u2 and u3 the ShootLeaf / ShootBranch parameters) and the moss draws' parameters (the first task+mesh
/// draw's mesh-stage u6 of 0x4800 bytes). A block not in the capture is left empty; false: no blockdump
bool load_captured_foliage(const std::string& run_dir, std::vector<uint8_t>& ctx, std::vector<uint8_t>& u2, std::vector<uint8_t>& u3,
                           std::vector<uint8_t>& moss_params, std::vector<std::string>& notes, std::string& error);

}  // namespace zoo
