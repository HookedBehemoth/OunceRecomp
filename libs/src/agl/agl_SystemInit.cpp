// agl's systems made at boot (dta_create): the singletons in the game's order, each set up after it is made
#include "agl/agl_SystemInit.h"

#include "agl/agl_DrawHolder.h"
#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_UniformRing.h"
#include "sead/sead_Heap.h"

namespace agl {

namespace {

/// A step's heap: the arguments' own, else the thread's current heap (asked again at each step); its free size asked
/// as the game asks it, where a log was
sead::Heap* StepHeap(sead::Heap* pHeap) {
    sead::Heap* pStepHeap = pHeap != nullptr ? pHeap : sead::GetCurrentHeap();
    pStepHeap->GetFreeSize();
    return pStepHeap;
}

}  // namespace

void InitializeRenderManager(RenderManager* pManager, const RenderManagerArg& arg, sead::Heap* pHeap,
                             sead::Heap* pDebugHeap) {
    pManager->Initialize(arg, pHeap, pDebugHeap);
}

void InitializeSystems(InitArg& arg) {
    using namespace detail;
    sead::Heap* const pArgHeap = arg.pHeap;

    sead::Heap* pHeap = StepHeap(pArgHeap);
    MemoryPoolHeapMgr* pPoolMgr = CreateMemoryPoolHeapMgr(pHeap);
    InitializeMemoryPoolHeapMgr(pPoolMgr, pHeap, arg.pDebugHeap);
    pPoolMgr->minPoolSize = arg.minPoolSize;

    pHeap = StepHeap(pArgHeap);
    CreateGraphicsSettings(pHeap)->SetUpForTextureAllocator();
    InitializeRenderManager(CreateRenderManager(pHeap), arg.renderManager, pHeap, arg.pDebugHeap);
    // (agl_setup_nop, an empty function, is called here)

    pHeap = StepHeap(pArgHeap);
    CreatePrivateResource(pHeap)->Initialize(pHeap, arg.pDebugHeap, arg.workHeapSize, arg.privateHeapSize,
                                             arg.frameHeapSize, true);

    CreateFrameCounter(StepHeap(pArgHeap));

    pHeap = StepHeap(pArgHeap);
    DrawFilter* pFilter = CreateDrawFilter(pHeap);
    arg.drawFilter.pTop[arg.drawFilter.size - 1] = '\0';   // (the buffer's text ended, as reading it does)
    pFilter->Initialize(pHeap, &arg.drawFilter);

    CreateSystemPrograms(StepHeap(pArgHeap));

    pHeap = StepHeap(pArgHeap);
    DynamicTextureAllocator* pTextures = CreateDynamicTextureAllocator(pHeap);
    TextureAllocatorArg textureArg;
    textureArg.textureCount = arg.textureCount;
    for (s32 i = 0; i < 4; ++i) textureArg.memorySizes[i] = arg.textureMemorySizes[i];
    textureArg.pHeap = pHeap;
    textureArg.pDebugHeap = arg.pDebugHeap;
    InitializeDynamicTextureAllocator(pTextures, textureArg);

    pHeap = StepHeap(pArgHeap);
    CreateSystemConstants(pHeap)->Init(pHeap);

    pHeap = StepHeap(pArgHeap);
    UniformRing* pRing = CreateUniformRing(pHeap);
    BlockAllocatorArg ringArg;
    ringArg.pHeap = pHeap;
    ringArg.blockCount = arg.uniformRingBlockCount;
    ringArg.size = arg.uniformRingSize;
    InitializeUniformRing(pRing, ringArg);

    pHeap = StepHeap(pArgHeap);
    DynamicBlockAllocator* pBlocks = CreateDynamicBlockAllocator(pHeap);
    BlockAllocatorArg blockArg;
    blockArg.pHeap = pHeap;
    blockArg.blockCount = arg.dynamicBlockCount;
    blockArg.size = arg.dynamicBlockSize;
    pBlocks->Initialize(blockArg);

    pHeap = StepHeap(pArgHeap);
    gsys::QueryPool* pQueries = CreateQueryPool(pHeap);
    QueryPoolArg queryArg;
    queryArg.pHeap = pHeap;
    for (s32 i = 0; i < 4; ++i) queryArg.counts[i] = arg.queryPoolCounts[i];
    InitializeQueryPool(pQueries, queryArg);

    if (arg.pDebugHeap != nullptr) CreateDebugResource(arg.pDebugHeap);

    pHeap = StepHeap(pArgHeap);
    InitializePrimitiveTextures(CreateSystemTextures(pHeap), pHeap);

    pHeap = StepHeap(pArgHeap);
    InitializePrimitiveMeshes(CreatePrimitiveMeshes(pHeap), pHeap);

    pHeap = StepHeap(pArgHeap);
    InitializePrimitiveVertexArrays(CreatePrimitiveVertexArrays(pHeap), pHeap);

    pHeap = StepHeap(pArgHeap);
    CreatePrimitiveVertex(pHeap)->Initialize(pHeap);

    HostPcArg hostPcArg;
    hostPcArg.enabled = arg.hostPcEnabled;
    CreateHostPc(pArgHeap)->Initialize(&hostPcArg, arg.pDebugHeap);   // (on the arguments' heap as it is, null or not)
}

}  // namespace agl
