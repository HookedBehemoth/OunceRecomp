// The skeletal poses hr computes itself: libs' nn::g3d::SkeletalAnimObj on the game's animation files and frames.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>

namespace nn::g3d {
class SkeletalAnimObj;
class SkeletonObj;
struct BoneBillboardState;
}  // namespace nn::g3d

namespace hr {

/// One object of hr's own per animation object of the game. The game hands over the file, the frame, the skeleton's resource
/// and which bones are held still; the bind and the pose are libs'. The game's own bone records are only compared.
class AnimPoses {
public:
    AnimPoses();
    ~AnimPoses();

    using Record = std::function<void(uint32_t bone, const nn::g3d::BoneBillboardState& state)>;
    /// The pose of an animation the game has just applied to a skeleton (any thread; the objects are the game's, live for the
    /// call). False: not one hr computes (a retargeted or mirrored one), the caller takes the game's records.
    bool compute(const nn::g3d::SkeletalAnimObj& anim, const nn::g3d::SkeletonObj& skeleton, const Record& record);
    /// The counts so far, one line
    std::string report() const;

private:
    struct Object;
    struct Shard {
        std::mutex lock;
        std::map<const void*, std::unique_ptr<Object>> objects;
    };
    static constexpr size_t kShards = 32;
    Shard shards_[kShards];
    std::atomic<uint64_t> poses_{0}, fallback_{0}, binds_{0}, bind_differs_{0}, same_{0}, near_{0}, differ_{0};
};

}  // namespace hr
