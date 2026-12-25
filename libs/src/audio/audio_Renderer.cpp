#include "audio_Renderer.h"

#include "audio_Output.h"
#include "host/host_Clock.h"
#include "host/host_Log.h"
#include "host/host_Settings.h"
#include "host/host_Thread.h"
#include "nn/audio/audio_Renderer.h"
#include "ounce/ounce_SettingKeys.h"

namespace nn::audio {

namespace {

constinit detail::Renderer s_Renderer;

}  // namespace

s64 detail::GetNextDeadline(s64 nowNs, s64 deadlineNs, s64 periodNs) {
    constexpr s64 kMostOwedNs = 3000000000;
    const s64 next = deadlineNs + periodNs;
    return nowNs - next > kMostOwedNs ? nowNs + periodNs : next;
}

void detail::Renderer::ThreadMain() {
    constexpr s64 kPeriodNs = s64{1000000000} * kFrameSamples / kSampleRate;
    const bool logsStats = host::GetSettings().Get(ounce::setting::LOG_AUDIO_STATS);
    Output& output = GetOutput();
    Mixer& mixer = GetMixer();
    output.Open();
    s16 samples[kFrameSamples * Output::kMostSpeakers];
    bool wasRunning = false;
    for (s64 deadline = host::NowNs() + kPeriodNs;;) {
        if (const s64 left = deadline - host::NowNs(); left > 0) host::SleepNs(left);
        deadline = GetNextDeadline(host::NowNs(), deadline, kPeriodNs);
        bool isRunning;
        {
            const host::ScopedLock lock(m_Mutex);
            isRunning = m_IsRunning;
        }
        if (wasRunning && !isRunning) output.FinishDump();
        wasRunning = isRunning;
        if (!isRunning) continue;
        const std::span<s16> frame(samples, static_cast<size_t>(kFrameSamples * output.GetChannelCount()));
        {
            const host::ScopedLock lock(mixer.mutex);
            mixer.UpdateIfLate(host::NowNs());
            mixer.Render(frame, output.GetChannelCount());
            if (logsStats && GetFrameCount() % 200 == 0) mixer.LogStats();
        }
        output.Play(frame);
        m_FrameCount.fetch_add(1, std::memory_order_relaxed);
        const host::ScopedLock lock(m_Mutex);
        if (m_pEvent) os::SignalSystemEvent(m_pEvent);
    }
}

void detail::Renderer::Open(os::SystemEventType* pEvent) {
    os::InitializeSystemEvent(pEvent, false, os::EventClearMode_AutoClear);
    const host::ScopedLock lock(m_Mutex);
    m_pEvent = pEvent;
    if (!m_HasThread) host::ThreadRef::StartMethod<&Renderer::ThreadMain>(this, 0, "audio");
    m_HasThread = true;
    host::Log("audio: renderer opened");
}

void detail::Renderer::SetRunning(bool isRunning) {
    const host::ScopedLock lock(m_Mutex);
    m_IsRunning = isRunning;
}

void detail::Renderer::Close() {
    const host::ScopedLock lock(m_Mutex);
    m_IsRunning = false;
    m_pEvent = nullptr;
}

void InitializeAudioRendererParameter(AudioRendererParameter* pOut) {
    // (GetCurrentRevision's "REv@")
    *pOut = {};
    pOut->sampleRate = detail::kSampleRate, pOut->sampleCount = detail::kFrameSamples;
    pOut->mixBufferCount = pOut->voiceCount = pOut->sinkCount = 1;
    pOut->revision = 0x40764552;
}
u32 OpenAudioRenderer(AudioRendererHandle* pOut, os::SystemEvent* pEvent, const AudioRendererParameter&, u8*, u64) {
    *pOut = {1};
    s_Renderer.Open(&pEvent->base);
    return 0;
}
u32 StartAudioRenderer(AudioRendererHandle) {
    s_Renderer.SetRunning(true);
    return 0;
}
void StopAudioRenderer(AudioRendererHandle) { s_Renderer.SetRunning(false); }
void CloseAudioRenderer(AudioRendererHandle) { s_Renderer.Close(); }
u32 RequestUpdateAudioRenderer(AudioRendererHandle, const AudioRendererConfig*) {
    detail::Mixer& mixer = detail::GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    mixer.Update(host::NowNs());
    return 0;
}
s64 GetAudioRendererElapsedFrameCount(const AudioRendererConfig*) { return s_Renderer.GetFrameCount(); }
f32 GetAudioRendererVoiceDropParameter(AudioRendererHandle) { return 1; }   // DEVIATION(audio-voice-drop)

}  // namespace nn::audio
