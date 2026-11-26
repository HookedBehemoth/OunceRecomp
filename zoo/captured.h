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

/// The captured_blocks.py file: per line "inst label c4hex c5hex"
bool load_captured_draws(const std::string& path, std::map<std::pair<uint32_t, std::string>, hr::BlankScene::CapturedDraw>& out,
                         std::string& error);

/// STOPGAP(foliage-ctx), STOPGAP(foliage-blocks): until the foliage's blocks are derived from files, from a capture run's blockdump (work/oot/runs/<run>:
/// blockdump.tsv / .bin) the foliage draw list's uniform buffers (the first dispatch binding a 0x180-byte u1, UboBindless:
/// its u0 UboCtx, u2 and u3 the ShootLeaf / ShootBranch parameters) and the moss draws' parameters (the first task+mesh
/// draw's mesh-stage u6 of 0x4800 bytes); STOPGAP(forest-params): the forest draws' 0x5400 block (the first task+mesh
/// draw's mesh-stage u6 of 0x5400 bytes). A block not in the capture is left empty; false: no blockdump
bool load_captured_foliage(const std::string& run_dir, std::vector<uint8_t>& ctx, std::vector<uint8_t>& u2, std::vector<uint8_t>& u3,
                           std::vector<uint8_t>& moss_params, std::vector<uint8_t>& forest_params, std::vector<std::string>& notes,
                           std::string& error);
/// STOPGAP(foliage-blocks) likewise for Undergrowth4: the mesh draws' storage and blocks by their (unique) size in the
/// capture's mesh draws: the SsboNodeTree pool (0x8bfc0; its files' slot order is not traced), the leaf / stalk draws'
/// 0xa280 and 0x4000 blocks, the flower draws' 0x6000 block. A block not in the capture is left empty
void load_captured_foliage_leaf(const std::string& run_dir, std::vector<uint8_t>& node_pool, std::vector<uint8_t>& a280, std::vector<uint8_t>& b4000,
                                std::vector<uint8_t>& c6000, std::vector<std::string>& notes);

}  // namespace zoo
