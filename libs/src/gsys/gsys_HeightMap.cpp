#include "gsys/gsys_HeightMap.h"
#include "nn/util/util_MinMax.h"

#include <cstring>

#include "engine/engine_Calls.h"

namespace gsys {

namespace {

/// The layer above the array's
constexpr f32 kUpperLayerBottom = 0.0f;
constexpr f32 kUpperLayerTop = 250.0f;

/// GameBancParam::envEffectType of the stages whose layers' bottoms are another item's first value
constexpr u32 kStageUnk4 = 4;
constexpr u32 kStageUnk7 = 7;

using HeightMapLayers = agl::utl::ParamValueList<nn::util::Float3>;

/// Whether the game's flags take the upper layer
bool IsUpperLayerTaken() {
    return (LookUpNamedFlag(*s_pNamedFlags, StageModeFlagKey) & 1) != 0 ||
           (s_pWaterObject878->flags & WaterObject878::Flag_Unk9) != 0;
}

/// The first layer used below height y, and its index; false: none
bool FindLayer(const HeightMapLayers& layers, f32 y, HeightMapLayer& layer, s32& index) {
    for (index = 0; index < layers.GetCount(); ++index) {
        layer = HeightMapLayer::Of(layers.At(index));
        if (y > layer.above) return true;
    }
    return false;
}

void SetHeightMapWords(nn::util::Float4& param0, nn::util::Float4& param1, const HeightMapParam& param, f32 bottom,
                       f32 top, s32 layer) {
    const nn::util::Float3& min = param.BoundingBoxMin();
    const nn::util::Float3& max = param.BoundingBoxMax();
    param0 = {min.x, min.z, bottom, param.SizePerTexel()};
    param1 = {1.0f / (max.x - min.x), 1.0f / (max.z - min.z), top - bottom, static_cast<f32>(layer * 4)};
}

}  // namespace

s32 CalcHeightMapWords(f32 y, nn::util::Float4& param0, nn::util::Float4& param1, const HeightMapParam& param, u32 layer) {
    bool upper;
    if (layer & HeightMapLayer_Given) {
        upper = (layer & 1) != 0;
    } else {
        upper = IsUpperLayerTaken();
    }
    if (param.FtxbName()[0] == '\0') {
        param0 = {0.0f, 0.0f, 0.0f, 0.0f};
        param1 = {0.0f, 0.0f, 0.0f, 0.0f};
        return -1;
    }

    f32 bottom = param.BoundingBoxMin().y;
    f32 top = param.BoundingBoxMax().y;
    s32 index = 0;
    const s32 layerCount = param.MultiLayeredMapHeight().GetCount();
    if (upper) {
        index = layerCount == 0 ? 1 : param.MultiLayeredMapHeight().GetCount();
        bottom = kUpperLayerBottom;
        top = kUpperLayerTop;
    } else if (layerCount != 0) {
        if (HeightMapLayer layer; FindLayer(param.MultiLayeredMapHeight(), y, layer, index)) {
            bottom = layer.bottom;
            top = layer.top;
        } else {
            index = 0;
        }
    }

    GameBancParamResource* pResource = AcquireStageResource(*gsys::s_pStageOwner);
    if (pResource != nullptr && pResource->pParam != nullptr) {
        const u32 stage = pResource->pParam->EnvEffectType();
        if (stage == kStageUnk7 && index < 2) {
            bottom = HeightMapLayer::Of(param.MultiLayeredMapHeight().At(2)).bottom;
        } else if (stage == kStageUnk4 && index <= 2) {
            bottom = HeightMapLayer::Of(param.MultiLayeredMapHeight().At(index + 1)).bottom;
        }
    }
    SetHeightMapWords(param0, param1, param, bottom, top, index);
    if (pResource != nullptr) ReleaseStageResource(pResource, gsys::s_pReleaseQueue);
    return index;
}

s32 CalcHeightMapWords(f32 y, nn::util::Float4& param0, nn::util::Float4& param1, const HeightMapParam& param) {
    if (param.FtxbName()[0] == '\0') {
        param0 = {0.0f, 0.0f, 0.0f, 0.0f};
        param1 = {0.0f, 0.0f, 0.0f, 0.0f};
        return -1;
    }
    f32 bottom = param.BoundingBoxMin().y;
    f32 top = param.BoundingBoxMax().y;
    s32 index = 0;
    if (param.MultiLayeredMapHeight().GetCount() != 0) {
        if (HeightMapLayer layer; FindLayer(param.MultiLayeredMapHeight(), y, layer, index)) {
            bottom = layer.bottom;
            top = layer.top;
        } else {
            index = 0;
        }
    }
    SetHeightMapWords(param0, param1, param, bottom, top, index);
    return index;
}

s32 CalcHeightMapLayerWords(f32 y, nn::util::Float4& param0, nn::util::Float4& param1, const HeightMapParam& param) {
    const bool upper = IsUpperLayerTaken();
    if (param.FtxbName()[0] == '\0') {
        param0 = {0.0f, 0.0f, 0.0f, 0.0f};
        param1 = {0.0f, 0.0f, 0.0f, 0.0f};
        return -1;
    }
    f32 bottom = param.BoundingBoxMin().y;
    f32 top = param.BoundingBoxMax().y;
    s32 index = 0;
    const s32 layerCount = param.MultiLayeredMapHeight().GetCount();
    if (layerCount != 0) {
        HeightMapLayer layer;
        if (upper) {
            index = layerCount - 1;
        } else if (FindLayer(param.MultiLayeredMapHeight(), y, layer, index)) {
            index = nn::util::Max(index, 1) - 1;
        } else {
            index = 0;
        }
        layer = HeightMapLayer::Of(param.MultiLayeredMapHeight().At(index));
        bottom = layer.bottom;
        top = layer.top;
    }
    SetHeightMapWords(param0, param1, param, bottom, top, index);
    return index;
}

f32 CalcStageScale(const GameBancParam& stage, f32 scale) {
    const char* pName = stage.EnvSetName();
    const auto isStage = [pName](const char* pStageName) { return std::strcmp(pName, pStageName) == 0; };
    if (isStage("HyruleField_Adult") || isStage("HyruleField_Child")) return 1.0f;
    if (isStage("KakarikoVillage") || isStage("Dungeon")) return 2.0f;
    return scale;
}

}  // namespace gsys
