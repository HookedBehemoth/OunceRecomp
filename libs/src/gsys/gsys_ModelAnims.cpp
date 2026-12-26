#include "gsys/gsys_ModelAnims.h"

#include <new>

#include "engine/engine_Calls.h"
#include "gsys/gsys_ModelUnit.h"

namespace gsys {

namespace {

constexpr s32 ObjAlignment = 8;
constexpr s32 SkeletalMemoryAlignment = 0x10;
constexpr s32 AnimMemoryAlignment = 8;
/// The latest random start
constexpr f32 StartFrameMax = 3600.0f;

/// One of the controller's lists
struct AnimList {
    s32& rCount;
    s32& rCapacity;
    AnimItem**& rppItems;

    void Allocate(s32 capacity, sead::Heap* pHeap) {
        if (capacity < 1) return;
        auto** pp = static_cast<AnimItem**>(engine::heap_alloc(sizeof(AnimItem*) * static_cast<u64>(capacity), pHeap, ObjAlignment));
        if (pp == nullptr) return;
        rppItems = pp;
        rCount = 0;
        rCapacity = capacity;
    }
    void PushBack(AnimItem* pItem) {
        if (rCount < rCapacity) rppItems[rCount++] = pItem;
    }
};

void StartAnim(nn::g3d::ModelAnimObj& anim, bool random) {
    if (!random) return;
    nn::g3d::AnimFrameCtrl& frame = anim.GetFrameCtrl();
    const f32 end = frame.GetEndFrame();
    frame.SetFrame((end > StartFrameMax ? StartFrameMax : end) * engine::s_pRandom->GetF32());
}

/// A file's animation on the model
template <class T, class Res>
T* MakeAnim(typename T::InitializeArgument& arg, u32 fileFlags, const Res& file, nn::g3d::ModelObj& obj, s32 memoryAlignment,
            sead::Heap* pHeap) {
    T* pAnim = new (engine::heap_alloc(sizeof(T), pHeap, ObjAlignment)) T;
    arg.contextAllowed = (fileFlags & nn::g3d::AnimFileFlag::Baked) == 0;
    arg.CalculateMemorySize();
    pAnim->Initialize(arg, engine::heap_alloc(arg.layout.size, pHeap, memoryAlignment));
    pAnim->SetResource(file);
    pAnim->BindModel(obj);
    return pAnim;
}

}  // namespace

void BindModelAutoAnims(AnimController* pController, const ModelAutoAnims* pAnims, ModelUnit* pUnit, sead::Heap* pHeap) {
    AnimController& controller = *pController;
    const ModelAutoAnims& anims = *pAnims;
    nn::g3d::ModelObj& obj = pUnit->GetModelObj();
    const nn::g3d::ResModel& res = *obj.GetResource();
    AnimList skeletal{controller.list0Count, controller.list0Capacity, controller.ppList0};
    AnimList material{controller.list1Count, controller.list1Capacity, controller.ppList1};
    AnimList boneVisibility{controller.list2Count, controller.list2Capacity, controller.ppList2};
    skeletal.Allocate(anims.skeletal.count, pHeap);
    material.Allocate(anims.material.count, pHeap);
    boneVisibility.Allocate(anims.boneVisibility.count, pHeap);
    controller.pOwner = pUnit;

    u32 index = 0;
    for (s32 i = 0; i < anims.skeletal.count; ++i, ++index) {
        const nn::g3d::ResSkeletalAnim& file = *anims.skeletal.ppFiles[i];
        nn::g3d::SkeletalAnimObj::InitializeArgument arg;
        arg.boneCount = res.pSkeleton->boneCount;
        arg.boneAnimCount = file.boneAnimCount;
        arg.curveCount = file.curveCount < 0 ? -1 : file.curveCount;
        auto* pAnim = MakeAnim<nn::g3d::SkeletalAnimObj>(arg, file.flags, file, obj, SkeletalMemoryAlignment, pHeap);
        StartAnim(*pAnim, anims.GetStart(index) == ModelAutoAnims::StartRandom);
        skeletal.PushBack(pAnim);
    }
    for (s32 i = 0; i < anims.material.count; ++i, ++index) {
        const nn::g3d::ResMaterialAnim& file = *anims.material.ppFiles[i];
        nn::g3d::MaterialAnimObj::InitializeArgument arg;
        arg.materialCount = res.materialCount;
        arg.materialAnimCount = file.materialAnimCount;
        arg.subBindCount = file.paramAnimCount + file.patternAnimCount;
        arg.textureCount = file.textureCount;
        arg.curveCount = file.curveCount;
        auto* pAnim = MakeAnim<nn::g3d::MaterialAnimObj>(arg, file.flags, file, obj, AnimMemoryAlignment, pHeap);
        StartAnim(*pAnim, anims.GetStart(index) != 0);   // (any value)
        material.PushBack(pAnim);
    }
    for (s32 i = 0; i < anims.boneVisibility.count; ++i, ++index) {
        const nn::g3d::ResBoneVisibilityAnim& file = *anims.boneVisibility.ppFiles[i];
        nn::g3d::BoneVisibilityAnimObj::InitializeArgument arg;
        arg.boneCount = res.pSkeleton->boneCount;
        arg.animCount = file.animCount;
        arg.curveCount = file.curveCount;
        auto* pAnim = MakeAnim<nn::g3d::BoneVisibilityAnimObj>(arg, file.flags, file, obj, AnimMemoryAlignment, pHeap);
        StartAnim(*pAnim, anims.GetStart(index) == ModelAutoAnims::StartRandom);
        boneVisibility.PushBack(pAnim);
    }
    StepAnimController(pController, pUnit, 0.0f);   // (no time passes)
}

}  // namespace gsys
