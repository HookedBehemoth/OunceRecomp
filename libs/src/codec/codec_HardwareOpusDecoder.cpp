#include "nn/codec/codec_HardwareOpusDecoder.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <iterator>
#include <opus.h>
#include <utility>

#include "host/host_Log.h"
#include "host/host_Mutex.h"

namespace nn::codec {

namespace {

constexpr Result kResultFailure = 0x1F0;
constexpr Result kResultBrokenData = 4, kResultInsufficientData = 6, kResultInsufficientBuffer = 7;
constexpr u64 kHeaderSize = 8, kMaxPayloadSize = 0x5DC;
constexpr u64 kMaxPacketSamples = 5760;   // (Opus' longest packet: 120 ms at 48 kHz)

struct Decoder {
    OpusDecoder* pOpus;
    int sampleRate, channelCount;
};

/// The decoders by handle: a tag in its upper word, the slot in the lower
class DecoderTable {
public:
    /// 0: no slot is free
    u64 Add(const Decoder& decoder) {
        const host::ScopedLock lock(m_Mutex);
        Decoder* pSlot = std::ranges::find(m_Decoders, nullptr, &Decoder::pOpus);
        if (pSlot == std::end(m_Decoders)) return 0;
        *pSlot = decoder;
        return kTag << 32 | static_cast<u64>(pSlot - m_Decoders);
    }
    OpusDecoder* Remove(u64 handle) {
        const host::ScopedLock lock(m_Mutex);
        Decoder* pDecoder = Find(handle);
        return pDecoder ? std::exchange(pDecoder->pOpus, nullptr) : nullptr;
    }
    /// (without the lock: the game does not finalize a decoder that it uses)
    Decoder* Find(u64 handle) {
        const u64 slot = handle & 0xffffffff;
        return handle >> 32 == kTag && slot < std::size(m_Decoders) && m_Decoders[slot].pOpus ? &m_Decoders[slot] : nullptr;
    }

private:
    static constexpr u64 kTag = 0x4F505553;   // ("OPUS")

    host::Mutex m_Mutex;
    Decoder m_Decoders[64]{};
};
constinit DecoderTable s_Decoders;

Decoder* Find(const HardwareOpusDecoderType* pDecoder) { return pDecoder ? s_Decoders.Find(pDecoder->handle) : nullptr; }

u32 ReadBigEndian(const u8* pData) {
    u32 value;
    std::memcpy(&value, pData, sizeof(value));
    return __builtin_bswap32(value);
}

/// The first few of a kind are logged
class LogLimit {
public:
    explicit constexpr LogLimit(int count) : m_Left(count) {}
    bool Take() { return m_Left.load(std::memory_order_relaxed) > 0 && m_Left.fetch_sub(1, std::memory_order_relaxed) > 0; }

private:
    std::atomic<int> m_Left;
};

}  // namespace

Result InitializeHardwareOpusDecoder(HardwareOpusDecoderType* pDecoder, int sampleRate, int channelCount, u8*, u64, int) {
    int error = OPUS_OK;
    OpusDecoder* pOpus = opus_decoder_create(sampleRate, channelCount, &error);
    if (!pOpus || error != OPUS_OK) {
        host::Log("codec: Opus decoder %d Hz %d channels not created (%d)", sampleRate, channelCount, error);
        return kResultFailure;
    }
    const u64 handle = s_Decoders.Add({pOpus, sampleRate, channelCount});
    if (handle == 0) {
        opus_decoder_destroy(pOpus);
        return kResultFailure;
    }
    pDecoder->handle = handle;
    static constinit LogLimit s_Limit(8);
    if (s_Limit.Take()) host::Log("codec: Opus decoder %u: %d Hz, %d channels", static_cast<u32>(handle), sampleRate, channelCount);
    return 0;
}

void FinalizeHardwareOpusDecoder(HardwareOpusDecoderType* pDecoder) {
    if (!pDecoder) return;
    OpusDecoder* pOpus = s_Decoders.Remove(pDecoder->handle);
    if (!pOpus) return;
    opus_decoder_destroy(pOpus);
    pDecoder->handle = 0;
}

Result ResetHardwareOpusDecoder(HardwareOpusDecoderType* pDecoder) {
    if (Decoder* pOurs = Find(pDecoder)) opus_decoder_ctl(pOurs->pOpus, OPUS_RESET_STATE);
    return 0;
}

int GetHardwareOpusDecoderSampleRate(const HardwareOpusDecoderType* pDecoder) {
    const Decoder* pOurs = Find(pDecoder);
    return pOurs ? pOurs->sampleRate : 48000;
}

int GetHardwareOpusDecoderChannelCount(const HardwareOpusDecoderType* pDecoder) {
    const Decoder* pOurs = Find(pDecoder);
    return pOurs ? pOurs->channelCount : 2;
}

u64 GetOpusPacketSize(const u8* pData, u64 size) {
    if (size < kHeaderSize) return 0;
    const u32 payloadSize = ReadBigEndian(pData);
    const u64 packetSize = payloadSize <= kMaxPayloadSize ? kHeaderSize + payloadSize : 0;
    static constinit LogLimit s_Limit(6);
    if (s_Limit.Take()) {
        host::Log("codec: GetOpusPacketSize(%p, %llu): header %08x %08x -> %llu", static_cast<const void*>(pData), static_cast<unsigned long long>(size),
                  ReadBigEndian(pData), ReadBigEndian(pData + 4), static_cast<unsigned long long>(packetSize));
    }
    return packetSize;
}

Result DecodeOpusInterleavedWithHardware(HardwareOpusDecoderType* pDecoder, u64* pOutConsumed, int* pOutSampleCount, s16* pOutSamples, u64 outSize,
                                         const u8* pPacket, u64 inputSize) {
    Decoder* pOurs = Find(pDecoder);
    if (!pOurs || !pPacket || !pOutSamples) return kResultFailure;
    if (inputSize < kHeaderSize) return kResultInsufficientData;
    const u32 payloadSize = ReadBigEndian(pPacket);
    if (payloadSize > inputSize - kHeaderSize) return kResultInsufficientData;
    const int packetSamples = opus_packet_get_nb_samples(pPacket + kHeaderSize, static_cast<opus_int32>(inputSize - kHeaderSize), pOurs->sampleRate);
    if (packetSamples == OPUS_BAD_ARG) return kResultInsufficientData;
    if (packetSamples < 0) return kResultBrokenData;
    if (outSize < sizeof(s16) * static_cast<u64>(pOurs->channelCount) * static_cast<u64>(packetSamples)) return kResultInsufficientBuffer;
    const u64 room = outSize / (sizeof(s16) * static_cast<u64>(pOurs->channelCount));
    const int capacity = static_cast<int>(std::min(room, kMaxPacketSamples));
    const int samples = opus_decode(pOurs->pOpus, pPacket + kHeaderSize, static_cast<opus_int32>(payloadSize), pOutSamples, capacity, 0);
    static constinit LogLimit s_Limit(6);
    if (s_Limit.Take()) {
        host::Log("codec: decode %u bytes (of %llu) -> %d samples (room for %d)", payloadSize, static_cast<unsigned long long>(inputSize), samples, capacity);
    }
    if (samples < 0) return kResultBrokenData;
    if (pOutConsumed) *pOutConsumed = kHeaderSize + payloadSize;
    if (pOutSampleCount) *pOutSampleCount = samples;
    return 0;
}

}  // namespace nn::codec
