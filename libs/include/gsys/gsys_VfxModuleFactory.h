#pragma once

#include <string_view>

#include "nn/vfx/vfx_ModuleFactory.h"

namespace gsys {

/// Custom module resource types registered by gsys::VfxModuleFactory (f_8087d550).
enum class CustomModuleKind : u64 {
    Custom0 = 0xac82fd1516ec86c5,
    Custom1 = 0x7febff16906f1133,
    Custom2 = 0x82382207163bfb74,
    Custom3 = 0x8bde7bc7b6631bcd,
    Custom4 = 0x7f808217a09eea4b,
    Custom5 = 0xb801980e60abac20,
};

/// Custom renderer resource types registered by gsys::VfxModuleFactory (f_8087cbf0).
enum class CustomRendererKind : u64 {
    Light = 0x3c2912ad361707e6,
    Volume = 0x1289b0bedd097f91,
    RadialBlur = 0x2022e21131631201,
    Custom3 = 0xe948c437bff93d63,
    Custom4 = 0x35db81ac5d6d8ecf,
};

/// Custom draw-module resource type registered by gsys::VfxModuleFactory (f_8087c970).
enum class CustomDrawModuleKind : u64 {
    Custom0 = 0x6e02e8b8211755df,
};

/// gsys::VfxModuleFactory (f_8087d550, f_8087cbf0, f_8087c970): extends nn::vfx::DefaultModuleFactory
/// with gsys-specific EffectCustomModule, renderer, and draw-module resources.
class VfxModuleFactory final : public nn::vfx::DefaultModuleFactory {
public:
    bool IsModule(const char* pName) override;
    nn::vfx::ModuleResource* CreateModule(nn::vfx::InitContext* pContext, const char* pName,
                                          nn::vfx::EmitterOwner* pOwner, nn::vfx::SystemGpuInfo* pGpuInfo,
                                          std::string_view name) override;
    bool IsRenderer(const char* pName) override;
    nn::vfx::RendererModuleResource* CreateRenderer(nn::vfx::InitContext* pContext, const char* pName,
                                                    nn::vfx::SystemGpuInfo* pGpuInfo, std::string_view name) override;
    bool IsDrawModule(const char* pName) override;
    nn::vfx::DrawModuleResource* CreateDrawModule(nn::vfx::InitContext* pContext, const char* pName,
                                                  nn::vfx::SystemGpuInfo* pGpuInfo, std::string_view name) override;
};

}  // namespace gsys
