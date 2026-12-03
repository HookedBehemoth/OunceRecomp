#include "gsys/gsys_HeightMap.h"

#include <algorithm>
#include <cstring>

#include "engine/engine_Calls.h"

namespace gsys {

const agl::utl::ParameterTypeId HeightMapParamTypeId{&HeightMapParamTypeId};

namespace {

/// The layer above the array's
constexpr f32 kUpperLayerBottom = 0.0f;
constexpr f32 kUpperLayerTop = 250.0f;

/// GameBancParam::unk2c4 of the stages whose layers' bottoms are another item's first value
constexpr u32 kStageUnk4 = 4;
constexpr u32 kStageUnk7 = 7;

const HeightMapLayer* GetOwnLayers(const ParamArray& layers) {
    return static_cast<const HeightMapLayer*>(layers.pItems);
}

/// Whether the game's flags take the upper layer
bool IsUpperLayerTaken(const HeightMapGlobals& globals) {
    return (LookUpNamedFlag(*globals.pFlagTable, StageModeFlagKey) & 1) != 0 ||
           (globals.pObject878->flags & WaterObject878::Flag_Unk9) != 0;
}

/// The first layer used below height y, counted from the furthest parent's; null: none
const HeightMapLayer* FindLayer(const ParamArray& layers, f32 y, s32& index) {
    if (layers.pParent != nullptr) {
        if (const HeightMapLayer* pLayer = FindLayer(*layers.pParent, y, index)) return pLayer;
    }
    const HeightMapLayer* pOwn = GetOwnLayers(layers);
    for (s32 i = 0; i < layers.count; ++i, ++index) {
        if (y > pOwn[i].above) return &pOwn[i];
    }
    return nullptr;
}

void SetHeightMapWords(nn::util::Float4& param0, nn::util::Float4& param1, const HeightMapParam& param, f32 bottom,
                       f32 top, s32 layer) {
    const nn::util::Float3& min = param.GetMin();
    const nn::util::Float3& max = param.GetMax();
    param0 = {min.x, min.z, bottom, param.GetUnk80()};
    param1 = {1.0f / (max.x - min.x), 1.0f / (max.z - min.z), top - bottom, static_cast<f32>(layer * 4)};
}

/// The array's own item (a game's object: its items are the height map's layers)
const void* GetOwnItem(const ParamArray& array, s32 index) {
    if (!engine::IsEngineObject(&array)) return array.GetItem(index);
    return GetOwnLayers(array) + (index >= 0 && index < array.count ? index : 0);
}

}  // namespace

s32 ParamArray::GetTotalCount() const {
    const s32 own = engine::IsEngineObject(this) ? count : GetCount();
    return pParent != nullptr ? pParent->GetTotalCount() + own : own;
}

const void* ParamArray::FindItem(s32 index) const {
    if (pParent == nullptr) return GetOwnItem(*this, index);
    const s32 parentCount = pParent->GetTotalCount();
    return index < parentCount ? pParent->FindItem(index) : GetOwnItem(*this, index - parentCount);
}

const char* HeightMapParam::GetName() const {
    return agl::utl::GetInheritedValue(this, &HeightMapParam::pName, &HeightMapParam::ownName, HeightMapParamTypeId);
}

const ParamArray& HeightMapParam::GetLayers() const {
    return agl::utl::GetInheritedValue(this, &HeightMapParam::layers, &HeightMapParam::ownLayers, HeightMapParamTypeId);
}

const nn::util::Float3& HeightMapParam::GetMin() const {
    return agl::utl::GetInheritedValue(this, &HeightMapParam::min, &HeightMapParam::ownMin, HeightMapParamTypeId);
}

const nn::util::Float3& HeightMapParam::GetMax() const {
    return agl::utl::GetInheritedValue(this, &HeightMapParam::max, &HeightMapParam::ownMax, HeightMapParamTypeId);
}

const f32& HeightMapParam::GetUnk80() const {
    return agl::utl::GetInheritedValue(this, &HeightMapParam::unk80, &HeightMapParam::ownUnk80, HeightMapParamTypeId);
}

s32 CalcHeightMapWords(f32 y, nn::util::Float4& param0, nn::util::Float4& param1, const HeightMapParam& param,
                       u32 layer, const HeightMapGlobals& globals) {
    bool upper;
    if (layer & HeightMapLayer_Given) {
        upper = (layer & 1) != 0;
    } else {
        upper = IsUpperLayerTaken(globals);
    }
    if (param.GetName()[0] == '\0') {
        param0 = {0.0f, 0.0f, 0.0f, 0.0f};
        param1 = {0.0f, 0.0f, 0.0f, 0.0f};
        return -1;
    }

    f32 bottom = param.GetMin().y;
    f32 top = param.GetMax().y;
    s32 index = 0;
    const s32 layerCount = param.GetLayers().GetTotalCount();
    if (upper) {
        index = layerCount == 0 ? 1 : param.GetLayers().GetTotalCount();
        bottom = kUpperLayerBottom;
        top = kUpperLayerTop;
    } else if (layerCount != 0) {
        if (const HeightMapLayer* pLayer = FindLayer(param.GetLayers(), y, index)) {
            bottom = pLayer->bottom;
            top = pLayer->top;
        } else {
            index = 0;
        }
    }

    GameBancParamResource* pResource = AcquireStageResource(*globals.pStageOwner);
    if (pResource != nullptr && pResource->pParam != nullptr) {
        const u32 stage = agl::utl::GetInheritedValue(pResource->pParam, &GameBancParam::unk2c4,
                                                      &GameBancParam::ownUnk2c4, GameBancParamTypeId);
        if (stage == kStageUnk7 && index < 2) {
            bottom = static_cast<const HeightMapLayer*>(param.GetLayers().FindItem(2))->bottom;
        } else if (stage == kStageUnk4 && index <= 2) {
            bottom = static_cast<const HeightMapLayer*>(param.GetLayers().FindItem(index + 1))->bottom;
        }
    }
    SetHeightMapWords(param0, param1, param, bottom, top, index);
    if (pResource != nullptr) ReleaseStageResource(pResource, globals.pReleaseQueue);
    return index;
}

s32 CalcHeightMapWords(f32 y, nn::util::Float4& param0, nn::util::Float4& param1, const HeightMapParam& param) {
    if (param.GetName()[0] == '\0') {
        param0 = {0.0f, 0.0f, 0.0f, 0.0f};
        param1 = {0.0f, 0.0f, 0.0f, 0.0f};
        return -1;
    }
    f32 bottom = param.GetMin().y;
    f32 top = param.GetMax().y;
    s32 index = 0;
    if (param.GetLayers().GetTotalCount() != 0) {
        if (const HeightMapLayer* pLayer = FindLayer(param.GetLayers(), y, index)) {
            bottom = pLayer->bottom;
            top = pLayer->top;
        } else {
            index = 0;
        }
    }
    SetHeightMapWords(param0, param1, param, bottom, top, index);
    return index;
}

s32 CalcHeightMapLayerWords(f32 y, nn::util::Float4& param0, nn::util::Float4& param1, const HeightMapParam& param,
                            const HeightMapGlobals& globals) {
    const bool upper = IsUpperLayerTaken(globals);
    if (param.GetName()[0] == '\0') {
        param0 = {0.0f, 0.0f, 0.0f, 0.0f};
        param1 = {0.0f, 0.0f, 0.0f, 0.0f};
        return -1;
    }
    f32 bottom = param.GetMin().y;
    f32 top = param.GetMax().y;
    s32 index = 0;
    const s32 layerCount = param.GetLayers().GetTotalCount();
    if (layerCount != 0) {
        if (upper) {
            index = layerCount - 1;
        } else if (FindLayer(param.GetLayers(), y, index) != nullptr) {
            index = std::max(index, 1) - 1;
        } else {
            index = 0;
        }
        const auto* pLayer = static_cast<const HeightMapLayer*>(param.GetLayers().FindItem(index));
        bottom = pLayer->bottom;
        top = pLayer->top;
    }
    SetHeightMapWords(param0, param1, param, bottom, top, index);
    return index;
}

f32 CalcStageScale(const GameBancParam& stage, f32 scale) {
    const char* pName = agl::utl::GetInheritedValue(&stage, &GameBancParam::pStageName, &GameBancParam::ownStageName,
                                                    GameBancParamTypeId);
    const auto isStage = [pName](const char* pStageName) { return std::strcmp(pName, pStageName) == 0; };
    if (isStage("HyruleField_Adult") || isStage("HyruleField_Child")) return 1.0f;
    if (isStage("KakarikoVillage") || isStage("Dungeon")) return 2.0f;
    return scale;
}

}  // namespace gsys
