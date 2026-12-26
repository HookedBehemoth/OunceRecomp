// The render pipeline's build (gsys::RenderPipeline::Build): the environment objects' set and files, the objects of the
// views' phases, the work items, the storage blocks, the views, the pipeline's own unit and group, the scene's material
// unit, the vfx queues and the job list. A rough port: the objects' own creation stays the game's.
#include "gsys/gsys_RenderPipelineBuild.h"

#include "agl/agl_CubeMap.h"
#include "agl/agl_TextureTexels.h"
#include "engine/engine_Calls.h"
#include "engine/engine_Resource.h"
#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_EnvObject.h"
#include "gsys/gsys_ModelGroup.h"
#include "gsys/gsys_ModelInit.h"
#include "gsys/gsys_ModelResource.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_Reflection.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_RenderPipelineSetup.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Mutex.h"
#include "nn/util/util_Hash.h"
#include "sead/sead_Delegate1.h"
#include "sead/sead_Heap.h"

#include <atomic>
#include <cstring>

extern "C" void f_reflection_draw_models_cb(struct GuestContext*);

namespace gsys {

namespace {

constexpr s32 kAlignment = 8;
constexpr s32 kEnvFileCount = 8;
constexpr f32 kClockPeriod = 120.0f;
constexpr s32 kJobsPerView = 0x192;
constexpr s32 kJobsFixed = 6;
constexpr u32 kQueueCount = 0x3f;

sead::Heap* HeapOf(const SetupAllocContext& context) { return context.pAllocator; }
void* Alloc(const SetupAllocContext& context, usize size) { return operator new(size, HeapOf(context), kAlignment); }

/// A type object of the game's: a guarded static that holds the class's table, made at the first cast
const void* GetTypeObject(u64& guard, const void*& type, const void* pVtable) {
    const u8 state = std::atomic_ref<u8>(*reinterpret_cast<u8*>(&guard)).load(std::memory_order_acquire);
    if ((state & 1) == 0 && engine::cxa_guard_acquire(&guard) != 0) {
        type = pVtable;
        engine::cxa_guard_release(&guard);
    }
    return &type;
}

/// Each object of a type cast to the class of the type object (the game drops what the casts give)
void CastEach(EnvObjectSet& set, s16 type, u64& guard, const void*& typeObject, const void* pVtable) {
    for (u32 i = 0;; ++i) {
        const EnvObjectSet::Range& range = set.GetRange(type);
        if (i >= range.count) break;
        EnvObject* pObject = set.ppObjects[range.first + i];
        const void* pType = GetTypeObject(guard, typeObject, pVtable);
        if (pObject != nullptr) pObject->Cast(pType);
    }
}

/// Each object of a type by the game's getter of that type (what they give dropped)
template <typename F>
void GetEach(EnvObjectSet& set, s16 type, F get) {
    for (u32 i = 0; i < set.GetRange(type).count; ++i) get(i);
}

/// An object of the game's that is told the shadow module (+0x108)
struct EnvShadowUser {
    u8 reserved000[0x108];
    SunShadowModule* pShadowModule;   // +0x108
};

/// An object of the game's that is told its pipeline (+0x100)
struct EnvPipelineObject {
    u8 reserved000[0x100];
    RenderPipeline* pPipeline;   // +0x100
};

/// The fields of the engine's model unit constructor (inlined in the build), over the new memory
struct UnitHeadOfGame {
    const void* pVtable;          // +0x00
    u32 viewMask;                 // +0x08
    u32 viewResult;               // +0x0c
    u16 cullFlags;                // +0x10
    u16 state;                    // +0x12
    u16 ring;                     // +0x14
    u8 flags16;                   // +0x16
    u8 lodCount;                  // +0x17
    u32 frame;                    // +0x18
    u32 unk1c;                    // +0x1c
    u32 unk20;                    // +0x20
    u16 shapeIndexCount;          // +0x24
    u8 reserved26[2];
    u32 serial;                   // +0x28
    u8 reserved2c[4];
    u8 zeroed30[0x30];            // +0x30
    f32* pSphere;                 // +0x60
    f32 inlineSphere[4];          // +0x68
    u8 zeroed78[0x18];            // +0x78
    const void* pHandlerVtable;   // +0x90: its event handler's
    u8 reserved98[0x18];
    s32 unkB0;                    // +0xb0
    u8 reservedB4[4];
};
static_assert(NN_OFFSETOF(UnitHeadOfGame, serial) == 0x28);
static_assert(NN_OFFSETOF(UnitHeadOfGame, pSphere) == 0x60);
static_assert(NN_OFFSETOF(UnitHeadOfGame, pHandlerVtable) == 0x90);
static_assert(sizeof(UnitHeadOfGame) == 0xb8);

struct ModelUnitOfGame : UnitHeadOfGame {
    const char* pName;            // +0xb8
    const void* pVtableC0;        // +0xc0
    u8 zeroedC8[0x2b];            // +0xc8
    u8 reservedF3;
    u8 zeroedF4[0x5d];            // +0xf4
    u8 reserved151[3];
    u8 zeroed154[0x18];           // +0x154
    u32 unk16c;                   // +0x16c
    const void* pVtable170;       // +0x170
    u8 reserved178[0x18];
    u64 unk190;                   // +0x190
    u32 unk198;                   // +0x198
    u8 reserved19c[4];
    u64 unk1a0;                   // +0x1a0
    u64 unk1a8;                   // +0x1a8
    u8 part1b0[0x120];            // +0x1b0
    u64 unk2d0;                   // +0x2d0
    f32 unk2d8;                   // +0x2d8
    f32 unk2dc;                   // +0x2dc
    u8 zeroed2e0[0x20];           // +0x2e0
    u8 unk300;                    // +0x300
    u8 reserved301[7];
};
static_assert(NN_OFFSETOF(ModelUnitOfGame, pVtable170) == 0x170);
static_assert(NN_OFFSETOF(ModelUnitOfGame, part1b0) == 0x1b0);
static_assert(sizeof(ModelUnitOfGame) == 0x308);

struct VfxQueueSetOfGame : UnitHeadOfGame {
    const char* pPath;            // +0xb8
    u8 unkC0;                     // +0xc0
    u8 reservedC1[7];
    u32 shapeSlotCount;           // +0xc8: its shapes' slots (as a model unit)
    u8 reservedCc[4];
    PipelineShapeSlot* pShapeSlots;   // +0xd0: a slot past the count: the first
    char* pName;                  // +0xd8: a fixed string
    s32 nameSize;                 // +0xe0
    char name[0x40];              // +0xe4
    u8 reserved124[4];
    RenderPipeline* pPipeline;    // +0x128
    s32 viewCount;                // +0x130
    struct {
        u32 flags;                // SetUpBit
        u8 zeroed[0x24];
    } setUp;                      // +0x134

    static constexpr u32 SetUpBit = 1u << 0;   // setUp.flags: the create's
    u32 unk15c;                   // +0x15c
};
static_assert(NN_OFFSETOF(VfxQueueSetOfGame, name) == 0xe4);
static_assert(NN_OFFSETOF(VfxQueueSetOfGame, viewCount) == 0x130);
static_assert(sizeof(VfxQueueSetOfGame) == 0x160);

constexpr u64 kUnitWord10 = 0x0100000800000086;   // cullFlags 0x86, ring 8, lodCount 1
constexpr u16 kUnitCullFlags = 0x86;
constexpr u16 kUnitRing = 8;
constexpr u16 kUnitCullFlagsModel = 0x38;
constexpr u16 kUnitCullFlagUnk3 = 1u << 3;

void ConstructUnitHead(UnitHeadOfGame& unit) {
    unit.pVtable = engine::pModelUnitBaseVtable;
    unit.viewMask = 0;
    unit.viewResult = 0;
    unit.cullFlags = kUnitCullFlags;
    unit.state = 0;
    unit.ring = kUnitRing;
    unit.flags16 = 0;
    unit.lodCount = 1;
    unit.frame = 0;
    unit.unk1c = 0;
    unit.unk20 = 0;
    unit.shapeIndexCount = 0;
    unit.serial = nn::os::AtomicRef<u32>(GetPipelineManager().instanceSerial).fetch_add(1);
    std::memset(unit.zeroed30, 0, 0x60);
    unit.pSphere = unit.inlineSphere;
    unit.pHandlerVtable = engine::pModelEventHandlerVtable;
    unit.unkB0 = -1;
    unit.viewMask = 0xffffffff;
}

/// A shape item's key bits (keep, then set), then every view's caches of its model built again
void SetShapeKey(ShapeListItem& item, u16 keep, u16 set) {
    item.keyHigh = static_cast<u16>((item.keyHigh & keep) | set);
    if (item.pModel == nullptr) return;
    PassMaterialSet* pSet = item.pModel->pMaterialSet;
    if (pSet != nullptr && pSet->viewCount != 0) pSet->RebuildViewCaches();
}

/// A material's state class (the set and the material marked changed when it changes)
void SetStateClass(PassMaterialSet& set, s32 index, u8 stateClass) {
    MaterialSetEntry& material = set.pMaterials[index];
    if (material.stateClass == stateClass) return;
    material.stateClass = stateClass;
    set.flags |= 1;
    material.flags |= 2;
}

/// The context of the heap (the thread's current one for none): its GPU memory too (f_80c56550)
SetupAllocContext ContextOfHeap(sead::Heap* pHeap) {
    SetupAllocContext context;
    context.pVtable = engine::pSetupAllocContextVtable;
    sead::Heap* const pAllocator = pHeap != nullptr ? pHeap : sead::GetCurrentHeap();
    context.pAllocator = pAllocator;
    context.pGpuHeap = pAllocator;
    context.pDebugHeap = agl::s_pScratchHeap != nullptr ? agl::s_pScratchHeap->pDebugHeap : nullptr;
    return context;
}

/// A bit of a material's state (the set and the material marked changed when it changes)
void SetMaterialState(PassMaterialSet& set, s32 index, u32 bit) {
    MaterialSetEntry& material = set.pMaterials[index];
    if ((material.state & bit) != 0) return;
    material.state |= bit;
    set.flags |= 1;
    material.flags |= 2;
}

}  // namespace

void ConstructModelUnit(ModelUnit* pModelUnit) {
    auto* pUnit = reinterpret_cast<ModelUnitOfGame*>(pModelUnit);
    ConstructUnitHead(*pUnit);
    std::memset(pUnit->zeroedC8, 0, sizeof(pUnit->zeroedC8));
    pUnit->pVtable = engine::pModelUnitVtable;
    pUnit->pName = engine::pModelUnitName;
    pUnit->pVtableC0 = engine::pModelUnitVtableC0;
    std::memset(pUnit->zeroedF4, 0, sizeof(pUnit->zeroedF4));
    std::memset(pUnit->zeroed154, 0, sizeof(pUnit->zeroed154));
    pUnit->unk16c = 0;
    pUnit->unk190 = 0;
    pUnit->unk198 = 0;
    pUnit->unk1a0 = 0;
    pUnit->unk1a8 = 0;
    pUnit->pVtable170 = engine::pModelUnitVtable170;
    std::memset(pUnit->part1b0, 0, sizeof(pUnit->part1b0));
    pUnit->unk2d0 = 0;
    std::memset(pUnit->zeroed2e0, 0, sizeof(pUnit->zeroed2e0));
    pUnit->unk300 = 0;
    pUnit->unk2d8 = 0.0f;
    pUnit->unk2dc = 0.1f;
    pUnit->cullFlags |= kUnitCullFlagsModel;
}

void VfxQueueSet::Create(sead::Heap* pHeap, const VfxQueueSetName& name) {
    auto& self = *reinterpret_cast<VfxQueueSetOfGame*>(this);
    static constexpr char kDrawName[] = "gsys::VfxDrawProcedural";
    constexpr s32 kDrawNameSize = sizeof(kDrawName);
    const s32 nameSize = self.nameSize < kDrawNameSize ? self.nameSize : kDrawNameSize;
    std::memcpy(self.pName, kDrawName, static_cast<usize>(nameSize - 1));
    self.pName[nameSize - 1] = '\0';
    self.setUp.flags |= VfxQueueSetOfGame::SetUpBit;
    self.pPipeline = name.pPipeline;
    const s32 viewCount = name.pPipeline->viewCount;
    SetupAllocContext context = ContextOfHeap(pHeap);
    constexpr s32 kProceduralUnit = 8;
    InitPipelineUnit(reinterpret_cast<RenderPipeline*>(this), kProceduralUnit, viewCount, &context);
    for (u32 i = 0; i < self.shapeSlotCount; ++i) self.pShapeSlots[i].flags1e |= 0x100;

    ModelUnit& unit = *reinterpret_cast<ModelUnit*>(this);
    // A pass's slot: its name, its material's state class and its shape's keys (bits 10-13 and 0-5)
    const auto setPass = [&](u32 slot, const char* pName, u8 stateClass, u16 layer, u16 order) {
        self.pShapeSlots[slot < self.shapeSlotCount ? slot : 0].pName = pName;
        SetStateClass(*unit.pMaterialSet, static_cast<s32>(slot), stateClass);
        SetShapeKey(*unit.GetShapeItem(static_cast<s32>(slot)), 0xc3ff, static_cast<u16>(layer * 0x400 + 0x2000));
        SetShapeKey(*unit.GetShapeItem(static_cast<s32>(slot)), 0xffc0, static_cast<u16>(order + 0x20));
    };
    const auto markShape = [&](s32 slot) { SetShapeKey(*unit.GetShapeItem(slot), 0x3fff, 0x8000); };

    setPass(0, engine::pParticlePassPreColorCopy, 2, 6, 0x1f);
    markShape(0);
    setPass(1, engine::pParticlePassPostColorCopy, 2, 7, 0x1e);
    SetMaterialState(*unit.pMaterialSet, 1, 1u << 9);
    markShape(1);
    setPass(2, engine::pParticlePassColorCopyAfter, 2, 7, 0x1f);
    SetMaterialState(*unit.pMaterialSet, 2, 1u << 9);
    markShape(2);
    setPass(3, engine::pParticlePassReduceBuffer, 2, 7, 0x1f);
    SetMaterialState(*unit.pMaterialSet, 3, 1u << 10);
    setPass(4, engine::pParticlePassReduceBufferQuat, 2, 7, 0x1f);
    SetMaterialState(*unit.pMaterialSet, 4, 1u << 11);
    setPass(5, engine::pParticlePassOpa, 1, 7, 0x1f);
    SetMaterialState(*unit.pMaterialSet, 5, 1u << 13);
    setPass(6, engine::pParticlePassDepthShadow, 1, 7, 0x1f);
    for (s32 v = 0; v < self.viewCount; ++v) SetModelVariantFlag(*unit.pMaterialSet, 6, ViewEntryFlag::DrawClearBit, 1, v);
    setPass(7, engine::pParticlePassAfterToneMapping, 2, 7, 0x1f);
    SetMaterialState(*unit.pMaterialSet, 7, 1u << 23);
}

SetupAllocContext SetupAllocContext::OfCurrentHeap() {
    SetupAllocContext context;
    context.pVtable = engine::pSetupAllocContextVtable;
    sead::Heap* const pHeap = sead::GetCurrentHeap();
    context.pAllocator = pHeap;
    context.pGpuHeap = pHeap;
    context.pDebugHeap = agl::s_pScratchHeap != nullptr ? agl::s_pScratchHeap->pDebugHeap : nullptr;
    return context;
}

void RenderPipeline::Build(const PipelineBuildArgs& args, SetupAllocContext& context) {
    // The environment objects' counts by type: the options', the build's added; the set made of them
    EnvBufferCounts counts;
    std::memcpy(counts.counts, pOptions->envBufferCounts, sizeof(counts.counts) + sizeof(counts.total));
    counts.pVtable = engine::pEnvBufferCountsVtable;
    counts.unk20c = pOptions->unk24c;
    counts.viewCount = args.viewCount;
    if (pListener != nullptr) reinterpret_cast<RenderPipelineListenerOfGame*>(pListener)->OnBuildCounts(*this, counts);
    const s32 typeCount = engine::s_EnvBufferTypeCount;
    for (s32 i = 0; i < typeCount; ++i) {
        const u32 type = static_cast<u32>(i);
        counts.Set(type, counts.At(type) + args.bufferCounts[type < PipelineBuildArgs::MaxBufferTypes ? type : 0]);
    }
    CreateEnvObjectSet(&envObjects, &counts, HeapOf(context));

    // The objects told their pipeline, then the casts and getters of the game's types
    for (s32 i = 0; i < envObjects.objectCount; ++i) {
        EnvObject* pObject = envObjects.ppObjects[i];
        const void* pType = GetTypeObject(engine::s_EnvPipelineCastGuard, engine::s_EnvPipelineCastType,
                                          engine::pEnvPipelineObjectVtable);
        if (pObject == nullptr) continue;
        auto* pCast = static_cast<EnvPipelineObject*>(pObject->Cast(pType));
        if (pCast != nullptr) pCast->pPipeline = this;
    }
    CastEach(envObjects, EnvObject::GetDirectionalLightType(), engine::s_EnvLightCastGuard, engine::s_EnvLightCastType,
             engine::pEnvLightTypeVtable);
    GetEach(envObjects, *engine::pEnvIndexA, [&](u32 i) { GetEnvObjectA(&envObjects, i); });
    GetEach(envObjects, *engine::pEnvIndexB, [&](u32 i) { GetEnvObjectB(&envObjects, i); });
    CastEach(envObjects, *engine::pEnvIndexC, engine::s_EnvCCastGuard, engine::s_EnvCCastType, engine::pEnvCTypeVtable);
    CastEach(envObjects, EnvObject::GetHemisphereLightType(), engine::s_EnvHemisphereCastGuard,
             engine::s_EnvHemisphereCastType, engine::pEnvLightTypeVtable);
    GetEach(envObjects, EnvObject::GetAmbientLightType(), [&](u32 i) { GetEnvAmbientLight(&envObjects, i); });
    GetEach(envObjects, EnvObject::GetFogType(), [&](u32 i) { GetEnvFog(&envObjects, i); });
    CastEach(envObjects, *engine::pEnvIndexD, engine::s_EnvDCastGuard, engine::s_EnvDCastType,
             engine::pEnvPipelineObjectVtable);
    GetEach(envObjects, *engine::pEnvIndexE, [&](u32 i) { GetEnvObjectC(&envObjects, i); });
    GetEach(envObjects, *engine::pEnvIndexF, [&](u32 i) { GetEnvObjectD(&envObjects, i); });

    // The environment files: their object, then each file of the options with objects of its own
    EnvFileSetup fileSetup;
    fileSetup.pVtable = engine::pEnvFileSetupVtable;
    fileSetup.unk08 = pOptions->unkF30;
    CreateEnvFiles(object38e0, &fileSetup, &envObjects, HeapOf(context));
    nn::os::LockMutex(&envObjects.nameMutex);
    for (s32 i = 0; i < kEnvFileCount; ++i) {
        RenderEnvFileOption* pFile = pOptions->pEnvFiles[i];
        if (pFile == nullptr || pFile->enabled != 1 || pFile->count == 0) continue;
        counts.pVtable = engine::pEnvFileCountsVtable;
        std::memset(counts.counts, 0, sizeof(counts.counts) + sizeof(counts.total));
        counts.Set(static_cast<u16>(EnvObject::GetAmbientLightType()), pFile->ambientCount);
        counts.Set(static_cast<u16>(EnvObject::GetDirectionalLightType()), pFile->directionalCount);
        counts.Set(static_cast<u16>(EnvObject::GetHemisphereLightType()), pFile->hemisphereCount);
        counts.Set(static_cast<u16>(EnvObject::GetFogType()), pFile->fogCount);
        if (pListener != nullptr) {
            reinterpret_cast<RenderPipelineListenerOfGame*>(pListener)->OnEnvFileCounts(*this, static_cast<u32>(i), counts);
        }
        pEnvFileName = engine::pEnvFileNameString;
        pFile->name.pBuffer[pFile->name.size - 1] = '\0';
        AddEnvFile(object38e0, &pFile->name, &counts, pFile->count, HeapOf(context));
    }
    // The pipeline's objects linked into the first file's set (an ambient light, the first directional light, a fog)
    if (envFileCount > 0) {
        EnvObjectSet* pLinked = pFirstEnvFile->pObjects;
        if (pLinked->GetRange(EnvObject::GetAmbientLightType()).count != 0) {
            LinkEnvObject(pLinked, GetEnvAmbientLight(&envObjects, 0));
        }
        if (pLinked->GetRange(EnvObject::GetDirectionalLightType()).count != 0) {
            EnvObject* pObject = envObjects.GetObject(EnvObject::GetDirectionalLightType(), 0);
            const void* pType = GetTypeObject(engine::s_EnvLightCastGuard, engine::s_EnvLightCastType,
                                              engine::pEnvLightTypeVtable);
            EnvObject* pCast = pObject != nullptr ? static_cast<EnvObject*>(pObject->Cast(pType)) : nullptr;
            LinkEnvObject(pLinked, pCast);
        }
        if (pLinked->GetRange(EnvObject::GetFogType()).count != 0) LinkEnvObject(pLinked, GetEnvFog(&envObjects, 0));
    }
    nn::os::UnlockMutex(&envObjects.nameMutex);

    // The environment objects' storage blocks (the flush of their headers: the NVN this port takes out)
    CreateEnvObjectBlocks(HeapOf(context));
    // (the queue build's object at +0x31f8 spans the pipeline's fields after it: not typed here)
    CreateQueueBuild(&reserved3110[0x31f8 - 0x3110], this, kQueueCount, pOptions->modelNum, pOptions->modelUnitNum,
                     pOptions->shapeNum, args.viewCount, &context);

    // The views' phases' objects
    if (pOptions->createSnapShot == 1) {
        void* pObject = Alloc(context, 0x3868);
        ConstructObject3b68(pObject);
        pSnapshot = static_cast<PipelineObject3b68*>(pObject);
        CreateObject3b68(pObject, args.viewCount, HeapOf(context));
        pSnapshot->pQueues[0] = &pQueueSets->queues[0];
        pSnapshot->pQueues[1] = &pQueueSets->queues[1];
    }
    if (pOptions->createOcclusionQuery == 1) {
        void* pObject = Alloc(context, 0xb8);
        ConstructObject3b70(pObject);
        pOcclusionQuery = pObject;
        CreateObject3b70(pObject, args.viewCount, pOptions->occlusionQueryNum, HeapOf(context));
    }
    {
        void* pObject = Alloc(context, 0x110);
        ConstructGeometryCullingMgr(pObject);
        pGeometryCulling = static_cast<GeometryCullingMgr*>(pObject);
        const u32 arg[3] =
            {pOptions->geometryCullingUnitNum, pOptions->geometryCullingBufferSize, static_cast<u32>(args.viewCount)};
        CreateGeometryCullingMemory(pObject, arg, &context);
    }

    // The work items, each given the options
    auto addItem = [&](ViewWorkItem* pItem) {
        if (workItemCount < workItemCapacity) const_cast<ViewWorkItem**>(ppWorkItems)[workItemCount++] = pItem;
    };
    ViewWorkItem* pItem1c8 = reinterpret_cast<ViewWorkItem*>(object01c8);
    ViewWorkItem* pStages = reinterpret_cast<ViewWorkItem*>(&itemRenderer.reserved9c[0x24]);
    addItem(pItem1c8);
    addItem(reinterpret_cast<ViewWorkItem*>(probeCapture));
    addItem(reinterpret_cast<ViewWorkItem*>(&shadowModule));
    addItem(reinterpret_cast<ViewWorkItem*>(&itemRenderer));
    addItem(reinterpret_cast<ViewWorkItem*>(&viewHelper));
    addItem(pStages);
    for (s32 i = 0; i < workItemCount; ++i) ppWorkItems[i]->pOptions = pOptions;

    ViewWork1c8Arg arg1c8;
    arg1c8.unk00 = pOptions->modelSceneEnvDataSetNum;
    arg1c8.unk04 = 600;
    arg1c8.unk08 = 0x40;
    arg1c8.unk0c = 0x40;
    arg1c8.viewCount = args.viewCount;
    arg1c8.unk14 = 0;
    arg1c8.unk18 = args.unk11;
    CreateViewWork1c8(pItem1c8, &arg1c8, &context);

    ProbeCaptureArg probeArg;
    InitProbeCaptureArg(&probeArg);
    probeArg.viewCount = args.viewCount;
    probeArg.pEnvObjects = &envObjects;
    probeArg.pObject3b68Part = pSnapshot != nullptr ? reinterpret_cast<const u8*>(pSnapshot) + 0x5b0 : nullptr;
    probeArg.pObject38e0 = object38e0;
    probeArg.unk50 = pOptions->viewFrustumClusterCubemapListTypeNum;
    probeArg.clusterElementCount = pOptions->viewFrustumClusterNum;
    probeArg.unk40 = pOptions->viewFrustumClusterCubemapSizeX;
    probeArg.unk44 = pOptions->viewFrustumClusterCubemapSizeY;
    probeArg.unk48 = pOptions->viewFrustumClusterCubemapSizeZ;
    probeArg.probeClusters = pOptions->viewFrustumCluster & pOptions->viewFrustumClusterCubemap;
    CreateProbeCapture(probeCapture, &probeArg, &context);

    // The shadow entries told the shadow module
    for (u32 i = 0, n = envObjects.GetRange(*engine::pShadowEntryKind).count; i < n; ++i) {
        reinterpret_cast<EnvShadowUser*>(GetEnvShadowEntry(&envObjects, i))->pShadowModule = &shadowModule;
    }
    {
        const u32 n = envObjects.GetRange(*engine::pEnvIndexG).count;
        for (u32 i = 0; i < n; ++i) reinterpret_cast<EnvShadowUser*>(GetEnvObjectE(&envObjects, i))->pShadowModule = &shadowModule;
    }
    {
        const u32 n = envObjects.GetRange(*engine::pEnvIndexH).count;
        for (u32 i = 0; i < n; ++i) reinterpret_cast<EnvShadowUser*>(GetEnvObjectF(&envObjects, i))->pShadowModule = &shadowModule;
    }

    // The reflection's callback that draws the models
    if (pReflection != nullptr) {
        pReflection->pDrawPipeline = this;
        pReflection->drawFunctionAdjust = 0;
        pReflection->drawFunction = reinterpret_cast<u64>(&f_reflection_draw_models_cb);
        pReflection->pVirtuals = engine::pReflectionDrawModelsVtable;
    }

    InitSunShadowModule(&shadowModule, args.viewCount, &envObjects, pItem1c8, &context);
    const u32 helperArg[2] = {static_cast<u32>(args.viewCount), pOptions->colorCorrection3dbakeTexwidth};
    CreateViewHelper(&viewHelper, helperArg, &context);
    const u32 viewCountArg = static_cast<u32>(args.viewCount);
    CreateItemRenderer(&itemRenderer, &viewCountArg, &envObjects, &context);
    InitSceneStages(pStages, &viewCountArg, &context);

    // The views (with their clusters' data) and their claims
    CreateViewRecords(&viewCount, args.viewCount, HeapOf(context));
    CreateViews(reinterpret_cast<const ViewHeaps&>(context));
    CreateViewClaims(args.viewCount, HeapOf(context));

    // The effects
    auto* pNewEffects = static_cast<PipelineEffects*>(Alloc(context, sizeof(PipelineEffects)));
    std::memset(pNewEffects->reserved48, 0, sizeof(pNewEffects->reserved48));
    pNewEffects->pPipeline = nullptr;
    pNewEffects->viewCount = static_cast<u32>(args.viewCount);
    pEffects = pNewEffects;
    CreatePipelineEffects(pNewEffects, HeapOf(context), context.pDebugHeap);

    // The pipeline's own group and unit (its three shapes: their names, state classes and keys)
    ModelGroupCreateArg groupArg;
    groupArg.nodeCapacity = 0x40;
    groupArg.viewCount = args.viewCount;
    groupArg.sharesRecord = 1;
    groupArg.unk09 = 0;
    groupArg.viewLists = 1;
    groupArg.hasModelBit = 1;
    groupArg.unk10 = 0;
    groupArg.copyCount = 0xff;
    groupArg.queueSet13 = 0;
    const char* pGroupName = engine::pEmptyString;
    pObject3300 = reinterpret_cast<PipelineObject3300*>(CreateModelGroup(&pGroupName, &groupArg, &context));
    InitPipelineUnit(this, 3, args.viewCount, &context);
    ModelUnit& unit = *reinterpret_cast<ModelUnit*>(this);
    PassMaterialSet& materials = *reinterpret_cast<PassMaterialSet*>(pObject38);

    pShapeSlots[0].pName = engine::pPipelineShapeName0;
    SetStateClass(materials, 0, 0);
    {
        ShapeListItem& item = *unit.GetShapeItem(0);
        SetShapeKey(item, 0x3fff, 0x4000);
        SetShapeKey(item, 0xc3ff, 0);
        SetShapeKey(item, 0xfc3f, 0);
        SetShapeKey(item, 0xffc0, 0);
    }
    pShapeSlots[shapeSlotCount > 1 ? 1 : 0].pName = engine::pPipelineShapeName1;
    SetStateClass(materials, 1, 0);
    SetShapeKey(*unit.GetShapeItem(1), 0x3fff, 0x4000);
    SetShapeKey(*unit.GetShapeItem(1), 0xffff, 0x3c00);
    SetShapeKey(*unit.GetShapeItem(1), 0xffff, 0x003f);
    pShapeSlots[shapeSlotCount >= 3 ? 2 : 0].pName = engine::pPipelineShapeName2;
    SetStateClass(materials, 2, 2);
    SetShapeKey(*unit.GetShapeItem(2), 0xffff, 0x3c00);
    SetShapeKey(*unit.GetShapeItem(2), 0xffc0, 0x003e);
    for (u32 i = 0; i < shapeSlotCount; ++i) pShapeSlots[i].flags1e |= 0x100;
    for (u32 i = 0; i < shapeSlotCount; ++i) pShapeSlots[i].flags38 &= ~2u;
    reinterpret_cast<ModelGroup*>(pObject3300)->AddNode(unit, false, &context);

    // The scene's material unit, of the options' model resource
    ModelInitRecord record;
    record.copyCount = -1;
    record.pAnim = nullptr;
    record.pInstancing = nullptr;
    record.autoAnims = 1;
    record.viewLists = 1;
    record.previousBlocks = 0;
    PictureSettings* pResources = s_pPictureSettings;
    EnvFileName& sceneName = const_cast<RenderOptions*>(pOptions)->sceneMaterialModel;
    sceneName.pBuffer[sceneName.size - 1] = '\0';
    ResourceNameArg nameArg;
    nameArg.pName = sceneName.pBuffer;
    sceneName.pBuffer[sceneName.size - 1] = '\0';
    nameArg.length = sceneName.pBuffer != nullptr ? static_cast<u32>(std::strlen(sceneName.pBuffer)) : 0;
    nameArg.reserved0c = 0;
    record.pRes = static_cast<const nn::g3d::ResModel*>(FindModelResource(pResources, &nameArg));
    if (record.pRes != nullptr) {
        record.viewCount = args.viewCount;
        record.reserved19 = 0;
        auto* pUnit = static_cast<ModelUnitOfGame*>(Alloc(context, sizeof(ModelUnitOfGame)));
        ConstructModelUnit(reinterpret_cast<ModelUnit*>(pUnit));
        pObject3308 = reinterpret_cast<const PipelineObject3308*>(pUnit);
        InitModelUnit(reinterpret_cast<ModelUnit*>(pUnit), &record, &context);
        pUnit->cullFlags &= ~kUnitCullFlagUnk3;
        ModelUnit& sceneUnit = *reinterpret_cast<ModelUnit*>(pUnit);
        const s32 materialCount = sceneUnit.GetMaterialCount();
        for (s32 i = 0; i < materialCount; ++i) sceneUnit.SetMaterialUnk1c8(i, 0);
        reinterpret_cast<ModelGroup*>(pObject3300)->AddNode(sceneUnit, false, &context);
        for (s32 i = 0; i < viewCount; ++i) pViews[i].pSceneMaterialUnit = &sceneUnit;
        if (pProbes != nullptr && pProbeOptions->envCubeMap == 1) pProbes->pSceneMaterialUnit = pUnit;
        SetItemRendererSceneUnit(&itemRenderer, pUnit);
    }
    for (s32 i = 0; i < preDeferredCount; ++i) {
        reinterpret_cast<ModelGroup*>(pObject3300)->AddNode(*ppPreDeferredUnits[i], false, &context);
    }

    // The vfx queues: a unit of the procedural effects
    const VfxQueueSetName vfxName = {engine::pVfxQueueSetName, this};
    auto* pVfx = static_cast<VfxQueueSetOfGame*>(Alloc(context, sizeof(VfxQueueSetOfGame)));
    ConstructUnitHead(*pVfx);
    pVfx->pVtable = engine::pVfxQueueSetBaseVtable;
    pVfx->unkC0 = 1;
    pVfx->nameSize = sizeof(pVfx->name);
    pVfx->shapeSlotCount = 0;
    pVfx->name[sizeof(pVfx->name) - 1] = '\0';
    pVfx->name[0] = '\0';
    pVfx->pShapeSlots = nullptr;
    pVfx->pName = pVfx->name;
    static constexpr char kProceduralName[] = "gsys::IModelProcedural";
    std::memcpy(pVfx->name, kProceduralName, sizeof(kProceduralName) - 1);
    pVfx->name[sizeof(kProceduralName) - 1] = '\0';
    pVfx->pPipeline = nullptr;
    pVfx->viewCount = args.viewCount;
    pVfx->unk15c = 0;
    pVfx->pVtable = engine::pVfxQueueSetVtable;
    std::memset(&pVfx->setUp, 0, sizeof(pVfx->setUp));
    pVfx->pPath = engine::res::s_EmptyPath;
    pVfxQueues = reinterpret_cast<VfxQueueSet*>(pVfx);
    pVfxQueues->Create(HeapOf(context), vfxName);
    const SetupAllocContext vfxContext = SetupAllocContext::OfCurrentHeap();
    reinterpret_cast<ModelGroup*>(pObject3300)->AddNode(*reinterpret_cast<ModelUnit*>(pVfx), false, &vfxContext);
    ModelGroup& group = *reinterpret_cast<ModelGroup*>(pObject3300);
    group.flags |= ModelGroupFlag::PipelineGroup;
    group.headKind = ModelGroupHeadKind::Pipeline;

    // The clocks, the job list, the listener's and the items' turn
    for (SceneClock& clock : clocks) {
        clock.period = kClockPeriod;
        clock.time = 0.0f;
    }
    SetJobListCapacity(&entryLimit, args.viewCount * kJobsPerView + kJobsFixed, HeapOf(context));
    const u32 limit = entryLimit;
    if (static_cast<s32>(limit) > 0) {
        auto* ppNew = new (HeapOf(context), kAlignment, std::nothrow) RenderJobEntry*[limit];
        if (ppNew != nullptr) {
            ppPointers = ppNew;
            jobCount = 0;
            pointerLimit = static_cast<s32>(limit);
        }
    }
    if (pListener != nullptr) reinterpret_cast<RenderPipelineListenerOfGame*>(pListener)->OnBuilt(*this, args);
    for (s32 i = 0; i < workItemCount; ++i) ppWorkItems[i]->Create(pPassConfig, &context);
    NotifyItemsChanged();

    // The scene changed: its count and hash, and the pipeline's group moved to it
    const RenderPipeline* pSelf = this;
    u32 hash = nn::util::UpdateCrc32(nn::util::Crc32InitialValue, static_cast<u64>(reinterpret_cast<uintptr_t>(pSelf)));
    hash = nn::util::UpdateCrc32(hash, static_cast<u64>(++sceneChangeCount));
    sceneChangeHash = ~hash;
    const RenderPipeline* pOld = group.pPipeline;
    if (pOld != nullptr && pOld != this) RemoveSceneGroup(*pOld, group);
    group.pPipeline = this;
    OnGroupSceneSet(group);
}

}  // namespace gsys
