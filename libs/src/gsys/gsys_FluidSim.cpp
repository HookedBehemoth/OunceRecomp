#include "gsys/gsys_FluidSim.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureSampling.h"
#include "gsys/gsys_Fluid.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

namespace {

constexpr s32 kTexture_HeightMap = 26;   // of the view

// The programs: the place in the list of variations (the default one is not in it)
enum ProgramIndex : u32 {
    Program_Divergence = 0,
    Program_PressureA = 1,
    Program_PressureB = 2,
    Program_Project = 3,
    Program_Clear = 4,
    Program_Debug = 5,
    Program_Velocity = 9,
    Program_Predict = 10,
    Program_Density = 12,
    Program_DensityForceY = 13,
    Program_ChangeLayer = 14,
    Program_Precalculate = 15,
    Program_EventFirst = 16,   // Divergence to Project of the event
};

// The programs' slots
enum TextureSlot : u32 {
    Texture_Velocity = 0,
    Texture_FogState = 1,
    Texture_Noise = 4,
    Texture_Height = 5,
    Texture_Area = 13,   // three
    Texture_Predictor = 17,
};
enum ImageSlot : u32 {
    Image_Velocity = 0,
    Image_FogState = 1,
    Image_Pressure = 2,
    Image_Out1 = 3,
    Image_Out2 = 4,
    Image_Out3 = 5,
};

const agl::RegisteredTextureData& AsTexture(const ShadowViewSource& source) {
    return reinterpret_cast<const agl::RegisteredTextureData&>(source);
}

agl::TextureSampler& AsSampler(const void* pSampler) { return *static_cast<agl::TextureSampler*>(const_cast<void*>(pSampler)); }

void Show(ShadowTextureSampler& sampler, const ShadowViewSource& source) {
    reinterpret_cast<agl::TextureSamplerData&>(sampler).Show(AsTexture(source));
}

class Simulation {
public:
    Simulation(EnvFluid& fluid, agl::DrawHolder& holder, const RmViewRecord& view)
        : m_Fluid(fluid), m_Holder(holder), m_Area(fluid.GetActiveArea()),
          m_View(fluid.pViews[view.viewSlot < fluid.viewCount ? view.viewSlot : 0u]),
          m_pHeightMap(reinterpret_cast<const JobPass&>(view).pTextures[kTexture_HeightMap]),
          m_Groups(static_cast<s32>(fluid.resolution) / kGroupSize), m_PressureGroups(static_cast<s32>(fluid.resolution) / kPressureGroupSize),
          m_FogState(SelectTextures()) {}

    void Run();

private:
    static constexpr s32 kGroupSize = 8;
    static constexpr s32 kPressureGroupSize = 32;

    bool HasFlag(u32 flag) const { return (m_Fluid.flags & flag) != 0; }
    bool IsCleared() const { return HasFlag(EnvFluid::Flag_Highest) || (HasFlag(EnvFluid::Flag_Reset) && m_Area.enableResetOnSwitch == 1); }
    const ShadowViewSource& SelectTextures();

    const agl::ShaderProgram& Bind(u32 index);
    void BindBlocks(const agl::ShaderProgram& program, bool hasForces);
    void BindTexture(const agl::ShaderProgram& program, u32 slot, const void* pSampler);
    void BindSources(const agl::ShaderProgram& program);
    void BindAreaTextures(const agl::ShaderProgram& program);
    void BindImage(const agl::ShaderProgram& program, u32 slot, agl::record::Image& image);
    void Dispatch(s32 groupsY) { nvn::GetProcs().CommandBufferDispatchCompute(m_Holder.pCommands, m_Groups, groupsY, 1); }
    void WaitForWrite(agl::record::Image& image) {
        agl::record::Barrier(m_Holder, reinterpret_cast<const agl::record::BarrierTarget&>(image.Get()), {1});
    }

    void Start();
    void Precalculate();
    void MoveVelocity();
    void MakeDivergence();
    void StepPressureA(u32 first);
    void StepPressureB(u32 first);
    void Project(u32 first);
    void MoveDensity();
    void DrawDebug();

    EnvFluid& m_Fluid;
    agl::DrawHolder& m_Holder;
    const FluidArea& m_Area;
    FluidView& m_View;
    const void* m_pHeightMap;
    s32 m_Groups;
    s32 m_PressureGroups;
    const ShadowViewSource* m_pStartVelocity = nullptr;
    const ShadowViewSource& m_FogState;   // the state at the start
};

const ShadowViewSource& Simulation::SelectTextures() {
    const bool isReset = HasFlag(EnvFluid::Flag_Highest) || HasFlag(EnvFluid::Flag_LayerChanged) ||
                         (HasFlag(EnvFluid::Flag_Reset) && (m_Area.enableResetOnSwitch & 1) != 0);
    m_pStartVelocity = isReset ? &m_View.velocity.GetOther() : &m_View.velocity.GetCurrent();
    return isReset ? m_View.startFogState : m_View.fogState.GetCurrent();
}

const agl::ShaderProgram& Simulation::Bind(u32 index) {
    const agl::ShaderProgram& program = *m_Fluid.pSimulationProgram->pVariations->GetVariation(index + 1);
    agl::record::BindProgram(m_Holder, program);
    return program;
}

void Simulation::BindBlocks(const agl::ShaderProgram& program, bool hasForces) {
    const auto bind = [&](const agl::UniformBlock& block, u32 slot) {
        agl::record::ResolveProgram(program.state.lock, program);
        agl::record::BindBlock(m_Holder, block, program.GetUniformBlockLocation(slot), 0);
    };
    bind(m_View.block, 0);
    if (!hasForces) return;
    for (u32 i = 0; i < EnvFluid::ForceCount; ++i) {
        bind(reinterpret_cast<const agl::UniformBlock&>(m_Fluid.forceBlocks[i].block), i + 1);
    }
}

void Simulation::BindTexture(const agl::ShaderProgram& program, u32 slot, const void* pSampler) {
    agl::record::BindTexture(m_Holder, program, slot, AsSampler(pSampler));
}

void Simulation::BindAreaTextures(const agl::ShaderProgram& program) {
    // (the active area's, also while an event has another area)
    const u32 area = static_cast<u32>(m_Fluid.activeArea);
    const auto& textures = m_Fluid.areaTextures[area < EnvFluid::AreaCount ? area : 0];
    for (u32 i = 0; i < EnvFluid::DrawnTextureCount; ++i) {
        const bool isThere = textures[i].isThere > 0;
        BindTexture(program, Texture_Area + i, isThere ? static_cast<const void*>(textures[i].sampler) : scene::GetSystemTextures().pFluid);
    }
}

void Simulation::BindSources(const agl::ShaderProgram& program) {
    BindTexture(program, Texture_Velocity, &m_View.unkF68);
    BindTexture(program, Texture_FogState, &m_View.fogStateSampler);
    BindTexture(program, Texture_Height, m_pHeightMap);
    constexpr usize kNoiseSampler = 0xf8;
    BindTexture(program, Texture_Noise, IsCleared() ? scene::GetSystemTextures().pFluid : m_Fluid.pNoise + kNoiseSampler);
    BindAreaTextures(program);
}

void Simulation::BindImage(const agl::ShaderProgram& program, u32 slot, agl::record::Image& image) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::BindImage(m_Holder, image.Get(), program.pSlots50[slot < program.slots50Count ? slot : 0u].location, 0);
}

void Simulation::Start() {
    agl::record::Image velocity(AsTexture(*m_pStartVelocity));
    agl::record::Image fogState(AsTexture(m_FogState));
    if (IsCleared()) {
        const agl::ShaderProgram& program = Bind(Program_Clear);
        BindImage(program, Image_Out1, velocity);
        BindImage(program, Image_Out2, fogState);
    } else if (HasFlag(EnvFluid::Flag_LayerChanged)) {
        const agl::ShaderProgram& program = Bind(Program_ChangeLayer);
        BindBlocks(program, false);
        BindTexture(program, Texture_Height, m_pHeightMap);
        agl::record::Image oldVelocity(AsTexture(m_View.velocity.GetCurrent()));
        BindImage(program, Image_Velocity, oldVelocity);
        agl::record::Image oldFogState(AsTexture(m_View.fogState.GetCurrent()));
        BindImage(program, Image_FogState, oldFogState);
        BindImage(program, Image_Out1, velocity);
        BindImage(program, Image_Out2, fogState);
    } else {
        return;
    }
    Dispatch(m_Groups);
    WaitForWrite(velocity);
    WaitForWrite(fogState);
}

void Simulation::Precalculate() {
    const bool isSwitched = !HasFlag(EnvFluid::Flag_Highest) && HasFlag(EnvFluid::Flag_Reset);
    if (!isSwitched || m_Area.enableResetOnSwitch != 1 || m_Area.preCalc != 1) return;
    const agl::ShaderProgram& program = Bind(Program_Precalculate);
    BindBlocks(program, false);
    BindAreaTextures(program);
    BindTexture(program, Texture_Height, m_pHeightMap);
    agl::record::Image velocity(AsTexture(*m_pStartVelocity));
    BindImage(program, Image_Out1, velocity);
    agl::record::Image fogState(AsTexture(m_FogState));
    BindImage(program, Image_Out2, fogState);
    Dispatch(m_Groups);
    WaitForWrite(velocity);
    WaitForWrite(fogState);
}

void Simulation::MoveVelocity() {
    const agl::ShaderProgramVariations& variations = *m_Fluid.pSimulationProgram->pVariations;
    const agl::ShaderProgram& program = *variations.GetVariation(HasFlag(EnvFluid::Flag_OcarinaEvent) ? 0 : Program_Velocity + 1);
    agl::record::BindProgram(m_Holder, program);
    BindBlocks(program, true);
    BindSources(program);
    agl::record::Image velocity(AsTexture(m_View.movedVelocity));
    BindImage(program, Image_Out1, velocity);
    agl::record::Image fogState(AsTexture(m_View.fogState.GetOther()));
    BindImage(program, Image_Out2, fogState);
    agl::record::Image density(AsTexture(m_View.density.GetOther()));
    BindImage(program, Image_Out3, density);
    Dispatch(m_Groups);
    WaitForWrite(velocity);
    WaitForWrite(fogState);
    WaitForWrite(density);
}

void Simulation::MakeDivergence() {
    const bool isEvent = HasFlag(EnvFluid::Flag_OcarinaEvent);
    const agl::ShaderProgram& program = Bind(isEvent ? Program_EventFirst : Program_Divergence);
    agl::record::Image velocity(AsTexture(m_View.movedVelocity));
    BindImage(program, Image_Velocity, velocity);
    agl::record::Image divergence(AsTexture(m_View.divergence));
    BindImage(program, Image_Out1, divergence);
    if (isEvent) {
        Dispatch(m_Groups);
        WaitForWrite(divergence);
        return;
    }
    agl::record::Sampler sampler(true);
    sampler.SetNearestAll();
    sampler.Set(&m_View.movedVelocity);
    sampler.Bind(m_Holder, program, Texture_Velocity);
    Dispatch(m_Groups);
    WaitForWrite(divergence);
}

void Simulation::StepPressureA(u32 first) {
    const agl::ShaderProgram& program = Bind(first + Program_PressureA);
    agl::record::Image divergence(AsTexture(m_View.divergence));
    BindImage(program, Image_Velocity, divergence);
    agl::record::Image pressure(AsTexture(m_View.pressure.GetOther()));
    BindImage(program, Image_Out1, pressure);
    Dispatch(m_PressureGroups);
    WaitForWrite(pressure);
    m_View.pressure.Flip();
}

void Simulation::StepPressureB(u32 first) {
    const agl::ShaderProgram& program = Bind(first + Program_PressureB);
    agl::record::Image last(AsTexture(m_View.pressure.GetCurrent()));
    BindImage(program, Image_Velocity, last);
    agl::record::Image divergence(AsTexture(m_View.divergence));
    if (HasFlag(EnvFluid::Flag_OcarinaEvent)) BindImage(program, Image_Pressure, divergence);
    agl::record::Image pressure(AsTexture(m_View.pressure.GetOther()));
    BindImage(program, Image_Out1, pressure);
    Dispatch(m_PressureGroups);
    WaitForWrite(pressure);
    m_View.pressure.Flip();
}

void Simulation::Project(u32 first) {
    const agl::ShaderProgram& program = Bind(first + Program_Project);
    BindBlocks(program, false);
    agl::record::Image moved(AsTexture(m_View.movedVelocity));
    BindImage(program, Image_Velocity, moved);
    agl::record::Image pressure(AsTexture(m_View.pressure.GetCurrent()));
    BindImage(program, Image_Pressure, pressure);
    agl::record::Image velocity(AsTexture(m_View.velocity.GetOther()));
    BindImage(program, Image_Out1, velocity);
    agl::record::Image fogState(AsTexture(m_FogState));
    BindImage(program, Image_FogState, fogState);
    Dispatch(m_Groups);
    WaitForWrite(velocity);
    WaitForWrite(fogState);
}

void Simulation::MoveDensity() {
    if (HasFlag(EnvFluid::Flag_OcarinaEvent) || m_Area.enableVolumeRender != 1) return;
    const ShadowViewSource& predictor = m_View.predictor.GetCurrent();
    {
        const agl::ShaderProgram& program = Bind(Program_Predict);
        BindBlocks(program, false);
        BindTexture(program, Texture_Velocity, &m_View.unkF68);
        BindTexture(program, Texture_FogState, &m_View.fogStateSampler);
        agl::record::Image image(AsTexture(predictor));
        BindImage(program, Image_Out1, image);
        Dispatch(m_Groups);
        WaitForWrite(image);
    }
    const agl::ShaderProgram& program = Bind(m_Area.enableForceY != 0 ? Program_DensityForceY : Program_Density);
    BindBlocks(program, true);
    BindSources(program);
    agl::record::Sampler sampler(true);
    sampler.Set(const_cast<ShadowViewSource*>(&predictor));
    sampler.Bind(m_Holder, program, Texture_Predictor);
    agl::record::Image image(AsTexture(predictor));
    BindImage(program, Image_Velocity, image);
    agl::record::Image lastFogState(AsTexture(m_FogState));
    BindImage(program, Image_FogState, lastFogState);
    agl::record::Image fogState(AsTexture(m_View.fogState.GetOther()));
    BindImage(program, Image_Out1, fogState);
    agl::record::Image density(AsTexture(m_View.density.GetOther()));
    BindImage(program, Image_Out2, density);
    Dispatch(m_Groups);
    WaitForWrite(fogState);
    WaitForWrite(density);
}

void Simulation::DrawDebug() {
    if (!HasFlag(EnvFluid::Flag_Unk21)) return;
    const agl::ShaderProgram& program = Bind(Program_Debug);
    BindTexture(program, Texture_Height, m_pHeightMap);
    agl::record::Image velocity(AsTexture(m_View.velocity.GetCurrent()));
    BindImage(program, Image_Out1, velocity);
    Dispatch(m_Groups);
    WaitForWrite(velocity);
}

void Simulation::Run() {
    Show(m_View.unkF68, *m_pStartVelocity);
    Show(m_View.fogStateSampler, m_FogState);
    Start();
    Precalculate();
    MoveVelocity();
    const u32 first = HasFlag(EnvFluid::Flag_OcarinaEvent) ? Program_EventFirst : 0;
    for (s32 i = 0; i < static_cast<s32>(m_Fluid.projectionLoopCount); ++i) {
        MakeDivergence();
        StepPressureA(first);
        StepPressureB(first);
        Project(first);
    }
    Show(m_View.unkF68, m_View.velocity.GetOther());
    MoveDensity();
    DrawDebug();
    m_Fluid.flags &= ~(EnvFluid::Flag_Highest | EnvFluid::Flag_Reset);
}

}  // namespace

void SimulateFluid(EnvFluid& fluid, agl::DrawHolder& holder, const RmViewRecord& view) { Simulation(fluid, holder, view).Run(); }

}  // namespace gsys
