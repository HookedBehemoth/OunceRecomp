// A zoo scene (--scene NAME): the actors an in-game zoo description places (games/oot/zoo/NAME.toml, the format
// tools/dump/make_zoo.py reads), and the base map's actors it keeps (from the map's Static banc in the romfs), each
// as a model file and a world matrix. For rendering the same scene the game drew in a capture of that overlay.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hr {
class Romfs;
}

namespace zoo {

struct Placed {
    std::string actor;   // (the Gyaml name)
    std::string model;   // (romfs path: Model/<file>.bfres.zs; empty: none found)
    uint64_t hash = 0;   // (the banc's Hash: the bake files' ModelElements Guid "<hash>_0"; 0: none (the description's actors))
    float world[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};   // (3x4 rows: translate x Ry... (see scene.cpp))
};

struct SceneDesc {
    std::string name, base, start;
    std::vector<std::string> keep;
    std::vector<Placed> placed;
    std::vector<std::string> notes;
};

/// Reads games/oot/zoo/<name>.toml (path) and the base map's Static banc (romfs Banc/<base>/<base>_Static.bcett.byml.zs)
bool load_scene(const hr::Romfs& romfs, const std::string& path, SceneDesc& out, std::string& error);

}  // namespace zoo
