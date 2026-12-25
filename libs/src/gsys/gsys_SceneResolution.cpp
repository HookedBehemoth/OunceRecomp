// The scene's update before its pictures: the views' cameras, the restarts that were asked for, the 3D's scale
#include <algorithm>
#include <iterator>

#include "agl/agl_CubeMap.h"
#include "agl/agl_Layer.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Mutex.h"
#include "engine/engine_SettingsParam.h"
#include "game/game_ActorTransformBlock.h"
#include "gsys/gsys_GameScene.h"
#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_GameState.h"
#include "gsys/gsys_BakeStream.h"
#include "gsys/gsys_DofSettings.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_LodParam.h"
#include "gsys/gsys_ModelResource.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_ResolutionControl.h"
#include "gsys/gsys_SceneResolution.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_SceneShadingAnalyzer.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_SystemTask.h"
#include "gsys/gsys_View.h"
#include "agl/agl_Layer.h"
#include "gsys/gsys_ViewSteps.h"
#include "gsys/gsys_Water.h"
#include "nn/util/util_MinMax.h"
#include "sead/sead_Camera.h"
#include "sead/sead_Projection.h"

namespace gsys {

namespace {

/// The pipelines, and the display layers their views draw into
struct PipelineSlot {
    static constexpr s32 NoLayer = -1;

    RenderPipeline* pPipeline = nullptr;   // +0x00
    u8 reserved08[0x40] = {};
    u32 layerCount = 0;                    // +0x48
    u8 reserved4C[4] = {};
    const s32* pLayers = nullptr;          // +0x50: by the view
    u8 reserved58[8] = {};
};
static_assert(sizeof(PipelineSlot) == 0x60);
static_assert(NN_OFFSETOF(PipelineSlot, pLayers) == 0x50);

struct PipelineList {
    u8 reserved00[0x50] = {};
    u32 count = 0;                   // +0x50
    u8 reserved54[4] = {};
    PipelineSlot* pSlots = nullptr;  // +0x58
};
static_assert(NN_OFFSETOF(PipelineList, pSlots) == 0x58);

/// The layer of the view as a 3D layer, null: it is not one
agl::lyr::Layer* GetLayer3D(const PipelineSlot& slot, u32 view) {
    if (slot.pPipeline == nullptr) return nullptr;
    const s32 layer = slot.pLayers[view < slot.layerCount ? view : 0];
    if (layer == PipelineSlot::NoLayer) return nullptr;
    const agl::lyr::LayerRenderer& layers = *agl::lyr::s_pLayerRenderer;
    const agl::lyr::Layer* pLayer = layers.ppLayers[static_cast<u32>(layer) < layers.layerCount ? layer : 0];
    if (pLayer == nullptr) return nullptr;
    return static_cast<agl::lyr::Layer*>(pLayer->Cast(engine::MakeTypeObject(engine::pLayer3DType, engine::pLayer3DTypeVtable)));
}

/// What a view's item holds of its layer
struct ItemCameras {
    agl::lyr::Layer* pHolder = nullptr;
    void* pCamera = nullptr;       // its look-at camera
    void* pProjection = nullptr;   // its perspective projection
};

/// The layer's camera and projection (the attachment's when it has one in use) as the classes the scene needs
ItemCameras FindCameras(agl::lyr::Layer* pHolder) {
    ItemCameras cameras;
    cameras.pHolder = pHolder;
    const agl::lyr::LayerAttachment* pAttachment = pHolder->GetUsedAttachment();
    const void* pCamera = pAttachment != nullptr ? static_cast<const void*>(&pAttachment->GetCamera())
                          : pHolder->pCamera != nullptr ? static_cast<const void*>(pHolder->pCamera)
                                                        : engine::pDefaultCamera;
    const void* pProjection = pAttachment != nullptr ? static_cast<const void*>(pAttachment->pProjection)
                              : pHolder->pProjection != nullptr ? static_cast<const void*>(pHolder->pProjection)
                                                                : engine::pDefaultProjection;
    // (the game's camera and projection, each as the class the scene needs: the look-at camera, the perspective projection)
    if (pCamera != nullptr)
        cameras.pCamera = static_cast<const sead::CameraRoot*>(pCamera)->Cast(engine::MakeTypeObject(engine::pCubeQueryType, engine::pCubeQueryTypeVtable));
    if (pProjection != nullptr) {
        cameras.pProjection = static_cast<const sead::ProjectionRoot*>(pProjection)->Cast(
            engine::MakeTypeObject(engine::pPerspectiveType, engine::pPerspectiveTypeVtable));
    }
    return cameras;
}

/// The cameras of a view without a layer of its own (the camera is a look-at camera, like a light's)
ItemCameras GetEmptyCameras() {
    auto* pCamera = &s_EmptyViewCamera;
    pCamera->UpdateMatrix();
    return {nullptr, pCamera, engine::pEmptyViewProjection};
}

template <typename T>
void SetCameras(T& item, const ItemCameras& cameras) {
    item.pCameraHolder = cameras.pHolder;
    item.pLightAnchor = static_cast<decltype(item.pLightAnchor)>(cameras.pCamera);
    item.pUnk10 = cameras.pProjection;
}

constexpr f32 kDefaultFocus = 1.0f;
constexpr s32 kSizeStep = 0x6c;   // the 3D's height is a multiple of it
constexpr u32 kFullScreenDemo = 0xbda67d57;   // a flag of the game's (the name is a guess)

/// Both lists of the grid's objects from the ones that came in this frame
void SortGridObjects(EnvAf8& grid) {
    grid.others.mPtrNum = 0;
    grid.main.mPtrNum = 0;
    for (game::ActorTransformBlock* pBlock : grid.added) {
        auto& list = pBlock->mode == 0 ? grid.main : grid.others;
        if (!list.isFull()) list.mPtrs[list.mPtrNum++] = pBlock;
    }
    grid.unk120 = static_cast<u16>(grid.added.count);
    grid.added.clear();
}

void Restart(MovingAverage& average) {
    average.position = 0;
    average.count = 0;
    average.sum = 0.0f;
    for (s32 i = 0; i < static_cast<s32>(average.capacity); ++i) average.pValues[i] = 0.0f;
    average.mean = 0.0f;
}

/// What other parts of the game asked to start over
void DoRestarts(RmScene& scene) {
    constexpr RmCascadeRecordFlag7338 kMainViewChanged = static_cast<RmCascadeRecordFlag7338>(1u << 1);
    if (scene.restartsView == 1) {
        if (NN_UTIL_HAS_ANY(scene.pCascades->pRecords[0].flags7338, kMainViewChanged) ||
            (scene.restartsViewAlways & 1) != 0) {
            scene.pCubeProbe->flags |= agl::env::CubeCopyFlag::kRestart;
            scene.pCubeProbe->burstFrames = -1;
            scene.pQuality->pViews[0].flags |= 1;
            for (u32 i = 0; i < scene.lightActorCount; ++i) RestartLightActor(scene.ppLightActors[i]);
        }
        scene.restartsView = 0;
        scene.restartsViewAlways = 0;
    }
    if (scene.restartsExposure == 1) {
        constexpr s32 kFogFramesWithoutHistory = 2;
        SceneShadingAnalyzer& analyzer = *scene.pShadingAnalyzer;
        Restart(analyzer.averageA);
        Restart(analyzer.averageB);
        Restart(analyzer.averageC);
        nn::os::AtomicRef<u32>(analyzer.stateFlags).fetch_or(SceneShadingAnalyzer::State_Restart, nn::os::MemoryOrder_Relaxed);
        analyzer.skipsUpdate = 1;
        scene.restartsExposure = 0;
        scene.pVolumeFog->framesWithoutHistory = kFogFramesWithoutHistory;
    }
    scene.lightActorCount = 0;
}

bool IsDemoEnding() {
    constexpr s32 kKind_WithSequence = 1;
    const PlayingEvent* pDemos = s_pEventManager->pPlaying;
    if (pDemos == nullptr || pDemos->ppDemos == nullptr || pDemos->demoCount < 1) return false;
    if (pDemos->current >= static_cast<u32>(pDemos->demoCount)) return false;
    const EventDemo* pDemo = pDemos->ppDemos[pDemos->current];
    if (pDemo == nullptr || pDemo->kind != kKind_WithSequence) return false;
    return pDemo->pSequence->IsEnding();
}

void UpdateLod(RmScene& scene, ConsoleKind consoleMode) {
    const void*& type = engine::pLodParamType;
    const LodParam& param = *scene.pLodParamResource->pParam;
    const bool isEnding = IsDemoEnding();
    scene.pB78->mode = FocusMode::kDirect;
    auto& quality = *reinterpret_cast<SunShadowQuality*>(scene.pQuality);
    if (isEnding) {
        quality.flags = quality.flags | SunShadowQualityFlag::HalfOffset;   // (the demo ending's)
        scene.lodFovy = engine::FindOwner(param, &LodParam::ownDemoFovyScale, type).demoFovyScale;
    } else {
        quality.flags = quality.flags & ~SunShadowQualityFlag::HalfOffset;
        scene.lodFovy = engine::FindOwner(param, &LodParam::ownFovyScale, type).fovyScale;
    }
    scene.lodReferenceHeight = 1080.0f;
    if (consoleMode == ConsoleKind::Handheld) {
        scene.unkD90 = engine::FindOwner(param, &LodParam::ownLodStartDistCoefForHandheld, type).lodStartDistCoefForHandheld;
        scene.lodReferenceHeight = 720.0f;
        scene.shadowOffsetViewzFactor = 4.0f / 3.0f;
        scene.unkEf4 = 2.0f / 3.0f;
    } else if (consoleMode == ConsoleKind::Docked) {
        scene.unkD90 = engine::FindOwner(param, &LodParam::ownLodStartDistCoefForConsole, type).lodStartDistCoefForConsole;
        scene.shadowOffsetViewzFactor = 1.0f;
        scene.unkEf4 = 1.0f;
    }
}

void UpdateViewCameras(RmScene& scene, const PipelineSlot& slot, s32 viewCount) {
    for (s32 i = 0; i < viewCount; ++i) {
        const u32 view = static_cast<u32>(i);
        RmItem& item = scene.pItems[view < scene.itemCount ? view : 0];
        agl::lyr::Layer* pHolder = GetLayer3D(slot, view);
        if (pHolder == nullptr) {
            SetCameras(item, GetEmptyCameras());
            continue;
        }
        constexpr u32 kClearsViews = 1u << 1;
        if ((scene.flagsE2c & kClearsViews) != 0) {
            std::fill(std::begin(pHolder->clearColor), std::end(pHolder->clearColor), 0.0f);
            pHolder->clearFlags = 1;
            pHolder->layer3DFlags = pHolder->layer3DFlags | agl::lyr::Layer3DFlag::LowestPriority | agl::lyr::Layer3DFlag::OptionalStep2;
            scene.flagsE2c &= ~kClearsViews;
        }
        const ItemCameras cameras = FindCameras(pHolder);
        SetCameras(item, cameras);
        if (pHolder->pCamera == nullptr || pHolder->pProjection == nullptr) {
            const ItemCameras empty = GetEmptyCameras();
            pHolder->pCamera = static_cast<const sead::Camera*>(empty.pCamera);
            pHolder->pProjection = static_cast<sead::Projection*>(empty.pProjection);
        }
        if (cameras.pCamera == nullptr || cameras.pProjection == nullptr) SetCameras(item, GetEmptyCameras());

        if (!NN_UTIL_HAS_ALL(pHolder->state, agl::lyr::LayerState::Enabled | agl::lyr::LayerState::Unk1)) continue;
        const RmCascadeOwner& cascades = *scene.pCascades;
        const f32 wanted = cascades.pRecords[view < cascades.count ? view : 0].focus;
        FocusSet& focus = *scene.pB78;
        focus.pViews[view < focus.viewCount ? view : 0].target = wanted != wanted ? kDefaultFocus : wanted;
        SmoothViewFocus(focus, view, pHolder, s_pFrameTimer->stepRatio);
        scene.pDofSettings->pViews[view < static_cast<u32>(scene.pDofSettings->viewCount) ? view : 0].nearestDistance = focus.pViews[0].focus;
    }
}

void UpdateSecondSceneCameras(RmScene& scene, const PipelineList& pipelines) {
    const PipelineSlot& slot = pipelines.pSlots[pipelines.count < 2 ? 0 : 1];
    for (s32 i = 0; i < static_cast<s32>(scene.secondItemCount); ++i) {
        const u32 view = static_cast<u32>(i);
        RmSecondItem& item = scene.pSecondItems[view < scene.secondItemCount ? view : 0];
        agl::lyr::Layer* pHolder = GetLayer3D(slot, view);
        const ItemCameras cameras = pHolder != nullptr ? FindCameras(pHolder) : ItemCameras{};
        const bool isWhole = cameras.pCamera != nullptr && cameras.pProjection != nullptr;
        SetCameras(item, isWhole ? cameras : GetEmptyCameras());
    }
}

/// The base size and the choice's start, when the mode or the player's settings changed
void UpdateBaseResolution(RmScene& scene, ConsoleKind consoleMode) {
    if (!NN_UTIL_HAS_ANY(scene.renderFlags, EnvRenderFlag::SizeChanged | EnvRenderFlag::ModeChanged)) return;
    ResolutionControl& control = *scene.pResolution;
    nn::os::AtomicRef<u32> flags(control.flags);
    if (!NN_UTIL_HAS_ANY(scene.renderFlags, EnvRenderFlag::DynamicResolution))
        flags.fetch_and(~ResolutionControl::Flag_Dynamic, nn::os::MemoryOrder_Relaxed);
    else flags.fetch_or(ResolutionControl::Flag_Dynamic, nn::os::MemoryOrder_Relaxed);

    s32 mode = (control.flags & ResolutionControl::Flag_Dynamic) != 0 ? 0 : 2;
    if (consoleMode == ConsoleKind::Handheld) mode = 1;
    if (NN_UTIL_HAS_ANY(scene.renderFlags, EnvRenderFlag::SizeChanged) || mode != scene.baseMode) {
        scene.baseMode = mode;
        SetBaseResolution(scene, mode);
        scene.renderFlags = scene.renderFlags & ~EnvRenderFlag::SizeChanged;
    }
    RestartResolution(scene);
    scene.renderFlags = scene.renderFlags & ~EnvRenderFlag::ModeChanged;
}

constexpr u32 kScaleChanged = 1u << 3;   // RmScene::flagsE2c
constexpr u32 kRestartsChoice = 1u << 0;

s32 GetSizeStep(const RmScene& scene) { return scene.usesAnySize != 0 ? 1 : kSizeStep; }

/// The frame's choice of the 3D's scale
void ChooseScale(RmScene& scene, const DisplaySettings& settings, ConsoleKind consoleMode) {
    constexpr u32 kCubeFlags = 3u << 6;
    constexpr u32 kCubeDraws = 1u << 6;
    const f32 playersScale = engine::FixedRenderScale();

    ResolutionFrame frame;
    const RmItem& item = scene.pItems[0];
    const sead::Camera& camera = *item.pLightAnchor;
    std::copy_n(&camera.getViewMatrix().m[0][0], std::size(frame.camera), frame.camera);
    frame.sizeStep = GetSizeStep(scene);
    const s32 size = static_cast<s32>(scene.outputSize * scene.resolutionScale);
    frame.renderedSize = static_cast<f32>(size / frame.sizeStep * frame.sizeStep);
    frame.referenceSize = scene.baseFrameSize;
    frame.count3C = item.count8c8;
    frame.count40 = item.count8cc;
    frame.mode = static_cast<u32>(static_cast<s32>(settings.mode));
    frame.outputSize = scene.outputSize;
    frame.leastScale = 0.4525f;
    frame.flag5B = (scene.pCubeProbe->flags & kCubeFlags) == kCubeDraws;
    frame.isHeld = NN_UTIL_HAS_ANY(scene.lodFlags, EnvLodFlag::HoldsResolution) || (scene.holdsResolution & 1) != 0 ||
        scene.resolutionHoldFrames != 0;
    frame.model = consoleMode != ConsoleKind::Handheld;
    scene.resolutionHoldFrames = static_cast<s8>(nn::util::Max<s32>(scene.resolutionHoldFrames, 1) - 1);

    const ResolutionChoice choice = scene.pResolution->Update(frame);
    const auto calcScale = [&](f32 scale) { return scene.baseFrameSize * scale / scene.outputSize; };
    if (choice.state == ResolutionChoice::State_Changed) scene.flagsE2c |= kScaleChanged;
    if (choice.state == ResolutionChoice::State_Fixed) scene.flagsE2c |= kRestartsChoice;
    if (choice.state != ResolutionChoice::State_Same && playersScale > 0.0f) {
        // The player's scale, when it is not the one in use
        constexpr f32 kSame = 1e-4f;
        const f32 wanted = scene.outputSize != 0.0f ? playersScale * scene.baseFrameSize / scene.outputSize : playersScale;
        const f32 difference = scene.resolutionScale - wanted;
        if (difference > kSame || difference < -kSame) scene.flagsE2c |= kScaleChanged;
    }

    constexpr EnvRenderFlag kFixedSteps = EnvRenderFlag::ThreeQuarters | EnvRenderFlag::Half;
    const u64 fixedSteps = playersScale > 0.0f ? 0 : static_cast<u64>(scene.renderFlags) & static_cast<u64>(kFixedSteps);
    if (fixedSteps != 0) {
        scene.resolutionScale = calcScale((fixedSteps & static_cast<u64>(EnvRenderFlag::Half)) != 0 ? 0.5f : 0.75f);
    } else if ((scene.flagsE2c & kScaleChanged) != 0) {
        scene.resolutionScale = calcScale(choice.scale);
    }
}

/// The views' scale from the 3D's
void ApplyScale(RmScene& scene, RenderPipeline& pipeline, const DisplaySettings& settings, s32 viewCount) {
    constexpr f32 kRoundUp = 1e-6f;
    const bool isFixedStep = NN_UTIL_HAS_ANY(scene.renderFlags, EnvRenderFlag::ThreeQuarters | EnvRenderFlag::Half);
    if (!isFixedStep && (scene.flagsE2c & kScaleChanged) == 0) return;

    const DisplaySettings::Scale& displayScale = NN_UTIL_HAS_ANY(settings.flags, DisplaySettingsSelect::SecondScale) ? settings.secondScale : settings.firstScale;
    // (the engine cuts the scale so that the 3D is no larger than the output; the player's scale may make it larger)
    const f32 scale = scene.resolutionScale;
    const s32 step = GetSizeStep(scene);
    const f32 size = scale * static_cast<f32>(settings.frameSize.height) * displayScale.y;
    const f32 stepped = static_cast<f32>(static_cast<s32>(size) / step * step);
    const f32 ratio = scale * stepped / size + kRoundUp;
    for (s32 i = 0; i < viewCount; i = static_cast<u8>(i + 1)) {
        RenderPassConfigEntry& entry = pipeline.pPassConfig->GetEntry(static_cast<u32>(i));
        entry.renderScale[0] = ratio;
        entry.renderScale[1] = ratio;
    }
    scene.flagsE2c &= ~kScaleChanged;
}

void UpdateBakeLights(BakeLightResourceManager& bake) {
    constexpr s32 kState_Loading = 1;
    constexpr s32 kState_Loaded = 2;
    nn::os::LockMutex(&bake.mutex);
    const bool isReady = bake.state == kState_Loading && bake.handle.Update();
    const bool isFailed = isReady && bake.handle.IsFailed();
    if (bake.state == BakeLightResourceManager::State_Release || isFailed) {
        bake.handle.Unload();
        bake.state = 0;
    } else if (isReady) {
        bake.state = kState_Loaded;
    }
    nn::os::UnlockMutex(&bake.mutex);
}

}  // namespace

void UpdateScene(RmScene& scene, bool isPaused) {
    if (!NN_UTIL_HAS_ANY(scene.renderFlags, EnvRenderFlag::ApplyRenderingMode)) return;
    const auto& pipelines = *static_cast<const PipelineList*>(hr_pPipelineList);
    const PipelineSlot& slot = pipelines.pSlots[0];
    RenderPipeline& pipeline = *slot.pPipeline;
    pipeline.timeScale = isPaused ? 0.0f : 1.0f;
    pipeline.jobFlags3b15 = pipeline.jobFlags3b15 | PipelineFlag3b15::CopyClocks;
    if (agl::env::CubeManager* pProbes = pipeline.pProbes) {
        const SlotSource& source = *scene.pSlotSource;
        const StaticShadowDraw& staticShadow = pipeline.shadowModule.staticShadowDraw;
        pProbes->SetSystemTexture(4, &staticShadow.sampler);
        pProbes->SetSystemTexture(26, NN_UTIL_HAS_ANY(source.flags, WaterSlotSourceFlag::OwnTexture) ? &source.texture
                                  : agl::s_pPrimitiveTextures->Get(agl::PrimitiveTexture::Black2DArray));
    }
    SortGridObjects(*scene.pAf8);
    DoRestarts(scene);
    const ConsoleKind consoleMode = s_pConsoleMode->mode;
    UpdateLod(scene, consoleMode);
    const s32 viewCount = static_cast<s32>(scene.itemCount);
    UpdateViewCameras(scene, slot, viewCount);
    UpdateSecondSceneCameras(scene, pipelines);
    UpdateBaseResolution(scene, consoleMode);

    const DisplaySettings& settings = *s_pSystemTask->pDisplaySettings;
    bool isChosen = true;
    if (s_pGameFlags->IsSet(kFullScreenDemo)) {
        constexpr s8 kWaits = 3;
        scene.pResolution->measureWait = kWaits;
        isChosen = (scene.flagsE2c & kScaleChanged) != 0;
    }
    if (isChosen) ChooseScale(scene, settings, consoleMode);
    if ((scene.flagsE2c & kRestartsChoice) != 0) {
        RestartResolution(scene);
        scene.flagsE2c &= ~kRestartsChoice;
    }
    if (NN_UTIL_HAS_ANY(scene.renderFlags, EnvRenderFlag::PictureChanged)) {
        constexpr u16 kAntiAliasingChanged = 1u << 6;
        scene.renderFlags = scene.renderFlags & ~EnvRenderFlag::PictureChanged;
        PictureSettings& picture = *s_pPictureSettings;
        if (scene.antiAliasing != picture.antiAliasing) {
            picture.antiAliasing = static_cast<u8>(scene.antiAliasing);
            picture.changes |= kAntiAliasingChanged;
        }
    }
    ApplyScale(scene, pipeline, settings, viewCount);
    UpdateBakeLights(*scene.pBakeLights);
    LocalManagerFlag& localFlags = scene.pLocalShadow->flags;
    localFlags = (localFlags & ~LocalManagerFlag::kNoVisibility) | (isPaused ? LocalManagerFlag::kNoVisibility
                                                                    : LocalManagerFlag::None);
}

}  // namespace gsys
