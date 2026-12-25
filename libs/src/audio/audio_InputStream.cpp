#include "nn/audio/audio_InputStream.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <span>
#include <vector>

#include "host/host_Clock.h"
#include "host/host_Log.h"
#include "host/host_Mutex.h"
#include "host/host_Settings.h"
#include "host/media/host_Sdl.h"
#include "host/media/host_Sound.h"
#include "ounce/ounce_SettingKeys.h"

namespace nn::audio {

namespace {

constexpr AudioDeviceName kDevice{"MainAudioIn"}, kRawDevice{"RawAudioIn"};
constexpr u32 kFailed = 0x1F3;   ///< (the game leaves the stream alone)
constexpr s64 kSecondNs = 1000000000;

struct Format {
    SampleFormat sample = SampleFormat::PcmInt16;
    s32 channelCount = 1, sampleRate = 48000;

    size_t GetFrameSize() const { return GetSampleByteSize(sample) * static_cast<size_t>(channelCount); }
    bool operator==(const Format&) const = default;
};

/// What one of the game's streams has recorded and not read: the newest that fit
class Ring {
public:
    void Resize(size_t size) { m_Bytes.assign(size, 0), Clear(); }
    void Clear() { m_Start = m_Size = 0; }
    size_t GetCapacity() const { return m_Bytes.size(); }
    size_t GetSize() const { return m_Size; }

    /// pIn null: silence
    void Write(const u8* pIn, size_t size) {
        if (size > GetCapacity()) {
            if (pIn) pIn += size - GetCapacity();
            size = GetCapacity();
        }
        if (m_Size + size > GetCapacity()) Skip(m_Size + size - GetCapacity());
        const size_t at = (m_Start + m_Size) % GetCapacity(), first = std::min(size, GetCapacity() - at);
        if (pIn) {
            std::memcpy(&m_Bytes[at], pIn, first);
            std::memcpy(m_Bytes.data(), pIn + first, size - first);
        } else {
            std::memset(&m_Bytes[at], 0, first);
            std::memset(m_Bytes.data(), 0, size - first);
        }
        m_Size += size;
    }
    /// All of them are there
    void Read(std::span<u8> out) {
        const size_t first = std::min(out.size(), GetCapacity() - m_Start);
        std::memcpy(out.data(), &m_Bytes[m_Start], first);
        std::memcpy(out.data() + first, m_Bytes.data(), out.size() - first);
        Skip(out.size());
    }

private:
    void Skip(size_t size) { m_Start = (m_Start + size) % GetCapacity(), m_Size -= size; }

    std::vector<u8> m_Bytes;
    size_t m_Start = 0, m_Size = 0;
};

struct Stream {
    bool isOpen = false, isStarted = false;
    Format format;
    Ring ring;
    s64 readCount = 0;
    s64 nextLogNs = 0;
    int peak = 0;   ///< since the last line of the log
};

/// The system's default microphone in one format, for all started streams of it. One that is not there, or has given nothing for 2 s,
/// is silence, and is tried again after 3 s, then after twice as long each time up to a minute, until it is heard again
class Source {
public:
    int userCount = 0;   ///< 0: free
    Format format;

    void Open() {
        m_FailureCount = 0, m_RetryWaitNs = kFirstWaitNs;
        BeginSilence(host::NowNs());
        Connect();
    }
    void Close() { m_Microphone = {}; }

    /// give(bytes, count) all that was recorded since the last call, null for silence; `most` bytes are wanted
    template <typename F>
    void Pump(size_t most, F give) {
        const s64 now = host::NowNs();
        if (!m_Microphone && now >= m_RetryNs) Connect();
        if (m_Microphone) PumpMicrophone(now, most, give);
        else PumpSilence(now, give);
    }

private:
    static constexpr s64 kFirstWaitNs = 3 * kSecondNs, kLongestWaitNs = 60 * kSecondNs;

    u16 GetSdlFormat() const {   // (SDL_AudioFormat: little-endian, signed)
        switch (format.sample) {
        case SampleFormat::PcmInt8: return 0x8008;
        case SampleFormat::PcmInt32: return 0x8020;
        case SampleFormat::PcmFloat: return 0x8120;
        default: return 0x8010;
        }
    }

    void BeginSilence(s64 now) { m_SilenceNs = now, m_SilenceCount = 0; }
    void Miss(s64 now, const char* pWhy) {
        if (m_FailureCount++ == 0) host::Log("audio in: the default microphone %s: silence, tried again from time to time", pWhy);
        m_Microphone = {};
        m_RetryNs = now + m_RetryWaitNs;
        m_RetryWaitNs = std::min(m_RetryWaitNs * 2, kLongestWaitNs);
    }
    void Connect() {
        const s64 now = host::NowNs();
        m_Microphone = host::media::Microphone::Open(format.sampleRate, format.channelCount, GetSdlFormat());
        if (!m_Microphone) {
            Miss(now, "did not open");
            if (m_FailureCount == 1) host::Log("audio in: (%s)", host::media::GetSdlError());
            return;
        }
        if (m_FailureCount == 0) host::Log("audio in: the default microphone open (%d Hz, %d channels)", format.sampleRate, format.channelCount);
        m_HeardNs = now;
    }

    template <typename F>
    void PumpMicrophone(s64 now, size_t most, F give) {
        constexpr s64 kGoneNs = 2 * kSecondNs;
        std::byte bytes[4096];
        const size_t frameSize = format.GetFrameSize(), chunk = sizeof(bytes) - sizeof(bytes) % frameSize;
        size_t available = static_cast<size_t>(std::max(m_Microphone.GetAvailable(), 0));
        bool isHeard = false;
        while (available >= frameSize) {
            const int count = m_Microphone.Read({bytes, std::min(chunk, available - available % frameSize)});
            if (count <= 0) break;
            isHeard = true;
            // (the game did not read for a while: what no stream can hold is not given)
            if (available <= most + chunk) give(reinterpret_cast<const u8*>(bytes), static_cast<size_t>(count));
            available -= std::min(available, static_cast<size_t>(count));
        }
        if (isHeard) {
            m_HeardNs = now;
            if (m_FailureCount != 0) host::Log("audio in: the default microphone is back");
            m_FailureCount = 0, m_RetryWaitNs = kFirstWaitNs;
        } else if (now - m_HeardNs > kGoneNs) {   // (pulled out, or its driver stopped)
            BeginSilence(now);
            Miss(now, "stopped sending");
        }
    }
    /// At the rate that a microphone would send
    template <typename F>
    void PumpSilence(s64 now, F give) {
        const s64 since = now - m_SilenceNs, seconds = since / kSecondNs;
        const s64 due = seconds * format.sampleRate + since % kSecondNs * format.sampleRate / kSecondNs - m_SilenceCount;
        m_SilenceNs += seconds * kSecondNs, m_SilenceCount += due - seconds * format.sampleRate;
        // (more than a second of it is as good as one)
        if (due > 0) give(nullptr, static_cast<size_t>(std::min<s64>(due, format.sampleRate)) * format.GetFrameSize());
    }

    host::media::Microphone m_Microphone;   ///< none: silence
    s64 m_HeardNs = 0;
    s64 m_RetryNs = 0, m_RetryWaitNs = kFirstWaitNs;
    int m_FailureCount = 0;   ///< since it was heard
    s64 m_SilenceNs = 0;      ///< when the silence began, or a whole number of seconds after
    s64 m_SilenceCount = 0;   ///< the samples of it that were given since then
};

class Inputs {
public:
    u32 Open(InputStreamType* pStream, const Format& format, size_t frameCount) {
        const host::ScopedLock lock(m_Mutex);
        Stream* pFree = std::ranges::find(m_Streams, false, &Stream::isOpen);
        if (pFree == std::end(m_Streams)) {
            host::Log("audio in: an input stream did not open: %d are", kStreams);
            return kFailed;
        }
        *pFree = {};
        pFree->isOpen = true, pFree->format = format;
        pFree->ring.Resize(frameCount * format.GetFrameSize());
        pStream->handle = {static_cast<u32>(pFree - m_Streams), static_cast<u32>(detail::ObjectTag::InputStream)};
        host::Log("audio in: stream %u opened: format %d, %d channels, %d Hz, %zu samples", pStream->handle.index, static_cast<int>(format.sample), format.channelCount,
                  format.sampleRate, frameCount);
        return 0;
    }
    void Close(InputStreamType* pStream) {
        const host::ScopedLock lock(m_Mutex);
        Stream* pFound = Find(pStream);
        if (!pFound) return;
        Stop(*pFound);
        *pFound = {};
        pStream->handle = {};
    }
    u32 Start(const InputStreamType* pStream) {
        const host::ScopedLock lock(m_Mutex);
        Stream* pFound = Find(pStream);
        if (!pFound) return kFailed;
        if (pFound->isStarted) return 0;
        pFound->isStarted = true;
        pFound->ring.Clear();
        Source* pSource = FindSource(pFound->format);
        if (pSource) {
            ++pSource->userCount;
            return 0;
        }
        pSource = std::ranges::find(m_Sources, 0, &Source::userCount);   // (as many as streams: one is free)
        pSource->userCount = 1, pSource->format = pFound->format;
        pSource->Open();
        return 0;
    }
    void Stop(const InputStreamType* pStream) {
        const host::ScopedLock lock(m_Mutex);
        if (Stream* pFound = Find(pStream)) Stop(*pFound);
    }
    void Purge(const InputStreamType* pStream) {
        const host::ScopedLock lock(m_Mutex);
        Stream* pFound = Find(pStream);
        if (!pFound) return;
        Pump();   // (what the source has for it goes too)
        pFound->ring.Clear();
    }
    bool IsStarted(const InputStreamType* pStream) {
        const host::ScopedLock lock(m_Mutex);
        const Stream* pFound = Find(pStream);
        return pFound && pFound->isStarted;
    }
    s32 GetFilledCount(const InputStreamType* pStream) {
        const host::ScopedLock lock(m_Mutex);
        Stream* pFound = Find(pStream);
        return pFound ? static_cast<s32>(GetFilled(*pFound)) : 0;
    }
    s32 Read(const InputStreamType* pStream, u8* pOut, s32 frameCount) {
        const host::ScopedLock lock(m_Mutex);
        Stream* pFound = Find(pStream);
        if (!pFound || !pOut || frameCount <= 0) return 0;
        const size_t count = std::min(static_cast<size_t>(frameCount), GetFilled(*pFound));
        const std::span<u8> out(pOut, count * pFound->format.GetFrameSize());
        pFound->ring.Read(out);
        pFound->readCount += static_cast<s64>(count);
        if (host::GetSettings().Get(ounce::setting::LOG_MIC)) LogLevel(*pFound, out);
        return static_cast<s32>(count);
    }

private:
    static constexpr int kStreams = 4;

    Stream* Find(const InputStreamType* pStream) {
        if (!pStream || pStream->handle.tag != static_cast<u32>(detail::ObjectTag::InputStream) || pStream->handle.index >= kStreams) return nullptr;
        Stream& stream = m_Streams[pStream->handle.index];
        return stream.isOpen ? &stream : nullptr;
    }
    Source* FindSource(const Format& format) {
        Source* pFound = std::ranges::find_if(m_Sources, [&](const Source& source) { return source.userCount != 0 && source.format == format; });
        return pFound != std::end(m_Sources) ? pFound : nullptr;
    }
    void Stop(Stream& stream) {
        if (!stream.isStarted) return;
        stream.isStarted = false;
        host::Log("audio in: stream %d stopped (%lld samples read)", static_cast<int>(&stream - m_Streams), static_cast<long long>(stream.readCount));
        Source* pSource = FindSource(stream.format);
        if (pSource && --pSource->userCount == 0) pSource->Close();
    }
    void Pump() {
        for (Source& source : m_Sources) {
            if (source.userCount == 0) continue;
            const auto isFed = [&](const Stream& stream) { return stream.isStarted && stream.format == source.format; };
            size_t most = 0;
            for (const Stream& stream : m_Streams) {
                if (isFed(stream)) most = std::max(most, stream.ring.GetCapacity());
            }
            source.Pump(most, [&](const u8* pBytes, size_t size) {
                for (Stream& stream : m_Streams) {
                    if (isFed(stream)) stream.ring.Write(pBytes, size);
                }
            });
        }
    }
    size_t GetFilled(Stream& stream) {
        if (!stream.isStarted) return 0;
        Pump();
        return stream.ring.GetSize() / stream.format.GetFrameSize();
    }
    void LogLevel(Stream& stream, std::span<const u8> bytes) {
        if (stream.format.sample == SampleFormat::PcmInt16) {
            for (size_t i = 0; i + 1 < bytes.size(); i += 2) {
                s16 sample;
                std::memcpy(&sample, &bytes[i], sizeof(sample));
                stream.peak = std::max(stream.peak, std::abs(int{sample}));
            }
        }
        const s64 now = host::NowNs();
        if (now < stream.nextLogNs) return;
        host::Log("audio in: stream %d: %lld samples read, peak %d of 32767 in the last second", static_cast<int>(&stream - m_Streams), static_cast<long long>(stream.readCount),
                  stream.peak);
        stream.peak = 0, stream.nextLogNs = now + kSecondNs;
    }

    host::Mutex m_Mutex;
    Stream m_Streams[kStreams];
    Source m_Sources[kStreams];
};
constinit Inputs s_Inputs;

}  // namespace

s32 ListVirtualInputDevices(AudioDeviceName* pOut, s32 count) {
    if (count <= 0) return 0;
    *pOut = kDevice;
    return 1;
}
u32 GetTrueRawAudioInputDevice(AudioDeviceName* pOut) {
    *pOut = kRawDevice;
    return 0;
}

u32 OpenInputStream(InputStreamType* pStream, u8*, u64, const AudioDeviceName&, const StreamFormat& format, s32 frameCount) {
    constexpr s32 kMostSeconds = 10;
    Format used;
    if (format.format == SampleFormat::PcmInt8 || format.format == SampleFormat::PcmInt32 || format.format == SampleFormat::PcmFloat) used.sample = format.format;
    if (format.channelCount >= 1 && format.channelCount <= 8) used.channelCount = format.channelCount;
    if (format.sampleRate >= 8000 && format.sampleRate <= 192000) used.sampleRate = format.sampleRate;
    const s32 capacity = frameCount > 0 ? std::min(frameCount, used.sampleRate * kMostSeconds) : used.sampleRate / 10;
    return s_Inputs.Open(pStream, used, static_cast<size_t>(capacity));
}
void CloseInputStream(InputStreamType* pStream) { s_Inputs.Close(pStream); }
u32 StartInputStream(InputStreamType* pStream) { return s_Inputs.Start(pStream); }
u32 StopInputStream(InputStreamType* pStream) {
    s_Inputs.Stop(pStream);
    return 0;
}
u32 PurgeInputStream(InputStreamType* pStream) {
    s_Inputs.Purge(pStream);
    return 0;
}
s32 GetInputStreamState(const InputStreamType* pStream) {
    enum State : s32 { Stopped = 1, Started = 2 };
    return s_Inputs.IsStarted(pStream) ? Started : Stopped;
}
s32 GetInputStreamFilledFrameCount(const InputStreamType* pStream) { return s_Inputs.GetFilledCount(pStream); }
s32 ReadInputStream(InputStreamType* pStream, u8* pOut, s32 frameCount) { return s_Inputs.Read(pStream, pOut, frameCount); }
InputStreamStatistics GetInputStreamStatistics(InputStreamType*, bool) { return {}; }   // DEVIATION(audio-input-statistics)

}  // namespace nn::audio
