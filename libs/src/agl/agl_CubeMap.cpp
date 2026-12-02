#include "agl/agl_CubeMap.h"

#include "agl/agl_ViewFrustumCluster.h"

#include "nn/util/util_MathTypes.h"
#include "nn/util/util_Matrix.h"
#include "nn/util/util_Memory.h"

namespace agl::env {

namespace {

constexpr f32 kHalfPi = 1.5707963705062866f;

bool GreaterThanZero(f32 v) {
    return v > 0.0f;
}

bool IsLinkable(const CubeUnit& unit) {
    if ((unit.unk188 | unit.unk180) == 0) return false;
    if ((unit.unk198 | unit.unk190) != 0) return false;
    return true;
}

void InitFaceProjection(sead::PerspectiveProjection& projection, const CubeFrameConstants& k, bool depthSwap,
                         f32 nearZ, f32 farZ) {
    projection.Set(nearZ, farZ, kHalfPi, 1.0f);
    projection.SetDepthSwap(depthSwap);
    projection.SetDeviceRotation(static_cast<s32>(k.rotation));
    projection.SetDeviceDepthScaleOffset(k.zScale, k.zOffset);
}

void WriteFaceRecord(CubeFaceRecord& record, const CubeEntry& entry, const f32 rect[4], const CubeFrameConstants& k) {
    nn::util::CopyMemory(record.rect, rect, 16);
    nn::util::CopyMemory(record.rectCopy, record.rect, 16);
    record.rotation = k.rotation;
    record.unkA4 = 0;
    record.unkA8 = 1.0f;
    const CubeTarget* pTarget = entry.pTarget->pTarget;
    for (s32 i = 0; i < 8; ++i) {
        const CubeSurface* pSurface = pTarget->renderBuffer.pSurfaces[i];
        record.surfaceBytes[i] = pSurface ? pSurface->unkC0 : 0;
    }
    record.unkB8 = 0x5c;
}

}  // namespace

bool CubeUnitPool::LinkRequest(CubeUnit& unit) {
    if (!IsLinkable(unit) || unit.entry != 0) return false;
    mutex.Lock();
    bool linked = false;
    if (IsLinkable(unit) && unit.entry == 0) {
        auto* pNode = reinterpret_cast<CubeListNode*>(reinterpret_cast<u8*>(&unit) +
                                                      static_cast<s64>(requestNodeOffset));
        CubeListNode* const pLast = requests.pPrev;
        requests.pPrev = pNode;
        pNode->pPrev = pLast;
        pNode->pNext = &requests;
        if (pLast) pLast->pNext = pNode;
        requestCount += 1;
        linked = true;
    }
    mutex.Unlock();
    return linked;
}

void CubeUnitPool::RequestUnit(CubeEntry& entry, s32 face, u32 index) {
    mutex.Lock();
    CubeListNode* pNode = nullptr;
    if (requestCount >= 1) {
        pNode = requests.pNext;
        CubeListNode* const pPrev = pNode->pPrev;
        CubeListNode* const pNext = pNode->pNext;
        if (pPrev) pPrev->pNext = pNext;
        if (pNext) pNext->pPrev = pNode->pPrev;
        pNode->pPrev = nullptr;
        pNode->pNext = nullptr;
        requestCount -= 1;
    }

    CubeUnit* pUnit = nullptr;
    if (pNode) {
        pUnit = reinterpret_cast<CubeUnit*>(reinterpret_cast<u8*>(pNode) - static_cast<s64>(requestNodeOffset));
    }

    if (pUnit) {
        const u32 c8 = pUnit->unk29c8;
        const u32 c0 = pUnit->unk29c0;
        bool same = false;
        if (c8 == 0) {
            pUnit->unk29c8 = c0;
            same = true;
        } else {
            same = (c0 == c8);
        }
        if (same && (pUnit->flags & CubeUnitFlag::kPoolEye) != 0) {
            nn::util::CopyMemory(pUnit->eye, defaultEye, sizeof(pUnit->eye));
        }
        pUnit->unk29d0 = unk444;
        pUnit->unk29d4 = unk448;
        pUnit->unk29d8 = unk44c;

        u8* const pT1 = pTargets + static_cast<s64>(static_cast<s32>(index)) * 0x420;
        u8* const pT2 = pTargets2 + static_cast<s64>(static_cast<s32>(index)) * 0x420;
        u8* const pSel1 = index < targetCount ? pT1 : nullptr;
        u8* const pSel2 = index < target2Count ? pT2 : nullptr;
        if (face == -1) face = entry.face;

        entry.pTarget = reinterpret_cast<CubeTargetRef*>(pSel1);
        entry.pTarget2 = pSel2;
        entry.pPool = this;
        entry.pUnit = pUnit;
        entry.face = face;
        entry.cameraFace = -1;
        entry.cancelled = 0;
        entry.shPending = 0;
        entry.depthKind = depthKind;

        const u16 width = pUnit->pTexture->width;
        const u32 size = width > 1 ? static_cast<u32>(width) : 1u;
        entry.viewport.bounds.x0 = 0.0f;
        entry.viewport.bounds.y0 = 0.0f;
        entry.viewport.bounds.x1 = static_cast<f32>(size);
        entry.viewport.bounds.y1 = static_cast<f32>(size);
        pUnit->entry = reinterpret_cast<u64>(&entry);

        CubeUnit* const pUnit2 = entry.pUnit;
        if (pUnit2->unk29c0 == pUnit2->unk29c8) {
            nn::util::CopyMemory(entry.eye, pUnit->eye, sizeof(entry.eye));
            entry.nearZ = pUnit->nearZ;
            entry.farZ = pUnit->farZ;
            pUnit2->flags &= ~CubeUnitFlag::kEnabled;
        }
    }
    mutex.Unlock();
}

bool CubeProbeCopy::UpdateUnitPosition() {
    const u32 oFlags = flags;
    if ((oFlags & CubeCopyFlag::kEnabled) == 0) return false;
    CubeUnitPool* const pPool = pOwner;
    const u32 count = pPool->unitCount;
    if (count < 2) return false;

    const u32 b = sourceIndex;
    CubeListNode* pNode = &pPool->units;
    if (b < (count >> 1)) {
        for (u32 i = b + 1; i != 0; --i) pNode = pNode->pNext;
    } else {
        const s32 back = static_cast<s32>(count + ~b);
        const u32 steps = (~(b - count) & ~static_cast<u32>(back >> 31)) + 1;
        for (u32 i = steps; i != 0; --i) pNode = pNode->pPrev;
    }

    auto* const pUnit =
        reinterpret_cast<CubeUnit*>(reinterpret_cast<u8*>(pNode) - static_cast<s64>(pPool->unitNodeOffset));
    const u32 uFlags = pUnit->flags;
    if ((uFlags & CubeUnitFlag::kEnabled) == 0) return false;
    if ((pUnit->unk198 | pUnit->unk190) != 0) return false;

    const s32 nextDelay = static_cast<s32>(delay) - 1;
    if (nextDelay >= 0) {
        delay = static_cast<s8>(nextDelay);
        return false;
    }
    if ((oFlags & CubeCopyFlag::kDisabled) != 0) return false;

    nn::util::CopyMemory(pUnit->eye, position, 8);
    nn::util::CopyMemory(&pUnit->eye[2], &position[2], 4);
    pUnit->flags = uFlags & ~CubeUnitFlag::kClearOnCapture;
    pPool->LinkRequest(*pUnit);

    const f32 w = weight + (-1.0f);
    const f32 floorVal = weightFloor;
    sourceIndex = static_cast<u8>(sourceIndex ^ 1u);
    weight = w > floorVal ? w : floorVal;
    return true;
}

void CubeManager::SetupFrame(const CubeFrameConstants& k) {
    keyJob.recordCount = 0;
    keyJob.keyRecordCount = 0;
    keyJob.requiredMask = 0xffffffffu;
    keyJob.presentMask = 0;
    keyJob.unk18 = 0;
    keyJob2.recordCount = 0;
    keyJob2.requiredMask = 0xffffffffu;
    keyJob2.presentMask = 0;
    keyJob2.unk18 = 0;
    keyJob2.keyRecordCount = 0;
    flags = static_cast<u16>(flags & ~CubeManagerFlag::kActive);

    u32 given = 0;
    for (u32 index = 0; index < static_cast<u64>(static_cast<s64>(entryCount)); ++index) {
        CubeEntry& entry = pEntries[index];
        if (entry.pUnit == nullptr && pool.requestCount != 0) {
            pool.RequestUnit(entry, -1, index);
            entry.filterWhenDone = 0;
            entry.faceBegin = 0;
            entry.faceEnd = 0;
            entry.unk1b0 = unkEf8;
        }
        if (entry.pUnit != nullptr) {
            const s32 begin = entry.faceBegin;
            const s32 room = static_cast<s32>(views.viewCount - given);
            const s32 perFrame = facesPerFrame;
            const s32 end = begin + (perFrame < room ? perFrame : room);
            const s32 endClamped = end < 7 ? end : 7;
            const s32 lastFace = end < 6 ? end : 6;
            entry.faceEnd = static_cast<s8>(endClamped);
            if (endClamped != begin) given += static_cast<u32>(lastFace - begin);
            flags = static_cast<u16>(flags | CubeManagerFlag::kActive);
        }
        if (entry.shPending >= 1) entry.UpdateSh();
    }
    faceCount = static_cast<s8>(given);

    if (static_cast<u8>(given) != 0) {
        views.WriteSceneView();
        if ((views.flags & 2u) == 0) {
            for (s32 s = 0; s < 44; ++s) {
                if (const u64 source = systemTextureSources[s]) {
                    views.systemTextures[s] = source;
                    views.slots[s].flags = static_cast<u8>(views.slots[s].flags & 0xfeu);
                }
            }
        }
        views.WriteSystemTextureTable(0);

        u32 camera = 0;
        for (s64 index = 0; index < static_cast<s64>(entryCount); ++index) {
            CubeEntry& entry = pEntries[index];
            const CubeUnit* pUnit = entry.pUnit;
            if (pUnit == nullptr) continue;

            const bool depthSwap = (pool.mode & CubeMode::kDepthSwap) != 0;
            sead::PerspectiveProjection cullProjection;
            InitFaceProjection(cullProjection, k, depthSwap, GreaterThanZero(cullNear) ? cullNear : pUnit->nearZ,
                               GreaterThanZero(cullFar) ? cullFar : pUnit->farZ);
            sead::PerspectiveProjection projection;
            InitFaceProjection(projection, k, depthSwap, pUnit->nearZ, pUnit->farZ);
            sead::Frustum frustum{};
            frustum.SetProjection(projection, static_cast<s32>(k.depthMode));

            const s32 begin = entry.faceBegin;
            const s32 end = entry.faceEnd < 6 ? entry.faceEnd : 6;
            for (s32 face = begin; face < end; ++face) {
                // The face's view: the table's rows through the unit's eye
                const f32* pRows = k.pFaceTable[face];
                nn::util::MatrixRowMajor4x3f viewMatrix{};
                for (s32 i = 0; i < 3; ++i) {
                    viewMatrix.m[i][0] = pRows[3 * i];
                    viewMatrix.m[i][1] = pRows[3 * i + 1];
                    viewMatrix.m[i][2] = pRows[3 * i + 2];
                    viewMatrix.m[i][3] = -(pRows[3 * i] * pUnit->eye[0] + pRows[3 * i + 1] * pUnit->eye[1] +
                                           pRows[3 * i + 2] * pUnit->eye[2]);
                }
                sead::DirectCamera faceCamera;
                faceCamera.setByMatrix(viewMatrix);
                faceCamera.updateViewMatrix();
                frustum.SetView(faceCamera.getViewMatrix());
                frustum.UpdateWorld();

                const CubeRenderBuffer& renderBuffer = entry.pTarget->pTarget->renderBuffer;
                f32 rect[4] = {renderBuffer.rect[0], renderBuffer.rect[1], renderBuffer.rect[2],
                               renderBuffer.rect[3]};
                if ((pool.mode & CubeMode::kDoubleSize) != 0) {
                    rect[2] = rect[2] + rect[2];
                    rect[3] = rect[3] + rect[3];
                }
                BeginViewFrustumClusterFrame(pClusters[camera < clusterCount ? camera : 0u], frustum);
                views.SetViewCamera(camera, faceCamera.getViewMatrix(), cullProjection, faceCamera.getViewMatrix(),
                                    k.pUnk470Source);

                // The view block's screen member: the face's size and its reciprocal, twice
                CubeView& view = views.pViews[camera < views.viewCount ? camera : 0u];
                const f32 width = rect[2] - rect[0];
                const f32 height = rect[3] - rect[1];
                const f32 invWidth = GreaterThanZero(width) ? 1.0f / width : 0.0f;
                const f32 invHeight = GreaterThanZero(height) ? 1.0f / height : 0.0f;
                CubeViewScreen* pScreen = view.block.GetMember<CubeViewScreen>(CubeViewBlock::kMemberScreen);
                pScreen->size[0] = width;
                pScreen->size[1] = height;
                pScreen->invSize[0] = invWidth;
                pScreen->invSize[1] = invHeight;
                pScreen->size2[0] = width;
                pScreen->size2[1] = height;
                pScreen->invSize2[0] = invWidth;
                pScreen->invSize2[1] = invHeight;

                views.WriteViewPool(camera, &views.pViews[static_cast<s32>(camera)],
                                    projection.GetProjectionMatrix(static_cast<s32>(k.depthMode)), frustum, 1, 0);

                const u32 record = camera * 2;
                WriteFaceRecord(pRecords[record < recordCount ? record : 0u], entry, rect, k);
                WriteFaceRecord(pRecords[record + 1 < recordCount ? record + 1 : 0u], entry, rect, k);
                ++camera;
            }
        }
    }

    unk018 = 0;
    cameraCount = faceCount;
    for (s32 i = 0; i < cameraCount; ++i) {
        cameraFrustums[i] = &views.pViews[i].frustum;
    }
    cameraLod = lod;
    pUnk018 = &unk018;
    pKeyJob = &keyJob;
    pKeyJob2 = &keyJob2;
    pUnk030 = unk030;
}

}  // namespace agl::env
