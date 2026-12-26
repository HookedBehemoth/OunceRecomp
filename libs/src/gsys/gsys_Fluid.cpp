#include "gsys/gsys_Fluid.h"
#include "nn/util/util_MinMax.h"

#include <cstring>
#include <limits>

#include "engine/engine_Calls.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Matrix.h"
#include "nn/util/util_Memory.h"
#include "ounce/ounce_Diagnostics.h"

namespace gsys {

namespace {

using nn::util::Float2;
using nn::util::Float3;

constexpr f32 CellsPerUnit = 16.0f;
constexpr f32 EventTimeMax = 81.0f;
constexpr f32 Pi2 = 6.2831855f;

Float3 Normalize(Float3 v) {
    constexpr f32 ShortestLength = 9.094947e-14f;
    constexpr f32 OverflowScale = 3.1298223e-20f;
    const auto length = [](const Float3& a) { return nn::util::math::sqrt(nn::util::math::fma(a.z, a.z, nn::util::math::fma(a.y, a.y, a.x * a.x))); };
    f32 size = length(v);
    if (size <= ShortestLength) return {0.0f, 0.0f, 0.0f};
    if (size == std::numeric_limits<f32>::infinity()) {
        v = {v.x * OverflowScale, v.y * OverflowScale, v.z * OverflowScale};
        size = length(v);
    }
    const f32 scale = 1.0f / size;
    return {v.x * scale, v.y * scale, v.z * scale};
}

s32 FloorToInt(f32 value) {
    return static_cast<s32>(nn::util::math::floor(value));
}

f32 GetFraction(f32 value) {
    return value - nn::util::math::floor(value);
}

/// Where the grid lies before and after the update
struct GridMove {
    s32 oldOriginX;
    s32 oldOriginZ;
    f32 oldHeight;
    f32 distanceSquared;   // on the ground
    s32 x;
    s32 z;
};

GridMove MoveGrid(FluidView& fluidView, const Float3& centre, s32 gridSize) {
    GridMove move;
    const f32 dx = fluidView.centre.x - centre.x;
    const f32 dz = fluidView.centre.z - centre.z;
    move.distanceSquared = nn::util::math::fma(dz, dz, dx * dx);
    move.oldHeight = fluidView.centre.y;
    move.oldOriginX = fluidView.originX;
    move.oldOriginZ = fluidView.originZ;

    fluidView.centre = centre;
    fluidView.previousCell = fluidView.cell;
    fluidView.cell = {FloorToInt(centre.x), FloorToInt(centre.y * (1.0f / 3.0f)) * 3, FloorToInt(centre.z)};
    fluidView.originX = fluidView.cell.x - gridSize / 2;
    fluidView.originZ = fluidView.cell.z - gridSize / 2;
    move.x = fluidView.originX - move.oldOriginX;
    move.z = fluidView.originZ - move.oldOriginZ;
    return move;
}

// The event

/// The running event's name; empty without one
const char* GetEventName(const PlayingEvent& event) {
    if (event.ppDemos == nullptr || event.demoCount < 1 || static_cast<s32>(event.current) >= event.demoCount) return "";
    const EnvNameString* pName = event.ppDemos[static_cast<s32>(event.current)];
    if (pName == nullptr) return "";
    pName->pBuffer[pName->bufferSize - 1] = '\0';
    return pName->pBuffer;
}

/// In the hiding hole's entry the area and the height map's layer stay as they are, for a while
void UpdateEvent(EnvFluid& fluid) {
    const EventManager* pEvents = s_pEventManager;
    const bool inEvent = pEvents != nullptr && pEvents->pPlaying != nullptr;
    if (inEvent && std::strcmp(GetEventName(*pEvents->pPlaying), "HidingHole_Entry_01") == 0 &&
        fluid.eventTime < EventTimeMax) {
        if ((fluid.heightMapLayer[1] & 1) == 0) fluid.heightMapLayer[1] = 1;
        fluid.heightMapLayer[0] = 0;
        if ((fluid.usesEventArea & 1) == 0) {
            fluid.eventArea = fluid.activeArea;
            fluid.usesEventArea = 1;
        }
        fluid.eventTime += GetFrameStep();
        return;
    }
    if (fluid.heightMapLayer[1] == 1 && (fluid.heightMapLayer[0] & 1) == 0)
        fluid.flags = fluid.flags | EnvFluidFlag::Reset;
    fluid.heightMapLayer[1] = 0;
    if (fluid.usesEventArea == 1) fluid.usesEventArea = 0;
    if (!inEvent) fluid.eventTime = 0.0f;
}

void PickArea(EnvFluid& fluid) {
    s32 top = -1;
    for (const FluidArea& area : fluid.areas) {
        if (area.isRegistered != 0) top = nn::util::Max(top, area.priority);
    }
    fluid.topPriority = top;
    const s32 last = fluid.activeArea;
    fluid.activeArea = nn::util::Max(top, 0);
    if (top >= 0 && top != last) fluid.flags = fluid.flags | EnvFluidFlag::Reset;
}

// The grid

/// Whether the grid is moved to its new place
bool IsRebased(EnvFluid& fluid, const GridMove& move, f32 stepRate, bool isEventPlaying) {
    const bool isNear = move.distanceSquared < stepRate * stepRate;
    const bool isResting = isNear || (!isEventPlaying && fluid.wasEventPlaying == 0);
    fluid.flags = fluid.flags & ~EnvFluidFlag::Resting;
    if (isResting) fluid.flags = fluid.flags | EnvFluidFlag::Resting;
    return !isNear && (isEventPlaying || (fluid.wasEventPlaying & 1) != 0);
}

void FlipTextures(FluidView& fluidView, bool isRebased) {
    fluidView.density.Flip();
    fluidView.fogState.Flip();
    fluidView.velocity.Flip();
    fluidView.fogStateSampler.ApplyTextureData(fluidView.fogState.GetCurrent());
    fluidView.velocitySampler.ApplyTextureData(fluidView.velocity.GetCurrent());
    fluidView.densitySampler.ApplyTextureData(fluidView.density.GetCurrent());
    fluidView.drawDensitySampler.ApplyTextureData(isRebased ? fluidView.density.GetOther()
                                                            : fluidView.density.GetCurrent());
}

f32 UpdateStepRate(EnvFluid& fluid, const RmModelScene& modelScene, f32 stepRate) {
    if (nn::util::math::fabs(modelScene.waterTimeStep) <= 1e-4f ||
        NN_UTIL_HAS_ANY(fluid.flags, EnvFluidFlag::StopOnce)) {
        fluid.flags = fluid.flags | EnvFluidFlag::Stopped;
    } else {
        fluid.flags = fluid.flags & ~(EnvFluidFlag::StopOnce | EnvFluidFlag::Stopped);
    }
    if (NN_UTIL_HAS_ANY(fluid.flags, EnvFluidFlag::Stopped)) stepRate = 0.0f;
    if (stepRate == 0.0f) fluid.flags = fluid.flags | EnvFluidFlag::NoStep;
    return stepRate;
}

// The height map

void SetHeightMap(EnvFluid& fluid, FluidBlock& block, const GameBancParam& stage, f32 height) {
    const auto& param = *stage.HeightMapParam();
    u16 layerArgument;
    nn::util::CopyMemory(&layerArgument, fluid.heightMapLayer, sizeof(layerArgument));
    const s32 layer =
        CalcHeightMapWords(height, block.heightMapParam0, block.heightMapParam1, param, layerArgument);
    fluid.layerBottom = block.heightMapParam0.z;
    fluid.flags = fluid.flags & ~(EnvFluidFlag::HasHeightMap | EnvFluidFlag::LayerChanged);
    if (layer != -1) fluid.flags = fluid.flags | EnvFluidFlag::HasHeightMap;
    if (layer != fluid.layer) fluid.flags = fluid.flags | EnvFluidFlag::LayerChanged;
    fluid.layer = layer;

    fluid.layerHeight = -1.0f;
    fluid.layerDistance = -1.0f;
    const auto& layers = param.MultiLayeredMapHeight();
    if (layer >= 1 && layer <= layers.ownCount) {
        fluid.layerHeight = HeightMapLayer::Of(layers.At(layer - 1)).above;
        fluid.layerDistance = nn::util::math::fabs(fluid.layerHeight - height);
    }
}

// The uniform block

/// A period's first and second half have a random phase each
void UpdatePhases(FluidAreaTexture& texture, f32 fraction, f32 lastFraction, sead::Random& random) {
    if (fraction < lastFraction) {
        texture.phaseA = GetFraction(texture.phaseA + random.GetF32());
    } else if (lastFraction <= 0.5f && fraction > 0.5f) {
        texture.phaseB = GetFraction(texture.phaseB + random.GetF32());
    }
}

void SetTextures(FluidBlock& block, FluidArea& area, f32 time, f32 lastTime, sead::Random& random) {
    for (s32 i = 0; i < FluidArea::TextureCount; ++i) {
        FluidAreaTexture& texture = area.textures[i];
        FluidTextureBlock& out = block.textures[i];
        const f32 fraction = GetFraction(time / texture.period);
        UpdatePhases(texture, fraction, GetFraction(lastTime / texture.period), random);
        out.intensity = texture.intensity;
        out.weight = 1.0f - nn::util::math::fabs(1.0f - fraction * 2.0f);
        out.standard = texture.standard;
        out.scroll = {texture.scrollAdd.x * time + texture.scrollInit.x,
                      texture.scrollAdd.y * time + texture.scrollInit.y};
        out.scale = texture.scale;
        out.phaseA = texture.phaseA;
        out.phaseB = texture.phaseB;
    }
}

void SetArea(FluidBlock& block, const FluidArea& area) {
    block.volumeLevelAdd = area.volumeLevelAdd;
    block.densityBoostRatio = area.densityBoostRatio;
    block.invEdgeDecrease = 1.0f / area.edgeDecrease;
    block.invDensityCorrection = area.invDensityCorrection;
    block.maxAlpha = area.maxAlpha;
    block.sigmaE = area.sigmaE;
    block.scatterAnisotropy = area.scatterAnisotropy;
    block.fluidHeight = area.fluidHeight;
    block.probeIntensity = area.probeIntensity;
    block.probeLuminanceMin = area.probeLuminanceMin;
    block.dynamicLightIntensity = area.dynamicLightIntensity;
    block.baseColor = area.baseColor;
    block.viewCorrectionFactor = area.viewCorrectionFactor;
    block.forcedY = area.forcedY;
    block.emission = area.emission;
    block.flowMapIndoorAttenuation = area.flowMapIndoorAttenuation != 0 ? 0.1f : 1.0f;
    block.innerMaskType = area.innerRoomFix;
}

void SetGrid(FluidBlock& block, const FluidView& fluidView, const GridMove& move, const Float3& eye) {
    block.centre = fluidView.centre;
    block.move = {static_cast<f32>(move.x) * CellsPerUnit, static_cast<f32>(move.z) * CellsPerUnit};
    block.originCells = {static_cast<f32>(fluidView.originX) * CellsPerUnit,
                         static_cast<f32>(fluidView.originZ) * CellsPerUnit};
    block.moveUnits[0] = move.x;
    block.moveUnits[1] = move.z;
    block.origin[0] = fluidView.originX;
    block.origin[1] = fluidView.originZ;
    block.height = fluidView.centre.y;
    block.time = fluidView.time;
    block.cameraInGrid = {(eye.x - static_cast<f32>(fluidView.originX)) * CellsPerUnit, eye.y,
                          (eye.z - static_cast<f32>(fluidView.originZ)) * CellsPerUnit};
    block.cameraPosition = eye;
}

void SetMainLight(FluidBlock& block, const EnvLightState& light, f32 areaIntensity) {
    const f32 intensity = areaIntensity * light.intensity;
    block.mainLightColor = {light.color.x * intensity, light.color.y * intensity, light.color.z * intensity};
    block.mainLightDirection = light.direction;
}

void SetWind(FluidBlock& block, const EnvFluid& fluid, const VfxGsysState& vfx, f32 multiplier) {
    const f32 speed = vfx.windSpeed;
    block.vorticity = nn::util::math::fma(fluid.vorticityByWindSpeed, speed, fluid.vorticity);
    block.worldWind = {fluid.unk5c * speed * vfx.windDirection.x, fluid.unk5c * speed * vfx.windDirection.z, fluid.unk60 * speed,
                       multiplier};
}

}  // namespace

void EnvFluid::RegisterArea(const FluidArea& area) {
    constexpr u8 kClamp = 1;
    nn::os::LockMutex(&areaMutex);
    const u32 index = static_cast<u32>(area.priority) < AreaCount ? static_cast<u32>(area.priority) : 0u;
    for (s32 i = 0; i < FluidArea::TextureCount; ++i) {
        const void* pTexture = area.textures[i].pTexture;
        if (pTexture == nullptr) continue;
        agl::TextureData shown;
        shown.maxLevels = 1;
        shown.Show(*static_cast<const nn::gfx::ResTexture*>(pTexture));
        FluidAreaSampler& texture = areaTextures[index][i];
        texture.sampler.Show(shown);
        texture.sampler.SetWrap(kClamp);
        texture.isThere = 1;
        shown.Unregister();
    }
    nn::util::CopyMemory(&areas[index], &area, FluidArea::UsedSize);
    nn::os::UnlockMutex(&areaMutex);
    flags = flags | EnvFluidFlag::Reset;
}

void UpdateFluid(EnvFluid& fluid, const RmModelScene& modelScene, const EnvView& view) {
    if (fluid.enabled != 1) return;
    const bool isLarge = NN_UTIL_HAS_ANY(fluid.flags, EnvFluidFlag::LargeGrid);
    const s32 gridSize = isLarge ? 64 : 32;
    fluid.resolution = isLarge ? 1024 : 512;

    const NamedCamera* pNamedCamera = FindNamedCamera(*gsys::s_pCameraManager, "Main");
    if (pNamedCamera == nullptr) return;

    // The grid lies around a point in front of the camera
    const VfxGsysState& vfx = *gsys::s_pVfxGsys;
    const f32 height = vfx.focusBits != VfxGsysState::NoFocus ? vfx.focusY : vfx.centre.y;
    const Float3 eye = pNamedCamera->pCamera->getPos();
    const Float3 at = pNamedCamera->pCamera->getAt();
    const Float3 direction = Normalize({at.x - eye.x, at.y - eye.y, at.z - eye.z});
    const f32 lookAhead = isLarge ? 28.0f : 12.0f;
    const Float3 centre{nn::util::math::fma(direction.x, lookAhead, eye.x), height, nn::util::math::fma(direction.z, lookAhead, eye.z)};

    FluidView& fluidView = fluid.pViews[view.index < fluid.viewCount ? view.index : 0];
    f32 stepRate = GetFrameStep() * 0.5f;
    const f32 timeStep = GetFrameSeconds();
    const f32 lastTime = fluidView.time;
    fluidView.time += timeStep;
    const GridMove move = MoveGrid(fluidView, centre, gridSize);

    UpdateEvent(fluid);
    PickArea(fluid);
    FluidArea& area = fluid.GetActiveArea();

    const bool isEventPlaying = (vfx.flags & VfxGsysState::Flag_EventPlays) != 0;
    const bool isRebased = IsRebased(fluid, move, stepRate, isEventPlaying);
    if (isRebased) fluidView.previousCell = fluidView.cell;
    FlipTextures(fluidView, isRebased);
    fluid.wasEventPlaying = isEventPlaying ? 1 : 0;
    stepRate = UpdateStepRate(fluid, modelScene, stepRate);

    fluidView.block.FlipCopy();
    FluidBlock block;
    block.resolution = fluid.resolution;
    block.cellsPerUnit = CellsPerUnit;
    block.gridSize = static_cast<u32>(gridSize);
    block.stepRate = stepRate;
    block.unk10 = nn::util::math::pow(fluid.unk50, stepRate);
    block.velocityDamping = nn::util::math::pow(fluid.velocityDamping, stepRate);
    block.rawVelocityDamping = fluid.velocityDamping;
    if (GameBancParamResource* pResource = AcquireStageResource(*gsys::s_pStageOwner)) {
        SetHeightMap(fluid, block, *pResource->pParam, height);
        ReleaseStageResource(pResource, gsys::s_pReleaseQueue);
    }

    const bool isReset = NN_UTIL_HAS_ANY(fluid.flags, EnvFluidFlag::Reset) && area.enableResetOnSwitch == 1;
    if (NN_UTIL_HAS_ANY(fluid.flags, EnvFluidFlag::Highest) || isReset) block.highQuality = area.highQuality;
    block.isEnableHeatmap = NN_UTIL_HAS_ANY(fluid.flags, EnvFluidFlag::Heatmap) ? 1 : 0;
    block.debugMaxValue = 1.0f;
    block.heightMapYOffset = 0.04f;
    block.unk3c = fluid.unk68;
    block.unk78 = fluid.unk70;
    block.unk7c = fluid.unk6c * 0.5f;
    block.cameraRadius = area.overwriteCameraRadius != 0 ? area.cameraRadius : fluid.cameraRadius;
    SetArea(block, area);
    SetGrid(block, fluidView, move, eye);
    SetTextures(block, area, fluidView.time, lastTime, ounce::GetFluidRandom(*engine::s_pRandom));
    const sead::Frustum& frustum = view.pCameras->camera;
    block.viewProjection = nn::util::MatrixMultiply(frustum.projection, frustum.view);

    const RmScene& scene = *s_pEnvPlayer->pScene;
    if (scene.pVolumeFog != nullptr) {
        fluid.flags = fluid.flags & ~EnvFluidFlag::FogEnabled;
        if ((scene.pVolumeFog->enabled & 1) != 0) fluid.flags = fluid.flags | EnvFluidFlag::FogEnabled;
    }
    SetMainLight(block, *scene.lights.pMain, area.mainLightIntensity);
    block.debugOverwriteSpeed = timeStep * CellsPerUnit;
    if (NN_UTIL_HAS_ANY(fluid.flags, EnvFluidFlag::SineTime)) {
        fluidView.sineTime += timeStep;
        block.debugOverwriteSpeed *= nn::util::math::sin(fluidView.sineTime * Pi2) * 0.5f + 0.5f;
    }
    SetWind(block, fluid, vfx, area.worldWindMultiplier);
    block.currentOrigin = {static_cast<f32>(isRebased ? fluidView.originX : move.oldOriginX),
                           static_cast<f32>(isRebased ? fluidView.originZ : move.oldOriginZ)};
    block.currentHeight = isRebased ? height : move.oldHeight;
    nn::util::CopyMemory(fluidView.block.GetMemberAddress(0), &block, sizeof(block));

    const f32 gridScale = 1.0f / static_cast<f32>(gridSize);
    fluid.gridWords[0] = gridScale * static_cast<f32>(move.oldOriginX);
    fluid.gridWords[1] = gridScale * static_cast<f32>(move.oldOriginZ);
    fluid.gridWords[2] = gridScale;
    fluid.gridWords[3] = move.oldHeight;
    fluid.gridWords[4] = area.fluidHeight;
    fluid.gridWords[5] = 0.0f;
    fluid.gridWords[6] = 0.0f;
    fluid.gridWords[7] = 0.0f;
    fluid.flags = fluid.flags & ~EnvFluidFlag::Rebased;
    fluid.flags = fluid.flags | (EnvFluidFlag::Run | (isRebased ? EnvFluidFlag::Rebased : EnvFluidFlag::None));
}

}  // namespace gsys
