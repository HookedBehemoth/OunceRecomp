#include "agl/agl_RecordSampler.h"

#include "engine/engine_Calls.h"

namespace agl::record {

namespace {

constexpr s32 kNone = -1;

void ReleaseSampler(RenderManager& manager, s16& id) {
    if (id == kNone) return;
    const engine::Calls& calls = engine::GetCalls();
    calls.lock_mutex(&manager.samplerMutex);
    const s32 index = id - manager.firstSamplerId;
    bool isWrong = index < 0;
    if (!isWrong) {
        RegisteredSampler& sampler = manager.pSamplers[static_cast<u32>(index) < manager.samplerCount ? index : 0];
        isWrong = sampler.references == 0;
        if (!isWrong && --sampler.references == 0) isWrong = --manager.usedSamplerCount < 0;
    }
    if (isWrong) calls.sampler_pool_check(&manager);
    calls.unlock_mutex(&manager.samplerMutex);
    id = kNone;
}

void ReleaseView(RenderManager& manager, s32 id) {
    if (id == kNone) return;
    RegisteredTexture& texture = manager.GetTexture(id);
    if (__atomic_fetch_sub(&texture.references, 1, __ATOMIC_ACQ_REL) != 1) return;
    __atomic_fetch_sub(&manager.registeredCount, 1, __ATOMIC_ACQ_REL);
    const engine::Calls& calls = engine::GetCalls();
    calls.lock_mutex(&manager.textureMutex);
    manager.releasedTextures[manager.releasedList < 2 ? manager.releasedList : 0].Add(&texture);
    calls.unlock_mutex(&manager.textureMutex);
}

}  // namespace

Sampler::Sampler(bool showsDefault) {
    constexpr u8 kLinear = 1;
    constexpr u8 kLinearMip = 2;
    constexpr u8 kClamp = 7;
    constexpr u8 kChannels[4] = {2, 3, 4, 5};
    m_Sampler.viewId = kNone;
    m_Sampler.viewFlags = 0x100;
    m_Sampler.unkCC = 1.0f;
    m_Sampler.maxLod = 15.0f;
    m_Sampler.minFilter = m_Sampler.magFilter = kLinear;
    m_Sampler.mipFilter = kLinearMip;
    m_Sampler.wrapU = m_Sampler.wrapV = m_Sampler.wrapW = kClamp;
    m_Sampler.reservedE2[0] = m_Sampler.reservedE2[1] = 1;
    for (s32 i = 0; i < 4; ++i) m_Sampler.swizzle[i] = kChannels[i];
    m_Sampler.dirty = 0xff;
    m_Sampler.samplerId = kNone;
    if (showsDefault) engine::GetCalls().texture_sampler_show_default(&m_Sampler);
}

Sampler::~Sampler() {
    RenderManager& manager = GetRenderManager();
    ReleaseSampler(manager, m_Sampler.samplerId);
    ReleaseView(manager, m_Sampler.viewId);
}

void Sampler::Set(void* pSource) { engine::GetCalls().texture_sampler_set(&m_Sampler, pSource); }

void Sampler::SetNearest() { m_Sampler.SetFilter(0, 0, m_Sampler.mipFilter); }

bool Sampler::Bind(DrawHolder& holder, const ShaderProgram& program, u32 slot) { return BindTexture(holder, program, slot, Get()); }

}  // namespace agl::record
