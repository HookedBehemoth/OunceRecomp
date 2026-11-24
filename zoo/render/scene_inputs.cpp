// The placeholder scene inputs (scene_inputs.h). PLACEHOLDER: every byte here is a stand-in for what the engine writes.
#include "scene_inputs.h"

#include <algorithm>
#include <cstring>

namespace hr {

void PlaceholderScene::block(const std::string&, const DrawContext&, std::vector<uint8_t>&) {
    // (PLACEHOLDER: zero-filled; the camera, view, environment, shape and skeleton layouts are not known yet)
}

size_t PlaceholderScene::block_size(const std::string& name, size_t declared) {
    // (the sizes the game binds, docs/graphics/pass-manifest.md: some are larger than the archive declares)
    static const struct { const char* name; size_t bound; } kBound[] = {
        {"gsys_context", 13568}, {"gsys_environment", 16960}, {"gsys_skeleton", 13440}, {"gsys_shape", 256},
        {"gsys_scene_material", 240}};
    for (const auto& b : kBound)
        if (name == b.name) return std::max(b.bound, declared);
    return std::max<size_t>(declared, 256);
}

void PlaceholderScene::storage(const std::string&, std::vector<uint8_t>&) {
    // (PLACEHOLDER: zero-filled)
}

size_t PlaceholderScene::storage_size(const std::string&) { return 64 * 1024; }

Neutral PlaceholderScene::system_texture(const std::string&) {
    return Neutral::White;   // (PLACEHOLDER: the G-buffer, shadow, projection and cube-map textures)
}

}  // namespace hr
