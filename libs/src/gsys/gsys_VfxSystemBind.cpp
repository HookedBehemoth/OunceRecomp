#include "gsys/gsys_VfxSystemBind.h"

#include <bit>

#include "agl/agl_BlockBind.h"
#include "agl/agl_RenderTarget.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_Fluid.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_SceneShadingAnalyzer.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SceneDispatch.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_SurfaceVfx.h"
#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/util/util_Math.h"

namespace gsys {

namespace {

using agl::LocationMode;
namespace LocationWord = agl::LocationWord;

/// The uniform block slots the effects' shaders read
enum class BlockSlot : u32 {
    ViewBlock0 = 0,   // the view's pBlocks538[0]
    ViewBlock1 = 1,   // and [1]
    Scene = 2,
    Exposure = 3,
    View = 4,
    ShootLeaf = 5,
    ShootTexture = 6,
    Camera = 9,
    Environment = 12,
};

/// The texture slots that the effects' shaders read (besides the view's textures below)
enum class TextureSlot : s32 {
    SkyInscatter = 12,
    WaterSurface = 15,
    InsideMask = 19,
    FluidDensity = 23,
    FogPrepass = 24,
    FluidVelocity = 25,
};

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
          m_pScene(reinterpret_cast<const ColorCopyPass*>(s_pEnvPlayer->pScene)) {}

    void Bind() {
        BindGlobals();
        const auto* pPass = static_cast<const RmViewRecord*>(m_pGroups->pCullView);
        if (pPass == nullptr) return;
        BindCamera(*pPass);
        BindEnvironment(*pPass, BlockSlot::Environment);
        BindViewTexture(*pPass, kFirstViewTexture);
        if (IsCompute()) {
            BindComputeResources();
            return;
        }
        if (IsOpaque()) {
            for (const ViewTexture& texture : kOpaqueTextures) BindViewTexture(*pPass, texture);
        }
        for (const ViewTexture& texture : kViewTextures) BindViewTexture(*pPass, texture);
        BindBlock(*pPass->pBlocks538[0], BlockSlot::ViewBlock0);
        BindBlock(*pPass->pBlocks538[1], BlockSlot::ViewBlock1);
        if (m_Camera.method == VfxDrawMethod_MidFogHalf) BindFogPrepass();
    }

    void BindTargets() {
        const auto* pPass = static_cast<const RmViewRecord*>(m_pGroups->pCullView);
        if (pPass == nullptr || !HasHandles()) return;
        for (const ViewTexture& texture : kTargetTextures) BindViewTexture(*pPass, texture);
    }

    void BindDepth() { BindViewTexture(*static_cast<const RmViewRecord*>(m_pGroups->pCullView), kDepthTexture); }

private:
    /// A compute calc's block has no draw method
    bool IsCompute() const { return m_Camera.method == VfxDrawMethod_None; }
    bool HasHandles() const { return m_pContext != nullptr && nn::util::HasAny(m_pContext->flags, VfxPassFlag::OwnTargets); }
    bool IsOpaque() const { return m_Camera.method == VfxDrawMethod_SceneOpaque || m_Camera.method == VfxDrawMethod_SceneMask; }
    NvnCommandBufferObject* Commands() const { return m_Holder.commandBuffer.GetNativeCommandBuffer(); }

    void BindBlock(const agl::UniformBlock& block, BlockSlot slot) {
        agl::BindBlock(Commands(), block,
                       AtSlot(IsCompute() ? LocationMode::kCompute : LocationMode::kAllStages, static_cast<u32>(slot)), 0);
    }

    /// A texture by its ids, at the stages that the draws have
    void BindTexture(const void* pSampler, TextureSlot slot) {
        auto& sampler = *static_cast<agl::TextureSamplerData*>(const_cast<void*>(pSampler));
        sampler.Refresh();
        const u64 handle = sampler.GetHandle();
        const auto bind = [&](agl::ShaderStage stage) {
            nn::gfx::CommandBuffer(Commands()).BindTexture(static_cast<u32>(stage), static_cast<s32>(slot), handle);
        };
        if (IsCompute()) {
            bind(agl::ShaderStage::Compute);
        } else {
            bind(agl::ShaderStage::Vertex);
            bind(agl::ShaderStage::Fragment);
        }
    }

    /// A texture that only compute shaders read
    void BindComputeTexture(const void* pSampler, TextureSlot slot) {
        if (IsCompute()) {
            BindTexture(pSampler, slot);
        } else {
            static_cast<agl::TextureSamplerData*>(const_cast<void*>(pSampler))->Refresh();
        }
    }

    /// From the view's table of handles if the pass fills one, else by its ids
    void BindViewTexture(const RmViewRecord& pass, const ViewTexture& texture) {
        if (!HasHandles()) {
            BindTexture(pass.pTextures[texture.texture], static_cast<TextureSlot>(texture.slot));
            return;
        }
        const u64* pHandle = std::bit_cast<const u64*>(m_Camera.texture) +
                             static_cast<s8>(pass.textureStates[texture.texture].tableIndex);
        agl::ForEachLocationStage(AtSlot(LocationMode::kAllStages, static_cast<u32>(texture.slot)), [&](agl::ShaderStage stage, s32 slot) {
            NvnCommandBufferObject* pCommands = Commands();
            pCommands->reserved[0x10] = 1;
            nn::gfx::CommandBuffer(pCommands).BindTexturesDeferred(static_cast<u32>(stage), slot, 1, pHandle);
        });
    }

    void BindGlobals() {
            const auto& gsys = *gsys::s_pVfxGsys;
        BindBlock(At(gsys.pViewBlocks, gsys.viewBlockCount, m_Camera.viewIndex), BlockSlot::View);
        if (IsOpaque()) {
            const VegetationManager& vegetation = *s_pFoliageSystem->pManager;
            BindBlock(vegetation.shootLeafDrawParam, BlockSlot::ShootLeaf);
            BindBlock(vegetation.shootTexParam, BlockSlot::ShootTexture);
        }
        if (IsCompute()) return;   // (they are bound after the view's)
        BindExposure(LocationMode::kAllStages);
        if (m_Camera.method == VfxDrawMethod_SkyCloud && m_pGroups->pCullView == nullptr) BindCube();
        BindScene();
    }

    void BindExposure(LocationMode mode) {
        if (m_pScene == nullptr || m_pScene->pExposure == nullptr) return;
        agl::BindBlock(Commands(), m_pScene->pExposure->tint, AtSlot(mode, static_cast<u32>(BlockSlot::Exposure)), 0);
    }

    void BindScene() {
        BindBlock(*static_cast<agl::ShaderStorageBlock*>(hr_pSceneStorage), BlockSlot::Scene);
    }

    /// The clouds in a face of the environment's cube map: there is no view
    void BindCube() {
        BindTexture(&m_pScene->pSky->pFogSettings->table, TextureSlot::SkyInscatter);
        const auto& pass = *static_cast<const RmViewRecord*>(m_Camera.pUserData);
        BindCameraOf(pass, 0);
        BindEnvironment(pass, BlockSlot::Environment);
    }

    /// The view's camera block, marked as used
    void BindCameraOf(const RmViewRecord& pass, u32 index) {
        agl::ViewCamera& view = At(pass.pCameras, pass.cameraCount, index);
        view.flags46a = view.flags46a | agl::ViewCameraFlag::Used;
        BindBlock(view.viewBlock, BlockSlot::Camera);
    }

    void BindCamera(const RmViewRecord& pass) {
        if (m_Camera.method == VfxDrawMethod_30) {
            BindCameraOf(pass, *m_pGroups->pViewNumber);
        } else if (m_Camera.method == VfxDrawMethod_23) {
            BindCameraOf(pass, 2);
        } else if (m_pContext != nullptr) {
            BindBlock(*m_pContext->pCameraBlock, BlockSlot::Camera);
        } else {
            BindCameraOf(pass, IsReducedSize() ? 1u : 0u);
        }
    }

    /// The bound target is as large as the view's reduced one
    bool IsReducedSize() const {
        if (m_pGroups->pCullScene == nullptr || m_Holder.boundState == nullptr) return false;
        const RenderPassConfig& config = *reinterpret_cast<const RenderPipeline*>(m_pGroups->pCullScene)->pPassConfig;
        const RenderPassConfigEntry& entry = At(config.pEntries, config.entryCount, m_Camera.viewIndex);
        const f32* pReduced = entry.reducedBuffer.GetPhysicalArea();
        const f32* pBound = static_cast<const agl::RenderBuffer*>(m_Holder.boundState)->GetPhysicalArea();
        const auto isEqual = [&](s32 axis) {
            return !(nn::util::math::abs((pBound[axis + 2] - (pBound[axis] + pReduced[axis + 2])) + pReduced[axis]) > 1.0f);
        };
        return isEqual(0) && isEqual(1);
    }

    void BindEnvironment(const RmViewRecord& pass, BlockSlot slot) {
        EnvUniformBlock& env = const_cast<EnvUniformBlock&>(pass.envBlocks[0]);
        if (__atomic_fetch_or(&env.writeClaimed, 1u, __ATOMIC_RELAXED) == 0) {
            const_cast<RmViewRecord&>(pass).WriteEnvBlock(0);
        }
        BindBlock(env.block, slot);
    }

    void BindComputeResources() {
        if (m_pScene != nullptr) {
            BindFluid();
            if (m_pScene->pWater != nullptr) {
                const WaterSim& surfaces = *m_pScene->pWater;
                BindComputeTexture(&At(surfaces.pViews, surfaces.viewCount, m_Camera.viewIndex).heightSampler, TextureSlot::WaterSurface);
            }
            if (m_pScene->pTexturePart != nullptr && m_pScene->pTexturePart->pViews != nullptr) {
                BindComputeTexture(&m_pScene->pTexturePart->pViews[0].input, TextureSlot::InsideMask);
            }
        }
        BindExposure(LocationMode::kCompute);
        BindScene();
    }

    void BindFluid() {
        if (m_pScene->pFluid == nullptr) return;
        const ColorCopyPass::Fluid& fluid = *m_pScene->pFluid;
        const auto& view = reinterpret_cast<const FluidView&>(At(fluid.pViews, fluid.viewCount, m_Camera.viewIndex));
        const void* pNone = agl::s_pPrimitiveTextures->Get(agl::PrimitiveTexture::Black2D);
        const bool hasDensity = fluid.isOn == 1 && (fluid.flags & ColorCopyPass::Fluid::Flag_NoDensity) == 0;
        BindComputeTexture(hasDensity ? &view.densitySampler : pNone, TextureSlot::FluidDensity);
        BindComputeTexture((fluid.isOn & 1) != 0 ? &view.velocitySampler : pNone, TextureSlot::FluidVelocity);
    }

    void BindFogPrepass() {
        if (m_pScene == nullptr || m_pScene->pDispatchSource == nullptr) return;
        const SceneDispatchSource& source = *m_pScene->pDispatchSource;
        const void* pSampler = agl::s_pPrimitiveTextures->Get(agl::PrimitiveTexture::White2D);
        if (source.IsOn()) {
            const SceneDispatchSource::View& view = source.GetView(m_Camera.viewIndex);
            if (view.pTextureB != nullptr) pSampler = &view.samplerC;
        }
        BindTexture(pSampler, TextureSlot::FogPrepass);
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
