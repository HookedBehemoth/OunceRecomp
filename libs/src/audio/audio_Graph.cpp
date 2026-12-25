// nn::audio's mixes, splitters, sink and memory pools over the host's Mixer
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
    mix.buffers.resize(static_cast<size_t>(bufferCount));
    mix.volumes.resize(mix.buffers.size() * detail::kMostBuffers);
    *pOut = {static_cast<u32>(index), static_cast<u32>(detail::ObjectTag::Mix)};
    return true;
}

/// change(mix) with the next update
template <typename Object, typename F>
void ChangeMix(const Object* pMix, F change) {
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    const int index = mixer.GetIndex(pMix);
    mixer.Submit([index, change](Mixer& later) { change(later.GetMix(index)); });
}

template <typename Object>
void ReleaseMix(const Object* pMix) {
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    const int index = mixer.GetIndex(pMix);
    mixer.GetMix(index).isReleased = true;
    mixer.Submit([index](Mixer& later) { later.EndMix(index); });
}

void SetDestination(const SubMixType* pMix, const Destination& destination) {
    ChangeMix(pMix, [destination](Mix& mix) { mix.destination = destination; });
}
template <typename Object>
int GetMixIndex(const Object* pMix) {
    const host::ScopedLock lock(GetMixer().mutex);
    return GetMixer().GetIndex(pMix);
}

void SetMixVolume(const SubMixType* pMix, f32 volume, s32 from, s32 to) {
    const size_t at = static_cast<size_t>(from) * detail::kMostBuffers + static_cast<size_t>(to);
    ChangeMix(pMix, [volume, at](Mix& mix) { mix.volumes[at] = volume; });
}

/// change(splitter's branch) with the next update. (one that is empty: nothing, as the SDK)
template <typename F>
void ChangeBranch(const SplitterType* pSplitter, s32 destination, F change) {
    if (pSplitter->handle.tag == 0) return;
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    const int index = mixer.GetIndex(pSplitter);
    mixer.Submit([index, destination, change](Mixer& later) { change(later.GetSplitter(index).branches[static_cast<size_t>(destination)]); });
}
void SetBranchDestination(const SplitterType* pSplitter, s32 destination, int to) {
    ChangeBranch(pSplitter, destination, [to](Splitter::Branch& branch) { branch.mix = to; });
}
void SetBranchVolume(const SplitterType* pSplitter, s32 destination, f32 volume, s32 channel, s32 buffer) {
    ChangeBranch(pSplitter, destination, [volume, channel, buffer](Splitter::Branch& branch) { branch.volumes.wanted[channel][buffer] = volume; });
}

void SetBranchFilter(const SplitterType* pSplitter, s32 destination, s32 filter, const TBiquadFilterParameter<f32>& parameter) {
    ChangeBranch(pSplitter, destination, [filter, parameter](Splitter::Branch& branch) { branch.filters[filter].Set(parameter); });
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
        m_Pools[GetIndex(pPool)] = {};
        pPool->handle = {};
    }
    Pool Get(const MemoryPoolType* pPool) const {
        const host::ScopedLock lock(m_Mutex);
        return m_Pools[GetIndex(pPool)];
    }

private:
    static constexpr u32 kPools = 1024;
    u32 GetIndex(const MemoryPoolType* pPool) const {
        const detail::ObjectHandle& handle = pPool->handle;
        if (handle.tag != static_cast<u32>(detail::ObjectTag::MemoryPool) || !m_Pools[handle.index].isUsed) Mixer::StopUnknown(handle);
        return handle.index;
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
    ChangeMix(pMix, [volume](Mix& mix) { mix.volume = volume; });
}
void SetSubMixVolume(SubMixType* pMix, f32 volume) {
    ChangeMix(pMix, [volume](Mix& mix) { mix.volume = volume; });
}
void SetSubMixDestination(AudioRendererConfig*, SubMixType* pMix, FinalMixType* pDestination) { SetDestination(pMix, {Destination::Kind::Mix, GetMixIndex(pDestination)}); }
void SetSubMixDestination(AudioRendererConfig*, SubMixType* pMix, SubMixType* pDestination) { SetDestination(pMix, {Destination::Kind::Mix, GetMixIndex(pDestination)}); }
void SetSubMixDestination(AudioRendererConfig*, SubMixType* pMix, SplitterType*) { host::Fatal("nn::audio: mix %u goes to a splitter, which the host does not do", pMix->handle.index); }
void ClearSubMixDestination(AudioRendererConfig*, SubMixType* pMix) { SetDestination(pMix, {}); }
void SetSubMixMixVolume(SubMixType* pMix, FinalMixType*, f32 volume, s32 from, s32 to) { SetMixVolume(pMix, volume, from, to); }
void SetSubMixMixVolume(SubMixType* pMix, SubMixType*, f32 volume, s32 from, s32 to) { SetMixVolume(pMix, volume, from, to); }

bool AcquireSplitter(AudioRendererConfig*, SplitterType* pSplitter, s32, s32, s32 destinationCount) {
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    const int index = mixer.AcquireSplitter();
    if (index < 0) return false;
    mixer.GetSplitter(index).branches.resize(static_cast<size_t>(destinationCount));
    pSplitter->handle = {static_cast<u32>(index), static_cast<u32>(detail::ObjectTag::Splitter)};
    return true;
}
void ReleaseSplitter(AudioRendererConfig*, SplitterType* pSplitter) {
    if (pSplitter->handle.tag == 0) return;
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    const int index = mixer.GetIndex(pSplitter);
    mixer.GetSplitter(index).isReleased = true;
    mixer.Submit([index](Mixer& later) { later.GetSplitter(index).isUsed = false; });
    pSplitter->handle = {};
}
void SetSplitterDestination(AudioRendererConfig*, SplitterType* pSplitter, s32 destination, SubMixType* pMix) { SetBranchDestination(pSplitter, destination, GetMixIndex(pMix)); }
void SetSplitterDestination(AudioRendererConfig*, SplitterType* pSplitter, s32 destination, FinalMixType* pMix) { SetBranchDestination(pSplitter, destination, GetMixIndex(pMix)); }
void SetSplitterMixVolume(SplitterType* pSplitter, s32 destination, SubMixType*, f32 volume, s32 channel, s32 buffer) {
    SetBranchVolume(pSplitter, destination, volume, channel, buffer);
}
void SetSplitterMixVolume(SplitterType* pSplitter, s32 destination, FinalMixType*, f32 volume, s32 channel, s32 buffer) {
    SetBranchVolume(pSplitter, destination, volume, channel, buffer);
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
    const int mix = mixer.GetIndex(pMix);
    mixer.SetSink(mix, {pInputs, static_cast<size_t>(inputCount)});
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
