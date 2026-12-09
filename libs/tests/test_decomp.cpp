// The zstd decompressor's load (sead_ZstdDecompressor.cpp) with the file device, the heaps and zstd mocked: a file of one
// chunk decoded at once, a larger one chunk by chunk through the decoding thread's job (both halves of the read space),
// reads split by the handle's div size, and each failure's status (reported or kept quiet) with what it frees and closes;
// the file device manager's open by the path's drive (sead_FileDevice.cpp) and the string search it uses; the SZS
// decompressor's load (sead_SzsDecompressor.cpp): its Yaz0 decoding, a file of one chunk, a streamed one (the thread's
// decoder mocked) and each failure
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <vector>

#include "engine/engine_Resource.h"
#include "nn/os/os_LightEvent.h"
#include "sead/sead_Decompressor.h"
#include "sead/sead_Delegate1.h"
#include "sead/sead_FileDevice.h"
#include "sead/sead_Heap.h"
#include "test_harness.h"

namespace {

constexpr u32 kChunk = 0x40;
constexpr u32 kWorkspaceSize = kChunk * 2 + 0x47217;

struct Mock {
    // the file
    std::vector<u8> file;
    u32 readAt = 0;
    std::vector<u32> readSizes;       // each DoRead's size
    std::vector<u8*> readBuffers;
    bool openFails = false;
    bool readFails = false;
    bool writable = true;
    s32 writableAsks = 0;
    std::string openedPath;       // the last DoOpen's path
    sead::FileDevice* pOpenedDevice = nullptr;
    s32 closes = 0;
    sead::FileDevice* pClosedDevice = nullptr;
    // zstd
    u64 contentSize = 100;
    usize headerResult = 0;
    u32 dictID = 0;
    usize decodeResult = 100;
    s32 errorCode = 0;
    s32 decodes = 0;
    const void* pDecodeDDict = nullptr;
    usize decodeCapacity = 0;
    s32 lookups = 0;
    // the job
    std::vector<u32> jobInputs;
    s32 jobFailAt = -1;   // the step whose result is negative
    u8 jobEndState = sead::ZstdDecompJob::State_Done;
    // heaps
    s32 allocs = 0;
    s32 alignedAllocs = 0;
    s32 lastAlignment = 0;
    usize lastAllocSize = 0;
    bool allocFails = false;
    s32 arrayNews = 0;
    s32 arrayDeletes = 0;
    std::vector<void*> deleted;
    // the resource
    s32 resourceAlignment = 0x1000;
    // the array allocations (the SZS loader's workspace and buffer)
    std::vector<s32> newAlignments;
    bool newFails = false;
    // the SZS job
    std::vector<s32> szsSteps;
    s32 szsFailAt = -1;
    s32 szsFailResult = -1;
    s32 sizeAsks = 0;
};
Mock g;
sead::ZstdDecompressor* g_pDecompressor = nullptr;
sead::SzsDecompressor* g_pSzs = nullptr;

alignas(16) u8 s_Device[0x100];
alignas(16) u8 s_MgrDevice[0x100];
sead::FileDevice& Device() { return *reinterpret_cast<sead::FileDevice*>(s_Device); }
sead::FileDevice& MgrDevice() { return *reinterpret_cast<sead::FileDevice*>(s_MgrDevice); }
alignas(16) u8 s_Mgr[0x40];
sead::FileDeviceMgr& Mgr() { return *reinterpret_cast<sead::FileDeviceMgr*>(s_Mgr); }
alignas(16) u8 s_Heap[0x100];
sead::Heap* TestHeap() { return reinterpret_cast<sead::Heap*>(s_Heap); }
sead::HeapMgr s_HeapMgr{};
engine::res::BinaryResource s_Binary{};

void Reset() {
    g = Mock{};
    std::memset(s_Device, 0, sizeof s_Device);
    std::memset(s_MgrDevice, 0, sizeof s_MgrDevice);
    Device().isAvailable = 1;
    MgrDevice().isAvailable = 1;
    std::memset(s_Mgr, 0, sizeof s_Mgr);
    Mgr().deviceList.prev = &Mgr().deviceList;
    Mgr().deviceList.next = &Mgr().deviceList;
    Mgr().pDefaultDevice = &MgrDevice();
}

}  // namespace

// ---- the mocked engine calls ----

namespace sead {

alignas(16) unsigned char pFileHandleVtable[0x40] = {};
HeapMgr* const s_pHeapMgr = &s_HeapMgr;
FileDeviceMgr* const s_pFileDeviceMgr = &Mgr();

bool FileDevice::IsWritable() {
    ++g.writableAsks;
    return g.writable;
}
bool FileDevice::IsMatchDevice(const FileHandle* pHandle) { return pHandle->pDevice == this; }
FileDevice* FileDevice::DoOpen(FileHandle*, const SafeString& path, s32) {
    g.openedPath = path.cstr();
    g.pOpenedDevice = this;
    return g.openFails ? nullptr : this;
}
bool FileDevice::DoGetFileSize(u32* pSize, FileHandle*) {
    ++g.sizeAsks;
    *pSize = static_cast<u32>(g.file.size());
    return true;
}
bool FileDevice::DoRead(u32* pReadSize, FileHandle*, u8* pBuffer, u32 size) {
    g.readSizes.push_back(size);
    g.readBuffers.push_back(pBuffer);
    if (g.readFails && g.readSizes.size() > 1) return false;
    const u32 left = static_cast<u32>(g.file.size()) - g.readAt;
    const u32 n = size < left ? size : left;
    std::memcpy(pBuffer, g.file.data() + g.readAt, n);
    g.readAt += n;
    *pReadSize = n;
    return true;
}
bool FileDevice::TryClose(FileHandle* pHandle) {
    ++g.closes;
    g.pClosedDevice = this;
    pHandle->pDevice = nullptr;
    pHandle->pOriginalDevice = nullptr;
    return true;
}

void* TryAlloc(Heap*, usize size, s32 alignment) {
    ++g.allocs;
    g.lastAlignment = alignment;
    g.lastAllocSize = size;
    if (g.allocFails) return nullptr;
    const usize a = static_cast<usize>(alignment < 0 ? -alignment : alignment);
    return std::aligned_alloc(a, (size + a - 1) / a * a);
}
void* AlignedAlloc(s64 alignment, usize size) {
    ++g.alignedAllocs;
    return std::aligned_alloc(static_cast<usize>(alignment), size);
}
void DeleteArray(void* pMemory) {
    ++g.arrayDeletes;
    g.deleted.push_back(pMemory);
    std::free(pMemory);
}

usize GetZstdFrameHeader(ZstdFrameHeader* pHeader, const void*, usize, s32 format) {
    NN_TEST_CHECK(format == 0);
    *pHeader = {};
    pHeader->frameContentSize = g.contentSize;
    pHeader->dictID = g.dictID;
    return g.headerResult;
}
const void* FindZstdDictionary(ZstdDecompressor* pDecompressor, u32 dictID) {
    ++g.lookups;
    NN_TEST_CHECK(pDecompressor == g_pDecompressor);
    return reinterpret_cast<const void*>(static_cast<uintptr_t>(0x1000 + dictID));
}
usize DecompressZstdFrames(void* pDCtx, void* pDestination, usize capacity, const void* pSource, usize size, const void* pDict,
                           usize dictSize, const void* pDDict) {
    ++g.decodes;
    g.pDecodeDDict = pDDict;
    g.decodeCapacity = capacity;
    NN_TEST_CHECK(pDict == nullptr && dictSize == 0);
    const u8* pWorkspace = static_cast<const u8*>(pDCtx);
    u64 inBuffer = 0;
    std::memcpy(&inBuffer, pWorkspace + 0x7178, sizeof inBuffer);
    NN_TEST_CHECK(inBuffer == reinterpret_cast<uintptr_t>(pWorkspace + 0x271f8));
    std::memcpy(pDestination, pSource, size < capacity ? size : capacity);
    return g.decodeResult;
}
s32 GetZstdErrorCode(usize) { return g.errorCode; }
void SendDecompJob(void* pSender, void* pAnyJob) {
    if (g_pSzs != nullptr) {
        NN_TEST_CHECK(pSender == g_pSzs->jobSender && pAnyJob == &g_pSzs->job);
        SzsDecompJob& job = g_pSzs->job;
        g.szsSteps.push_back(job.step);
        if (job.step == g.szsFailAt) job.result = g.szsFailResult;
        nn::os::SignalLightEvent(&job.stepEvent);
        return;
    }
    auto* pJob = static_cast<ZstdDecompJob*>(pAnyJob);
    NN_TEST_CHECK(pSender == g_pDecompressor->jobSender && pJob == &g_pDecompressor->job);
    const s32 step = static_cast<s32>(g.jobInputs.size());
    g.jobInputs.push_back(pJob->inputSize);
    if (step == g.jobFailAt) pJob->result = -1;
    pJob->state = g.jobEndState;
    nn::os::SignalLightEvent(&pJob->stepEvent);
}

}  // namespace sead

void* operator new[](std::size_t size, sead::Heap* pHeap, s32 alignment, const std::nothrow_t&) noexcept {
    ++g.arrayNews;
    g.newAlignments.push_back(alignment);
    NN_TEST_CHECK(pHeap == TestHeap() && (g_pSzs != nullptr || alignment == -8));
    if (g.newFails) return nullptr;
    return std::aligned_alloc(32, (size + 31) / 32 * 32 + 32);
}

namespace engine::res {
BinaryResource* CastBinaryResource(Resource*) { return &s_Binary; }
s32 BinaryResource::GetLoadDataAlignment() { return g.resourceAlignment; }
}  // namespace engine::res

namespace {

/// A decompressor with its own workspace (or none: one each load)
struct Fixture {
    explicit Fixture(bool hasWorkspace) {
        pDecompressor = static_cast<sead::ZstdDecompressor*>(std::aligned_alloc(16, sizeof(sead::ZstdDecompressor)));
        std::memset(static_cast<void*>(pDecompressor), 0, sizeof(sead::ZstdDecompressor));
        pDecompressor->chunkSize = kChunk;
        if (hasWorkspace) pWorkspace = static_cast<u8*>(std::aligned_alloc(32, (kWorkspaceSize + 31) / 32 * 32));
        pDecompressor->pWorkspace = pWorkspace;
        nn::os::InitializeLightEvent(&pDecompressor->job.idleEvent, true, nn::os::EventClearMode_ManualClear);
        nn::os::InitializeLightEvent(&pDecompressor->job.stepEvent, false, nn::os::EventClearMode_ManualClear);
        g_pDecompressor = pDecompressor;
        std::memset(&arg, 0, sizeof arg);
        arg.path = sead::SafeString("Model/Link.bfres.zs");
        arg.pLoadDataHeap = TestHeap();
        arg.pDevice = &Device();
        arg.pStatus = &status;
    }
    ~Fixture() {
        std::free(pWorkspace);
        std::free(pDecompressor);
    }
    u8* Load() {
        size = 0;
        allocSize = 0;
        isAllocated = false;
        return pDecompressor->TryDecompFromDevice(arg, &resource, &size, &allocSize, &isAllocated);
    }
    void Free(u8* pBuffer) { std::free(pBuffer); }

    sead::ZstdDecompressor* pDecompressor = nullptr;
    u8* pWorkspace = nullptr;
    sead::ResourceLoadArg arg;
    engine::res::Resource resource{};
    s32 status = -100;
    u32 size = 0;
    u32 allocSize = 0;
    bool isAllocated = false;
};

void MakeFile(u32 bytes) {
    g.file.resize(bytes);
    for (u32 i = 0; i < bytes; ++i) g.file[i] = static_cast<u8>(i * 7 + 3);
}

void TestSmallFile() {
    Reset();
    MakeFile(50);
    g.contentSize = 50;
    g.decodeResult = 50;
    Fixture f(true);
    u8* pBuffer = f.Load();
    NN_TEST_CHECK(pBuffer != nullptr);
    NN_TEST_CHECK(f.status == -100);
    NN_TEST_CHECK(f.size == 50 && f.allocSize == 64 && f.isAllocated);
    NN_TEST_CHECK(g.decodes == 1 && g.decodeCapacity == 64 && g.pDecodeDDict == nullptr && g.lookups == 0);
    NN_TEST_CHECK(pBuffer != nullptr && std::memcmp(pBuffer, g.file.data(), 50) == 0);
    // the read went to the first 32-byte boundary after the context and the stream buffer
    NN_TEST_CHECK(g.readBuffers.size() == 1 && g.readSizes[0] == kChunk);
    NN_TEST_CHECK(reinterpret_cast<uintptr_t>(g.readBuffers[0]) ==
                  ((reinterpret_cast<uintptr_t>(f.pWorkspace) + 0x47217) & ~uintptr_t{0x1f}));
    // the resource's alignment, its own workspace kept, the file closed through its device
    NN_TEST_CHECK(g.allocs == 1 && g.lastAlignment == 0x1000 && g.lastAllocSize == 64);
    NN_TEST_CHECK(g.arrayNews == 0 && g.arrayDeletes == 0);
    NN_TEST_CHECK(g.closes == 1 && g.pClosedDevice == &Device() && g.writableAsks == 1);
    f.Free(pBuffer);
}

void TestArgBufferAndDictionary() {
    Reset();
    MakeFile(60);
    g.contentSize = 60;
    g.decodeResult = 60;
    g.dictID = 7;
    Fixture f(false);
    alignas(32) u8 buffer[0x80] = {};
    f.arg.pLoadDataBuffer = buffer;
    f.arg.loadDataBufferSize = sizeof buffer;
    f.arg.loadDataSizeMultiple = 0x40;
    f.arg.pDevice = nullptr;   // the file device manager's
    u8* pBuffer = f.Load();
    NN_TEST_CHECK(pBuffer == buffer && f.size == 60 && f.allocSize == 0x40 && !f.isAllocated);
    NN_TEST_CHECK(g.lookups == 1 && g.pDecodeDDict == reinterpret_cast<const void*>(uintptr_t{0x1007}));
    NN_TEST_CHECK(g.allocs == 0);
    // a workspace of its own for the load, freed after it
    NN_TEST_CHECK(g.arrayNews == 1 && g.arrayDeletes == 1);
    NN_TEST_CHECK(g.closes == 1 && g.pClosedDevice == &MgrDevice());
}

void TestParallel() {
    Reset();
    MakeFile(kChunk * 3 + 8);
    g.contentSize = 500;
    Fixture f(true);
    u8* pBuffer = f.Load();
    NN_TEST_CHECK(pBuffer != nullptr && f.size == 500 && f.allocSize == 512 && f.isAllocated);
    NN_TEST_CHECK(g.decodes == 0);
    NN_TEST_CHECK((g.jobInputs == std::vector<u32>{kChunk, kChunk, kChunk, 8}));
    // the reads alternate between the two halves
    NN_TEST_CHECK(g.readBuffers.size() == 4);
    if (g.readBuffers.size() == 4) {
        NN_TEST_CHECK(g.readBuffers[1] == g.readBuffers[0] + kChunk);
        NN_TEST_CHECK(g.readBuffers[2] == g.readBuffers[0]);
        NN_TEST_CHECK(g.readBuffers[3] == g.readBuffers[0] + kChunk);
    }
    const sead::ZstdDecompJob& job = f.pDecompressor->job;
    NN_TEST_CHECK(job.pOutput == pBuffer && job.outputRoom == 500 && job.chunkSize == kChunk);
    NN_TEST_CHECK(job.pInput == g.readBuffers[0] && job.pWorkspace == f.pWorkspace);
    NN_TEST_CHECK(job.pStreamBuffer == f.pWorkspace + 0x271f8 && job.streamBufferSize == 0x20000);
    NN_TEST_CHECK(!nn::os::TryWaitLightEvent(&f.pDecompressor->job.idleEvent));   // the job stays taken
    NN_TEST_CHECK(f.status == -100 && g.closes == 1);
    f.Free(pBuffer);
}

void TestParallelFailures() {
    // a step's failure: the result's status, the buffer freed
    Reset();
    MakeFile(kChunk * 3);
    g.jobFailAt = 1;
    {
        Fixture f(true);
        NN_TEST_CHECK(f.Load() == nullptr);
        NN_TEST_CHECK(f.status == sead::ZstdDecompressor::Status_DecodeFailed);
        NN_TEST_CHECK(g.jobInputs.size() == 2 && g.arrayDeletes == 1);
    }
    // the file ended inside the frame
    Reset();
    MakeFile(kChunk + 4);
    g.jobEndState = sead::ZstdDecompJob::State_Decoding;
    {
        Fixture f(true);
        NN_TEST_CHECK(f.Load() == nullptr);
        NN_TEST_CHECK(f.status == sead::ZstdDecompressor::Status_FrameUnfinished);
    }
    // a failed read while a chunk decodes: reported even when quiet
    Reset();
    MakeFile(kChunk * 3);
    g.readFails = true;
    {
        Fixture f(true);
        f.arg.flags = sead::ResourceLoadArg::Flag_Quiet;
        NN_TEST_CHECK(f.Load() == nullptr);
        NN_TEST_CHECK(f.status == sead::ZstdDecompressor::Status_ReadFailed && g.arrayDeletes == 1 && g.closes == 1);
    }
}

void TestDivSize() {
    Reset();
    MakeFile(50);
    Fixture f(true);
    f.arg.divSize = 0x18;
    u8* pBuffer = f.Load();
    NN_TEST_CHECK(pBuffer != nullptr && f.size == 100);
    NN_TEST_CHECK((g.readSizes == std::vector<u32>{0x18, 0x18, 0x10}));
    f.Free(pBuffer);
}

void TestFailures() {
    using D = sead::ZstdDecompressor;
    // a size multiple not of 32: nothing opened
    Reset();
    {
        Fixture f(true);
        f.arg.loadDataSizeMultiple = 0x30;
        NN_TEST_CHECK(f.Load() == nullptr && f.status == D::Status_BadSizeMultiple && g.writableAsks == 0 && g.closes == 0);
    }
    // the open fails (also an unavailable device)
    Reset();
    g.openFails = true;
    {
        Fixture f(true);
        NN_TEST_CHECK(f.Load() == nullptr && f.status == D::Status_OpenFailed && g.closes == 0);
    }
    Reset();
    Device().isAvailable = 0;
    {
        Fixture f(false);
        NN_TEST_CHECK(f.Load() == nullptr && f.status == D::Status_OpenFailed && g.writableAsks == 0 && g.arrayNews == 0);
    }
    // a bad header (quiet: not reported), the load's workspace freed
    Reset();
    MakeFile(40);
    g.headerResult = 6;
    {
        Fixture f(false);
        NN_TEST_CHECK(f.Load() == nullptr && f.status == D::Status_BadHeader);
        NN_TEST_CHECK(g.arrayNews == 1 && g.arrayDeletes == 1 && g.closes == 1);
    }
    Reset();
    MakeFile(40);
    g.headerResult = 6;
    {
        Fixture f(true);
        f.arg.flags = sead::ResourceLoadArg::Flag_Quiet;
        NN_TEST_CHECK(f.Load() == nullptr && f.status == -100);
    }
    // an unknown size, a buffer too small
    Reset();
    MakeFile(40);
    g.contentSize = ~u64{0};
    {
        Fixture f(true);
        NN_TEST_CHECK(f.Load() == nullptr && f.status == D::Status_UnknownSize);
    }
    Reset();
    MakeFile(40);
    {
        Fixture f(true);
        f.arg.loadDataBufferSize = 50;
        NN_TEST_CHECK(f.Load() == nullptr && f.status == D::Status_BufferTooSmall && g.allocs == 0);
    }
    // no memory for the buffer: reported even when quiet
    Reset();
    MakeFile(40);
    g.allocFails = true;
    {
        Fixture f(true);
        f.arg.flags = sead::ResourceLoadArg::Flag_Quiet;
        NN_TEST_CHECK(f.Load() == nullptr && f.status == D::Status_NoMemory);
    }
    // zstd's errors: the output too small (2), others (1), a result past 31 bits (11); the buffer freed
    Reset();
    MakeFile(40);
    g.decodeResult = ~usize{0} - 69;
    g.errorCode = 0x46;
    {
        Fixture f(true);
        NN_TEST_CHECK(f.Load() == nullptr && f.status == D::Status_BufferTooSmall && g.arrayDeletes == 1);
    }
    Reset();
    MakeFile(40);
    g.decodeResult = ~usize{0} - 9;
    g.errorCode = 10;
    {
        Fixture f(true);
        NN_TEST_CHECK(f.Load() == nullptr && f.status == D::Status_DecodeFailed);
    }
    Reset();
    MakeFile(40);
    g.decodeResult = 0x80000000u;
    {
        Fixture f(true);
        NN_TEST_CHECK(f.Load() == nullptr && f.status == D::Status_DecodeError);
    }
}

void TestAlignment() {
    // the argument's alignment against the resource's; a negative one from the heap's end
    Reset();
    MakeFile(40);
    g.resourceAlignment = 0x40;
    {
        Fixture f(true);
        f.arg.loadDataAlignment = -0x100;
        u8* pBuffer = f.Load();
        NN_TEST_CHECK(g.lastAlignment == -0x100);
        f.Free(pBuffer);
    }
    Reset();
    MakeFile(40);
    g.resourceAlignment = 0x10;
    {
        Fixture f(true);
        f.arg.instanceAlignment = -4;
        u8* pBuffer = f.Load();
        NN_TEST_CHECK(g.lastAlignment == -0x20);
        f.Free(pBuffer);
    }
}

// ---- the file device manager ----

alignas(16) u8 s_ContentDevice[0x100];
alignas(16) u8 s_SaveDevice[0x100];

/// A device with its drive name, listed in the manager
sead::FileDevice& ListDevice(u8* pMemory, const char* pDrive) {
    std::memset(pMemory, 0, 0x100);
    auto& device = *reinterpret_cast<sead::FileDevice*>(pMemory);
    new (&device.driveName) sead::FixedSafeString<32>(pDrive);
    device.isAvailable = 1;
    device.listNode.pData = &device;
    device.listNode.insertBefore(Mgr().deviceList);
    ++Mgr().deviceCount;
    return device;
}

void TestFindIndex() {
    using sead::SafeString;
    NN_TEST_CHECK(SafeString("abc").findIndex(SafeString("")) == 0);
    NN_TEST_CHECK(SafeString("abc").findIndex(SafeString("bc")) == 1);
    NN_TEST_CHECK(SafeString("abc").findIndex(SafeString("abcd")) == -1);
    NN_TEST_CHECK(SafeString("abcb").findIndex(SafeString("cd")) == -1);
    NN_TEST_CHECK(SafeString("content://a://b").findIndex(SafeString("://")) == 7);
    const char* pText = "xyz";
    NN_TEST_CHECK(SafeString(pText).findIndex(SafeString(pText + 1)) == 1);  // the same characters
    NN_TEST_CHECK(SafeString("ab").comparen(SafeString("abc"), 3) == -1);
    NN_TEST_CHECK(SafeString("abd").comparen(SafeString("abc"), 3) == 1);
    NN_TEST_CHECK(SafeString("abd").comparen(SafeString("abc"), 2) == 0);
    NN_TEST_CHECK(SafeString("ab").getPart(2).isEmpty() && SafeString("ab").getPart(3).cstr()[0] == '\0');

    // copyAt: cut to the buffer, nothing written for an empty string
    sead::FixedSafeString<4> cut;
    NN_TEST_CHECK(cut.copyAt(0, SafeString("abcdef")) == 3 && SafeString(cut.cstr()).isEqual(SafeString("abc")));
    NN_TEST_CHECK(cut.copyAt(0, SafeString("")) == 0 && SafeString(cut.cstr()).isEqual(SafeString("abc")));
    NN_TEST_CHECK(cut.copyAt(0, SafeString("x")) == 1 && SafeString(cut.cstr()).isEqual(SafeString("xbc")));
}

void TestFileDeviceMgr() {
    using sead::SafeString;
    Reset();
    sead::FileDevice& content = ListDevice(s_ContentDevice, "content");
    sead::FileDevice& save = ListDevice(s_SaveDevice, "save");

    // the drive's device opens the path without it
    {
        sead::FileHandle handle;
        NN_TEST_CHECK(Mgr().TryOpen(&handle, SafeString("content://Model/a.bfres.zs"), 0, 0x100) == &content);
        NN_TEST_CHECK(g.openedPath == "Model/a.bfres.zs" && handle.pOriginalDevice == &content && handle.divSize == 0x100);
    }
    {
        sead::FileHandle handle;
        NN_TEST_CHECK(Mgr().TryOpen(&handle, SafeString("save://x"), 0, 0) == &save && g.openedPath == "x");
    }
    // no drive: the default device, the whole path
    {
        sead::FileHandle handle;
        NN_TEST_CHECK(Mgr().TryOpen(&handle, SafeString("Shader/b.zs"), 0, 0) == &MgrDevice());
        NN_TEST_CHECK(g.openedPath == "Shader/b.zs" && g.pOpenedDevice == &MgrDevice());
    }
    // an unknown drive: none, nothing opened
    g.pOpenedDevice = nullptr;
    {
        sead::FileHandle handle;
        NN_TEST_CHECK(Mgr().TryOpen(&handle, SafeString("rom://x"), 0, 0) == nullptr && g.pOpenedDevice == nullptr);
    }
    // a drive name that only starts like a device's is another drive
    NN_TEST_CHECK(Mgr().FindDeviceFromPath(SafeString("cont://x"), nullptr) == nullptr);
    NN_TEST_CHECK(Mgr().FindDeviceFromPath(SafeString("contents://x"), nullptr) == nullptr);

    // the found device's path without the drive, only with a device
    sead::FixedSafeString<32> noDrive("unchanged");
    NN_TEST_CHECK(Mgr().FindDeviceFromPath(SafeString("rom://x"), &noDrive) == nullptr);
    NN_TEST_CHECK(SafeString(noDrive.cstr()).isEqual(SafeString("unchanged")));
    NN_TEST_CHECK(Mgr().FindDeviceFromPath(SafeString("save://"), &noDrive) == &save && noDrive.isEmpty());
    // no default device
    Mgr().pDefaultDevice = nullptr;
    NN_TEST_CHECK(Mgr().FindDeviceFromPath(SafeString("a"), &noDrive) == nullptr);
    Mgr().pDefaultDevice = &MgrDevice();

    // the drive name and the path without it
    sead::FixedSafeString<32> drive("old");
    NN_TEST_CHECK(sead::FileDeviceMgr::GetDriveName(&drive, SafeString("content://a")) &&
                  SafeString(drive.cstr()).isEqual(SafeString("content")));
    NN_TEST_CHECK(!sead::FileDeviceMgr::GetDriveName(&drive, SafeString("a/b")) && drive.isEmpty());
    sead::FixedSafeString<8> path;
    sead::FileDeviceMgr::GetPathWithoutDrive(&path, SafeString("d://abcdefghij"));
    NN_TEST_CHECK(SafeString(path.cstr()).isEqual(SafeString("abcdefg")));
    sead::FileDeviceMgr::GetPathWithoutDrive(&path, SafeString("xy"));
    NN_TEST_CHECK(SafeString(path.cstr()).isEqual(SafeString("xy")));

    // the device's open: no handle, not available, a write to a device that is not writable
    NN_TEST_CHECK(content.TryOpen(nullptr, SafeString("a"), 0, 0) == nullptr);
    g.writableAsks = 0;
    {
        sead::FileHandle handle;
        g.writable = false;
        NN_TEST_CHECK(content.TryOpen(&handle, SafeString("a"), 1, 0) == nullptr && g.writableAsks == 1);
        NN_TEST_CHECK(handle.pDevice == nullptr && handle.pOriginalDevice == nullptr);
        NN_TEST_CHECK(content.TryOpen(&handle, SafeString("a"), 0, 0) == &content && g.writableAsks == 2);
    }
    {
        sead::FileHandle handle;
        g.writable = true;
        NN_TEST_CHECK(Mgr().TryOpen(&handle, SafeString("save://w"), 1, 0) == &save);
    }
    {
        sead::FileHandle handle;
        save.isAvailable = 0;
        NN_TEST_CHECK(Mgr().TryOpen(&handle, SafeString("save://w"), 0, 0) == nullptr);
    }
    Reset();
}

// ---- the SZS decompressor ----

constexpr u32 kSzsChunk = 0x40;

/// A Yaz0 file's header: its size and alignment (big-endian)
std::vector<u8> Yaz0Header(u32 size, u32 alignment) {
    std::vector<u8> file = {'Y', 'a', 'z', '0'};
    for (u32 value : {size, alignment, 0u}) {
        for (s32 shift = 24; shift >= 0; shift -= 8) file.push_back(static_cast<u8>(value >> shift));
    }
    return file;
}

/// A decompressor with its own workspace (or none: one each load)
struct SzsFixture {
    explicit SzsFixture(bool hasWorkspace) {
        pDecompressor = static_cast<sead::SzsDecompressor*>(std::aligned_alloc(16, 0x200));
        std::memset(static_cast<void*>(pDecompressor), 0, 0x200);
        pDecompressor->chunkSize = kSzsChunk;
        if (hasWorkspace) pWorkspace = static_cast<u8*>(std::aligned_alloc(32, kSzsChunk * 2));
        pDecompressor->pWorkspace = pWorkspace;
        nn::os::InitializeLightEvent(&pDecompressor->job.idleEvent, true, nn::os::EventClearMode_ManualClear);
        nn::os::InitializeLightEvent(&pDecompressor->job.stepEvent, false, nn::os::EventClearMode_ManualClear);
        g_pSzs = pDecompressor;
        std::memset(&arg, 0, sizeof arg);
        arg.path = sead::SafeString("Layout/Title.szs");
        arg.pLoadDataHeap = TestHeap();
        arg.pDevice = &Device();
        arg.pStatus = &status;
    }
    ~SzsFixture() {
        g_pSzs = nullptr;
        std::free(pWorkspace);
        std::free(pDecompressor);
    }
    u8* Load() { return pDecompressor->TryDecompFromDevice(arg, &resource, &size, &allocSize, &isAllocated); }

    sead::SzsDecompressor* pDecompressor = nullptr;
    u8* pWorkspace = nullptr;
    sead::ResourceLoadArg arg;
    engine::res::Resource resource{};
    s32 status = -100;
    u32 size = 0;
    u32 allocSize = 0;
    bool isAllocated = false;
};

void TestSzsDecode() {
    using S = sead::SzsDecompressor;
    // literals "abc", a copy of 6 at distance 3, a literal "x", a long copy of 0x14 at distance 1, a literal "!"
    std::vector<u8> file = Yaz0Header(3 + 6 + 1 + 0x14 + 1, 0);
    const u8 groups[] = {0xea, 'a', 'b', 'c', 0x40, 0x02, 'x', 0x00, 0x00, 0x02, '!'};
    // 0xea = 1110 1010: literal x3, copy, literal, copy, literal (the last bit is not read)
    file.insert(file.end(), groups, groups + sizeof groups);
    u8 out[64] = {};
    const s32 left = S::Decode(out, file.data());
    const std::string expected = "abcabcabc" + std::string(21, 'x') + "!";
    NN_TEST_CHECK(left == 0);
    NN_TEST_CHECK(std::memcmp(out, expected.data(), expected.size()) == 0);

    // the size ends inside a copy: negative, what it wrote past it counted
    std::vector<u8> shortFile = Yaz0Header(5, 0);
    shortFile.insert(shortFile.end(), groups, groups + sizeof groups);
    NN_TEST_CHECK(S::Decode(out, shortFile.data()) == 5 - 3 - 6);

    // the whole file: its size, -1 for another format, -2 for too small an output
    std::memset(out, 0, sizeof out);
    NN_TEST_CHECK(S::Decomp(out, sizeof out, file.data()) == static_cast<s32>(expected.size()));
    NN_TEST_CHECK(std::memcmp(out, expected.data(), expected.size()) == 0);
    NN_TEST_CHECK(S::Decomp(out, 10, file.data()) == -2);
    file[0] = 'Z';
    NN_TEST_CHECK(S::Decomp(out, sizeof out, file.data()) == -1);
}

void TestSzsSmallFile() {
    using S = sead::SzsDecompressor;
    Reset();
    g.file = Yaz0Header(3 + 6 + 1 + 0x14 + 1, 0);
    const u8 groups[] = {0xea, 'a', 'b', 'c', 0x40, 0x02, 'x', 0x00, 0x00, 0x02, '!'};
    g.file.insert(g.file.end(), groups, groups + sizeof groups);
    {
        SzsFixture f(false);
        u8* pBuffer = f.Load();
        NN_TEST_CHECK(pBuffer != nullptr && f.status == -100);
        NN_TEST_CHECK(pBuffer != nullptr && std::memcmp(pBuffer, "abcabcabcx", 10) == 0 && pBuffer[30] == '!');
        NN_TEST_CHECK(f.size == 31 && f.allocSize == 32 && f.isAllocated);
        // the workspace (two chunks, from the heap's end) then the buffer (the resource's alignment), the workspace freed
        NN_TEST_CHECK(g.newAlignments.size() == 2 && g.newAlignments[0] == -0x20 && g.newAlignments[1] == 0x1000);
        NN_TEST_CHECK(g.arrayDeletes == 1 && g.closes == 1 && g.szsSteps.empty() && g.sizeAsks == 0);
        std::free(pBuffer);
    }
    // the file's alignment over the resource's; the argument's buffer size caps the size; a size multiple
    Reset();
    g.file = Yaz0Header(31, 0x2000);
    g.file.insert(g.file.end(), groups, groups + sizeof groups);
    {
        SzsFixture f(true);
        f.arg.loadDataSizeMultiple = 0x40;
        u8* pBuffer = f.Load();
        NN_TEST_CHECK(pBuffer != nullptr && g.newAlignments.size() == 1 && g.newAlignments[0] == 0x2000);
        NN_TEST_CHECK(f.allocSize == 0x40 && g.arrayDeletes == 0);
        std::free(pBuffer);
    }
    // the argument's alignment below the file's: reported, the file's taken, then the resource's when larger
    Reset();
    g.file = Yaz0Header(31, 0x80);
    g.file.insert(g.file.end(), groups, groups + sizeof groups);
    {
        SzsFixture f(true);
        f.arg.loadDataAlignment = -0x40;
        g.resourceAlignment = 0x10;
        u8* pBuffer = f.Load();
        NN_TEST_CHECK(pBuffer != nullptr && f.status == S::Status_BadSizeMultiple && g.newAlignments[0] == -0x80);
        std::free(pBuffer);
    }
    // the argument's buffer
    Reset();
    g.file = Yaz0Header(31, 0x20);
    g.file.insert(g.file.end(), groups, groups + sizeof groups);
    {
        SzsFixture f(true);
        alignas(64) u8 buffer[0x40] = {};
        f.arg.pLoadDataBuffer = buffer;
        f.arg.loadDataBufferSize = sizeof buffer;
        NN_TEST_CHECK(f.Load() == buffer && f.size == 31 && !f.isAllocated && g.arrayNews == 0);
        NN_TEST_CHECK(buffer[30] == '!');
        // a smaller buffer size caps the size (the decoding checks the rounded size: 32 holds the 31 bytes); misaligned
        // for the file (each load from the file's start)
        g.readAt = 0;
        f.arg.loadDataBufferSize = 16;
        NN_TEST_CHECK(f.Load() == buffer && f.size == 16 && f.allocSize == 32 && f.status == -100);
        g.readAt = 0;
        f.arg.loadDataBufferSize = sizeof buffer;
        f.arg.pLoadDataBuffer = buffer + 8;
        NN_TEST_CHECK(f.Load() == nullptr && f.status == S::Status_BadSizeMultiple);
        // a buffer size of 0 with the argument's buffer is too small
        g.readAt = 0;
        f.status = -100;
        f.arg.pLoadDataBuffer = buffer;
        f.arg.loadDataBufferSize = 0;
        NN_TEST_CHECK(f.Load() == nullptr && f.status == S::Status_BufferTooSmall);
    }
}

void TestSzsStreaming() {
    using S = sead::SzsDecompressor;
    Reset();
    g.file = Yaz0Header(0x300, 0);
    g.file.resize(0x100, 0xff);
    {
        SzsFixture f(true);
        u8* pBuffer = f.Load();
        NN_TEST_CHECK(pBuffer != nullptr && f.status == -100 && f.size == 0x300 && f.isAllocated);
        // a step for each chunk read while the previous one decodes, then the last
        NN_TEST_CHECK(g.szsSteps == (std::vector<s32>{0, 1, 2, 3}));
        NN_TEST_CHECK(g.readSizes == (std::vector<u32>{kSzsChunk, kSzsChunk, kSzsChunk, kSzsChunk}));
        NN_TEST_CHECK(g.readBuffers.size() == 4 && g.readBuffers[0] == f.pWorkspace && g.readBuffers[1] == f.pWorkspace + kSzsChunk &&
                      g.readBuffers[2] == f.pWorkspace && g.readBuffers[3] == f.pWorkspace + kSzsChunk);
        const sead::SzsDecompJob& job = f.pDecompressor->job;
        NN_TEST_CHECK(job.pInput == f.pWorkspace && job.fileSize == 0x100 && job.chunkSize == kSzsChunk && g.sizeAsks == 1);
        NN_TEST_CHECK(job.context.pDestination == pBuffer && job.context.forceDestCount == 0x300 &&
                      job.context.headerSize == 0x10 && job.context.destCount == 0);
        std::free(pBuffer);
    }
    // a file of exactly one chunk: streamed, the last step only
    Reset();
    g.file = Yaz0Header(0x80, 0);
    g.file.resize(kSzsChunk, 0);
    {
        SzsFixture f(true);
        u8* pBuffer = f.Load();
        NN_TEST_CHECK(pBuffer != nullptr && g.szsSteps == (std::vector<s32>{0}) && g.readSizes.size() == 1);
        std::free(pBuffer);
    }
    // the last read short of a chunk
    Reset();
    g.file = Yaz0Header(0x300, 0);
    g.file.resize(0x90, 0);
    {
        SzsFixture f(true);
        u8* pBuffer = f.Load();
        NN_TEST_CHECK(g.readSizes == (std::vector<u32>{kSzsChunk, kSzsChunk, 0x10}) && g.szsSteps.size() == 3);
        std::free(pBuffer);
    }
    // a step fails: the rest is not sent, the status mapped, the buffer freed
    Reset();
    g.file = Yaz0Header(0x300, 0);
    g.file.resize(0x100, 0);
    g.szsFailAt = 1;
    g.szsFailResult = -2;
    {
        SzsFixture f(true);
        NN_TEST_CHECK(f.Load() == nullptr && f.status == S::Status_BufferTooSmall);
        NN_TEST_CHECK(g.szsSteps == (std::vector<s32>{0, 1}) && g.arrayDeletes == 1);
    }
    // the last step fails: an unknown result
    Reset();
    g.file = Yaz0Header(0x300, 0);
    g.file.resize(0x80, 0);
    g.szsFailAt = 1;
    g.szsFailResult = -7;
    {
        SzsFixture f(true);
        NN_TEST_CHECK(f.Load() == nullptr && f.status == S::Status_DecodeError && g.szsSteps.size() == 2);
    }
    // a read fails: reported even when quiet
    Reset();
    g.file = Yaz0Header(0x300, 0);
    g.file.resize(0x100, 0);
    g.readFails = true;
    {
        SzsFixture f(true);
        f.arg.flags = sead::ResourceLoadArg::Flag_Quiet;
        NN_TEST_CHECK(f.Load() == nullptr && f.status == S::Status_ReadFailed && g.arrayDeletes == 1 && g.closes == 1);
    }
}

void TestSzsFailures() {
    using S = sead::SzsDecompressor;
    const u8 groups[] = {0xea, 'a', 'b', 'c', 0x40, 0x02, 'x', 0x00, 0x00, 0x02, '!'};
    auto expect = [&](std::vector<u8> file, auto setUp, s32 status, bool quietToo) {
        for (bool quiet : {false, true}) {
            Reset();
            g.file = file;
            SzsFixture f(false);
            setUp(f);
            if (quiet) f.arg.flags = sead::ResourceLoadArg::Flag_Quiet;
            NN_TEST_CHECK(f.Load() == nullptr);
            NN_TEST_CHECK(f.status == (quiet && !quietToo ? -100 : status));
            // what it allocated freed (the workspace when it was made, the buffer)
            NN_TEST_CHECK(g.arrayDeletes == static_cast<s32>(g.arrayNews) - (g.newFails ? 1 : 0));
        }
    };
    auto none = [](SzsFixture&) {};
    std::vector<u8> good = Yaz0Header(31, 0);
    good.insert(good.end(), groups, groups + sizeof groups);

    expect(good, [](SzsFixture& f) { f.arg.loadDataSizeMultiple = 0x30; }, S::Status_BadSizeMultiple, true);
    expect(good, [](SzsFixture&) { g.openFails = true; }, S::Status_OpenFailed, true);
    expect(good, [](SzsFixture&) { g.newFails = true; }, S::Status_NoMemory, true);
    expect(std::vector<u8>(good.begin(), good.begin() + 15), none, S::Status_BadHeader, false);
    expect(Yaz0Header(0, 0), none, S::Status_UnknownSize, false);
    expect(Yaz0Header(31, 3), none, S::Status_BadAlignment, false);
    std::vector<u8> other = good;
    other[0] = 'X';
    expect(other, none, S::Status_DecodeFailed, false);
    expect(good, [](SzsFixture& f) { f.arg.pDevice = nullptr; Mgr().pDefaultDevice = nullptr; }, S::Status_OpenFailed, true);
}

}  // namespace

int main() {
    TestSzsDecode();
    TestSzsSmallFile();
    TestSzsStreaming();
    TestSzsFailures();
    TestFindIndex();
    TestFileDeviceMgr();
    TestSmallFile();
    TestArgBufferAndDictionary();
    TestParallel();
    TestParallelFailures();
    TestDivSize();
    TestFailures();
    TestAlignment();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
