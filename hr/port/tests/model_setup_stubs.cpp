// The engine calls the model setup (libs/src/gsys/gsys_ModelSetup.cpp, gsys_ModelItems.cpp) makes and a test does not
// reach: weak, so that a test's own definition is taken. Sources of tests_libs.tsv rows.
#include <cstdlib>

#include "gsys/gsys_ModelItems.h"

#define STUB(...) __attribute__((weak)) __VA_ARGS__ { std::abort(); }
namespace gsys {
STUB(void* AllocSetupMemory(void*, u64, s32))
STUB(void InitModelInstanceHeap(ModelInstanceHeap&, void*, s64, s32))
STUB(void* AllocFromModelInstanceHeap(ModelInstanceHeap&, u64, s32))
STUB(void FinishModelInstanceHeap(ModelInstanceHeap&))
STUB(void ConstructModelInstance(ModelInstance*))
STUB(void InitModelInstances(ModelInstance*, s32, const ModelInstanceParams&, SetupAllocContext*))
STUB(void NotifyModelInstancesChanged(SetupUnit&))
STUB(void RegisterModelInstanceSet(SetupUnit&, ModelInstanceSet&, SetupAllocContext*))
STUB(void ConstructShapeOcclusionQuery(ShapeOcclusionQuery&))
STUB(void InitShapeOcclusionQuery(ShapeOcclusionQuery&, void*, SetupShapeItem&, s32))
STUB(void InitShapeItemBindings(SetupShapeItem&, SetupAllocContext*))
STUB(u32 GetMaterialOptionBool(const MaterialResource*, const MaterialOptionName&))
STUB(void AllocShapeItemViewLists(SetupShapeItem&, void*))
STUB(u8* AllocModelViewRunBuffer(SetupUnit&, void*))
STUB(void SetModelActorInfo(PassUnit&))
STUB(void SetModelMaterialFade(PassUnit&, s32, u32, f32))
}  // namespace gsys
