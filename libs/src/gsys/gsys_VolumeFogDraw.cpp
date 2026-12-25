#include "gsys/gsys_VolumeFogDraw.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureSampling.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_BakeStream.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_SceneShadingAnalyzer.h"
#include "gsys/gsys_PostStage.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_VolumeFog.h"
#include "gsys/gsys_Water.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/util/util_Math.h"

namespace gsys {

namespace {

// The program's options
enum ProgramOption : u32 {
    Option_Step = 0,
    Option_AreaStorages = 1,
    Option_OcclusionData = 2,
    Option_Off = 3,
};
enum Step : u32 {
    Step_Medium = 0,
    Step_Filter = 1,
    Step_Light = 2,
    Step_Sum = 3,
};

// The program's slots
enum UniformSlot : u32 {
    Uniform_Context = 0,
    Uniform_Camera = 1,
    Uniform_Environment = 2,
};
enum StorageSlot : u32 {
    Storage_Scene = 0,
    Storage_Shading = 1,
    Storage_538 = 2,
    Storage_540 = 3,
    Storage_OcclusionData = 4,
};
enum TextureSlot : u32 {
    Texture_View = 0,   // five, kViewTextures
    Texture_VolumeA = 5,
    Texture_VolumeB = 6,
    Texture_VolumeC = 7,
    Texture_LastA = 8,
    Texture_LastB = 9,
    Texture_LastC = 10,
    Texture_UnkA98 = 11,
    Texture_Noise = 12,
    Texture_Water = 13,
    Texture_Density = 14,
    Texture_Filtered = 15,
    Texture_Part = 16,
};
enum ImageSlot : u32 {
    Image_VolumeA = 0,
    Image_VolumeB = 1,
    Image_VolumeC = 2,
    Image_SumA = 6,
    Image_SumB = 7,
    Image_SumC = 8,
    Image_MediumA = 9,
    Image_MediumB = 10,
    Image_Density = 11,
    Image_Filtered = 12,
};

/// The view's textures, by the program's slot
constexpr s32 kViewTextures[] = {1, 4, 7, 8, 26};

struct Cells {
    s32 x, y, z;
};
constexpr Cells kVolume = {128, 72, 96};
constexpr Cells kHalfVolume = {64, 36, 48};

/// How many groups cover the part of the cells that is used
s32 CountGroups(f32 usedPart, s32 cells, s32 groupSize) {
    const s32 last = nn::util::Min(static_cast<s32>(nn::util::math::ceil(usedPart * static_cast<f32>(cells))), cells - 1);
    return static_cast<s32>(nn::util::math::ceil(static_cast<f32>(last + 1) / static_cast<f32>(groupSize)));
}

const agl::TextureSamplerData& GetNoise(const RmScene& scene) {
    constexpr u32 kNoise = 2;
    const SlotObjectBd0& noises = *scene.pBd0;
    const SlotBd0Entry& entry = noises.pEntries[noises.count > kNoise ? kNoise : 0];
    return entry.pTexture->view;
}

class VolumeDraw {
public:
    VolumeDraw(EnvVolumeFog& fog, agl::DrawHolder& holder, const VolumeFogDrawInput& input)
        : m_Fog(fog), m_Holder(holder), m_View(*input.pView), m_pPart(input.pPart), m_Scene(*s_pEnvPlayer->pScene),
          m_Depth(input.pPipeline->pPassConfig->pEntries[0].depthBuffer) {}

    void MakeMedium();
    void Filter();
    void Light();
    void Sum();
    void ShowVolumes();

private:
    bool HasFlag(EnvVolumeFogFlag flag) const { return NN_UTIL_HAS_ANY(m_Fog.flags, flag); }
    bool HasOcclusionData() const {
        return HasFlag(EnvVolumeFogFlag::OcclusionData) &&
            NN_UTIL_HAS_ANY(m_Depth.flags08, agl::DepthBufferExFlag::ReadDepthGrid);
    }
    const agl::TextureData& GetCurrent(const agl::TextureData* pVolumes) const {
        const u32 index = static_cast<u32>(m_Fog.imageIndex);
        return pVolumes[index < EnvVolumeFog::ImageCount ? index : 0];
    }
    const agl::TextureData& GetOther(const agl::TextureData* pVolumes) const {
        const s32 index = (m_Fog.imageIndex + 1) % EnvVolumeFog::ImageCount;
        return pVolumes[nn::util::Max(index, 0)];
    }

    const agl::ShaderProgram& Bind(Step step, u32 areaStorages, bool occlusionData);
    void BindInputs(const agl::ShaderProgram& program);
    void BindTexture(const agl::ShaderProgram& program, u32 slot, const void* pSampler) {
        agl::record::BindTexture(program, m_Holder, slot, *static_cast<agl::TextureSampler*>(const_cast<void*>(pSampler)));
    }
    void BindUniforms(const agl::ShaderProgram& program, u32 slot, const agl::UniformBlock& block) {
        agl::record::ResolveProgram(program.state.lock, program);
        agl::record::BindBlock(block, m_Holder, program.GetUniformBlockLocation(slot), 0);
    }
    void BindStorage(const agl::ShaderProgram& program, u32 slot, const agl::UniformBlock& block) {
        agl::record::ResolveProgram(program.state.lock, program);
        agl::record::BindBlock(block, m_Holder, program.GetStorageBlockLocation(slot), 0);
    }
    void BindOcclusionData(const agl::ShaderProgram& program) {
        BindStorage(program, Storage_OcclusionData, m_Depth.occlusionData[m_Depth.currentSlot]);
    }
    void BindImage(const agl::ShaderProgram& program, u32 slot, agl::record::Image& image) {
        agl::record::ResolveProgram(program.state.lock, program);
        agl::BindImage(image.Get(), m_Holder, program.pImageLocations[slot < program.imageCount ? slot : 0u].location, 0);
    }
    void Dispatch(s32 x, s32 y, s32 z) { nn::gfx::CommandBuffer(m_Holder.pCommands).Dispatch(x, y, z); }
    void WaitForWrite(agl::record::Image& image) {
        if (image.Get().memory.pPool != nullptr) scene::Barrier(m_Holder, scene::kShaderBarrier);
    }

    EnvVolumeFog& m_Fog;
    agl::DrawHolder& m_Holder;
    RmViewRecord& m_View;
    const void* m_pPart;
    const RmScene& m_Scene;
    const agl::DepthBufferEx& m_Depth;
};

const agl::ShaderProgram& VolumeDraw::Bind(Step step, u32 areaStorages, bool occlusionData) {
    const agl::ShaderProgramVariations& variations = *m_Fog.pProgram->pVariations;
    u32 index = step * variations.GetOptionStride(Option_Step) + areaStorages * variations.GetOptionStride(Option_AreaStorages);
    if (occlusionData) index += variations.GetOptionStride(Option_OcclusionData);
    if (HasFlag(EnvVolumeFogFlag::Off)) index += variations.GetOptionStride(Option_Off);
    const agl::ShaderProgram& program = *variations.GetVariation(index);
    agl::record::BindProgram(program, m_Holder);
    return program;
}

/// What three of the steps read (volume_fog_882_bind)
void VolumeDraw::BindInputs(const agl::ShaderProgram& program) {
    u32 slot = Texture_View;
    for (s32 texture : kViewTextures) BindTexture(program, slot++, m_View.pTextures[texture]);
    BindTexture(program, Texture_Noise, &GetNoise(m_Scene));
    BindTexture(program, Texture_Water, &m_Scene.pWaterVolumes->texture);
    BindUniforms(program, Uniform_Context, m_Fog.contextBlock);
    agl::ViewCamera& camera = *m_View.pCameras;
    camera.flags = camera.flags | agl::ViewCameraFlag::Used;
    BindUniforms(program, Uniform_Camera, camera.viewBlock);
    EnvUniformBlock& env = m_View.envBlocks[0];
    if (__atomic_fetch_or(&env.writeClaimed, 1u, __ATOMIC_ACQ_REL) == 0) m_View.WriteEnvBlock(0);
    BindUniforms(program, Uniform_Environment, env.block);
    if (HasFlag(EnvVolumeFogFlag::AreaStorages) && m_Scene.volumeFogAreaStorages == 1) {
        BindStorage(program, Storage_538, *m_View.pBlocks538[0]);
        BindStorage(program, Storage_540, *m_View.pBlocks538[1]);
    }
    if (HasOcclusionData()) BindOcclusionData(program);
}

void VolumeDraw::MakeMedium() {
    constexpr Cells kGroup = {8, 4, 4};
    agl::record::Image mediumA(m_Fog.mediumA);
    agl::record::Image mediumB(m_Fog.mediumB);
    agl::record::Image density(m_Fog.density);
    const agl::ShaderProgram& program = Bind(Step_Medium, 0, HasOcclusionData());
    BindInputs(program);
    BindTexture(program, Texture_Part, m_pPart);
    BindStorage(program, Storage_Scene, s_pProbeManager->block);
    BindStorage(program, Storage_Shading, m_Scene.pShadingAnalyzer->tint);
    BindImage(program, Image_MediumA, mediumA);
    BindImage(program, Image_MediumB, mediumB);
    BindImage(program, Image_Density, density);
    Dispatch(CountGroups(m_Fog.resScale.x, kHalfVolume.x, kGroup.x), CountGroups(m_Fog.resScale.y, kHalfVolume.y, kGroup.y),
             CountGroups(m_Fog.resScale.z, kHalfVolume.z, kGroup.z));
    WaitForWrite(mediumA);
    WaitForWrite(density);
}

constexpr s32 kGroupSize = 8;   // of the other steps

void VolumeDraw::Filter() {
    agl::record::Sampler density(true);
    density.Set(&m_Fog.density);
    agl::record::Image filtered(m_Fog.filtered);
    agl::record::Image mediumA(m_Fog.mediumA);
    agl::record::Image mediumB(m_Fog.mediumB);
    const agl::ShaderProgram& program = Bind(Step_Filter, 0, false);
    BindInputs(program);
    density.Bind(m_Holder, program, Texture_Density);
    BindImage(program, Image_MediumA, mediumA);
    BindImage(program, Image_MediumB, mediumB);
    BindImage(program, Image_Filtered, filtered);
    Dispatch(CountGroups(m_Fog.resScale.x, kHalfVolume.x, kGroupSize), CountGroups(m_Fog.resScale.y, kHalfVolume.y, kGroupSize),
             CountGroups(m_Fog.resScale.z, kHalfVolume.z, kGroupSize));
    WaitForWrite(filtered);
}

void VolumeDraw::Light() {
    agl::record::Sampler lastA(true);
    agl::record::Sampler lastB(true);
    agl::record::Sampler lastC(true);
    agl::record::Sampler filtered(true);
    lastA.Set(&GetOther(m_Fog.volumesA));
    lastB.Set(&GetOther(m_Fog.volumesB));
    lastC.Set(&GetOther(m_Fog.volumesC));
    filtered.Set(&m_Fog.filtered);
    agl::record::Image volumeA(GetCurrent(m_Fog.volumesA));
    agl::record::Image volumeB(GetCurrent(m_Fog.volumesB));
    agl::record::Image volumeC(GetCurrent(m_Fog.volumesC));
    const u32 areaStorages = HasFlag(EnvVolumeFogFlag::AreaStorages) ? m_Scene.volumeFogAreaStorages : 0u;
    const agl::ShaderProgram& program = Bind(Step_Light, areaStorages, HasOcclusionData());
    BindInputs(program);
    lastA.Bind(m_Holder, program, Texture_LastA);
    lastB.Bind(m_Holder, program, Texture_LastB);
    lastC.Bind(m_Holder, program, Texture_LastC);
    BindTexture(program, Texture_UnkA98, &m_Fog.unkA98);
    filtered.Bind(m_Holder, program, Texture_Filtered);
    BindImage(program, Image_VolumeA, volumeA);
    BindImage(program, Image_VolumeB, volumeB);
    BindImage(program, Image_VolumeC, volumeC);
    Dispatch(CountGroups(m_Fog.resScale.x, kVolume.x, kGroupSize), CountGroups(m_Fog.resScale.y, kVolume.y, kGroupSize),
             CountGroups(m_Fog.resScale.z, kVolume.z, kGroupSize));
    WaitForWrite(volumeA);
    WaitForWrite(volumeB);
    WaitForWrite(volumeC);
}

/// The volumes summed along the depth, into the other ones
void VolumeDraw::Sum() {
    agl::record::Sampler volumeA(true);
    agl::record::Sampler volumeB(true);
    agl::record::Sampler volumeC(true);
    volumeA.Set(&GetCurrent(m_Fog.volumesA));
    volumeB.Set(&GetCurrent(m_Fog.volumesB));
    volumeC.Set(&GetCurrent(m_Fog.volumesC));
    agl::record::Image sumA(GetOther(m_Fog.volumesA));
    agl::record::Image sumB(GetOther(m_Fog.volumesB));
    agl::record::Image sumC(GetOther(m_Fog.volumesC));
    const bool hasOcclusionData = HasOcclusionData();
    const agl::ShaderProgram& program = Bind(Step_Sum, 0, hasOcclusionData);
    volumeA.Bind(m_Holder, program, Texture_VolumeA);
    volumeB.Bind(m_Holder, program, Texture_VolumeB);
    volumeC.Bind(m_Holder, program, Texture_VolumeC);
    BindImage(program, Image_SumA, sumA);
    BindImage(program, Image_SumB, sumB);
    BindImage(program, Image_SumC, sumC);
    BindUniforms(program, Uniform_Context, m_Fog.contextBlock);
    if (hasOcclusionData) BindOcclusionData(program);
    Dispatch(CountGroups(m_Fog.resScale.x, kVolume.x, kGroupSize), CountGroups(m_Fog.resScale.y, kVolume.y, kGroupSize), 1);
    WaitForWrite(sumA);
    WaitForWrite(sumB);
}

void VolumeDraw::ShowVolumes() {
    m_Fog.textureA.Show(GetOther(m_Fog.volumesA));
    m_Fog.textureB.Show(GetOther(m_Fog.volumesB));
    m_Fog.textureC.Show(GetOther(m_Fog.volumesC));
}

/// The composite's block (0x1a0 bytes)
struct VolumeFogCompositeBlock {
    nn::util::MatrixRowMajor4x4f view{};         // +0x000: the camera's, its last row (0, 0, 0, 1)
    nn::util::MatrixRowMajor4x4f projection{};   // +0x040
    f32 startDistance = 0.0f;                    // +0x080
    f32 endDistance = 0.0f;                      // +0x084
    f32 zPower = 0.0f;                           // +0x088
    f32 depthScale = 0.0f;                       // +0x08c: resScale.z
    nn::util::Float3 resScale{};                 // +0x090
    u32 reserved09c = 0;
    nn::util::Float3 lightColor{};               // +0x0a0: the fog's own, else the main light's times its intensity
    f32 mainLightScale = 0.0f;                   // +0x0ac: the fog's
    nn::util::Float3 lightDirection{};           // +0x0b0: the main light's
    u32 reserved0bc = 0;
    VolumeFogSetBlock sets[2];                   // +0x0c0: the scene record's first two
};
static_assert(NN_OFFSETOF(VolumeFogCompositeBlock, startDistance) == 0x80);
static_assert(NN_OFFSETOF(VolumeFogCompositeBlock, resScale) == 0x90);
static_assert(NN_OFFSETOF(VolumeFogCompositeBlock, lightDirection) == 0xb0);
static_assert(NN_OFFSETOF(VolumeFogCompositeBlock, sets) == 0xc0);
static_assert(sizeof(VolumeFogCompositeBlock) == 0x1a0);

// The composite program's texture slots
enum CompositeTexture : u32 {
    Composite_VolumesA = 0,
    Composite_VolumesB = 1,
    Composite_Color = 2,   // the quarter target's in VolumeFogComposite::Quarter
    Composite_Depth = 3,
};

}  // namespace

void EnvVolumeFog::Draw(agl::DrawHolder& holder, RmViewRecord& view, VolumeFogComposite composite) {
    if (enabled != 1) return;
    // (the game's sampler constructor shows the default texture)
    agl::record::Sampler color(true);
    agl::record::Sampler quarter(true);
    agl::record::Sampler depth(true);
    if (composite < VolumeFogComposite::Quarter) {
        const RmViewViewport& viewport = *view.pViewport;
        color.Get().Show(viewport.GetRenderTargetColor(0)->texture);
        if (composite == VolumeFogComposite::ColorAndDepth) depth.Get().Show(viewport.GetRenderTargetDepth()->texture);
    } else if (composite == VolumeFogComposite::Quarter) {
        // (the main pipeline: the root's first record holds it)
        const auto& pipeline = *reinterpret_cast<const RenderPipeline*>(*s_pRmRoot->ppMainScene);
        agl::record::CopySampler(quarter.Get(), pipeline.pPassConfig->pEntries[0].quarterSampler);
        const auto& bound = *static_cast<const agl::RenderBuffer*>(holder.boundState);
        bound.UnbindFrame(holder);
        agl::record::Barrier(quarter.Get(), holder, {agl::record::BarrierStages::Fragments, 0});
        bound.BindFrame(holder);
    }

    const RenderViewCamera& camera = *view.pCameras;
    VolumeFogCompositeBlock block;
    const nn::util::MatrixRowMajor4x3f& viewMatrix = camera.viewMatrix;
    for (s32 row = 0; row < 3; ++row) {
        for (s32 column = 0; column < 4; ++column) block.view.m[row][column] = viewMatrix.m[row][column];
    }
    block.view.m[3][3] = 1.0f;
    block.projection = camera.frustum.projection;
    block.startDistance = startDistance;
    block.endDistance = endDistance;
    block.zPower = zPower;
    block.depthScale = resScale.z;
    block.resScale = resScale;
    PackVolumeFogSet(sceneRecord.sets[0], &block.sets[0]);
    PackVolumeFogSet(sceneRecord.sets[1], &block.sets[1]);
    const EnvLightState& light = *s_pEnvPlayer->pScene->lights.pMain;
    if (usesOwnLightColor == 1) {
        block.lightColor = ownLightColor;
    } else {
        block.lightColor = {light.color.x * light.intensity, light.color.y * light.intensity, light.color.z * light.intensity};
    }
    block.mainLightScale = mainLightScale;
    block.lightDirection = light.direction;

    const agl::ShaderProgramVariations& variations = *pDrawProgram->pVariations;
    const agl::ShaderProgram& program = *variations.GetVariation(variations.GetOptionStride(0) * static_cast<u32>(composite));
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    agl::record::Apply(state, holder);
    agl::record::BindProgram(program, holder);
    agl::record::BindTexture(program, holder, Composite_VolumesA, textureA);
    agl::record::BindTexture(program, holder, Composite_VolumesB, textureB);
    if (composite < VolumeFogComposite::Quarter) {
        color.Bind(holder, program, Composite_Color);
        if (composite == VolumeFogComposite::ColorAndDepth) depth.Bind(holder, program, Composite_Depth);
    } else if (composite == VolumeFogComposite::Quarter) {
        quarter.Bind(holder, program, Composite_Color);
    }
    agl::UniformBlock* pBlock = nullptr;
    agl::UniformRing::Allocate(pBlock, &block, sizeof(block));
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlockAt(*pBlock, holder, program.pUniformLocations[0].location, 0);
    DrawScreenQuad(holder);
}

void DrawVolumeFogVolumes(EnvVolumeFog& fog, agl::DrawHolder& holder, const VolumeFogDrawInput& input) {
    fog.drewVolumes = 1;
    if (fog.enabled != 1) return;
    VolumeDraw draw(fog, holder, input);
    draw.MakeMedium();
    draw.Filter();
    draw.Light();
    draw.Sum();
    draw.ShowVolumes();
}

}  // namespace gsys
