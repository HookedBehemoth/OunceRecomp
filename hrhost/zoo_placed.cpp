// zoo_placed: the zoo's file-derived placements of a scene or sample (zoo/scene.h load_scene, hr/map.h load_map), one
// line each, for the model mirror's comparison (work/handover/tools/integration/mirror_vs_zoo.py): what the map files
// place, against what the game created and showed (hr.mirror's dump). Renders nothing and needs no device.
//   build/zoo/hrhost/zoo_placed [--romfs DIR] SCENE   (SCENE: games/oot/zoo/SCENE.toml or games/oot/zoo/samples/SCENE.toml)
// Output, tab-separated: actor, model file, preactor (0/1), preactor_single (0/1), the world 3x4 rows (12 floats)
#include <cstdio>
#include <string>

#include "hr/romfs.h"
#include "scene.h"

int main(int argc, char** argv) {
    std::string romfs = "work/dump/romfs", scene;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        if (a == "--romfs" && i + 1 < argc) romfs = argv[++i];
        else scene = a;
    }
    if (scene.empty()) return std::fprintf(stderr, "usage: zoo_placed [--romfs DIR] SCENE\n"), 2;
    hr::Romfs fs(romfs);
    if (!fs.ok()) return std::fprintf(stderr, "zoo_placed: %s\n", fs.error().c_str()), 1;
    const std::string path = zoo::scene_path(scene);
    if (path.empty()) return std::fprintf(stderr, "zoo_placed: no scene %s\n", scene.c_str()), 1;
    zoo::SceneDesc desc;
    std::string error;
    if (!zoo::load_scene(fs, path, desc, error)) return std::fprintf(stderr, "zoo_placed: %s\n", error.c_str()), 1;
    for (const hr::Placed& p : desc.placed) {
        std::printf("%s\t%s\t%d\t%d", p.actor.c_str(), p.model.c_str(), p.preactor ? 1 : 0, p.preactor_single ? 1 : 0);
        for (float w : p.world) std::printf("\t%.9g", w);
        std::printf("\n");
    }
    std::fprintf(stderr, "zoo_placed: %s: %zu placed\n", path.c_str(), desc.placed.size());
    return 0;
}
