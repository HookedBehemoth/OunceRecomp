#include "gsys/gsys_Water.h"

#include "agl/agl_CubeMap.h"

#include <bit>
#include <cmath>
#include <limits>

#include "engine/engine_Calls.h"
#include "engine/engine_Virtual.h"
#include "nn/gfx/gfx_Enum.h"

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Memory.h"

namespace gsys {

namespace {

constexpr f32 kSurfaceAngle = -0.7853981633974483f;  // -pi / 4
constexpr f32 kSurfaceLift = 0.5f;

/// A world position in view space
nn::util::Float3 ToView(const sead::Frustum& frustum, const nn::util::Float4& p) {
    const auto& m = frustum.view44.m;
    return {m[0][0] * p.x + m[1][0] * p.y + m[2][0] * p.z + m[3][0],
            m[0][1] * p.x + m[1][1] * p.y + m[2][1] * p.z + m[3][1],
            m[0][2] * p.x + m[1][2] * p.y + m[2][2] * p.z + m[3][2]};
}

/// Whether a world sphere (its radius in w) is in the frustum: inside the near and far planes and the four sides
bool IsSphereInFrustum(const sead::Frustum& frustum, const nn::util::Float4& sphere) {
    const nn::util::Float3 p = ToView(frustum, sphere);
    const f32 depth = -p.z;
    if (frustum.nearZ - sphere.w > depth) return false;
    if (frustum.farZ < depth - sphere.w) return false;
    for (const nn::util::Float4& side : frustum.sidePlanes) {
        if (!(side.x * p.x + side.y * p.y + side.z * p.z - side.w < sphere.w)) return false;
    }
    return true;
}

/// The sphere of a volume made from a model, null when the view's bit is not in its masks
const nn::util::Float4* GetModelSphere(const WaterVolumeItem& item, u32 viewBit) {
    const WaterVolumeModel& model = *item.pModel;
    if (model.pInstanceSet == nullptr) {
        const bool visible = (model.viewMask & viewBit) != 0 && (model.viewResult & viewBit) != 0;
        return visible ? model.pSphere : nullptr;
    }
    const ModelInstance& instance = *item.pInstance;
    const bool visible = (instance.flags & ModelInstanceFlag::kDraw) != 0 && (instance.viewMask & viewBit) != 0;
    return visible ? reinterpret_cast<const nn::util::Float4*>(instance.pWorldSphere) : nullptr;
}

/// A matrix times a 3x4 one
nn::util::MatrixRowMajor4x3f Multiply(const nn::util::MatrixRowMajor4x3f& a, const nn::util::MatrixRowMajor4x3f& b) {
    nn::util::MatrixRowMajor4x3f out;
    for (s32 r = 0; r < 3; ++r) {
        for (s32 c = 0; c < 4; ++c) {
            out.m[r][c] = a.m[r][0] * b.m[0][c] + a.m[r][1] * b.m[1][c] + a.m[r][2] * b.m[2][c];
        }
        out.m[r][3] += a.m[r][3];
    }
    return out;
}

/// The unit box's top face: a quad turned by -90 degrees around x, half a unit up
nn::util::MatrixRowMajor4x3f MakeSurfaceMatrix() {
    f32 sin, cos;
    nn::util::SinCos(&sin, &cos, kSurfaceAngle);
    const f32 sin2 = 2.0f * sin * cos;
    const f32 cos2 = 1.0f - 2.0f * sin * sin;
    return {{{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, cos2, -sin2, kSurfaceLift}, {0.0f, sin2, cos2, 0.0f}}};
}

}  // namespace

// ---- Water volume view list -------------------------------------------------

void CalcScaledInstanceMatrix(nn::util::MatrixRowMajor4x3f* pOut, const ModelInstance& instance,
                              const nn::util::MatrixRowMajor4x3f* pPost) {
    const auto& m = instance.matrix.m;
    const nn::util::Float3& scale = instance.scale;
    for (s32 r = 0; r < 3; ++r) {
        pOut->m[r][0] = m[r][0] * scale.x;
        pOut->m[r][1] = m[r][1] * scale.y;
        pOut->m[r][2] = m[r][2] * scale.z;
        pOut->m[r][3] = m[r][3];
    }
    if (pPost != nullptr) *pOut = Multiply(*pOut, *pPost);
}

void WaterVolumeModel::AskWorldMatrix(nn::util::MatrixRowMajor4x3f* pOut) const {
    constexpr usize Virtual_GetWorldMatrix = 0x78 / 8;
    if (engine::IsEngineObject(this)) {
        engine::CallVirtual<void>("water_model_world_matrix", Virtual_GetWorldMatrix, this, pOut, nullptr);
    } else {
        GetWorldMatrix(pOut, nullptr);
    }
}

void BuildWaterVolumeViewList(WaterVolumeObject& object, u32 view, const sead::Frustum& frustum) {
    if ((object.flags & WaterVolumeObject::Flag_Enabled) == 0) return;

    WaterVolumeViewList& list = object.pViewLists[view < object.viewCount ? view : 0];
    list.count = 0;
    list.hasActorVolume = 0;
    list.hasModelVolume = 0;

    const u32 viewBit = 1u << (view & 31);
    for (s32 i = 0; i < object.itemCount; ++i) {
        WaterVolumeItem* pItem = object.ppItems[i];
        const bool fromModel = (pItem->flags & WaterVolumeItem::Flag_FromModel) != 0;
        const nn::util::Float4* pSphere = fromModel ? GetModelSphere(*pItem, viewBit) : &pItem->sphere;
        if (pSphere == nullptr || !IsSphereInFrustum(frustum, *pSphere)) continue;
        if (fromModel) {
            list.hasModelVolume = 1;
        } else {
            list.hasActorVolume = 1;
        }
        if (list.count < list.capacity) list.ppItems[list.count++] = pItem;
    }

    list.table.FlipCopy();
    const nn::util::MatrixRowMajor4x3f surface = MakeSurfaceMatrix();
    for (s32 i = 0; i < list.count; ++i) {
        const WaterVolumeItem& item = *list.ppItems[i];
        WaterVolumeBlock block;
        if ((item.flags & WaterVolumeItem::Flag_FromModel) == 0) {
            block.world = item.world;
            block.surface = Multiply(item.world, surface);
        } else {
            if (item.pModel->pInstanceSet == nullptr) {
                item.pModel->AskWorldMatrix(&block.world);
            } else {
                CalcScaledInstanceMatrix(&block.world, *item.pInstance, nullptr);
            }
            block.surface = block.world;
        }
        const s32 index = item.GetIndex();
        block.index.x = static_cast<f32>(index);

        agl::UniformBlock& uniformBlock = *list.ppBlocks[index];
        uniformBlock.FlipCopy();
        nn::util::CopyMemory(uniformBlock.GetCpuAddress() + uniformBlock.GetLayout()->pMembers[0].offset, &block,
                             sizeof(block));
        uniformBlock.FlushCurrentCopy();

        constexpr u16 MainFlags = WaterVolumeItem::Flag_MainVolume | WaterVolumeItem::Flag_FollowMainHeight;
        auto* pEntries = reinterpret_cast<WaterVolumeTableEntry*>(list.table.GetCpuAddress() +
                                                                  list.table.GetLayout()->pMembers[0].offset);
        WaterVolumeTableEntry& entry = pEntries[index];
        entry.fogType = static_cast<f32>(item.fogType);
        entry.causticsRatio = item.causticsRatio;
        entry.mainVolume = (item.flags & MainFlags) != 0 ? 1.0f : 0.0f;
        entry.surfaceHeight = block.surface.m[1][3];
    }
    list.table.FlushCurrentCopy();
}

// ---- View system texture slots ----------------------------------------------

namespace {

/// Slot 22's texture: the scene object's own, else the system default the context's owner picks (null: none)
const SlotTextureView* GetSlot22Texture(const RmScene& scene, const agl::env::CubeManager* pProbes,
                                        const SystemTextureSet& systemTextures) {
    if ((scene.pCubeProbe->flags & agl::env::CubeCopyFlag::kEnabled) != 0) return scene.pCubeProbe->pTexture;
    if (pProbes == nullptr) return nullptr;
    return systemTextures.pSlot22[(pProbes->pool.mode & agl::env::CubeUnitPool::Mode_SecondSlot22) != 0 ? 1 : 0];
}

}  // namespace

void WriteViewSystemSlotsEnv(const SlotSource& source, const RmScene& scene, const agl::env::CubeManager* pProbes,
                             RmViewRecord& view, const EnvWaterSurface& surface, const SystemTextureSet& systemTextures) {
    const RmSkyGround& sky = *scene.pSkySource;
    if ((sky.flags & RmSkyGround::Flag_Copy) != 0 && (sky.flags & (RmSkyGround::Flag_Unk5 | RmSkyGround::Flag_Fog)) != 0) {
        view.SetTexture(SystemTextureSlot::kUser0, &sky.pFogSettings->texture);
    }

    const SlotObjectBd0& bd0 = *scene.pBd0;
    view.SetTexture(SystemTextureSlot::kUser1, &bd0.pEntries[bd0.count > 1 ? 1 : 0].view);
    view.SetTexture(SystemTextureSlot::kUnk12, &bd0.pEntries[0].pTexture->view);

    const u32 viewIndex = view.viewSlot;
    const bool simStopped = surface.timer <= 0.0f;
    const SlotTextureView* pSimTexture = systemTextures.pWaterSim;
    if (!simStopped) pSimTexture = &surface.pRecords[viewIndex < surface.viewCount ? viewIndex : 0].output;
    if (!simStopped || pSimTexture != nullptr) view.SetTexture(SystemTextureSlot::kGbufferShadow, pSimTexture);
    if (systemTextures.pSlot16 != nullptr) view.SetTexture(SystemTextureSlot::kUnk16, systemTextures.pSlot16);

    if ((source.flags & SlotSource::Flag_NoSlot22) == 0) {
        const SlotTextureView* pTexture = GetSlot22Texture(scene, pProbes, systemTextures);
        if (pTexture != nullptr) view.SetTexture(SystemTextureSlot::kUnk22, pTexture);
    }

    const SlotObjectBd8& bd8 = *scene.pBd8;
    view.SetTexture(SystemTextureSlot::kUnk14, &bd8.pEntries[viewIndex < bd8.count ? viewIndex : 0].pTexture->view);

    const bool ownTexture = (source.flags & SlotSource::Flag_OwnTexture) != 0;
    const SlotTextureView* pSlot26 = ownTexture ? &source.texture : systemTextures.pSlot26;
    if (pSlot26 != nullptr) view.SetTexture(SystemTextureSlot::kUnk26, pSlot26);
}

// ---- The water surface simulation -------------------------------------------

const agl::utl::ParameterTypeId WaterSurfaceParamTypeId{&WaterSurfaceParamTypeId};

namespace {

constexpr f32 kGridLookAhead = 8.0f;
constexpr s32 kGridHalfSize = 8;
constexpr f32 kCellsPerUnit = 16.0f;

/// The largest integer not above the value
s32 FloorToInt(f32 value) {
    const s32 whole = static_cast<s32>(value);
    return value < 0.0f && value != static_cast<f32>(whole) ? whole - 1 : whole;
}

/// The direction's unit vector; zero for (almost) no length
nn::util::Float3 Normalize(nn::util::Float3 v) {
    f32 length = std::sqrt(std::fma(v.z, v.z, std::fma(v.y, v.y, v.x * v.x)));
    if (length <= 9.094947e-14f) return {0.0f, 0.0f, 0.0f};
    if (length == std::numeric_limits<f32>::infinity()) {
        // (too long for the squares: scaled down first)
        constexpr f32 kRescale = 3.1298223e-20f;
        v = {v.x * kRescale, v.y * kRescale, v.z * kRescale};
        length = std::sqrt(std::fma(v.z, v.z, std::fma(v.y, v.y, v.x * v.x)));
    }
    const f32 inverse = 1.0f / length;
    return {v.x * inverse, v.y * inverse, v.z * inverse};
}

/// The height map parameters of the stage
const HeightMapParam* GetHeightMapParam(const GameBancParam& param) {
    return static_cast<const HeightMapParam*>(agl::utl::GetInheritedValue(
        &param, &GameBancParam::pHeightMapParam, &GameBancParam::ownHeightMapParam, GameBancParamTypeId));
}

/// The water's scale in a stage
f32 CalcStageScale(const GameBancParam& param) {
    const HeightMapParam* pHeightMap = GetHeightMapParam(param);
    const char* pHeightMapName = agl::utl::GetInheritedValue(pHeightMap, &HeightMapParam::pName, &HeightMapParam::ownName,
                                                             HeightMapParamTypeId);
    f32 scale = 4.0f;
    if (pHeightMapName[0] != '\0') {
        scale = static_cast<f32>(pHeightMap->GetLayers().GetTotalCount());
    }
    return CalcStageScale(param, scale);
}

f32 CalcScale(const WaterSurfaceGlobals& globals) {
    f32 scale = 4.0f;
    if (GameBancParamResource* pResource = AcquireStageResource(*globals.pStageOwner)) {
        scale = CalcStageScale(*pResource->pParam);
        ReleaseStageResource(pResource, globals.pReleaseQueue);
    }
    const bool inNamedEvent = globals.pEvent != nullptr && globals.pEvent->pName != nullptr;
    return inNamedEvent ? 10.0f : scale;
}

/// Flag_Unk6: cleared only with Flag_Unk5, no object's Flag_Unk9 and the player's value above 16
u32 CalcFlagUnk6(u32 flags, const WaterSurfaceGlobals& globals) {
    const bool cleared = (flags & EnvWaterSurface::Flag_Unk5) != 0 &&
                         ((globals.pObject878->flags | globals.pHeightSource->flags) & WaterHeightSource::Flag_Unk9) == 0 &&
                         !(globals.pPlayer->unk2b0 <= 16.0f);
    return cleared ? flags & ~EnvWaterSurface::Flag_Unk6 : flags | EnvWaterSurface::Flag_Unk6;
}

}  // namespace

void UpdateWaterSurface(EnvWaterSurface& surface, const RmModelScene& modelScene, const EnvView& view,
                        const WaterSurfaceGlobals& globals) {
    if (surface.state != 1) return;
    surface.flags = CalcFlagUnk6(surface.flags, globals);

    WaterSurfaceRecord& record = surface.pRecords[view.index < surface.viewCount ? view.index : 0];
    const WaterHeightSource& source = *globals.pHeightSource;
    record.hasHeight = source.heightBits != WaterHeightSource::NoHeight;
    const f32 height = record.hasHeight ? std::bit_cast<f32>(source.heightBits) : source.defaultHeight;

    const NamedCamera* pNamedCamera = FindNamedCamera(*globals.pCameraManager, "Main");
    if (pNamedCamera == nullptr) return;

    // The grid lies around a point in front of the camera
    const nn::util::Float3& eye = pNamedCamera->pCamera->getPos();
    const nn::util::Float3& at = pNamedCamera->pCamera->getAt();
    const nn::util::Float3 direction = Normalize({at.x - eye.x, at.y - eye.y, at.z - eye.z});
    record.centre = {std::fma(direction.x, kGridLookAhead, eye.x), height, std::fma(direction.z, kGridLookAhead, eye.z)};

    using Param = WaterSurfaceParam;
    const Param& param = *surface.pParamHolder->pParam;
    const f32 speed = param.Get(&Param::simulationSpeed, &Param::ownSimulationSpeed);
    const f32 subSteps = static_cast<f32>(param.Get(&Param::subStep, &Param::ownSubStep));

    const s32 oldOriginX = record.originX;
    const s32 oldOriginZ = record.originZ;
    record.cellX = FloorToInt(record.centre.x);
    record.cellZ = FloorToInt(record.centre.z);
    record.originX = record.cellX - kGridHalfSize;
    record.originZ = record.cellZ - kGridHalfSize;

    const f32 step = std::fabs(modelScene.waterTimeStep) <= 1e-4f ? 0.0f : speed / subSteps;
    if (step == 0.0f) {
        surface.flags |= EnvWaterSurface::Flag_Paused;
        return;
    }

    WaterSurfaceBlock block;
    block.scale = CalcScale(globals);
    record.block.FlipCopy();
    block.delta.x = static_cast<f32>(record.originX - oldOriginX) * kCellsPerUnit;
    block.delta.y = static_cast<f32>(record.originZ - oldOriginZ) * kCellsPerUnit;
    block.origin.x = static_cast<f32>(record.originX) * kCellsPerUnit;
    block.origin.y = static_cast<f32>(record.originZ) * kCellsPerUnit;
    block.velocityDamping = (param.Get(&Param::velocityDamping, &Param::ownVelocityDamping) - 1.0f) * step + 1.0f;
    block.heightDamping = (param.Get(&Param::heightDamping, &Param::ownHeightDamping) - 1.0f) * step + 1.0f;
    block.step = step;
    block.normalOffset = param.Get(&Param::normalOffset, &Param::ownNormalOffset);
    block.time = surface.time;
    block.velocityDiff = param.Get(&Param::velocityDiff, &Param::ownVelocityDiff);
    block.heightDiff = param.Get(&Param::heightDiff, &Param::ownHeightDiff);
    block.unk2c = 1.0f;
    block.normalHeight = param.Get(&Param::normalHeight, &Param::ownNormalHeight) * 8.0f;
    block.waterDepth = param.Get(&Param::waterDepth, &Param::ownWaterDepth);
    block.centre = record.centre;

    if (GameBancParamResource* pResource = AcquireStageResource(*globals.pStageOwner)) {
        const GameBancParam& stage = *pResource->pParam;
        const HeightMapGlobals heightMap{globals.pFlagTable, globals.pObject878, globals.pStageOwner, globals.pReleaseQueue};
        CalcHeightMapWords(height, block.heightMap[0], block.heightMap[1], *GetHeightMapParam(stage), 0, heightMap);
        const u32 unk2c4 = agl::utl::GetInheritedValue(&stage, &GameBancParam::unk2c4, &GameBancParam::ownUnk2c4,
                                                       GameBancParamTypeId);
        surface.flags &= ~EnvWaterSurface::Flag_Variation3;
        if (unk2c4 == 15) surface.flags |= EnvWaterSurface::Flag_Variation3;
        ReleaseStageResource(pResource, globals.pReleaseQueue);
    }

    nn::util::CopyMemory(record.block.GetCpuAddress() + record.block.GetLayout()->pMembers[0].offset, &block,
                         sizeof(block));
    record.block.FlushCurrentCopy();

    surface.time += step;
    surface.words.x = static_cast<f32>(record.originX) / kCellsPerUnit;
    surface.words.y = static_cast<f32>(record.originZ) / kCellsPerUnit;
    surface.words.z = 1.0f / kCellsPerUnit;
    surface.words.w = 1.0f / kCellsPerUnit;
    surface.flags |= EnvWaterSurface::Flag_Run;
}

}  // namespace gsys
