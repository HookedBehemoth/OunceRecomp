// Scene inputs: what a draw reads that the model's files do not give. The engine fills these in the game (camera and
// view blocks, the environment, the shape's world matrix and the skeleton palette, the engine's storage buffers, the
// system textures such as the G-buffer, shadow maps and cube maps). Their layouts are being recovered
// (docs/graphics/pass-manifest.md, "Layouts not recoverable from reflection"); until then PlaceholderScene gives
// zero-filled blocks and buffers and neutral 1x1 textures. The recovered layouts plug in as another SceneInputs.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hr {

/// The draw a block is asked for
struct DrawContext {
    const std::string* model = nullptr;   // (the model's name)
    uint32_t shape = 0;                   // (its shape index)
};

/// The neutral textures the renderer holds (1x1, readable as 2D, 2D array and cube)
enum class Neutral : uint8_t { White, Black, FlatNormal, Count };

class SceneInputs {
public:
    virtual ~SceneInputs() = default;
    /// The bytes of uniform block `name` that the engine writes (gsys_context, gsys_environment, gsys_scene_material,
    /// gsys_shape, gsys_skeleton, gsys_user*, ...) for a draw. out comes zeroed with the size block_size gave
    virtual void block(const std::string& name, const DrawContext& draw, std::vector<uint8_t>& out) = 0;
    /// The bytes the engine binds for block `name` (at least what the archive declares, `declared`)
    virtual size_t block_size(const std::string& name, size_t declared) = 0;
    /// The bytes of storage buffer `name` (gsys_view_proj_data, gsys_env_obj_data, gsys_user*, ...); out comes zeroed with
    /// the size storage_size gave
    virtual void storage(const std::string& name, std::vector<uint8_t>& out) = 0;
    virtual size_t storage_size(const std::string& name) = 0;
    /// The texture a system sampler (gsys_*) reads
    virtual Neutral system_texture(const std::string& sampler) = 0;
};

/// The placeholder until the layouts are known: every block and storage buffer zero-filled, at the sizes the game binds
/// (pass-manifest.md), every system texture white
class PlaceholderScene final : public SceneInputs {
public:
    void block(const std::string& name, const DrawContext& draw, std::vector<uint8_t>& out) override;
    size_t block_size(const std::string& name, size_t declared) override;
    void storage(const std::string& name, std::vector<uint8_t>& out) override;
    size_t storage_size(const std::string& name) override;
    Neutral system_texture(const std::string& sampler) override;
};

}  // namespace hr
