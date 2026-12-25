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

/// NVN's min filters (NVNminFilter) and mag filters (NVNmagFilter)
constexpr u32 kNvnMin_Nearest = 0;
constexpr u32 kNvnMin_Linear = 1;
constexpr u32 kNvnMin_NearestMipmapNearest = 2;
constexpr u32 kNvnMin_LinearMipmapNearest = 3;
constexpr u32 kNvnMin_NearestMipmapLinear = 4;
constexpr u32 kNvnMin_LinearMipmapLinear = 5;
constexpr u32 kNvnMag_Nearest = 0;
constexpr u32 kNvnMag_Linear = 1;

constexpr usize kBorderColorFloats = 4;

[[noreturn]] void UnexpectedFilter() {
    engine::Fatal("gfx: FillSamplerBuilder: a filter mode out of nn::gfx's");   // nn::detail::UnexpectedDefaultImpl
    __builtin_unreachable();
}

}  // namespace

// gfx_sampler_builder_fill
void FillSamplerBuilder(NvnSamplerBuilderObject* pBuilder, const SamplerInfo& info) {
    ResourceBackend& gfx = GetResourceBackend();
    gfx.SamplerBuilderSetDefaults(pBuilder);
    const u32 mode = info.filterMode;
    const u32 mip = (mode >> kMipShift) & kFilterBits;
    u32 minFilter;
    switch ((mode >> kMinShift) & kFilterBits) {
    case kFilterPoint:
        minFilter = mip == kFilterPoint ? kNvnMin_NearestMipmapNearest : mip == kFilterLinear ? kNvnMin_NearestMipmapLinear : kNvnMin_Nearest;
        break;
    case kFilterLinear:
        minFilter = mip == kFilterPoint ? kNvnMin_LinearMipmapNearest : mip == kFilterLinear ? kNvnMin_LinearMipmapLinear : kNvnMin_Linear;
        break;
    default:
        UnexpectedFilter();
    }
    u32 magFilter;
    switch ((mode >> kMagShift) & kFilterBits) {
    case kFilterPoint: magFilter = kNvnMag_Nearest; break;
    case kFilterLinear: magFilter = kNvnMag_Linear; break;
    default: UnexpectedFilter();
    }
    gfx.SamplerBuilderSetMinMagFilter(pBuilder, minFilter, magFilter);
    gfx.SamplerBuilderSetWrapMode(pBuilder, engine::pGfxAddressModes[info.addressU], engine::pGfxAddressModes[info.addressV],
                                  engine::pGfxAddressModes[info.addressW]);
    gfx.SamplerBuilderSetLodClamp(pBuilder, info.minLod, info.maxLod);
    gfx.SamplerBuilderSetLodBias(pBuilder, info.lodBias);
    gfx.SamplerBuilderSetCompare(pBuilder, (info.filterMode >> kFilterMode_CompareShift) & 1u,
                                 engine::pGfxComparisonFunctions[info.compareFunction]);
    gfx.SamplerBuilderSetBorderColor(pBuilder, &engine::pGfxBorderColors[info.borderColor * kBorderColorFloats]);
    if ((info.filterMode & kFilterMode_Anisotropic) != 0) {
        gfx.SamplerBuilderSetMaxAnisotropy(pBuilder, static_cast<f32>(info.maxAnisotropy));
    }
    gfx.SamplerBuilderSetReductionFilter(pBuilder, engine::pGfxReductionFilters[(info.filterMode >> kFilterMode_ReductionShift) & kFilterBits]);
}

// gfx_sampler_initialize
void SamplerImpl::Initialize(Device* pDevice, const SamplerInfo& info) {
    NvnSamplerBuilderObject builder = {};
    ResourceBackend& gfx = GetResourceBackend();
    gfx.SamplerBuilderSetDevice(&builder, pDevice->pNvnDevice);
    FillSamplerBuilder(&builder, info);
    m_pNvnSampler = &m_NvnSampler;
    // (the result not looked at, as the game does not)
    gfx.SamplerInitialize(m_pNvnSampler, &builder);
    m_Flags = m_Flags & ~SamplerFlag::Attached;
    m_State = State_Initialized;
}

// gfx_sampler_finalize
void SamplerImpl::Finalize(Device*) {
    GetResourceBackend().SamplerFinalize(m_pNvnSampler);
    m_pNvnSampler = nullptr;
    m_State = 0;
}

}  // namespace nn::gfx
