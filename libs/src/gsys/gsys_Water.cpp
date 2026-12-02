#include "gsys/gsys_Water.h"

#include <cmath>
#include <cstring>

#include "nvn/nvn_Enum.h"

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Memory.h"

namespace gsys {

namespace {

constexpr f32 kSurfaceAngle = -0.7853981633974483f;  // -pi / 4
constexpr f32 kSurfaceLift = 0.5f;
constexpr f32 kDirEpsilon = 9.094947e-14f;
constexpr f32 kPauseEpsilon = 1e-4f;
constexpr f32 kLookAhead = 8.0f;
constexpr s32 kOriginOffset = 8;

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

bool NameEquals(const char* a, const char* b) {
    if (a == b) return true;
    if (!a || !b) return false;
    return std::strcmp(a, b) == 0;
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
                item.pModel->GetWorldMatrix(&block.world, nullptr);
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
const SlotTextureView* GetSlot22Texture(const SlotScene& scene, const SlotContext& context,
                                        const SystemTextureSet& systemTextures) {
    if ((scene.pBf0->flags & SlotObjectBf0::Flag_HasTexture) != 0) return scene.pBf0->pTexture;
    if (context.pOwner == nullptr) return nullptr;
    return systemTextures.pSlot22[context.pOwner->flags & 1];
}

}  // namespace

void WriteViewSystemSlotsEnv(const SlotSource& source, const SlotScene& scene, const SlotContext& context,
                             RmViewRecord& view, const SlotWaterSim& sim, const SystemTextureSet& systemTextures) {
    const SlotSky& sky = *scene.pSky;
    if ((sky.flags & SlotSky::Flag_Unk2) != 0 && (sky.flags & (SlotSky::Flag_Unk5 | SlotSky::Flag_Unk6)) != 0) {
        view.SetTexture(SystemTextureSlot::kUser0, &sky.pTexture->view);
    }

    const SlotObjectBd0& bd0 = *scene.pBd0;
    view.SetTexture(SystemTextureSlot::kUser1, &bd0.pEntries[bd0.count > 1 ? 1 : 0].view);
    view.SetTexture(SystemTextureSlot::kUnk12, &bd0.pEntries[0].pTexture->view);

    const u32 viewIndex = view.viewSlot;
    const bool simStopped = sim.timer <= 0.0f;
    const SlotTextureView* pSimTexture = systemTextures.pWaterSim;
    if (!simStopped) pSimTexture = &sim.pRecords[viewIndex < sim.viewCount ? viewIndex : 0].output;
    if (!simStopped || pSimTexture != nullptr) view.SetTexture(SystemTextureSlot::kGbufferShadow, pSimTexture);
    if (systemTextures.pSlot16 != nullptr) view.SetTexture(SystemTextureSlot::kUnk16, systemTextures.pSlot16);

    if ((source.flags & SlotSource::Flag_NoSlot22) == 0) {
        const SlotTextureView* pTexture = GetSlot22Texture(scene, context, systemTextures);
        if (pTexture != nullptr) view.SetTexture(SystemTextureSlot::kUnk22, pTexture);
    }

    const SlotObjectBd8& bd8 = *scene.pBd8;
    view.SetTexture(SystemTextureSlot::kUnk14, &bd8.pEntries[viewIndex < bd8.count ? viewIndex : 0].pTexture->view);

    const bool ownTexture = (source.flags & SlotSource::Flag_OwnTexture) != 0;
    const SlotTextureView* pSlot26 = ownTexture ? &source.texture : systemTextures.pSlot26;
    if (pSlot26 != nullptr) view.SetTexture(SystemTextureSlot::kUnk26, pSlot26);
}

// ---- Water surface simulation update ----------------------------------------

const WaterSimParam* ResolveWaterSimParam(const WaterSimParam* pParam, WaterSimParamField field) {
    const u32 idx = static_cast<u32>(field);
    while (pParam && (pParam->own[idx] & 1u) == 0 && pParam->pParent) {
        pParam = pParam->pParent;
    }
    return pParam;
}

s32 SumWaterIntParam(const WaterIntParam* pParam) {
    if (!pParam) return 0;
    const s32 parentSum = pParam->pParent ? SumWaterIntParam(pParam->pParent) : 0;
    return static_cast<s32>(static_cast<u32>(parentSum) + static_cast<u32>(pParam->value));
}

void UpdateWaterSurfaceSim(WaterSurfaceSim* pSim,
                           const WaterSimFrame* pFrame,
                           const WaterSimView* pView,
                           const WaterSimGlobals& globals,
                           WaterSimCubo& cubo) {
    if (pSim->state != 1) return;

    u32 flags = pSim->flags;
    WaterHeightSource* pHeightSrc = globals.pHeightSource;
    if ((flags & WaterSimFlag::kBit5) == 0) {
        flags |= WaterSimFlag::kBit6;
    } else if (((globals.extraFlags | pHeightSrc->flags) & (1u << 9)) != 0) {
        flags |= WaterSimFlag::kBit6;
    } else if (!(globals.cameraDistance <= 16.0f)) {
        flags &= ~WaterSimFlag::kBit6;
    } else {
        flags |= WaterSimFlag::kBit6;
    }
    pSim->flags = flags;

    const u32 v = pSim->viewCount > pView->index ? pView->index : 0u;
    WaterSimRecord* pRec = &pSim->pRecords[v];
    f32 height = 0.0f;
    if (std::isnan(pHeightSrc->height)) {
        pRec->hasHeight = 0;
        height = pHeightSrc->heightDefault;
    } else {
        pRec->hasHeight = 1;
        height = pHeightSrc->height;
    }

    const WaterCameraRecord* pCamRec = globals.pMainCamera;
    if (!pCamRec) return;

    const f32 ex = pCamRec->eye[0];
    const f32 ey = pCamRec->eye[1];
    const f32 ez = pCamRec->eye[2];
    const f32 dx = pCamRec->look[0] - ex;
    const f32 dy = pCamRec->look[1] - ey;
    const f32 dz = pCamRec->look[2] - ez;
    const f32 len = std::sqrt(dx * dx + dy * dy + dz * dz);
    f32 nx = 0.0f;
    f32 nz = 0.0f;
    if (len > kDirEpsilon && std::isfinite(len)) {
        const f32 invLen = 1.0f / len;
        nx = dx * invLen;
        nz = dz * invLen;
    }

    const f32 cx = ex + nx * kLookAhead;
    const f32 cz = ez + nz * kLookAhead;
    pRec->height = height;
    pRec->centreX = cx;
    pRec->centreZ = cz;

    const WaterSimParam* pRoot = pSim->pParamHolder->pParam;
    const f32 speed = ResolveWaterSimParam(pRoot, WaterSimParamField::SimulationSpeed)->simulationSpeed;
    const f32 subStep = static_cast<f32>(ResolveWaterSimParam(pRoot, WaterSimParamField::SubStep)->subStep);

    const s32 oldX = pRec->originX;
    const s32 oldZ = pRec->originZ;
    const s32 floorX = static_cast<s32>(std::floor(cx));
    const s32 floorZ = static_cast<s32>(std::floor(cz));
    const s32 originX = floorX - kOriginOffset;
    const s32 originZ = floorZ - kOriginOffset;
    pRec->floorX = floorX;
    pRec->floorZ = floorZ;
    pRec->originX = originX;
    pRec->originZ = originZ;

    const f32 step = std::fabs(pFrame->timeStep) <= kPauseEpsilon ? 0.0f : (speed / subStep);
    if (step == 0.0f) {
        pSim->flags |= WaterSimFlag::kPaused;
        return;
    }

    f32 scale = 4.0f;
    if (globals.pStageName != nullptr) {
        if (NameEquals(globals.pStageName, "HyruleField_Adult") ||
            NameEquals(globals.pStageName, "HyruleField_Child")) {
            scale = 1.0f;
        } else if (NameEquals(globals.pStageName, "KakarikoVillage") || NameEquals(globals.pStageName, "Dungeon")) {
            scale = 2.0f;
        } else {
            scale = globals.envScale;
        }
    }
    if (globals.forceScale10) scale = 10.0f;

    agl::UniformBlock& blk = pRec->cubo;
    blk.FlipCopy();

    cubo.delta[0] = static_cast<f32>(originX - oldX) * 16.0f;
    cubo.delta[1] = static_cast<f32>(originZ - oldZ) * 16.0f;
    cubo.origin[0] = static_cast<f32>(originX) * 16.0f;
    cubo.origin[1] = static_cast<f32>(originZ) * 16.0f;

    const f32 velDamp = ResolveWaterSimParam(pRoot, WaterSimParamField::VelocityDamping)->velocityDamping;
    const f32 hgtDamp = ResolveWaterSimParam(pRoot, WaterSimParamField::HeightDamping)->heightDamping;
    cubo.velocityDamping = (velDamp - 1.0f) * step + 1.0f;
    cubo.heightDamping = (hgtDamp - 1.0f) * step + 1.0f;
    cubo.step = step;
    cubo.normalOffset = ResolveWaterSimParam(pRoot, WaterSimParamField::NormalOffset)->normalOffset;
    cubo.time = pSim->time;
    cubo.velocityDiff = ResolveWaterSimParam(pRoot, WaterSimParamField::VelocityDiff)->velocityDiff;
    cubo.heightDiff = ResolveWaterSimParam(pRoot, WaterSimParamField::HeightDiff)->heightDiff;
    cubo.one = 1.0f;
    cubo.normalHeight8 = ResolveWaterSimParam(pRoot, WaterSimParamField::NormalHeight)->normalHeight * 8.0f;
    cubo.zero34 = 0;
    cubo.waterDepth = ResolveWaterSimParam(pRoot, WaterSimParamField::WaterDepth)->waterDepth;
    cubo.zero40[0] = cubo.zero40[1] = cubo.zero40[2] = cubo.zero40[3] = 0;
    cubo.centreX = cx;
    cubo.height = height;
    cubo.centreZ = cz;
    cubo.scale = scale;

    if (globals.hasHeightMap) {
        nn::util::CopyMemory(cubo.heightMap, globals.heightMap, sizeof(cubo.heightMap));
    }
    if (globals.pStageName != nullptr) {
        pSim->flags =
            (pSim->flags & ~WaterSimFlag::kVariation3) | (globals.stageVariation == 0xfu ? WaterSimFlag::kVariation3 : 0u);
    }

    nn::util::CopyMemory(blk.GetCpuAddress() + blk.GetLayout()->pMembers[0].offset, &cubo, sizeof(WaterSimCubo));
    blk.FlushCurrentCopy();

    pSim->time += step;
    pSim->words[0] = static_cast<f32>(originX) * 0.0625f;
    pSim->words[1] = static_cast<f32>(originZ) * 0.0625f;
    pSim->words[2] = 0.0625f;
    pSim->words[3] = 0.0625f;
    pSim->flags |= WaterSimFlag::kRun;
}

}  // namespace gsys

namespace agl::detail {

__attribute__((weak)) void FlushMappedRange(MemoryPool*, s64, s64) {}

}  // namespace agl::detail
