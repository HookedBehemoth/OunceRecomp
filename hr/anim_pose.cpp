#include "anim_pose.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <vector>

#include "nn/g3d/g3d_AnimObj.h"
#include "nn/g3d/g3d_ModelObj.h"
#include "nn/g3d/g3d_SkeletalAnimBlender.h"
#include "nn/g3d/g3d_SkeletonObj.h"

/// Not reached: hr makes no draw state of the game's shapes with libs
namespace nn::g3d {
void ReleaseShapeHandle(s32*) { std::abort(); }
}  // namespace nn::g3d

namespace hr {

struct AnimPoses::Object {
    nn::g3d::SkeletalAnimObj anim;
    nn::g3d::SkeletonObj skeleton;
    const nn::g3d::ResSkeletalAnim* file = nullptr;
    const nn::g3d::ResSkeleton* resource = nullptr;
    const nn::g3d::ResSkeleton* made_for = nullptr;   // (a retargeted animation's)
    uint32_t mode = 0;                                // (SkeletalAnimObj::GetRetargetMode)
    std::vector<uint64_t> memory;
    std::vector<nn::g3d::BoneBillboardState> locals;

    void make(const nn::g3d::ResSkeletalAnim& f, const nn::g3d::ResSkeleton& r, const nn::g3d::ResSkeleton* other, uint32_t retarget_mode) {
        file = &f, resource = &r, made_for = other, mode = retarget_mode;
        nn::g3d::SkeletalAnimObj::InitializeArgument arg;
        arg.boneCount = r.boneCount;
        arg.boneAnimCount = f.boneAnimCount;
        arg.curveCount = f.curveCount;
        arg.contextAllowed = true;
        arg.retarget = other != nullptr;
        arg.CalculateMemorySize();
        memory.assign((arg.layout.size + 7) / 8 + 2, 0);
        void* p = memory.data();
        if (reinterpret_cast<uintptr_t>(p) & 15) p = memory.data() + 1;   // (16 byte aligned)
        anim.Initialize(arg, p);
        anim.SetResource(f);
        locals.assign(r.boneCount, {});
        skeleton.Initialize(&r, nullptr, r.pBones, locals.data());
        nn::g3d::SkeletalAnimObj::BindArgument bind;
        bind.pSkeleton = &r, bind.pMadeFor = other, bind.isRetargeted = other != nullptr;
        bind.isMirrored = (mode & 2) != 0;
        anim.Bind(bind);
    }
};

AnimPoses::AnimPoses() = default;
AnimPoses::~AnimPoses() = default;

namespace {

/// Every bone it drives is the same as in the game's table (its bits that hold a bone still apart)
bool same_bind(const nn::g3d::AnimBindTable& a, const nn::g3d::AnimBindTable& b) {
    for (uint32_t i = 0; i < a.animCount; i++)
        if (a.GetTarget(i) != b.GetTarget(i)) return false;
    return true;
}

/// The results of an animation before the game's callback
struct Before {
    const void* anim = nullptr;
    std::vector<nn::g3d::BoneAnimResult> results;
};
thread_local Before t_before;

/// 0 the same words, 1 the same up to rounding, 2 not the same
int compare(const nn::g3d::BoneBillboardState& a, const nn::g3d::BoneBillboardState& b) {
    if (((a.flags ^ b.flags) & nn::g3d::ResBoneAnim::TransformMask) != 0) return 2;
    float x[20], y[20];
    std::memcpy(x, &a.scale, sizeof x), std::memcpy(y, &b.scale, sizeof y);
    if (!std::memcmp(x, y, sizeof x)) return 0;
    for (int i = 0; i < 20; i++)
        if (!(std::fabs(x[i] - y[i]) <= 1e-4f * std::fmax(1.0f, std::fmax(std::fabs(x[i]), std::fabs(y[i]))))) return 2;
    return 1;
}

}  // namespace

AnimPoses::Shard& AnimPoses::shard(const nn::g3d::SkeletalAnimObj& anim) { return shards_[(reinterpret_cast<uintptr_t>(&anim) >> 5) % kShards]; }

AnimPoses::Object* AnimPoses::prepare(Shard& shard, const nn::g3d::SkeletalAnimObj& game, const nn::g3d::ResSkeleton* resource) {
    const nn::g3d::ResSkeletalAnim* file = game.GetResource();
    const nn::g3d::AnimBindTable& bind = game.GetBind();
    if (!file || !resource || !game.pParam || bind.animCount != file->boneAnimCount) return nullptr;

    const uint32_t mode = game.GetRetargetMode();
    const nn::g3d::ResSkeleton* other = nullptr;
    if (mode & 1) {   // (another skeleton's animation)
        const auto it = shard.made_for.find(&game);
        if (it == shard.made_for.end() || !it->second || it->second == resource) return nullptr;
        other = it->second;
        retargeted_++;
    }
    if (mode & 2) {
        if (!resource->pMirrorBones || (other && !other->pMirrorBones)) return nullptr;
        mirrored_++;
    }

    std::unique_ptr<Object>& object = shard.objects[&game];
    const bool isNew = !object || object->file != file || object->resource != resource || object->made_for != other || object->mode != mode;
    if (isNew) object = std::make_unique<Object>();
    // (also bound again when the game's bones are others: its memory can hold another file or skeleton by now)
    if (isNew || !same_bind(object->anim.GetBind(), bind)) {
        object->make(*file, *resource, other, mode);
        binds_++;
        if (!same_bind(object->anim.GetBind(), bind)) bind_differs_++;
    }

    nn::g3d::AnimBindTable& own = object->anim.GetBind();
    for (uint32_t i = 0; i < own.animCount; i++) own.SetHeld(i, bind.IsCalculated(i), bind.IsApplied(i));
    object->anim.GetFrameCtrl().value = game.pParam->value;
    return object.get();
}

void AnimPoses::hand_over(Kind kind, uint32_t bone, nn::g3d::BoneBillboardState state, const nn::g3d::BoneBillboardState& game, const Record& record) {
    constexpr uint32_t kTransform = nn::g3d::ResBoneAnim::TransformMask;
    state.flags = (state.flags & kTransform) | (game.flags & ~kTransform);   // (how it faces the camera is not the animation's)
    const int c = compare(state, game);
    if ((c == 0 ? same_ : c == 1 ? near_ : differ_)[kind]++ < 4 && c == 2) {
        const auto row = [](const char* who, const nn::g3d::BoneBillboardState& s) {
            std::fprintf(stderr, "  %s flags %#x scale %g %g %g translation %g %g %g rotation %g %g %g | %g %g %g | %g %g %g\n", who, s.flags, s.scale.x, s.scale.y,
                         s.scale.z, s.translation.x, s.translation.y, s.translation.z, s.rotation[0].x, s.rotation[0].y, s.rotation[0].z,
                         s.rotation[1].x, s.rotation[1].y, s.rotation[1].z, s.rotation[2].x, s.rotation[2].y, s.rotation[2].z);
        };
        std::fprintf(stderr, "hr poses: kind %d bone %u differs\n", kind, bone);
        row("hr  ", state), row("game", game);
    }
    record(bone, state);
}

void AnimPoses::bind(const nn::g3d::SkeletalAnimObj& anim, const nn::g3d::ResSkeleton* pMadeFor) {
    Shard& s = shard(anim);
    std::lock_guard<std::mutex> l(s.lock);
    s.made_for[&anim] = pMadeFor;
}

void AnimPoses::callback(const nn::g3d::SkeletalAnimObj& game) {
    callbacks_++;
    const uint32_t n = game.GetBind().animCount;
    t_before.anim = &game;
    t_before.results.assign(&game.GetResult(0), &game.GetResult(0) + n);
}

bool AnimPoses::compute(const nn::g3d::SkeletalAnimObj& game, const nn::g3d::SkeletonObj& skeleton, const Record& record) {
    Shard& s = shard(game);
    std::lock_guard<std::mutex> l(s.lock);
    Object* object = prepare(s, game, skeleton.GetResource());
    const bool has_callback = t_before.anim == &game;
    t_before.anim = nullptr;
    if (!object) return fallback_++, false;
    object->anim.Calculate();
    nn::g3d::AnimBindTable& own = object->anim.GetBind();
    if (has_callback && t_before.results.size() == own.animCount)
        for (uint32_t i = 0; i < own.animCount; i++)
            if (std::memcmp(&t_before.results[i], &game.GetResult(i), sizeof(nn::g3d::BoneAnimResult)) != 0)
                object->anim.GetResult(i) = game.GetResult(i), changed_++;
    object->anim.ApplyTo(object->skeleton);
    poses_++;
    for (uint32_t i = 0; i < own.animCount; i++) {
        const uint32_t bone = own.GetTarget(i);
        if (own.IsApplied(i) && bone < object->locals.size()) hand_over(static_cast<Kind>(object->mode), bone, object->locals[bone], skeleton.GetLocal(bone), record);
    }
    return true;
}

// ---- mixed poses

struct AnimPoses::Blend {
    const nn::g3d::SkeletalAnimBlender* game = nullptr;   // the mix being made
    bool ok = false;                                      // all of it is hr's
    nn::g3d::SkeletalAnimBlender blender;
    std::vector<nn::g3d::BlendedBone> bones;
    std::vector<nn::g3d::BlendedBone> before;   // the game's mix before its callback
    /// The animation being added, held until the game has told the bones' weights
    struct Pending {
        const nn::g3d::SkeletalAnimObj* anim = nullptr;
        const nn::g3d::SkeletalAnimObj* reference = nullptr;
        float weight = 0;
    } pending;
    /// The bones' weights as the game's callback changed them
    struct Weights : nn::g3d::BlendWeightCallback {
        std::map<int32_t, float> bones;
        void Adjust(nn::g3d::BlendWeight& w) override {
            if (const auto it = bones.find(w.bone); it != bones.end()) w.weight = it->second;
        }
    } weights;
};

AnimPoses::Blend& AnimPoses::blend() {
    static thread_local Blend b;
    return b;
}

void AnimPoses::blend_clear(const nn::g3d::SkeletalAnimBlender& game) {
    Blend& b = blend();
    b.game = &game, b.ok = true;
    b.before.clear();
    b.pending = {};
    b.weights.bones.clear();
    b.bones.resize(game.GetBoneCount());
    b.blender.Initialize({game.GetBoneCount()}, b.bones.data());
    b.blender.SetCallback(&b.weights);
    b.blender.Clear();
}

void AnimPoses::blend_begin(const nn::g3d::SkeletalAnimBlender& game, bool is_difference, uint32_t rotation_blend) {
    Blend& b = blend();
    if (b.game == &game) b.blender.Begin(is_difference, static_cast<nn::g3d::SkeletalAnimBlender::RotationBlend>(rotation_blend));
}

void AnimPoses::blend_add(const nn::g3d::SkeletalAnimBlender& game, float weight, const nn::g3d::SkeletalAnimObj& anim,
                          const nn::g3d::SkeletalAnimObj* reference) {
    Blend& b = blend();
    if (b.game != &game || !b.ok) return;
    blend_flush();
    if (std::fabs(weight) >= 1e-5f) b.pending = {&anim, reference, weight};
}

void AnimPoses::blend_weight(int32_t bone, float weight) { blend().weights.bones[bone] = weight; }

/// The animation the game has just added
void AnimPoses::blend_flush() {
    Blend& b = blend();
    if (!b.ok || !b.pending.anim) return;
    const nn::g3d::SkeletalAnimObj& anim = *b.pending.anim;
    const nn::g3d::SkeletalAnimObj* reference = b.pending.reference;
    const float weight = b.pending.weight;
    b.pending = {};
    // (both locked in the order of the shards)
    Shard* first = &shard(anim);
    Shard* second = reference ? &shard(*reference) : first;
    if (second < first) std::swap(first, second);
    std::unique_lock<std::mutex> l1(first->lock), l2;
    if (second != first) l2 = std::unique_lock<std::mutex>(second->lock);

    const auto fits = [&](const Object* o) { return o && o->locals.size() <= b.bones.size(); };
    Object* object = prepare(shard(anim), anim, anim.GetSkeleton());
    Object* other = reference ? prepare(shard(*reference), *reference, reference->GetSkeleton()) : nullptr;
    if (!fits(object) || (reference && !fits(other))) {
        b.ok = false;
        return;
    }
    if (reference) {
        differences_++;
        b.blender.AddDifference(weight, object->anim, other->anim);
    } else {
        b.blender.Add(weight, object->anim);
    }
    b.weights.bones.clear();
}

void AnimPoses::blend_end(const nn::g3d::SkeletalAnimBlender& game) {
    Blend& b = blend();
    if (b.game != &game || !b.ok) return;
    blend_flush();
    if (b.ok) b.blender.End();
}

void AnimPoses::blend_callback(const nn::g3d::SkeletalAnimBlender& game) {
    callbacks_++;
    blend().before.assign(game.GetBones(), game.GetBones() + game.GetBoneCount());
}

void AnimPoses::blend_apply(const nn::g3d::SkeletalAnimBlender& game) {
    Blend& b = blend();
    if (b.game != &game || !b.ok || b.before.size() != b.bones.size()) return;
    for (size_t i = 0; i < b.bones.size(); i++)
        if (std::memcmp(&b.before[i], &game.GetBones()[i], sizeof(nn::g3d::BlendedBone)) != 0) b.bones[i] = game.GetBones()[i], changed_++;
}

bool AnimPoses::blend_result(const nn::g3d::SkeletalAnimBlender& game, const nn::g3d::SkeletonObj& skeleton, const Record& record) {
    Blend& b = blend();
    const bool ok = b.game == &game && b.ok && skeleton.GetResource() && skeleton.GetResource()->boneCount == b.bones.size();
    b.game = nullptr;
    if (!ok) return blend_fallback_++, false;
    // (a bone whose mix is no rotation keeps the one it has)
    std::vector<nn::g3d::BoneBillboardState> locals(b.bones.size());
    for (uint32_t i = 0; i < locals.size(); i++) locals[i] = skeleton.GetLocal(i);
    nn::g3d::SkeletonObj own;
    own.Initialize(skeleton.GetResource(), nullptr, skeleton.GetResource()->pBones, locals.data());
    b.blender.ApplyTo(own);
    blends_++;
    for (uint32_t i = 0; i < locals.size(); i++)
        if (std::fabs(b.bones[i].weight) >= 1e-5f) hand_over(kMix, i, locals[i], skeleton.GetLocal(i), record);
    return true;
}

std::string AnimPoses::report() const {
    char s[900];
    std::snprintf(s, sizeof s,
                  "hr poses: %llu animations computed by libs, %llu left to the game; %llu for another skeleton, %llu mirrored; %llu mixes computed, %llu left to "
                  "the game, %llu differences added; bound %llu times (%llu unlike the game's); %llu game callbacks, %llu bones changed by them; bone "
                  "records against the game's (same / near / differ): plain %llu / %llu / %llu, another skeleton's %llu / %llu / %llu, mirrored %llu / %llu / %llu, "
                  "mixed %llu / %llu / %llu",
                  (unsigned long long)poses_, (unsigned long long)fallback_, (unsigned long long)retargeted_, (unsigned long long)mirrored_, (unsigned long long)blends_, (unsigned long long)blend_fallback_,
                  (unsigned long long)differences_, (unsigned long long)binds_, (unsigned long long)bind_differs_, (unsigned long long)callbacks_,
                  (unsigned long long)changed_, (unsigned long long)same_[0], (unsigned long long)near_[0], (unsigned long long)differ_[0],
                  (unsigned long long)same_[1], (unsigned long long)near_[1], (unsigned long long)differ_[1], (unsigned long long)(same_[2] + same_[3]),
                  (unsigned long long)(near_[2] + near_[3]), (unsigned long long)(differ_[2] + differ_[3]), (unsigned long long)same_[4],
                  (unsigned long long)near_[4], (unsigned long long)differ_[4]);
    return s;
}

}  // namespace hr
