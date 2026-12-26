#pragma once

#include "engine/engine_Boundary.h"
#include <cstddef>

#include "nn/os/os_LightEvent.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_SafeString.h"

// The decompressors the resource manager loads files with (its loading threads, "ARes Loading"): the file read a chunk
// at a time into a workspace and decoded, a file of one chunk at once, a larger one by the decompressor's decoding thread
// ("ParallelDecompThread") while the next chunk is read. The zstd one loads ".zs" files (decoded by the
// build's zstd library, sead_Zstd.cpp); the SZS one Yaz0 files (its thread's stream decoder is the game's).

namespace engine::res {
struct Resource;
}  // namespace engine::res

namespace sead {

class FileDevice;
struct FileHandle;
class Heap;

/// What gives a decompressor's job to its decoding thread: the engine's delegate over the thread (+0x08), whose send it
/// calls (the thread's virtual +0x10, the job the message, not blocking). Its virtual function is the game's
struct GUEST_CLASS(vt_decomp_job_sender) DecompJobSender {
    const void* pVirtuals;
    void* pThread;      // +0x08
    u8 reserved10[0x10];

    /// The job given to the decoding thread
    GUEST_VIRTUAL(0x0) void Send(void* pJob);
};
static_assert(sizeof(DecompJobSender) == 0x20);

/// ResourceLoadArg::flags
enum class ResourceLoadArgFlag : u8 {
    None = 0,
    Quiet = 1u << 0,   // the decoding's own failures (statuses 1 to 5) are not reported
};
NN_UTIL_ENUM_FLAGS(ResourceLoadArgFlag)

/// sead::ResourceMgr::LoadArg: what the decompressors read of a load's request
struct ResourceLoadArg {
    SafeString path;               // +0x00
    u8 reserved08[8];
    Heap* pLoadDataHeap;           // +0x10: null: the thread's current heap
    s32 instanceAlignment;         // +0x18
    s32 loadDataAlignment;         // +0x1c: 0: the resource's; negative: from the heap's end
    u8* pLoadDataBuffer;           // +0x20: null: allocated
    u32 loadDataBufferSize;        // +0x28: 0: any size
    u32 loadDataSizeMultiple;      // +0x2c: the buffer's size is a multiple of it (itself one of 32); 0: of 32
    u8 reserved30[8];
    FileDevice* pDevice;           // +0x38: null: the file device manager's for the path
    u32 divSize;                   // +0x40: the largest read at once (0: no limit)
    u8 reserved44;
    ResourceLoadArgFlag flags;                      // +0x45
    u8 reserved46[0x50 - 0x46];
    s32* pStatus;                  // +0x50: null: not reported

    /// The status, unless there is no place for it
    void SetStatus(s32 status) const {
        if (pStatus != nullptr) *pStatus = status;
    }
    /// The status of a failure the argument may keep quiet
    void SetDecodeStatus(s32 status) const {
        if (!NN_UTIL_HAS_ANY(flags, ResourceLoadArgFlag::Quiet)) SetStatus(status);
    }
};
static_assert(NN_OFFSETOF(ResourceLoadArg, pLoadDataHeap) == 0x10);
static_assert(NN_OFFSETOF(ResourceLoadArg, pLoadDataBuffer) == 0x20);
static_assert(NN_OFFSETOF(ResourceLoadArg, pDevice) == 0x38);
static_assert(NN_OFFSETOF(ResourceLoadArg, flags) == 0x45);
static_assert(NN_OFFSETOF(ResourceLoadArg, pStatus) == 0x50);

/// A load's statuses (in the argument's pStatus)
struct DecompressorStatus {
    static constexpr s32 Status_DecodeFailed = 1;
    static constexpr s32 Status_BufferTooSmall = 2;
    static constexpr s32 Status_FrameUnfinished = 3;
    static constexpr s32 Status_BadHeader = 4;
    static constexpr s32 Status_UnknownSize = 5;
    static constexpr s32 Status_BadAlignment = 6;   // the file asks an alignment that is not a power of 2
    static constexpr s32 Status_BadSizeMultiple = 7;
    static constexpr s32 Status_OpenFailed = 8;
    static constexpr s32 Status_ReadFailed = 9;
    static constexpr s32 Status_NoMemory = 10;
    static constexpr s32 Status_DecodeError = 11;
};

/// The load status of a decoding's result: 0 at or above 0; -1, -2 and -3: 1, 2 and 3; else 11 (each loader has its
/// own copy: f_834ab2b0, f_836de140)
s32 GetDecodeStatus(s32 result);
/// The size rounded up to the multiple, 32 without one (an unsigned 32-bit product; past it the largest multiple that
/// fits)
u32 GetLoadAllocSize(u32 size, u32 multiple);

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
    u8 reserved24[4];
};
static_assert(NN_OFFSETOF(ZstdFrameHeader, frameType) == 0x14);
static_assert(NN_OFFSETOF(ZstdFrameHeader, dictID) == 0x1c);
static_assert(sizeof(ZstdFrameHeader) == 0x28);

/// The memory of a zstd context, which starts each workspace
constexpr u32 kZstdDCtxSize = 0x271f8;

/// A dictionary made ready for the decoder: the library's ZSTD_DDict, which the game only passes on
struct ZstdDictionary;
/// ZSTD_customMem: the functions that a dictionary's memory comes from and goes to
struct ZstdAllocator;

/// The decompressor's job for its decoding thread: one frame decoded chunk by chunk into the buffer
struct ZstdDecompJob {
    /// The thread's step: the next chunk decoded, the events signalled
    GUEST_REPLACE() void Step();

    enum State : u8 {
        State_Start = 1,
        State_Decoding = 2,   // (when the file has ended: it ended inside the frame)
        State_Failed = 3,
        State_Done = 4,
    };

    u8 reserved00[0x10];
    State state;                       // +0x10
    u8 reserved11[7];
    u8* pOutput;                       // +0x18: where the decoded bytes go next
    s32 outputRoom;                    // +0x20
    u32 contentLeft;                   // +0x24: of the frame, still to decode
    u8* pWorkspace;                    // +0x28: the decompressor's (zstd's context)
    u8* pStreamBuffer;                 // +0x30: after the context
    u32 streamBufferSize;              // +0x38
    u32 streamBufferUsed;              // +0x3c: the bytes of a piece of the frame that the last chunk's end cut
    void* pDCtx;                       // +0x40: zstd's context, in the workspace
    u8 reserved48[0x68 - 0x48];
    nn::os::LightEventType idleEvent;  // +0x68: signalled while the job is free
    u8 reserved74[0x98 - 0x74];
    nn::os::LightEventType stepEvent;  // +0x98: signalled when a chunk is decoded
    u8 reserveda4[4];
    const u8* pInput;                  // +0xa8
    u32 chunkSize;                     // +0xb0
    u32 step;                          // +0xb4: odd: the chunk is in the second half of the input
    u32 inputSize;                     // +0xb8: the chunk to decode
    s32 result;                        // +0xbc: negative: failed (-1 failed, -2 the output too small, -3 already done)
    const ZstdDictionary* pDDict;      // +0xc0: the frame's dictionary

private:
    /// The chunk decoded: the content still to come, or a negative result
    s32 Decode(const u8* pChunk, s32 size);
};
static_assert(NN_OFFSETOF(ZstdDecompJob, state) == 0x10);
static_assert(NN_OFFSETOF(ZstdDecompJob, pDCtx) == 0x40);
static_assert(NN_OFFSETOF(ZstdDecompJob, idleEvent) == 0x68);
static_assert(NN_OFFSETOF(ZstdDecompJob, stepEvent) == 0x98);
static_assert(NN_OFFSETOF(ZstdDecompJob, pInput) == 0xa8);
static_assert(NN_OFFSETOF(ZstdDecompJob, pDDict) == 0xc0);
static_assert(sizeof(ZstdDecompJob) == 0xc8);

/// The zstd decompressor (0x690 bytes; the first 0x70 sead::Decompressor's: its disposer and name)
struct ZstdDecompressor : DecompressorStatus {
    /// Decompressor::tryDecompFromDevice: the file read and decoded into the argument's buffer, else one allocated
    /// (with the resource's alignment); null when it fails, the status in the argument's
    GUEST_REPLACE() u8* TryDecompFromDevice(const ResourceLoadArg& arg, engine::res::Resource* pResource, u32* pOutSize, u32* pOutAllocSize,
                            bool* pOutAllocated);
    /// The dictionary known by its ID from now on
    GUEST_REPLACE() void AddDictionary(const ZstdDictionary* pDictionary);

    u8 reserved000[0x70];
    u8 dictionaries[0x590 - 0x70];   // +0x70: the dictionaries by their ID (a tree)
    u32 chunkSize;                   // +0x590
    u8 reserved594[4];
    u8* pWorkspace;                  // +0x598: null: one for each load
    ZstdDecompJob job;               // +0x5a0
    DecompJobSender jobSender;       // +0x668: gives the job to the decoding thread
    void* pThread;                   // +0x688

private:
    u8* TryDecompIntoWorkspace(const ResourceLoadArg& arg, engine::res::Resource* pResource, FileHandle& handle,
                               u8* pWorkspace, u32 workspaceSize, Heap* pHeap, u32* pOutSize, u32* pOutAllocSize,
                               bool* pOutAllocated);
};
static_assert(NN_OFFSETOF(ZstdDecompressor, chunkSize) == 0x590);
static_assert(NN_OFFSETOF(ZstdDecompressor, job) == 0x5a0);
static_assert(NN_OFFSETOF(ZstdDecompressor, jobSender) == 0x668);
static_assert(sizeof(ZstdDecompressor) == 0x690);

/// sead::SZSDecompressor::DecompContext: the stream decoder's state over the output
struct SzsDecompContext {
    /// SZSDecompressor::initDecompContext: at the output's start, the header still to read
    void Init(u8* pOutput);

    u8* pDestination;    // +0x00
    s32 destCount;       // +0x08
    s32 forceDestCount;  // +0x0c: the most it writes (the load's size)
    u8 flagMask;         // +0x10
    u8 flags;            // +0x11
    u8 packHigh;         // +0x12
    u8 reserved13;
    u32 unk14;
    u16 unk18;
    u8 headerSize;       // +0x1a: the header's bytes still to skip
    u8 reserved1b[5];
};
static_assert(NN_OFFSETOF(SzsDecompContext, forceDestCount) == 0xc);
static_assert(NN_OFFSETOF(SzsDecompContext, headerSize) == 0x1a);
static_assert(sizeof(SzsDecompContext) == 0x20);

/// The SZS decompressor's job for its decoding thread: the chunk of the step decoded with the context
struct SzsDecompJob {
    u8 reserved00[0x10];
    SzsDecompContext context;          // +0x10
    u8 reserved30[0x50 - 0x30];
    nn::os::LightEventType idleEvent;  // +0x50: signalled while the job is free
    u8 reserved5c[0x80 - 0x5c];
    nn::os::LightEventType stepEvent;  // +0x80: signalled when a step is decoded
    u8 reserved8c[4];
    u8* pInput;                        // +0x90: two chunks: even steps' first, odd steps' second
    u32 fileSize;                      // +0x98
    u32 chunkSize;                     // +0x9c
    s32 step;                          // +0xa0
    s32 result;                        // +0xa4: negative: failed
};
static_assert(NN_OFFSETOF(SzsDecompJob, idleEvent) == 0x50);
static_assert(NN_OFFSETOF(SzsDecompJob, stepEvent) == 0x80);
static_assert(NN_OFFSETOF(SzsDecompJob, pInput) == 0x90);
static_assert(NN_OFFSETOF(SzsDecompJob, result) == 0xa4);
static_assert(sizeof(SzsDecompJob) == 0xa8);

/// sead::SZSDecompressor (the first 0x70 bytes sead::Decompressor's)
struct SzsDecompressor : DecompressorStatus {
    /// Decompressor::tryDecompFromDevice: the Yaz0 file read and decoded into the argument's buffer, else one allocated
    /// (with the file's alignment, the argument's or the resource's); null when it fails, the status in the
    /// argument's (f_836de2b0)
    GUEST_REPLACE() u8* TryDecompFromDevice(const ResourceLoadArg& arg, engine::res::Resource* pResource, u32* pOutSize, u32* pOutAllocSize,
                            bool* pOutAllocated);
    /// SZSDecompressor::decomp: the whole file decoded; its size, -1 not Yaz0, -2 the output too small
    /// (f_836de0b0)
    static s32 Decomp(u8* pOutput, u32 outputSize, const u8* pSource);
    /// The Yaz0 decoding: what is left of the header's size, 0 when it ended on it, negative past it (f_815044e0)
    static s32 Decode(u8* pOutput, const u8* pSource);

    u8 reserved00[0x70];
    u32 chunkSize;         // +0x70: the workspace holds two
    u8 reserved74[4];
    u8* pWorkspace;        // +0x78: null: one for each load
    SzsDecompJob job;      // +0x80
    DecompJobSender jobSender;   // +0x128: gives the job to the decoding thread

private:
    u8* TryDecompIntoWorkspace(const ResourceLoadArg& arg, engine::res::Resource* pResource, FileHandle& handle,
                               u8* pLoadWorkspace, Heap* pHeap, u32* pOutSize, u32* pOutAllocSize, bool* pOutAllocated);
};
static_assert(NN_OFFSETOF(SzsDecompressor, chunkSize) == 0x70);
static_assert(NN_OFFSETOF(SzsDecompressor, job) == 0x80);
static_assert(NN_OFFSETOF(SzsDecompressor, jobSender) == 0x128);

// ---- zstd (its headers' reader and the decoding threads are the game's) ----

/// ZSTD_getFrameHeader_advanced: 0, else the bytes it needs or an error code
GUEST_CALL() usize GetZstdFrameHeader(ZstdFrameHeader* pHeader, const void* pSource, usize size, s32 format);
/// The decompressor's dictionary of the ID (sead::FindZstdDictionary; the ID must be there)
GUEST_CALL() const ZstdDictionary* FindZstdDictionary(ZstdDecompressor* pDecompressor, u32 dictID);
/// The size of the frame's content, -1 without one
s32 GetZstdContentSize(const u8* pSource, usize size);
/// A whole file decoded with a context in the workspace (kZstdDCtxSize bytes, 8-byte aligned): the decoded size or
/// zstd's error code
GUEST_REPLACE() usize DecompressZstdFrames(u8* pWorkspace, u8* pDestination, usize capacity, const u8* pSource, usize size,
                                           const u8* pDict, usize dictSize, const ZstdDictionary* pDDict);
/// A dictionary of the content (ZSTD_createDDict_advanced; loadMethod 1: the content is kept by reference), null when it
/// fails. DEVIATION(zstd-dictionary-memory): not from the allocator
GUEST_REPLACE() ZstdDictionary* CreateZstdDictionary(const u8* pContent, usize size, s32 loadMethod, s32 contentType,
                                                     const ZstdAllocator& allocator);
GUEST_REPLACE() usize FreeZstdDictionary(ZstdDictionary* pDictionary);
/// The dictionary put in the tree (its node: the ID +0x18, the dictionary +0x20), in place of an earlier one of the ID
GUEST_CALL() void InsertZstdDictionary(u8* pTree, const u32& id, const ZstdDictionary* const& pDictionary);
/// ZSTD_getErrorCode
GUEST_CALL() s32 GetZstdErrorCode(usize result);

}  // namespace sead
