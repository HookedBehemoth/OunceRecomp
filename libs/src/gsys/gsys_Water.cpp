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
constexpr u8 kCopyCountMask = 0x0fu;
constexpr u32 kCurrentCopyShift = 4u;

struct ViewPoint {
    f32 x;
    f32 y;
    f32 z;
};

ViewPoint TransformToView(const sead::Frustum& frustum, f32 x, f32 y, f32 z) {
    const auto& c = frustum.view44.m;
    return {
        c[0][0] * x + c[1][0] * y + c[2][0] * z + c[3][0],
        c[0][1] * x + c[1][1] * y + c[2][1] * z + c[3][1],
        c[0][2] * x + c[1][2] * y + c[2][2] * z + c[3][2],
    };
}

bool SphereInFrustum(const sead::Frustum& frustum, const ViewPoint& p, f32 r) {
    const f32 negZ = -p.z;
    if (frustum.nearZ - r > negZ) return false;
    if (frustum.farZ < negZ - r) return false;
    f32 maxDist = -1e38f;
    for (s32 j = 0; j < 4; ++j) {
        const auto& s = frustum.sidePlanes[j];
        const f32 d = s.x * p.x + s.y * p.y + s.z * p.z - s.w;
        if (std::isnan(d)) return false;
        if (j == 0 || d > maxDist) maxDist = d;
    }
    return maxDist < r;
}

void AppendVolumeItem(ViewVolumeList& list, s32& k, WaterVolumeItem* pItem) {
    if (k >= list.capacity) return;
    list.ppItems[k] = pItem;
    k = list.count + 1;
    list.count = k;
}

u32 FlipBlockCopy(WaterGpuBlock& blk) {
    const u8 state = blk.copyState;
    const u32 copy = (~(static_cast<u32>(state) >> kCurrentCopyShift)) & 1u;
    blk.copyState = static_cast<u8>((state & kCopyCountMask) | (copy << kCurrentCopyShift));
    return copy;
}

u8* ComputeBlockCopyCpu(WaterGpuBlock& blk, u32 copy) {
    const u32 align = blk.alignment != 0 ? blk.alignment : WaterDefaultUboAlignment;
    const u32 aligned = (blk.copySize + align - 1u) & ~(align - 1u);
    const u64 byteOff = static_cast<u64>(copy) * static_cast<u64>(blk.copyStride) * static_cast<u64>(aligned) + blk.offset;
    blk.pCurrentCpu = blk.pCpuBase ? blk.pCpuBase + byteOff : nullptr;
    return blk.pCurrentCpu;
}

void FlushBlockCopy(const WaterGpuBlock& blk) {
    agl::detail::MemoryPool* pPool = blk.pMemoryPool;
    if (!pPool || (pPool->GetNvnFlags() & nvn::MemoryPoolFlags_CpuCached) == 0) return;
    const u32 copy = static_cast<u32>(blk.copyState) >> kCurrentCopyShift;
    const u32 align = blk.alignment != 0 ? blk.alignment : WaterDefaultUboAlignment;
    const u32 aligned = (blk.copySize + align - 1u) & ~(align - 1u);
    const u64 start = static_cast<u64>(copy) * static_cast<u64>(blk.copyStride) * static_cast<u64>(aligned) + blk.offset;
    const u64 lo = start & ~(WaterFlushGranule - 1u);
    const u64 hi = (start + blk.copySize + (WaterFlushGranule - 1u)) & ~(WaterFlushGranule - 1u);
    agl::detail::FlushMappedRange(pPool, static_cast<s64>(lo), static_cast<s64>(hi - lo));
}

inline void SetSystemSlot(ViewSystemSlots* pSlots, s32 k, u64 texture) {
    pSlots->texture[k] = texture;
    pSlots->state[k].bits = static_cast<u8>(pSlots->state[k].bits & ~SlotStateFlag::kDefault);
}

bool NameEquals(const char* a, const char* b) {
    if (a == b) return true;
    if (!a || !b) return false;
    return std::strcmp(a, b) == 0;
}

}  // namespace

// ---- Water volume view list -------------------------------------------------

void CalcScaledInstanceMatrix(const WaterVolumeInstance& inst, f32 out[3][4], const f32 (*post)[4]) {
    for (s32 k = 0; k < 3; ++k) {
        for (s32 j = 0; j < 3; ++j) out[k][j] = inst.matrix[k][j] * inst.scale[j];
        out[k][3] = inst.matrix[k][3];
    }
    if (!post) return;

    f32 rows[3][4];
    nn::util::CopyMemory(rows, out, sizeof(rows));
    for (s32 k = 0; k < 3; ++k) {
        for (s32 l = 0; l < 4; ++l) {
            const f32 v = rows[k][0] * post[0][l] + rows[k][1] * post[1][l] + rows[k][2] * post[2][l];
            out[k][l] = (l == 3 ? rows[k][3] : 0.0f) + v;
        }
    }
}

void BuildWaterVolumeViewList(WaterVolumeObject& obj, u32 view, const sead::Frustum& frustum) {
    if ((obj.flags & WaterObjectFlag::kEnabled) == 0) return;

    const u32 v = view < obj.viewCount ? view : 0u;
    ViewVolumeList& list = obj.pViewLists[v];
    list.count = 0;
    list.plainListed = 0;
    list.modelListed = 0;

    if (obj.itemCount > 0) {
        const u32 viewBit = 1u << (view & 31u);
        s32 k = 0;
        for (s32 i = 0; i < obj.itemCount; ++i) {
            WaterVolumeItem* pItem = obj.ppItems[i];
            if ((pItem->flags & WaterVolumeItemFlag::kFromModel) == 0) {
                const ViewPoint p = TransformToView(frustum, pItem->sphere[0], pItem->sphere[1], pItem->sphere[2]);
                if (SphereInFrustum(frustum, p, pItem->sphere[3])) {
                    list.plainListed = 1;
                    AppendVolumeItem(list, k, pItem);
                }
            } else {
                const WaterVolumeModel* pModel = pItem->pModel;
                const f32* pSphere = nullptr;
                bool maskedIn = false;
                if (!pModel->hasInstanceSet) {
                    if ((pModel->viewMask & viewBit) != 0 && (pModel->viewResult & viewBit) != 0) {
                        pSphere = pModel->pSphere;
                        maskedIn = true;
                    }
                } else {
                    const WaterVolumeInstance* pInst = pItem->pInstance;
                    if ((pInst->flags & WaterInstanceFlag::kDraw) != 0 && (pInst->viewMask & viewBit) != 0) {
                        pSphere = pInst->pWorldSphere;
                        maskedIn = true;
                    }
                }
                if (maskedIn && pSphere) {
                    const ViewPoint p = TransformToView(frustum, pSphere[0], pSphere[1], pSphere[2]);
                    if (SphereInFrustum(frustum, p, pSphere[3])) {
                        list.modelListed = 1;
                        AppendVolumeItem(list, k, pItem);
                    }
                }
            }
        }
    }

    f32 sinVal = 0.0f;
    f32 cosVal = 0.0f;
    nn::util::SinCos(&sinVal, &cosVal, kSurfaceAngle);

    WaterGpuBlock& table = list.table;
    const u32 tableCopy = FlipBlockCopy(table);
    ComputeBlockCopyCpu(table, tableCopy);

    if (list.count > 0) {
        const f32 twoS = 2.0f * sinVal;
        const f32 twoC = 2.0f * cosVal;
        const f32 s6 = -(sinVal * twoS);
        const f32 s4 = sinVal * twoC;
        const f32 rotA[4] = {1.0f, 0.0f, 0.0f, 0.0f};
        const f32 rotB[4] = {0.0f, 1.0f + s6, -s4, kSurfaceLift};
        const f32 rotC[4] = {0.0f, s4, 1.0f + s6, 0.0f};

        WaterVolumeBlock frame{};
        for (s32 i = 0; i < list.count; ++i) {
            WaterVolumeItem& item = *list.ppItems[i];
            f32 row1W = 0.0f;
            if ((item.flags & WaterVolumeItemFlag::kFromModel) == 0) {
                nn::util::CopyMemory(frame.world, item.world, sizeof(frame.world));
                for (s32 r = 0; r < 3; ++r) {
                    for (s32 l = 0; l < 4; ++l) {
                        const f32 init = l == 3 ? item.world[r][3] : 0.0f;
                        frame.surface[r][l] = init + item.world[r][0] * rotA[l] + item.world[r][1] * rotB[l] +
                                              item.world[r][2] * rotC[l];
                    }
                }
                row1W = frame.surface[1][3];
            } else {
                WaterVolumeModel& model = *item.pModel;
                if (!model.hasInstanceSet) {
                    if (model.pGetWorldMatrix) model.pGetWorldMatrix(model, frame);
                } else {
                    CalcScaledInstanceMatrix(*item.pInstance, frame.world, nullptr);
                }
                nn::util::CopyMemory(frame.surface, frame.world, sizeof(frame.surface));
                row1W = frame.world[1][3];
            }

            const s32 idx = !item.isModelItem ? static_cast<s32>(item.slot)
                                              : static_cast<s32>(item.slot) + WaterModelIndexBase;
            frame.index[0] = static_cast<f32>(idx);
            frame.index[1] = 0.0f;
            frame.index[2] = 0.0f;
            frame.index[3] = 0.0f;

            WaterGpuBlock& blk = *list.ppVolumeBlocks[idx];
            const u32 blkCopy = FlipBlockCopy(blk);
            u8* pBlkCpu = ComputeBlockCopyCpu(blk, blkCopy);
            if (pBlkCpu && blk.pLayout && blk.pLayout->pEntries) {
                nn::util::CopyMemory(pBlkCpu + blk.pLayout->pEntries[0].offset, &frame, WaterVolumeBlockSize);
            }
            FlushBlockCopy(blk);

            const f32 mainWord = (item.flags & (WaterVolumeItemFlag::kIsMainVolume | WaterVolumeItemFlag::kFollowMainHeight)) != 0
                                     ? 1.0f
                                     : 0.0f;
            if (table.pCurrentCpu && table.pLayout && table.pLayout->pEntries) {
                u8* pEntry = table.pCurrentCpu + table.pLayout->pEntries[0].offset +
                             (static_cast<u64>(static_cast<s64>(idx)) << 4);
                const f32 words[4] = {static_cast<f32>(item.fogType), item.causticsRatio, mainWord, row1W};
                nn::util::CopyMemory(pEntry, words, sizeof(words));
            }
        }
    }

    FlushBlockCopy(table);
}

// ---- View system texture slots ----------------------------------------------

void WriteViewSystemSlotsEnv(const SlotSource* pSrc,
                             const SlotScene* pScene,
                             const SlotCtx* pCtx,
                             ViewSystemSlots* pSlots,
                             const SlotWaterSim* pSim,
                             const SystemTextureSet* pSystemTextures) {
    const SlotSky* pSky = pScene->pSky;
    u8 flags = pSlots->flags;
    const u32 skyFlags = pSky->flags;
    const u64 slot16 = pSystemTextures->slot16;
    u64 slot26 = pSystemTextures->slot26Default;

    if ((skyFlags & 4u) != 0 && (skyFlags & 0x60u) != 0 && (flags & ViewSlotsFlag::kLocked) == 0) {
        SetSystemSlot(pSlots, SystemTextureSlot::kUser0, pSky->lut + 8u);
    }

    const u8 view = pSlots->view;
    if ((flags & ViewSlotsFlag::kLocked) == 0) {
        const SlotObjectBd0* pBd0 = pScene->pBd0;
        const u64 off = pBd0->count > 1u ? 0x1e0u : 0u;
        SetSystemSlot(pSlots, SystemTextureSlot::kUser1, pBd0->entriesBase + off + 0xc8u);
        SetSystemSlot(pSlots, SystemTextureSlot::kUnk12, pBd0->firstEntryTexture + 0xf8u);
    }

    u64 simTexture = 0;
    bool toSlot13 = false;
    if (!(pSim->timer <= 0.0f)) {
        const u32 v = pSim->viewCount > view ? view : 0u;
        simTexture = static_cast<u64>(v) * WaterSimRecordSize + pSim->records + WaterSimRecordOutputView;
        toSlot13 = true;
    } else {
        simTexture = pSystemTextures->waterSimDefault;
        toSlot13 = simTexture != 0;
    }

    if (toSlot13) {
        if ((flags & ViewSlotsFlag::kLocked) == 0) {
            SetSystemSlot(pSlots, SystemTextureSlot::kGbufferShadow, simTexture);
            if (slot16 != 0) SetSystemSlot(pSlots, SystemTextureSlot::kUnk16, slot16);
        }
    } else if (slot16 != 0 && (flags & ViewSlotsFlag::kLocked) == 0) {
        SetSystemSlot(pSlots, SystemTextureSlot::kUnk16, slot16);
    }

    if ((pSrc->flags & SlotSourceFlag::kNoSlot22) == 0) {
        const SlotObjectBf0* pBf0 = pScene->pBf0;
        u64 tex22 = 0;
        bool have = true;
        if ((pBf0->flags & 1u) != 0) {
            tex22 = pBf0->texture;
        } else {
            const SlotCtxObject* pObj = pCtx->sub.pObject;
            flags = pSlots->flags;
            if (!pObj) {
                have = false;
            } else {
                const s32 pick = (pObj->flags & 1u) != 0 ? 1 : 0;
                tex22 = pSystemTextures->slot22[pick];
            }
        }
        if (have && tex22 != 0 && (flags & ViewSlotsFlag::kLocked) == 0) {
            SetSystemSlot(pSlots, SystemTextureSlot::kUnk22, tex22);
        }
    }

    if ((flags & ViewSlotsFlag::kLocked) == 0) {
        const SlotObjectBd8* pBd8 = pScene->pBd8;
        const u32 v = pBd8->count > view ? view : 0u;
        const u64 entry = pBd8->pEntries[v].textureBase;
        SetSystemSlot(pSlots, SystemTextureSlot::kUnk14, entry + 0x200u);
        if ((pSrc->flags & SlotSourceFlag::kOwnSlot26) != 0) {
            slot26 = pSrc->ownSlot26Texture;
        }
        if (slot26 != 0) SetSystemSlot(pSlots, SystemTextureSlot::kUnk26, slot26);
    }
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

    WaterGpuBlock& blk = pRec->cubo;
    const u32 copy = FlipBlockCopy(blk);
    ComputeBlockCopyCpu(blk, copy);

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

    if (blk.pCurrentCpu && blk.pLayout && blk.pLayout->pEntries) {
        nn::util::CopyMemory(blk.pCurrentCpu + blk.pLayout->pEntries[0].offset, &cubo, sizeof(WaterSimCubo));
    }
    FlushBlockCopy(blk);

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
