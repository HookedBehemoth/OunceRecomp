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
class SkeletalAnimBlender;
class SkeletalAnimObj;
class SkeletonObj;
struct BlendedBone;
struct ResSkeleton;
struct BoneAnimResult;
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
    /// call). False: not one hr computes, the caller takes the game's records.
    bool compute(const nn::g3d::SkeletalAnimObj& anim, const nn::g3d::SkeletonObj& skeleton, const Record& record);
    /// The game binds an animation (pMadeFor: the skeleton it was made for, or null)
    void bind(const nn::g3d::SkeletalAnimObj& anim, const nn::g3d::ResSkeleton* pMadeFor);
    /// A callback of the game is about to change the animation's results: what it changes is taken over
    void callback(const nn::g3d::SkeletalAnimObj& anim);

    /// The steps of a mixed pose, each from just before the game's own (one mix at a time per thread)
    void blend_clear(const nn::g3d::SkeletalAnimBlender& game);
    void blend_begin(const nn::g3d::SkeletalAnimBlender& game, bool is_difference, uint32_t rotation_blend);
    void blend_add(const nn::g3d::SkeletalAnimBlender& game, float weight, const nn::g3d::SkeletalAnimObj& anim,
                   const nn::g3d::SkeletalAnimObj* reference);
    /// The weight of a bone in the animation being added, as the game's callback left it
    void blend_weight(int32_t bone, float weight);
    void blend_end(const nn::g3d::SkeletalAnimBlender& game);
    void blend_callback(const nn::g3d::SkeletalAnimBlender& game);
    /// Just before the game's own; what the game's callback changed in its mix is taken over. blend_result: after it
    void blend_apply(const nn::g3d::SkeletalAnimBlender& game);
    bool blend_result(const nn::g3d::SkeletalAnimBlender& game, const nn::g3d::SkeletonObj& skeleton, const Record& record);
    /// The counts so far, one line
    std::string report() const;

private:
    struct Object;
    struct Blend;
    static Blend& blend();
    void blend_flush();
    struct Shard {
        std::mutex lock;
        std::map<const void*, std::unique_ptr<Object>> objects;
        std::map<const void*, const nn::g3d::ResSkeleton*> made_for;   // (by the game's animation)
    };
    static constexpr size_t kShards = 32;
    Shard& shard(const nn::g3d::SkeletalAnimObj& anim);
    /// hr's own object at the game's frame, not calculated yet, or null; the shard is locked
    Object* prepare(Shard& shard, const nn::g3d::SkeletalAnimObj& game, const nn::g3d::ResSkeleton* resource);
    enum Kind { kPlain, kOtherSkeleton, kMirrored, kOtherMirrored, kMix, kKinds };   // (the first four: the retarget mode)
    void hand_over(Kind kind, uint32_t bone, nn::g3d::BoneBillboardState state, const nn::g3d::BoneBillboardState& game, const Record& record);
    Shard shards_[kShards];
    std::atomic<uint64_t> poses_{0}, fallback_{0}, retargeted_{0}, mirrored_{0}, binds_{0}, bind_differs_{0};
    std::atomic<uint64_t> same_[kKinds] = {}, near_[kKinds] = {}, differ_[kKinds] = {};
    std::atomic<uint64_t> blends_{0}, blend_fallback_{0}, differences_{0}, callbacks_{0}, changed_{0};
};

}  // namespace hr
