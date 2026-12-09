// The zstd decompressor's load: the file read into the workspace a chunk at a time and decoded with zstd
#include <cstring>
#include <new>

#include "engine/engine_Resource.h"
#include "nn/os/os_LightEvent.h"
#include "sead/sead_Decompressor.h"
#include "sead/sead_Delegate1.h"
#include "sead/sead_FileDevice.h"
#include "sead/sead_Heap.h"

namespace sead {

namespace {

// The workspace: zstd's context, its stream buffer, then two chunks at a 32-byte boundary
constexpr u32 kDCtxSize = 0x271f8;
constexpr u32 kStreamBufferSize = 0x20000;
constexpr u32 kReadAlignment = 0x20;
constexpr u32 kWorkspaceFixedSize = kDCtxSize + kStreamBufferSize + kReadAlignment - 1;
constexpr s32 kWorkspaceAlignment = -8;
constexpr u64 kMaxWindowSize = (1u << 27) + 1;
constexpr s32 kLoadDataAlignment = 0x20;

constexpr u64 kContentSizeUnknown = ~u64{0};
constexpr u64 kContentSizeError = ~u64{0} - 1;
constexpr usize kZstdErrorLowest = ~usize{0} - 0x76;   // ZSTD_isError: at or above it
constexpr s32 kZstdError_DstSizeTooSmall = 0x46;
constexpr s32 kDecodeFailed = -1;
constexpr s32 kDecodeOutputTooSmall = -2;

/// The load status of a decoding's result: 0 at or above 0; -1, -2 and -3: 1, 2 and 3; else 11 (f_834ab2b0)
s32 GetDecodeStatus(s32 result) {
    constexpr s32 kStatuses[3] = {ZstdDecompressor::Status_DecodeFailed, ZstdDecompressor::Status_BufferTooSmall,
                                  ZstdDecompressor::Status_FrameUnfinished};
    if (result >= 0) return 0;
    if (static_cast<u32>(result) < static_cast<u32>(-3)) return ZstdDecompressor::Status_DecodeError;
    return kStatuses[~result];
}

template <typename T>
void Put(u8* pBase, usize offset, T value) {
    std::memcpy(pBase + offset, &value, sizeof value);
}

/// zstd's context made in the workspace (ZSTD_initStaticDCtx, zstd 1.4: the fields the engine sets)
void InitStaticDCtx(u8* pWorkspace) {
    Put<u64>(pWorkspace, 0x7148, kDCtxSize);   // its static size
    Put<u64>(pWorkspace, 0x7060, 0);
    Put<u64>(pWorkspace, 0x71a0, 0);
    Put<u32>(pWorkspace, 0x7110, 0);
    Put<u64>(pWorkspace, 0x71c0, 0);
    Put<u32>(pWorkspace, 0x71c8, 0);
    Put<u32>(pWorkspace, 0x71d4, 0);
    Put<u32>(pWorkspace, 0x7150, 0);
    Put<u64>(pWorkspace, 0x7158, 0);
    Put<u64>(pWorkspace, 0x7160, 0);
    Put<u64>(pWorkspace, 0x7180, 0);
    Put<u64>(pWorkspace, 0x7190, kMaxWindowSize);
    Put<u8*>(pWorkspace, 0x7178, pWorkspace + kDCtxSize);   // its stream buffer
    Put<u64>(pWorkspace, 0x716c, 0);
}

/// The size rounded up to the multiple (an unsigned 32-bit product; past it the largest multiple that fits)
u32 RoundUpToMultiple(u32 size, u32 multiple) {
    if (multiple == 0) return (size + kReadAlignment - 1) & ~(kReadAlignment - 1);
    u32 count = size / multiple;
    if (size == count * multiple) return size;
    ++count;
    if ((static_cast<u64>(multiple) * count >> 32) != 0) count = ~u32{0} / multiple;
    return count * multiple;
}

/// The buffer's alignment: the resource's (at least 32) unless the argument gives one; negative: from the heap's end
s32 GetLoadDataAlignment(const ResourceLoadArg& arg, engine::res::Resource* pResource) {
    engine::res::BinaryResource* pBinary = pResource != nullptr ? engine::res::CastBinaryResource(pResource) : nullptr;
    if (pBinary == nullptr) return arg.instanceAlignment <= -1 ? kLoadDataAlignment : -kLoadDataAlignment;
    if (arg.loadDataAlignment == 0) {
        const s32 wanted = pBinary->GetLoadDataAlignment();
        const s32 alignment = wanted > kLoadDataAlignment ? wanted : kLoadDataAlignment;
        return arg.instanceAlignment < 0 ? -alignment : alignment;
    }
    const u32 given = arg.loadDataAlignment < 0 ? 0u - static_cast<u32>(arg.loadDataAlignment) : static_cast<u32>(arg.loadDataAlignment);
    s32 alignment = given > static_cast<u32>(kLoadDataAlignment) ? static_cast<s32>(given) : kLoadDataAlignment;
    const s32 wanted = pBinary->GetLoadDataAlignment();
    if (alignment < wanted) alignment = wanted;
    return arg.loadDataAlignment < 0 ? -alignment : alignment;
}

/// The status, unless there is no place for it
void SetStatus(const ResourceLoadArg& arg, s32 status) {
    if (arg.pStatus != nullptr) *arg.pStatus = status;
}

/// The status of a failure the argument may keep quiet
void SetDecodeStatus(const ResourceLoadArg& arg, s32 status) {
    if ((arg.flags & ResourceLoadArg::Flag_Quiet) == 0) SetStatus(arg, status);
}

}  // namespace

u8* ZstdDecompressor::TryDecompFromDevice(const ResourceLoadArg& arg, engine::res::Resource* pResource, u32* pOutSize,
                                          u32* pOutAllocSize, bool* pOutAllocated) {
    Heap* pHeap = arg.pLoadDataHeap != nullptr ? arg.pLoadDataHeap : GetCurrentHeap();
    if ((arg.loadDataSizeMultiple & (kReadAlignment - 1)) != 0) {
        SetStatus(arg, Status_BadSizeMultiple);
        return nullptr;
    }

    FileHandle handle;
    FileDevice* pOpened = arg.pDevice != nullptr ? arg.pDevice->TryOpen(&handle, arg.path, 0, arg.divSize)
                                                 : s_pFileDeviceMgr->TryOpen(&handle, arg.path, 0, arg.divSize);
    if (pOpened == nullptr) {
        SetStatus(arg, Status_OpenFailed);
        return nullptr;
    }

    const u32 workspaceSize = chunkSize * 2 + kWorkspaceFixedSize;
    u8* pLoadWorkspace = pWorkspace;
    if (pLoadWorkspace == nullptr) {
        pLoadWorkspace = new (pHeap, kWorkspaceAlignment, std::nothrow) u8[workspaceSize];
        if (pLoadWorkspace == nullptr) {
            SetStatus(arg, Status_NoMemory);
            return nullptr;
        }
    }
    u8* pBuffer = TryDecompIntoWorkspace(arg, pResource, handle, pLoadWorkspace, workspaceSize, pHeap, pOutSize,
                                         pOutAllocSize, pOutAllocated);
    if (pWorkspace == nullptr) DeleteArray(pLoadWorkspace);
    return pBuffer;
}

u8* ZstdDecompressor::TryDecompIntoWorkspace(const ResourceLoadArg& arg, engine::res::Resource* pResource,
                                             FileHandle& handle, u8* pLoadWorkspace, u32 workspaceSize, Heap* pHeap,
                                             u32* pOutSize, u32* pOutAllocSize, bool* pOutAllocated) {
    const uintptr_t workspace = reinterpret_cast<uintptr_t>(pLoadWorkspace);
    const uintptr_t readStart = (workspace + kWorkspaceFixedSize) & ~uintptr_t{kReadAlignment - 1};
    const s64 readRoom = static_cast<s64>(((workspace + workspaceSize) & ~uintptr_t{kReadAlignment - 1}) - readStart);
    if (workspaceSize < kDCtxSize + kStreamBufferSize + 1 || (workspace & 7) != 0 || readRoom < 1 ||
        (static_cast<u64>(readRoom) & 0xffffffe0u) == 0) {
        SetStatus(arg, Status_NoMemory);
        return nullptr;
    }
    u8* const pRead = reinterpret_cast<u8*>(readStart);

    u32 readSize = 0;
    if (!handle.TryRead(&readSize, pRead, chunkSize)) {
        SetStatus(arg, Status_ReadFailed);
        return nullptr;
    }

    // ZSTD_getFrameContentSize, then ZSTD_getDictID_fromFrame
    ZstdFrameHeader header = {};
    const usize headerResult = GetZstdFrameHeader(&header, pRead, readSize, 0);
    u64 contentSize = header.frameType == ZstdFrameHeader::FrameType_Skippable ? 0 : header.frameContentSize;
    if (headerResult != 0) contentSize = kContentSizeError;
    if (contentSize == kContentSizeError) {
        SetDecodeStatus(arg, Status_BadHeader);
        return nullptr;
    }
    if (contentSize == kContentSizeUnknown) {
        SetDecodeStatus(arg, Status_UnknownSize);
        return nullptr;
    }
    const void* pDDict = nullptr;
    if (GetZstdFrameHeader(&header, pRead, readSize, 0) < kZstdErrorLowest && header.dictID != 0) {
        pDDict = FindZstdDictionary(this, header.dictID);
    }

    const u32 size = static_cast<u32>(contentSize);
    if (arg.loadDataBufferSize < size && arg.loadDataBufferSize != 0) {
        SetDecodeStatus(arg, Status_BufferTooSmall);
        return nullptr;
    }
    const u32 allocSize = RoundUpToMultiple(size, arg.loadDataSizeMultiple);

    u8* pBuffer = arg.pLoadDataBuffer;
    bool isAllocated = false;
    if (pBuffer == nullptr) {
        const s32 alignment = GetLoadDataAlignment(arg, pResource);
        if (s_pHeapMgr == nullptr) {
            pBuffer = static_cast<u8*>(AlignedAlloc(alignment, allocSize));
        } else {
            Heap* pAllocHeap = pHeap != nullptr ? pHeap : GetCurrentHeap();
            if (pAllocHeap == nullptr) {
                SetStatus(arg, Status_NoMemory);
                return nullptr;
            }
            pBuffer = static_cast<u8*>(TryAlloc(pAllocHeap, allocSize, alignment));
        }
        if (pBuffer == nullptr) {
            SetStatus(arg, Status_NoMemory);
            return nullptr;
        }
        isAllocated = true;
    }

    s32 failure = 0;   // a decoding's negative result
    bool isDone = false;
    const u32 loadChunkSize = chunkSize;
    if (readSize < loadChunkSize) {
        // the whole file in the first chunk: decoded at once
        InitStaticDCtx(pLoadWorkspace);
        const usize result = DecompressZstdFrames(pLoadWorkspace, pBuffer, allocSize, pRead, readSize, nullptr, 0, pDDict);
        if (result >= kZstdErrorLowest) {
            failure = GetZstdErrorCode(result) == kZstdError_DstSizeTooSmall ? kDecodeOutputTooSmall : kDecodeFailed;
        } else if (static_cast<s32>(result) < 0) {
            failure = static_cast<s32>(result);
        } else {
            isDone = true;
        }
    } else {
        // the decoding thread takes each chunk while the next is read into the other half
        nn::os::WaitLightEvent(&job.idleEvent);
        nn::os::ClearLightEvent(&job.idleEvent);
        job.chunkSize = loadChunkSize;
        job.pOutput = pBuffer;
        job.outputRoom = static_cast<s32>(size);
        job.unk24 = 0;
        job.pWorkspace = pLoadWorkspace;
        job.pDCtx = nullptr;
        job.pInput = pRead;
        job.result = 0;
        job.pDDict = pDDict;
        job.state = ZstdDecompJob::State_Start;
        job.pStreamBuffer = pLoadWorkspace + kDCtxSize;
        job.streamBufferSize = kStreamBufferSize;
        job.unkb4 = 0;
        job.inputSize = 0;

        u32 chunkBytes = readSize;
        bool isReadFailed = false;
        if (chunkBytes >= chunkSize) {
            u8* const pSecondHalf = pRead + chunkSize;
            u32 step = 0;
            do {
                if (job.result < 0) break;
                nn::os::ClearLightEvent(&job.stepEvent);
                job.inputSize = chunkBytes;
                SendDecompJob(jobSender, &job);
                u8* pNext = (step & 1) == 0 ? pSecondHalf : pRead;
                if (!handle.TryRead(&readSize, pNext, chunkSize)) {
                    isReadFailed = true;
                    break;
                }
                nn::os::WaitLightEvent(&job.stepEvent);
                ++step;
                chunkBytes = readSize;
            } while (chunkBytes >= chunkSize);
        }
        if (isReadFailed) {
            SetStatus(arg, Status_ReadFailed);
        } else if (job.result < 0) {
            failure = job.result;
        } else {
            if (chunkBytes != 0) {
                nn::os::ClearLightEvent(&job.stepEvent);
                job.inputSize = chunkBytes;
                SendDecompJob(jobSender, &job);
                nn::os::WaitLightEvent(&job.stepEvent);
                if (job.result < 0) failure = job.result;
            }
            if (failure == 0) {
                if (job.state == ZstdDecompJob::State_Done) {
                    isDone = true;
                } else {
                    SetDecodeStatus(arg, job.state == ZstdDecompJob::State_Decoding ? Status_FrameUnfinished
                                                                                    : Status_DecodeFailed);
                }
            }
        }
    }

    if (isDone) {
        if (pOutSize != nullptr) *pOutSize = size;
        if (pOutAllocSize != nullptr) *pOutAllocSize = allocSize;
        if (pOutAllocated != nullptr) *pOutAllocated = isAllocated;
        return pBuffer;
    }
    if (failure < 0) SetDecodeStatus(arg, GetDecodeStatus(failure));
    if (isAllocated) DeleteArray(pBuffer);
    return nullptr;
}

}  // namespace sead
