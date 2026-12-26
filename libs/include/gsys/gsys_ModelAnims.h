#pragma once

#include "gsys/gsys_ShapeCull.h"
#include "nn/g3d/g3d_AnimObj.h"
#include "sead/sead_Random.h"

namespace gsys {

/// A list of a model file's animations
template <class T>
struct AnimFileList {
    s32 count = 0;                   // +0x00
    s32 capacity = 0;                // +0x04
    const T* const* ppFiles = nullptr;   // +0x08
    u8 storage[0x100] = {};          // +0x10
};

/// The animations a model file's units play by themselves
struct ModelAutoAnims {
    static constexpr s32 AnimMax = 0x60;
    static constexpr u8 StartRandom = 1;

    AnimFileList<nn::g3d::ResSkeletalAnim> skeletal;               // +0x000
    AnimFileList<nn::g3d::ResMaterialAnim> material;               // +0x110
    AnimFileList<nn::g3d::ResBoneVisibilityAnim> boneVisibility;   // +0x220
    u8 start[AnimMax] = {};                                        // +0x330: per animation, of the three lists in order
    s32 count = 0;                                                 // +0x390

    /// (an animation past the last one starts as the first)
    u8 GetStart(u32 index) const { return start[index < AnimMax ? index : 0]; }
};
static_assert(NN_OFFSETOF(ModelAutoAnims, material) == 0x110);
static_assert(NN_OFFSETOF(ModelAutoAnims, boneVisibility) == 0x220);
static_assert(NN_OFFSETOF(ModelAutoAnims, start) == 0x330);
static_assert(NN_OFFSETOF(ModelAutoAnims, count) == 0x390);

/// The generator of the random start frames
sead::Random& GetAnimRandom();

/// gsys::BindModelAutoAnimsOfGame: makes the file's animations, puts them on the model and shows their first frame
void BindModelAutoAnims(AnimController& controller, const ModelAutoAnims& anims, ModelUnit& model, nn::g3d::ModelObj& obj,
                        const nn::g3d::ResModel& res, void* pHeap);

}  // namespace gsys
