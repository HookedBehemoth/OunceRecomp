// The sizes the 3D's scale is taken from, and the levels of its choice
#include <algorithm>
#include <vector>

#include "agl/agl_Layer.h"
#include "agl/agl_Parameter.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_ResolutionControl.h"

namespace gsys {

struct ResolutionLevelParam : agl::utl::ParameterObjHeader {
    u8 reserved28[0x10] = {};
    u32 index = 0;       // +0x38
    f32 scale = 0.0f;    // +0x3c
    u8 ownScale = 0;     // +0x40
    u8 ownIndex = 0;     // +0x41
};
static_assert(NN_OFFSETOF(ResolutionLevelParam, index) == 0x38);
static_assert(NN_OFFSETOF(ResolutionLevelParam, ownIndex) == 0x41);

/// Levels; the parent's are before these
struct ResolutionLevelList {
    u8 reserved00[8] = {};
    s32 count = 0;                                          // +0x08
    u8 reserved0C[4] = {};
    const ResolutionLevelParam* const* ppLevels = nullptr;  // +0x10
    const ResolutionLevelList* pParent = nullptr;           // +0x18
};
static_assert(NN_OFFSETOF(ResolutionLevelList, pParent) == 0x18);

struct ResolutionSetParam : agl::utl::ParameterObjHeader {
    u8 reserved28[0x10] = {};
    ResolutionLevelList levels;   // +0x38
    u8 reserved58[8] = {};
    s32 lowerDelay = 0;           // +0x60
    f32 budget = 0.0f;            // +0x64
    s32 raiseDelay = 0;           // +0x68
    u8 ownRaiseDelay = 0;         // +0x6c
    u8 ownLowerDelay = 0;         // +0x6d
    u8 ownBudget = 0;             // +0x6e
    u8 ownLevels = 0;             // +0x6f
};
static_assert(NN_OFFSETOF(ResolutionSetParam, lowerDelay) == 0x60);
static_assert(NN_OFFSETOF(ResolutionSetParam, ownLevels) == 0x6f);

struct BaseResolutionParam : agl::utl::ParameterObjHeader {
    u8 reserved28[0x10] = {};
    s32 width = 0;            // +0x38
    s32 height = 0;           // +0x3c
    u8 reserved40[8] = {};
    s32 resolutionMode = 0;   // +0x48
    u8 ownSize = 0;           // +0x4c
    u8 reserved4D[1] = {};
    u8 ownResolutionMode = 0; // +0x4e
};
static_assert(NN_OFFSETOF(BaseResolutionParam, resolutionMode) == 0x48);
static_assert(NN_OFFSETOF(BaseResolutionParam, ownResolutionMode) == 0x4e);

/// An array whose places can be left to the parent's array
template <typename T>
struct InheritedArray {
    struct Place {
        const T* pValue = nullptr;
        u8 isOwn = 0;             // +0x8: bit 0
        u8 reserved09[7] = {};
    };

    u8 reserved00[8] = {};
    u32 count = 0;                // +0x08
    u8 reserved0C[4] = {};
    const Place* pPlaces = nullptr;   // +0x10
    u8 reserved18[8] = {};
    const InheritedArray* pParent = nullptr;   // +0x20

    /// The first array's of the chain that has it; a place past an array's end is its first place
    const T& Get(s32 index) const {
        for (const InheritedArray* pArray = this;; pArray = pArray->pParent) {
            const bool isInside = pArray->count > static_cast<u32>(index);
            const Place& place = pArray->pPlaces[isInside ? index : 0];
            if ((place.isOwn & 1) != 0) return *place.pValue;
            // (the last array's place counts even when it is not its own)
            if (pArray->pParent == nullptr) return *place.pValue;
        }
    }
};

struct ResolutionModesParam : agl::utl::ParameterObjHeader {
    u8 reserved28[0x10] = {};
    InheritedArray<ResolutionSetParam> sets;   // +0x38
    u8 reserved60[8] = {};
    u8 ownSets = 0;                            // +0x68
};
static_assert(NN_OFFSETOF(ResolutionModesParam, ownSets) == 0x68);

struct RenderSizeParam : agl::utl::ParameterObjHeader {
    u8 reserved28[0x38] = {};
    const ResolutionModesParam* pModes = nullptr;             // +0x060
    u8 reserved68[0x40] = {};
    InheritedArray<BaseResolutionParam> baseResolutions;      // +0x0a8
    u8 reservedD0[0x1a8 - 0xd0] = {};
    u8 ownBaseResolutions = 0;                                // +0x1a8
    u8 ownModes = 0;                                          // +0x1a9
};
static_assert(NN_OFFSETOF(RenderSizeParam, pModes) == 0x60);
static_assert(NN_OFFSETOF(RenderSizeParam, baseResolutions) == 0xa8);
static_assert(NN_OFFSETOF(RenderSizeParam, ownModes) == 0x1a9);

namespace {

struct LodParam : agl::utl::ParameterObjHeader {
    u8 reserved28[0x10] = {};
    f32 otherOffset = 0.0f;   // +0x38
    f32 offset = 0.0f;        // +0x3c
    u8 reserved40[0x18] = {};
    u8 ownOtherOffset = 0;    // +0x58
    u8 ownOffset = 0;         // +0x59
};
static_assert(NN_OFFSETOF(LodParam, ownOtherOffset) == 0x58);

struct World {
    u8 reserved000[0x2e9] = {};
    u8 takesOtherLodOffset = 0;   // +0x2e9
};
static_assert(NN_OFFSETOF(World, takesOtherLodOffset) == 0x2e9);

/// The first of the object and its parents that has the value itself, else the last
template <typename T>
const T& FindOwner(const T& param, u8 T::*pOwn, void* pType) {
    const T* pOwner = &param;
    while ((pOwner->*pOwn & agl::utl::kOwnParameterValue) == 0) {
        const agl::utl::ParameterNodeLink* pLink = pOwner->hasParent != 0 ? pOwner->pParentLink : nullptr;
        if (pLink == nullptr || pLink->generation != pOwner->linkGeneration || pLink->pObject == nullptr) break;
        // (a type object is made at its first use; it is only its table of virtual functions)
        *static_cast<void**>(pType) = static_cast<u8*>(engine::GetAddresses().pSettingsTypeVtable) + agl::kVirtualTableHeader;
        constexpr usize kVirtual_Cast = 0;
        void* pTarget = const_cast<void*>(pLink->pObject);
        const void* pParent = engine::GetCalls().settings_cast(engine::GetVirtual(pTarget, kVirtual_Cast), pTarget, pType);
        if (pParent == nullptr) break;
        pOwner = static_cast<const T*>(pParent);
    }
    return *pOwner;
}

struct Size {
    s32 width = 0;
    s32 height = 0;
};
Size UnpackSize(u64 size) { return {static_cast<s32>(static_cast<u32>(size)), static_cast<s32>(size >> 32)}; }

/// The display's size at the 3D's mode
Size GetDisplaySize() {
    const u64 windowSize = engine::GetCalls().window_frame_size();
    if (windowSize != 0) return UnpackSize(windowSize);
    const auto* pLayers = *static_cast<const agl::lyr::LayerRenderer* const*>(engine::GetAddresses().pLayerRenderer);
    const DisplaySettings& settings = *pLayers->pDisplaySettings;
    const DisplaySettings::Profile& profile = settings.profiles[settings.profile];
    const DisplaySettings::Scale& scale = profile.scales[settings.mode];
    return {static_cast<s32>(scale.x * static_cast<f32>(profile.width)), static_cast<s32>(scale.y * static_cast<f32>(profile.height))};
}

}  // namespace

void ResolutionControl::ForgetLevel() {
    constexpr s32 kNoLastLevel = -2;
    level = NoLevel;
    lastLevel = kNoLastLevel;
    raiseWait = 0;
    lowerWait = 0;
}

void ResolutionControl::SetLevels(const ResolutionModesParam& modes, s32 index) {
    constexpr s32 kMostLevels = 16;
    constexpr f32 kBudgetByMode[] = {-3.0f, -12.0f, -16.0f};
    const engine::Addresses& addresses = engine::GetAddresses();
    const ResolutionSetParam& set = FindOwner(modes, &ResolutionModesParam::ownSets, addresses.pResolutionModesType).sets.Get(index);
    const auto find = [&](u8 ResolutionSetParam::*pOwn) -> const ResolutionSetParam& {
        return FindOwner(set, pOwn, addresses.pResolutionSetType);
    };
    const ResolutionLevelList& list = find(&ResolutionSetParam::ownLevels).levels;
    if (list.count > kMostLevels) return;

    modeIndex = index;
    budgetBase = find(&ResolutionSetParam::ownBudget).budget;
    raiseDelay = find(&ResolutionSetParam::ownRaiseDelay).raiseDelay;
    lowerDelay = find(&ResolutionSetParam::ownLowerDelay).lowerDelay;

    for (ResolutionNode* pNode = levels.pNext; pNode != &levels;) {
        ResolutionNode* pNext = pNode->pNext;
        if (pNode->pPrev != nullptr) pNode->pPrev->pNext = pNext;
        if (pNext != nullptr) pNext->pPrev = pNode->pPrev;
        pNode->pPrev = nullptr;
        pNode->pNext = nullptr;
        --levelCount;
        auto* pLevel = reinterpret_cast<ResolutionLevel*>(reinterpret_cast<u8*>(pNode) - NN_OFFSETOF(ResolutionLevel, node));
        *reinterpret_cast<ResolutionLevel**>(pLevel) = pFreeLevels;
        pFreeLevels = pLevel;
        pNode = pNext;
    }

    std::vector<const ResolutionLevelList*> lists;
    for (const ResolutionLevelList* pList = &list; pList != nullptr; pList = pList->pParent) lists.push_back(pList);
    std::reverse(lists.begin(), lists.end());
    for (const ResolutionLevelList* pList : lists) {
        for (s32 i = 0; i < pList->count; ++i) {
            const ResolutionLevelParam& param = *pList->ppLevels[i];
            const f32 scale = FindOwner(param, &ResolutionLevelParam::ownScale, addresses.pResolutionLevelType).scale;
            const u32 levelIndex = FindOwner(param, &ResolutionLevelParam::ownIndex, addresses.pResolutionLevelType).index;
            if (levelCount >= levelCapacity) continue;
            ResolutionLevel* pLevel = pFreeLevels;
            pFreeLevels = *reinterpret_cast<ResolutionLevel**>(pLevel);
            pLevel->scale = scale;
            pLevel->index = levelIndex;
            pLevel->node = {levels.pPrev, &levels};
            levels.pPrev = &pLevel->node;
            if (pLevel->node.pPrev != nullptr) pLevel->node.pPrev->pNext = &pLevel->node;
            ++levelCount;
        }
    }
    if (frame.mode < 3) budget = (budgetOverride > 0.0f ? budgetOverride : budgetBase) + kBudgetByMode[frame.mode];
}

void RestartResolution(RmScene& scene) {
    constexpr u32 kApplyScale = 1u << 3;
    const engine::Addresses& addresses = engine::GetAddresses();
    const auto& param = *reinterpret_cast<const LodParam*>(scene.pLodParamResource->pParam);
    const World* pWorld = *static_cast<const World* const*>(addresses.pWorld);
    scene.lodDistanceOffset = pWorld->takesOtherLodOffset != 0
                                  ? FindOwner(param, &LodParam::ownOtherOffset, addresses.pLodParamType).otherOffset
                                  : FindOwner(param, &LodParam::ownOffset, addresses.pLodParamType).offset;
    scene.pResolution->ForgetLevel();
    scene.flagsE2c |= kApplyScale;
}

void SetBaseResolution(RmScene& scene, s32 modeIndex) {
    constexpr Size kShippedPicture = {2560, 1440};
    constexpr u32 kApplyScaleAndRestart = 1u << 3 | 1u << 0;
    const engine::Addresses& addresses = engine::GetAddresses();
    const Size picture = UnpackSize(engine::GetCalls().picture_size());
    const Size display = GetDisplaySize();
    const RenderSizeParam& sizes = *scene.pSizeParamResource->pParam;
    const BaseResolutionParam& base =
        FindOwner(sizes, &RenderSizeParam::ownBaseResolutions, addresses.pRenderSizeType).baseResolutions.Get(modeIndex);
    const BaseResolutionParam& sizeOwner = FindOwner(base, &BaseResolutionParam::ownSize, addresses.pBaseResolutionType);
    const s32 mode = FindOwner(base, &BaseResolutionParam::ownResolutionMode, addresses.pBaseResolutionType).resolutionMode;

    // The sizes are for the shipped picture: they follow the settings' one
    Size largest = {sizeOwner.width, sizeOwner.height};
    if (picture.width != kShippedPicture.width || picture.height != kShippedPicture.height) {
        largest.width = static_cast<s32>(static_cast<u32>(largest.width) * static_cast<u32>(picture.width) / kShippedPicture.width);
        largest.height = static_cast<s32>(static_cast<u32>(largest.height) * static_cast<u32>(picture.height) / kShippedPicture.height);
    }
    Size baseSize = {picture.width * 3 / 4, picture.height * 3 / 4};
    if (((scene.upscales | scene.followsDisplaySize) & 1) != 0)
        baseSize = {std::min(display.width, largest.width), std::min(display.height, largest.height)};
    scene.baseFrameWidth = static_cast<f32>(baseSize.width);
    scene.baseFrameSize = static_cast<f32>(baseSize.height);
    scene.outputSize = static_cast<f32>(display.height);

    scene.pResolution->SetLevels(*FindOwner(sizes, &RenderSizeParam::ownModes, addresses.pRenderSizeType).pModes, mode);
    scene.flagsE2c |= kApplyScaleAndRestart;
    engine::GetCalls().ndsr_stage_settings(&scene);
}

}  // namespace gsys
