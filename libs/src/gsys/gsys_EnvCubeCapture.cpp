#include "gsys/gsys_EnvCubeCapture.h"

#include <cmath>

#include "agl/agl_ViewFrustumCluster.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_PassKeyDraw.h"
#include "nvn/nvn_Enum.h"
#include "sead/sead_Projection.h"
#include "tera/tera_Node.h"

namespace gsys {
namespace {

using agl::env::CubeEntry;
using agl::env::CubeManager;
using agl::env::CubeTarget;
using agl::env::CubeUnit;

constexpr f32 kHalfPi = 1.5707963705062866f;
constexpr s32 kFaceCount = 6;

// The listener's phases (CubeCaptureEvent)
enum CapturePhase : u32 { Phase_BeforeKeys = 0, Phase_AfterKeys = 1, Phase_End = 2 };
// The listener's flags (each a key draw)
constexpr u32 CaptureFlag_FirstKeys = 1u << 0;
constexpr u32 CaptureFlag_SecondKeys = 1u << 1;

bool IsBlockCompressed(const agl::env::CubeTextureHeader& texture) {
    return (tera::kTextureFormats[texture.format].block_compressed & 1) != 0;
}

void NotifyListener(CubeManager& manager, agl::JobHolder& holder, agl::env::CubeCaptureEvent& event, u32 phase) {
    agl::env::CubeCaptureListener* pListener = manager.pListener;
    if (!pListener) return;
    event.phase = phase;
    pListener->OnCapture(holder, event);
}

// Draws the jobs recorded for a face's pass key (the face records are pass keys; the view array is the key draw pass)
void DrawFaceKey(CubeManager& manager, agl::JobHolder& holder, u32 recordIndex, agl::env::CubeKeyJob& queue,
                 const EnvCubeCaptureGlobals& globals) {
    const u32 index = recordIndex < manager.recordCount ? recordIndex : 0u;
    PassCallKey call;
    call.key = reinterpret_cast<const CascadePassKey&>(manager.pRecords[index]);
    call.key.unk88 = globals.viewportVtable;   // the copied viewport's vtable
    call.pQueue = reinterpret_cast<PassKeyQueue*>(&queue);
    call.range = 0xffffffff00000000ull;        // start 0, count -1: the whole queue
    call.pOut = nullptr;
    call.reservedD8 = 0;
    DrawPassByKey(reinterpret_cast<KeyDrawPass&>(manager.views), holder, call);
}

void SetViewportRect(agl::Viewport& viewport, f32 width, f32 height) {
    const agl::ViewportBounds bounds = agl::CalcViewportBounds(width, height, viewport.bounds.mode);
    viewport.bounds.x0 = bounds.x0;
    viewport.bounds.y0 = bounds.y0;
    viewport.bounds.x1 = bounds.x1;
    viewport.bounds.y1 = bounds.y1;
}

bool HasViewportRect(s32 mode) {
    const u32 m = static_cast<u32>(mode);
    return m == 0 || m - 3u <= 2u || m - 1u < 2u;
}

f32 RowLength(const f32 row[4]) {
    return std::sqrt(row[0] * row[0] + row[1] * row[1] + row[2] * row[2]);
}

}  // namespace

void DrawEnvCubeCaptureGate(EnvCubeScene& scene, agl::JobHolder& holder, EnvCubeView& view,
                            const EnvCubeCaptureGlobals& globals) {
    if ((view.flags & EnvCubeView::Flag_EnvCubeCapture) == 0) return;
    if (!scene.pCubeManager) return;
    if (scene.pState->captureMode != 1) return;

    EnvCubeSceneView& sceneView = *view.pSceneView;
    EnvCubeQuery* pQuery;
    if ((sceneView.flags & EnvCubeSceneView::Flag_HolderQueryA) != 0 &&
        (sceneView.flags & EnvCubeSceneView::Flag_HolderQueryB) != 0 && sceneView.pQueryHolder) {
        pQuery = &sceneView.pQueryHolder->query;
    } else {
        pQuery = sceneView.pQuery ? sceneView.pQuery : globals.pDefaultQuery;
    }
    const EnvCubeQueryResult* pResult = pQuery->Find(globals.pQueryKey);
    CaptureEnvCubes(*scene.pCubeManager, holder, pResult, globals);
}

void CaptureEnvCubes(CubeManager& manager, agl::JobHolder& holder, const EnvCubeQueryResult* pQueryResult,
                     const EnvCubeCaptureGlobals& globals) {
    if (pQueryResult) {
        manager.pool.defaultEye[0] = pQueryResult->eye[0];
        manager.pool.defaultEye[1] = pQueryResult->eye[1];
        manager.pool.defaultEye[2] = pQueryResult->eye[2];
    }
    manager.pool.depthKind = manager.facesPerFrame == 1 ? 3u : 0u;
    if ((manager.flags & agl::env::CubeManagerFlag::kActive) == 0) return;
    if (manager.entryCount == 0) return;

    u32 index = 0;
    CubeEntry* const pEnd = manager.pEntries + manager.entryCount;
    for (CubeEntry* pEntry = manager.pEntries; pEntry != pEnd; ++pEntry) {
        CubeEntry& entry = *pEntry;
        if (!entry.pUnit) continue;

        s32 face = entry.faceBegin;
        if (face < kFaceCount) {
            const s32 end = entry.faceEnd < kFaceCount ? entry.faceEnd : kFaceCount;
            for (; face < end; ++face) CaptureEnvCubeFace(manager, holder, entry, index++, face, globals);
        }
        if (entry.faceEnd > kFaceCount && (entry.cancelled & 1) == 0) agl::env::FilterCubeEntry(entry);
        if (entry.cancelled == 1 && entry.shPending < 1) agl::env::ReleaseCubeEntry(entry, false);
        entry.faceBegin = entry.faceEnd;
    }
}

void CaptureEnvCubeFace(CubeManager& manager, agl::JobHolder& holder, CubeEntry& entry, u32 index, s32 face,
                        const EnvCubeCaptureGlobals& globals) {
    CubeTarget& target = *entry.pTarget->pTarget;
    agl::DispatchViewFrustumCluster(manager.pClusters[index < manager.clusterCount ? index : 0u], holder);

    u32 flags = CaptureFlag_FirstKeys | CaptureFlag_SecondKeys;
    agl::env::CubeCaptureEvent event;
    event.pManager = &manager;
    event.pBuffer = &target.renderBuffer;
    event.pViews = &manager.views;
    event.pEntry = &entry;
    event.pFlags = &flags;
    event.face = face;
    event.index = index;
    event.phase = Phase_BeforeKeys;

    const u32 clearFlags = 2u | ((manager.flags & agl::env::CubeManagerFlag::kClearColor) != 0 ? 1u : 0u);
    SetupEnvCubeCamera(entry, holder, 0, globals);

    agl::Viewport viewport;
    viewport.vtable = globals.viewportVtable;
    viewport.bounds = agl::CalcViewportBounds(target.renderBuffer.width, target.renderBuffer.height,
                                              *globals.pDeviceRotation);
    const f32 depth = (manager.pool.mode & agl::env::CubeMode::kDepthSwap) != 0 ? 0.0f : 1.0f;
    agl::env::ClearRenderBuffer(target.renderBuffer, holder, 0, clearFlags, manager.clearColor, 0, viewport, true,
                                depth);

    NotifyListener(manager, holder, event, Phase_BeforeKeys);
    if ((flags & CaptureFlag_FirstKeys) != 0) DrawFaceKey(manager, holder, 2 * index, manager.keyJob, globals);
    NotifyListener(manager, holder, event, Phase_AfterKeys);

    // The bake lights, with the face camera's view and projection
    const agl::env::CubeView& cubeView = manager.views.pViews[static_cast<s32>(index)];
    f32 viewMatrix[3][4];
    for (s32 i = 0; i < 3; ++i) {
        for (s32 j = 0; j < 4; ++j) viewMatrix[i][j] = cubeView.viewMatrix[i][j];
    }
    nn::util::MatrixRowMajor4x4f directMatrix;
    for (s32 i = 0; i < 4; ++i) {
        for (s32 j = 0; j < 4; ++j) directMatrix.m[i][j] = cubeView.frustum.projection[i][j];
    }
    sead::DirectProjection projection;
    projection.SetDirectMatrix(directMatrix, 0, *globals.pProjectionRotation, *globals.pProjectionZScale,
                               *globals.pProjectionZOffset);
    const nn::util::MatrixRowMajor4x4f& matrix = projection.GetProjectionMatrix(*globals.pDepthMode);
    const f32 ratio = RowLength(matrix.m[1]) / RowLength(matrix.m[0]);
    s32 blendCache = -1;
    DrawEnvCubeBakeLights(ratio, *entry.pUnit, holder, projection.GetProjectionMatrix(*globals.pDepthMode).m,
                          viewMatrix, blendCache, globals);

    if ((flags & CaptureFlag_SecondKeys) != 0) DrawFaceKey(manager, holder, 2 * index + 1, manager.keyJob2, globals);
    NotifyListener(manager, holder, event, Phase_End);
    EndEnvCubeFace(entry, holder, globals);
}

void EndEnvCubeFace(CubeEntry& entry, agl::JobHolder& holder, const EnvCubeCaptureGlobals& globals) {
    CubeTarget& target = *entry.pTarget->pTarget;
    if (agl::env::CubeFaceEndListener* pListener = entry.pPool->pFaceEndListener) {
        agl::env::CubeFaceEndEvent event;
        event.pBuffer = &target.renderBuffer;
        event.face = entry.face;
        pListener->OnFaceEnd(holder, event);
    }
    agl::env::EndCubeTarget(target, holder, true);

    if ((target.flags & CubeTarget::Flag_FaceBuffers) != 0) {
        if (target.pUnk108) {
            u32 bits = nvn::BarrierBits_OrderFragments | nvn::BarrierBits_InvalidateTexture;
            if (((*globals.ppGraphics)->flags & 2u) != 0) bits |= nvn::BarrierBits_InvalidateL2Cache;
            holder.commandBuffer.Barrier(bits);
        }
        if (target.pFaceBuffer) FreeDta(*globals.ppDta, target.pFaceBuffer);
        void* pFaceBuffer2 = target.pFaceBuffer2;
        target.pFaceBuffer = nullptr;
        if (pFaceBuffer2) FreeDta(*globals.ppDta, pFaceBuffer2);
        target.pFaceBuffer2 = nullptr;
        target.unk2c8 = 0;
        target.unk2d8 = 0;
        target.unk2e0 = 0;
        target.flags = static_cast<u8>(target.flags & ~CubeTarget::FaceBufferFlags);
    }

    const CubeUnit& unit = *entry.pUnit;
    if ((unit.unk180 | unit.unk188) == 0) {
        entry.cancelled = 1;
        return;
    }
    entry.face += 1;
    if (static_cast<u32>(entry.face) >= kFaceCount && (entry.filterWhenDone & 1) != 0) agl::env::FilterCubeEntry(entry);
}

void SetupEnvCubeCamera(CubeEntry& entry, agl::JobHolder& holder, u32 arg2, const EnvCubeCaptureGlobals& globals) {
    if (entry.face == 0) {
        // The first face: the texture the faces render into, and the raw cube's clear
        const CubeUnit& unit = *entry.pUnit;
        const agl::env::CubeTextureHeader* pTexture = unit.pTexture;
        const agl::env::CubeUnitPool& pool = *entry.pPool;
        if (IsBlockCompressed(*pTexture) || (pool.mode & agl::env::CubeMode::kRenderToCube) == 0 ||
            unit.unk2998 != 0) {
            const u32 kind = entry.depthKind;
            const u32 size = pTexture->width > 1 ? pTexture->width : 1u;
            agl::env::CubeDepthTextureDesc desc;
            desc.format = globals.pDepthFormats[kind];
            desc.unk08 = pool.unk2dc;
            desc.unk0c = 8;
            desc.width = size;
            desc.height = size;
            desc.unk18 = 1;
            desc.unk1c = 1;
            desc.unk20 = 0;
            desc.unk24 = 0;
            desc.unk28 = (kind & ~2u) != 0 ? 1u : 0u;
            desc.unk2c = 0;
            desc.unk30 = 0;
            agl::env::CreateCubeDepthTexture(&entry.pDepthTexture, holder, (kind & ~1u) == 2, desc);
            pTexture = entry.pDepthTexture;
        }
        entry.pTarget->SetTexture(pTexture);

        const CubeUnit& unit2 = *entry.pUnit;
        if (unit2.unk29c0 == unit2.unk29c8 && (unit2.flags & agl::env::CubeUnitFlag::kClearOnCapture) != 0) {
            const agl::env::CubeTextureHeader& cube = *unit2.pTexture;
            const bool isArray = (entry.pPool->mode & agl::env::CubeMode::kArray) != 0;
            if (tera::kTextureFormats[cube.format].block_compressed == 1) {
                agl::env::ClearCubeTextureLayers((*globals.ppClearContext)->pCubeClearer, holder, cube, kFaceCount,
                                                 cube.mipLevels, isArray ? unit2.arrayIndex * kFaceCount : 0u, 0, 0, 0);
            } else {
                const f32 color[4] = {0.0f, 0.0f, 0.0f, 1.0f};
                agl::env::ClearCubeTexture(cube, holder, isArray ? unit2.arrayIndex : 0u, color);
            }
        }
    }

    if (entry.cameraFace != entry.face) {
        // The face's camera: a 90-degree projection and the face's view from the entry's eye
        const u32 mode = entry.pPool->mode;
        sead::PerspectiveProjection& projection = entry.projection;
        projection.SetDepthSwap((mode & agl::env::CubeMode::kDepthSwap) != 0);
        projection.SetDeviceRotation(*globals.pDeviceRotation);
        projection.SetNear(entry.nearZ);
        projection.SetFar(entry.farZ);
        projection.SetOffset({0.0f, 0.0f});
        projection.SetDepthMode(sead::DepthMode::kGlobal);
        projection.SetFovy(kHalfPi);
        projection.SetAspect(1.0f);
        projection.SetDeviceDepthScaleOffset(*globals.pDeviceZScale, *globals.pDeviceZOffset);

        const f32* pBasis = globals.pFaceBasis[static_cast<u32>(entry.face)];
        const f32 eyeX = entry.eye[0];
        const f32 eyeY = entry.eye[1];
        const f32 eyeZ = entry.eye[2];
        for (s32 i = 0; i < 3; ++i) {
            const f32 x = pBasis[3 * i];
            const f32 y = pBasis[3 * i + 1];
            const f32 z = pBasis[3 * i + 2];
            entry.camera.source[i][0] = x;
            entry.camera.source[i][1] = y;
            entry.camera.source[i][2] = z;
            entry.camera.source[i][3] = -(x * eyeX + y * eyeY + z * eyeZ);
        }
        entry.camera.UpdateViewMatrix();
        entry.cameraFace = entry.face;
    }

    CubeTarget& target = *entry.pTarget->pTarget;
    agl::env::AllocCubeDepthTarget(target, holder, (entry.pPool->mode & agl::env::CubeMode::kDoubleSize) != 0, true);
    if (!entry.pDepthTexture && (entry.pPool->mode & agl::env::CubeMode::kArray) != 0) {
        agl::env::BeginCubeArrayFace(target, holder, entry.pUnit->arrayIndex, entry.face, arg2);
    } else {
        agl::env::BeginCubeFace(target, holder, entry.face, arg2);
    }

    const CubeTarget& target2 = *entry.pTarget->pTarget;
    if (HasViewportRect(entry.viewport.bounds.mode)) {
        SetViewportRect(entry.viewport, target2.renderBuffer.width, target2.renderBuffer.height);
    }
    agl::env::ApplyViewportScissor(entry.viewport, holder, entry.pTarget->pTarget->renderBuffer);
}

void DrawEnvCubeBakeLights(f32 ratio, CubeUnit& unit, agl::JobHolder& holder, const f32 (*projection)[4],
                           const f32 (*view)[4], s32& blendCache, const EnvCubeCaptureGlobals& globals) {
    agl::DrawState state;
    state.flags |= 1;
    state.unk00 = 1;
    const f32 depthTerm = projection[3][2] < -0.5f ? projection[2][3] : projection[2][2];
    state.depthFunc = static_cast<u8>(depthTerm > 0.0f ? nvn::DepthFunc::Gequal : nvn::DepthFunc::Lequal);
    state.cullMode = 0;

    agl::ShaderProgram* pBound = nullptr;
    for (agl::env::CubeBakeLight& light : unit.bakeLights) {
        if (light.state != agl::env::CubeBakeLight::kEnabled) continue;
        if (!light.pLight) continue;

        if (static_cast<u32>(blendCache) != static_cast<u32>(light.blendMode)) {
            blendCache = static_cast<s32>(light.blendMode);
            if (light.blendMode == 0) {
                state.unk28 = 0x505;
                state.unk2a = 2;
                state.unk2b = 2;
            } else if (light.blendMode == 1) {
                state.unk28 = 0x505;
                state.unk2a = 6;
                state.unk2b = 6;
            }
            state.Apply(holder);
        }

        const EnvCubeBakePrograms& programs =
            *(*globals.ppShaderRoot)->pShaderSet->pArchive->pBakePrograms;
        agl::ShaderProgram* pProgram = light.pTexture ? programs.pTextured : programs.pDefault;
        if (pBound != pProgram) {
            pProgram->Activate(holder);
            pProgram->SetUniformMatrix44(holder, 0, projection);
            pProgram->SetUniformMatrix34(holder, 1, view);
            pProgram->SetUniformFloat(holder, 3, ratio);
            agl::VertexArray& vertexArray = (*globals.ppPrimitiveVertexArrays)->sphere;
            vertexArray.Validate();
            vertexArray.Bind(holder);
            pBound = pProgram;
        }

        const f32 radius = light.radius;
        const f32* pPosition = light.pLight->pPosition;
        const f32 center[4] = {-(pPosition[0] * radius), -(pPosition[1] * radius), -(pPosition[2] * radius), 1.0f};
        pBound->SetUniformVec4(holder, 2, center);
        pBound->SetUniformFloat(holder, 4, light.unk2c);
        pBound->SetUniformBlock(holder, 5, light.unk30);
        pBound->SetUniformFloat(holder, 6, light.unk28);

        agl::env::CubeBakeTexture* pTexture;
        if (!light.pTexture) {
            pTexture = (*globals.ppBakeTextureDefaults)->pDefault;
        } else {
            pBound->SetUniformBool(holder, 7, (light.pTexture->pTexture->flags & 1) != 0);
            pTexture = light.pTexture->pTexture;
        }
        pBound->state.Update(*pBound);
        const s32 location = *pBound->pTextureLocation;
        if (location != -1) {
            pTexture->state.Update(*pTexture);
            agl::BindTexture(holder, location, pTexture->descriptor, pTexture->stageMask);
        }
        pBound->Flush(holder);

        const agl::PrimitiveShapeMeshes& shapes = **globals.ppPrimitiveShapes;
        shapes.sphere.Draw(holder, shapes.sphere.indexCount, 1);
    }
}

}  // namespace gsys
