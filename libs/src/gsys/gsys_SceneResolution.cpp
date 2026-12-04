// The scene's update before its pictures: the views' cameras, the restarts that were asked for, the 3D's scale
#include <algorithm>
#include <atomic>
#include <cmath>

#include "agl/agl_CubeMap.h"
#include "agl/agl_Layer.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "engine/engine_SettingsParam.h"
#include "gsys/gsys_BakeStream.h"
#include "gsys/gsys_DofSettings.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_LodParam.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_ResolutionControl.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_SceneShadingAnalyzer.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_View.h"
#include "gsys/gsys_ViewCameraHolder.h"
#include "gsys/gsys_ViewSteps.h"
#include "gsys/gsys_Water.h"
#include "sead/sead_Projection.h"

namespace gsys {

namespace {

template <typename T>
T& GetObject(void* pAddress) {
    return **static_cast<T**>(pAddress);
}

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

struct DisplayLayers {
    u8 reserved00[0x20] = {};
    u32 count = 0;                  // +0x20
    u8 reserved24[4] = {};
    void* const* ppLayers = nullptr;   // +0x28
};
static_assert(NN_OFFSETOF(DisplayLayers, ppLayers) == 0x28);

/// The mode the console runs in
struct ConsoleMode {
    static constexpr u32 Mode_Handheld = 0;
    static constexpr u32 Mode_Docked = 1;

    u8 reserved00[0x20] = {};
    u32 mode = 0;                   // +0x20
};
static_assert(NN_OFFSETOF(ConsoleMode, mode) == 0x20);

/// The game's named flags, as bits
struct GameFlags {
    struct Table {
        const u32* pKeys = nullptr;        // +0x00: 0: none
        const u8* pBits = nullptr;         // +0x08: the bit's number, by the key's place
        u8 reserved10[4] = {};
        u32 capacity = 0;                  // +0x14
    };

    u8 reserved00[0x30] = {};
    u32 bits[4] = {};                      // +0x30
    const Table* pTable = nullptr;         // +0x40

    bool IsSet(u32 key) const {
        if (pTable == nullptr || pTable->capacity == 0) return false;
        const u32 capacity = pTable->capacity;
        const u32 start = key % capacity;
        u32 place = start;
        do {
            const u32 found = pTable->pKeys[place];
            if (found == key) return pTable->pBits != nullptr && (bits[pTable->pBits[place] >> 5] >> (pTable->pBits[place] & 31) & 1) != 0;
            if (found == 0) return false;
            place = place + 1 < capacity ? place + 1 : 0;
        } while (place != start);
        return false;
    }
};
static_assert(NN_OFFSETOF(GameFlags, pTable) == 0x40);

/// The stage's demos, the one that plays
struct DemoPlayer {
    struct Sequence {
        const void* pVtable = nullptr;
        u8 reserved08[0x24] = {};
        s32 state = 0;                     // +0x2c
    };
    struct Demo {
        u8 reserved000[0x220] = {};
        Sequence* pSequence = nullptr;     // +0x220
        u8 reserved228[0x254 - 0x228] = {};
        s32 kind = 0;                      // +0x254
    };

    u8 reserved000[0xeb0] = {};
    s32 demoCount = 0;                     // +0xeb0
    u8 reservedEB4[4] = {};
    const Demo* const* ppDemos = nullptr;  // +0xeb8
    u8 reservedEC0[0xf18 - 0xec0] = {};
    u32 current = 0;                       // +0xf18
};
static_assert(NN_OFFSETOF(DemoPlayer, ppDemos) == 0xeb8);
static_assert(NN_OFFSETOF(DemoPlayer, current) == 0xf18);

struct SystemTextures {
    u8 reserved00[0x20] = {};
    const SlotTextureView* pProbeTexture = nullptr;   // +0x20
};
static_assert(NN_OFFSETOF(SystemTextures, pProbeTexture) == 0x20);

struct PictureSettings {
    u8 reserved00[8] = {};
    u16 changes = 0;                       // +0x08
    u8 reserved0A[0xb0 - 0xa] = {};
    u8 antiAliasing = 0;                   // +0xb0 (the name is a guess)
};
static_assert(NN_OFFSETOF(PictureSettings, antiAliasing) == 0xb0);

struct FrameTimer {
    u8 reserved00[0x10] = {};
    f32 step = 0.0f;                       // +0x10
};
static_assert(NN_OFFSETOF(FrameTimer, step) == 0x10);

/// The object as a class, null: it is not one
void* Cast(void* pObject, void* pType, void* pTypeVtable, usize virtualIndex) {
    if (pObject == nullptr) return nullptr;
    // (a type object is made at its first use; it is only its table of virtual functions)
    *static_cast<void**>(pType) = static_cast<u8*>(pTypeVtable) + agl::kVirtualTableHeader;
    return engine::GetCalls().settings_cast(engine::GetVirtual(pObject, virtualIndex), pObject, pType);
}

ViewCameraHolder* GetLayer3D(const PipelineSlot& slot, u32 view) {
    constexpr usize kVirtual_LayerCast = 2;
    const engine::Addresses& addresses = engine::GetAddresses();
    if (slot.pPipeline == nullptr) return nullptr;
    const s32 layer = slot.pLayers[view < slot.layerCount ? view : 0];
    if (layer == PipelineSlot::NoLayer) return nullptr;
    const auto& layers = GetObject<const DisplayLayers>(addresses.pDisplayRenderer);
    void* pLayer = layers.ppLayers[static_cast<u32>(layer) < layers.count ? layer : 0];
    return static_cast<ViewCameraHolder*>(Cast(pLayer, addresses.pLayer3DType, addresses.pLayer3DTypeVtable, kVirtual_LayerCast));
}

/// What a view's item holds of its layer
struct ItemCameras {
    ViewCameraHolder* pHolder = nullptr;
    void* pCamera = nullptr;       // its look-at camera
    void* pProjection = nullptr;   // its perspective projection
};

/// The layer's camera and projection (the attachment's when it has one in use) as the classes the scene needs
ItemCameras FindCameras(ViewCameraHolder* pHolder) {
    constexpr usize kVirtual_Cast = 0;
    const engine::Addresses& addresses = engine::GetAddresses();
    ItemCameras cameras;
    cameras.pHolder = pHolder;
    const ViewCameraAttachment* pAttachment = pHolder->GetUsedAttachment();
    void* pCamera = pAttachment != nullptr ? const_cast<void*>(static_cast<const void*>(&pAttachment->GetCamera()))
                    : pHolder->pCamera != nullptr ? const_cast<void*>(static_cast<const void*>(pHolder->pCamera))
                                                  : addresses.pDefaultCamera;
    void* pProjection = pAttachment != nullptr ? static_cast<void*>(pAttachment->pProjection)
                        : pHolder->pProjection != nullptr ? static_cast<void*>(pHolder->pProjection)
                                                          : addresses.pDefaultProjection;
    cameras.pCamera = Cast(pCamera, addresses.pCubeQueryType, addresses.pCubeQueryTypeVtable, kVirtual_Cast);
    cameras.pProjection = Cast(pProjection, addresses.pPerspectiveType, addresses.pPerspectiveTypeVtable, kVirtual_Cast);
    return cameras;
}

/// The cameras of a view without a layer of its own
ItemCameras GetEmptyCameras() {
    constexpr usize kVirtual_UpdateMatrix = 4;
    const engine::Addresses& addresses = engine::GetAddresses();
    auto* pCamera = static_cast<u8*>(addresses.pEmptyViewCamera);
    engine::GetCalls().camera_matrix_update(engine::GetVirtual(pCamera, kVirtual_UpdateMatrix), pCamera, pCamera + sizeof(void*));
    return {nullptr, pCamera, addresses.pEmptyViewProjection};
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
    for (EnvAf8::Object* pObject : grid.added) {
        auto& list = pObject->kind == 0 ? grid.main : grid.others;
        if (!list.isFull()) list.mPtrs[list.mPtrNum++] = pObject;
    }
    grid.unk120 = static_cast<u16>(grid.added.count);
    for (sead::ListNode* pNode = grid.added.head.next; pNode != &grid.added.head;) {
        sead::ListNode* pNext = pNode->next;
        pNode->prev = nullptr;
        pNode->next = nullptr;
        pNode = pNext;
    }
    grid.added.count = 0;
    grid.added.head.prev = &grid.added.head;
    grid.added.head.next = &grid.added.head;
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
    constexpr u16 kMainViewChanged = 1u << 1;
    if (scene.restartsView == 1) {
        if ((scene.pCascades->pRecords[0].flags7338 & kMainViewChanged) != 0 || (scene.restartsViewAlways & 1) != 0) {
            scene.pCubeProbe->flags |= agl::env::CubeCopyFlag::kRestart;
            scene.pCubeProbe->burstFrames = -1;
            scene.pQuality->pViews[0].flags |= 1;
            for (u32 i = 0; i < scene.lightActorCount; ++i) engine::GetCalls().light_actor_restart(scene.ppLightActors[i]);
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
        std::atomic_ref<u32>(analyzer.stateFlags).fetch_or(SceneShadingAnalyzer::State_Restart, std::memory_order_relaxed);
        analyzer.skipsUpdate = 1;
        scene.restartsExposure = 0;
        scene.pVolumeFog->framesWithoutHistory = kFogFramesWithoutHistory;
    }
    scene.lightActorCount = 0;
}

bool IsDemoEnding() {
    constexpr s32 kKind_WithSequence = 1;
    constexpr usize kVirtual_IsEnding = 8;
    struct StageHolder {
        u8 reserved00[0x68] = {};
        const DemoPlayer* pDemos = nullptr;   // +0x68
    };
    const DemoPlayer* pDemos = GetObject<const StageHolder>(engine::GetAddresses().pStageHolder).pDemos;
    if (pDemos == nullptr || pDemos->ppDemos == nullptr || pDemos->demoCount < 1) return false;
    if (pDemos->current >= static_cast<u32>(pDemos->demoCount)) return false;
    const DemoPlayer::Demo* pDemo = pDemos->ppDemos[pDemos->current];
    if (pDemo == nullptr || pDemo->kind != kKind_WithSequence) return false;
    return (engine::GetCalls().demo_is_ending(engine::GetVirtual(pDemo->pSequence, kVirtual_IsEnding), pDemo->pSequence) & 1) != 0;
}

void UpdateLod(RmScene& scene, u32 consoleMode) {
    constexpr u32 kDemoEnding = 1u << 13;
    void* pType = engine::GetAddresses().pLodParamType;
    const auto& param = *reinterpret_cast<const LodParam*>(scene.pLodParamResource->pParam);
    const bool isEnding = IsDemoEnding();
    const_cast<FocusSet*>(reinterpret_cast<const FocusSet*>(scene.pB78))->mode = static_cast<u8>(FocusMode::kDirect);
    auto& quality = *reinterpret_cast<SunShadowQuality*>(scene.pQuality);
    if (isEnding) {
        quality.flags |= kDemoEnding;
        scene.lodFovy = engine::FindOwner(param, &LodParam::ownDemoFovyScale, pType).demoFovyScale;
    } else {
        quality.flags &= ~kDemoEnding;
        scene.lodFovy = engine::FindOwner(param, &LodParam::ownFovyScale, pType).fovyScale;
    }
    scene.lodReferenceHeight = 1080.0f;
    if (consoleMode == ConsoleMode::Mode_Handheld) {
        scene.unkD90 = engine::FindOwner(param, &LodParam::ownHandheldUnk, pType).handheldUnk;
        scene.lodReferenceHeight = 720.0f;
        scene.unkE68 = 4.0f / 3.0f;
        scene.unkEf4 = 2.0f / 3.0f;
    } else if (consoleMode == ConsoleMode::Mode_Docked) {
        scene.unkD90 = engine::FindOwner(param, &LodParam::ownDockedUnk, pType).dockedUnk;
        scene.unkE68 = 1.0f;
        scene.unkEf4 = 1.0f;
    }
}

void UpdateViewCameras(RmScene& scene, const PipelineSlot& slot, s32 viewCount) {
    const engine::Addresses& addresses = engine::GetAddresses();
    for (s32 i = 0; i < viewCount; ++i) {
        const u32 view = static_cast<u32>(i);
        RmItem& item = scene.pItems[view < scene.itemCount ? view : 0];
        ViewCameraHolder* pHolder = GetLayer3D(slot, view);
        if (pHolder == nullptr) {
            SetCameras(item, GetEmptyCameras());
            continue;
        }
        constexpr u32 kClearsViews = 1u << 1;
        if ((scene.flagsE2c & kClearsViews) != 0) {
            std::fill(std::begin(pHolder->clearColor), std::end(pHolder->clearColor), 0.0f);
            pHolder->flags92 = 1;
            pHolder->flags8e9 |= 3;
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

        constexpr u16 kHasFocus = 3;
        if ((pHolder->flags88 & kHasFocus) != kHasFocus) continue;
        const RmCascadeOwner& cascades = *scene.pCascades;
        const f32 wanted = cascades.pRecords[view < cascades.count ? view : 0].focus;
        FocusSet& focus = *const_cast<FocusSet*>(reinterpret_cast<const FocusSet*>(scene.pB78));
        focus.pViews[view < focus.viewCount ? view : 0].target = wanted != wanted ? kDefaultFocus : wanted;
        SmoothViewFocus(focus, view, pHolder, GetObject<const FrameTimer>(addresses.pFrameTimer).step);
        scene.pDofSettings->pViews[view < static_cast<u32>(scene.pDofSettings->viewCount) ? view : 0].nearestDistance = focus.pViews[0].focus;
    }
}

void UpdateSecondSceneCameras(RmScene& scene, const PipelineList& pipelines) {
    const PipelineSlot& slot = pipelines.pSlots[pipelines.count < 2 ? 0 : 1];
    for (s32 i = 0; i < static_cast<s32>(scene.secondItemCount); ++i) {
        const u32 view = static_cast<u32>(i);
        RmSecondItem& item = scene.pSecondItems[view < scene.secondItemCount ? view : 0];
        ViewCameraHolder* pHolder = GetLayer3D(slot, view);
        const ItemCameras cameras = pHolder != nullptr ? FindCameras(pHolder) : ItemCameras{};
        const bool isWhole = cameras.pCamera != nullptr && cameras.pProjection != nullptr;
        SetCameras(item, isWhole ? cameras : GetEmptyCameras());
    }
}

/// The base size and the choice's start, when the mode or the player's settings changed
void UpdateBaseResolution(RmScene& scene, u32 consoleMode) {
    constexpr u64 kSizeChanged = 1u << 6;
    constexpr u64 kModeChanged = 1u << 10;
    constexpr u64 kDynamic = 1u << 11;
    if ((scene.renderFlags & (kSizeChanged | kModeChanged)) == 0) return;
    ResolutionControl& control = *scene.pResolution;
    std::atomic_ref<u32> flags(control.flags);
    if ((scene.renderFlags & kDynamic) == 0) flags.fetch_and(~ResolutionControl::Flag_Dynamic, std::memory_order_relaxed);
    else flags.fetch_or(ResolutionControl::Flag_Dynamic, std::memory_order_relaxed);

    s32 mode = (control.flags & ResolutionControl::Flag_Dynamic) != 0 ? 0 : 2;
    if (consoleMode == ConsoleMode::Mode_Handheld) mode = 1;
    if ((scene.renderFlags & kSizeChanged) != 0 || mode != scene.baseMode) {
        scene.baseMode = mode;
        SetBaseResolution(scene, mode);
        scene.renderFlags &= ~kSizeChanged;
    }
    RestartResolution(scene);
    scene.renderFlags &= ~kModeChanged;
}

constexpr u64 kThreeQuarters = 1u << 3;
constexpr u64 kHalf = 1u << 4;
constexpr u32 kScaleChanged = 1u << 3;   // RmScene::flagsE2c
constexpr u32 kRestartsChoice = 1u << 0;

s32 GetSizeStep(const RmScene& scene) { return scene.usesAnySize != 0 ? 1 : kSizeStep; }

/// The frame's choice of the 3D's scale
void ChooseScale(RmScene& scene, const DisplaySettings& settings, u32 consoleMode) {
    constexpr u32 kHoldsLevel = 1u << 5;
    constexpr u32 kCubeFlags = 3u << 6;
    constexpr u32 kCubeDraws = 1u << 6;
    const f32 playersScale = engine::FixedRenderScale();

    ResolutionFrame frame;
    const RmItem& item = scene.pItems[0];
    const auto& camera = *reinterpret_cast<const sead::Camera*>(item.pLightAnchor);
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
    frame.isHeld = (scene.lodFlags & kHoldsLevel) != 0 || (scene.holdsResolution & 1) != 0 || scene.resolutionHoldFrames != 0;
    frame.model = consoleMode != ConsoleMode::Mode_Handheld;
    scene.resolutionHoldFrames = static_cast<s8>(std::max<s32>(scene.resolutionHoldFrames, 1) - 1);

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

    const u64 fixedSteps = playersScale > 0.0f ? 0 : scene.renderFlags & (kThreeQuarters | kHalf);
    if (fixedSteps != 0) {
        scene.resolutionScale = calcScale((fixedSteps & kHalf) != 0 ? 0.5f : 0.75f);
    } else if ((scene.flagsE2c & kScaleChanged) != 0) {
        scene.resolutionScale = calcScale(choice.scale);
    }
}

/// The views' scale from the 3D's
void ApplyScale(RmScene& scene, RenderPipeline& pipeline, const DisplaySettings& settings, s32 viewCount) {
    constexpr f32 kRoundUp = 1e-6f;
    const bool isFixedStep = (scene.renderFlags & (kThreeQuarters | kHalf)) != 0;
    if (!isFixedStep && (scene.flagsE2c & kScaleChanged) == 0) return;

    const DisplaySettings::Scale& displayScale = (settings.flags & DisplaySettings::Select_SecondScale) != 0 ? settings.secondScale : settings.firstScale;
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
    const engine::Calls& calls = engine::GetCalls();
    engine::LockMutex(&bake.mutex);
    const bool isReady = bake.state == kState_Loading && (calls.resource_handle_update(bake.handle, 0) & 1) != 0;
    const bool isFailed = isReady && (calls.resource_handle_is_failed(bake.handle) & 1) != 0;
    if (bake.state == BakeLightResourceManager::State_Release || isFailed) {
        calls.resource_handle_release(bake.handle);
        bake.state = 0;
    } else if (isReady) {
        bake.state = kState_Loaded;
    }
    engine::UnlockMutex(&bake.mutex);
}

}  // namespace

void UpdateScene(RmScene& scene, bool isPaused) {
    if ((scene.renderFlags & RmScene::RenderFlag_ApplyRenderingMode) == 0) return;
    const engine::Addresses& addresses = engine::GetAddresses();
    const auto& pipelines = GetObject<const PipelineList>(addresses.pPipelineList);
    const PipelineSlot& slot = pipelines.pSlots[0];
    RenderPipeline& pipeline = *slot.pPipeline;
    pipeline.timeScale = isPaused ? 0.0f : 1.0f;
    pipeline.jobFlags3b15 |= RenderPipeline::Flag3b14_CopyClocks >> 8;
    if (agl::env::CubeManager* pProbes = pipeline.pProbes) {
        const SlotSource& source = *scene.pSlotSource;
        const auto& system = GetObject<const SystemTextures>(addresses.pSystemTextures);
        const auto& staticShadow = reinterpret_cast<const StaticShadowDraw&>(pipeline.shadowModule.staticShadowDraw);
        pProbes->SetSystemTexture(4, reinterpret_cast<const SlotTextureView*>(&staticShadow.sampler));
        pProbes->SetSystemTexture(26, (source.flags & SlotSource::Flag_OwnTexture) != 0 ? &source.texture : system.pProbeTexture);
    }
    SortGridObjects(*scene.pAf8);
    DoRestarts(scene);
    const u32 consoleMode = GetObject<const ConsoleMode>(addresses.pConsoleMode).mode;
    UpdateLod(scene, consoleMode);
    const s32 viewCount = static_cast<s32>(scene.itemCount);
    UpdateViewCameras(scene, slot, viewCount);
    UpdateSecondSceneCameras(scene, pipelines);
    UpdateBaseResolution(scene, consoleMode);

    const DisplaySettings& settings = *GetObject<const agl::lyr::LayerRenderer>(addresses.pLayerRenderer).pDisplaySettings;
    bool isChosen = true;
    if (GetObject<const GameFlags>(addresses.pGameFlags).IsSet(kFullScreenDemo)) {
        constexpr s8 kWaits = 3;
        scene.pResolution->measureWait = kWaits;
        isChosen = (scene.flagsE2c & kScaleChanged) != 0;
    }
    if (isChosen) ChooseScale(scene, settings, consoleMode);
    if ((scene.flagsE2c & kRestartsChoice) != 0) {
        RestartResolution(scene);
        scene.flagsE2c &= ~kRestartsChoice;
    }
    constexpr u64 kPictureChanged = 1u << 25;
    if ((scene.renderFlags & kPictureChanged) != 0) {
        constexpr u16 kAntiAliasingChanged = 1u << 6;
        scene.renderFlags &= ~kPictureChanged;
        auto& picture = GetObject<PictureSettings>(addresses.pPictureSettings);
        if (scene.antiAliasing != picture.antiAliasing) {
            picture.antiAliasing = static_cast<u8>(scene.antiAliasing);
            picture.changes |= kAntiAliasingChanged;
        }
    }
    ApplyScale(scene, pipeline, settings, viewCount);
    UpdateBakeLights(*scene.pBakeLights);
    u32& localFlags = scene.pLocalShadow->flags;
    localFlags = (localFlags & ~LocalManagerFlag::kNoVisibility) | (isPaused ? LocalManagerFlag::kNoVisibility : 0);
}

}  // namespace gsys
