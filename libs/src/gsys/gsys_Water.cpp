#include "gsys/gsys_Water.h"

#include "agl/agl_CubeMap.h"

#include <bit>
#include <limits>

#include "engine/engine_Calls.h"
#include "gsys/gsys_ModelUnit.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/util/util_Math.h"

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

nn::util::MatrixRowMajor4x3f CalcScaledInstanceMatrix(const ModelInstance& instance, const nn::util::MatrixRowMajor4x3f* pPost) {
    const auto& m = instance.matrix.m;
    const nn::util::Float3& scale = instance.scale;
    nn::util::MatrixRowMajor4x3f out;
    for (s32 r = 0; r < 3; ++r) {
        out.m[r][0] = m[r][0] * scale.x;
        out.m[r][1] = m[r][1] * scale.y;
        out.m[r][2] = m[r][2] * scale.z;
        out.m[r][3] = m[r][3];
    }
    return pPost != nullptr ? Multiply(out, *pPost) : out;
}

nn::util::MatrixRowMajor4x3f WaterVolumeModel::AskWorldMatrix() const {
    nn::util::MatrixRowMajor4x3f out;
    if (engine::IsEngineObject(this)) {
        // (the engine's model is a unit: its bone 0's)
        reinterpret_cast<const ModelUnit*>(this)->CalcBoneWorldMatrix(&out, 0);
    } else {
        GetWorldMatrix(&out, nullptr);
    }
    return out;
}

void BuildWaterVolumeViewList(WaterVolumeObject& object, u32 view, const sead::Frustum& frustum) {
    if (!NN_UTIL_HAS_ANY(object.flags, WaterVolumeObjectFlag::Enabled)) return;

    WaterVolumeViewList& list = object.pViewLists[view < object.viewCount ? view : 0];
    list.count = 0;
    list.hasActorVolume = 0;
    list.hasModelVolume = 0;

    const u32 viewBit = 1u << (view & 31);
    for (s32 i = 0; i < object.itemCount; ++i) {
        WaterVolumeItem* pItem = object.ppItems[i];
        const bool fromModel = NN_UTIL_HAS_ANY(pItem->flags, WaterVolumeItemFlag::FromModel);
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
        if (!NN_UTIL_HAS_ANY(item.flags, WaterVolumeItemFlag::FromModel)) {
            block.world = item.world;
            block.surface = Multiply(item.world, surface);
        } else {
            if (item.pModel->pInstanceSet == nullptr) {
                block.world = item.pModel->AskWorldMatrix();
            } else {
                block.world = CalcScaledInstanceMatrix(*item.pInstance, nullptr);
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

        constexpr WaterVolumeItemFlag MainFlags = WaterVolumeItemFlag::MainVolume | WaterVolumeItemFlag::FollowMainHeight;
        auto* pEntries = reinterpret_cast<WaterVolumeTableEntry*>(list.table.GetCpuAddress() +
                                                                  list.table.GetLayout()->pMembers[0].offset);
        WaterVolumeTableEntry& entry = pEntries[index];
        entry.fogType = static_cast<f32>(item.fogType);
        entry.causticsRatio = item.causticsRatio;
        entry.mainVolume = NN_UTIL_HAS_ANY(item.flags, MainFlags) ? 1.0f : 0.0f;
        entry.surfaceHeight = block.surface.m[1][3];
    }
    list.table.FlushCurrentCopy();
}

// ---- View system texture slots ----------------------------------------------

namespace {

/// Slot 22's texture: the scene object's own, else the system default the context's owner picks (null: none)
const agl::TextureSamplerData* GetSlot22Texture(const RmScene& scene, const agl::env::CubeManager* pProbes,
                                        const agl::PrimitiveTextures& systemTextures) {
    if ((scene.pCubeProbe->flags & agl::env::CubeCopyFlag::kEnabled) != 0) return scene.pCubeProbe->pTexture;
    if (pProbes == nullptr) return nullptr;
    // (BlackCubeArray follows BlackCube)
    const s32 second = (pProbes->pool.mode & agl::env::CubeUnitPool::Mode_Array) != 0 ? 1 : 0;
    return systemTextures.pTextures[static_cast<s32>(agl::PrimitiveTexture::BlackCube) + second];
}

}  // namespace

void WriteViewSystemSlotsEnv(const SlotSource& source, const RmScene& scene, const agl::env::CubeManager* pProbes,
                             RmViewRecord& view, const EnvWaterSurface& surface, const agl::PrimitiveTextures& systemTextures) {
    const RmSkyGround& sky = *scene.pSkySource;
    if (NN_UTIL_HAS_ANY(sky.flags, RmSkyGroundFlag::Copy) &&
        NN_UTIL_HAS_ANY(sky.flags, RmSkyGroundFlag::Unk5 | RmSkyGroundFlag::Fog)) {
        view.SetTexture(SystemTextureSlot::kUser0, &sky.pFogSettings->texture);
    }

    const SlotObjectBd0& bd0 = *scene.pBd0;
    view.SetTexture(SystemTextureSlot::kUser1, &bd0.pEntries[bd0.count > 1 ? 1 : 0].view);
    view.SetTexture(SystemTextureSlot::kUnk12, &bd0.pEntries[0].pTexture->view);

    const u32 viewIndex = view.viewSlot;
    const bool simStopped = surface.timer <= 0.0f;
    const agl::TextureSamplerData* pSimTexture = systemTextures.Get(agl::PrimitiveTexture::Black2D);
    if (!simStopped) pSimTexture = &surface.pRecords[viewIndex < surface.viewCount ? viewIndex : 0].output;
    if (!simStopped || pSimTexture != nullptr) view.SetTexture(SystemTextureSlot::kGbufferShadow, pSimTexture);
    if (const agl::TextureSamplerData* pWhite = systemTextures.Get(agl::PrimitiveTexture::White2D)) view.SetTexture(SystemTextureSlot::kUnk16, pWhite);

    if (!NN_UTIL_HAS_ANY(source.flags, WaterSlotSourceFlag::NoSlot22)) {
        const agl::TextureSamplerData* pTexture = GetSlot22Texture(scene, pProbes, systemTextures);
        if (pTexture != nullptr) view.SetTexture(SystemTextureSlot::kUnk22, pTexture);
    }

    const SlotObjectBd8& bd8 = *scene.pBd8;
    view.SetTexture(SystemTextureSlot::kUnk14, &bd8.pEntries[viewIndex < bd8.count ? viewIndex : 0].pTexture->view);

    const bool ownTexture = NN_UTIL_HAS_ANY(source.flags, WaterSlotSourceFlag::OwnTexture);
    const agl::TextureSamplerData* pSlot26 = ownTexture ? &source.texture : systemTextures.Get(agl::PrimitiveTexture::Black2DArray);
    if (pSlot26 != nullptr) view.SetTexture(SystemTextureSlot::kUnk26, pSlot26);
}

// ---- The water surface simulation -------------------------------------------

const agl::utl::ParameterTypeId WaterSurfaceParamTypeId{&engine::pWaterSurfaceParamType, engine::pParamTypeVtable};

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
    f32 length = nn::util::math::sqrt(nn::util::math::fma(v.z, v.z, nn::util::math::fma(v.y, v.y, v.x * v.x)));
    if (length <= 9.094947e-14f) return {0.0f, 0.0f, 0.0f};
    if (length == std::numeric_limits<f32>::infinity()) {
        // (too long for the squares: scaled down first)
        constexpr f32 kRescale = 3.1298223e-20f;
        v = {v.x * kRescale, v.y * kRescale, v.z * kRescale};
        length = nn::util::math::sqrt(nn::util::math::fma(v.z, v.z, nn::util::math::fma(v.y, v.y, v.x * v.x)));
    }
    const f32 inverse = 1.0f / length;
    return {v.x * inverse, v.y * inverse, v.z * inverse};
}

/// The height map parameters of the stage
const HeightMapParam* GetHeightMapParam(const GameBancParam& param) {
    return static_cast<const HeightMapParam*>(param.Inherited<&GameBancParam::pHeightMapParam>());
}

/// The water's scale in a stage
f32 CalcStageScale(const GameBancParam& param) {
    const HeightMapParam* pHeightMap = GetHeightMapParam(param);
    const char* pHeightMapName = pHeightMap->Inherited<&HeightMapParam::pName>();
    f32 scale = 4.0f;
    if (pHeightMapName[0] != '\0') {
        scale = static_cast<f32>(pHeightMap->Inherited<&HeightMapParam::layers>().GetTotalCount());
    }
    return CalcStageScale(param, scale);
}

f32 CalcScale() {
    f32 scale = 4.0f;
    if (GameBancParamResource* pResource = AcquireStageResource(*s_pStageOwner)) {
        scale = CalcStageScale(*pResource->pParam);
        ReleaseStageResource(pResource, s_pReleaseQueue);
    }
    const bool inNamedEvent = s_pEventManager != nullptr && s_pEventManager->pPlaying != nullptr;
    return inNamedEvent ? 10.0f : scale;
}

/// Flag_Unk6: cleared only with Flag_Unk5, no object's Flag_Unk9 and the player's value above 16
u32 CalcFlagUnk6(u32 flags) {
    const bool cleared = (flags & EnvWaterSurface::Flag_Unk5) != 0 &&
                         !NN_UTIL_HAS_ANY(static_cast<WaterHeightSourceFlag>(s_pWaterObject878->flags) | s_pWaterHeightSource->flags,
                                          WaterHeightSourceFlag::Unk9) &&
                         !(s_pEnvPlayer->unk2b0 <= 16.0f);
    return cleared ? flags & ~EnvWaterSurface::Flag_Unk6 : flags | EnvWaterSurface::Flag_Unk6;
}

}  // namespace

void UpdateWaterSurface(EnvWaterSurface& surface, const RmModelScene& modelScene, const EnvView& view) {
    if (surface.state != 1) return;
    surface.flags = CalcFlagUnk6(surface.flags);

    WaterSurfaceRecord& record = surface.pRecords[view.index < surface.viewCount ? view.index : 0];
    const WaterHeightSource& source = *s_pWaterHeightSource;
    record.hasHeight = source.heightBits != WaterHeightSource::NoHeight;
    const f32 height = record.hasHeight ? std::bit_cast<f32>(source.heightBits) : source.defaultHeight;

    const NamedCamera* pNamedCamera = FindNamedCamera(*s_pCameraManager, "Main");
    if (pNamedCamera == nullptr) return;

    // The grid lies around a point in front of the camera
    const nn::util::Float3& eye = pNamedCamera->pCamera->getPos();
    const nn::util::Float3& at = pNamedCamera->pCamera->getAt();
    const nn::util::Float3 direction = Normalize({at.x - eye.x, at.y - eye.y, at.z - eye.z});
    record.centre = {nn::util::math::fma(direction.x, kGridLookAhead, eye.x), height, nn::util::math::fma(direction.z, kGridLookAhead, eye.z)};

    using Param = WaterSurfaceParam;
    const Param& param = *surface.pParamHolder->pParam;
    const f32 speed = param.Inherited<&Param::simulationSpeed>();
    const f32 subSteps = static_cast<f32>(param.Inherited<&Param::subStep>());

    const s32 oldOriginX = record.originX;
    const s32 oldOriginZ = record.originZ;
    record.cellX = FloorToInt(record.centre.x);
    record.cellZ = FloorToInt(record.centre.z);
    record.originX = record.cellX - kGridHalfSize;
    record.originZ = record.cellZ - kGridHalfSize;

    const f32 step = nn::util::math::fabs(modelScene.waterTimeStep) <= 1e-4f ? 0.0f : speed / subSteps;
    if (step == 0.0f) {
        surface.flags |= EnvWaterSurface::Flag_Paused;
        return;
    }

    WaterSurfaceBlock block;
    block.scale = CalcScale();
    record.block.FlipCopy();
    block.delta.x = static_cast<f32>(record.originX - oldOriginX) * kCellsPerUnit;
    block.delta.y = static_cast<f32>(record.originZ - oldOriginZ) * kCellsPerUnit;
    block.origin.x = static_cast<f32>(record.originX) * kCellsPerUnit;
    block.origin.y = static_cast<f32>(record.originZ) * kCellsPerUnit;
    block.velocityDamping = (param.Inherited<&Param::velocityDamping>() - 1.0f) * step + 1.0f;
    block.heightDamping = (param.Inherited<&Param::heightDamping>() - 1.0f) * step + 1.0f;
    block.step = step;
    block.normalOffset = param.Inherited<&Param::normalOffset>();
    block.time = surface.time;
    block.velocityDiff = param.Inherited<&Param::velocityDiff>();
    block.heightDiff = param.Inherited<&Param::heightDiff>();
    block.unk2c = 1.0f;
    block.normalHeight = param.Inherited<&Param::normalHeight>() * 8.0f;
    block.waterDepth = param.Inherited<&Param::waterDepth>();
    block.centre = record.centre;

    if (GameBancParamResource* pResource = AcquireStageResource(*s_pStageOwner)) {
        const GameBancParam& stage = *pResource->pParam;
        CalcHeightMapWords(height, block.heightMap[0], block.heightMap[1], *GetHeightMapParam(stage), 0);
        const u32 envEffectType = stage.Inherited<&GameBancParam::envEffectType>();
        surface.flags &= ~EnvWaterSurface::Flag_Variation3;
        if (envEffectType == 15) surface.flags |= EnvWaterSurface::Flag_Variation3;
        ReleaseStageResource(pResource, s_pReleaseQueue);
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
