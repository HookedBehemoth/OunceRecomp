// agl's systems made at boot (dta_create): the singletons in the game's order, each set up after it is made
#include "agl/agl_SystemInit.h"

#include "agl/agl_Draw.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_UniformRing.h"
#include "nn/gfx/gfx_NvnObject.h"
#include "sead/sead_Heap.h"

#include <cstring>

namespace agl {

namespace {

/// A step's heap: the arguments' own, else the thread's current heap (asked again at each step); its free size asked
/// as the game asks it, where a log was
sead::Heap* StepHeap(sead::Heap* pHeap) {
    sead::Heap* pStepHeap = pHeap != nullptr ? pHeap : sead::GetCurrentHeap();
    pStepHeap->GetFreeSize();
    return pStepHeap;
}

/// A primitive vertex's elements (agl::PrimitiveShape's vertex: its position, normal and texture coordinate)
constexpr s8 kPositionElement = 0;
constexpr s8 kNormalElement = 1;
constexpr s8 kTexCoordElement = 2;
constexpr s8 kNoElement = -1;

/// A primitive shape's vertex array: its meshes' vertex buffer, read at attribute 0 for the positions and at attribute 1
/// for a second element (none: kNoElement)
struct PrimitiveArraySource {
    VertexArray PrimitiveShapeVertexArrays::* pArray;
    VertexBuffer PrimitiveShapeMeshes::* pVertices;
    s8 secondElement;
};

/// The vertex arrays in the game's order
constexpr PrimitiveArraySource kPrimitiveArraySources[] = {
    {&PrimitiveShapeVertexArrays::box, &PrimitiveShapeMeshes::boxVertices, kNoElement},
    {&PrimitiveShapeVertexArrays::boxMeshVertices, &PrimitiveShapeMeshes::boxVertices, kNormalElement},
    {&PrimitiveShapeVertexArrays::cone, &PrimitiveShapeMeshes::coneVertices, kNormalElement},
    {&PrimitiveShapeVertexArrays::cylinder, &PrimitiveShapeMeshes::cylinderVertices, kNormalElement},
    {&PrimitiveShapeVertexArrays::capsule, &PrimitiveShapeMeshes::capsuleVertices, kNormalElement},
    {&PrimitiveShapeVertexArrays::sphereLevelPositions, &PrimitiveShapeMeshes::sphereLevelVertices, kNoElement},
    {&PrimitiveShapeVertexArrays::sphereLevels, &PrimitiveShapeMeshes::sphereLevelVertices, kNormalElement},
    {&PrimitiveShapeVertexArrays::sphere, &PrimitiveShapeMeshes::sphereVertices, kNoElement},
    {&PrimitiveShapeVertexArrays::sphereWithNormals, &PrimitiveShapeMeshes::sphereVertices, kNormalElement},
    {&PrimitiveShapeVertexArrays::screenQuadPositions, &PrimitiveShapeMeshes::screenQuadVertices, kNoElement},
    {&PrimitiveShapeVertexArrays::screenQuad, &PrimitiveShapeMeshes::screenQuadVertices, kTexCoordElement},
    {&PrimitiveShapeVertexArrays::disc, &PrimitiveShapeMeshes::discVertices, kTexCoordElement},
    {&PrimitiveShapeVertexArrays::pyramidPositions, &PrimitiveShapeMeshes::pyramidVertices, kNoElement},
    {&PrimitiveShapeVertexArrays::pyramid, &PrimitiveShapeMeshes::pyramidVertices, kNormalElement},
    {&PrimitiveShapeVertexArrays::hemisphere, &PrimitiveShapeMeshes::hemisphereVertices, kNormalElement},
    {&PrimitiveShapeVertexArrays::shadedSphere, &PrimitiveShapeMeshes::shadedSphereVertices, kNormalElement},
};

/// The attribute holder's name, and its one vertex's bytes (an Rgba32f element)
constexpr const char* kAttributeHolderName = "agl::VertexAttributeHolder";
constexpr u64 kAttributeHolderVertexSize = 0x10;
/// Its memory's request: its size and alignment, made for this many copies
constexpr u64 kAttributeHolderRequestSize = 4;
constexpr u32 kAttributeHolderAlignment = 4;
constexpr s32 kAttributeHolderCopies = 0x10;

}  // namespace

// agl_primitive_shapes_init
void detail::InitializePrimitiveVertexArrays(PrimitiveShapeVertexArrays* pArrays, sead::Heap* pHeap) {
    PrimitiveShapeMeshes& meshes = *s_pPrimitiveMeshes;
    for (const PrimitiveArraySource& source : kPrimitiveArraySources) {
        VertexArray& array = pArrays->*source.pArray;
        const VertexBuffer* const pVertices = &(meshes.*source.pVertices);
        array.Initialize(1, pHeap);
        array.SetAttribute(0, pVertices, kPositionElement);
        if (source.secondElement != kNoElement) array.SetAttribute(1, pVertices, source.secondElement);
        array.SetUpStates();
    }

    GPUMemBlockBase& memory = pArrays->attributeHolderMemory;
    GPUMemBlockDesc desc;
    desc.size = kAttributeHolderRequestSize;
    desc.pHeap = pHeap;
    desc.alignment = kAttributeHolderAlignment;
    desc.pName = kAttributeHolderName;
    AllocGPUMemBlockOfKind(memory, desc, kAttributeHolderCopies);
    for (u64 i = 0; i < memory.GetSize() / kAttributeHolderVertexSize; ++i) {
        u8* const pCpuAddress = static_cast<u8*>(memory.GetMemoryPool()->GetCpuAddress());
        std::memset(pCpuAddress + memory.GetMemoryPoolOffset() + i * kAttributeHolderVertexSize, 0,
                    kAttributeHolderVertexSize);
    }
    VertexBuffer& buffer = pArrays->attributeHolderBuffer;
    buffer.SetUp(GetGPUMemAddress(memory, 0), kAttributeHolderVertexSize, memory.GetSize());
    // (the engine names the buffer here with a call that does nothing)
    buffer.SetElement(0, static_cast<u32>(nn::gfx::NvnFormat::Rgba32f), 0, false);
    VertexArray& holder = pArrays->attributeHolder;
    holder.Initialize(1, pHeap);
    for (s32 i = 0; i < VertexArray::AttributeCount; ++i) holder.SetAttribute(i, &buffer, 0);
    holder.SetUpStates();
}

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
