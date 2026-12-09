// The zstd decompressor's load (sead_ZstdDecompressor.cpp) with the file device, the heaps and zstd mocked: a file of one
// chunk decoded at once, a larger one chunk by chunk through the decoding thread's job (both halves of the read space),
// reads split by the handle's div size, and each failure's status (reported or kept quiet) with what it frees and closes
#include <cstdlib>
#include <cstring>
#include <new>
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
    s32 traces = 0;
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
};
Mock g;
sead::ZstdDecompressor* g_pDecompressor = nullptr;

alignas(16) u8 s_Device[0x100];
alignas(16) u8 s_MgrDevice[0x100];
sead::FileDevice& Device() { return *reinterpret_cast<sead::FileDevice*>(s_Device); }
sead::FileDevice& MgrDevice() { return *reinterpret_cast<sead::FileDevice*>(s_MgrDevice); }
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
}

}  // namespace

// ---- the mocked engine calls ----

namespace sead {

alignas(16) unsigned char pFileHandleVtable[0x40] = {};
HeapMgr* const s_pHeapMgr = &s_HeapMgr;
FileDeviceMgr* const s_pFileDeviceMgr = nullptr;

void FileDevice::TraceFilePath(const SafeString&) { ++g.traces; }
bool FileDevice::IsMatchDevice(const FileHandle* pHandle) { return pHandle->pDevice == this; }
FileDevice* FileDevice::DoOpen(FileHandle*, const SafeString&, s32) { return g.openFails ? nullptr : this; }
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
FileDevice* FileDeviceMgr::TryOpen(FileHandle* pHandle, const SafeString& path, s32 flag, u32 divSize) {
    return MgrDevice().TryOpen(pHandle, path, flag, divSize);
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
void SendDecompJob(void* pSender, ZstdDecompJob* pJob) {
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
    NN_TEST_CHECK(pHeap == TestHeap() && alignment == -8);
    return std::aligned_alloc(32, (size + 31) / 32 * 32);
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
    NN_TEST_CHECK(g.closes == 1 && g.pClosedDevice == &Device() && g.traces == 1);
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
        NN_TEST_CHECK(f.Load() == nullptr && f.status == D::Status_BadSizeMultiple && g.traces == 0 && g.closes == 0);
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
        NN_TEST_CHECK(f.Load() == nullptr && f.status == D::Status_OpenFailed && g.traces == 0 && g.arrayNews == 0);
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

}  // namespace

int main() {
    TestSmallFile();
    TestArgBufferAndDictionary();
    TestParallel();
    TestParallelFailures();
    TestDivSize();
    TestFailures();
    TestAlignment();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
