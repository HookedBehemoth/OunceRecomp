#pragma once

#include <memory>
#include <new>
#include <span>
#include <type_traits>
#include <vector>

#include "audio_BiquadFilter.h"
#include "audio_Frame.h"
#include "audio_MixEffect.h"
#include "audio_VoiceSource.h"
#include "host/host_Mutex.h"
#include "nn/audio/audio_Types.h"
#include "nn/audio/audio_Voice.h"

namespace nn::audio::detail {

/// Where a voice or a sub mix goes
struct Destination {
    enum class Kind { None, Mix, Splitter };
    Kind kind = Kind::None;
    int index = -1;
};

/// The volume of each channel into each buffer of a mix. A new one is reached over a frame, as on the console: a jump clicks
struct MixVolumes {
    f32 wanted[kMostChannels][kMostBuffers] = {};
    f32 reached[kMostChannels][kMostBuffers] = {};
};

/// Of the game's, or free. One that was released stays taken until the update that ends it, so an index means one object for as
/// long as a change that names it waits
struct Slot {
    bool isUsed = false, isReleased = false;
};

struct Voice : Slot {
    s32 sampleRate = kSampleRate;
    int channelCount = 1;
    SampleFormat format = SampleFormat::Invalid;
    VoiceType::PlayState state = VoiceType::PlayState::Stopped;
    f32 volume = 1, reachedVolume = 0;
    f32 pitch = 1;
    Destination destination;
    MixVolumes volumes;
    bool isNew = false;   ///< started, or sent elsewhere: its volumes at once
    VoiceSource source;
    int appendedCount = 0;   ///< buffers that no update has given to the source yet

    // The resampler: between two samples of the source
    f64 position = 0;
    f32 last[kMostChannels] = {}, next[kMostChannels] = {};

    SwitchedFilter filters[2];

    void SetState(VoiceType::PlayState newState);
    /// The frame's samples of its channels
    void Render(std::span<Frame> out);
};

struct Mix : Slot {
    bool isFinal = false;
    f32 volume = 1;
    Destination destination;
    std::vector<Frame> buffers;
    std::vector<f32> volumes;   ///< (a sub mix's) [its buffer * kMostBuffers + the destination's]
};

struct Splitter : Slot {
    struct Branch {
        int mix = -1;
        MixVolumes volumes;
        SwitchedFilter filters[2];
    };
    std::vector<Branch> branches;
};

/// A peak limiter on what goes to the speakers: one gain for all of them, down at once, up again in about 50 ms
struct Limiter {
    struct Parameters {
        f32 inputGain = 1, outputGain = 1, threshold = 1;
        bool isEnabled = false;
    } parameters;
    f32 envelope = 1;

    void Process(std::span<Frame> channels);
};

/// The game's graph of voices, splitters, mixes and effects, a frame of 5 ms at a time.
///
/// The game changes it with one call after another and then asks for an update; the console's renderer sees whole updates only. So a
/// change waits for the update: a frame that was rendered between the calls would play a voice without its volumes, a blip. What the
/// renderer did reaches the game with the update too: a thread that feeds its voices one after another, counting their buffers, must
/// not find the last one a buffer short of the first
class Mixer {
public:
    static constexpr int kVoices = 512, kMixes = 96, kSplitters = 128, kEffects = 256;

    Mixer() : m_Voices(kVoices), m_Mixes(kMixes), m_Splitters(kSplitters) {}

    host::Mutex mutex;   ///< all below

    // A free one, taken at once; -1: none
    int AcquireVoice() { return Acquire(m_Voices); }
    int AcquireMix() { return Acquire(m_Mixes); }
    int AcquireSplitter() { return Acquire(m_Splitters); }
    Voice& GetVoice(int index) { return m_Voices[static_cast<size_t>(index)]; }
    Mix& GetMix(int index) { return m_Mixes[static_cast<size_t>(index)]; }
    Splitter& GetSplitter(int index) { return m_Splitters[static_cast<size_t>(index)]; }

    /// A sink on it ends too, and its effects are on none
    void EndMix(int index);

    /// The one that the game's object names, unless it was released: -1
    int Find(const VoiceType* pVoice) const { return FindIn(m_Voices, pVoice, ObjectTag::Voice); }
    int Find(const SubMixType* pMix) const { return FindIn(m_Mixes, pMix, ObjectTag::Mix); }
    int Find(const FinalMixType* pMix) const { return FindIn(m_Mixes, pMix, ObjectTag::Mix); }
    int Find(const SplitterType* pSplitter) const { return FindIn(m_Splitters, pSplitter, ObjectTag::Splitter); }
    /// The one that has to be there: fatal
    template <typename Object>
    int GetIndex(const Object* pObject) const {
        const int index = Find(pObject);
        if (index < 0) StopUnknown(pObject->handle);
        return index;
    }
    [[noreturn]] static void StopUnknown(const ObjectHandle& handle);

    /// Behind those that its mix has already, with the next update; false: there are too many
    bool AddEffect(ObjectHandle* pOut, std::unique_ptr<MixEffect> pEffect);
    /// With the next update; the game's object names none from now on
    void RemoveEffect(ObjectHandle* pHandle);
    /// change(effect) with the next update
    template <typename Effect, typename F>
    void SubmitEffect(const ObjectHandle& handle, const F& change) {
        Submit([index = handle.index, change](Mixer& later) { change(static_cast<Effect&>(*later.m_pEffects[index])); });
    }
    /// nullptr: there is none, or it is another kind
    template <typename Effect>
    Effect* FindEffect(const ObjectHandle& handle) const {
        return static_cast<Effect*>(FindEffect(handle, Effect::kTag));
    }

    /// change(mixer) with the next update; at once with audio.immediate
    template <typename F>
    void Submit(const F& change) {
        static_assert(sizeof(F) <= sizeof(Change::data) && alignof(F) <= 8 && std::is_trivially_copyable_v<F> && std::is_trivially_destructible_v<F>);
        Change waiting{[](Mixer& mixer, const void* pData) { (*static_cast<const F*>(pData))(mixer); }, {}};
        new (waiting.data) F(change);
        if (IsImmediate()) waiting.run(*this, waiting.data);
        else m_Changes.push_back(waiting);
    }
    void Update(s64 nowNs, bool isRendererRunning);
    /// The changes of a game that does not ask for an update, after 50 ms
    void UpdateIfLate(s64 nowNs);

    /// The final mix's buffers that go to the speakers: front left, right, centre, low, rear left, right
    void SetSink(int mix, std::span<const s8> inputs);
    void ClearSink() { m_SinkMix = -1; }
    Limiter& GetLimiter() { return m_Limiter; }
    Limiter::Parameters askedLimiter;   ///< the game's copy

    int GetFramesSinceUpdate() const { return m_FramesSinceUpdate; }
    /// With the mutex held: until the game's next update, or for so long
    void WaitForUpdate(s64 mostNs) { m_Updated.Wait(mutex, mostNs); }

    /// 16-bit samples of 2 or 6 channels in turn, kFrameSamples of each
    void Render(std::span<s16> out, int channelCount);
    /// log.audio_stats: what plays, and where the signal is
    void LogStats() const;

private:
    struct Change {
        void (*run)(Mixer& mixer, const void* pData);
        alignas(8) unsigned char data[72];
    };

    template <typename T>
    static int Acquire(std::vector<T>& slots) {
        for (size_t i = 0; i < slots.size(); ++i) {
            if (slots[i].isUsed) continue;
            slots[i] = T{};
            slots[i].isUsed = true;
            return static_cast<int>(i);
        }
        return -1;
    }
    template <typename T, typename Object>
    static int FindIn(const std::vector<T>& slots, const Object* pObject, ObjectTag tag) {
        if (pObject->handle.tag != static_cast<u32>(tag) || pObject->handle.index >= slots.size()) return -1;
        const T& slot = slots[pObject->handle.index];
        return slot.isUsed && !slot.isReleased ? static_cast<int>(pObject->handle.index) : -1;
    }
    static bool IsImmediate();
    void RunChanges();

    MixEffect* FindEffect(const ObjectHandle& handle, ObjectTag tag) const;
    void RenderVoice(Voice& voice);
    void RenderEffects(int mix);
    /// How many mixes are between this one and the end
    int GetDepth(int mix) const;
    void RenderSink(std::span<Frame> out);

    std::vector<Voice> m_Voices;
    std::vector<Mix> m_Mixes;
    std::vector<Splitter> m_Splitters;
    std::unique_ptr<MixEffect> m_pEffects[kEffects];
    std::vector<MixEffect*> m_EffectOrder;   ///< as they were added
    int m_SinkMix = -1, m_SinkCount = 0;
    s8 m_SinkInputs[kMostChannels] = {};
    Limiter m_Limiter;

    std::vector<Change> m_Changes;   ///< in the game's order
    s64 m_LastUpdateNs = 0;
    int m_FramesSinceUpdate = 0;
    host::ConditionVariable m_Updated;
};
/// The game's
Mixer& GetMixer();

}  // namespace nn::audio::detail
