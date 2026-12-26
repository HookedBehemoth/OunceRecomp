// The volume renderer: an area of the fluid (the 2D volume fog). Its values are read here (fluid_area_param_init);
// the game's own area code registers the area with the fluid, interpolates it and gives it back
#include "gsys/gsys_VfxVolumeRenderer.h"

#include <algorithm>
#include <bit>
#include <iterator>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

#include "gsys/gsys_Env.h"
#include "gsys/gsys_FluidArea.h"
#include "gsys/gsys_GameScene.h"
#include "gsys/gsys_VfxCallback.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Math.h"
#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_Resource.h"
#include "nn/vfx/vfx_System.h"
#include "../vfx/vfx_RendererResources.h"

namespace gsys {
namespace {

// The resource (f_808807d0): the base resource's data, owner and variations' indexes, and the draw pass;
// DEVIATION(vfx-volume-no-draw-modules)
// the states, variations and mesh it also sets up are for a draw the area does not need, and libs makes no draw
// modules for it. libs' draw code reads it as a MeshResource (vfx_RendererResources.h)
class VolumeResource final : public nn::vfx::MeshResource {
public:
    using nn::vfx::RendererResource::Init;
    bool Init(const char* pName, nn::vfx::RendererResourceInitInfo& info) override {
        const auto& data = *reinterpret_cast<const nn::vfx::RendererData*>(pName);
        std::fill(std::begin(variationIndex), std::end(variationIndex), static_cast<s8>(-1));
        for (s32 i = 0; i < data.variations.count; ++i) {
            const char* pNumber = data.variations.ppNames[i] + 1;   // after the "_"
            const u64 index = std::strtoul(pNumber, nullptr, 10);
            if (index < std::size(variationIndex)) variationIndex[index] = static_cast<s8>(i);
        }
        pData = &data;
        pOwner = info.pOwner;
        FindInt(&pDrawPass, "DrawPass/DrawPass");
        if (pDrawPass == nullptr) pDrawPass = &kNoDrawPass;
        SetSetUp(true);
        return true;
    }
    std::string_view GetName() const override { return pData->pTypeName; }
    nn::vfx::EmitterOwner* GetOwner() const override { return pOwner; }
    nn::vfx::AlignedSize GetRendererSize() override;
    nn::vfx::Renderer* CreateRenderer(nn::vfx::RendererCreateInfo& info) override;

    // The texture of a sampler of the file's record ("NnVfx3SamplerTexture<n>"): its number, then the set's file's
    // texture of that number (f_80882bb0, f_80882d80). Null: none
    const nn::vfx::TextureResource* FindSamplerTexture(s32 index) const {
        char name[0x80];
        std::snprintf(name, sizeof(name), "NnVfx3SamplerTexture%d", index);
        const nn::vfx::NameTable& table = pData->textures;
        const s32 found = table.Find(name);
        if (found < 0 || GetOwner() == nullptr) return nullptr;
        const u64 id = std::strtoull(table.GetValue<const char*>(found), nullptr, 10);
        return nn::vfx::FindTexture(*GetOwner(), id);
    }

private:
    static constexpr s32 kNoDrawPass = 0;       // when the file has none (the game would read null)
};

// The renderer (vtable g_84b3f0a0, fluid_area_ctor): from +0x1c8 the fluid's record of the area, then what the area
// is interpolated by. The game's area functions read it at these offsets
class VolumeRenderer final : public nn::vfx::Renderer {
public:
    bool OnStart(nn::vfx::RendererStartInfo&) override {   // fluid_area_param_init
        ReadArea();
        return true;
    }
    void OnCalc(f32, nn::vfx::RendererCalcInfo&) override { CalcArea(); }                        // fluid_area_calc
    void OnFinalize(const nn::vfx::ModuleDestroyInfo&) override { UnregisterFluidArea(this); }   // gsys::UnregisterFluidArea
    bool OnParticleInit(nn::vfx::ParticleAccessor&, nn::vfx::ParticleInitInfo&) override { return true; }   // f_80c97390
    void OnParticleKill(nn::vfx::ParticleAccessor&, nn::vfx::ParticleKillInfo& info) override {   // f_82bed010
        info.userData = 0;
    }
    bool HasStartEvent() const override { return true; }          // f_82bed020
    bool HasCalcEvent() const override { return true; }           // f_82bed030
    bool HasParticleInitEvent() const override { return true; }   // f_82bed040
    bool HasParticleCalcEvent() const override { return true; }   // f_82bed050
    bool HasParticleKillEvent() const override { return true; }   // f_82bed060

private:
    enum class Kind : u8 { Float, Float2, Float3, Int, Bool };
    struct Value {
        const char* pName;
        u16 offset;   // in the area's record
        Kind kind;
    };

    u8* Record() { return reinterpret_cast<u8*>(&m_Area); }
    template <typename T>
    void Put(u32 offset, const T& value) {
        std::memcpy(Record() + offset, &value, sizeof(T));
    }
    // A value of the renderer's channels ("<emitter>/VolumeRenderer/<name>"); left as it is when there is none
    void Read(const Value& value);
    void ReadArea();
    /// The area registered at its first calc after the start's, and its values by the camera's way along the
    /// interpolation's axis
    void CalcArea();
    f32 CalcRatio() const;

    u8 m_Reserved1a0[0x20] = {};
    const void* m_pResourceValue = nullptr;    // +0x1c0: the game's resource +0x68, for its draw (not used)
    FluidArea m_Area{};                        // +0x1c8
    u8 m_IsCalcSkipped = 0;                    // +0x3e8: the first calc after the start does nothing
    u8 m_IsRegistered = 0;                     // +0x3e9: with the fluid
    u8 m_IsInterpolated = 0;                   // +0x3ea: EnableInterpolation
    u8 m_Reserved3eb = 0;
    nn::util::Float3 m_InterpolationBase{};    // +0x3ec
    nn::util::Float3 m_InterpolationDir{};     // +0x3f8
    f32 m_InterpolationDistance = 0.0f;        // +0x404
    f32 m_TargetSigmaE = 0.0f;                 // +0x408: the values at the end of the interpolation (> 0)
    f32 m_TargetScaleTexture0 = 0.0f;          // +0x40c
    f32 m_TargetIntensityTexture2 = 0.0f;      // +0x410
    f32 m_SigmaE = 0.0f;                       // +0x414: and at its start
    nn::util::Float2 m_ScaleTexture0{};        // +0x418
    f32 m_IntensityTexture2 = 0.0f;            // +0x420
    u8 m_Reserved424[4] = {};

    friend struct VolumeRendererLayout;
};

struct VolumeRendererLayout {
    static_assert(NN_OFFSETOF(VolumeRenderer, m_pResourceValue) == 0x1c0);
    static_assert(NN_OFFSETOF(VolumeRenderer, m_Area) == 0x1c8);
    static_assert(NN_OFFSETOF(VolumeRenderer, m_IsCalcSkipped) == 0x3e8);
    static_assert(NN_OFFSETOF(VolumeRenderer, m_InterpolationBase) == 0x3ec);
    static_assert(NN_OFFSETOF(VolumeRenderer, m_InterpolationDistance) == 0x404);
    static_assert(NN_OFFSETOF(VolumeRenderer, m_SigmaE) == 0x414);
    static_assert(NN_OFFSETOF(VolumeRenderer, m_IntensityTexture2) == 0x420);
    static_assert(sizeof(VolumeRenderer) == 0x428);
};

void VolumeRenderer::Read(const Value& value) {
    switch (value.kind) {
        case Kind::Float: {
            const f32* pValue = nullptr;
            if (FindFloat(&pValue, value.pName) == nn::vfx::FindResult::Found) Put(value.offset, *pValue);
            break;
        }
        case Kind::Float2: {
            const nn::util::Float2* pValue = nullptr;
            if (FindFloat2(&pValue, value.pName) == nn::vfx::FindResult::Found) Put(value.offset, *pValue);
            break;
        }
        case Kind::Float3: {
            const nn::util::Float3* pValue = nullptr;
            if (FindFloat3(&pValue, value.pName) == nn::vfx::FindResult::Found) Put(value.offset, *pValue);
            break;
        }
        case Kind::Int: {
            const s32* pValue = nullptr;
            if (FindInt(&pValue, value.pName) == nn::vfx::FindResult::Found) Put(value.offset, *pValue);
            break;
        }
        case Kind::Bool: {
            const u8* pValue = nullptr;
            if (FindBool(&pValue, value.pName) == nn::vfx::FindResult::Found) Put(value.offset, *pValue);
            break;
        }
    }
}

f32 VolumeRenderer::CalcRatio() const {
    using nn::util::math::fma;
    constexpr f32 kMinSquare = 1e-06f;
    const nn::util::Float3& dir = m_InterpolationDir;
    const f32 square = fma(dir.z, dir.z, fma(dir.y, dir.y, dir.x * dir.x));
    if (!(square > kMinSquare) || !(m_InterpolationDistance > 0.0f)) return 0.0f;
    const f32* pEye = s_pVfxGsys->cameraEye;
    const f32 along = fma(pEye[2] - m_InterpolationBase.z, dir.z,
                          fma(pEye[1] - m_InterpolationBase.y, dir.y, (pEye[0] - m_InterpolationBase.x) * dir.x)) /
                      nn::util::math::sqrt(square);
    if (along <= 0.0f) return 0.0f;
    return along >= m_InterpolationDistance ? 1.0f : along / m_InterpolationDistance;
}

void VolumeRenderer::CalcArea() {
    const RmScene* pScene = s_pEnvPlayer->pScene;
    if (pScene == nullptr || pScene->pFluid == nullptr) return;
    EnvFluid& fluid = *pScene->pFluid;
    if (m_IsCalcSkipped == 1) {
        m_IsCalcSkipped = 0;
        return;
    }
    if ((m_IsRegistered & 1) == 0) {
        fluid.RegisterArea(m_Area);
        nn::os::AtomicRef<u32>(fluid.registeredAreaCount).fetch_add(1, nn::os::MemoryOrder_Relaxed);
        m_IsRegistered = 1;
    }
    if (m_IsInterpolated != 1) return;
    const u32 index = static_cast<u32>(m_Area.priority);
    FluidArea& area = fluid.areas[index < EnvFluid::AreaCount ? index : 0u];
    const f32 ratio = CalcRatio();
    const auto getEnd = [](f32 target, f32 start) { return target <= 0.0f ? start : target; };
    const auto interpolate = [&](f32 start, f32 end) { return nn::util::math::fma(end - start, ratio, start); };
    const f32 scale = getEnd(m_TargetScaleTexture0, m_ScaleTexture0.x);   // (for both axes)
    area.sigmaE = interpolate(m_SigmaE, getEnd(m_TargetSigmaE, m_SigmaE));
    area.textures[0].scale.x = interpolate(m_ScaleTexture0.x, scale);
    area.textures[0].scale.y = interpolate(m_ScaleTexture0.y, scale);
    area.textures[2].intensity = interpolate(m_IntensityTexture2, getEnd(m_TargetIntensityTexture2, m_IntensityTexture2));
}

// fluid_area_param_init: the defaults, the three textures, then the area's values
void VolumeRenderer::ReadArea() {
    FluidArea& area = m_Area;
    area.mainLightIntensity = 1.0f;
    area.viewCorrectionFactor = 0.0f;
    area.invDensityCorrection = 10.0f;
    area.maxAlpha = 1.0f;
    area.sigmaE = 1.0f;
    area.scatterAnisotropy = 0.0f;
    area.fluidHeight = 1.0f;
    area.probeIntensity = 1.0f;
    area.probeLuminanceMin = 0.0f;
    area.dynamicLightIntensity = 1.0f;
    area.edgeDecrease = 0.25f;
    area.densityBoostRatio = 0.0f;
    area.volumeLevelAdd = 0.5f;
    // FootStepRadiusMult, FootStepIntensity, FootStepRadius, FootStepFrame, ShootableIntensity, ShootableRadius,
    // ShootableFrame, WeaponIntensity, WeaponRadius, WeaponFrame
    constexpr f32 kForceDefaults[] = {1.0f, 0.2f, 0.3f, 5.0f, 1.0f, 1.0f, 2.0f, 10.0f, 1.0f, 1.0f};
    for (u32 i = 0; i < std::size(kForceDefaults); ++i) Put(0x34 + i * 4, kForceDefaults[i]);
    area.baseColor = {};
    area.emission = {};
    for (FluidAreaTexture& texture : area.textures) {
        texture = {};
        texture.period = 1.0f;
        texture.phaseDiff = 1.0f;
    }
    area.priority = 0;
    area.highQuality = 0;
    area.drawModeThin = 0;
    area.enableVolumeRender = 1;
    area.isRegistered = 1;
    area.enableForceY = 0;
    area.flowMapIndoorAttenuation = 0;
    area.innerRoomFix = 0;
    area.preCalc = 1;
    area.forcedY = 0.0f;
    area.worldWindMultiplier = 1.0f;
    area.forceCalc = 0.0f;
    area.overwriteCameraRadius = 0;
    area.cameraRadius = 2.0f;
    area.enableResetOnSwitch = 0;

    const auto& resource = static_cast<const VolumeResource&>(*GetResource());
    for (s32 i = 0; i < 3; ++i) {
        FluidAreaTexture& texture = area.textures[i];
        texture.pTexture = const_cast<nn::vfx::TextureResource*>(resource.FindSamplerTexture(i));
        const u16 base = static_cast<u16>(NN_OFFSETOF(FluidArea, textures) + i * sizeof(FluidAreaTexture));
        const auto read = [&](const char* pFormat, u16 offset, Kind kind) {
            char name[0x40];
            std::snprintf(name, sizeof(name), pFormat, i);
            Read({name, static_cast<u16>(base + offset), kind});
        };
        read("IntensityTexture%d", 0x0c, Kind::Float);
        read("ScrollInitTexture%d", 0x18, Kind::Float2);
        read("ScrollAddTexture%d", 0x10, Kind::Float2);
        read("ScaleTexture%d", 0x20, Kind::Float2);
        read("PeriodTexture%d", 0x28, Kind::Float);
        texture.phaseA = 0.0f;
        read("InitPhaseTexture%d", 0x34, Kind::Float);
        read("PhaseDiffTexture%d", 0x2c, Kind::Float);
        read("StandardTexture%d", 0x38, Kind::Float);
    }

    const f32* pDensityCorrection = nullptr;
    const f32 densityCorrection = FindFloat(&pDensityCorrection, "DensityCorrection") == nn::vfx::FindResult::Found
                                      ? *pDensityCorrection + 1e-5f
                                      : std::bit_cast<f32>(0x3dccd20bu);   // 0.1 + 1e-5
    area.invDensityCorrection = 1.0f / densityCorrection;

    static constexpr Value kValues[] = {
        {"BaseColor", 0x5c, Kind::Float3},
        {"Emission", 0x68, Kind::Float3},
        {"MaxAlpha", 0x0c, Kind::Float},
        {"SigmaE", 0x10, Kind::Float},
        {"ScatterAnisotropy", 0x14, Kind::Float},
        {"FluidHeight", 0x18, Kind::Float},
        {"MainLightIntensity", 0x00, Kind::Float},
        {"ViewCorrectionFactor", 0x04, Kind::Float},
        {"ProbeIntensity", 0x1c, Kind::Float},
        {"ProbeLuminanceMin", 0x20, Kind::Float},
        {"DynamicLightIntensity", 0x24, Kind::Float},
        {"EdgeDecrease", 0x28, Kind::Float},
        {"FootStepRadiusMult", 0x34, Kind::Float},
        {"FootStepIntensity", 0x38, Kind::Float},
        {"FootStepRadius", 0x3c, Kind::Float},
        {"FootStepFrame", 0x40, Kind::Float},
        {"ShootableIntensity", 0x44, Kind::Float},
        {"ShootableRadius", 0x48, Kind::Float},
        {"ShootableFrame", 0x4c, Kind::Float},
        {"WeaponIntensity", 0x50, Kind::Float},
        {"WeaponRadius", 0x54, Kind::Float},
        {"WeaponFrame", 0x58, Kind::Float},
        {"DensityBoostRatio", 0x2c, Kind::Float},
        {"VolumeLevelAdd", 0x30, Kind::Float},
        {"EnableVolumeRender", 0x1fe, Kind::Bool},
        {"Priority", 0x1f8, Kind::Int},
        {"EnableForceY", 0x200, Kind::Bool},
        {"ForcedY", 0x204, Kind::Float},
        {"WorldWindMultiplier", 0x208, Kind::Float},
        {"HighQuality", 0x1fc, Kind::Bool},
        {"DrawModeThin", 0x1fd, Kind::Bool},
        {"InnerRoomFix", 0x202, Kind::Bool},
        {"EnableResetOnSwitch", 0x218, Kind::Bool},
        {"PreCalc", 0x203, Kind::Bool},
        {"ForceCalc", 0x20c, Kind::Float},
        {"OverwriteCameraRadius", 0x210, Kind::Bool},
        {"CameraRadius", 0x214, Kind::Float},
        {"FlowMapIndoorAttenuation", 0x201, Kind::Bool},
    };
    for (const Value& value : kValues) Read(value);

    const u8* pIsInterpolated = nullptr;
    if (FindBool(&pIsInterpolated, "EnableInterpolation") == nn::vfx::FindResult::Found) {
        m_IsInterpolated = *pIsInterpolated;
    }
    const nn::util::Float3* pFloat3 = nullptr;
    if (FindFloat3(&pFloat3, "InterpolationBasePosition") == nn::vfx::FindResult::Found) m_InterpolationBase = *pFloat3;
    if (FindFloat3(&pFloat3, "InterpolationVectorDir") == nn::vfx::FindResult::Found) m_InterpolationDir = *pFloat3;
    const f32* pFloat = nullptr;
    if (FindFloat(&pFloat, "InterpolationDistance") == nn::vfx::FindResult::Found) m_InterpolationDistance = *pFloat;
    m_SigmaE = area.sigmaE;
    if (FindFloat(&pFloat, "TargetSigmaE") == nn::vfx::FindResult::Found) m_TargetSigmaE = *pFloat;
    m_ScaleTexture0 = area.textures[0].scale;
    if (FindFloat(&pFloat, "TargetScaleTexture0") == nn::vfx::FindResult::Found) m_TargetScaleTexture0 = *pFloat;
    m_IntensityTexture2 = area.textures[2].intensity;
    if (FindFloat(&pFloat, "TargetIntensityTexture2") == nn::vfx::FindResult::Found) {
        m_TargetIntensityTexture2 = *pFloat;
    }
    m_IsCalcSkipped = 1;
    m_IsRegistered = 0;
}

nn::vfx::AlignedSize VolumeResource::GetRendererSize() { return {sizeof(VolumeRenderer), 8}; }

// In the emitter's memory, else from the sets' heap (f_80c31f50's pattern)
nn::vfx::Renderer* VolumeResource::CreateRenderer(nn::vfx::RendererCreateInfo& info) {
    void* pMemory = nullptr;
    if (info.pAllocator != nullptr) {
        const nn::vfx::AlignedSize size = GetRendererSize();
        pMemory = info.pAllocator->Allocate(size.size, size.alignment);
    } else {
        pMemory = info.pContext->GetHostSetHeap()->Allocate(sizeof(VolumeRenderer), 8);
    }
    if (pMemory == nullptr) return nullptr;
    std::memset(pMemory, 0, sizeof(VolumeRenderer));
    VolumeRenderer* pRenderer = std::construct_at(static_cast<VolumeRenderer*>(pMemory));
    return pRenderer->Init(*this, info) ? pRenderer : nullptr;
}

}  // namespace

nn::vfx::RendererResource* CreateVfxVolumeResource(nn::vfx::InitContext* pContext) {
    if (pContext == nullptr || pContext->GetHostHeap() == nullptr) return nullptr;
    void* pMemory = pContext->GetHostHeap()->Allocate(sizeof(VolumeResource), alignof(VolumeResource));
    return pMemory != nullptr ? std::construct_at(static_cast<VolumeResource*>(pMemory)) : nullptr;
}

}  // namespace gsys
