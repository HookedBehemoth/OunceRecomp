#include <algorithm>
#include <cmath>

#include "agl/agl_CompressedCopy.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureDraw.h"
#include "agl/agl_ViewFrustumCluster.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "engine/engine_Virtual.h"
#include "gsys/gsys_GameScene.h"
#include "gsys/gsys_EnvCubeCapture.h"
#include "gsys/gsys_PassJobs.h"
#include "gsys/gsys_PassKeyDraw.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "nn/gfx/gfx_Enum.h"

// The capture of the environment's cubes: the scene drawn into the faces of a cube (pass_env_cube_capture_gate)

namespace gsys {

using namespace scene;

namespace {

using agl::env::CubeBakeLight;
using agl::env::CubeEntry;
using agl::env::CubeManager;
using agl::env::CubeTarget;
using agl::env::CubeUnit;

constexpr s32 kFaceCount = 6;
constexpr f32 kHalfPi = 1.5707963705062866f;

enum CapturePhase : u32 { Phase_BeforeKeys = 0, Phase_AfterKeys = 1, Phase_End = 2 };
enum CaptureFlag : u32 { CaptureFlag_FirstKeys = 1u << 0, CaptureFlag_SecondKeys = 1u << 1 };

bool IsBlockCompressed(const agl::env::CubeTextureHeader& texture) {
    return static_cast<const agl::TextureFormatInfo*>(engine::GetAddresses().pFormatInfos)[texture.format].isBlockCompressed == 1;
}

void SetVirtuals(agl::Viewport& viewport) {
    viewport.vtable = agl::record::GetViewportVirtuals();
}

void Notify(void* pListener, agl::DrawHolder& holder, void* pEvent) {
    constexpr usize kVirtual_Notify = 0;
    if (pListener == nullptr) return;
    engine::CallVirtual<void>("cube_listener_call", kVirtual_Notify, pListener, &holder, pEvent);
}

void DrawFaceKey(CubeManager& manager, agl::DrawHolder& holder, u32 index, RenderQueue& queue) {
    PassCallKey call;
    call.key = manager.pKeys[index < manager.keyCount ? index : 0u];
    SetVirtuals(call.key.viewport);
    call.pQueue = &queue;
    call.range = 0xffffffff00000000ull;   // (start 0, count -1: the whole queue)
    DrawPassKey(reinterpret_cast<RmViewRecord&>(manager.views), holder, call);
}

f32 GetRowLength(const f32 (&row)[4]) {
    return std::sqrt(std::fma(row[2], row[2], std::fma(row[0], row[0], row[1] * row[1])));
}

/// The lights that are drawn into a cube's faces as spheres (f_80289240)
void DrawBakeLights(f32 ratio, const CubeUnit& unit, agl::DrawHolder& holder, const nn::util::MatrixRowMajor4x4f& projection,
                    const nn::util::MatrixRowMajor4x3f& view) {
    enum Constant : u32 { Constant_Projection, Constant_View, Constant_Center, Constant_Ratio, Constant_4, Constant_5, Constant_6, Constant_IsSwizzled };
    enum Blend : u64 { Blend_Add = 0, Blend_Mix = 1 };
    constexpr s32 kProgram_BakeLight = 118;
    constexpr s32 kNoBlend = -1;

    agl::DrawState state;
    agl::record::Initialize(state);
    state.flags |= 1u;
    state.depthTest = 1;
    state.depthWrite = 0;
    state.cullMode = static_cast<u8>(nn::gfx::Face::None);
    const bool isPerspective = projection.m[3][2] < -0.5f;
    const f32 depthTerm = isPerspective ? projection.m[2][3] : projection.m[2][2];
    state.depthFunc = static_cast<u8>(depthTerm > 0.0f ? nn::gfx::DepthFunc::Gequal : nn::gfx::DepthFunc::Lequal);

    const agl::ShaderProgram* pBound = nullptr;
    s32 blend = kNoBlend;
    for (const CubeBakeLight& light : unit.bakeLights) {
        if (light.state != CubeBakeLight::kEnabled || light.pLight == nullptr) continue;
        if (blend != static_cast<s32>(light.blendMode)) {
            blend = static_cast<s32>(light.blendMode);
            if (light.blendMode == Blend_Add || light.blendMode == Blend_Mix) {
                const auto target = light.blendMode == Blend_Add ? nn::gfx::BlendFunc::One : nn::gfx::BlendFunc::OneMinusSrcAlpha;
                state.blend[0].srcColor = state.blend[0].srcAlpha = static_cast<u8>(nn::gfx::BlendFunc::SrcAlpha);
                state.blend[0].dstColor = state.blend[0].dstAlpha = static_cast<u8>(target);
            }
            agl::record::Apply(holder, state);
        }
        const agl::ShaderProgramVariations& variations = *agl::record::GetSystemProgram(kProgram_BakeLight).pVariations;
        const agl::ShaderProgram& program = light.pTexture != nullptr ? *variations.pPrograms : *variations.pDefault;
        const auto set = [&](Constant constant, const auto& value) { agl::record::SetConstant(holder, program, constant, &value, sizeof value); };
        if (pBound != &program) {
            agl::record::BindProgram(holder, program);
            set(Constant_Projection, projection.m);
            set(Constant_View, view.m);
            set(Constant_Ratio, ratio);
            agl::record::BindVertexStates(holder, agl::record::GetShapeVertexArrays().sphere);
            agl::record::BindVertexBuffers(holder, agl::record::GetShapeVertexArrays().sphere);
            pBound = &program;
        }
        const f32* pPosition = light.pLight->pPosition;
        const f32 center[4] = {-(pPosition[0] * light.radius), -(pPosition[1] * light.radius), -(pPosition[2] * light.radius), 1.0f};
        set(Constant_Center, center);
        set(Constant_4, light.unk2c);
        set(Constant_5, light.unk30);
        set(Constant_6, light.unk28);

        struct Textures {
            u8 unk00[0x40] = {};
            agl::TextureSamplerData* pBakeLight = nullptr;   // +0x40
        };
        agl::TextureSamplerData* pTexture = GetObject<Textures>(engine::GetAddresses().pPrimitiveTextures).pBakeLight;
        if (light.pTexture != nullptr) {
            constexpr u8 kSwizzledBit = 1u << 0;
            pTexture = reinterpret_cast<agl::TextureSamplerData*>(light.pTexture->pTexture);
            const s32 isSwizzled = (pTexture->flags & kSwizzledBit) != 0 ? 1 : 0;
            set(Constant_IsSwizzled, isSwizzled);
        }
        agl::record::BindTexture(holder, program, 0, reinterpret_cast<agl::TextureSampler&>(*pTexture));
        const auto& indices = reinterpret_cast<const agl::IndexStream&>(agl::record::GetShapeMeshes().sphere);
        agl::record::DrawIndices(holder, indices, indices.primitive, 1);
    }
}

/// The texture the faces are drawn to: the cube, or one of its own when the cube can not be drawn to
void SetFaceTexture(CubeEntry& entry, agl::DrawHolder& holder) {
    constexpr u32 kCube = 8;
    constexpr usize kVirtual_SetTexture = 0x28 / 8;
    const CubeUnit& unit = *entry.pUnit;
    const agl::env::CubeUnitPool& pool = *entry.pPool;
    const void* pTexture = unit.pTexture;
    if (IsBlockCompressed(*unit.pTexture) || (pool.mode & agl::env::CubeMode::kRenderToCube) == 0 || unit.unk2998 != 0) {
        const u32 kind = entry.depthKind;
        agl::DynamicTextureDesc desc;
        desc.format = pool.unk2dc;
        desc.type = kCube;
        desc.width = desc.height = std::max<u32>(unit.pTexture->width, 1);
        desc.unk28 = (kind & ~2u) != 0 ? 1u : 0u;
        const bool isTransient = (kind & ~1u) != 2;
        auto*& pOwn = reinterpret_cast<void*&>(entry.pDepthTexture);
        agl::record::FreeTexture(pOwn);
        const u32 place = static_cast<u32>(engine::TexturePlace::CubeFaces0) + kind;
        pOwn = &agl::record::AllocateTexture(holder, desc, static_cast<engine::TexturePlace>(place), isTransient);
        pTexture = pOwn;
    }
    engine::CallVirtual<void>("cube_target_set", kVirtual_SetTexture, entry.pTarget, pTexture);
}

void ClearCube(const CubeEntry& entry, agl::DrawHolder& holder) {
    const CubeUnit& unit = *entry.pUnit;
    const bool isArray = (entry.pPool->mode & agl::env::CubeMode::kArray) != 0;
    const u32 cubeIndex = isArray ? unit.arrayIndex : 0u;
    if (IsBlockCompressed(*unit.pTexture)) {
        const auto& black = *static_cast<const agl::TextureSamplerData*>(GetSystemTextures().pFluid);
        agl::TextureCopyRange range;
        range.layerCount = kFaceCount;
        range.levelCount = unit.pTexture->mipLevels;
        range.toLayer = static_cast<s32>(cubeIndex) * kFaceCount;
        agl::record::CompressTexture(holder, black, reinterpret_cast<const agl::RegisteredTextureData&>(*unit.pTexture), range);
        return;
    }
    static constexpr f32 kBlack[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    reinterpret_cast<CubeTarget*>(const_cast<agl::env::CubeTextureHeader*>(unit.pTexture))->ClearFaces(holder, cubeIndex, kBlack);
}

void SetFaceCamera(CubeEntry& entry) {
    constexpr usize kVirtual_UpdateMatrix = 0x20 / 8;
    const engine::Addresses& addresses = engine::GetAddresses();
    const auto word = [](const void* pSlot) { return *static_cast<const f32*>(pSlot); };
    sead::PerspectiveProjection& projection = entry.projection;
    projection.SetDepthSwap((entry.pPool->mode & agl::env::CubeMode::kDepthSwap) != 0);
    projection.SetDeviceRotation(*static_cast<const s32*>(addresses.pViewportMode));
    projection.SetNear(entry.nearZ);
    projection.SetFar(entry.farZ);
    projection.SetOffset({0.0f, 0.0f});
    projection.SetDepthMode(sead::DepthMode::kGlobal);
    projection.SetFovy(kHalfPi);
    projection.SetAspect(1.0f);
    projection.SetDeviceDepthScaleOffset(word(addresses.pDeviceDepthScale), word(addresses.pDeviceDepthOffset));

    const f32* pBasis = static_cast<const f32(*)[9]>(addresses.pCubeFaceBasis)[entry.face];
    for (s32 i = 0; i < 3; ++i, pBasis += 3) {
        f32(&row)[4] = entry.camera.directMatrix.m[i];
        for (s32 j = 0; j < 3; ++j) row[j] = pBasis[j];
        row[3] = std::fma(-pBasis[2], entry.eye[2], -std::fma(entry.eye[0], pBasis[0], pBasis[1] * entry.eye[1]));
    }
    // (a camera whose matrix is given)
    if (engine::GetVirtual(&entry.camera, kVirtual_UpdateMatrix) != addresses.pDirectCameraUpdate) {
        engine::Fatal("a cube face's camera of an unknown class");
    }
    entry.camera.view = entry.camera.directMatrix;
    entry.cameraFace = entry.face;
}

/// pass_env_cube_camera
void BeginFace(CubeEntry& entry, agl::DrawHolder& holder) {
    if (entry.face == 0) {
        SetFaceTexture(entry, holder);
        const CubeUnit& unit = *entry.pUnit;
        if (unit.unk29c0 == unit.unk29c8 && (unit.flags & agl::env::CubeUnitFlag::kClearOnCapture) != 0) ClearCube(entry, holder);
    }
    if (entry.cameraFace != entry.face) SetFaceCamera(entry);

    CubeTarget& target = *entry.pTarget->pTarget;
    target.BeginDrawing(holder, (entry.pPool->mode & agl::env::CubeMode::kDoubleSize) != 0, true);
    const bool isInArray = entry.pDepthTexture == nullptr && (entry.pPool->mode & agl::env::CubeMode::kArray) != 0;
    target.BeginFace(holder, entry.face, 0, isInArray ? static_cast<s32>(entry.pUnit->arrayIndex) : 0);

    agl::ViewportBounds& bounds = entry.viewport.bounds;
    if (static_cast<u32>(bounds.mode) < 6u) {
        const agl::ViewportBounds whole = agl::CalcViewportBounds(target.renderBuffer.width, target.renderBuffer.height, bounds.mode);
        bounds.x0 = whole.x0;
        bounds.y0 = whole.y0;
        bounds.x1 = whole.x1;
        bounds.y1 = whole.y1;
    }
    agl::record::SetViewport(holder, entry.viewport, target.GetBuffer());
}

/// Whether the filter object, if there is one, is of the class that is translated
bool IsFilterTranslated(const CubeEntry& entry) {
    return entry.pFilter == nullptr || entry.pFilter->pVirtuals == engine::GetAddresses().pCubeFilterVirtuals;
}

/// The levels of the cube in the entry's second target
void MakeLevels(CubeEntry& entry, agl::DrawHolder& holder, u32 cubeIndex) {
    CubeTarget& target = *entry.pTarget2->pTarget;
    if (entry.pFilter == nullptr) {
        target.BlurLevels(holder, 1.0f, cubeIndex, 1, 0xffffffffu, 0);
        return;
    }
    agl::env::CubeFilterJob job;
    job.pHolder = &holder;
    job.pTexture = &target.sampler;
    job.cubeIndex = cubeIndex;
    entry.pFilter->levelCount = entry.pPool->filterLevelCount;
    entry.pFilter->MakeLevels(job);
    entry.pFilter->Blur(job);
}

/// The finished cube's levels. A cube that can not be drawn to is filtered in a texture of its own
void FilterCube(CubeEntry& entry, agl::DrawHolder& holder) {
    constexpr usize kVirtual_SetTexture = 0x28 / 8;
    constexpr u32 kCube = 8;
    constexpr u32 kLevels = 15;
    const agl::env::CubeUnitPool& pool = *entry.pPool;
    CubeUnit& unit = *entry.pUnit;
    const bool isCompressed = IsBlockCompressed(*unit.pTexture);
    const bool isArray = (pool.mode & agl::env::CubeMode::kArray) != 0;

    const bool isInPlace = (pool.mode & agl::env::CubeMode::kRenderToCube) != 0;
    const bool needsOwn = isCompressed || !isInPlace;

    void* pOwn = nullptr;
    if (needsOwn) {
        agl::DynamicTextureDesc desc;
        desc.format = pool.filterFormat;
        desc.type = kCube;
        desc.width = desc.height = std::max<u32>(reinterpret_cast<const agl::env::CubeTextureHeader&>(*entry.pTarget->pTarget).width, 1);
        desc.mipLevels = kLevels;
        pOwn = &agl::record::AllocateTexture(holder, desc, engine::TexturePlace::CubeFilter);
    }
    const void* pTexture = needsOwn ? pOwn : static_cast<const void*>(unit.pTexture);
    engine::CallVirtual<void>("cube_target_set", kVirtual_SetTexture, entry.pTarget2, pTexture);
    CubeTarget& target = *entry.pTarget2->pTarget;
    if (needsOwn || entry.pDepthTexture != nullptr) target.CopyBlurred(holder, entry.pTarget->pTarget->sampler, unit.unk2998);
    MakeLevels(entry, holder, entry.pDepthTexture == nullptr && isArray ? unit.arrayIndex : 0u);

    if (!isInPlace) {
        CubeTarget& to = isCompressed ? target : reinterpret_cast<CubeTarget&>(const_cast<agl::env::CubeTextureHeader&>(*unit.pTexture));
        entry.pTarget2->CopyTo(to, holder, isArray && !isCompressed ? unit.arrayIndex : 0u, unit);
    }
    if ((pool.mode & agl::env::CubeMode::kClearsName) != 0) unit.pName[unit.nameSize - 1] = 0;
    if (isCompressed) {
        agl::TextureCopyRange range;
        range.layerCount = kFaceCount;
        range.levelCount = std::min<s32>(target.sampler.shape.levels, unit.pTexture->mipLevels);
        range.toLayer = isArray ? static_cast<s32>(unit.arrayIndex) * kFaceCount : 0;
        agl::record::CompressTexture(holder, target.sampler, reinterpret_cast<const agl::RegisteredTextureData&>(*unit.pTexture), range);
    }
    agl::record::FreeTexture(pOwn);
}

/// pass_cubemap_filter_caller
void Filter(CubeEntry& entry, agl::DrawHolder& holder) {
    if ((entry.pUnit->unk180 | entry.pUnit->unk188) == 0) return;
    if (!IsFilterTranslated(entry)) {
        FilterCubeMap(&entry, holder);
        return;
    }
    agl::env::CubeFilterEvent event;
    event.pTarget = entry.pTarget->pTarget;
    Notify(entry.pPool->pFilterListener, holder, &event);
    auto& cube = reinterpret_cast<CubeTarget&>(const_cast<agl::env::CubeTextureHeader&>(*entry.pUnit->pTexture));
    if (cube.computeId != CubeTarget::NoFace) {
        constexpr s32 kFramesUntilSums = 2;
        cube.GatherSums(holder, entry.pTarget->pTarget->sampler, entry.pPool->sumsLevel);
        entry.shPending = kFramesUntilSums;
    }
    if (event.isFiltered == 1) FilterCube(entry, holder);
    agl::record::FreeTexture(reinterpret_cast<void*&>(entry.pDepthTexture));
    entry.pUnit->unk29c8--;
    entry.cancelled = 1;
}

/// pass_env_cube_face_end
void EndFace(CubeEntry& entry, agl::DrawHolder& holder) {
    CubeTarget& target = *entry.pTarget->pTarget;
    agl::env::CubeFaceEndEvent event;
    event.pBuffer = &target.renderBuffer;
    event.face = entry.face;
    Notify(entry.pPool->pFaceEndListener, holder, &event);
    target.EndFace(holder);
    target.EndDrawing(holder);
    if ((entry.pUnit->unk180 | entry.pUnit->unk188) == 0) {
        entry.cancelled = 1;
        return;
    }
    entry.face++;
    if (static_cast<u32>(entry.face) >= static_cast<u32>(kFaceCount) && (entry.filterWhenDone & 1) != 0) Filter(entry, holder);
}

/// pass_env_cube_capture_face
void CaptureFace(CubeManager& manager, agl::DrawHolder& holder, CubeEntry& entry, u32 index, s32 face) {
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
    const auto notify = [&](CapturePhase phase) {
        event.phase = phase;
        Notify(manager.pListener, holder, &event);
    };

    const bool clearsColor = (manager.flags & agl::env::CubeManagerFlag::kClearColor) != 0;
    BeginFace(entry, holder);
    agl::Viewport viewport;
    SetVirtuals(viewport);
    viewport.bounds = agl::CalcViewportBounds(target.renderBuffer.width, target.renderBuffer.height,
                                              *static_cast<const s32*>(engine::GetAddresses().pViewportMode));
    const f32 depth = (manager.pool.mode & agl::env::CubeMode::kDepthSwap) != 0 ? 0.0f : 1.0f;
    const u32 clear = agl::record::ClearFlag::Depth | (clearsColor ? agl::record::ClearFlag::Color : 0u);
    agl::record::ClearTarget(holder, target.GetBuffer(), 0, clear, {manager.clearColor, depth, 0}, viewport);

    notify(Phase_BeforeKeys);
    if ((flags & CaptureFlag_FirstKeys) != 0) DrawFaceKey(manager, holder, 2 * index, manager.queues[0]);
    notify(Phase_AfterKeys);

    const agl::ViewCamera& view = manager.views.pViews[index];
    const nn::util::MatrixRowMajor4x3f viewMatrix = view.viewMatrix;
    const nn::util::MatrixRowMajor4x4f projection = view.frustum.projection;
    const f32 ratio = GetRowLength(projection.m[1]) / GetRowLength(projection.m[0]);
    DrawBakeLights(ratio, *entry.pUnit, holder, projection, viewMatrix);

    if ((flags & CaptureFlag_SecondKeys) != 0) DrawFaceKey(manager, holder, 2 * index + 1, manager.queues[1]);
    notify(Phase_End);
    EndFace(entry, holder);
}

/// pass_env_cube_capture
void Capture(CubeManager& manager, agl::DrawHolder& holder, const EnvCubeQueryResult* pFound) {
    if (pFound != nullptr) {
        for (s32 i = 0; i < 3; ++i) manager.pool.defaultEye[i] = pFound->eye[i];
    }
    manager.pool.depthKind = manager.facesPerFrame == 1 ? 3u : 0u;
    if ((manager.flags & agl::env::CubeManagerFlag::kActive) == 0) return;
    u32 index = 0;
    for (s32 i = 0; i < manager.entryCount; ++i) {
        CubeEntry& entry = manager.pEntries[i];
        if (entry.pUnit == nullptr) continue;
        const s32 end = std::min<s32>(entry.faceEnd, kFaceCount);
        for (s32 face = entry.faceBegin; face < end; ++face) CaptureFace(manager, holder, entry, index++, face);
        if (entry.faceEnd > kFaceCount && (entry.cancelled & 1) == 0) Filter(entry, holder);
        if (entry.cancelled == 1 && entry.shPending < 1) ReleaseEnvCubeEntry(&entry, 0);
        entry.faceBegin = entry.faceEnd;
    }
}

}  // namespace

void DrawEnvCubeCaptures(const EnvCubeScene& scene, agl::DrawHolder& holder, const RmViewRecord& record) {
    constexpr u8 kMode_Capture = 1;
    constexpr usize kVirtual_Cast = 0;
    const auto& view = reinterpret_cast<const EnvCubeView&>(record);
    if ((view.flags & EnvCubeView::Flag_EnvCubeCapture) == 0) return;
    if (scene.pCubeManager == nullptr || scene.pState->captureMode != kMode_Capture) return;

    const engine::Addresses& addresses = engine::GetAddresses();
    EnvCubeSceneView& sceneView = *view.pSceneView;
    const bool hasHolder = (sceneView.flags & EnvCubeSceneView::Flag_HolderQueryA) != 0 &&
                           (sceneView.flags & EnvCubeSceneView::Flag_HolderQueryB) != 0 && sceneView.pQueryHolder != nullptr;
    void* pQuery = sceneView.pQuery != nullptr ? static_cast<void*>(sceneView.pQuery) : addresses.pDefaultCamera;
    if (hasHolder) pQuery = &sceneView.pQueryHolder->query;
    // (the class's type object is made at its first use; it is only its table of virtual functions)
    *static_cast<void**>(addresses.pCubeQueryType) = static_cast<u8*>(addresses.pCubeQueryTypeVtable) + agl::kVirtualTableHeader;
    const void* pFound = engine::CallVirtual<void*>("settings_cast", kVirtual_Cast, pQuery, addresses.pCubeQueryType);
    Capture(*scene.pCubeManager, holder, static_cast<const EnvCubeQueryResult*>(pFound));
}

}  // namespace gsys
