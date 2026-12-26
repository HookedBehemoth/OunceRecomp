// agl's singletons made at boot (agl::InitializeSystems): each one's createInstance, which makes it in the heap when
// there is none. What a constructor leaves unwritten (padding, an NVN object) is left so here. Then the set-ups that
// are memory from the heap and little else
#include "agl/agl_SystemInit.h"

#include <cstring>
#include <limits>
#include <new>

#include "agl/agl_DrawHolder.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_LayerList.h"
#include "agl/agl_OcclusionQuery.h"
#include "agl/agl_SystemPrograms.h"
#include "agl/agl_TextureSampling.h"
#include "agl/agl_TextureTexels.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "engine/engine_Resource.h"
#include "engine/engine_System.h"
#include "gsys/gsys_ModelViews.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/util/util_Memory.h"
#include "sead/sead_Delegate1.h"
#include "sead/sead_Heap.h"
#include "sead/sead_Singleton.h"

namespace agl {

SEAD_SINGLETON_IMAGE(GraphicsSettings);
SEAD_SINGLETON_IMAGE(RenderManager);
SEAD_SINGLETON_IMAGE(FrameCounter);
SEAD_SINGLETON_IMAGE(UniformRing);
SEAD_SINGLETON_IMAGE(PrimitiveMeshes);
SEAD_SINGLETON_IMAGE(PrimitiveVertexArrays);
SEAD_SINGLETON_IMAGE(PrimitiveTextures);
SEAD_SINGLETON_IMAGE(SystemConstants);
SEAD_SINGLETON_IMAGE(ScratchHeap);
SEAD_SINGLETON_IMAGE(SystemPrograms);

// GPU memory blocks' tables, a class for each use
__attribute__((weak)) extern const unsigned char s_RecordMemoryVirtuals[];
__attribute__((weak)) extern const unsigned char s_ShapeVertexMemoryVirtuals[];
__attribute__((weak)) extern const unsigned char s_VertexMemoryVirtuals[];
__attribute__((weak)) extern const unsigned char s_IndexMemoryVirtuals[];
__attribute__((weak)) extern const unsigned char s_ImmediateListVirtuals[];
__attribute__((weak)) extern const unsigned char s_RenderManagerDelegateVirtuals[];

namespace {

/// A string of a singleton's as its constructor makes it: empty, its buffer's last byte ended too
template <s32 N>
void ConstructString(sead::FixedSafeString<N>& string) {
    ::new (static_cast<void*>(&string)) sead::FixedSafeString<N>();
    string.terminate();
}

template <typename T>
void ConstructUnusedList(UnusedList<T>& list) {
    list.count = 0;
    list.capacity = 0;
    list.ppItems = nullptr;
}

void ConstructMeshes(PrimitiveFlatMeshes& meshes) {
    meshes.vertexMemory.Construct(s_ShapeVertexMemoryVirtuals, nullptr);
    meshes.triangleMemory.Construct(engine::pGpuMemBlockVirtuals, nullptr);
    meshes.lineMemory.Construct(engine::pGpuMemBlockVirtuals, nullptr);
    meshes.vertices.Construct();
    meshes.triangles.Construct();
    meshes.lines.Construct();
}

void ConstructMeshes(PrimitiveRoundMeshes& meshes) {
    meshes.vertexMemory.Construct(s_ShapeVertexMemoryVirtuals, nullptr);
    for (PrimitiveRoundMeshes::LevelMemory& memory : meshes.levelMemory) {
        memory.triangles.Construct(s_IndexMemoryVirtuals, nullptr);
        memory.lines.Construct(s_IndexMemoryVirtuals, nullptr);
        memory.points.Construct(s_IndexMemoryVirtuals, nullptr);
    }
    meshes.vertices.Construct();
    for (PrimitiveRoundMeshes::Level& level : meshes.levels) {
        level.triangles.Construct();
        level.lines.Construct();
        level.points.Construct();
    }
}

void ConstructMeshes(PrimitiveSolidMeshes& meshes) {
    meshes.vertexMemory.Construct(s_ShapeVertexMemoryVirtuals, nullptr);
    for (GPUMemBlockBase& memory : meshes.triangleMemory) memory.Construct(s_IndexMemoryVirtuals, nullptr);
    for (GPUMemBlockBase& memory : meshes.lineMemory) memory.Construct(s_IndexMemoryVirtuals, nullptr);
    meshes.vertices.Construct();
    for (IndexStream& stream : meshes.triangles) stream.Construct();
    for (IndexStream& stream : meshes.lines) stream.Construct();
}

/// Elements in memory of the heap (null: none, or the heap is full), not constructed
template <typename T>
T* AllocElements(sead::Heap* pHeap, s32 count) {
    constexpr s32 kAlignment = 8;
    if (count <= 0) return nullptr;
    return static_cast<T*>(detail::AllocHeapMemory(pHeap, sizeof(T) * static_cast<u64>(count), kAlignment));
}

/// A query as the pool has it: of the table, without reports
void ConstructQuery(cull::OcclusionQueryReports& reports) {
    reports.reportBytes = 0;
    reports.slotsPerRow = 0;
    reports.rowCount = 0;
    reports.row = 0;
    reports.meshKind = 2;
    reports.state = {};
    reports.nearViews = 0;
    reports.flagCount = 0;
    reports.pSlotFlags = nullptr;
    reports.slotTotal = 0;
    reports.issueFrame = 0;
    reports.reportOffset = 0;
    reports.poolSerial = 0;
    reports.pMemory = nullptr;
    reports.pReportMemory = nullptr;
}

/// A shape's queries on the heap; the buffer stays empty without them
template <typename Query>
void AllocQueries(sead::Buffer<Query>& buffer, sead::Heap* pHeap, s32 count, const unsigned char* pVtable) {
    Query* const pQueries = AllocElements<Query>(pHeap, count);
    if (pQueries == nullptr) return;
    for (s32 i = 0; i < count; ++i) {
        *reinterpret_cast<const void**>(&pQueries[i]) = pVtable + kVirtualTableHeader;
        ConstructQuery(pQueries[i]);
    }
    buffer.setBuffer(count, pQueries);
}

/// A ring of queries: each mark at its last place
void SetUpRing(u32& size, u32 (&marks)[3], u32 count) {
    size = count;
    for (u32& mark : marks) mark = count - 1;
}

}  // namespace

// agl_init_arg_construct
void InitArg::Construct() {
    pHeap = nullptr;
    workHeapSize = 0x500000;
    frameHeapSize = 0x20000;
    pDebugHeap = nullptr;
    privateHeapSize = 0x3000000;
    textureCount = 0x100;
    textureMemorySizes[0] = 0x2000000;
    textureMemorySizes[1] = 0x2000000;
    textureMemorySizes[2] = 0;
    textureMemorySizes[3] = 0;
    uniformRingSize = 0x400000;
    uniformRingBlockCount = 0x400;
    dynamicBlockSize = 0x400;
    dynamicBlockCount = 1;
    for (u32& count : queryPoolCounts) count = 1;
    minPoolSize = 0x1000;
    reserved088 = 0x10;
    reserved08c = 0x80;
    drawFilter.pTop = reinterpret_cast<char*>(&drawFilter + 1) - 4;   // (behind its size)
    drawFilter.size = 0x100;
    drawFilter.pTop[drawFilter.size - 1] = '\0';
    drawFilter.pTop[0] = '\0';
    reserved1a0 = 1;
    hostPcEnabled = 0;
    fromSystemTask = 0;
    renderManager.SetDefaults();
    renderManager.reserved0c0 = 0x400000;
    renderManager.texturesPerHandle = 4;
}

void RenderManager::Construct() {
    pVirtuals = s_RenderManagerVirtuals;
    delegate.pVtable = s_RenderManagerDelegateVirtuals;
    driverQueues.Construct();
    pOwnList = nullptr;
    nn::os::InitializeMutex(&programMutex, true, 0);
    nn::os::InitializeMutex(&immediateMutex, true, 0);
    // (the list's control memory, which the game puts behind it, is the console's)
    auto* const pImmediate = ::new (static_cast<void*>(reserved500)) lyr::CommandList();
    pImmediate->pVtable = s_ImmediateListVirtuals;
    pImmediate->pName = engine::pUntitledName;
    nn::os::InitializeMutex(&copyListMutex, true, 0);
    pCopyList = nullptr;
    pSlotBlock = nullptr;
    pDefaultBlock = nullptr;
    storageClassCount = 0;
    pStorageClasses = nullptr;
    storageClassListCapacity = 0;
    pStorageClassList = nullptr;
    storageClassListCount = 0;
    barrierFlags = BarrierFlags_Made;
    reserved9cd[0] = reserved9cd[1] = reserved9cd[2] = 0;

    nn::os::InitializeMutex(&textureMutex, true, 0);
    textureCount = 0;
    pTextures = nullptr;
    for (UnusedList<RegisteredTexture>& list : releasedTextures) ConstructUnusedList(list);
    handleCount = 0;
    pHandles = nullptr;
    ConstructUnusedList(unusedHandles);
    objectCount = 0;
    pObjects = nullptr;
    ConstructUnusedList(unusedObjects);
    releasedList = 0;
    otherReleasedList = 0;
    firstTextureId = 0;
    textureCursor = 0;
    registeredCount = 0;
    ConstructString(reserveda70);
    logFilterSize = sizeof(logFilterText);
    logFilterText[sizeof(logFilterText) - 1] = '\0';
    pLogFilter = logFilterText;
    constexpr char kLogFilter[] = "untitiled";
    std::memcpy(logFilterText, kLogFilter, sizeof(kLogFilter));
    reservedbd0 = -1;

    nn::os::InitializeMutex(&samplerMutex, true, 0);
    samplers.count = 0;
    samplers.pItems = nullptr;
    ConstructUnusedList(sortedSamplers);
    firstSamplerId = 0;
    samplerCursor = 0;
    usedSamplerCount = 0;
    nn::os::InitializeMutex(&reservedc20, true, 0);
    nn::os::InitializeMutex(&deletedMutex, true, 0);
    for (sead::ListImpl& list : deletedObjects) list.init();
    peakDeletedCount = 0;
    clearFlags = ManagerClearFlag::Made;
    memoryFlags = ManagerMemoryFlag::Made;
    useFlags = ManagerUseFlag::Made;
    flags = ManagerFlag::Made;
    reservedc98 = -1;
    useReport = UseReport::Counter16;
    deletedList = 0;
    otherDeletedList = 0;
    useMemory.Construct(s_RecordMemoryVirtuals, nullptr);
    useAddress = 0;

    // (the delegate's method and the lock's callback are empty functions in the game, each its own: the device's serves)
    GraphicsDevice& device = GetGraphicsDevice();
    pDevice = device.pGfxDevice;
    delegate.pObject = this;
    delegate.pMethod = engine::addresses.pGraphicsDeviceNoOp;
    delegate.methodAdjust = 0;
    device.pCallable = &delegate;
    device.drawLockCallback = static_cast<engine::GuestCode>(reinterpret_cast<uintptr_t>(engine::addresses.pGraphicsDeviceNoOp));
    reserveda70.copy("Default");

    optionFlags = ManagerOptionFlag::Made;
    openCommandBuffers = 0;
    textureObjectCount = 0;
    samplerObjectCount = 0;
    vertexBufferCount = 0;
    bufferObjectCount = 0;
    copyBufferCount = 0;
    queryBufferCount = 0;
    indexBufferCount = 0;
    for (s32& count : reservedd3c) count = 0;
    for (u64& value : reservedd50) value = 0;
    ConstructString(reservedd68);
}

void ScratchHeap::Construct() {
    pVirtuals = s_ScratchHeapVirtuals;
    pHeap = nullptr;
    pSourceCompile = nullptr;
    pFrameHeaps[0] = nullptr;
    pFrameHeaps[1] = nullptr;
    reserved60 = 0;
    reserved68 = 0;
    pArchiveDevice = nullptr;
    pArchive = nullptr;
    pDebugHeap = nullptr;
    pNdsrNetworks = nullptr;
    peakAllocated = 0;
    peakFrameAllocated = 0;
    frameHeapIndex = 0;
    lastFrameHeapIndex = 0;
    pMouseCursorRoom = nullptr;
    pMouseCursor = nullptr;
    mouseCursorMemory.Construct(engine::pGpuMemBlockVirtuals, nullptr);
    // (an empty function, as the render manager's)
    pCallback = engine::addresses.pGraphicsDeviceNoOp;
}

void ScratchHeap::Initialize(sead::Heap* pParent, sead::Heap* pNewDebugHeap, u64 workHeapSize, u64 frameHeapSize, bool withCursor) {
    constexpr s32 kForward = 1;
    pHeap = sead::CreateExpHeap(workHeapSize, sead::SafeString("agl::WorkHeap"), pParent, 8, kForward, true);
    pDebugHeap = pNewDebugHeap;
    for (u64& value : reserved28) value = 0;
    for (sead::Heap*& pFrameHeap : pFrameHeaps) {
        const sead::SafeString name("agl::FrameHeap");
        pFrameHeap = frameHeapSize != 0 ? engine::res::MakeFrameHeap(frameHeapSize, &name, pParent, 1, kForward, false) : nullptr;
    }
    if (!withCursor) return;

    constexpr u32 kCursorSize = 0x20;
    constexpr u32 kMemoryKind = 8;
    // (its constructor runs with the picture, agl_resource_init)
    pMouseCursorRoom = static_cast<TextureSamplerData*>(::operator new(sizeof(TextureSamplerData), pParent, 8));
    TextureData texture;   // (only measured)
    texture.format = TextureFormat::R8_G8_B8_A8_Unorm;
    texture.SetUpShape(DynamicTextureShape::Type_2d, kCursorSize, kCursorSize, 1, 1, DynamicTextureShapeFlag::None, 0);
    GPUMemBlockDesc desc;
    desc.size = texture.shape.size;
    desc.pHeap = pParent;
    desc.alignment = static_cast<u32>(texture.shape.alignment);
    desc.kind = kMemoryKind;
    desc.pName = "agl::PrivateResource(MouseCursor)";
    AllocGPUMemBlockOfKind(mouseCursorMemory, desc, 1);
}

void SystemPrograms::Construct() {
    pVirtuals = s_SystemProgramsVirtuals;
    programs.setBuffer(ProgramCount, programPlaces);
    for (ShaderProgramArchive& archive : archives) archive.Construct();
}

namespace detail {

SEAD_SINGLETON_IMAGE(MemoryPoolHeapMgr);
SEAD_SINGLETON_IMAGE(DrawFilter);
SEAD_SINGLETON_IMAGE(DynamicBlockAllocator);
SEAD_SINGLETON_IMAGE(PrimitiveVertex);
SEAD_SINGLETON_IMAGE(HostPc);
SEAD_SINGLETON_IMAGE(QueryPool);
// (a class without a table of its own)
__attribute__((weak)) extern sead::IDisposer* s_pDebugResourceDisposer;
__attribute__((weak)) extern const unsigned char s_DebugResourceDisposerVirtuals[];

MemoryPoolHeapMgr* CreateMemoryPoolHeapMgr(sead::Heap* pHeap) {
    if (s_pMemoryPoolHeapMgr != nullptr) return s_pMemoryPoolHeapMgr;
    auto* const pMgr = static_cast<MemoryPoolHeapMgr*>(sead::NewSingleton(
        pHeap, sizeof(MemoryPoolHeapMgr), s_MemoryPoolHeapMgrDisposerVirtuals, s_pMemoryPoolHeapMgrDisposer));
    pMgr->pVirtuals = s_MemoryPoolHeapMgrVirtuals;
    nn::os::InitializeMutex(&pMgr->mutex, true, 0);
    pMgr->groups.setBuffer(0, nullptr);
    pMgr->minPoolSize = 0x1000;
    pMgr->flags = MemoryPoolHeapMgrFlag::Shares;
    pMgr->logFlags = 0;
    pMgr->poolSerial = 1;
    for (sead::FixedSafeString<0x20>& filter : pMgr->logFilters) ConstructString(filter);
    s_pMemoryPoolHeapMgr = pMgr;
    return pMgr;
}

GraphicsSettings* CreateGraphicsSettings(sead::Heap* pHeap) {
    if (s_pGraphicsSettings != nullptr) return s_pGraphicsSettings;
    constexpr u16 kTileSize = 0x10;
    auto* const pSettings = static_cast<GraphicsSettings*>(sead::NewSingleton(
        pHeap, sizeof(GraphicsSettings), s_GraphicsSettingsDisposerVirtuals, s_pGraphicsSettingsDisposer));
    pSettings->pVirtuals = s_GraphicsSettingsVirtuals;
    pSettings->flags = 0;
    pSettings->cpuUncachedAttributes = 0;
    pSettings->gpuUncachedAttributes = 0;
    pSettings->tileWidth = kTileSize;
    pSettings->tileHeight = kTileSize;
    for (u16& threshold : pSettings->colorReductionThresholds) threshold = 0;
    for (u32& value : pSettings->reserved1c) value = 0;
    s_pGraphicsSettings = pSettings;
    return pSettings;
}

RenderManager* CreateRenderManager(sead::Heap* pHeap) {
    if (s_pRenderManager != nullptr) return s_pRenderManager;
    auto* const pManager = static_cast<RenderManager*>(
        sead::NewSingleton(pHeap, sizeof(RenderManager), s_RenderManagerDisposerVirtuals, s_pRenderManagerDisposer));
    pManager->Construct();
    s_pRenderManager = pManager;
    return pManager;
}

ScratchHeap* CreateScratchHeap(sead::Heap* pHeap) {
    if (s_pScratchHeap != nullptr) return s_pScratchHeap;
    auto* const pScratch = static_cast<ScratchHeap*>(
        sead::NewSingleton(pHeap, sizeof(ScratchHeap), s_ScratchHeapDisposerVirtuals, s_pScratchHeapDisposer));
    pScratch->Construct();
    s_pScratchHeap = pScratch;
    return pScratch;
}

FrameCounter* CreateFrameCounter(sead::Heap* pHeap) {
    if (s_pFrameCounter != nullptr) return s_pFrameCounter;
    auto* const pCounter = static_cast<FrameCounter*>(
        sead::NewSingleton(pHeap, sizeof(FrameCounter), s_FrameCounterDisposerVirtuals, s_pFrameCounterDisposer));
    pCounter->pVirtuals = s_FrameCounterVirtuals;
    pCounter->flags = FrameCounterFlag::Advances;
    pCounter->frame = 1;
    pCounter->eventValues = 0;
    s_pFrameCounter = pCounter;
    return pCounter;
}

SystemPrograms* CreateSystemPrograms(sead::Heap* pHeap) {
    if (s_pSystemPrograms != nullptr) return s_pSystemPrograms;
    auto* const pPrograms = static_cast<SystemPrograms*>(
        sead::NewSingleton(pHeap, sizeof(SystemPrograms), s_SystemProgramsDisposerVirtuals, s_pSystemProgramsDisposer));
    pPrograms->Construct();
    s_pSystemPrograms = pPrograms;
    return pPrograms;
}

DrawFilter* CreateDrawFilter(sead::Heap* pHeap) {
    if (s_pDrawFilter != nullptr) return s_pDrawFilter;
    auto* const pFilter = static_cast<DrawFilter*>(
        sead::NewSingleton(pHeap, sizeof(DrawFilter), s_DrawFilterDisposerVirtuals, s_pDrawFilterDisposer));
    pFilter->pVtable = s_DrawFilterVirtuals;
    ConstructString(pFilter->text);
    nn::os::InitializeMutex(&pFilter->mutex, true, 0);
    s_pDrawFilter = pFilter;
    return pFilter;
}

DynamicUniformBlock* CreateSystemConstants(sead::Heap* pHeap) {
    if (record::s_pSystemConstants != nullptr) return reinterpret_cast<DynamicUniformBlock*>(record::s_pSystemConstants);
    auto* const pBlock = static_cast<DynamicUniformBlock*>(sead::NewSingleton(
        pHeap, sizeof(DynamicUniformBlock), s_SystemConstantsDisposerVirtuals, s_pSystemConstantsDisposer));
    pBlock->pVirtuals = s_SystemConstantsVirtuals;
    pBlock->memory.Construct(engine::pGpuMemBlockVirtuals, nullptr);
    pBlock->address = 0;
    record::s_pSystemConstants = reinterpret_cast<record::SystemConstants*>(pBlock);
    return pBlock;
}

UniformRing* CreateUniformRing(sead::Heap* pHeap) {
    if (s_pUniformRing != nullptr) return s_pUniformRing;
    auto* const pRing = static_cast<UniformRing*>(
        sead::NewSingleton(pHeap, sizeof(UniformRing), s_UniformRingDisposerVirtuals, s_pUniformRingDisposer));
    pRing->pVirtuals = s_UniformRingVirtuals;
    pRing->memory.Construct(engine::pGpuMemBlockVirtuals, nullptr);
    pRing->blockCount = 0;
    pRing->pBlocks = nullptr;
    pRing->blockCursor = 0;
    pRing->offset = 0;
    pRing->allocationCount = 0;
    pRing->allocatedSize = 0;
    pRing->peakAllocationCount = 0;
    pRing->peakAllocatedSize = 0;
    pRing->frameBank = 0;
    s_pUniformRing = pRing;
    return pRing;
}

DynamicBlockAllocator* CreateDynamicBlockAllocator(sead::Heap* pHeap) {
    if (s_pDynamicBlockAllocator != nullptr) return s_pDynamicBlockAllocator;
    auto* const pBlocks = static_cast<DynamicBlockAllocator*>(sead::NewSingleton(
        pHeap, sizeof(DynamicBlockAllocator), s_DynamicBlockAllocatorDisposerVirtuals, s_pDynamicBlockAllocatorDisposer));
    pBlocks->pVirtuals = s_DynamicBlockAllocatorVirtuals;
    pBlocks->memory.Construct(engine::pGpuMemBlockVirtuals, nullptr);
    pBlocks->blockCount = 0;
    pBlocks->pBlocks = nullptr;
    for (UniformRing::FrameEnd& end : pBlocks->frameEnds) end = {};
    pBlocks->blockCursor = 0;
    pBlocks->offset = 0;
    pBlocks->allocationCount = 0;
    pBlocks->allocatedSize = 0;
    pBlocks->peakAllocationCount = 0;
    pBlocks->peakAllocatedSize = 0;
    pBlocks->frameBank = 0;
    s_pDynamicBlockAllocator = pBlocks;
    return pBlocks;
}

gsys::QueryPool* CreateQueryPool(sead::Heap* pHeap) {
    if (gsys::s_pQueryPool != nullptr) return gsys::s_pQueryPool;
    auto* const pPool = static_cast<gsys::QueryPool*>(
        sead::NewSingleton(pHeap, sizeof(gsys::QueryPool), s_QueryPoolDisposerVirtuals, s_pQueryPoolDisposer));
    pPool->pVirtuals = s_QueryPoolVirtuals;
    pPool->cursor = 0;
    pPool->reserved1c = 0;
    pPool->allocatedSlots = 0;
    pPool->peakAllocatedSlots = 0;
    pPool->reportMemory.Construct(engine::pOcclusionQueryMemoryVirtuals, nullptr);
    pPool->flagCapacity = 0;
    pPool->pFlags = nullptr;
    pPool->boxRing = {};
    pPool->sphereRing = {};
    pPool->cylinderRing = {};
    pPool->blockRingSize = 0;
    for (u32& mark : pPool->blockMark) mark = 0;
    pPool->blockIndex = 0;
    pPool->status = 0;
    pPool->allocationCount = 0;
    pPool->peakAllocationCount = 0;
    pPool->boxes.setBuffer(0, nullptr);
    pPool->spheres.setBuffer(0, nullptr);
    pPool->cylinders.setBuffer(0, nullptr);
    pPool->blockCount = 0;
    pPool->pBlocks = nullptr;
    pPool->frameSlot = 0;
    gsys::s_pQueryPool = pPool;
    return pPool;
}

DebugResource* CreateDebugResource(sead::Heap* pHeap) {
    if (s_pDebugResource != nullptr) return s_pDebugResource;
    s_pDebugResource = static_cast<DebugResource*>(
        sead::NewSingleton(pHeap, sizeof(DebugResource), s_DebugResourceDisposerVirtuals, s_pDebugResourceDisposer));
    return s_pDebugResource;
}

gsys::SystemTextures* CreateSystemTextures(sead::Heap* pHeap) {
    if (s_pPrimitiveTextures == nullptr) {
        auto* const pTextures = static_cast<PrimitiveTextures*>(sead::NewSingleton(
            pHeap, sizeof(PrimitiveTextures), s_PrimitiveTexturesDisposerVirtuals, s_pPrimitiveTexturesDisposer));
        pTextures->pVirtuals = s_PrimitiveTexturesVirtuals;
        for (TextureSamplerData*& pTexture : pTextures->pTextures) pTexture = nullptr;
        for (const PrimitiveTextures::MaterialTexture*& pTexture : pTextures->pMaterialTextures) pTexture = nullptr;
        for (u64& value : pTextures->reserved1c0) value = 0;
        constexpr u16 kTextureSize = 4;
        pTextures->textureSize = kTextureSize;
        s_pPrimitiveTextures = pTextures;
    }
    return reinterpret_cast<gsys::SystemTextures*>(s_pPrimitiveTextures);
}

PrimitiveShapeMeshes* CreatePrimitiveMeshes(sead::Heap* pHeap) {
    if (s_pPrimitiveMeshes != nullptr) return s_pPrimitiveMeshes;
    auto* const pMeshes = static_cast<PrimitiveShapeMeshes*>(
        sead::NewSingleton(pHeap, NN_OFFSETOF(PrimitiveShapeMeshes, disposer), s_PrimitiveMeshesDisposerVirtuals,
                           s_pPrimitiveMeshesDisposer));
    pMeshes->pVirtuals = s_PrimitiveMeshesVirtuals;
    ConstructMeshes(pMeshes->quad);
    ConstructMeshes(pMeshes->screenQuad);
    ConstructMeshes(pMeshes->box);
    ConstructMeshes(pMeshes->pyramid);
    ConstructMeshes(pMeshes->disc);
    ConstructMeshes(pMeshes->sphere);
    ConstructMeshes(pMeshes->hemisphere);
    ConstructMeshes(pMeshes->cylinder);
    ConstructMeshes(pMeshes->capsule);
    ConstructMeshes(pMeshes->cone);
    ConstructMeshes(pMeshes->torus);
    ConstructMeshes(pMeshes->icosphere);
    s_pPrimitiveMeshes = pMeshes;
    return pMeshes;
}

PrimitiveShapeVertexArrays* CreatePrimitiveVertexArrays(sead::Heap* pHeap) {
    if (s_pPrimitiveVertexArrays != nullptr) return s_pPrimitiveVertexArrays;
    auto* const pArrays = static_cast<PrimitiveShapeVertexArrays*>(sead::NewSingleton(
        pHeap, sizeof(PrimitiveShapeVertexArrays), s_PrimitiveVertexArraysDisposerVirtuals, s_pPrimitiveVertexArraysDisposer));
    pArrays->pVirtuals = s_PrimitiveVertexArraysVirtuals;
    for (VertexArray* pArray : {&pArrays->box, &pArrays->boxMeshVertices, &pArrays->cone, &pArrays->cylinder, &pArrays->capsule,
                                &pArrays->sphereLevelPositions, &pArrays->sphereLevels, &pArrays->quadPositions,
                                &pArrays->quadWithNormals, &pArrays->screenQuadPositions, &pArrays->screenQuad, &pArrays->disc,
                                &pArrays->pyramidPositions, &pArrays->pyramid, &pArrays->hemisphere, &pArrays->icosphere,
                                &pArrays->attributeHolder}) {
        pArray->Construct();
    }
    pArrays->attributeHolderBuffer.Construct();
    pArrays->attributeHolderMemory.Construct(s_VertexMemoryVirtuals, nullptr);
    s_pPrimitiveVertexArrays = pArrays;
    return pArrays;
}

PrimitiveVertex* CreatePrimitiveVertex(sead::Heap* pHeap) {
    if (s_pPrimitiveVertex != nullptr) return s_pPrimitiveVertex;
    auto* const pVertex = static_cast<PrimitiveVertex*>(
        sead::NewSingleton(pHeap, sizeof(PrimitiveVertex), s_PrimitiveVertexDisposerVirtuals, s_pPrimitiveVertexDisposer));
    pVertex->pVirtuals = s_PrimitiveVertexVirtuals;
    for (VertexBuffer& buffer : pVertex->buffers) buffer.Construct();
    for (GPUMemBlockBase& memory : pVertex->memories) memory.Construct(s_VertexMemoryVirtuals, nullptr);
    s_pPrimitiveVertex = pVertex;
    return pVertex;
}

HostPc* CreateHostPc(sead::Heap* pHeap) {
    if (s_pHostPc != nullptr) return s_pHostPc;
    auto* const pHostPc =
        static_cast<HostPc*>(sead::NewSingleton(pHeap, sizeof(HostPc), s_HostPcDisposerVirtuals, s_pHostPcDisposer));
    pHostPc->pVirtuals = s_HostPcVirtuals;
    pHostPc->pFileDevice = nullptr;
    pHostPc->fileCount = 0;
    pHostPc->pFiles = nullptr;
    nn::os::InitializeMutex(&pHostPc->mutex, true, 0);
    pHostPc->flags = 0;
    ConstructString(pHostPc->command);
    pHostPc->command.copy("%AGL_ROOT%/tools/bat/perforce_save.bat");
    s_pHostPc = pHostPc;
    return pHostPc;
}

// ---- Their set-up

// agl_memory_pool_heap_mgr_init
void InitializeMemoryPoolHeapMgr(MemoryPoolHeapMgr* pMgr, sead::Heap* pHeap) {
    constexpr s32 kMaxGroups = 0x2000;
    pMgr->groups.allocBuffer(kMaxGroups, pHeap, 8);
    pMgr->groups.clear();
}

// agl_draw_filter_init
void DrawFilter::Initialize(const SetupStringBuffer& newText) {
    if (newText.pTop[0] == '\0') {
        text.clear();
        return;
    }
    text.copy(",");
    text.append(newText.pTop, sead::SafeString(newText.pTop).calcLength());
}

// agl_dynamic_uniform_block_init
void InitializeUniformRing(UniformRing* pRing, const BlockAllocatorArg& arg) {
    if (auto* const pBlocks = AllocElements<UniformRing::Block>(arg.pHeap, static_cast<s32>(arg.blockCount))) {
        for (u32 i = 0; i < arg.blockCount; ++i) pBlocks[i].block.ConstructOfGame();
        pRing->blockCount = arg.blockCount;
        pRing->pBlocks = pBlocks;
    }
    if (arg.size != 0) {
        constexpr u32 kMemoryKind = 2;
        GPUMemBlockDesc desc;
        desc.size = arg.size;
        desc.pHeap = arg.pHeap;
        desc.alignment = kUniformBlockAlignment;
        desc.kind = kMemoryKind;
        desc.pName = "agl::utl::DynamicUniformBlockAllocator";
        AllocGPUMemBlockOfKind(pRing->memory, desc, 1);
    }
    for (UniformRing::FrameEnd& end : pRing->frameEnds) end = {arg.blockCount - 1, static_cast<u32>(arg.size) - 1};
}

// agl_dynamic_block_alloc_b
void DynamicBlockAllocator::Initialize(const BlockAllocatorArg& arg) {
    if (ShaderStorageBlock* const pNew = AllocElements<ShaderStorageBlock>(arg.pHeap, static_cast<s32>(arg.blockCount))) {
        for (u32 i = 0; i < arg.blockCount; ++i) pNew[i].ConstructOfGame();
        blockCount = arg.blockCount;
        pBlocks = pNew;
    }
    constexpr u32 kAlignment = 0x20;
    constexpr u32 kMemoryKind = 0x400;
    GPUMemBlockDesc desc;
    desc.size = arg.size;
    desc.pHeap = arg.pHeap;
    desc.alignment = kAlignment;
    desc.kind = kMemoryKind;
    desc.pName = "agl::utl::DynamicShaderStorageBlockAllocator";
    AllocGPUMemBlockOfKind(memory, desc, 1);
}

const ShaderStorageBlock& DynamicBlockAllocator::Allocate(u32 size, u32 alignment) {
    const u32 limit = static_cast<u32>(memory.GetSize());
    nn::os::AtomicRef<u32> nextByte(offset);
    u32 old = nextByte.load(nn::os::MemoryOrder_Relaxed);
    u32 begin = 0;
    u32 skipped = 0;   // (of the memory's end)
    do {
        begin = nn::util::AlignUp(old, alignment);
        const bool isPastEnd = u64(begin) + size > limit;
        skipped = isPastEnd ? limit - old : 0;
        if (isPastEnd) begin = 0;
    } while (!nextByte.compare_exchange_weak(old, begin + size));

    nn::os::AtomicRef<u32> nextBlock(blockCursor);
    u32 index = nextBlock.load(nn::os::MemoryOrder_Relaxed);
    while (!nextBlock.compare_exchange_weak(index, (index + 1) % blockCount)) {
    }
    ShaderStorageBlock& block = pBlocks[index < blockCount ? index : 0];

    GPUMemAddress address(memory);
    address.offset += begin;
    block.SetAlignment(alignment);
    block.SetStorage(address, size);
    nn::os::AtomicRef<s32>(allocationCount).fetch_add(1);
    nn::os::AtomicRef<s32>(allocatedSize).fetch_add(static_cast<s32>(size + skipped));
    return block;
}

// agl_dynamic_block_alloc_c
void InitializeQueryPool(gsys::QueryPool* pPool, const QueryPoolArg& arg) {
    gsys::QueryPool& pool = *pPool;
    const u32 slotCount = arg.counts[0] + arg.counts[1] + arg.counts[2] + arg.counts[3];
    constexpr u32 kAlignment = 0x10;
    constexpr u32 kMemoryKind = 0x20;
    constexpr s32 kReportSize = 0x20;   // (the memory's copies: one for each byte of a report)
    GPUMemBlockDesc desc;
    desc.size = slotCount;
    desc.pHeap = arg.pHeap;
    desc.alignment = kAlignment;
    desc.kind = kMemoryKind;
    desc.pName = "agl::utl::DynamicOcclusionQueryAllocator";
    AllocGPUMemBlockOfKind(pool.reportMemory, desc, kReportSize);
    // (from the thread's current heap, not the argument's)
    if (u8* const pFlags = AllocElements<u8>(nullptr, static_cast<s32>(slotCount))) {
        nn::util::FillMemory(pFlags, 0, slotCount);
        pool.flagCapacity = slotCount;
        pool.pFlags = pFlags;
    }
    const GPUMemBlockBase& memory = pool.reportMemory;
    nn::util::FillMemory(static_cast<u8*>(memory.GetMemoryPool()->GetCpuAddress()) + memory.GetMemoryPoolOffset(), 0,
                         memory.GetSize());
    SetUpRing(pool.capacity, pool.frameCursor, slotCount);

    AllocQueries(pool.boxes, arg.pHeap, static_cast<s32>(arg.counts[0]), engine::pBoxQueryVtable);
    for (s32 i = 0; i < pool.boxes.size(); ++i) {
        constexpr f32 kMax = std::numeric_limits<f32>::max();
        pool.boxes[i].min = {kMax, kMax, kMax};
        pool.boxes[i].max = {-kMax, -kMax, -kMax};
    }
    AllocQueries(pool.spheres, arg.pHeap, static_cast<s32>(arg.counts[1]), engine::pSphereQueryVtable);
    for (s32 i = 0; i < pool.spheres.size(); ++i) {
        pool.spheres[i].center = {0.0f, 0.0f, 0.0f};
        pool.spheres[i].radius = 0.0f;
    }
    AllocQueries(pool.cylinders, arg.pHeap, static_cast<s32>(arg.counts[2]), engine::pCylinderQueryVtable);
    for (s32 i = 0; i < pool.cylinders.size(); ++i) {
        CylinderQuery& cylinder = pool.cylinders[i];
        cylinder.meshKind = 1;
        cylinder.position = {0.0f, 0.0f, 0.0f};
        cylinder.radius = 1.0f;
        cylinder.height = 1.0f;
    }
    const s32 blockCount = static_cast<s32>(arg.counts[3]);
    if (gsys::QueryBlock* const pBlocks = AllocElements<gsys::QueryBlock>(arg.pHeap, blockCount)) {
        for (s32 i = 0; i < blockCount; ++i) {
            *reinterpret_cast<const void**>(&pBlocks[i]) = engine::pOcclusionQueryVirtuals;
            ConstructQuery(pBlocks[i]);
        }
        pool.blockCount = arg.counts[3];
        pool.pBlocks = pBlocks;
    }
    SetUpRing(pool.boxRing.size, pool.boxRing.marks, arg.counts[0]);
    SetUpRing(pool.sphereRing.size, pool.sphereRing.marks, arg.counts[1]);
    SetUpRing(pool.cylinderRing.size, pool.cylinderRing.marks, arg.counts[2]);
    SetUpRing(pool.blockRingSize, pool.blockMark, arg.counts[3]);
}

// agl_primitive_vertex_init
void PrimitiveVertex::Initialize(sead::Heap* pHeap) {
    constexpr nn::util::Float4 kVertices[Count] = {{1.0f, 1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, {}};
    constexpr u32 kAlignment = 4;
    for (s32 i = 0; i < Count; ++i) {
        GPUMemBlockBase& memory = memories[i];
        GPUMemBlockDesc desc;
        desc.size = 1;
        desc.pHeap = pHeap;
        desc.alignment = kAlignment;
        desc.pName = "agl::PrimitiveVertex";
        AllocGPUMemBlockOfKind(memory, desc, sizeof(nn::util::Float4));   // (a copy for each byte)
        nn::util::CopyMemory(static_cast<u8*>(memory.GetMemoryPool()->GetCpuAddress()) + memory.GetMemoryPoolOffset(),
                             &kVertices[i], sizeof(nn::util::Float4));
        buffers[i].SetUp(GetGPUMemAddress(memory, 0), sizeof(nn::util::Float4), sizeof(nn::util::Float4));
        buffers[i].SetElement(0, static_cast<u32>(nn::gfx::NvnFormat::Rgba32f), 0, false);
    }
}

// agl_hostpc_init
void HostPc::Initialize(const HostPcArg& arg, sead::Heap* pDebugHeap) {
    // The game makes its table of files and its node of the debug menu here
    if (pDebugHeap != nullptr) engine::Fatal("a host PC link with a debug heap");   // DEVIATION(no-debug-heap)
    constexpr u32 kEnabled = 1u << 0;
    flags = (flags & ~kEnabled) | arg.enabled;
}

}  // namespace detail

}  // namespace agl
