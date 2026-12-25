#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gs/gs_NativeSync.h"
#include "nn/os/os_Event.h"
#include "nn/types.h"

/// The hardware video decoders and their image pools, on FFmpeg (VP9) and dav1d (AV1): detail::VideoDecoder, detail::ImagePool.
/// The functions of sdk(20, 20) are SDK 20's forms. A result of 0 is success
namespace nn::codec {

enum VideoDecoderOutputFormat : s32 { VideoDecoderOutputFormat_Nv12 = 0 };
enum VideoDecoderInputFormat : s32 {};
enum VideoDecoderOutputMode : s32 {};
enum ImageTilingMode : s32 {};
enum CodecMode : s32 {};
struct EncryptionProperty;

namespace video {

GUEST_ANSWER_SDK(0, "there is no video service to start") u32 Initialize();
GUEST_ANSWER_SDK(0, "nor to stop") u32 Finalize();

}  // namespace video

// ---- image pools ----

/// What a pool's images are: the host's in the SDK's object
struct VideoDecoderImagePreference {
    u32 tag;   ///< that MakeDecodeImagePreference made it
    u16 width, height;
    VideoDecoderOutputFormat format;
    u8 reserved[0x34];
};
static_assert(sizeof(VideoDecoderImagePreference) == 0x40);
struct VideoDecoderImagePoolType;

GUEST_REPLACE_SDK(sdk(21))
VideoDecoderImagePreference MakeDecodeImagePreference(u16 width, u16 height, VideoDecoderOutputFormat format, ImageTilingMode tilingMode);
GUEST_REPLACE_SDK(sdk(20, 20))
VideoDecoderImagePreference MakeDecodeImagePreference(u16 width, u16 height, VideoDecoderOutputFormat format, CodecMode codecMode);
GUEST_REPLACE_SDK()
u32 CalculateDecoderImagePoolBuffer(u64* pOutSize, u64* pOutAlignment, const VideoDecoderImagePreference& preference, u32 count);
GUEST_REPLACE_SDK(_ZN2nn5codec26InitializeDecoderImagePoolEPNS0_25VideoDecoderImagePoolTypeEPvmRKNS0_27VideoDecoderImagePreferenceEj, sdk(21))
u32 InitializeDecoderImagePool(VideoDecoderImagePoolType* pPool, u8* pMemory, u64 size, const VideoDecoderImagePreference& preference, u32 count);
GUEST_REPLACE_SDK(_ZN2nn5codec26InitializeDecoderImagePoolEPNS0_25VideoDecoderImagePoolTypeEPvmRKNS0_27VideoDecoderImagePreferenceEjNS0_9CodecModeE, sdk(20, 20))
u32 InitializeDecoderImagePool(VideoDecoderImagePoolType* pPool, u8* pMemory, u64 size, const VideoDecoderImagePreference& preference, u32 count,
                               CodecMode codecMode);
GUEST_REPLACE_SDK() void FinalizeDecoderImagePool(VideoDecoderImagePoolType* pPool);
/// A stride of 0: the rows follow each other
GUEST_REPLACE_SDK(_ZN2nn5codec26ReadDecoderOutputImageRgbaEPKNS0_25VideoDecoderImagePoolTypeEjttttPvmm)
u32 ReadDecoderOutputImageRgba(const VideoDecoderImagePoolType* pPool, u32 image, u16 x, u16 y, u16 width, u16 height, u8* pOut, u64 stride, u64 size);
GUEST_REPLACE_SDK(_ZN2nn5codec26ReadDecoderOutputImageNv12EPKNS0_25VideoDecoderImagePoolTypeEjttttPvmmS4_mm)
u32 ReadDecoderOutputImageNv12(const VideoDecoderImagePoolType* pPool, u32 image, u16 x, u16 y, u16 width, u16 height, u8* pOutLuma, u64 lumaStride,
                               u64 lumaSize, u8* pOutChroma, u64 chromaStride, u64 chromaSize);

// ---- VP9 ----

struct Vp9DecoderType;

/// The game's memory (transfer memory, or none: remote memory) is not used
GUEST_REPLACE_SDK(_ZN2nn5codec36InitializeVp9DecoderByTransferMemoryEPNS0_14Vp9DecoderTypeEPvmmttjNS0_23VideoDecoderInputFormatENS0_24VideoDecoderOutputFormatENS0_22VideoDecoderOutputModeE, sdk(21))
u32 InitializeVp9DecoderByTransferMemory(Vp9DecoderType* pDecoder, u8* pMemory, u64 size, u64 remoteSize, u16 width, u16 height, u32 bufferCount, VideoDecoderInputFormat inputFormat,
        VideoDecoderOutputFormat outputFormat, VideoDecoderOutputMode outputMode);
GUEST_REPLACE_SDK(sdk(21))
u32 InitializeVp9DecoderByRemoteMemory(Vp9DecoderType* pDecoder, u64 remoteSize, u16 width, u16 height, u32 bufferCount, VideoDecoderInputFormat inputFormat,
        VideoDecoderOutputFormat outputFormat, VideoDecoderOutputMode outputMode);
GUEST_REPLACE_SDK(_ZN2nn5codec20InitializeVp9DecoderEPNS0_14Vp9DecoderTypeEPvmmttjNS0_23VideoDecoderInputFormatENS0_24VideoDecoderOutputFormatE, sdk(20, 20))
u32 InitializeVp9Decoder(Vp9DecoderType* pDecoder, u8* pMemory, u64 size, u64 remoteSize, u16 width, u16 height, u32 bufferCount, VideoDecoderInputFormat inputFormat,
        VideoDecoderOutputFormat outputFormat);
GUEST_REPLACE_SDK(sdk(20, 20))
u32 InitializeVp9Decoder(Vp9DecoderType* pDecoder, u64 remoteSize, u16 width, u16 height, u32 bufferCount, VideoDecoderInputFormat inputFormat,
        VideoDecoderOutputFormat outputFormat);
GUEST_REPLACE_SDK(sdk(20, 20)) u32 CalculateVp9DecoderWorkBuffer(u64* pOutSize, u64* pOutAlignment, u64 remoteSize, u16 width, u16 height);
GUEST_REPLACE_SDK() void FinalizeVp9Decoder(Vp9DecoderType* pDecoder);
GUEST_REPLACE_SDK() u32 RegisterVp9DecoderBuffer(Vp9DecoderType* pDecoder, u32 index, VideoDecoderImagePoolType* pPool, u32 image);
GUEST_REPLACE_SDK() u32 UnregisterVp9DecoderBuffer(Vp9DecoderType* pDecoder, u32 index);
GUEST_ANSWER_SDK(0, "it decodes what it is given") u32 StartVp9Decoder(Vp9DecoderType* pDecoder);
GUEST_REPLACE_SDK() u32 StopVp9Decoder(Vp9DecoderType* pDecoder);
GUEST_REPLACE_SDK() u32 FlushVp9Decoder(Vp9DecoderType* pDecoder);
GUEST_REPLACE_SDK(sdk(21)) os::SystemEventType* GetVp9DecoderSubmissionReadyEvent(Vp9DecoderType* pDecoder);
GUEST_REPLACE_SDK(sdk(20, 20)) u32 GetVp9DecoderSubmissionReadyEvent(os::SystemEventType** ppOutEvent, Vp9DecoderType* pDecoder);
GUEST_REPLACE_SDK(_ZN2nn5codec27SubmitVp9DecoderInputBufferEPmPNS0_14Vp9DecoderTypeEPKvmNS_8TimeSpanEb)
u32 SubmitVp9DecoderInputBuffer(u64* pOutId, Vp9DecoderType* pDecoder, const u8* pData, u64 size, s64 time, bool isLast);
/// Dropped: there is no key
GUEST_REPLACE_SDK(_ZN2nn5codec36SubmitEncryptedVp9DecoderInputBufferEPmPNS0_14Vp9DecoderTypeEPKNS0_18EncryptionPropertyEPKvmNS_8TimeSpanEb)
u32 SubmitEncryptedVp9DecoderInputBuffer(u64* pOutId, Vp9DecoderType* pDecoder, const EncryptionProperty* pProperty, const u8* pData, u64 size, s64 time, bool isLast);
GUEST_REPLACE_SDK() u32 AcquireVp9DecoderOutputBuffer(u32* pOutIndex, gs::NativeSyncHandle* pOutSync, Vp9DecoderType* pDecoder);
GUEST_REPLACE_SDK() u32 ReleaseVp9DecoderOutputBuffer(Vp9DecoderType* pDecoder, u32 index, gs::NativeSyncHandle sync);
GUEST_REPLACE_SDK(_ZN2nn5codec35GetVp9DecoderOutputBufferPropertiesEPtS1_S1_S1_PNS_8TimeSpanEPbPNS0_14Vp9DecoderTypeEj)
u32 GetVp9DecoderOutputBufferProperties(u16* pOutWidth, u16* pOutHeight, u16* pOutDisplayWidth, u16* pOutDisplayHeight, s64* pOutTime, bool* pOutIsLast,
        Vp9DecoderType* pDecoder, u32 index);

// ---- AV1 ----

struct Av1DecoderType;

/// The game's memory (transfer memory, or none: remote memory) is not used
GUEST_REPLACE_SDK(_ZN2nn5codec36InitializeAv1DecoderByTransferMemoryEPNS0_14Av1DecoderTypeEPvmmttjNS0_23VideoDecoderInputFormatENS0_24VideoDecoderOutputFormatENS0_22VideoDecoderOutputModeE, sdk(21))
u32 InitializeAv1DecoderByTransferMemory(Av1DecoderType* pDecoder, u8* pMemory, u64 size, u64 remoteSize, u16 width, u16 height, u32 bufferCount, VideoDecoderInputFormat inputFormat,
        VideoDecoderOutputFormat outputFormat, VideoDecoderOutputMode outputMode);
GUEST_REPLACE_SDK(sdk(21))
u32 InitializeAv1DecoderByRemoteMemory(Av1DecoderType* pDecoder, u64 remoteSize, u16 width, u16 height, u32 bufferCount, VideoDecoderInputFormat inputFormat,
        VideoDecoderOutputFormat outputFormat, VideoDecoderOutputMode outputMode);
GUEST_REPLACE_SDK(_ZN2nn5codec20InitializeAv1DecoderEPNS0_14Av1DecoderTypeEPvmmttjNS0_23VideoDecoderInputFormatENS0_24VideoDecoderOutputFormatE, sdk(20, 20))
u32 InitializeAv1Decoder(Av1DecoderType* pDecoder, u8* pMemory, u64 size, u64 remoteSize, u16 width, u16 height, u32 bufferCount, VideoDecoderInputFormat inputFormat,
        VideoDecoderOutputFormat outputFormat);
GUEST_REPLACE_SDK(sdk(20, 20))
u32 InitializeAv1Decoder(Av1DecoderType* pDecoder, u64 remoteSize, u16 width, u16 height, u32 bufferCount, VideoDecoderInputFormat inputFormat,
        VideoDecoderOutputFormat outputFormat);
GUEST_REPLACE_SDK(sdk(20, 20)) u32 CalculateAv1DecoderWorkBuffer(u64* pOutSize, u64* pOutAlignment, u64 remoteSize, u16 width, u16 height);
GUEST_REPLACE_SDK() void FinalizeAv1Decoder(Av1DecoderType* pDecoder);
GUEST_REPLACE_SDK() u32 RegisterAv1DecoderBuffer(Av1DecoderType* pDecoder, u32 index, VideoDecoderImagePoolType* pPool, u32 image);
GUEST_ANSWER_SDK(0, "it decodes what it is given") u32 StartAv1Decoder(Av1DecoderType* pDecoder);
GUEST_REPLACE_SDK() u32 StopAv1Decoder(Av1DecoderType* pDecoder);
GUEST_REPLACE_SDK() u32 FlushAv1Decoder(Av1DecoderType* pDecoder);
GUEST_REPLACE_SDK(sdk(21)) os::SystemEventType* GetAv1DecoderSubmissionReadyEvent(Av1DecoderType* pDecoder);
GUEST_REPLACE_SDK(sdk(20, 20)) u32 GetAv1DecoderSubmissionReadyEvent(os::SystemEventType** ppOutEvent, Av1DecoderType* pDecoder);
GUEST_REPLACE_SDK(_ZN2nn5codec27SubmitAv1DecoderInputBufferEPmPNS0_14Av1DecoderTypeEPKvmNS_8TimeSpanEb)
u32 SubmitAv1DecoderInputBuffer(u64* pOutId, Av1DecoderType* pDecoder, const u8* pData, u64 size, s64 time, bool isLast);
GUEST_REPLACE_SDK() u32 AcquireAv1DecoderOutputBuffer(u32* pOutIndex, gs::NativeSyncHandle* pOutSync, Av1DecoderType* pDecoder);
GUEST_REPLACE_SDK() u32 ReleaseAv1DecoderOutputBuffer(Av1DecoderType* pDecoder, u32 index, gs::NativeSyncHandle sync);
GUEST_REPLACE_SDK(_ZN2nn5codec35GetAv1DecoderOutputBufferPropertiesEPtS1_S1_S1_PNS_8TimeSpanEPbPNS0_14Av1DecoderTypeEj)
u32 GetAv1DecoderOutputBufferProperties(u16* pOutWidth, u16* pOutHeight, u16* pOutDisplayWidth, u16* pOutDisplayHeight, s64* pOutTime, bool* pOutIsLast,
        Av1DecoderType* pDecoder, u32 index);

/// Of the host's memory: the pools' images and the pictures that wait
s64 GetVideoMemorySize();

}  // namespace nn::codec
