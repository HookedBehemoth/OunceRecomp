#include "audio_Output.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "host/host_Clock.h"
#include "host/host_Log.h"
#include "host/host_Settings.h"
#include "host/host_Thread.h"
#include "host/media/host_Sdl.h"
#include "host/media/host_Sound.h"
#include "ounce/ounce_SettingKeys.h"

namespace nn::audio::detail {

namespace setting = ounce::setting;

namespace {

constinit Output s_Output;

const char* GetLayout(int channelCount) { return channelCount == 6 ? "5.1" : "stereo"; }

struct WaveHeader {
    char riff[4] = {'R', 'I', 'F', 'F'};
    u32 riffSize;
    char wave[8] = {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '};
    u32 formatSize = 16;
    u16 format = 1;   ///< PCM
    u16 channelCount;
    u32 sampleRate = kSampleRate;
    u32 byteRate;
    u16 frameSize;
    u16 bits = 16;
    char data[4] = {'d', 'a', 't', 'a'};
    u32 dataSize;
};
static_assert(sizeof(WaveHeader) == 44);

}  // namespace

Output& GetOutput() { return s_Output; }

int Output::GetSpeakerCount() {
    enum class Layout { Auto, Stereo, Surround };
    m_AsksSpeakers.Run([this] {   // (the game's thread and the renderer's ask at about the same time)
        const Layout layout = static_cast<Layout>(host::GetSettings().Get(setting::AUDIO_OUTPUT));
        if (layout != Layout::Auto) {
            m_SpeakerCount = layout == Layout::Surround ? 6 : 2;
            host::Log("audio: %s for the game (audio_output)", GetLayout(m_SpeakerCount));
            return;
        }
        const int device = host::media::GetSoundOutputChannels();
        m_SpeakerCount = device >= 6 ? 6 : 2;
        host::Log("audio: %s for the game (the default output has %d channels)", GetLayout(m_SpeakerCount), device);
    });
    return m_SpeakerCount;
}

void Output::Pull(const Device* pDevice, std::span<u8> out) {
    {
        const host::ScopedLock lock(m_PlayMutex);
        while (pDevice == m_pDevice && !out.empty() && m_IsFull[m_PlayBlock].load(std::memory_order_acquire)) {
            const size_t blockBytes = GetBlockSize() * sizeof(s16), count = std::min(blockBytes - m_PlayedBytes, out.size());
            std::memcpy(out.data(), reinterpret_cast<const u8*>(m_Blocks[m_PlayBlock]) + m_PlayedBytes, count);
            out = out.subspan(count);
            m_PlayedBytes += count;
            if (m_PlayedBytes != blockBytes) continue;
            m_IsFull[m_PlayBlock].store(false, std::memory_order_release);
            m_PlayBlock = (m_PlayBlock + 1) % kBlocks, m_PlayedBytes = 0;
        }
    }
    std::fill(out.begin(), out.end(), u8{0});
}

Output::Device* Output::OpenDevice(int channelCount) {
    Device* pDevice = new Device{this};
    const auto pull = [](void* pUser, std::span<uint8_t> out) {
        const Device* pFrom = static_cast<const Device*>(pUser);
        pFrom->pOutput->Pull(pFrom, out);
    };
    if (host::media::OpenSoundOutput(kSampleRate, channelCount, host::media::SampleFormat::S16, pull, pDevice)) {
        host::Log("audio: output on the default device, %s", GetLayout(channelCount));
        return pDevice;
    }
    constexpr int kMostLogged = 8;
    if (m_Errors++ < kMostLogged) host::Log("audio: the default device did not open as %s (%s)", GetLayout(channelCount), host::media::GetSdlError());
    return nullptr;   // (a device that failed may still hold its pointer: it is not freed)
}

void Output::OpenDevices() {
    m_OpenedChannelCount = m_pDump ? m_ChannelCount : GetSpeakerCount();
    m_pOpened = OpenDevice(m_OpenedChannelCount);
    if (m_pOpened || m_OpenedChannelCount == 2 || m_pDump) return;   // (the file keeps one layout)
    host::Log("audio: the device took no 5.1: stereo instead");
    m_OpenedChannelCount = 2;
    m_pOpened = OpenDevice(2);
}

void Output::OpenAside() {
    OpenDevices();
    m_Opening.store(Opening::Ended, std::memory_order_release);
}

void Output::StartOpening() {
    m_Opening.store(Opening::Runs, std::memory_order_relaxed);
    if (!host::ThreadRef::StartMethod<&Output::OpenAside>(this, 0, "audio output")) host::Fatal("audio: the thread that opens the output did not start");
}

/// The one before is left, and what waited for it is dropped
void Output::SetDevice(const Device* pDevice, int channelCount) {
    const host::ScopedLock lock(m_PlayMutex);
    for (std::atomic<bool>& isFull : m_IsFull) isFull.store(false, std::memory_order_relaxed);
    m_pDevice = pDevice;
    m_PlayBlock = 0, m_PlayedBytes = 0;
    m_ChannelCount = channelCount;
    m_FillBlock = m_FillFrames = 0;
}

void Output::TakeOpened() {
    m_Opening.store(Opening::None, std::memory_order_relaxed);
    if (!m_pOpened) {
        constexpr s64 kFirstWaitNs = 3000000000, kLongestWaitNs = 60000000000;
        m_RetryWaitNs = m_RetryWaitNs == 0 ? kFirstWaitNs : std::min(m_RetryWaitNs * 2, kLongestWaitNs);
        m_RetryNs = host::NowNs() + m_RetryWaitNs;
        return;
    }
    SetDevice(m_pOpened, m_OpenedChannelCount);
    m_RetryWaitNs = 0;
    m_OpenedNs = host::NowNs(), m_StalledNs = 0;
    m_FilledCount = m_Peak = 0;
    m_IsReported = false;
}

void Output::Open() {
    const host::Settings& settings = host::GetSettings();
    m_ChannelCount = GetSpeakerCount();
    if (const char* pPath = settings.Get(setting::AUDIO_DUMP); *pPath != 0 && (m_pDump = std::fopen(pPath, "wb"))) FinishDump();
    if (!settings.Get(setting::AUDIO)) return;
    OpenDevices();
    TakeOpened();
}

void Output::Reopen() {
    m_StalledNs = 0;
    if (++m_Reopenings > kMostReopenings) return;
    host::Log("audio: the output device took no sound for 1.5 s: opening the default again");
    SetDevice(nullptr, m_ChannelCount);
    StartOpening();
}

void Output::FinishDump() {
    if (!m_pDump) return;
    const u16 channelCount = static_cast<u16>(m_ChannelCount), frameSize = static_cast<u16>(channelCount * sizeof(s16));
    const WaveHeader header{.riffSize = 36 + m_DumpBytes, .channelCount = channelCount, .byteRate = u32{kSampleRate} * frameSize, .frameSize = frameSize, .dataSize = m_DumpBytes};
    std::fseek(m_pDump, 0, SEEK_SET);
    std::fwrite(&header, 1, sizeof(header), m_pDump);
    std::fseek(m_pDump, 0, SEEK_END);
    std::fflush(m_pDump);
}

void Output::WriteDump(std::span<const s16> frame) {
    if (!m_pDump) return;
    m_DumpBytes += static_cast<u32>(std::fwrite(frame.data(), 1, frame.size_bytes(), m_pDump));
    if (++m_DumpFrames % 200 == 0) FinishDump();
}

void Output::Play(std::span<const s16> frame) {
    WriteDump(frame);
    if (!m_pDevice) {   // (only this thread sets it)
        const Opening opening = m_Opening.load(std::memory_order_acquire);
        if (opening == Opening::Ended) TakeOpened();   // (this frame has the channels of before)
        else if (opening == Opening::None && m_RetryWaitNs != 0 && host::NowNs() >= m_RetryNs) StartOpening();
        return;
    }
    for (const s16 sample : frame) m_Peak = std::max(m_Peak, std::abs(int{sample}));
    const s64 now = host::NowNs();
    if (!m_IsReported && now - m_OpenedNs > 10000000000) {
        m_IsReported = true;
        host::Log("audio: %d blocks played in the first 10 s, loudest sample %d of 32767%s", m_FilledCount, m_Peak,
                  m_FilledCount == 0 ? " (the device takes nothing)" : m_Peak == 0 ? " (the game sent silence)" : "");
    }
    if (m_FillFrames == 0) {
        if (m_IsFull[m_FillBlock].load(std::memory_order_acquire)) {
            constexpr s64 kStalledNs = 1500000000;
            if (m_StalledNs == 0) m_StalledNs = now;
            else if (now - m_StalledNs > kStalledNs) Reopen();
            return;
        }
        m_StalledNs = 0;
    }
    std::copy(frame.begin(), frame.end(), m_Blocks[m_FillBlock] + static_cast<size_t>(m_FillFrames) * frame.size());
    if (++m_FillFrames < kBlockFrames) return;
    m_IsFull[m_FillBlock].store(true, std::memory_order_release);
    ++m_FilledCount;
    m_FillFrames = 0;
    m_FillBlock = (m_FillBlock + 1) % kBlocks;
}

}  // namespace nn::audio::detail
