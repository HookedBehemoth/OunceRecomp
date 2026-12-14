#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_EnvValues.h"

namespace gsys {

/// The blend types by value index, inherited one by one
template <u32 CountValue>
struct EnvBlendTypes {
    static constexpr u32 Count = CountValue;

    struct Entry {
        EnvBlendType type = EnvBlendType::Linear;
        u8 isSet = 0;        // bit 0: the array's own, else the parent's counts
    };

    const void* pVtable = nullptr;                  // +0x000
    Entry entries[Count];                           // +0x008
    u64 unkEnd = 0;
    const EnvBlendTypes* pParent = nullptr;

    /// (an index past the end reads the first entry)
    const Entry& GetEntry(u32 index) const { return entries[index < Count ? index : 0]; }
    EnvBlendType Get(u32 index) const {
        const EnvBlendTypes* pArray = this;
        while ((pArray->GetEntry(index).isSet & 1) == 0 && pArray->pParent != nullptr) pArray = pArray->pParent;
        return pArray->GetEntry(index).type;
    }
};
using EnvBlendTypeArray = EnvBlendTypes<0x82>;
using EnvSettingsBlendTypeArray = EnvBlendTypes<0x68>;
static_assert(sizeof(EnvBlendTypeArray::Entry) == 8);
static_assert(NN_OFFSETOF(EnvBlendTypeArray, pParent) == 0x420);
static_assert(NN_OFFSETOF(EnvSettingsBlendTypeArray, pParent) == 0x350);

extern const agl::utl::ParameterTypeId WmGlobalParamTypeId;

/// game::wm::WmGlobalParam
struct WmGlobalParam : agl::utl::InheritedParameterObj<WmGlobalParam> {
    u8 reserved028[0x60] = {};
    EnvSettingsBlendTypeArray settingsBlendTypes;    // +0x088
    u8 reserved3e0[0x10] = {};
    EnvBlendTypeArray blendTypes;       // +0x3f0
    agl::utl::ParameterCurve lightningCurve;         // +0x818
    agl::utl::ParameterCurve lightningShadowCurve;   // +0x838
    u8 reserved858[0x24] = {};
    f32 foliageValue = 0.0f;             // +0x87c: the foliage's global parameters have it (meaning U)
    s32 skyObjectFadeEndMinutes = 0;     // +0x880: after its start
    s32 skyObjectFadeMinutes = 0;        // +0x884: how long the fade is
    s32 skyObjectStartMinutes = 0;       // +0x888: after sunset begins
    f32 lightningFlashImTransRemainTime = 0.0f;                   // +0x88c
    u8 reserved890[0xc] = {};
    s32 moonRiseMinutes = 0;             // +0x89c: after the sunset
    s32 moonSetMinutes = 0;              // +0x8a0: after the sunrise
    u8 reserved8a4[0x14] = {};
    f32 starFadeInHours = 0.0f;          // +0x8b8: how long they take to come out
    f32 starFadeInBegin = 0.0f;          // +0x8bc: in hours
    f32 starFadeOutHours = 0.0f;         // +0x8c0
    f32 starFadeOutBegin = 0.0f;         // +0x8c4: in hours
    s32 twilightMinutes = 0;             // +0x8c8
    u8 reserved8cc[2] = {};
    u8 ownMoonRiseMinutes = 0;           // +0x8ce
    u8 ownMoonSetMinutes = 0;            // +0x8cf
    u8 ownSkyObjectStartMinutes = 0;     // +0x8d0
    u8 ownSkyObjectFadeEndMinutes = 0;   // +0x8d1
    u8 ownSkyObjectFadeMinutes = 0;      // +0x8d2
    u8 ownTwilightMinutes = 0;           // +0x8d3
    u8 reserved8d4[0xa] = {};
    u8 ownBlendTypes = 0;               // +0x8de
    u8 ownSettingsBlendTypes = 0;       // +0x8df
    u8 reserved8e0[4] = {};
    u8 ownLightningShadowCurve = 0;      // +0x8e4
    u8 ownLightningCurve = 0;            // +0x8e5
    u8 ownLightningFlashImTransRemainTime = 0;                    // +0x8e6
    u8 ownFoliageValue = 0;              // +0x8e7
    u8 ownStarFadeInBegin = 0;           // +0x8e8
    u8 ownStarFadeInHours = 0;           // +0x8e9
    u8 ownStarFadeOutBegin = 0;          // +0x8ea
    u8 ownStarFadeOutHours = 0;          // +0x8eb
};
static_assert(NN_OFFSETOF(WmGlobalParam, blendTypes) == 0x3f0);
static_assert(NN_OFFSETOF(WmGlobalParam, foliageValue) == 0x87c);
static_assert(NN_OFFSETOF(WmGlobalParam, ownFoliageValue) == 0x8e7);
static_assert(NN_OFFSETOF(WmGlobalParam, skyObjectFadeEndMinutes) == 0x880);
static_assert(NN_OFFSETOF(WmGlobalParam, moonSetMinutes) == 0x8a0);
static_assert(NN_OFFSETOF(WmGlobalParam, twilightMinutes) == 0x8c8);
static_assert(NN_OFFSETOF(WmGlobalParam, ownLightningCurve) == 0x8e5);
static_assert(NN_OFFSETOF(WmGlobalParam, ownSkyObjectFadeEndMinutes) == 0x8d1);
static_assert(NN_OFFSETOF(WmGlobalParam, ownBlendTypes) == 0x8de);
/// WmGlobalParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&WmGlobalParamTypeId,
                                 agl::utl::Inherit<&WmGlobalParam::moonRiseMinutes, &WmGlobalParam::ownMoonRiseMinutes>,
                                 agl::utl::Inherit<&WmGlobalParam::moonSetMinutes, &WmGlobalParam::ownMoonSetMinutes>,
                                 agl::utl::Inherit<&WmGlobalParam::skyObjectStartMinutes,
                                                   &WmGlobalParam::ownSkyObjectStartMinutes>,
                                 agl::utl::Inherit<&WmGlobalParam::skyObjectFadeEndMinutes,
                                                   &WmGlobalParam::ownSkyObjectFadeEndMinutes>,
                                 agl::utl::Inherit<&WmGlobalParam::skyObjectFadeMinutes,
                                                   &WmGlobalParam::ownSkyObjectFadeMinutes>,
                                 agl::utl::Inherit<&WmGlobalParam::twilightMinutes, &WmGlobalParam::ownTwilightMinutes>,
                                 agl::utl::Inherit<&WmGlobalParam::blendTypes, &WmGlobalParam::ownBlendTypes>,
                                 agl::utl::Inherit<&WmGlobalParam::settingsBlendTypes,
                                                   &WmGlobalParam::ownSettingsBlendTypes>,
                                 agl::utl::Inherit<&WmGlobalParam::lightningShadowCurve,
                                                   &WmGlobalParam::ownLightningShadowCurve>,
                                 agl::utl::Inherit<&WmGlobalParam::lightningCurve, &WmGlobalParam::ownLightningCurve>,
                                 agl::utl::Inherit<&WmGlobalParam::lightningFlashImTransRemainTime, &WmGlobalParam::ownLightningFlashImTransRemainTime>,
                                 agl::utl::Inherit<&WmGlobalParam::foliageValue, &WmGlobalParam::ownFoliageValue>,
                                 agl::utl::Inherit<&WmGlobalParam::starFadeInBegin, &WmGlobalParam::ownStarFadeInBegin>,
                                 agl::utl::Inherit<&WmGlobalParam::starFadeInHours, &WmGlobalParam::ownStarFadeInHours>,
                                 agl::utl::Inherit<&WmGlobalParam::starFadeOutBegin,
                                                   &WmGlobalParam::ownStarFadeOutBegin>,
                                 agl::utl::Inherit<&WmGlobalParam::starFadeOutHours,
                                                   &WmGlobalParam::ownStarFadeOutHours>>
InheritedValues(const WmGlobalParam*) { return {}; }

struct WmParamResource {
    u8 reserved000[0x150] = {};
    const void* pParam = nullptr;       // +0x150
};
static_assert(NN_OFFSETOF(WmParamResource, pParam) == 0x150);

/// The world manager's parameters ([g_84e8c7a8])
struct WmParamSet {
    /// The name hash of the global parameter
    static constexpr u32 Key_WmGlobalParam = 0x1a17bbc8;

    struct Item {
        u32 key = 0;
        u32 unk4 = 0;
        const WmParamResource* pResource = nullptr;   // +0x8
    };

    u8 reserved00[0x28] = {};
    const WmParamResource* pRoot = nullptr;           // +0x28
    u8 reserved30[0x10] = {};
    s32 itemCount = 0;                                // +0x40
    const Item* const* ppItems = nullptr;             // +0x48: by key

    static const WmParamSet* s_pInstance;

    const WmGlobalParam* FindGlobalParam() const;
    /// The set's, else a default one
    static const WmGlobalParam& GetGlobalParam();
};
static_assert(NN_OFFSETOF(WmParamSet, pRoot) == 0x28);
static_assert(NN_OFFSETOF(WmParamSet, itemCount) == 0x40);
static_assert(NN_OFFSETOF(WmParamSet, ppItems) == 0x48);

/// The global parameter when there is no set (the engine's static object)
const WmGlobalParam& GetStaticWmGlobalParam();
/// The default parameter object of a type (f_802d4280, not ported)
const void* FindDefaultParam(const char* const& typeName);

}  // namespace gsys
