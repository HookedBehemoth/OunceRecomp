// nn::audio's mixes, splitters, sink and memory pools over the host's Mixer
#include <algorithm>

#include "audio_Mixer.h"
#include "host/host_Log.h"
#include "nn/audio/audio_Renderer.h"

namespace nn::audio {

namespace {

using detail::Destination;
using detail::GetMixer;
using detail::Mix;
using detail::Mixer;
using detail::Splitter;

bool AcquireMix(detail::ObjectHandle* pOut, s32 bufferCount, bool isFinal) {
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    const int index = mixer.AcquireMix();
    if (index < 0) return false;
    Mix& mix = mixer.GetMix(index);
    mix.isFinal = isFinal;
    mix.buffers.resize(static_cast<size_t>(std::clamp(bufferCount, 1, detail::kMostBuffers)));
    mix.volumes.resize(mix.buffers.size() * detail::kMostBuffers);
    *pOut = {static_cast<u32>(index), static_cast<u32>(detail::ObjectTag::Mix)};
    return true;
}

/// change(mixer, mix) with the next update
template <typename Object, typename F>
void ChangeMix(const Object* pMix, F change) {
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    const int index = mixer.Find(pMix);
    if (index < 0) return;
    mixer.Submit([index, change](Mixer& later) {
        if (Mix& mix = later.GetMix(index); mix.isUsed) change(later, mix);
    });
}

template <typename Object>
void ReleaseMix(const Object* pMix) {
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    const int index = mixer.Find(pMix);
    if (index < 0) return;
    mixer.GetMix(index).isReleased = true;
    mixer.Submit([index](Mixer& later) { later.EndMix(index); });
}

/// to: -1 for nowhere
void SetDestination(const SubMixType* pMix, int to) {
    ChangeMix(pMix, [to](Mixer& mixer, Mix& mix) { mix.destination = to >= 0 && mixer.GetMix(to).isUsed ? Destination{Destination::Kind::Mix, to} : Destination{}; });
}
template <typename Object>
int FindMix(const Object* pMix) {
    const host::ScopedLock lock(GetMixer().mutex);
    return GetMixer().Find(pMix);
}

void SetMixVolume(const SubMixType* pMix, f32 volume, s32 from, s32 to) {
    if (from < 0 || to < 0 || to >= detail::kMostBuffers) return;
    const size_t at = static_cast<size_t>(from) * detail::kMostBuffers + static_cast<size_t>(to);
    ChangeMix(pMix, [volume, at](Mixer&, Mix& mix) {
        if (at < mix.volumes.size()) mix.volumes[at] = volume;
    });
}

/// change(mixer, splitter's branch) with the next update
template <typename F>
void ChangeBranch(const SplitterType* pSplitter, s32 destination, F change) {
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    const int index = mixer.Find(pSplitter);
    if (index < 0 || destination < 0 || static_cast<size_t>(destination) >= mixer.GetSplitter(index).branches.size()) return;
    mixer.Submit([index, destination, change](Mixer& later) {
        if (Splitter& splitter = later.GetSplitter(index); splitter.isUsed) change(later, splitter.branches[static_cast<size_t>(destination)]);
    });
}
void SetBranchDestination(const SplitterType* pSplitter, s32 destination, int to) {
    ChangeBranch(pSplitter, destination, [to](Mixer& mixer, Splitter::Branch& branch) { branch.mix = to >= 0 && mixer.GetMix(to).isUsed ? to : -1; });
}
void SetBranchVolume(const SplitterType* pSplitter, s32 destination, int to, f32 volume, s32 channel, s32 buffer) {
    if (channel < 0 || channel >= detail::kMostChannels || buffer < 0 || buffer >= detail::kMostBuffers) return;
    ChangeBranch(pSplitter, destination, [to, volume, channel, buffer](Mixer& mixer, Splitter::Branch& branch) {
        branch.volumes.wanted[channel][buffer] = volume;
        if (branch.mix < 0 && to >= 0 && mixer.GetMix(to).isUsed) branch.mix = to;
    });
}

void SetBranchFilter(const SplitterType* pSplitter, s32 destination, s32 filter, const TBiquadFilterParameter<f32>& parameter) {
    if (filter < 0 || filter > 1) return;
    ChangeBranch(pSplitter, destination, [filter, parameter](Mixer&, Splitter::Branch& branch) { branch.filters[filter].Set(parameter); });
}

/// What the game says that a pool is, given back to it
class MemoryPools {
public:
    struct Pool {
        u8* pAddress = nullptr;
        u64 size = 0;
        bool isUsed = false;
    };

    bool Acquire(MemoryPoolType* pPool, u8* pAddress, u64 size) {
        const host::ScopedLock lock(m_Mutex);
        for (u32 i = 0; i < kPools; ++i) {
            if (m_Pools[i].isUsed) continue;
            m_Pools[i] = {pAddress, size, true};
            pPool->handle = {i, static_cast<u32>(detail::ObjectTag::MemoryPool)};
            return true;
        }
        return false;
    }
    void Release(MemoryPoolType* pPool) {
        const host::ScopedLock lock(m_Mutex);
        if (IsKnown(pPool)) m_Pools[pPool->handle.index] = {};
        pPool->handle = {};
    }
    Pool Get(const MemoryPoolType* pPool) const {
        const host::ScopedLock lock(m_Mutex);
        return IsKnown(pPool) ? m_Pools[pPool->handle.index] : Pool{};
    }

private:
    static constexpr u32 kPools = 1024;
    bool IsKnown(const MemoryPoolType* pPool) const {
        return pPool->handle.tag == static_cast<u32>(detail::ObjectTag::MemoryPool) && pPool->handle.index < kPools && m_Pools[pPool->handle.index].isUsed;
    }

    mutable host::Mutex m_Mutex;
    Pool m_Pools[kPools];
};
constinit MemoryPools s_Pools;

}  // namespace

bool AcquireFinalMix(AudioRendererConfig*, FinalMixType* pMix, s32 bufferCount) { return AcquireMix(&pMix->handle, bufferCount, true); }
bool AcquireSubMix(AudioRendererConfig*, SubMixType* pMix, s32, s32 bufferCount) { return AcquireMix(&pMix->handle, bufferCount, false); }
void ReleaseFinalMix(AudioRendererConfig*, FinalMixType* pMix) { ReleaseMix(pMix); }
void ReleaseSubMix(AudioRendererConfig*, SubMixType* pMix) { ReleaseMix(pMix); }
void SetFinalMixVolume(FinalMixType* pMix, f32 volume) {
    ChangeMix(pMix, [volume](Mixer&, Mix& mix) { mix.volume = volume; });
}
void SetSubMixVolume(SubMixType* pMix, f32 volume) {
    ChangeMix(pMix, [volume](Mixer&, Mix& mix) { mix.volume = volume; });
}
void SetSubMixDestination(AudioRendererConfig*, SubMixType* pMix, FinalMixType* pDestination) { SetDestination(pMix, FindMix(pDestination)); }
void SetSubMixDestination(AudioRendererConfig*, SubMixType* pMix, SubMixType* pDestination) { SetDestination(pMix, FindMix(pDestination)); }
void SetSubMixDestination(AudioRendererConfig*, SubMixType* pMix, SplitterType*) { SetDestination(pMix, -1); }
void ClearSubMixDestination(AudioRendererConfig*, SubMixType* pMix) { SetDestination(pMix, -1); }
void SetSubMixMixVolume(SubMixType* pMix, FinalMixType*, f32 volume, s32 from, s32 to) { SetMixVolume(pMix, volume, from, to); }
void SetSubMixMixVolume(SubMixType* pMix, SubMixType*, f32 volume, s32 from, s32 to) { SetMixVolume(pMix, volume, from, to); }

bool AcquireSplitter(AudioRendererConfig*, SplitterType* pSplitter, s32, s32, s32 destinationCount) {
    constexpr s32 kMostDestinations = 32;
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    const int index = mixer.AcquireSplitter();
    if (index < 0) return false;
    mixer.GetSplitter(index).branches.resize(static_cast<size_t>(std::clamp(destinationCount, 0, kMostDestinations)));
    pSplitter->handle = {static_cast<u32>(index), static_cast<u32>(detail::ObjectTag::Splitter)};
    return true;
}
void ReleaseSplitter(AudioRendererConfig*, SplitterType* pSplitter) {
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    const int index = mixer.Find(pSplitter);
    if (index < 0) return;
    mixer.GetSplitter(index).isReleased = true;
    mixer.Submit([index](Mixer& later) { later.GetSplitter(index).isUsed = false; });
}
void SetSplitterDestination(AudioRendererConfig*, SplitterType* pSplitter, s32 destination, SubMixType* pMix) { SetBranchDestination(pSplitter, destination, FindMix(pMix)); }
void SetSplitterDestination(AudioRendererConfig*, SplitterType* pSplitter, s32 destination, FinalMixType* pMix) { SetBranchDestination(pSplitter, destination, FindMix(pMix)); }
void SetSplitterMixVolume(SplitterType* pSplitter, s32 destination, SubMixType* pMix, f32 volume, s32 channel, s32 buffer) {
    SetBranchVolume(pSplitter, destination, FindMix(pMix), volume, channel, buffer);
}
void SetSplitterMixVolume(SplitterType* pSplitter, s32 destination, FinalMixType* pMix, f32 volume, s32 channel, s32 buffer) {
    SetBranchVolume(pSplitter, destination, FindMix(pMix), volume, channel, buffer);
}

void SetSplitterBiquadFilterParameter(SplitterType* pSplitter, s32 destination, SubMixType*, s32 filter, const TBiquadFilterParameter<f32>& parameter) {
    SetBranchFilter(pSplitter, destination, filter, parameter);
}
void SetSplitterBiquadFilterParameter(SplitterType* pSplitter, s32 destination, FinalMixType*, s32 filter, const TBiquadFilterParameter<f32>& parameter) {
    SetBranchFilter(pSplitter, destination, filter, parameter);
}

u32 AddDeviceSink(AudioRendererConfig*, DeviceSinkType*, FinalMixType* pMix, const s8* pInputs, s32 inputCount, const char*) {
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    const int mix = mixer.Find(pMix);
    mixer.SetSink(mix, {pInputs, static_cast<size_t>(std::max(inputCount, 0))});
    host::Log("audio: device sink on mix %d, %d channels", mix, inputCount);
    return 0;
}
void RemoveDeviceSink(AudioRendererConfig*, DeviceSinkType*, FinalMixType*) {
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    mixer.ClearSink();
}

bool AcquireMemoryPool(AudioRendererConfig*, MemoryPoolType* pPool, u8* pAddress, u64 size) { return s_Pools.Acquire(pPool, pAddress, size); }
void ReleaseMemoryPool(AudioRendererConfig*, MemoryPoolType* pPool) { s_Pools.Release(pPool); }
u8* GetMemoryPoolAddress(const MemoryPoolType* pPool) { return s_Pools.Get(pPool).pAddress; }
u64 GetMemoryPoolSize(const MemoryPoolType* pPool) { return s_Pools.Get(pPool).size; }

}  // namespace nn::audio
