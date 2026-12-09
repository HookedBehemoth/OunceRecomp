// The SZS (Yaz0) decompressor's load: the file's first chunk read into the workspace, decoded at once when it is the
// whole file, else chunk by chunk by the decoding thread while the next chunk is read into the workspace's other half
#include <new>

#include "engine/engine_Resource.h"
#include "engine/engine_System.h"
#include "nn/os/os_LightEvent.h"
#include "sead/sead_Decompressor.h"
#include "sead/sead_Delegate1.h"
#include "sead/sead_FileDevice.h"
#include "sead/sead_Heap.h"

namespace sead {

namespace {

constexpr u32 kYaz0Magic = 0x59617a30;   // "Yaz0"
constexpr u32 kHeaderSize = 0x10;        // magic, size, alignment, reserved
constexpr u32 kSizeMultipleMask = 0x1f;  // the argument's multiple is one of 32
constexpr s32 kWorkspaceAlignment = -0x20;
constexpr s32 kLoadDataAlignment = 0x20;
constexpr u8 kContextHeaderSize = 0x10;
constexpr s32 kDecomp_NotYaz0 = -1;
constexpr s32 kDecomp_OutputTooSmall = -2;
constexpr u32 kLongLengthBase = 0x12;
constexpr u32 kShortLengthBase = 2;
constexpr u32 kDistanceMask = 0xfff;

u32 ReadBigEndian32(const u8* pBytes) {
    return static_cast<u32>(pBytes[0]) << 24 | static_cast<u32>(pBytes[1]) << 16 | static_cast<u32>(pBytes[2]) << 8 |
           static_cast<u32>(pBytes[3]);
}

/// The buffer's alignment: the file's or the resource's (at least 32) unless the argument gives one (then at least
/// the file's, a smaller one reported, and the resource's); negative: from the heap's end
s32 GetLoadDataAlignment(const ResourceLoadArg& arg, engine::res::Resource* pResource, u32 fileAlignment) {
    engine::res::BinaryResource* pBinary = pResource != nullptr ? engine::res::CastBinaryResource(pResource) : nullptr;
    if (pBinary == nullptr) return arg.instanceAlignment <= -1 ? kLoadDataAlignment : -kLoadDataAlignment;
    if (arg.loadDataAlignment == 0) {
        s32 alignment = fileAlignment != 0 ? static_cast<s32>(fileAlignment) : pBinary->GetLoadDataAlignment();
        if (alignment <= kLoadDataAlignment) alignment = kLoadDataAlignment;
        return arg.instanceAlignment < 0 ? -alignment : alignment;
    }
    const u32 given = arg.loadDataAlignment < 0 ? 0u - static_cast<u32>(arg.loadDataAlignment) : static_cast<u32>(arg.loadDataAlignment);
    s32 alignment = given > static_cast<u32>(kLoadDataAlignment) ? static_cast<s32>(given) : kLoadDataAlignment;
    if (alignment < static_cast<s32>(fileAlignment)) {
        arg.SetDecodeStatus(DecompressorStatus::Status_BadSizeMultiple);
        alignment = static_cast<s32>(fileAlignment);
    }
    const s32 wanted = pBinary->GetLoadDataAlignment();
    if (alignment < wanted) alignment = wanted;
    return arg.loadDataAlignment < 0 ? -alignment : alignment;
}

}  // namespace

void SzsDecompContext::Init(u8* pOutput) {
    pDestination = pOutput;
    destCount = 0;
    forceDestCount = 0;
    flagMask = 0;
    flags = 0;
    packHigh = 0;
    unk14 = 0;
    unk18 = 0;
    headerSize = kContextHeaderSize;
}

s32 SzsDecompressor::Decode(u8* pOutput, const u8* pSource) {
    s32 remaining = static_cast<s32>(ReadBigEndian32(pSource + 4));
    const u8* pInput = pSource + kHeaderSize;
    u32 mask = 0;
    u8 groupFlags = 0;
    while (true) {
        mask >>= 1;
        if (mask == 0) {
            groupFlags = *pInput++;
            mask = 0x80;
        }
        if ((groupFlags & mask) != 0) {
            // a byte as it is
            *pOutput++ = *pInput++;
            const s32 before = remaining;
            remaining = static_cast<s32>(static_cast<u32>(before) - 1);
            if (before <= 1) return remaining;
        } else {
            // a copy of earlier output: 4 bits of length (0: a third byte) and 12 of distance
            const u32 pair = static_cast<u32>(pInput[0]) << 8 | pInput[1];
            pInput += 2;
            const u32 distance = (pair & kDistanceMask) + 1;
            u32 length = (pair >> 12) + kShortLengthBase;
            if ((pair >> 12) == 0) length = *pInput++ + kLongLengthBase;
            const s32 before = remaining;
            remaining = static_cast<s32>(static_cast<u32>(before) - length);
            u32 count = length;
            do {
                *pOutput = *(pOutput - distance);
                ++pOutput;
            } while (--count != 0);
            if (before <= static_cast<s32>(length)) return remaining;
        }
    }
}

s32 SzsDecompressor::Decomp(u8* pOutput, u32 outputSize, const u8* pSource) {
    if (ReadBigEndian32(pSource) != kYaz0Magic) return kDecomp_NotYaz0;
    const u32 size = ReadBigEndian32(pSource + 4);
    if (outputSize < size) return kDecomp_OutputTooSmall;
    // (the game: nn::diag::detail::AbortImpl, which stops the game as engine::Fatal does)
    if (Decode(pOutput, pSource) < 0) engine::Fatal("the game aborted: sead::SzsDecompressor's Yaz0 data does not decode");
    return static_cast<s32>(size);
}

u8* SzsDecompressor::TryDecompFromDevice(const ResourceLoadArg& arg, engine::res::Resource* pResource, u32* pOutSize,
                                         u32* pOutAllocSize, bool* pOutAllocated) {
    Heap* pHeap = arg.pLoadDataHeap != nullptr ? arg.pLoadDataHeap : GetCurrentHeap();
    if ((arg.loadDataSizeMultiple & kSizeMultipleMask) != 0) {
        arg.SetStatus(Status_BadSizeMultiple);
        return nullptr;
    }

    FileHandle handle;
    FileDevice* pOpened = arg.pDevice != nullptr ? arg.pDevice->TryOpen(&handle, arg.path, 0, arg.divSize)
                                                 : s_pFileDeviceMgr->TryOpen(&handle, arg.path, 0, arg.divSize);
    if (pOpened == nullptr) {
        arg.SetStatus(Status_OpenFailed);
        return nullptr;
    }

    u8* pLoadWorkspace = pWorkspace;
    if (pLoadWorkspace == nullptr) {
        pLoadWorkspace = new (pHeap, kWorkspaceAlignment, std::nothrow) u8[chunkSize * 2];
        if (pLoadWorkspace == nullptr) {
            arg.SetStatus(Status_NoMemory);
            return nullptr;
        }
    }
    u8* pBuffer = TryDecompIntoWorkspace(arg, pResource, handle, pLoadWorkspace, pHeap, pOutSize, pOutAllocSize,
                                         pOutAllocated);
    if (pWorkspace == nullptr) DeleteArray(pLoadWorkspace);
    return pBuffer;
}

u8* SzsDecompressor::TryDecompIntoWorkspace(const ResourceLoadArg& arg, engine::res::Resource* pResource,
                                            FileHandle& handle, u8* pLoadWorkspace, Heap* pHeap, u32* pOutSize,
                                            u32* pOutAllocSize, bool* pOutAllocated) {
    u32 readSize = 0;
    if (!handle.TryRead(&readSize, pLoadWorkspace, chunkSize)) {
        arg.SetStatus(Status_ReadFailed);
        return nullptr;
    }
    if (readSize < kHeaderSize) {
        arg.SetDecodeStatus(Status_BadHeader);
        return nullptr;
    }
    u32 size = ReadBigEndian32(pLoadWorkspace + 4);
    if (size == 0) {
        arg.SetDecodeStatus(Status_UnknownSize);
        return nullptr;
    }
    const u32 fileAlignment = ReadBigEndian32(pLoadWorkspace + 8);
    if ((fileAlignment & (fileAlignment - 1)) != 0) {
        arg.SetDecodeStatus(Status_BadAlignment);
        return nullptr;
    }
    // at most the argument's buffer size
    if (arg.loadDataBufferSize != 0 && arg.loadDataBufferSize < size) size = arg.loadDataBufferSize;
    const u32 allocSize = RoundUpToMultiple(size, arg.loadDataSizeMultiple);

    u8* pBuffer = arg.pLoadDataBuffer;
    u8* pAllocated = nullptr;
    if (pBuffer == nullptr) {
        const s32 alignment = GetLoadDataAlignment(arg, pResource, fileAlignment);
        pAllocated = new (pHeap, alignment, std::nothrow) u8[allocSize];
        if (pAllocated == nullptr) {
            arg.SetStatus(Status_NoMemory);
            return nullptr;
        }
        pBuffer = pAllocated;
    } else if (arg.loadDataBufferSize < size) {
        arg.SetDecodeStatus(Status_BufferTooSmall);
        return nullptr;
    } else if (fileAlignment != 0 && (reinterpret_cast<uintptr_t>(pBuffer) & static_cast<uintptr_t>(fileAlignment - 1)) != 0) {
        arg.SetDecodeStatus(Status_BadSizeMultiple);
        return nullptr;
    }

    s32 result = 0;
    if (readSize < chunkSize) {
        // the whole file in the first chunk
        result = Decomp(pBuffer, allocSize, pLoadWorkspace);
    } else {
        const u32 fileSize = handle.GetFileSize();
        const u32 loadChunkSize = chunkSize;
        nn::os::WaitLightEvent(&job.idleEvent);
        nn::os::ClearLightEvent(&job.idleEvent);
        job.context.Init(pBuffer);
        job.context.forceDestCount = static_cast<s32>(size);
        job.pInput = pLoadWorkspace;
        job.fileSize = fileSize;
        job.chunkSize = loadChunkSize;
        job.step = 0;
        job.result = 0;

        s32 step = 0;
        bool isFailed = false;
        if (readSize < fileSize) {
            u8* const pSecondHalf = pLoadWorkspace + chunkSize;
            do {
                if (job.result < 0) {
                    isFailed = true;
                    break;
                }
                // the thread decodes this step's chunk while the next is read into the other half
                nn::os::ClearLightEvent(&job.stepEvent);
                job.step = step;
                SendDecompJob(jobSender, &job);
                u32 partSize = 0;
                const u32 left = fileSize - readSize;
                const u32 partWanted = chunkSize < left ? chunkSize : left;
                if (!handle.TryRead(&partSize, (step & 1) == 0 ? pSecondHalf : pLoadWorkspace, partWanted)) {
                    arg.SetStatus(Status_ReadFailed);
                    if (pAllocated != nullptr) DeleteArray(pAllocated);
                    return nullptr;
                }
                ++step;
                readSize += partSize;
                nn::os::WaitLightEvent(&job.stepEvent);
            } while (readSize < fileSize);
            if (!isFailed && job.result < 0) isFailed = true;
        }
        if (!isFailed) {
            // the last chunk
            nn::os::ClearLightEvent(&job.stepEvent);
            job.step = step;
            SendDecompJob(jobSender, &job);
            nn::os::WaitLightEvent(&job.stepEvent);
        }
        result = job.result;
    }

    if (result < 0) {
        arg.SetDecodeStatus(GetDecodeStatus(result));
        if (pAllocated != nullptr) DeleteArray(pAllocated);
        return nullptr;
    }
    if (pOutSize != nullptr) *pOutSize = size;
    if (pOutAllocSize != nullptr) *pOutAllocSize = allocSize;
    if (pOutAllocated != nullptr) *pOutAllocated = pAllocated != nullptr;
    return pBuffer;
}

}  // namespace sead
