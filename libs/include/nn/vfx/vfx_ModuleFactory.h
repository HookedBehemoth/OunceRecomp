#pragma once

#include <string_view>

#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_ModuleResource.h"

namespace nn::vfx {

/// The module resource types known to nn::vfx (f_8087d9f0, f_8087d0b0, f_8087cab0).
enum class ModuleKind : u64 {
    Wind = 0x11222c7d4e925cb9,
    Physics = 0x1b8422e5e27fa8d0,
    EmissionDistanceBased = 0x219e7631565eba98,
    RandomEmissionPosition = 0x22a5378f24599759,
    PositionAddon = 0x2b8836ff479e3771,
    RandomPosition = 0x2dd50f60a9abeccc,
    Fluctuation = 0x33ae232530dd08c3,
    EmitterShapeBoxSurface = 0x3d3d890217266970,
    Gravity = 0x405aae24d2dfd8f6,
    Random2 = 0x47b305f263735863,
    Lifetime = 0x4a4ffd72046d5cbc,
    CurlNoise = 0x4c638ccd5eb30fc3,
    EmitterShapeCylinder = 0x50a4f4964493e6b3,
    EmitterShapeSphereFill = 0x50c44e2a5fbfa32c,
    EmitterEvent = 0x59e13f4211f60d0f,
    SimpleCollision = 0x70c8d12622b6f593,
    EmitterShapeBoxFill = 0x7269e89d28751fdd,
    FadeIn = 0x7ba960684b0cdee7,
    EmitterDivide64 = 0x87e6de52c5f710cf,
    Randomness = 0x907eff89e9500f3d,
    EmitterShapeDisc = 0x930f3d6f92fd443f,
    EmitterShapeSphere = 0x93296345e60228c8,
    EmitterShapeCircleFill = 0x9bdf2ec70b0fa1d1,
    EmitterDivide16 = 0x9e900252014a05de,
    EmitterShapeBox = 0xaa01da3a517f7b54,
    InheritVelocity = 0xab0ee59ed96d2ba3,
    Spin = 0xaf652da5133eac15,
    Noop = 0xb279c2c6a2f7fcd8,
    EmitterShapePoint = 0xb601a23f278390cf,
    EmitterMatrixPerParticle = 0xbd853ea11e70222a,
    VelocityDelta = 0xc2c9da3819ab34fd,
    EmissionTimeBased = 0xcd0b0290fe6ea2da,
    EmissionTimeBased2 = 0xd149f85442b3be5f,
    EmitterShapeCircle = 0xd1791ae4e93b5d91,
    EmitterDivideCircle = 0xd4fb8e94c8d9b8b3,
    Converge = 0xdd9f04040724b6a4,
    EmitterDivide32 = 0xee0ed1dd361ad654,
    EmitterShapeLine = 0xf0e0053b8cd4a575,
    StartingVelocity = 0xf4d26ab56304f181,
};

enum class DrawModuleKind : u64 {
    Default = 0x1d883cc72eced4b8,
};

/// Default ModuleFactory (nn::vfx::DefaultModuleFactory): creates ModuleResource, RendererModuleResource, and
/// DrawModuleResource instances from effect-file type IDs.
class DefaultModuleFactory : public ModuleFactory {
public:
    bool IsModule(const char* pName) override;
    ModuleResource* CreateModule(InitContext* pContext, const char* pName, EmitterOwner* pOwner,
                                 SystemGpuInfo* pGpuInfo, std::string_view name) override;
    bool IsRenderer(const char* pName) override;
    RendererModuleResource* CreateRenderer(InitContext* pContext, const char* pName, SystemGpuInfo* pGpuInfo,
                                           std::string_view name) override;
    bool IsDrawModule(const char* pName) override;
    DrawModuleResource* CreateDrawModule(InitContext* pContext, const char* pName, SystemGpuInfo* pGpuInfo,
                                         std::string_view name) override;
};

}  // namespace nn::vfx
