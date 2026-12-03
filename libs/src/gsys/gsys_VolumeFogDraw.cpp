#include "gsys/gsys_VolumeFogDraw.h"

#include <algorithm>
#include <cmath>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_SceneShadingAnalyzer.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_Water.h"
#include "nvn/nvn_Procs.h"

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
    const s32 last = std::min(static_cast<s32>(std::ceil(usedPart * static_cast<f32>(cells))), cells - 1);
    return static_cast<s32>(std::ceil(static_cast<f32>(last + 1) / static_cast<f32>(groupSize)));
}

const agl::TextureSamplerData& GetNoise(const RmScene& scene) {
    constexpr u32 kNoise = 2;
    const SlotObjectBd0& noises = *scene.pBd0;
    const SlotBd0Entry& entry = noises.pEntries[noises.count > kNoise ? kNoise : 0];
    return reinterpret_cast<const agl::TextureSamplerData&>(entry.pTexture->view);
}

class VolumeDraw {
public:
    VolumeDraw(EnvVolumeFog& fog, agl::DrawHolder& holder, const VolumeFogDrawInput& input)
        : m_Fog(fog), m_Holder(holder), m_View(*input.pView), m_pPart(input.pPart), m_Scene(*scene::GetObject<EnvPlayer>(engine::GetAddresses().pWorld).pScene),
          m_Depth(input.pPipeline->pPassConfig->pEntries[0].depthBuffer) {}

    void MakeMedium();
    void Filter();
    void Light();
    void Sum();
    void ShowVolumes();

private:
    bool HasFlag(u32 flag) const { return (m_Fog.flags & flag) != 0; }
    bool HasOcclusionData() const {
        return HasFlag(EnvVolumeFog::Flag_OcclusionData) && (m_Depth.flags08 & agl::DepthBufferEx::Flag08_ReadDepthGrid) != 0;
    }
    const agl::RegisteredTextureData& GetCurrent(const agl::RegisteredTextureData* pVolumes) const {
        const u32 index = static_cast<u32>(m_Fog.imageIndex);
        return pVolumes[index < EnvVolumeFog::ImageCount ? index : 0];
    }
    const agl::RegisteredTextureData& GetOther(const agl::RegisteredTextureData* pVolumes) const {
        const s32 index = (m_Fog.imageIndex + 1) % EnvVolumeFog::ImageCount;
        return pVolumes[std::max(index, 0)];
    }

    const agl::ShaderProgram& Bind(Step step, u32 areaStorages, bool occlusionData);
    void BindInputs(const agl::ShaderProgram& program);
    void BindTexture(const agl::ShaderProgram& program, u32 slot, const void* pSampler) {
        agl::record::BindTexture(m_Holder, program, slot, *static_cast<agl::TextureSampler*>(const_cast<void*>(pSampler)));
    }
    void BindUniforms(const agl::ShaderProgram& program, u32 slot, const agl::UniformBlock& block) {
        agl::record::ResolveProgram(program.state.lock, program);
        agl::record::BindBlock(m_Holder, block, program.GetUniformBlockLocation(slot), 0);
    }
    void BindStorage(const agl::ShaderProgram& program, u32 slot, const agl::UniformBlock& block) {
        agl::record::ResolveProgram(program.state.lock, program);
        agl::record::BindBlock(m_Holder, block, program.GetStorageBlockLocation(slot), 0);
    }
    void BindOcclusionData(const agl::ShaderProgram& program) {
        BindStorage(program, Storage_OcclusionData, m_Depth.occlusionData[m_Depth.currentSlot]);
    }
    void BindImage(const agl::ShaderProgram& program, u32 slot, agl::record::Image& image) {
        agl::record::ResolveProgram(program.state.lock, program);
        agl::BindImage(m_Holder, image.Get(), program.pSlots50[slot < program.slots50Count ? slot : 0u].location, 0);
    }
    void Dispatch(s32 x, s32 y, s32 z) { nvn::GetProcs().CommandBufferDispatchCompute(m_Holder.pCommands, x, y, z); }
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
    if (HasFlag(EnvVolumeFog::Flag_Off)) index += variations.GetOptionStride(Option_Off);
    const agl::ShaderProgram& program = *variations.GetVariation(index);
    agl::record::BindProgram(m_Holder, program);
    return program;
}

/// What three of the steps read (volume_fog_882_bind)
void VolumeDraw::BindInputs(const agl::ShaderProgram& program) {
    const auto& inputs = reinterpret_cast<const JobPass&>(m_View);
    u32 slot = Texture_View;
    for (s32 texture : kViewTextures) BindTexture(program, slot++, inputs.pTextures[texture]);
    BindTexture(program, Texture_Noise, &GetNoise(m_Scene));
    BindTexture(program, Texture_Water, m_Scene.pWaterVolumes->texture);
    BindUniforms(program, Uniform_Context, m_Fog.contextBlock);
    JobPassView& camera = *inputs.pViews;
    camera.flags |= 1u;
    BindUniforms(program, Uniform_Camera, reinterpret_cast<const agl::UniformBlock&>(camera.viewBlock));
    JobEnvBlock& env = *inputs.pEnvs;
    if (__atomic_fetch_or(&env.written, 1u, __ATOMIC_ACQ_REL) == 0) m_View.WriteEnvBlock(0);
    BindUniforms(program, Uniform_Environment, env.block);
    if (HasFlag(EnvVolumeFog::Flag_AreaStorages) && m_Scene.unk11a5 == 1) {
        BindStorage(program, Storage_538, *inputs.pBlock538);
        BindStorage(program, Storage_540, *inputs.pBlock540);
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
    BindStorage(program, Storage_Scene, **static_cast<const agl::UniformBlock* const*>(engine::GetAddresses().pSceneStorage));
    BindStorage(program, Storage_Shading, m_Scene.pShadingAnalyzer->tint);
    BindImage(program, Image_MediumA, mediumA);
    BindImage(program, Image_MediumB, mediumB);
    BindImage(program, Image_Density, density);
    Dispatch(CountGroups(m_Fog.unk1168, kHalfVolume.x, kGroup.x), CountGroups(m_Fog.unk116c, kHalfVolume.y, kGroup.y),
             CountGroups(m_Fog.unk1170, kHalfVolume.z, kGroup.z));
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
    Dispatch(CountGroups(m_Fog.unk1168, kHalfVolume.x, kGroupSize), CountGroups(m_Fog.unk116c, kHalfVolume.y, kGroupSize),
             CountGroups(m_Fog.unk1170, kHalfVolume.z, kGroupSize));
    WaitForWrite(filtered);
}

void VolumeDraw::Light() {
    agl::record::Sampler lastA(true);
    agl::record::Sampler lastB(true);
    agl::record::Sampler lastC(true);
    agl::record::Sampler filtered(true);
    lastA.Set(const_cast<agl::RegisteredTextureData*>(&GetOther(m_Fog.volumesA)));
    lastB.Set(const_cast<agl::RegisteredTextureData*>(&GetOther(m_Fog.volumesB)));
    lastC.Set(const_cast<agl::RegisteredTextureData*>(&GetOther(m_Fog.volumesC)));
    filtered.Set(&m_Fog.filtered);
    agl::record::Image volumeA(GetCurrent(m_Fog.volumesA));
    agl::record::Image volumeB(GetCurrent(m_Fog.volumesB));
    agl::record::Image volumeC(GetCurrent(m_Fog.volumesC));
    const u32 areaStorages = HasFlag(EnvVolumeFog::Flag_AreaStorages) ? m_Scene.unk11a5 : 0u;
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
    Dispatch(CountGroups(m_Fog.unk1168, kVolume.x, kGroupSize), CountGroups(m_Fog.unk116c, kVolume.y, kGroupSize),
             CountGroups(m_Fog.unk1170, kVolume.z, kGroupSize));
    WaitForWrite(volumeA);
    WaitForWrite(volumeB);
    WaitForWrite(volumeC);
}

/// The volumes summed along the depth, into the other ones
void VolumeDraw::Sum() {
    agl::record::Sampler volumeA(true);
    agl::record::Sampler volumeB(true);
    agl::record::Sampler volumeC(true);
    volumeA.Set(const_cast<agl::RegisteredTextureData*>(&GetCurrent(m_Fog.volumesA)));
    volumeB.Set(const_cast<agl::RegisteredTextureData*>(&GetCurrent(m_Fog.volumesB)));
    volumeC.Set(const_cast<agl::RegisteredTextureData*>(&GetCurrent(m_Fog.volumesC)));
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
    Dispatch(CountGroups(m_Fog.unk1168, kVolume.x, kGroupSize), CountGroups(m_Fog.unk116c, kVolume.y, kGroupSize), 1);
    WaitForWrite(sumA);
    WaitForWrite(sumB);
}

void VolumeDraw::ShowVolumes() {
    m_Fog.textureA.Show(GetOther(m_Fog.volumesA));
    m_Fog.textureB.Show(GetOther(m_Fog.volumesB));
    m_Fog.textureC.Show(GetOther(m_Fog.volumesC));
}

}  // namespace

void DrawVolumeFogVolumes(EnvVolumeFog& fog, agl::DrawHolder& holder, const VolumeFogDrawInput& input) {
    fog.unk21 = 1;
    if (fog.enabled != 1) return;
    VolumeDraw draw(fog, holder, input);
    draw.MakeMedium();
    draw.Filter();
    draw.Light();
    draw.Sum();
    draw.ShowVolumes();
}

}  // namespace gsys
