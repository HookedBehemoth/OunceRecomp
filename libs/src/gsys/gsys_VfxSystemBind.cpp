#include "gsys/gsys_VfxSystemBind.h"

#include <bit>
#include <cmath>

#include "agl/agl_BlockBind.h"
#include "agl/agl_RenderTarget.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_Fluid.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_LightExposure.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SceneDispatch.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_SurfaceVfx.h"
#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_VfxDraw.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

namespace {

using agl::LocationMode;
namespace LocationWord = agl::LocationWord;

constexpr u32 kMethod_Midfog = 3;
constexpr u32 kMethod_SkyCloud = 5;
constexpr u32 kMethod_SceneOpaque = 0xc;
constexpr u32 kMethod_SceneMask = 0xd;
constexpr u32 kMethod_ThirdView = 0x17;
constexpr u32 kMethod_NamedView = 0x1e;
constexpr u32 kMethod_Compute = 0x20;

/// Where a texture of the view goes
struct ViewTexture {
    s32 texture;
    s32 slot;
};
constexpr ViewTexture kViewTextures[] = {{7, 28}, {8, 10}, {22, 11}, {24, 12}, {2, 14}, {11, 15}, {27, 23}, {28, 19}};
constexpr ViewTexture kFirstViewTexture{26, 20};
constexpr ViewTexture kTargetTextures[] = {{18, 16}, {19, 17}};   // (a renderer's own textures may be at these slots)
constexpr ViewTexture kDepthTexture{9, 24};
constexpr ViewTexture kOpaqueTextures[] = {{5, 27}, {23, 13}};

/// The same slot at each stage
constexpr u32 AtSlot(LocationMode mode, u32 slot) {
    return static_cast<u32>(mode) << LocationWord::kModeShift | slot << LocationWord::kSlot2Shift | slot << LocationWord::kSlot1Shift | slot;
}

/// One of a list of views, by a number that may be too large
template <typename T>
T& At(T* pViews, u32 count, u32 index) {
    return pViews[index < count ? index : 0u];
}

class Binder {
public:
    explicit Binder(const nn::vfx::CameraBlock& camera)
        : m_Camera(camera), m_pContext(static_cast<const VfxPassContext*>(camera.pPassContext)),
          m_pGroups(static_cast<const VfxGroupSet*>(camera.pGroups)),
          m_Holder(*static_cast<agl::JobHolder*>(camera.pGfxContext)),
          m_pScene(reinterpret_cast<const ColorCopyPass*>(scene::GetObject<EnvPlayer>(engine::GetAddresses().pWorld).pScene)) {}

    void Bind() {
        BindGlobals();
        const auto* pPass = reinterpret_cast<const JobPass*>(m_pGroups->pCullView);
        if (pPass == nullptr) return;
        BindCamera(*pPass);
        BindEnvironment(*pPass, kEnvironmentSlot);
        BindViewTexture(*pPass, kFirstViewTexture);
        if (IsCompute()) {
            BindComputeResources();
            return;
        }
        if (IsOpaque()) {
            for (const ViewTexture& texture : kOpaqueTextures) BindViewTexture(*pPass, texture);
        }
        for (const ViewTexture& texture : kViewTextures) BindViewTexture(*pPass, texture);
        BindBlock(*pPass->pBlock538, 0);
        BindBlock(*pPass->pBlock540, 1);
        if (m_Camera.method == kMethod_Midfog) BindFogPrepass();
    }

    void BindTargets() {
        const auto* pPass = reinterpret_cast<const JobPass*>(m_pGroups->pCullView);
        if (pPass == nullptr || !HasHandles()) return;
        for (const ViewTexture& texture : kTargetTextures) BindViewTexture(*pPass, texture);
    }

    void BindDepth() { BindViewTexture(*reinterpret_cast<const JobPass*>(m_pGroups->pCullView), kDepthTexture); }

private:
    static constexpr u32 kSceneSlot = 2;
    static constexpr u32 kExposureSlot = 3;
    static constexpr u32 kViewSlot = 4;
    static constexpr u32 kShootLeafSlot = 5;
    static constexpr u32 kShootTextureSlot = 6;
    static constexpr u32 kCameraSlot = 9;
    static constexpr u32 kEnvironmentSlot = 12;
    static constexpr s32 kSlot_SkyInscatter = 12;
    static constexpr s32 kSlot_WaterSurface = 15;
    static constexpr s32 kSlot_InsideMask = 19;
    static constexpr s32 kSlot_FluidDensity = 23;
    static constexpr s32 kSlot_FogPrepass = 24;
    static constexpr s32 kSlot_FluidVelocity = 25;

    bool IsCompute() const { return m_Camera.method == kMethod_Compute; }
    bool HasHandles() const { return m_pContext != nullptr && (m_pContext->flags & VfxPassContext::Flag_OwnTargets) != 0; }
    bool IsOpaque() const { return m_Camera.method == kMethod_SceneOpaque || m_Camera.method == kMethod_SceneMask; }
    void* Commands() const { return m_Holder.commandBuffer.GetNativeCommandBuffer(); }

    void BindBlock(const agl::UniformBlock& block, u32 slot) {
        agl::BindBlock(Commands(), block, AtSlot(IsCompute() ? LocationMode::kCompute : LocationMode::kAllStages, slot), 0);
    }

    /// A texture by its ids, at the stages that the draws have
    void BindTexture(const void* pSampler, s32 slot) {
        auto& sampler = *static_cast<agl::TextureSamplerData*>(const_cast<void*>(pSampler));
        sampler.Refresh();
        const u64 handle = sampler.GetHandle();
        const auto bind = [&](nvn::ShaderStage stage) {
            nvn::GetProcs().CommandBufferBindTexture(Commands(), static_cast<u32>(stage), slot, handle);
        };
        if (IsCompute()) {
            bind(nvn::ShaderStage::Compute);
        } else {
            bind(nvn::ShaderStage::Vertex);
            bind(nvn::ShaderStage::Fragment);
        }
    }

    /// A texture that only compute shaders read
    void BindComputeTexture(const void* pSampler, s32 slot) {
        if (IsCompute()) {
            BindTexture(pSampler, slot);
        } else {
            static_cast<agl::TextureSamplerData*>(const_cast<void*>(pSampler))->Refresh();
        }
    }

    /// From the view's table of handles if the pass fills one, else by its ids
    void BindViewTexture(const JobPass& pass, const ViewTexture& texture) {
        if (!HasHandles()) {
            BindTexture(pass.pTextures[texture.texture], texture.slot);
            return;
        }
        const u64* pHandle = std::bit_cast<const u64*>(m_Camera.texture) +
                             static_cast<s8>(pass.textureHandles[texture.texture].handle);
        agl::ForEachLocationStage(AtSlot(LocationMode::kAllStages, static_cast<u32>(texture.slot)), [&](nvn::ShaderStage stage, s32 slot) {
            auto* pCommands = static_cast<u8*>(Commands());
            pCommands[0x10] = 1;
            nvn::GetProcs().CommandBufferBindTexturesDeferred(pCommands, static_cast<u32>(stage), slot, 1, pHandle);
        });
    }

    void BindGlobals() {
        const engine::Addresses& addresses = engine::GetAddresses();
        const auto& gsys = scene::GetObject<VfxGsysState>(addresses.pVfxGsys);
        BindBlock(At(gsys.pViewBlocks, gsys.viewBlockCount, m_Camera.viewIndex), kViewSlot);
        if (IsOpaque()) {
            const VegetationManager& vegetation = *scene::GetObject<FoliageSystem>(addresses.pFoliageSystem).pManager;
            BindBlock(vegetation.shootLeafDrawParam, kShootLeafSlot);
            BindBlock(vegetation.shootTexParam, kShootTextureSlot);
        }
        if (IsCompute()) return;   // (they are bound after the view's)
        BindExposure(LocationMode::kAllStages);
        if (m_Camera.method == kMethod_SkyCloud && m_pGroups->pCullView == nullptr) BindCube();
        BindScene();
    }

    void BindExposure(LocationMode mode) {
        if (m_pScene == nullptr || m_pScene->pExposure == nullptr) return;
        agl::BindBlock(Commands(), m_pScene->pExposure->record, AtSlot(mode, kExposureSlot), 0);
    }

    void BindScene() {
        BindBlock(scene::GetObject<agl::ShaderStorageBlock>(engine::GetAddresses().pSceneStorage), kSceneSlot);
    }

    /// The clouds in a face of the environment's cube map: there is no view
    void BindCube() {
        BindTexture(&m_pScene->pSky->pFogSettings->table, kSlot_SkyInscatter);
        const auto& pass = *reinterpret_cast<const JobPass*>(m_Camera.reservedF0);
        BindCameraOf(pass, 0);
        BindEnvironment(pass, kEnvironmentSlot);
    }

    /// The view's camera block, marked as used
    void BindCameraOf(const JobPass& pass, u32 index) {
        JobPassView& view = At(pass.pViews, pass.viewCount, index);
        view.flags |= JobPassView::Flag_Used;
        BindBlock(reinterpret_cast<const agl::UniformBlock&>(view.viewBlock), kCameraSlot);
    }

    void BindCamera(const JobPass& pass) {
        if (m_Camera.method == kMethod_NamedView) {
            BindCameraOf(pass, *m_pGroups->pViewNumber);
        } else if (m_Camera.method == kMethod_ThirdView) {
            BindCameraOf(pass, 2);
        } else if (m_pContext != nullptr) {
            BindBlock(*m_pContext->pCameraBlock, kCameraSlot);
        } else {
            BindCameraOf(pass, IsReducedSize() ? 1u : 0u);
        }
    }

    /// The bound target is as large as the view's reduced one
    bool IsReducedSize() const {
        if (m_pGroups->pCullScene == nullptr || m_Holder.boundState == 0) return false;
        const RenderPassConfig& config = *reinterpret_cast<const RenderPipeline*>(m_pGroups->pCullScene)->pPassConfig;
        const RenderPassConfigEntry& entry = At(config.pEntries, config.entryCount, m_Camera.viewIndex);
        const f32* pReduced = reinterpret_cast<const agl::RenderBuffer&>(entry.reducedBuffer).GetPhysicalArea();
        const f32* pBound = reinterpret_cast<const agl::RenderBuffer*>(m_Holder.boundState)->GetPhysicalArea();
        const auto isEqual = [&](s32 axis) {
            return !(std::abs((pBound[axis + 2] - (pBound[axis] + pReduced[axis + 2])) + pReduced[axis]) > 1.0f);
        };
        return isEqual(0) && isEqual(1);
    }

    void BindEnvironment(const JobPass& pass, u32 slot) {
        JobEnvBlock& env = pass.pEnvs[0];
        if (__atomic_fetch_or(&env.written, 1u, __ATOMIC_RELAXED) == 0) {
            const_cast<RmViewRecord&>(reinterpret_cast<const RmViewRecord&>(pass)).WriteEnvBlock(0);
        }
        BindBlock(env.block, slot);
    }

    void BindComputeResources() {
        if (m_pScene != nullptr) {
            BindFluid();
            if (m_pScene->pWater != nullptr) {
                const WaterSim& surfaces = *m_pScene->pWater;
                BindComputeTexture(At(surfaces.pViews, surfaces.viewCount, m_Camera.viewIndex).heightSampler, kSlot_WaterSurface);
            }
            if (m_pScene->pTexturePart != nullptr && m_pScene->pTexturePart->pViews != nullptr) {
                BindComputeTexture(m_pScene->pTexturePart->pViews[0].input, kSlot_InsideMask);
            }
        }
        BindExposure(LocationMode::kCompute);
        BindScene();
    }

    void BindFluid() {
        constexpr u32 kFlag_NoDensity = 1u << 5;
        if (m_pScene->pFluid == nullptr) return;
        const ColorCopyPass::Fluid& fluid = *m_pScene->pFluid;
        const auto& view = reinterpret_cast<const FluidView&>(At(fluid.pViews, fluid.viewCount, m_Camera.viewIndex));
        const void* pNone = scene::GetSystemTextures().pFluid;
        const bool hasDensity = fluid.isOn == 1 && (fluid.flags & kFlag_NoDensity) == 0;
        BindComputeTexture(hasDensity ? &view.densitySampler : pNone, kSlot_FluidDensity);
        BindComputeTexture((fluid.isOn & 1) != 0 ? &view.velocitySampler : pNone, kSlot_FluidVelocity);
    }

    void BindFogPrepass() {
        if (m_pScene == nullptr || m_pScene->pDispatchSource == nullptr) return;
        const SceneDispatchSource& source = *m_pScene->pDispatchSource;
        const void* pSampler = scene::GetSystemTextures().pLight;
        if (source.IsOn()) {
            const SceneDispatchSource::View& view = source.GetView(m_Camera.viewIndex);
            if (view.pTextureB != nullptr) pSampler = view.samplerC;
        }
        BindTexture(pSampler, kSlot_FogPrepass);
    }

    const nn::vfx::CameraBlock& m_Camera;
    const VfxPassContext* m_pContext;
    const VfxGroupSet* m_pGroups;
    agl::JobHolder& m_Holder;
    const ColorCopyPass* m_pScene;
};

}  // namespace

void BindVfxSystemResources(const nn::vfx::CameraBlock& camera) {
    Binder(camera).Bind();
}

void BindVfxTargetTextures(const nn::vfx::CameraBlock& camera) {
    Binder(camera).BindTargets();
}

void BindVfxDepthTexture(const nn::vfx::CameraBlock& camera) {
    Binder(camera).BindDepth();
}

}  // namespace gsys
