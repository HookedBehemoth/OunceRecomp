#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"

#include "agl/agl_TextureSampling.h"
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

void ReferenceSampler(RenderManager& manager, s16 id) {
    const engine::Calls& calls = engine::GetCalls();
    calls.lock_mutex(&manager.samplerMutex);
    const u32 index = static_cast<u32>(id - manager.firstSamplerId);
    RegisteredSampler& sampler = manager.pSamplers[index < manager.samplerCount ? index : 0];
    if (sampler.references++ == 0) calls.sampler_pool_check(&manager);
    calls.unlock_mutex(&manager.samplerMutex);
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
    if (showsDefault) reinterpret_cast<TextureSamplerData&>(m_Sampler).ShowDefault();
}

Sampler::Sampler(const TextureSamplerData& other) {
    m_Sampler.viewId = kNone;
    m_Sampler.samplerId = kNone;
    CopySampler(reinterpret_cast<TextureSamplerData&>(m_Sampler), other);
}

Sampler::~Sampler() {
    RenderManager& manager = GetRenderManager();
    ReleaseSampler(manager, m_Sampler.samplerId);
    ReleaseView(manager, m_Sampler.viewId);
}

void Sampler::Set(void* pSource) {
    reinterpret_cast<TextureSamplerData&>(m_Sampler).Show(*static_cast<const RegisteredTextureData*>(pSource));
}

void Sampler::SetNearestMin() { m_Sampler.SetFilter(0, m_Sampler.magFilter, m_Sampler.mipFilter); }

void Sampler::SetNearestAll() { m_Sampler.SetFilter(0, 0, 0); }

void Sampler::SetNearest() { m_Sampler.SetFilter(0, 0, m_Sampler.mipFilter); }

bool Sampler::Bind(DrawHolder& holder, const ShaderProgram& program, u32 slot) { return BindTexture(holder, program, slot, Get()); }

Image::Image(const RegisteredTextureData& texture, u32 level, u32 layer) {
    constexpr u32 kAllDirty = 0xff;
    m_Image.maxLevels = 1;
    m_Image.dirty = kAllDirty;
    m_Image.Show(texture, level, layer);
}

Image::~Image() { ReleaseView(GetRenderManager(), m_Image.textureId); }

void BindImage(DrawHolder& holder, const ShaderProgram& program, TextureImage& image) {
    ResolveProgram(program.state.lock, program);
    agl::BindImage(holder, image, program.pSlots50[0].location, 0);
}

void CopySampler(TextureSamplerData& sampler, const TextureSamplerData& other) {
    constexpr u32 kAllDirty = 0x7fffffff;
    sampler.RegisteredTextureData::Show(other);
    sampler.desc = other.desc;
    for (s32 i = 0; i < 4; ++i) sampler.viewSwizzle[i] = other.viewSwizzle[i];
    sampler.dirty = kAllDirty;
    sampler.flags = other.flags;
    ReleaseSampler(GetRenderManager(), sampler.samplerId);
    sampler.samplerId = other.samplerId;
    if (sampler.samplerId != kNone) ReferenceSampler(GetRenderManager(), sampler.samplerId);
}

}  // namespace agl::record
