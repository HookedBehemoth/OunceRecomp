#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

/// The hardware Opus decoder, on libopus (third_party/opus)
namespace nn::codec {

/// The game's object, which holds the handle of the host's decoder
struct HardwareOpusDecoderType {
    u64 handle;   ///< 0: none
};

/// 0, or a failure: the SDK's own numbers, though the game looks at no particular one
using Result = u32;

GUEST_ANSWER_SDK(0x1000, "the memory the game gives a decoder, which nothing uses: the state is the host's") u64 GetHardwareOpusDecoderWorkBufferSize(int sampleRate, int channelCount, int option);
GUEST_REPLACE_SDK(_ZN2nn5codec29InitializeHardwareOpusDecoderEPNS0_23HardwareOpusDecoderTypeEiiPvmi)
Result InitializeHardwareOpusDecoder(HardwareOpusDecoderType* pDecoder, int sampleRate, int channelCount, u8* pWorkBuffer, u64 workBufferSize, int option);
GUEST_REPLACE_SDK() void FinalizeHardwareOpusDecoder(HardwareOpusDecoderType* pDecoder);
GUEST_REPLACE_SDK() Result ResetHardwareOpusDecoder(HardwareOpusDecoderType* pDecoder);
/// 48000 without a decoder
GUEST_REPLACE_SDK() int GetHardwareOpusDecoderSampleRate(const HardwareOpusDecoderType* pDecoder);
/// 2 without a decoder
GUEST_REPLACE_SDK() int GetHardwareOpusDecoderChannelCount(const HardwareOpusDecoderType* pDecoder);

/// The size of the packet whose header is at the data, the header's 8 bytes included; 0 for less than a header
/// and for a payload that is longer than any
GUEST_REPLACE_SDK() u64 GetOpusPacketSize(const u8* pData, u64 size);
/// One packet (its header: two big-endian u32, the payload's size and the final range) into interleaved 16-bit samples:
/// the bytes read, header included, and the samples a channel
GUEST_REPLACE_SDK(_ZN2nn5codec33DecodeOpusInterleavedWithHardwareEPNS0_23HardwareOpusDecoderTypeEPmPiPsmPKvm)
Result DecodeOpusInterleavedWithHardware(HardwareOpusDecoderType* pDecoder, u64* pOutConsumed, int* pOutSampleCount, s16* pOutSamples, u64 outSize,
                                         const u8* pPacket, u64 inputSize);

}  // namespace nn::codec
