// nn::codec's video functions over detail::VideoDecoder and detail::ImagePool, which are found by the address of the game's object
#include <atomic>
#include <memory>
#include <vector>

#include "codec_ImagePool.h"
#include "codec_VideoDecoder.h"
#include "host/host_Log.h"
#include "host/host_Mutex.h"
#include "nn/codec/codec_VideoDecoder.h"
#include "nn/util/util_BitUtil.h"

namespace nn::codec {

namespace {

using detail::ImagePool;
using detail::VideoCodec;

constexpr u32 kPreferenceTag = 0x46455250;   // ("PREF")
constexpr u64 kPageSize = 0x1000;

/// The host's objects by the game's. Few at a time: a movie's decoder and its pools
template <typename T>
class ObjectTable {
public:
    template <typename Object>
    std::shared_ptr<T> Find(const Object* pObject) {
        const host::ScopedReadLock lock(m_Lock);
        for (const Row& row : m_Rows) {
            if (row.object == reinterpret_cast<u64>(pObject)) return row.pHost;
        }
        return nullptr;
    }
    template <typename Object>
    void Set(const Object* pObject, std::shared_ptr<T> pHost) {
        Remove(pObject);
        const host::ScopedWriteLock lock(m_Lock);
        m_Rows.push_back({reinterpret_cast<u64>(pObject), std::move(pHost)});
    }
    template <typename Object>
    void Remove(const Object* pObject) {
        std::shared_ptr<T> pRemoved;   // (destroyed outside the lock)
        const host::ScopedWriteLock lock(m_Lock);
        for (Row& row : m_Rows) {
            if (row.object != reinterpret_cast<u64>(pObject)) continue;
            pRemoved = std::move(row.pHost);
            row = std::move(m_Rows.back());
            m_Rows.pop_back();
            return;
        }
    }

private:
    struct Row {
        u64 object;
        std::shared_ptr<T> pHost;
    };
    host::ReaderWriterLock m_Lock;
    std::vector<Row> m_Rows;
};
constinit ObjectTable<ImagePool> s_Pools;
constinit ObjectTable<detail::VideoDecoder> s_Decoders;

VideoDecoderImagePreference MakePreference(u16 width, u16 height, VideoDecoderOutputFormat format) { return {kPreferenceTag, width, height, format, {}}; }

u32 CreatePool(VideoDecoderImagePoolType* pPool, u8* pMemory, u64 size, const VideoDecoderImagePreference& preference, u32 count) {
    const bool isOurs = preference.tag == kPreferenceTag;
    const int width = isOurs && preference.width != 0 ? preference.width : 1280, height = isOurs && preference.height != 0 ? preference.height : 720;
    const bool isNv12 = isOurs && preference.format == VideoDecoderOutputFormat_Nv12;
    s_Pools.Set(pPool, std::make_shared<ImagePool>(width, height, static_cast<s32>(count) > 0 ? static_cast<s32>(count) : 1, isNv12, pMemory, size));
    return 0;
}

template <typename T>
u32 Create(T* pDecoder, VideoCodec codec, u16 width, u16 height) {
    s_Decoders.Set(pDecoder, std::make_shared<detail::VideoDecoder>(codec, width, height));
    return 0;
}

/// As the SDK's; the decoder here leaves it unused
u32 GetWorkBufferSize(u64* pOutSize, u64* pOutAlignment) {
    if (pOutSize) *pOutSize = 100 << 20;
    if (pOutAlignment) *pOutAlignment = kPageSize;
    return 0;
}

template <typename T>
u32 Register(T* pDecoder, u32 index, VideoDecoderImagePoolType* pPool) {
    if (const auto pOurs = s_Decoders.Find(pDecoder)) pOurs->Register(index, pPool ? s_Pools.Find(pPool) : nullptr);
    return 0;
}

template <typename T>
u32 Flush(T* pDecoder, const char* pWhat) {
    if (const auto pOurs = s_Decoders.Find(pDecoder)) pOurs->Flush(pWhat);
    return 0;
}

template <typename T>
os::SystemEventType* GetReadyEvent(T* pDecoder) {
    const auto pOurs = s_Decoders.Find(pDecoder);
    return pOurs ? pOurs->GetReadyEvent() : nullptr;
}

u64 NextSubmissionId() {
    static constinit std::atomic<u64> s_Count{0};
    return s_Count.fetch_add(1, std::memory_order_relaxed) + 1;
}

template <typename T>
u32 Submit(u64* pOutId, T* pDecoder, const detail::VideoDecoder::Submission& submission) {
    const auto pOurs = s_Decoders.Find(pDecoder);
    if (pOurs && !pOurs->Submit(submission)) return detail::kResultInputFull;
    if (pOutId) *pOutId = NextSubmissionId();   // (a sync that is reached: the data is copied)
    return 0;
}

template <typename T>
u32 Acquire(u32* pOutIndex, gs::NativeSyncHandle* pOutSync, T* pDecoder) {
    if (pOutSync) *pOutSync = {};
    const auto pOurs = s_Decoders.Find(pDecoder);
    gs::NativeSyncHandle sync{};
    const int index = pOurs ? pOurs->Acquire(&sync) : -1;
    if (index < 0) return detail::kResultNoBuffer;
    if (pOutSync) *pOutSync = sync;
    if (pOutIndex) *pOutIndex = static_cast<u32>(index);
    return 0;
}

template <typename T>
u32 Release(T* pDecoder, u32 index) {
    if (const auto pOurs = s_Decoders.Find(pDecoder)) pOurs->Release(index);
    return 0;
}

struct PropertiesOut {
    u16 *pWidth, *pHeight, *pDisplayWidth, *pDisplayHeight;
    s64* pTime;
    bool* pIsLast;
};
template <typename T>
u32 GetProperties(const PropertiesOut& out, T* pDecoder, u32 index) {
    const auto pOurs = s_Decoders.Find(pDecoder);
    const detail::VideoDecoder::BufferState state = pOurs ? pOurs->GetBufferState(index) : detail::VideoDecoder::BufferState{};
    for (u16* pWidth : {out.pWidth, out.pDisplayWidth}) {
        if (pWidth) *pWidth = static_cast<u16>(state.width);
    }
    for (u16* pHeight : {out.pHeight, out.pDisplayHeight}) {
        if (pHeight) *pHeight = static_cast<u16>(state.height);
    }
    if (out.pTime) *out.pTime = state.time;
    if (out.pIsLast) *out.pIsLast = state.isEnd;
    return 0;
}

}  // namespace

s64 GetVideoMemorySize() { return detail::PixelBuffer::GetTotalSize(); }

// ---- image pools ----

VideoDecoderImagePreference MakeDecodeImagePreference(u16 width, u16 height, VideoDecoderOutputFormat format, ImageTilingMode) {
    return MakePreference(width, height, format);
}
VideoDecoderImagePreference MakeDecodeImagePreference(u16 width, u16 height, VideoDecoderOutputFormat format, CodecMode) {
    return MakePreference(width, height, format);
}
u32 CalculateDecoderImagePoolBuffer(u64* pOutSize, u64* pOutAlignment, const VideoDecoderImagePreference& preference, u32 count) {
    const u64 imageSize = preference.tag == kPreferenceTag ? u64{preference.width} * preference.height * 4 : 0x400000;
    if (pOutSize) *pOutSize = util::AlignUp(imageSize * count, kPageSize);
    if (pOutAlignment) *pOutAlignment = kPageSize;
    return 0;
}
u32 InitializeDecoderImagePool(VideoDecoderImagePoolType* pPool, u8* pMemory, u64 size, const VideoDecoderImagePreference& preference, u32 count) {
    return CreatePool(pPool, pMemory, size, preference, count);
}
u32 InitializeDecoderImagePool(VideoDecoderImagePoolType* pPool, u8* pMemory, u64 size, const VideoDecoderImagePreference& preference, u32 count, CodecMode) {
    return CreatePool(pPool, pMemory, size, preference, count);
}
void FinalizeDecoderImagePool(VideoDecoderImagePoolType* pPool) { s_Pools.Remove(pPool); }
u32 ReadDecoderOutputImageRgba(const VideoDecoderImagePoolType* pPool, u32 image, u16 x, u16 y, u16 width, u16 height, u8* pOut, u64 stride, u64) {
    if (const auto pOurs = s_Pools.Find(pPool)) pOurs->ReadRgba(image, {x, y, width, height}, {pOut, stride});
    return 0;
}
u32 ReadDecoderOutputImageNv12(const VideoDecoderImagePoolType* pPool, u32 image, u16 x, u16 y, u16 width, u16 height, u8* pOutLuma, u64 lumaStride, u64,
                               u8* pOutChroma, u64 chromaStride, u64) {
    if (const auto pOurs = s_Pools.Find(pPool)) pOurs->ReadNv12(image, {x, y, width, height}, {pOutLuma, lumaStride}, {pOutChroma, chromaStride});
    return 0;
}

// ---- VP9 ----

u32 InitializeVp9DecoderByTransferMemory(Vp9DecoderType* pDecoder, u8*, u64, u64, u16 width, u16 height, u32, VideoDecoderInputFormat, VideoDecoderOutputFormat, VideoDecoderOutputMode) {
    return Create(pDecoder, VideoCodec::Vp9, width, height);
}
u32 InitializeVp9DecoderByRemoteMemory(Vp9DecoderType* pDecoder, u64, u16 width, u16 height, u32, VideoDecoderInputFormat, VideoDecoderOutputFormat, VideoDecoderOutputMode) {
    return Create(pDecoder, VideoCodec::Vp9, width, height);
}
u32 InitializeVp9Decoder(Vp9DecoderType* pDecoder, u8*, u64, u64, u16 width, u16 height, u32, VideoDecoderInputFormat, VideoDecoderOutputFormat) {
    return Create(pDecoder, VideoCodec::Vp9, width, height);
}
u32 InitializeVp9Decoder(Vp9DecoderType* pDecoder, u64, u16 width, u16 height, u32, VideoDecoderInputFormat, VideoDecoderOutputFormat) { return Create(pDecoder, VideoCodec::Vp9, width, height); }
u32 CalculateVp9DecoderWorkBuffer(u64* pOutSize, u64* pOutAlignment, u64, u16, u16) { return GetWorkBufferSize(pOutSize, pOutAlignment); }
void FinalizeVp9Decoder(Vp9DecoderType* pDecoder) { s_Decoders.Remove(pDecoder); }
u32 RegisterVp9DecoderBuffer(Vp9DecoderType* pDecoder, u32 index, VideoDecoderImagePoolType* pPool, u32) { return Register(pDecoder, index, pPool); }
u32 UnregisterVp9DecoderBuffer(Vp9DecoderType* pDecoder, u32 index) { return Register(pDecoder, index, nullptr); }
u32 StopVp9Decoder(Vp9DecoderType* pDecoder) { return Flush(pDecoder, "Stop"); }
u32 FlushVp9Decoder(Vp9DecoderType* pDecoder) { return Flush(pDecoder, "Flush"); }
os::SystemEventType* GetVp9DecoderSubmissionReadyEvent(Vp9DecoderType* pDecoder) { return GetReadyEvent(pDecoder); }
u32 GetVp9DecoderSubmissionReadyEvent(os::SystemEventType** ppOutEvent, Vp9DecoderType* pDecoder) {
    if (ppOutEvent) *ppOutEvent = GetReadyEvent(pDecoder);
    return 0;
}
u32 SubmitVp9DecoderInputBuffer(u64* pOutId, Vp9DecoderType* pDecoder, const u8* pData, u64 size, s64 time, bool isLast) {
    return Submit(pOutId, pDecoder, {pData, size, time, isLast});
}
u32 SubmitEncryptedVp9DecoderInputBuffer(u64* pOutId, Vp9DecoderType*, const EncryptionProperty*, const u8*, u64, s64, bool) {
    if (pOutId) *pOutId = NextSubmissionId();
    return 0;
}
u32 AcquireVp9DecoderOutputBuffer(u32* pOutIndex, gs::NativeSyncHandle* pOutSync, Vp9DecoderType* pDecoder) { return Acquire(pOutIndex, pOutSync, pDecoder); }
u32 ReleaseVp9DecoderOutputBuffer(Vp9DecoderType* pDecoder, u32 index, gs::NativeSyncHandle) { return Release(pDecoder, index); }
u32 GetVp9DecoderOutputBufferProperties(u16* pOutWidth, u16* pOutHeight, u16* pOutDisplayWidth, u16* pOutDisplayHeight, s64* pOutTime, bool* pOutIsLast,
        Vp9DecoderType* pDecoder, u32 index) {
    return GetProperties({pOutWidth, pOutHeight, pOutDisplayWidth, pOutDisplayHeight, pOutTime, pOutIsLast}, pDecoder, index);
}

// ---- AV1 ----

u32 InitializeAv1DecoderByTransferMemory(Av1DecoderType* pDecoder, u8*, u64, u64, u16 width, u16 height, u32, VideoDecoderInputFormat, VideoDecoderOutputFormat, VideoDecoderOutputMode) {
    return Create(pDecoder, VideoCodec::Av1, width, height);
}
u32 InitializeAv1DecoderByRemoteMemory(Av1DecoderType* pDecoder, u64, u16 width, u16 height, u32, VideoDecoderInputFormat, VideoDecoderOutputFormat, VideoDecoderOutputMode) {
    return Create(pDecoder, VideoCodec::Av1, width, height);
}
u32 InitializeAv1Decoder(Av1DecoderType* pDecoder, u8*, u64, u64, u16 width, u16 height, u32, VideoDecoderInputFormat, VideoDecoderOutputFormat) {
    return Create(pDecoder, VideoCodec::Av1, width, height);
}
u32 InitializeAv1Decoder(Av1DecoderType* pDecoder, u64, u16 width, u16 height, u32, VideoDecoderInputFormat, VideoDecoderOutputFormat) { return Create(pDecoder, VideoCodec::Av1, width, height); }
u32 CalculateAv1DecoderWorkBuffer(u64* pOutSize, u64* pOutAlignment, u64, u16, u16) { return GetWorkBufferSize(pOutSize, pOutAlignment); }
void FinalizeAv1Decoder(Av1DecoderType* pDecoder) { s_Decoders.Remove(pDecoder); }
u32 RegisterAv1DecoderBuffer(Av1DecoderType* pDecoder, u32 index, VideoDecoderImagePoolType* pPool, u32) { return Register(pDecoder, index, pPool); }
u32 StopAv1Decoder(Av1DecoderType* pDecoder) { return Flush(pDecoder, "Stop"); }
u32 FlushAv1Decoder(Av1DecoderType* pDecoder) { return Flush(pDecoder, "Flush"); }
os::SystemEventType* GetAv1DecoderSubmissionReadyEvent(Av1DecoderType* pDecoder) { return GetReadyEvent(pDecoder); }
u32 GetAv1DecoderSubmissionReadyEvent(os::SystemEventType** ppOutEvent, Av1DecoderType* pDecoder) {
    if (ppOutEvent) *ppOutEvent = GetReadyEvent(pDecoder);
    return 0;
}
u32 SubmitAv1DecoderInputBuffer(u64* pOutId, Av1DecoderType* pDecoder, const u8* pData, u64 size, s64 time, bool isLast) {
    return Submit(pOutId, pDecoder, {pData, size, time, isLast});
}
u32 AcquireAv1DecoderOutputBuffer(u32* pOutIndex, gs::NativeSyncHandle* pOutSync, Av1DecoderType* pDecoder) { return Acquire(pOutIndex, pOutSync, pDecoder); }
u32 ReleaseAv1DecoderOutputBuffer(Av1DecoderType* pDecoder, u32 index, gs::NativeSyncHandle) { return Release(pDecoder, index); }
u32 GetAv1DecoderOutputBufferProperties(u16* pOutWidth, u16* pOutHeight, u16* pOutDisplayWidth, u16* pOutDisplayHeight, s64* pOutTime, bool* pOutIsLast,
        Av1DecoderType* pDecoder, u32 index) {
    return GetProperties({pOutWidth, pOutHeight, pOutDisplayWidth, pOutDisplayHeight, pOutTime, pOutIsLast}, pDecoder, index);
}

}  // namespace nn::codec
