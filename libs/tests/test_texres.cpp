// The texture manager (agl_TextureRequest.cpp, agl_TextureData.cpp, agl_CompactibleHeap.cpp, agl_TextureReplace.cpp,
// agl_TexResMgr.cpp): name keys, the UnifyTex lookup, references and the cache, which texture a failed load gets, the
// heap, making and evicting textures, and a Replace's steps
#include <cstdlib>
#include "test_resource_backend.h"
#include <cstring>
#include <set>

#include "agl/agl_TexResMgr.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_TextureData.h"
#include "agl/agl_CompactibleHeap.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_Device.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/util/util_Hash.h"
#include "test_harness.h"

namespace {

agl::TextureDataMgr g_Textures;
s32 g_Evicted = 0;        // OnTextureDestroyed
s32 g_Messages = 0;
s32 g_Registrations = 0;  // textures put in the pool
s32 g_Rebinds = 0;
s32 g_Moving = 0;
s32 g_Notified[2] = {};   // a Replace's owner told: dropped, finished
std::set<void*> g_Allocated;
bool g_NoUnits = true;    // (the first tests' manager has no memory for a new texture)

void* Allocate(u64 size, s32 alignment) {
    const u64 align = static_cast<u64>(alignment < 0 ? -alignment : alignment);
    void* p = std::aligned_alloc(align < 16 ? 16 : align, (size + 0xfff) & ~u64{0xfff});
    g_Allocated.insert(p);
    return p;
}

}  // namespace

agl::TextureDataMgr* agl::s_pTextureDataMgr = &g_Textures;

// The resource system's job queue and the game's waits (a texture file's handle is let go: nothing is pending)
namespace engine {
void WaitForChange(nn::os::AtomicRef<u64>, u64&, u64) {}
void WakeWaiters(nn::os::AtomicRef<u64>, u64&) {}
}  // namespace engine
namespace engine::res {
void* GetThreadContext(ThreadContextTable*) { return nullptr; }   // no thread has a context
bool ChangeUnitHolders(ResourceUnit&, s32) { return true; }
void QueueUnitRelease(ResourceMgr&, ResourceUnit&) {}
void ResourceListener::OnStatus(HandleStatus, const char* const*, s32) {}
void ResourceListener::OnRequest(const sead::SafeString&, const FileLoadArg&) {}
BinaryResource* CastBinaryResource(Resource*) { return nullptr; }
PagedHeap* CastPagedHeap(sead::Heap*) { return nullptr; }
PagedHeap* CastSourcePagedHeap(sead::Heap*) { return nullptr; }
bool BinaryResource::SetUp() { return false; }
// a unit let go (engine_UnitUnload.cpp, through the manager's cache clears): never here
bool ResourceUnit::TakeBack() { return false; }
void ResourceUnit::LeaveTree() {}
s32 CancelJob(engine::JobQueue*, engine::Job*, bool) { return 0; }
bool BinaryResource::CleanUp() { return true; }
void BinaryResource::Finalize() {}
void Resource::Destroy() {}
sead::Heap* CastSourceHeap(sead::Heap*) { return nullptr; }
void UnitHeap::Destroy() {}
bool BinaryResource::Create(void*, u32, sead::Heap*) { return false; }
}  // namespace engine::res
namespace sead {
u64 Heap::GetSize() const { return 0; }
u64 Heap::GetMaxAllocatableSize(s32) { return 0; }
bool Heap::IsInside(const void*) { return false; }
u64 Heap::DestroyToParent(s32) { return 0; }
}  // namespace sead
namespace engine {
// the manager's load job: nothing loaded
void SubmitJob(JobPool*, JobSubmit& submit) { static_cast<const res::LoadJobArg*>(submit.pArg)->pHandle->status = engine::res::HandleStatus::NoUnit; }
void Job::RunQueued() {}
void JobRunListener::Tell(JobRunMessage&) {}
void JobQueue::Signal() {}
void JobQueue::MoveLevel(bool*, s32) {}
void JobQueue::WakeThreads(s8, const JobThread*) {}
void JobQueue::Lock() {}
void JobQueue::Unlock() {}
}  // namespace engine
const char engine::pEmptyString[] = "";
static engine::res::ThreadContextTable* const s_pNoContexts = nullptr;
static engine::res::ResourceListener s_ResourceListener;
static engine::res::ResourceMgr s_ResourceMgr = [] {   // no loader threads, no units, no pack
    engine::res::ResourceMgr mgr{};
    mgr.ppPriorityContexts = &s_pNoContexts;
    mgr.ppHoldContexts = &s_pNoContexts;
    mgr.ppPackContexts = &s_pNoContexts;
    mgr.pListener = &s_ResourceListener;
    return mgr;
}();
engine::res::ResourceMgr* engine::res::s_pResourceMgr = &s_ResourceMgr;

// The engine calls of the tested units: no memory for a new texture, nothing loaded
namespace agl {
bool TextureMemberCall::IsSet() const { return false; }
void TextureNameResolverCall::Resolve(sead::BufferedSafeString&, const char**, const char**, const ResFileTex*) const {}
void* AllocateObject(u64 size, sead::Heap*, s32 alignment) { return Allocate(size, alignment); }
void TextureUser::Notify(TexData&, void*) {}
void ReplaceOwner::OnReplaceDone(const u32&, TexData&, bool finished) { ++g_Notified[finished ? 1 : 0]; }
void ConstructPoolContext(TexturePoolContext&) {}
void InitializePoolContext(TexturePoolContext&, u64, void*) {}
void FinalizePoolContext(TexturePoolContext&) {}
void DestroyPoolContext(TexturePoolContext&) {}
void ConstructHeapMover(HeapMover&, sead::Heap*, s32) {}
void SetHeapMoverWork(HeapMover&, u64, u64) {}
void DestroyHeapMover(HeapMover&) {}
void CopyMovedBytes(u64 to, u64 from, u64 size) { std::memmove(reinterpret_cast<void*>(to), reinterpret_cast<const void*>(from), size); }
void DeleteObject(void*, u64) {}
const void* GetCompactionThreadFunction() { return nullptr; }
const void* GetReplaceThreadFunction() { return nullptr; }
const void* GetRetryThreadFunction() { return nullptr; }
u64 GetPoolPageSize() { return 0x1000; }
bool OnTextureLoad(TextureDataUnit&, const void*, bool) { return false; }
void OnTextureInitialized(TextureDataUnit&, const void*, bool) {}
void OnTextureRebind(TextureDataUnit&, const TexData&) { ++g_Rebinds; }
void SetTextureMoving(const void*) { ++g_Moving; }
void OnTextureCached(TextureDataUnit&, bool) {}
void OnTextureDestroyed(TextureDataUnit&) { ++g_Evicted; }
u64 GetTextureEvictionThreshold(u64, u64 threshold) { return threshold; }
}  // namespace agl
// sead's heaps and threads: the heap's memory the test's own, no thread
namespace sead {
void* Heap::TryAlloc(usize size, s32 alignment) { return g_NoUnits ? nullptr : Allocate(size, alignment); }
void Heap::Free(void* pMemory) {
    if (g_Allocated.erase(pMemory) != 0) std::free(pMemory);
}
void Heap::Destroy() {}
u64 Heap::Adjust() { return 0; }
bool Thread::SendMessage(s64, MessageQueue::BlockType) {
    ++g_Messages;
    return true;
}
void Thread::Start() {}
void Thread::QuitAndWait() {}
void Thread::Delete() {}
}  // namespace sead

namespace {

using Node = sead::TreeMap<agl::TexNameKey, agl::TextureDataUnit*>::Node;
alignas(8) u8 g_Nodes[sizeof(Node) * 8];
agl::TextureDataUnit g_Data[4];

/// A texture in the manager: ready, its references none and in the cache
agl::TextureDataUnit& AddTexture(s32 index, const char* pName) {
    agl::TextureDataUnit& data = g_Data[index];
    data.flags = nn::util::ToUnderlying(agl::TextureDataUnit::Flag::Ready);
    data.memory.heapAndFlags = nn::util::ToUnderlying(agl::TextureMemory::Flag::Evictable);
    Node* pNode = g_Textures.textures.Insert(agl::TexNameKey::Make(pName));
    pNode->value = &data;
    g_Textures.cache.pushBack(&data);
    return data;
}

void SetUp() {
    g_Textures.textures.freeNodes.setWork(g_Nodes, sizeof(Node), 8);
    g_Textures.textures.capacity = 8;
    g_Textures.cache.offset = static_cast<s32>(NN_OFFSETOF(agl::TextureDataUnit, cacheLink));
    AddTexture(0, "Tree_Alb");
    AddTexture(1, "Error");
    AddTexture(2, "Default");
    AddTexture(3, "Fallback");
}

void TestNameKeys() {
    const agl::TexNameKey a = agl::TexNameKey::Make("Tree_Alb");
    NN_TEST_CHECK(a.hash == agl::CalcTextureNameHash("Tree_Alb"));
    NN_TEST_CHECK(std::strcmp(a.pName, "Tree_Alb") == 0);
    NN_TEST_CHECK(a == agl::TexNameKey::Make("Tree_Alb"));
    NN_TEST_CHECK(!(a == agl::TexNameKey::Make("Tree_Nrm")));
    const agl::TexNameKey b = agl::TexNameKey::Make("Tree_Nrm");
    NN_TEST_CHECK(a.Compare(b) == -b.Compare(a));
    NN_TEST_CHECK(g_Textures.Find("Tree_Alb") == &g_Data[0].texture);
    NN_TEST_CHECK(g_Textures.Find(agl::TexNameKey::Make("Missing")) == nullptr);
}

void TestUnifyTable() {
    agl::UnifyTexTable::Node before;
    agl::UnifyTexTable::Node node;
    node.hash = nn::util::CalculateMurmur3Hash32("Leaf_A", 0);
    node.pName = "Leaf_A";
    node.pTarget = "Leaf_Shared";
    before.pNext = &node;
    agl::UnifyTexTable::Node* buckets[4] = {};
    buckets[node.hash & 3] = &before;
    agl::UnifyTexTable table;
    table.bucketCount = 4;
    table.ppBuckets = buckets;
    table.hashCount = 4;
    NN_TEST_CHECK(table.Find("Leaf_A") != nullptr && std::strcmp(table.Find("Leaf_A"), "Leaf_Shared") == 0);
    NN_TEST_CHECK(table.Find("Leaf_B") == nullptr);
}

void TestReferences() {
    agl::TextureDataUnit& data = g_Data[0];
    const agl::TexNameKey key = agl::TexNameKey::Make("Tree_Alb");
    NN_TEST_CHECK(data.cacheLink.isLinked());
    NN_TEST_CHECK(g_Textures.Take(key, nullptr) == &data);
    const auto evictable = [&] { return data.memory.Has(agl::TextureMemory::Flag::Evictable); };
    NN_TEST_CHECK(data.references == 1 && !data.cacheLink.isLinked() && !evictable());
    NN_TEST_CHECK(g_Textures.Take(key, nullptr) == &data && data.references == 2 && !evictable());
    NN_TEST_CHECK(g_Textures.Release(key, nullptr) == 1);
    NN_TEST_CHECK(g_Textures.Release(key, nullptr) == 0);
    NN_TEST_CHECK(data.references == 0 && data.cacheLink.isLinked() && evictable());
    // in the cache, and unknown: -1
    NN_TEST_CHECK(g_Textures.Release(key, nullptr) == -1);
    NN_TEST_CHECK(g_Textures.Release(agl::TexNameKey::Make("Missing"), nullptr) == -1);

    // a listener stays with its texture until its release; an alias (sharing another's memory) is evicted at 0
    agl::TextureListener listener;
    NN_TEST_CHECK(g_Textures.Take(key, &listener) == &data && data.listeners.count == 1);
    NN_TEST_CHECK(g_Textures.Release(key, &listener) == 0 && data.listeners.count == 0);
    // a release without its listener leaves the listeners left their references
    NN_TEST_CHECK(g_Textures.Take(key, &listener) == &data && data.references == 1);
    NN_TEST_CHECK(g_Textures.Release(key, nullptr) == 1 && data.references == 1 && !data.cacheLink.isLinked());
    NN_TEST_CHECK(g_Textures.Release(key, &listener) == 0 && data.listeners.count == 0 && data.cacheLink.isLinked());
    sead::ListNode target{};
    NN_TEST_CHECK(g_Textures.Take(key, nullptr) == &data);
    data.shareLink.prev = &target;
    NN_TEST_CHECK(g_Textures.Release(key, nullptr) == 0 && g_Evicted == 1 && !data.cacheLink.isLinked());
    data.shareLink.prev = nullptr;
    g_Textures.cache.pushBack(&data);
}

void SetSystem(agl::SystemTexture& texture, const char* pName) {
    texture.key = agl::TexNameKey::Make(pName);
}

void TestFailedLoads() {
    static agl::TexResMgr mgr;
    SetSystem(mgr.errorTexture, "");
    SetSystem(mgr.defaultTexture, "");
    SetSystem(mgr.fallbackTexture, "");
    agl::TexRequest req;
    req.pName = "Rock_Alb";
    const agl::TexNameKey key = agl::TexNameKey::Make(req.pName);
    const agl::TextureFileRequest request{&mgr, &key, &key, &req};

    // nothing to load: nothing, whatever the manager has
    agl::TextureRequestResult result = agl::RegisterTextureFile(request, nullptr, engine::res::HandleStatus::NoUnit);
    NN_TEST_CHECK(result.pTexture == nullptr && result.status == 0);
    // another failure: the error texture, when it has one
    result = agl::RegisterTextureFile(request, nullptr, engine::res::HandleStatus::NotFound);
    NN_TEST_CHECK(result.pTexture == nullptr && result.status == 0);
    SetSystem(mgr.errorTexture, "Error");
    result = agl::RegisterTextureFile(request, nullptr, engine::res::HandleStatus::NotFound);
    NN_TEST_CHECK(result.pTexture == &g_Data[1].texture && result.status == 0 && g_Data[1].references == 1);
    // a file without a description: the error texture too
    result = agl::RegisterTextureFile(request, nullptr, engine::res::HandleStatus::Loaded);
    NN_TEST_CHECK(result.pTexture == &g_Data[1].texture && result.status == 0 && g_Data[1].references == 2);

    // a missing file without a fallback name: nothing
    result = agl::RegisterTextureFile(request, nullptr, engine::res::HandleStatus::NoMemory);
    NN_TEST_CHECK(result.pTexture == nullptr && result.status == 0);
    // with one: its alias, which takes memory there is none of here, so the default texture
    SetSystem(mgr.fallbackTexture, "Fallback");
    SetSystem(mgr.defaultTexture, "Default");
    result = agl::RegisterTextureFile(request, nullptr, engine::res::HandleStatus::NoOwnHeap);
    NN_TEST_CHECK(result.pTexture == &g_Data[2].texture && result.status == agl::TextureRequestResult::Status_Failed);
    NN_TEST_CHECK(g_Data[2].references == 1 && g_Messages == 0);
    // without a default texture: none
    SetSystem(mgr.defaultTexture, "");
    result = agl::RegisterTextureFile(request, nullptr, engine::res::HandleStatus::NoMemory);
    NN_TEST_CHECK(result.pTexture == nullptr && result.status == agl::TextureRequestResult::Status_Failed);
}

}  // namespace

namespace {

// ---- the heap, and a manager over it ----

struct MockResBackend final : nn::gfx::ResourceBackend {
        TEST_RESOURCE_BACKEND_NVN_PROCS
    u32 GetDeviceInteger(const nn::gfx::Device*, u32) override { return 0; }
    u64 GetTextureHandle(const nn::gfx::Device*, s32, s32) override { return 0; }
    u64 GetImageHandle(const nn::gfx::Device*, s32) override { return 0; }
    void MemoryPoolFinalize(NvnMemoryPoolObject*) override {}
    nn::gfx::NvnMemoryPoolFlags MemoryPoolGetFlags(NvnMemoryPoolObject*) override { return nn::gfx::NvnMemoryPoolFlags::None; }
    void MemoryPoolFlushMappedRange(NvnMemoryPoolObject*, s64, u64) override {}
    void MemoryPoolInvalidateMappedRange(NvnMemoryPoolObject*, s64, u64) override {}
    void BufferInit(NvnBufferObject*, const nn::gfx::Device*, NvnMemoryPoolObject*, s64, u64) override {}
    void BufferFinalize(NvnBufferObject*) override {}
    u64 BufferGetAddress(const NvnBufferObject*) override { return 0x8000; }
    void* BufferMap(const NvnBufferObject*) override { return nullptr; }
    void BufferFlushMappedRange(const NvnBufferObject*, s64, u64) override {}
    void BufferInvalidateMappedRange(const NvnBufferObject*, s64, u64) override {}
    void TextureCalcSizes(const nn::gfx::Device*, const nn::gfx::TextureDesc&, u64* pSize, u64* pAlign, u64*, u32*) override {
        if (pSize) *pSize = 0x1000;
        if (pAlign) *pAlign = 0x100;
    }
    bool TextureInit(NvnTextureObject*, const nn::gfx::Device*, const nn::gfx::TextureDesc&, NvnMemoryPoolObject*, s64) override { return true; }
    void TextureFinalize(NvnTextureObject*) override {}
    void TextureBuilderFill(NvnTextureBuilderObject*, const nn::gfx::Device*, const nn::gfx::TextureDesc&) override {}
    nn::gfx::NvnTextureTarget TextureGetTarget(const NvnTextureObject*) override { return nn::gfx::NvnTextureTarget::Target1d; }
    s32 TextureGetWidth(const NvnTextureObject*) override { return 0; }
    s32 TextureGetHeight(const NvnTextureObject*) override { return 0; }
    s32 TextureGetDepth(const NvnTextureObject*) override { return 0; }
    nn::gfx::NvnFormat TextureGetFormat(const NvnTextureObject*) override { return nn::gfx::NvnFormat::None; }
    nn::gfx::NvnTextureFlags TextureGetFlags(const NvnTextureObject*) override { return nn::gfx::NvnTextureFlags::None; }
    u64 TextureGetAddress(const NvnTextureObject*) override { return 0; }
    void TextureWriteTexels(const NvnTextureObject*, const NvnTextureViewObject*, const nn::gfx::CopyRegion*, const void*) override {}
    void TextureReadTexels(const NvnTextureObject*, const NvnTextureViewObject*, const nn::gfx::CopyRegion*, void*) override {}
    void TextureFlushTexels(const NvnTextureObject*, const NvnTextureViewObject*, const nn::gfx::CopyRegion*) override {}
    void TextureInvalidateTexels(const NvnTextureObject*, const NvnTextureViewObject*, const nn::gfx::CopyRegion*) override {}
    void MemoryPoolBuilderFill(NvnMemoryPoolBuilderObject*, NvnDeviceObject*, void*, u64,
                               nn::gfx::NvnMemoryPoolFlags) override {}
    void MemoryPoolBuilderSet(NvnMemoryPoolBuilderObject*, NvnDeviceObject*, nn::gfx::NvnMemoryPoolFlags, void*, u64) override {}
    void* MemoryPoolMap(NvnMemoryPoolObject*) override { return nullptr; }
    bool MemoryPoolInitialize(NvnMemoryPoolObject*, const NvnMemoryPoolBuilderObject*) override { return true; }
    void BufferBuilderFill(NvnBufferBuilderObject*, NvnDeviceObject*, NvnMemoryPoolObject*, s64, u64) override {}
    bool BufferInitialize(NvnBufferObject*, const NvnBufferBuilderObject*) override { return true; }
    void TextureViewSetDefaults(NvnTextureViewObject*) override {}
    void TextureViewSetTarget(NvnTextureViewObject*, u32) override {}
    void TextureViewSetFormat(NvnTextureViewObject*, nn::gfx::NvnFormat) override {}
    void TextureViewSetLevels(NvnTextureViewObject*, s32, s32) override {}
    void TextureViewSetLayers(NvnTextureViewObject*, s32, s32) override {}
    void TextureViewSetSwizzle(NvnTextureViewObject*, u32, u32, u32, u32) override {}
    void TextureViewSetDepthStencilMode(NvnTextureViewObject*, u32) override {}
    bool TextureViewGetLevels(const NvnTextureViewObject*, s32*, s32*) override { return false; }
    bool TextureViewGetLayers(const NvnTextureViewObject*, s32*, s32*) override { return false; }
    bool TextureViewGetTarget(const NvnTextureViewObject*, nn::gfx::NvnTextureTarget*) override { return false; }
    bool SamplerInit(NvnSamplerObject*, const nn::gfx::Device*, const nn::gfx::SamplerDesc&) override { return true; }
    void SamplerFinalize(NvnSamplerObject*) override {}
    void RegisterTexture(NvnTexturePoolObject*, s32, const NvnTextureObject*, const NvnTextureViewObject*) override { ++g_Registrations; }
    void RegisterSampler(NvnSamplerPoolObject*, s32, const NvnSamplerObject*) override {}
    bool ProgramInit(NvnProgramObject*, const nn::gfx::Device*) override { return true; }
    void ProgramFinalize(NvnProgramObject*) override {}
    bool ProgramSetShaders(NvnProgramObject*, s32, const NvnShaderData*) override { return true; }
    bool ProgramSetShadersExt(NvnProgramObject*, s32, const void*) override { return true; }
    void ProgramBuilderSetDefaults(NvnProgramBuilderObject*) override {}
    void ProgramBuilderSetDevice(NvnProgramBuilderObject*, NvnDeviceObject*) override {}
    void ProgramBuilderSetShaders(NvnProgramBuilderObject*, s32, const NvnShaderData*) override {}
    u8 ProgramInitializeFromBuilder(NvnProgramObject*, const NvnProgramBuilderObject*) override { return 1; }
    void MemoryPoolBuilderSetDevice(NvnMemoryPoolBuilderObject*, NvnDeviceObject*) override {}
    void MemoryPoolBuilderSetDefaults(NvnMemoryPoolBuilderObject*) override {}
    void MemoryPoolBuilderSetFlags(NvnMemoryPoolBuilderObject*, nn::gfx::NvnMemoryPoolFlags) override {}
    void MemoryPoolBuilderSetStorage(NvnMemoryPoolBuilderObject*, void*, u64) override {}
    void QueueSubmitCommands(NvnQueueObject*, s32, nn::gfx::NativeCommandList* const*) override {}
    void QueueFlush(NvnQueueObject*) override {}
    void QueueFinish(NvnQueueObject*) override {}
    void QueueFenceSync(NvnQueueObject*, NvnSyncObject*, u32, u32) override {}
    void QueuePresentTexture(NvnQueueObject*, NvnWindowObject*, s32) override {}
    u32 SyncWait(const NvnSyncObject*, u64) override { return 1; }
    void EventSignal(NvnEventObject*, u32, u32) override {}
    u64 DeviceGetTimestampInNanoseconds(const nn::gfx::Device*, const void*) override { return 1000000; }
    bool WindowInit(NvnWindowObject*, const nn::gfx::Device*, const nn::gfx::WindowDesc&) override { return true; }
    u32 WindowAcquireTexture(NvnWindowObject*, NvnSyncObject*, s32* pIdx) override {
        *pIdx = 2;
        return 0;
    }
    void WindowSetCrop(NvnWindowObject*, s32, s32, s32, s32) override {}
    void WindowSetNumActiveTextures(NvnWindowObject*, s32) override {}
    void WindowSetPresentInterval(NvnWindowObject*, s32) override {}
};

/// A heap over [start, start + size) with a mover of no jobs: its records in the area
struct TestHeapArea {
    alignas(8) u8 area[agl::CompactibleHeap::ObjectSize + 0x818 + 0x4110 + 0xd8 + 0x48 * 16 + 0x10] = {};
    agl::HeapMover mover{};

    agl::CompactibleHeap& Make(u64 start, u64 size, s32 blocks, bool gpuOnly = false) {
        std::memset(static_cast<void*>(&mover), 0, sizeof(mover));
        nn::os::InitializeMutex(&mover.mutex, false, 0);
        nn::os::InitializeMutex(&mover.recordMutex, false, 0);
        const u64 areaSize = agl::CompactibleHeap::CalcRecordAreaSize(blocks, agl::CompactibleHeap::Mode::Texture, true);
        NN_TEST_CHECK(areaSize <= sizeof(area));
        const char* const pName = "TestHeap";
        return *agl::CompactibleHeap::Create(&pName, area, areaSize, start, size, agl::CompactibleHeap::Mode::Texture, &mover, gpuOnly);
    }
};

/// A compaction's step after the frames it waits for, the frame update's moves taken
bool StepCompaction(agl::CompactibleHeap& heap) {
    agl::HeapMover& mover = heap.GetMover();
    mover.movesReady = 0;
    heap.GetCompaction()->frames += 4;
    return heap.Compact(3, 3, false, false, 4);
}

void TestCompaction() {
    constexpr u64 Size = 0x10000;
    constexpr u64 WorkSize = 0x4000;
    constexpr u32 Header = agl::TextureMemory::HeaderSize;
    constexpr agl::CompactibleHeap::Search BySize = agl::CompactibleHeap::Search::BySize;
    alignas(0x1000) static u8 s_Memory[Size + WorkSize];
    static TestHeapArea s_Area;
    static agl::HeapMoveJob s_Jobs[4];
    static agl::HeapMoveRecord s_Records[4];
    static agl::HeapMoveRecord* s_RecordPtrs[4];
    static void* s_SortPtrs[4];
    agl::CompactibleHeap& heap = s_Area.Make(reinterpret_cast<u64>(s_Memory), Size, 8, true);
    agl::HeapMover& mover = s_Area.mover;
    std::memset(static_cast<void*>(s_Jobs), 0, sizeof(s_Jobs));
    for (agl::HeapMoveJob& job : s_Jobs) nn::os::InitializeMutex(&job.mutex, false, 0);
    mover.pJobs = s_Jobs;
    mover.jobCapacity = 4;
    mover.sortBuffer.setBuffer(4, s_SortPtrs);
    mover.records.setBuffer(4, s_RecordPtrs);
    mover.pFreeRecords = nullptr;
    for (agl::HeapMoveRecord& record : s_Records) {
        *reinterpret_cast<agl::HeapMoveRecord**>(&record) = mover.pFreeRecords;
        mover.pFreeRecords = &record;
    }
    mover.workAddress = reinterpret_cast<u64>(s_Memory) + Size;
    mover.workSize = WorkSize;
    heap.GetCompaction()->state = agl::HeapCompaction::State::Idle;
    // three blocks, the middle one freed: the last one's bytes (a written page, then zeros) move down into its room
    const u64 a = heap.Allocate(0x1000, 0x1000, Header, BySize, false);
    const u64 b = heap.Allocate(0x1000, 0x1000, Header, BySize, false);
    const u64 c = heap.Allocate(0x2000, 0x1000, Header, BySize, false);
    NN_TEST_CHECK(a != 0 && b != 0 && c != 0 && a < b && b < c);
    u8* pC = reinterpret_cast<u8*>(c);
    std::memset(pC, 0, 0x2000 + Header);
    for (u32 i = 0; i < 0x1000 + Header; ++i) pC[i] = static_cast<u8>(i * 7 + 1);
    u8 expected[0x2000 + Header];
    std::memcpy(expected, pC, sizeof(expected));
    heap.Free(b);
    NN_TEST_CHECK(heap.CountFreeBlocks() == 2);
    // the start and its first copy, into the work area; then the new block, and the copy there; then the end
    NN_TEST_CHECK(StepCompaction(heap) && heap.GetCompaction()->state == agl::HeapCompaction::State::ToTargets && mover.jobCount == 1 && mover.movesReady == 1);
    const agl::HeapMoveRecord& record = *mover.records.mPtrs[0];
    NN_TEST_CHECK(mover.records.mPtrNum == 1 && record.oldAddress == c && record.newAddress == mover.workAddress + 0x1000 - Header);
    NN_TEST_CHECK(std::memcmp(reinterpret_cast<const void*>(record.newAddress), expected, sizeof(expected)) == 0);
    NN_TEST_CHECK(StepCompaction(heap) && heap.GetCompaction()->state == agl::HeapCompaction::State::Finish && record.newAddress == b);
    NN_TEST_CHECK(std::memcmp(reinterpret_cast<const void*>(b), expected, sizeof(expected)) == 0);
    NN_TEST_CHECK(StepCompaction(heap) && heap.GetCompaction()->state == agl::HeapCompaction::State::Idle && mover.jobCount == 0);
    NN_TEST_CHECK(mover.pHeap == nullptr && heap.CountFreeBlocks() == 1 && heap.FindBlock(b)->IsUsed());
    // nothing left to move: no compaction starts
    NN_TEST_CHECK(!StepCompaction(heap) && heap.GetCompaction()->state == agl::HeapCompaction::State::Idle);
    // the largest free parts, by size
    u64 usable = 0;
    NN_TEST_CHECK(heap.FindFree(1, &usable, 0) != nullptr && usable == heap.GetFreeSize() && heap.FindFree(1, nullptr, 1) == nullptr);
}

void TestHeap() {
    static TestHeapArea s_Area;
    constexpr u64 Start = 0x100000;
    constexpr u32 Header = agl::TextureMemory::HeaderSize;
    constexpr agl::CompactibleHeap::Search BySize = agl::CompactibleHeap::Search::BySize;
    // (four blocks' records, and the bounds' and the first free block's)
    agl::CompactibleHeap& heap = s_Area.Make(Start, 0x10000, 4);
    NN_TEST_CHECK(heap.GetFreeSize() == 0x10000 && heap.CountFreeBlocks() == 1 && heap.GetStart() == Start && heap.GetEnd() == Start + 0x10000);
    // an allocation's texels (after its header) aligned; its block from its free block's start, the padding before it its own
    const u64 a = heap.Allocate(0x1000, 0x1000, Header, BySize, false);
    NN_TEST_CHECK(a == Start + 0x1000 - Header && heap.Contains(a));
    NN_TEST_CHECK(heap.GetFreeSize() == 0x10000 - 0x2000 && heap.CountFreeBlocks() == 1);
    agl::TextureMemory described;
    NN_TEST_CHECK(heap.Describe(described, a) && described.size == 0x1010 && described.GetHeap() == &heap);
    const u64 b = heap.Allocate(0x800, 0x100, Header, BySize, false);
    const u64 c = heap.Allocate(0x800, 0x100, Header, BySize, false);
    NN_TEST_CHECK(b == Start + 0x2100 - Header && c != 0 && (c + Header) % 0x100 == 0 && heap.CountFreeBlocks() == 1);
    // the records run out before the bytes: the last allocation takes its free block whole
    const u64 d = heap.Allocate(0x100, 0x10, Header, BySize, false);
    const u64 e = heap.Allocate(0x100, 0x10, Header, BySize, false);
    NN_TEST_CHECK(d != 0 && e != 0 && heap.CountFreeBlocks() == 0 && heap.GetFreeSize() == 0);
    NN_TEST_CHECK(heap.Allocate(0x10, 0x10, Header, BySize, false) == 0);
    NN_TEST_CHECK(heap.Describe(described, e) && described.size == 0x110);   // (the rest its tail padding)
    heap.Free(e);
    heap.Free(d);
    NN_TEST_CHECK(heap.CountFreeBlocks() == 1 && heap.Allocate(0x20000, 0x10, Header, BySize, false) == 0);
    // locks
    heap.SetLocked(b, true);
    NN_TEST_CHECK(heap.IsLocked(b) && !heap.IsLocked(c));
    heap.SetLocked(b, false);
    NN_TEST_CHECK(!heap.IsLocked(b));
    heap.SetOwner(c, 0x1234);
    NN_TEST_CHECK(heap.Describe(described, c) && described.owner == 0x1234);
    // a free block between used ones; then freed blocks join: everything back, one block again
    heap.Free(b);
    NN_TEST_CHECK(heap.CountFreeBlocks() == 2);
    heap.Free(a);
    heap.Free(c);
    NN_TEST_CHECK(heap.GetFreeSize() == 0x10000 && heap.CountFreeBlocks() == 1);
    // placed from the end of the highest free block
    const u64 f = heap.Allocate(0x100, -0x100, Header, agl::CompactibleHeap::Search::ByAddress, false);
    NN_TEST_CHECK(f == Start + 0x10000 - 0x100 - Header && heap.CountFreeBlocks() == 1 && heap.FindBlock(Start)->IsFree());
    heap.Free(f);
    NN_TEST_CHECK(heap.Allocate(0x10000 - Header, 0x10, Header, BySize, false) == Start);
}

constexpr u64 PoolSize = 0x20000;
alignas(0x1000) u8 g_Pool[PoolSize];
alignas(8) u8 g_ManagerNodes[sizeof(Node) * 16];
agl::RegisteredTexture g_Registered[16];
agl::FrameCounter& g_Frame = *agl::s_pFrameCounter;
MockResBackend g_Backend;

/// A manager over the pool, its textures put in a render manager's pool
agl::TextureDataMgr& MakeManager() {
    agl::RenderManager& s_RenderManager = *agl::s_pRenderManager;
    static agl::GraphicsDevice s_Device{};
    static nn::gfx::Device s_GfxDevice{};   // (the textures' objects are made through the mock back end)
    g_NoUnits = false;
    nn::gfx::SetResourceBackend(&g_Backend);
    for (agl::RegisteredTexture& texture : g_Registered) texture.references = -1;
    s_RenderManager.pTextures = g_Registered;
    s_RenderManager.textureCount = 16;
    s_RenderManager.pDevice = &s_GfxDevice;
    nn::os::InitializeMutex(&s_RenderManager.textureMutex, true, 0);
    nn::os::InitializeMutex(&s_Device.texturePoolMutex, true, 0);
    agl::s_pGraphicsDevice = &s_Device;

    auto* pMgr = new agl::TextureDataMgr;
    auto* pArea = new TestHeapArea;
    pMgr->pool.base = reinterpret_cast<u64>(g_Pool);
    pMgr->pool.end = pMgr->pool.base + PoolSize;
    pMgr->pHeap = &pArea->Make(pMgr->pool.base, PoolSize, 16);
    pMgr->pMover = &pArea->mover;
    pMgr->textures.freeNodes.setWork(g_ManagerNodes, sizeof(Node), 16);
    pMgr->textures.capacity = 16;
    pMgr->mgrFlags = pMgr->mgrFlags | agl::TextureDataMgrFlag::Initialized;
    return *pMgr;
}

u8 g_Texels[4][PoolSize];

/// A texture of the size made from an engine texture info (its texels: the byte)
agl::TextureDataUnit* MakeTexture(agl::TextureDataMgr& mgr, const char* pName, u64 size, u8 fill) {
    std::memset(g_Texels[fill & 3], fill, size);
    agl::TextureInfoArg info;
    info.pName = pName;
    info.width = 16;
    info.height = 16;
    info.arrayLength = 1;
    info.mipCount = 1;
    info.alignment = 0x200;
    info.imageSize = size;
    info.format = 1;
    info.dimension = 1;
    info.pTexels = g_Texels[fill & 3];
    agl::TextureDataUnit* pData = mgr.AllocateData(agl::TextureDataUnit::ResourceSize);
    if (pData == nullptr) return nullptr;
    const agl::TextureDataMgr::Result result = mgr.CreateFromInfo(pData, info, info.pTexels, agl::TexNameKey::Make(pName), nullptr);
    return result == agl::TextureDataMgr::Result::Made ? pData : nullptr;
}

const u8* TexelsOf(const agl::TextureDataUnit& data) { return static_cast<const u8*>(data.memory.pAddress) + agl::TextureMemory::HeaderSize; }

void TestMakeAndEvict() {
    agl::TextureDataMgr& mgr = MakeManager();
    const u64 free = mgr.pHeap->GetFreeSize();
    const s32 registrations = g_Registrations;
    agl::TextureDataUnit* pA = MakeTexture(mgr, "Tex_A", 0x1000, 0xa1);
    agl::TextureDataUnit* pB = MakeTexture(mgr, "Tex_B", 0x1000, 0xb2);
    NN_TEST_CHECK(pA != nullptr && pB != nullptr);
    if (pA == nullptr || pB == nullptr) return;
    // in the heap's pool with their texels, registered, ready and taken once
    NN_TEST_CHECK(mgr.pHeap->Contains(pA->memory.GetAddress()) && TexelsOf(*pA)[0] == 0xa1 && TexelsOf(*pA)[0xfff] == 0xa1);
    NN_TEST_CHECK(TexelsOf(*pB)[0] == 0xb2 && g_Registrations == registrations + 2);
    NN_TEST_CHECK(pA->references == 1 && pA->Has(agl::TextureDataUnit::Flag::Ready) && pA->Has(agl::TextureDataUnit::Flag::Registered));
    NN_TEST_CHECK(pA->pins == 0 && !agl::detail::IsLocked(pA->memory));
    NN_TEST_CHECK(mgr.Find(agl::TexNameKey::Make("Tex_A")) == &pA->texture);
    NN_TEST_CHECK(mgr.pHeap->GetFreeSize() < free - 0x2000);

    // released, cached (A first); the update evicts the oldest until the free bytes reach the threshold
    NN_TEST_CHECK(mgr.Release(agl::TexNameKey::Make("Tex_A"), nullptr) == 0);
    NN_TEST_CHECK(mgr.Release(agl::TexNameKey::Make("Tex_B"), nullptr) == 0);
    NN_TEST_CHECK(mgr.cache.size() == 2);
    const s32 evicted = g_Evicted;
    mgr.cacheThreshold = static_cast<u32>(mgr.pHeap->GetFreeSize() + 0x800);
    mgr.Update();
    NN_TEST_CHECK(g_Evicted == evicted + 1 && mgr.cache.size() == 1 && *mgr.cache.begin() == pB);
    NN_TEST_CHECK(mgr.Find(agl::TexNameKey::Make("Tex_A")) == nullptr && mgr.textures.count == 1);
    // taken back from the cache
    NN_TEST_CHECK(mgr.Take(agl::TexNameKey::Make("Tex_B"), nullptr) == pB && mgr.cache.size() == 0);

    // an alias shares its target's memory, and its eviction leaves it
    agl::TextureDataMgr::Result result = agl::TextureDataMgr::Result::NotFound;
    NN_TEST_CHECK(mgr.MakeAlias(agl::TexNameKey::Make("Tex_C"), agl::TexNameKey::Make("Tex_B"), nullptr, &result) != nullptr);
    agl::TexData* pAlias = mgr.Find(agl::TexNameKey::Make("Tex_C"));
    NN_TEST_CHECK(pAlias != nullptr && pAlias->ppMips[0] == pB->texture.ppMips[0]);
    NN_TEST_CHECK(mgr.Release(agl::TexNameKey::Make("Tex_C"), nullptr) == 0 && mgr.Find(agl::TexNameKey::Make("Tex_C")) == nullptr);
    NN_TEST_CHECK(!pB->SharesMemory() && TexelsOf(*pB)[0] == 0xb2);

    // full: a new texture evicts the cached ones for its memory
    NN_TEST_CHECK(mgr.Release(agl::TexNameKey::Make("Tex_B"), nullptr) == 0);
    agl::TextureDataUnit* pD = MakeTexture(mgr, "Tex_D", PoolSize - 0x1000, 0xd3 & 0xfc);
    NN_TEST_CHECK(pD != nullptr && mgr.Find(agl::TexNameKey::Make("Tex_B")) == nullptr);
    // and none left to evict: no texture
    NN_TEST_CHECK(MakeTexture(mgr, "Tex_E", 0x1000, 0xe1) == nullptr && mgr.Find(agl::TexNameKey::Make("Tex_E")) == nullptr);
    mgr.EvictAll();
    NN_TEST_CHECK(mgr.Release(agl::TexNameKey::Make("Tex_D"), nullptr) == 0);
    mgr.EvictAll();
    NN_TEST_CHECK(mgr.textures.count == 0 && mgr.pHeap->GetFreeSize() == free);
}

void TestReplace() {
    agl::TextureDataMgr& mgr = MakeManager();
    const u64 free = mgr.pHeap->GetFreeSize();
    agl::TextureDataUnit* pData = MakeTexture(mgr, "Tex_R", 0x1000, 0x41);
    NN_TEST_CHECK(pData != nullptr);
    if (pData == nullptr) return;
    const u64 oldBlock = pData->memory.GetAddress();
    const agl::TexNameKey key = agl::TexNameKey::Make("Tex_R");

    // the new content: the same description, other texels
    static u8 s_New[0x1000];
    std::memset(s_New, 0x77, sizeof(s_New));
    const u8* pMips[1] = {s_New};
    agl::TexFileData description;
    std::memcpy(static_cast<agl::TexData*>(&description), &pData->texture, sizeof(agl::TexData));
    description.ppMips = pMips;
    description.pUserDataDic = nullptr;
    agl::ReplaceOwner owner;
    NN_TEST_CHECK(!mgr.StartReplace(nullptr, agl::TexNameKey::Make("Missing"), description, &owner));
    NN_TEST_CHECK(mgr.StartReplace(nullptr, key, description, &owner));
    NN_TEST_CHECK(mgr.replaceRequests.size() == 1 && mgr.replacePending.load() == 1);

    // first update: the texture over the request's texels
    const s32 rebinds = g_Rebinds;
    mgr.Update();
    NN_TEST_CHECK(mgr.replaceRequests.size() == 0 && mgr.replacing.size() == 1 && g_Rebinds == rebinds + 1);
    NN_TEST_CHECK(pData->texture.ppMips[0][0] == 0x77 && pData->pReplace != nullptr);
    // three frames later, the texels copied to a block of the heap's own; the old one freed
    for (s32 i = 0; i < agl::TextureDataMgr::ReplaceFrames; ++i) mgr.Update();
    NN_TEST_CHECK(mgr.replacing.size() == 1);
    const s32 moving = g_Moving;
    mgr.Update();
    // (the texture's NVN object marked moving while it is made again, then not)
    NN_TEST_CHECK(mgr.replacing.size() == 0 && mgr.replaceRetired.size() == 1 && g_Moving == moving + 2);
    NN_TEST_CHECK(pData->memory.GetAddress() != oldBlock && mgr.pHeap->Contains(pData->memory.GetAddress()));
    NN_TEST_CHECK(TexelsOf(*pData)[0] == 0x77 && TexelsOf(*pData)[0xfff] == 0x77 && pData->texture.ppMips[0] == TexelsOf(*pData));
    NN_TEST_CHECK(pData->pins == 0 && !agl::detail::IsLocked(pData->memory));
    // three frames later the request is retired, its owner told; then nothing is pending
    const s32 finished = g_Notified[1];
    for (s32 i = 0; i <= agl::TextureDataMgr::ReplaceFrames; ++i) mgr.Update();
    NN_TEST_CHECK(mgr.replaceRetired.size() == 0 && g_Notified[1] == finished + 1 && pData->pReplace == nullptr);
    mgr.Update();
    NN_TEST_CHECK(mgr.replacePending.load() == 0);

    // a texture evicted with its Replace pending: the request dropped, its owner told so
    const s32 dropped = g_Notified[0];
    NN_TEST_CHECK(mgr.StartReplace(nullptr, key, description, &owner));
    NN_TEST_CHECK(mgr.Release(key, nullptr) == 0);
    mgr.EvictAll();
    NN_TEST_CHECK(g_Notified[0] == dropped + 1 && mgr.replaceRequests.size() == 0 && mgr.textures.count == 0);
    NN_TEST_CHECK(mgr.pHeap->GetFreeSize() == free);
}

}  // namespace

int main() {
    SetUp();
    TestNameKeys();
    TestUnifyTable();
    TestReferences();
    TestFailedLoads();
    TestHeap();
    TestCompaction();
    TestMakeAndEvict();
    TestReplace();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
