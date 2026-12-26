// zstd for the engine: a whole file at once, the decoding thread's step through a larger one, and the dictionaries, all
// with the build's own library (third_party/zstd)
#define ZSTD_STATIC_LINKING_ONLY   // (contexts in memory of the caller's, decoding without the library's stream buffers)
#include <zstd.h>
#include <zstd_errors.h>

#include <algorithm>
#include <cstring>

#include "nn/os/os_LightEvent.h"
#include "sead/sead_Decompressor.h"

namespace sead {

namespace {

constexpr s32 kDecodeFailed = -1;
constexpr s32 kDecodeOutputTooSmall = -2;
constexpr s32 kDecodeAlreadyDone = -3;

const ZSTD_DDict* AsLibrary(const ZstdDictionary* pDictionary) { return reinterpret_cast<const ZSTD_DDict*>(pDictionary); }

}  // namespace

s32 GetZstdContentSize(const u8* pSource, usize size) {
    const unsigned long long contentSize = ZSTD_getFrameContentSize(pSource, size);
    const bool isKnown = contentSize != ZSTD_CONTENTSIZE_ERROR && contentSize != ZSTD_CONTENTSIZE_UNKNOWN;
    return isKnown ? static_cast<s32>(contentSize) : -1;
}

usize DecompressZstdFrames(u8* pWorkspace, u8* pDestination, usize capacity, const u8* pSource, usize size, const u8* pDict,
                           usize dictSize, const ZstdDictionary* pDDict) {
    ZSTD_DCtx* pDCtx = ZSTD_initStaticDCtx(pWorkspace, kZstdDCtxSize);
    if (pDDict != nullptr) {
        return ZSTD_decompress_usingDDict(pDCtx, pDestination, capacity, pSource, size, AsLibrary(pDDict));
    }
    return ZSTD_decompress_usingDict(pDCtx, pDestination, capacity, pSource, size, pDict, dictSize);
}

void ZstdDecompJob::Step() {
    if (result < 0) return;
    const s32 left = Decode((step & 1) != 0 ? pInput + chunkSize : pInput, static_cast<s32>(inputSize));
    ++step;
    if (left < 0) result = left;
    if (left <= 0) nn::os::SignalLightEvent(&idleEvent);
    nn::os::SignalLightEvent(&stepEvent);
}

s32 ZstdDecompJob::Decode(const u8* pChunk, s32 size) {
    if (state == State_Failed) return kDecodeFailed;
    if (state == State_Done) return kDecodeAlreadyDone;
    const auto fail = [this](s32 failure) {
        state = State_Failed;
        return failure;
    };

    if (state == State_Start) {
        const u64 contentSize = ZSTD_getFrameContentSize(pChunk, static_cast<usize>(size));
        if (contentSize == ZSTD_CONTENTSIZE_ERROR || contentSize == ZSTD_CONTENTSIZE_UNKNOWN) return fail(kDecodeFailed);
        contentLeft = static_cast<u32>(contentSize);
        pDCtx = ZSTD_initStaticDCtx(pWorkspace, kZstdDCtxSize);
        if (ZSTD_isError(ZSTD_decompressBegin_usingDDict(static_cast<ZSTD_DCtx*>(pDCtx), AsLibrary(pDDict)))) {
            return fail(kDecodeFailed);
        }
        state = State_Decoding;
    }

    // zstd takes its next piece (a header, a block) whole: one that the chunk's end cuts waits in the stream buffer
    auto* pContext = static_cast<ZSTD_DCtx*>(pDCtx);
    while (size > 0) {
        const u32 wanted = static_cast<u32>(ZSTD_nextSrcSizeToDecompress(pContext));
        if (wanted == 0) return fail(kDecodeAlreadyDone);   // (bytes behind the frame)
        const u8* pPiece = pChunk;
        u32 taken = wanted;
        if (streamBufferUsed != 0 || static_cast<u32>(size) < wanted) {
            if (wanted > streamBufferSize) return fail(kDecodeFailed);
            taken = std::min(wanted - streamBufferUsed, static_cast<u32>(size));
            std::memcpy(pStreamBuffer + streamBufferUsed, pChunk, taken);
            streamBufferUsed += taken;
            if (streamBufferUsed < wanted) break;
            streamBufferUsed = 0;
            pPiece = pStreamBuffer;
        }
        const usize decoded = ZSTD_decompressContinue(pContext, pOutput, static_cast<usize>(outputRoom), pPiece, wanted);
        if (ZSTD_isError(decoded)) {
            return fail(ZSTD_getErrorCode(decoded) == ZSTD_error_dstSize_tooSmall ? kDecodeOutputTooSmall : kDecodeFailed);
        }
        pChunk += taken;
        size -= static_cast<s32>(taken);
        pOutput += decoded;
        outputRoom -= static_cast<s32>(decoded);
        contentLeft -= static_cast<u32>(decoded);
    }
    if (ZSTD_nextSrcSizeToDecompress(pContext) == 0) state = State_Done;
    return static_cast<s32>(contentLeft);
}

// DEVIATION(zstd-dictionary-memory)
ZstdDictionary* CreateZstdDictionary(const u8* pContent, usize size, s32 loadMethod, s32 contentType, const ZstdAllocator& /*allocator*/) {
    return reinterpret_cast<ZstdDictionary*>(ZSTD_createDDict_advanced(pContent, size, static_cast<ZSTD_dictLoadMethod_e>(loadMethod),
                                                                       static_cast<ZSTD_dictContentType_e>(contentType), ZSTD_defaultCMem));
}

usize FreeZstdDictionary(ZstdDictionary* pDictionary) {
    return ZSTD_freeDDict(reinterpret_cast<ZSTD_DDict*>(pDictionary));
}

void ZstdDecompressor::AddDictionary(const ZstdDictionary* pDictionary) {
    const u32 id = ZSTD_getDictID_fromDDict(AsLibrary(pDictionary));
    InsertZstdDictionary(dictionaries, id, pDictionary);
}

}  // namespace sead
