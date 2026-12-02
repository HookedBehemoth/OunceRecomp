#include "anim_pose.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "nn/g3d/g3d_AnimObj.h"
#include "nn/g3d/g3d_ModelObj.h"
#include "nn/g3d/g3d_SkeletonObj.h"

/// Not reached: hr makes no draw state of the game's shapes with libs
namespace nn::g3d {
void ReleaseShapeHandle(s32*) { std::abort(); }
}  // namespace nn::g3d

namespace hr {

struct AnimPoses::Object {
    nn::g3d::SkeletalAnimObj anim;
    nn::g3d::SkeletonObj skeleton;
    nn::g3d::ResModel model{};
    const nn::g3d::ResSkeletalAnim* file = nullptr;
    const nn::g3d::ResSkeleton* resource = nullptr;
    std::vector<uint64_t> memory;
    std::vector<nn::g3d::BoneBillboardState> locals;

    void make(const nn::g3d::ResSkeletalAnim& f, const nn::g3d::ResSkeleton& r) {
        file = &f, resource = &r;
        nn::g3d::SkeletalAnimObj::InitializeArgument arg;
        arg.boneCount = r.boneCount;
        arg.boneAnimCount = f.boneAnimCount;
        arg.curveCount = f.curveCount;
        arg.contextAllowed = true;
        arg.CalculateMemorySize();
        memory.assign((arg.layout.size + 7) / 8 + 2, 0);
        void* p = memory.data();
        if (reinterpret_cast<uintptr_t>(p) & 15) p = memory.data() + 1;   // (16 byte aligned)
        anim.Initialize(arg, p);
        anim.SetResource(f);
        locals.assign(r.boneCount, {});
        skeleton.Initialize(&r, nullptr, r.pBones, locals.data());
        model.pSkeleton = &r;
        anim.Bind(model);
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

bool AnimPoses::compute(const nn::g3d::SkeletalAnimObj& game, const nn::g3d::SkeletonObj& skeleton, const Record& record) {
    const nn::g3d::ResSkeletalAnim* file = game.GetResource();
    const nn::g3d::ResSkeleton* resource = skeleton.GetResource();
    const nn::g3d::AnimBindTable& bind = game.GetBind();
    if (!file || !resource || !game.pParam || game.GetRetargetMode() != 0 || bind.animCount != file->boneAnimCount) return fallback_++, false;

    Shard& shard = shards_[(reinterpret_cast<uintptr_t>(&game) >> 5) % kShards];
    std::lock_guard<std::mutex> l(shard.lock);
    std::unique_ptr<Object>& object = shard.objects[&game];
    const bool isNew = !object || object->file != file || object->resource != resource;
    if (isNew) object = std::make_unique<Object>();
    // (also bound again when the game's bones are others: its memory can hold another file or skeleton by now)
    if (isNew || !same_bind(object->anim.GetBind(), bind)) {
        object->make(*file, *resource);
        binds_++;
        if (!same_bind(object->anim.GetBind(), bind)) bind_differs_++;
    }

    nn::g3d::AnimBindTable& own = object->anim.GetBind();
    for (uint32_t i = 0; i < own.animCount; i++) own.SetHeld(i, bind.IsCalculated(i), bind.IsApplied(i));
    object->anim.GetFrameCtrl().value = game.pParam->value;
    object->anim.Calculate();
    object->anim.ApplyTo(object->skeleton);
    poses_++;
    for (uint32_t i = 0; i < own.animCount; i++) {
        const uint32_t bone = own.GetTarget(i);
        if (!own.IsApplied(i) || bone >= object->locals.size()) continue;
        const int c = compare(object->locals[bone], skeleton.GetLocal(bone));
        (c == 0 ? same_ : c == 1 ? near_ : differ_)++;
        record(bone, object->locals[bone]);
    }
    return true;
}

std::string AnimPoses::report() const {
    char s[320];
    std::snprintf(s, sizeof s,
                  "hr poses: %llu animations computed by libs, %llu left to the game (retargeted or mirrored); bound %llu times (%llu unlike the "
                  "game's); bone records against the game's: %llu same, %llu near, %llu differ",
                  (unsigned long long)poses_, (unsigned long long)fallback_, (unsigned long long)binds_, (unsigned long long)bind_differs_,
                  (unsigned long long)same_, (unsigned long long)near_, (unsigned long long)differ_);
    return s;
}

}  // namespace hr
