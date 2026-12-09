#pragma once

#include <cstddef>

#include "nn/os/os_LightEvent.h"
#include "nn/types.h"
#include "sead/sead_SafeString.h"

// The zstd decompressor the resource manager loads ".zs" files with (its loading threads, "ARes Loading"): the file
// read a chunk at a time into its workspace and decoded with zstd, a file of one chunk at once, a larger one by its
// decoding thread ("ParallelDecompThread") while the next chunk is read. zstd itself is the game's (nn_zstd.c's host
// decoder at its two entry points).

namespace engine::res {
struct Resource;
}  // namespace engine::res

namespace sead {

class FileDevice;
struct FileHandle;
class Heap;

/// sead::ResourceMgr::LoadArg: what the decompressors read of a load's request
struct ResourceLoadArg {
    static constexpr u8 Flag_Quiet = 1u << 0;   // the decoding's own failures (statuses 1 to 5) are not reported

    SafeString path;               // +0x00
    u8 unk08[8];
    Heap* pLoadDataHeap;           // +0x10: null: the thread's current heap
    s32 instanceAlignment;         // +0x18
    s32 loadDataAlignment;         // +0x1c: 0: the resource's; negative: from the heap's end
    u8* pLoadDataBuffer;           // +0x20: null: allocated
    u32 loadDataBufferSize;        // +0x28: 0: any size
    u32 loadDataSizeMultiple;      // +0x2c: the buffer's size is a multiple of it (itself one of 32); 0: of 32
    u8 unk30[8];
    FileDevice* pDevice;           // +0x38: null: the file device manager's for the path
    u32 divSize;                   // +0x40: the largest read at once (0: no limit)
    u8 unk44;
    u8 flags;                      // +0x45
    u8 unk46[0x50 - 0x46];
    s32* pStatus;                  // +0x50: null: not reported
};
static_assert(offsetof(ResourceLoadArg, pLoadDataHeap) == 0x10);
static_assert(offsetof(ResourceLoadArg, pLoadDataBuffer) == 0x20);
static_assert(offsetof(ResourceLoadArg, pDevice) == 0x38);
static_assert(offsetof(ResourceLoadArg, flags) == 0x45);
static_assert(offsetof(ResourceLoadArg, pStatus) == 0x50);

/// zstd's frame header (ZSTD_frameHeader, zstd 1.4)
struct ZstdFrameHeader {
    static constexpr s32 FrameType_Skippable = 1;

    u64 frameContentSize;   // +0x00: -1 unknown
    u64 windowSize;
    u32 blockSizeMax;
    s32 frameType;          // +0x14
    u32 headerSize;
    u32 dictID;             // +0x1c: 0: none
    u32 checksumFlag;
    u8 unk24[4];
};
static_assert(offsetof(ZstdFrameHeader, frameType) == 0x14);
static_assert(offsetof(ZstdFrameHeader, dictID) == 0x1c);
static_assert(sizeof(ZstdFrameHeader) == 0x28);

/// The decompressor's job for its decoding thread: one frame decoded chunk by chunk into the buffer
struct ZstdDecompJob {
    static constexpr u8 State_Start = 1;
    static constexpr u8 State_Decoding = 2;   // (when the file has ended: it ended inside the frame)
    static constexpr u8 State_Done = 4;

    u8 unk00[0x10];
    u8 state;                          // +0x10: the decoder's (also 3: failed)
    u8 unk11[7];
    u8* pOutput;                       // +0x18: where the decoded bytes go next
    s32 outputRoom;                    // +0x20
    u32 unk24;
    u8* pWorkspace;                    // +0x28: the decompressor's (zstd's context)
    u8* pStreamBuffer;                 // +0x30: after the context
    u64 streamBufferSize;              // +0x38
    void* pDCtx;                       // +0x40: made by the decoder
    u8 unk48[0x68 - 0x48];
    nn::os::LightEventType idleEvent;  // +0x68: signalled while the job is free
    u8 unk74[0x98 - 0x74];
    nn::os::LightEventType stepEvent;  // +0x98: signalled when a chunk is decoded
    u8 unka4[4];
    const u8* pInput;                  // +0xa8
    u32 chunkSize;                     // +0xb0
    u32 unkb4;
    u32 inputSize;                     // +0xb8: the chunk to decode
    s32 result;                        // +0xbc: negative: failed (-1 failed, -2 the output too small, -3 already done)
    const void* pDDict;                // +0xc0: the frame's dictionary
};
static_assert(offsetof(ZstdDecompJob, state) == 0x10);
static_assert(offsetof(ZstdDecompJob, pDCtx) == 0x40);
static_assert(offsetof(ZstdDecompJob, idleEvent) == 0x68);
static_assert(offsetof(ZstdDecompJob, stepEvent) == 0x98);
static_assert(offsetof(ZstdDecompJob, pInput) == 0xa8);
static_assert(offsetof(ZstdDecompJob, pDDict) == 0xc0);
static_assert(sizeof(ZstdDecompJob) == 0xc8);

/// The zstd decompressor (0x690 bytes)
struct ZstdDecompressor {
    static constexpr s32 Status_DecodeFailed = 1;
    static constexpr s32 Status_BufferTooSmall = 2;
    static constexpr s32 Status_FrameUnfinished = 3;
    static constexpr s32 Status_BadHeader = 4;
    static constexpr s32 Status_UnknownSize = 5;
    static constexpr s32 Status_BadSizeMultiple = 7;
    static constexpr s32 Status_OpenFailed = 8;
    static constexpr s32 Status_ReadFailed = 9;
    static constexpr s32 Status_NoMemory = 10;
    static constexpr s32 Status_DecodeError = 11;

    /// Decompressor::tryDecompFromDevice: the file read and decoded into the argument's buffer, else one allocated
    /// (with the resource's alignment); null when it fails, the status in the argument's (fs_ares_load_zstd)
    u8* TryDecompFromDevice(const ResourceLoadArg& arg, engine::res::Resource* pResource, u32* pOutSize, u32* pOutAllocSize,
                            bool* pOutAllocated);

    u8 unk000[0x70];
    u8 dictionaries[0x590 - 0x70];   // +0x70: the dictionaries by their ID (a tree)
    u32 chunkSize;                   // +0x590
    u8 unk594[4];
    u8* pWorkspace;                  // +0x598: null: one for each load
    ZstdDecompJob job;               // +0x5a0
    u8 jobSender[0x20];            // +0x668: gives the job to the decoding thread (its virtual 0)
    void* pThread;                   // +0x688

private:
    u8* TryDecompIntoWorkspace(const ResourceLoadArg& arg, engine::res::Resource* pResource, FileHandle& handle,
                               u8* pWorkspace, u32 workspaceSize, Heap* pHeap, u32* pOutSize, u32* pOutAllocSize,
                               bool* pOutAllocated);
};
static_assert(offsetof(ZstdDecompressor, chunkSize) == 0x590);
static_assert(offsetof(ZstdDecompressor, job) == 0x5a0);
static_assert(offsetof(ZstdDecompressor, jobSender) == 0x668);
static_assert(sizeof(ZstdDecompressor) == 0x690);

// ---- engine calls (zstd and the decoding thread are the game's) ----

/// ZSTD_getFrameHeader_advanced: 0, else the bytes it needs or an error code
usize GetZstdFrameHeader(ZstdFrameHeader* pHeader, const void* pSource, usize size, s32 format);
/// The decompressor's dictionary of the ID (zstd_ddict_lookup; the ID must be there)
const void* FindZstdDictionary(ZstdDecompressor* pDecompressor, u32 dictID);
/// ZSTD_decompressMultiFrame: the decoded size or an error code
usize DecompressZstdFrames(void* pDCtx, void* pDestination, usize capacity, const void* pSource, usize size,
                           const void* pDict, usize dictSize, const void* pDDict);
/// ZSTD_getErrorCode
s32 GetZstdErrorCode(usize result);
/// The job given to the decoding thread (the delegate's virtual 0)
void SendDecompJob(void* pSender, ZstdDecompJob* pJob);

}  // namespace sead
