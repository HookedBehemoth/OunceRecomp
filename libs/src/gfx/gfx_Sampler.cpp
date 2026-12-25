#include "nn/gfx/gfx_Texture.h"

#include <cstring>

#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/gfx/gfx_Device.h"
#include "nn/gfx/gfx_StateInfo.h"

namespace nn::gfx {

namespace {

/// SamplerInfo::filterMode's fields
constexpr u32 kMipShift = 0;      // 0: none, 1: point, 2: linear
constexpr u32 kMagShift = 2;      // 1: point, 2: linear
constexpr u32 kMinShift = 4;      // 1: point, 2: linear
constexpr u32 kFilterBits = 3;
constexpr u32 kFilterPoint = 1;
constexpr u32 kFilterLinear = 2;
constexpr u16 kFilterMode_Anisotropic = 1u << 6;
constexpr u32 kFilterMode_CompareShift = 7;
constexpr u32 kFilterMode_ReductionShift = 8;

constexpr usize kBorderColorFloats = 4;

[[noreturn]] void UnexpectedFilter() {
    engine::Fatal("gfx: MakeSamplerState: a filter mode out of nn::gfx's");   // nn::detail::UnexpectedDefaultImpl
    __builtin_unreachable();
}

MinFilter GetMinFilter(u32 mode) {
    const u32 mip = (mode >> kMipShift) & kFilterBits;
    switch ((mode >> kMinShift) & kFilterBits) {
    case kFilterPoint:
        return mip == kFilterPoint ? MinFilter::NearestMipmapNearest : mip == kFilterLinear ? MinFilter::NearestMipmapLinear : MinFilter::Nearest;
    case kFilterLinear:
        return mip == kFilterPoint ? MinFilter::LinearMipmapNearest : mip == kFilterLinear ? MinFilter::LinearMipmapLinear : MinFilter::Linear;
    default: UnexpectedFilter();
    }
}

MagFilter GetMagFilter(u32 mode) {
    switch ((mode >> kMagShift) & kFilterBits) {
    case kFilterPoint: return MagFilter::Nearest;
    case kFilterLinear: return MagFilter::Linear;
    default: UnexpectedFilter();
    }
}

/// The sampler of an info (gfx_sampler_builder_fill)
SamplerState MakeSamplerState(const SamplerInfo& info) {
    const u32 mode = info.filterMode;
    SamplerState state;
    state.minFilter = GetMinFilter(mode);
    state.magFilter = GetMagFilter(mode);
    state.wrap[0] = static_cast<WrapMode>(engine::pGfxAddressModes[info.addressU]);
    state.wrap[1] = static_cast<WrapMode>(engine::pGfxAddressModes[info.addressV]);
    state.wrap[2] = static_cast<WrapMode>(engine::pGfxAddressModes[info.addressW]);
    state.minLod = info.minLod;
    state.maxLod = info.maxLod;
    state.lodBias = info.lodBias;
    state.isComparing = ((mode >> kFilterMode_CompareShift) & 1u) != 0;
    state.compareFunc = static_cast<CompareFunc>(engine::pGfxComparisonFunctions[info.compareFunction]);
    std::memcpy(state.borderColor, &engine::pGfxBorderColors[info.borderColor * kBorderColorFloats], sizeof(state.borderColor));
    if ((mode & kFilterMode_Anisotropic) != 0) state.maxAnisotropy = static_cast<f32>(info.maxAnisotropy);
    state.reduction = static_cast<SamplerReduction>(engine::pGfxReductionFilters[(mode >> kFilterMode_ReductionShift) & kFilterBits]);
    return state;
}

}  // namespace

// gfx_sampler_initialize
void SamplerImpl::Initialize(Device*, const SamplerInfo& info) {
    m_Sampler.state = MakeSamplerState(info);
    m_pSampler = &m_Sampler.state;
    m_Flags = m_Flags & ~SamplerFlag::Attached;
    m_State = State_Initialized;
}

// gfx_sampler_finalize
void SamplerImpl::Finalize(Device*) {
    m_pSampler = nullptr;
    m_State = 0;
}

}  // namespace nn::gfx
