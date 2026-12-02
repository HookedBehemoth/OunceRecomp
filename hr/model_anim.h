// The material and bone visibility animations hr computes itself: libs' nn::g3d animation objects on the game's animation
// files and frames, applied to hr's own nn::g3d::ModelObj of each unit.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace nn::g3d {
class BoneVisibilityAnimObj;
class MaterialAnimObj;
class ModelObj;
}  // namespace nn::g3d

namespace hr {

/// The game hands over the animation's file, frame and held parts and the unit's model file. What the engine computes is
/// only a check value (report)
class ModelAnims {
public:
    ModelAnims();
    ~ModelAnims();

    /// An animation the game is about to apply to a unit (any thread; the objects are the game's, live for the call)
    void apply(uint64_t unit, const nn::g3d::MaterialAnimObj& anim, float weight);
    void apply(uint64_t unit, const nn::g3d::BoneVisibilityAnimObj& anim);
    /// The game has applied the same thread's last one: its values against hr's
    void check_applied();
    /// The textures the animations put in place of a unit's own: by (material, sampler) the names
    std::map<std::pair<uint32_t, uint32_t>, std::string> textures(uint64_t unit);
    /// A value the game sets: an animation's value of that parameter gives way to it
    void set_param(uint64_t unit, uint32_t material, uint32_t param, const uint8_t* bytes, uint32_t size);
    void set_bone_visible(uint64_t unit, uint32_t bone, bool visible);
    void set_material_visible(uint64_t unit, uint32_t material, bool visible);
    void reset_material(uint64_t unit, uint32_t material);
    void model_destroyed(uint64_t unit);

    /// The animated parameters' values over a material's values as the game has them
    void overlay_params(uint64_t unit, uint32_t material, std::vector<uint8_t>& store);
    /// The animated parts' visibility over the game's bits
    void overlay_visibility(uint64_t unit, uint32_t* bone_bits, uint32_t bone_count, uint32_t* material_bits, uint32_t material_count);
    /// The present's frame is over
    void next_frame() { frame_++; }
    /// Counts and prints a difference (hr's value, the game's)
    void differ(std::atomic<uint64_t>& count, const std::string& what);
    std::string report() const;

private:
    struct Unit;
    struct MaterialAnim;
    struct BoneAnim;
    struct Shard {
        std::mutex lock;
        std::map<uint64_t, std::unique_ptr<Unit>> units;   // (an animation object belongs to one unit)
    };
    static constexpr size_t kShards = 32;
    Shard& shard(uint64_t unit) { return shards_[(unit >> 5) % kShards]; }
    Unit* find(Shard& s, uint64_t unit);
    Unit* make(Shard& s, uint64_t unit);

    Shard shards_[kShards];
    std::atomic<uint64_t> frame_{1};
    std::atomic<uint64_t> material_anims_{0}, bone_anims_{0}, refused_{0}, patterns_{0}, models_{0}, texture_same_{0}, texture_differ_{0};
    std::atomic<uint64_t> param_same_{0}, param_near_{0}, param_differ_{0}, visible_same_{0}, visible_differ_{0};
};

}  // namespace hr
