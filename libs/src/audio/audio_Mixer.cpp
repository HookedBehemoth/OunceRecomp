#include "audio_Mixer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <string>

#include "host/host_Log.h"
#include "host/host_Settings.h"
#include "ounce/ounce_SettingKeys.h"

namespace nn::audio::detail {

namespace setting = ounce::setting;

Mixer& GetMixer() {
    static Mixer& s_Mixer = *new Mixer;
    return s_Mixer;
}

namespace {

/// Adds a voice's channels to a mix, each volume on its way from the last frame's to the one that is wanted
void AddTo(std::span<Frame> buffers, std::span<const Frame> channels, const MixVolumes& volumes) {
    for (size_t channel = 0; channel < channels.size(); ++channel) {
        for (size_t buffer = 0; buffer < buffers.size(); ++buffer) {
            const f32 from = volumes.reached[channel][buffer], to = volumes.wanted[channel][buffer];
            if (from == 0.0f && to == 0.0f) continue;
            const f32 step = (to - from) / kFrameSamples;
            for (int i = 0; i < kFrameSamples; ++i) buffers[buffer].samples[i] += channels[channel].samples[i] * (from + step * static_cast<f32>(i + 1));
        }
    }
}

/// Those that are on, one after the other
void Filter(std::span<Frame> channels, std::span<SwitchedFilter> filters) {
    for (SwitchedFilter& filter : filters) {
        for (size_t channel = 0; filter.isEnabled && channel < channels.size(); ++channel) filter.Process(static_cast<int>(channel), channels[channel], channels[channel]);
    }
}

void Reach(MixVolumes& volumes) { std::copy(&volumes.wanted[0][0], &volumes.wanted[0][0] + kMostChannels * kMostBuffers, &volumes.reached[0][0]); }

}  // namespace

// ---- a voice ----

void Voice::SetState(VoiceType::PlayState newState) {
    if (newState == state) return;
    if (newState == VoiceType::PlayState::Stopped) {
        source.Stop();
        position = 0;
        std::fill(std::begin(last), std::end(last), 0.0f);
        std::fill(std::begin(next), std::end(next), 0.0f);
    }
    if (newState == VoiceType::PlayState::Started) isNew = true;
    state = newState;
}

void Voice::Render(std::span<Frame> out) {
    const f64 step = static_cast<f64>(sampleRate) * static_cast<f64>(pitch) / kSampleRate;
    const f32 volumeStep = (volume - reachedVolume) / kFrameSamples;
    for (int i = 0; i < kFrameSamples; ++i) {
        position += step;
        while (position >= 1.0) {
            position -= 1.0;
            std::copy(std::begin(next), std::end(next), last);
            source.Read(&next);
        }
        const f32 part = static_cast<f32>(position), gain = reachedVolume + volumeStep * static_cast<f32>(i + 1);
        for (size_t channel = 0; channel < out.size(); ++channel) out[channel].samples[i] = (last[channel] + (next[channel] - last[channel]) * part) * gain;
    }
    reachedVolume = volume;

    Filter(out, filters);
}

// ---- the changes ----

bool Mixer::IsImmediate() {
    static const bool s_IsImmediate = host::GetSettings().Get(setting::AUDIO_IMMEDIATE);
    return s_IsImmediate;
}

void Mixer::RunChanges() {
    for (const Change& change : m_Changes) change.run(*this, change.data);
    m_Changes.clear();
    for (Voice& voice : m_Voices) {
        if (voice.isUsed) voice.source.PublishReleased();
    }
}

void Mixer::Update(s64 nowNs, bool isRendererRunning) {
    RunChanges();
    for (MixEffect* pEffect : m_EffectOrder) pEffect->Publish(isRendererRunning);
    m_LastUpdateNs = nowNs;
    m_FramesSinceUpdate = 0;
    m_Updated.Broadcast();
}

void Mixer::UpdateIfLate(s64 nowNs) {
    constexpr s64 kLateNs = 50000000;
    if (!m_Changes.empty() && nowNs - m_LastUpdateNs > kLateNs) RunChanges();
}

void Mixer::SetSink(int mix, std::span<const s8> inputs) {
    m_SinkMix = mix;
    m_SinkCount = static_cast<int>(std::min<size_t>(inputs.size(), kMostChannels));
    std::copy_n(inputs.begin(), m_SinkCount, m_SinkInputs);
}

void Mixer::EndMix(int index) {
    GetMix(index).isUsed = false;
    if (m_SinkMix == index) m_SinkMix = -1;
    for (MixEffect* pEffect : m_EffectOrder) {
        if (pEffect->mix == index) pEffect->mix = -1;
    }
}

bool Mixer::AddEffect(ObjectHandle* pOut, std::unique_ptr<MixEffect> pEffect) {
    for (u32 i = 0; i < kEffects; ++i) {
        if (m_pEffects[i]) continue;
        *pOut = {i, static_cast<u32>(pEffect->tag)};
        m_pEffects[i] = std::move(pEffect);
        Submit([i](Mixer& later) { later.m_EffectOrder.push_back(later.m_pEffects[i].get()); });
        return true;
    }
    return false;
}

void Mixer::RemoveEffect(ObjectHandle* pHandle) {
    if (!FindEffect(*pHandle, static_cast<ObjectTag>(pHandle->tag))) StopUnknown(*pHandle);
    Submit([index = pHandle->index](Mixer& later) {
        std::erase(later.m_EffectOrder, later.m_pEffects[index].get());
        later.m_pEffects[index].reset();
    });
    *pHandle = {};
}

void Mixer::StopUnknown(const ObjectHandle& handle) { host::Fatal("nn::audio: an object that is not acquired, or was released: number %u, kind %#x", handle.index, handle.tag); }

MixEffect* Mixer::FindEffect(const ObjectHandle& handle, ObjectTag tag) const {
    if (handle.tag != static_cast<u32>(tag) || handle.index >= kEffects) return nullptr;
    MixEffect* pEffect = m_pEffects[handle.index].get();
    return pEffect && pEffect->tag == tag ? pEffect : nullptr;
}

// ---- a frame ----

void Mixer::RenderVoice(Voice& voice) {
    // (one that goes nowhere plays too: its buffers run out and are released)
    if (voice.state != VoiceType::PlayState::Started) return;
    Splitter* pSplitter = voice.destination.kind == Destination::Kind::Splitter ? &GetSplitter(voice.destination.index) : nullptr;
    if (pSplitter && !pSplitter->isUsed) pSplitter = nullptr;
    if (voice.isNew) {
        voice.isNew = false;
        voice.reachedVolume = voice.volume;
        Reach(voice.volumes);
        if (pSplitter) {
            for (Splitter::Branch& branch : pSplitter->branches) Reach(branch.volumes);
        }
    }
    Frame rendered[kMostChannels];
    const std::span<Frame> channels(rendered, static_cast<size_t>(voice.channelCount));
    voice.Render(channels);
    if (voice.destination.kind == Destination::Kind::Mix) {
        if (Mix& mix = GetMix(voice.destination.index); mix.isUsed) AddTo(mix.buffers, channels, voice.volumes);
    } else if (pSplitter) {
        for (Splitter::Branch& branch : pSplitter->branches) {
            if (branch.mix < 0 || !GetMix(branch.mix).isUsed) continue;
            Frame filtered[kMostChannels];
            const bool isFiltered = branch.filters[0].isEnabled || branch.filters[1].isEnabled;
            const std::span<Frame> sent = isFiltered ? std::span(filtered).first(channels.size()) : channels;
            if (isFiltered) std::copy(channels.begin(), channels.end(), sent.begin()), Filter(sent, branch.filters);
            AddTo(GetMix(branch.mix).buffers, sent, branch.volumes);
        }
    }
    Reach(voice.volumes);
}

void Mixer::RenderEffects(int mix) {
    static const bool s_IsDry = host::GetSettings().Get(setting::AUDIO_NO_REVERB);
    for (MixEffect* pEffect : m_EffectOrder) {
        if (pEffect->mix != mix || (s_IsDry && (pEffect->tag == ObjectTag::Reverb || pEffect->tag == ObjectTag::I3dl2Reverb))) continue;
        pEffect->Process(GetMix(mix).buffers);
    }
}

int Mixer::GetDepth(int mix) const {
    int depth = 0;
    for (int at = mix; !m_Mixes[static_cast<size_t>(at)].isFinal && m_Mixes[static_cast<size_t>(at)].destination.kind == Destination::Kind::Mix; ++depth) {
        if (depth > kMixes) host::Fatal("nn::audio: mix %d leads back to itself", mix);
        at = m_Mixes[static_cast<size_t>(at)].destination.index;
    }
    return depth;
}

void Mixer::RenderSink(std::span<Frame> out) {
    if (m_SinkMix < 0 || !GetMix(m_SinkMix).isUsed) return;
    RenderEffects(m_SinkMix);
    // What each of the six is in the left and in the right speaker, when there are two
    constexpr f32 kStereo[6][2] = {{1, 0}, {0, 1}, {0.7071f, 0.7071f}, {0.5f, 0.5f}, {0.7071f, 0}, {0, 0.7071f}};
    const Mix& mix = GetMix(m_SinkMix);
    for (int speaker = 0; speaker < std::min(m_SinkCount, 6); ++speaker) {
        const s8 input = m_SinkInputs[speaker];
        if (input < 0 || static_cast<size_t>(input) >= mix.buffers.size()) continue;
        const Frame& buffer = mix.buffers[static_cast<size_t>(input)];
        for (size_t channel = 0; channel < out.size(); ++channel) {
            const f32 gain = out.size() == 6 ? static_cast<f32>(static_cast<int>(channel) == speaker) : kStereo[speaker][channel];
            if (gain == 0.0f) continue;
            for (int i = 0; i < kFrameSamples; ++i) out[channel].samples[i] += buffer.samples[i] * mix.volume * gain;
        }
    }
}

void Limiter::Process(std::span<Frame> channels) {
    constexpr f32 kRise = 0.0004f;   ///< of what is left, a sample
    const auto [inputGain, outputGain, threshold, isEnabled] = parameters;
    for (int i = 0; isEnabled && i < kFrameSamples; ++i) {
        f32 peak = 0;
        for (const Frame& channel : channels) peak = std::fmax(peak, std::fabs(channel.samples[i]));
        peak *= inputGain;
        const f32 wanted = peak > threshold ? threshold / peak : 1.0f;
        envelope = wanted < envelope ? wanted : envelope + (wanted - envelope) * kRise;
        for (Frame& channel : channels) channel.samples[i] *= inputGain * envelope * outputGain;
    }
}

void Mixer::Render(std::span<s16> out, int channelCount) {
    ++m_FramesSinceUpdate;
    for (Mix& mix : m_Mixes) {
        if (mix.isUsed) std::fill(mix.buffers.begin(), mix.buffers.end(), Frame{});
    }
    for (Voice& voice : m_Voices) {
        if (voice.isUsed) RenderVoice(voice);
    }
    for (Splitter& splitter : m_Splitters) {   // (once a frame, whichever voices use them)
        if (!splitter.isUsed) continue;
        for (Splitter::Branch& branch : splitter.branches) Reach(branch.volumes);
    }

    // The sub mixes into each other, the farthest from the end first
    struct Ordered {
        int mix, depth;
    } order[kMixes];
    int count = 0;
    for (int i = 0; i < kMixes; ++i) {
        if (GetMix(i).isUsed && !GetMix(i).isFinal) order[count++] = {i, GetDepth(i)};
    }
    std::stable_sort(order, order + count, [](const Ordered& a, const Ordered& b) { return a.depth > b.depth; });
    for (int i = 0; i < count; ++i) {
        RenderEffects(order[i].mix);
        Mix& mix = GetMix(order[i].mix);
        if (mix.destination.kind != Destination::Kind::Mix || !GetMix(mix.destination.index).isUsed) continue;
        std::vector<Frame>& into = GetMix(mix.destination.index).buffers;
        for (size_t from = 0; from < mix.buffers.size(); ++from) {
            for (size_t to = 0; to < into.size(); ++to) {
                const f32 gain = mix.volumes[from * kMostBuffers + to] * mix.volume;
                if (gain == 0.0f) continue;
                for (int k = 0; k < kFrameSamples; ++k) into[to].samples[k] += mix.buffers[from].samples[k] * gain;
            }
        }
    }

    Frame speakers[6] = {};
    const std::span<Frame> used(speakers, static_cast<size_t>(channelCount));
    RenderSink(used);
    m_Limiter.Process(used);
    for (size_t i = 0; i < kFrameSamples; ++i) {
        for (size_t channel = 0; channel < used.size(); ++channel) {
            const f32 sample = used[channel].samples[i] * 32767.0f;
            if (std::isnan(sample)) host::Fatal("nn::audio: the final mix has a sample that is no number (speaker %zu)", channel);
            out[i * used.size() + channel] = static_cast<s16>(std::clamp(sample, -32768.0f, 32767.0f));
        }
    }
}

static const char* GetName(ObjectTag tag) {
    switch (tag) {
        case ObjectTag::Aux: return "aux";
        case ObjectTag::BiquadFilter: return "filter";
        case ObjectTag::Delay: return "delay";
        case ObjectTag::Reverb: return "reverb";
        case ObjectTag::I3dl2Reverb: return "I3DL2 reverb";
        default: return "?";
    }
}

void Mixer::LogStats() const {
    int started = 0, fed = 0;
    std::string voices, mixes;
    const auto add = [](std::string& text, const char* pFormat, auto... values) {
        char part[160];
        std::snprintf(part, sizeof(part), pFormat, values...);
        if (text.size() < 900) text += part;
    };
    for (size_t i = 0; i < m_Voices.size(); ++i) {
        const Voice& voice = m_Voices[i];
        if (!voice.isUsed || voice.state != VoiceType::PlayState::Started) continue;
        ++started, fed += voice.source.GetWaitingCount() != 0;
        constexpr const char* kKinds[] = {"-", "mix", "splitter"};
        add(voices, " %d(%d Hz x%.3f, volume %.2f, to %s %d, %d buffers, %lld played)", static_cast<int>(i), voice.sampleRate, static_cast<f64>(voice.pitch),
            static_cast<f64>(voice.volume), kKinds[static_cast<int>(voice.destination.kind)], voice.destination.index, voice.source.GetWaitingCount(),
            static_cast<long long>(voice.source.GetPlayedCount()));
    }
    for (size_t i = 0; i < m_Mixes.size(); ++i) {
        const Mix& mix = m_Mixes[i];
        if (!mix.isUsed) continue;
        f64 energy = 0;
        for (const Frame& buffer : mix.buffers) {
            for (const f32 sample : buffer.samples) energy += static_cast<f64>(sample * sample);
        }
        add(mixes, " %d%s(%zu to %d, volume %.2f, energy %.3g)", static_cast<int>(i), mix.isFinal ? "F" : "", mix.buffers.size(),
            mix.destination.kind == Destination::Kind::Mix ? mix.destination.index : -1, static_cast<f64>(mix.volume), energy);
    }
    host::Log("audio: %d voices started, %d with buffers; mixes:%s", started, fed, mixes.c_str());
    host::Log("audio:   voices:%s", voices.c_str());
    std::string effects;
    for (const MixEffect* pEffect : m_EffectOrder) add(effects, " %s(mix %d%s%s)", GetName(pEffect->tag), pEffect->mix, pEffect->IsEnabled() ? "" : ", off", pEffect->GetStats().c_str());
    host::Log("audio:   effects:%s", effects.c_str());
}

}  // namespace nn::audio::detail
