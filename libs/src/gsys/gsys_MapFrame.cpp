#include "gsys/gsys_MapFrame.h"

#include <algorithm>
#include <cstring>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_HeightMap.h"
#include "gsys/gsys_SceneDispatch.h"
#include "gsys/gsys_Water.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace gsys {

namespace {

/// The programs' variations
constexpr u32 kVariation_AdultField = 0;
constexpr u32 kVariation_Stage7 = 1;
constexpr u32 kVariation_Stage4 = 2;
constexpr u32 kVariation_Village = 3;

/// The game's flags
constexpr u32 kFlag_AdultField = 0x81f4'c6b5;   // (hashes of names; the separator keeps lint from reading one as an engine address)
constexpr u32 kFlag_Village = 0x16f7'f759;

constexpr f32 kHeight = 100.0f;   // for the choice of the layer

template <typename T>
T* GetObject(void* pVariable) {
    return *static_cast<T**>(pVariable);
}

HeightMapGlobals GetHeightMapGlobals() {
    const engine::Addresses& addresses = engine::GetAddresses();
    HeightMapGlobals globals;
    globals.pFlagTable = GetObject<const NamedFlagTable>(addresses.pNamedFlags);
    globals.pObject878 = GetObject<const WaterObject878>(addresses.pHeightMapFlags);
    globals.pStageOwner = GetObject<const StageParamOwner>(addresses.pStageOwner);
    globals.pReleaseQueue = GetObject<ResourceReleaseQueue>(addresses.pReleaseQueue);
    return globals;
}

u8 GetFlag(u32 key) { return static_cast<u8>(LookUpNamedFlag(*GetHeightMapGlobals().pFlagTable, key)); }

const HeightMapParam& GetHeightMapParam(const GameBancParam& stage) { return *static_cast<const HeightMapParam*>(stage.GetHeightMapParam()); }

/// The words of the stage's lowest layers, with the first layer's number in the array given
void CalcWords(MapFrame::Values::Layer& layer, const GameBancParam& stage) {
    CalcHeightMapWords(kHeight, layer.param0, layer.param1, GetHeightMapParam(stage), HeightMapLayer_Given, GetHeightMapGlobals());
}

}  // namespace

void MapFrame::CopyFromScene(agl::DrawHolder& holder) {
    constexpr u8 kFormat = 5;
    constexpr u8 kShapeFlags = agl::DynamicTextureShape::Flag_Unk5;
    const auto& player = *GetObject<const EnvPlayer>(engine::GetAddresses().pWorld);
    auto& slot = const_cast<SlotSource&>(*player.pScene->pSlotSource);
    auto& shown = reinterpret_cast<agl::TextureSamplerData&>(slot.texture);

    texture.format = kFormat;
    texture.SetUpShape(agl::DynamicTextureShape::Type_2dArray, shown.GetWidth(), shown.GetHeight(), std::max<u32>(shown.shape.depth, 1), 1,
                       kShapeFlags, 0);
    texture.memory.offset = memory.GetMemoryPoolOffset();
    texture.memory.pPool = memory.GetMemoryPool();
    texture.memory.pBlock = &memory;
    texture.memory.poolSerial = texture.memory.pPool != nullptr ? texture.memory.pPool->GetSerial() : 0;
    texture.Reregister(nullptr, false);

    CopyTexture(holder, reinterpret_cast<const agl::DynamicTexture&>(shown), reinterpret_cast<const agl::DynamicTexture&>(texture));
    shown.Show(texture);
    slot.flags |= SlotSource::Flag_OwnTexture;
}

void MapFrame::Fill(agl::DrawHolder& holder, u32 variation, const Values& values) {
    constexpr u32 kGroupShift = 3;   // a group is 8 by 8 texels
    const agl::ShaderProgram& program = *pPrograms->pVariations->GetVariation(variation);
    const agl::UniformBlock& valuesBlock = agl::GetUniformRing().Allocate(&values, sizeof values);
    agl::record::BindProgram(holder, program);
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, valuesBlock, program.GetUniformBlockLocation(0), 0);
    agl::record::Image image(texture);
    agl::record::BindImage(holder, program, image.Get());
    nn::gfx::CommandBuffer(holder.pCommands).Dispatch(texture.shape.width >> kGroupShift, texture.GetHeight() >> kGroupShift, 1);
    agl::record::Barrier(holder, reinterpret_cast<const agl::record::BarrierTarget&>(texture), {nn::gfx::BarrierBit_OrderPrimitives});
}

bool MapFrame::FillLayers(agl::DrawHolder& holder, const HeightMapParam& param, s32 layerCount, u32 variation) {
    const ParamArray& layers = param.GetLayers();
    if (layers.count < layerCount) return false;
    // (the shader's first layer is the array's last one)
    Values values;
    for (s32 i = 0; i < layerCount; ++i) {
        const auto& layer = *static_cast<const HeightMapLayer*>(layers.FindItem(i));
        Values::Layer& words = values.layers[variation == kVariation_Stage7 ? layerCount - 1 - i : i];
        words.param0.z = layer.bottom;
        words.param1.z = layer.top - layer.bottom;
    }
    Fill(holder, variation, values);
    return true;
}

void MapFrame::UpdateAdultField(agl::DrawHolder& holder, const GameBancParam& stage, bool isFresh) {
    const bool wasChanged = !isFresh && (isAdultFieldChanged & 1) != 0;
    if (isFresh) CopyFromScene(holder);
    isAdultFieldChanged = GetFlag(kFlag_AdultField);
    if (wasChanged || (isAdultFieldChanged & 1) == 0) return;
    Values values;
    CalcWords(values.layers[0], stage);
    Fill(holder, kVariation_AdultField, values);
}

void MapFrame::UpdateVillage(agl::DrawHolder& holder, const GameBancParam& stage, bool isFresh) {
    const u8 wasChanged = isFresh ? 0 : isVillageChanged;
    if (isFresh) CopyFromScene(holder);
    isVillageChanged = GetFlag(kFlag_Village);
    if (wasChanged == isVillageChanged) return;
    Values values;
    CalcWords(values.layers[0], stage);
    values.direction = isVillageChanged == 0 ? 1.0f : -1.0f;
    Fill(holder, kVariation_Village, values);
}

void MapFrame::Update(agl::DrawHolder& holder) {
    constexpr u32 kStage4 = 4;
    constexpr u32 kStage7 = 7;
    constexpr s32 kStage4Layers = 4;
    constexpr s32 kStage7Layers = 3;
    const bool isFresh = isNew != 0;
    isNew = 0;
    const HeightMapGlobals globals = GetHeightMapGlobals();
    GameBancParamResource* pResource = AcquireStageResource(*globals.pStageOwner);
    if (pResource == nullptr) return;
    if (const GameBancParam* pStage = pResource->pParam) {
        const char* pName = agl::utl::GetInheritedValue(pStage, &GameBancParam::pStageName, &GameBancParam::ownStageName, GameBancParamTypeId);
        const u32 stage = agl::utl::GetInheritedValue(pStage, &GameBancParam::unk2c4, &GameBancParam::ownUnk2c4, GameBancParamTypeId);
        if (std::strcmp(pName, "HyruleField_Adult") == 0) UpdateAdultField(holder, *pStage, isFresh);
        bool isDone = false;
        if (isFresh && (stage == kStage7 || stage == kStage4)) {
            const bool isStage7 = stage == kStage7;
            CopyFromScene(holder);
            isDone = !FillLayers(holder, GetHeightMapParam(*pStage), isStage7 ? kStage7Layers : kStage4Layers,
                                 isStage7 ? kVariation_Stage7 : kVariation_Stage4);
        }
        if (!isDone && std::strcmp(pName, "KakarikoVillage") == 0) UpdateVillage(holder, *pStage, isFresh);
    }
    ReleaseStageResource(pResource, globals.pReleaseQueue);
}

}  // namespace gsys
