#include "gsys/gsys_ModelOptions.h"

#include <cstring>
#include <new>
#include <string>

#include "gsys/gsys_ModelItems.h"
#include "gsys/gsys_ModelShaderSet.h"
#include "sead/sead_StringUtil.h"

namespace gsys {

namespace {

constexpr MaterialOptionName Option(const char* pName) { return {pName, static_cast<u32>(std::char_traits<char>::length(pName))}; }

constexpr MaterialOptionName IndirectAfterOpaOption = Option("o_indirect_after_opa");
constexpr MaterialOptionName SoftEdgeBlendOption = Option("o_enable_softedge_blend_official");
constexpr MaterialOptionName MaterialAttributeOption = Option("o_material_attribute");
constexpr MaterialOptionName DeformOption = Option("o_enable_vertex_deformation");
constexpr MaterialOptionName DeformTypeOption = Option("o_vertex_deformation_type");
constexpr MaterialOptionName DeformShadowOnlyOption = Option("o_enable_vertex_deformation_dir_offset_shadow_only");
constexpr MaterialOptionName BakeTextureOption = Option("o_enable_bake_texture");
constexpr MaterialOptionName SpecialBehaveOption = Option("o_special_material_behave");
constexpr MaterialOptionName WaterTypeOption = Option("o_water_type");

constexpr char ModelShading[] = "Model";
constexpr char TerrainShading[] = "TerrainGround";

/// MaterialResource::flags160 bits
constexpr u8 ResourceCast0 = 1u << 0;
constexpr u8 ResourceCast1 = 1u << 1;
constexpr u8 ResourceCastsCube = 0x0cu;
constexpr u8 ResourcePassFlag6 = 0x2au;

/// The view parameters' slots
constexpr s32 ViewParamDeform0 = 3;
constexpr s32 ViewParamDeform1 = 4;
constexpr s32 ViewParamEnv = 6;

constexpr f32 NoDeviation = -1.0f;
constexpr f32 FloatMax = 3.40282346638528859812e+38f;

bool IsEqual(const char* a, const char* b) { return a && std::strcmp(a, b) == 0; }

/// One material of the unit in the options step
class MaterialSetup {
public:
    MaterialSetup(PassUnit& unit, s32 index)
        : m_Set(*unit.pMaterialSet), m_Entry(m_Set.pMaterials[index]), m_Resource(unit.GetMaterialResource(index)), m_Index(index) {}

    const MaterialResource& GetResource() const { return m_Resource; }
    bool IsOn(const MaterialOptionName& option) const { return GetMaterialOptionBool(&m_Resource, option) & 1u; }
    bool Is(const MaterialOptionName& option, const char* pValue) const {
        return IsEqual(GetMaterialOptionString(&m_Resource, option), pValue);
    }
    bool IsShading(const char* pName) const { return IsEqual(m_Resource.pShadingName, pName); }
    bool IsRenderInfo(const char* pName, const char* pValue) const {
        const nn::util::ResString* pInfo = m_Resource.pRenderInfos->Find(pName);
        return pInfo && IsEqual(pInfo->text, pValue);
    }
    /// (a render info is on when its value starts with 1)
    bool IsRenderInfoOn(const char* pName) const {
        const nn::util::ResString* pInfo = m_Resource.pRenderInfos->Find(pName);
        return pInfo && pInfo->text[0] == '1';
    }

    bool HasState(u32 state) const { return m_Entry.state & state; }
    void SetState(u32 state, bool on) { Set(m_Entry.state, state, on); }
    void SetFlag(u32 flag, bool on) { Set(m_Entry.flags, flag, on); }
    void SetPassFlag(u16 flag) {
        if (m_Entry.passFlags & flag) return;
        m_Entry.passFlags |= flag;
        MarkRebuild();
    }
    void ClearVariantFlag(u32 flag) { SetModelVariantFlag(m_Set, m_Index, flag, 0, AllViews); }

private:
    void Set(u32& word, u32 bit, bool on) {
        if (on == ((word & bit) != 0)) return;
        word = on ? (word | bit) : (word & ~bit);
        MarkRebuild();
    }
    void MarkRebuild() {
        m_Set.flags |= MaterialSetRebuildFlag;
        m_Entry.flags |= MaterialFlag::Rebuild;
    }

    PassMaterialSet& m_Set;
    MaterialSetEntry& m_Entry;
    const MaterialResource& m_Resource;
    s32 m_Index;
};

/// Inner and water volume materials are drawn by passes of their own, not by the main ones
void SetupInnerMaterial(MaterialSetup& material, ModelInfo& info) {
    const bool inner = material.IsOn(InnerMaterialOption);
    const bool volume = material.IsOn(WaterVolumeOption);
    const bool surface = material.IsOn(WaterVolumeSurfaceOption);
    const bool probe = material.IsOn(InnerMaterialProbeOption);
    if (!inner && !volume && !surface && !probe) return;
    material.ClearVariantFlag(ViewEntryFlag::TranslucentBit);
    material.ClearVariantFlag(ViewEntryFlag::ParamCast);
    material.SetState(MaterialState::CubeMap, false);
    material.SetState(MaterialState::Cast0, false);
    material.SetState(MaterialState::Cast1, false);
    material.SetFlag(MaterialFlag::InnerMaterial, inner);
    material.SetFlag(MaterialFlag::WaterVolume, volume);
    material.SetFlag(MaterialFlag::WaterVolumeSurface, surface);
    material.SetFlag(MaterialFlag::InnerMaterialProbe, probe);
    if (volume) info.flags |= ModelInfoFlag::WaterVolume;
    if (volume || surface) material.SetPassFlag(MaterialPassFlag::WaterVolume);
}

void SetupVertexDeformation(const MaterialSetup& material, ModelInfoRecord& record, ModelMaterialOptions& out) {
    if (!material.IsOn(DeformOption)) return;
    if (material.Is(DeformTypeOption, "0")) out.deformType0 = true;
    if (material.Is(DeformTypeOption, "1")) out.deformType1 = true;
    if (material.Is(DeformTypeOption, "3") && material.IsOn(DeformShadowOnlyOption)) {
        record.flags |= ModelInfoRecord::DeformShadowOnly;
    }
}

void SetupIndirect(MaterialSetup& material) {
    material.SetFlag(MaterialFlag::IndirectWaterCopyFull, material.IsRenderInfoOn("r_indirect_water_copy_full"));
    material.SetFlag(MaterialFlag::IndirectXluCopyFull, material.IsRenderInfoOn("r_indirect_xlu_copy_full"));
    if (!material.IsOn(IndirectAfterOpaOption)) return;
    material.ClearVariantFlag(ViewEntryFlag::TranslucentBit);
    material.SetFlag(MaterialFlag::IndirectAfterOpa, true);
}

void SetupSpecialBehave(MaterialSetup& material, ModelInfoRecord& record, ModelInfo& info) {
    if (material.Is(SpecialBehaveOption, "2") && material.Is(WaterTypeOption, "1") &&
        !material.IsRenderInfoOn("r_polygon_offset_force")) {
        record.flags |= ModelInfoRecord::WaterBehave;
        info.flags |= ModelInfoFlag::WaterBehave;
    }
    if (material.Is(SpecialBehaveOption, "4")) {
        material.SetFlag(material.IsOn(SoftEdgeBlendOption) ? MaterialFlag::SpecialBehave4SoftEdge : MaterialFlag::SpecialBehave4,
                         true);
    }
    if (material.Is(SpecialBehaveOption, "5")) {
        record.flags |= ModelInfoRecord::SpecialBehave5;
        if (!material.HasState(1u << 20)) material.SetFlag(MaterialFlag::SpecialBehave5, true);
    }
    if (material.Is(SpecialBehaveOption, "7")) {
        record.flags |= ModelInfoRecord::SpecialBehave7;
        info.flags |= ModelInfoFlag::SpecialBehave7;
    }
}

/// The materials that cast ambient occlusion or the static shadow may be occluders
void SetupOccluderMaterial(MaterialSetup& material, const ModelSetupEnv& env, const ModelInfo& info, ModelInfoRecord& record) {
    const MaterialResource& resource = material.GetResource();
    const bool bakeCaster = (info.flags & ModelInfoFlag::BakeCaster) && material.IsRenderInfo("r_nbake_cast_ao", "true");
    const bool forced = info.flags & (ModelInfoFlag::ForceDepthShadow | ModelInfoFlag::FarActor);
    if (bakeCaster || forced || material.HasState(MaterialState::Cast1)) {
        record.flags |= ModelInfoRecord::OccluderAllowed;
        if (env.flagsE30 & ModelSetupEnv::OccludersCastStatic) {
            material.ClearVariantFlag(ViewEntryFlag::ParamCast);
            material.ClearVariantFlag(ViewEntryFlag::FarCast);
            if (resource.flags160 & ResourceCastsCube) material.SetPassFlag(MaterialPassFlag::Occluder);
            if (resource.flags160 & ResourceCast0) {
                material.SetState(MaterialState::Cast0, true);
                material.SetPassFlag(MaterialPassFlag::Occluder);
            }
            if (resource.flags160 & ResourceCast1) {
                material.SetState(MaterialState::Cast1, true);
                material.SetPassFlag(MaterialPassFlag::Occluder);
            }
        }
    }
    if ((info.flags & ModelInfoFlag::FarActor) || resource.orderKind == MaterialResource::kFar) {
        record.flags |= ModelInfoRecord::OccluderAllowed;
    }
    if (resource.flags160 & ResourcePassFlag6) material.SetPassFlag(MaterialPassFlag::Unk6);
}

void SetMaterialParamsOn(PassUnit& unit, const char* pName) {
    const s32 count = unit.GetMaterialCount();
    for (s32 m = 0; m < count; ++m) {
        const s32 param = unit.FindMaterialParam(m, pName);
        if (param != NoMaterialParam) unit.SetMaterialParamBool(m, param, true);
    }
}

/// A material with the "Model" shading
void SetupModelMaterial(MaterialSetup& material, const ModelSetupEnv& env, PassUnit& pass, SetupUnit& setup,
                        ModelInfo& info, ModelInfoRecord& record, bool far, ModelMaterialOptions& out) {
    record.flags = MaterialShadowOption::ModelShading;
    if (material.IsOn(FarMaterialOption)) record.flags |= MaterialShadowOption::FarMaterial;

    const bool farAttribute = far && !material.Is(MaterialAttributeOption, "0");
    if (!farAttribute && !material.IsRenderInfoOn("r_cube_map_force")) material.SetState(MaterialState::CubeMap, false);

    SetupVertexDeformation(material, record, out);
    SetupInnerMaterial(material, info);
    SetupIndirect(material);
    SetupSpecialBehave(material, record, info);
    SetupOccluderMaterial(material, env, info, record);
    if (record.flags & ModelInfoRecord::OccluderAllowed) out.occluderAllowed = true;

    SetModelViewParam(setup, ViewParamEnv, env.pProbePoints->GetViewParam(), 0);
    if (info.flags & ModelInfoFlag::ForceIndoor) {
        SetMaterialParamsOn(pass, "p_force_indoor");
    } else if (info.flags & ModelInfoFlag::ForceOutdoor) {
        SetMaterialParamsOn(pass, "p_force_outdoor");
    }
}

f32 GetLongestSide(const f32 box[6]) {
    const f32 x = box[3] - box[0], y = box[4] - box[1], z = box[5] - box[2];
    const f32 xz = x > z ? x : z;
    return xz > y ? xz : y;
}

/// The models whose walls would hide too much as occluders, and the walls
constexpr const char* GerudoWalls[] = {
    "Wall__Mt_CmnTex_Map_GerudoFortressRoom_Interior_BrickRockWall_A_01",
    "Wall__Mt_CmnTex_Map_GerudoFortressRoom_Interior_BrickPlasterWall_A_01",
};
constexpr const char* ShadowTempleWalls[] = {
    "block_100__Mt_Rock_ShadowTemple_Wall_A_Blend_Moss",
    "block_11__Mt_Rock_ShadowTemple_Wall_A",
    "polySurface747__Mt_Wood_ShadowTemple_Trim_A_Moss",
};

template <s32 N>
void RemoveOccluders(SetupUnit& unit, const char* const (&shapes)[N]) {
    const s32 count = unit.GetShapeItemCount();
    for (s32 k = 0; k < count; ++k) {
        for (const char* pShape : shapes) {
            if (IsEqual(unit.pShapeEntries[k].GetResource()->pUserPtr->pName, pShape)) unit.ppItems[k]->pathFlags &= ~ItemPathFlag::Occluder;
        }
    }
}

}  // namespace

const nn::util::ResString* MaterialRenderInfos::Find(const char* pName) const {
    const nn::util::ResDic* pDic = pShadingData && pShadingData->pInfo ? pShadingData->pInfo->pRenderInfoDic : nullptr;
    if (pDic == nullptr) return nullptr;
    const s32 index = pDic->FindIndex(pName, static_cast<u32>(std::strlen(pName)));
    if (index == nn::util::ResDic::Npos || pValueCounts[index] == 0) return nullptr;
    return *reinterpret_cast<const nn::util::ResString* const*>(pValues + pValueOffsets[index]);
}

ModelInfo* CreateModelInfo(const PassUnit& unit, ModelUnitParams& params, sead::Heap* pAllocator) {
    ModelInfo* pInfo = new (AllocSetupMemory(pAllocator, sizeof(ModelInfo), alignof(ModelInfo))) ModelInfo;
    const s32 count = unit.GetMaterialCount();
    if (count >= 1) {
        if (void* pMemory = AllocSetupMemory(pAllocator, sizeof(ModelInfoRecord) * static_cast<u64>(count), 8)) {
            pInfo->pRecords = static_cast<ModelInfoRecord*>(pMemory);
            for (s32 m = 0; m < count; ++m) new (&pInfo->pRecords[m]) ModelInfoRecord;
            pInfo->recordCount = static_cast<u32>(count);
        }
    }
    params.pInfo = pInfo;
    return pInfo;
}

bool SetupModelFar(const ModelManager& manager, const PassUnit& unit, ModelInfo& info, f32 box[6]) {
    for (s32 i = 0; i < 3; ++i) box[i] = FloatMax, box[3 + i] = -FloatMax;
    f32 extent = 0.0f;
    if (unit.visibleCount != 0) {
        unit.GetBounds(box);
        extent = GetLongestSide(box);
    }
    for (f32& deviation : info.maxDeviation) deviation = NoDeviation;

    const bool far = !(unit.queryFlags & SetupQueryFlag::Unk3) || !(extent < manager.farExtent) ||
                     (info.flags & ModelInfoFlag::AllCascades);
    if (far) {
        info.flags |= ModelInfoFlag::Far;
    } else {
        info.flags &= ~ModelInfoFlag::Far;
    }
    return far;
}

ModelMaterialOptions SetupModelMaterialOptions(const ModelManager& manager, const ModelSetupEnv& env, PassUnit& pass,
                                               SetupUnit& setup, ModelInfo& info, bool far) {
    ModelMaterialOptions out;
    info.flags &= ~(ModelInfoFlag::WaterBehave | ModelInfoFlag::WaterVolume | ModelInfoFlag::SpecialBehave7);
    const s32 count = pass.GetMaterialCount();
    for (s32 m = 0; m < count; ++m) {
        ModelInfoRecord& record = info.pRecords[static_cast<u32>(m) < info.recordCount ? m : 0];
        record.flags = 0;
        MaterialSetup material(pass, m);
        if (material.IsShading(ModelShading)) {
            SetupModelMaterial(material, env, pass, setup, info, record, far, out);
            material.SetState(MaterialState::SoftEdgeBlend, material.IsOn(SoftEdgeBlendOption));
        } else if (material.IsShading(TerrainShading)) {
            material.SetState(MaterialState::SoftEdgeBlend, material.IsOn(SoftEdgeBlendOption));
        }
        const bool bake = manager.bakeDevelop == 1 && material.IsOn(BakeTextureOption);
        const s32 param = pass.FindMaterialParam(m, "p_bake_develop");
        if (param != NoMaterialParam) pass.SetMaterialParamFloat(m, param, bake ? 1.0f : 0.0f);
    }
    if (info.flags & ModelInfoFlag::WaterVolume) info.flags &= ~ModelInfoFlag::WaterBehave;
    return out;
}

void SetupModelExceptions(SetupUnit& unit) {
    if (IsEqual(unit.pFileName, "Land_TempleOfTime_Inside_A_01")) {
        const s32 count = unit.GetShapeItemCount();
        for (s32 k = 0; k < count; ++k) unit.ppItems[k]->pathFlags &= ~ItemPathFlag::Occluder;
    } else if (IsEqual(unit.pFileName, "Land_Gerudo_FortressRoom_A_01")) {
        RemoveOccluders(unit, GerudoWalls);
    } else if (IsEqual(unit.pFileName, "Land_ShadowTemple_Room_A_14")) {
        RemoveOccluders(unit, ShadowTempleWalls);
    } else if (IsEqual(unit.pFileName, "Obj_Gerudo_SwitchShutter_A_05")) {
        unit.queryFlags = static_cast<u16>(unit.queryFlags & ~SetupQueryFlag::Unk4);
    }
}

void SetupModelInstance(const ModelManager& manager, const ModelSetupEnv& env, ModelSetupUnit unit) {
    if (!BeginModelInstanceSetup(unit.pass)) return;
    ModelInfo& info = *unit.setup.pParams->pInfo;

    f32 box[6];
    const bool far = SetupModelFar(manager, unit.pass, info, box);
    SetupModelUserData(unit.setup, info);
    const ModelMaterialOptions options = SetupModelMaterialOptions(manager, env, unit.pass, unit.setup, info, far);
    SetupMaterialState24(unit.pass, info.flags);
    SetupModelOccluderFlags(manager.occluderTriangles, unit.setup, unit.setup, info, options.occluderAllowed);

    if (options.deformType0) SetModelViewParam(unit.setup, ViewParamDeform0, reinterpret_cast<u64>(manager.deform0), 0);
    if (options.deformType1) SetModelViewParam(unit.setup, ViewParamDeform1, reinterpret_cast<u64>(manager.deform1), 0);
    SetupModelExceptions(unit.setup);
    SetupModelCascadeMasks(unit.pass, unit.model, env.flagsE20 & ModelSetupEnv::CascadeMasks, *env.pShadowQuality, box);
    WriteModelLodTables(manager, unit.setup);
    FinishModelInstanceSetup(reinterpret_cast<const u8*>(&manager), unit.pass);
}

namespace {

constexpr char SwitchOn[] = "1";
constexpr char SwitchOff[] = "0";

/// The material's own choice of the option; null without one
const char* FindMaterialChoice(const MaterialShadingData& data, const MaterialOptionName& name) {
    if (data.pInfo == nullptr || data.pInfo->pOptionDic == nullptr) return nullptr;
    const s32 option = data.pInfo->pOptionDic->FindIndex(name.pText, name.length);
    if (option == nn::util::ResDic::Npos) return nullptr;
    const u32 choice = data.pIndices ? data.pIndices[data.firstIndex + option] : static_cast<u32>(option);
    if (data.pIndices && choice == MaterialShadingData::NoChoice) return nullptr;
    if (choice >= data.switchCount) return data.ppTexts[choice - data.switchCount]->text;
    return (data.pSwitches[choice / 32] >> (choice % 32)) & 1u ? SwitchOn : SwitchOff;
}

/// The default of the first shading model with the option
const char* FindDefaultChoice(const MaterialResource& material, const MaterialOptionName& name) {
    for (u32 i = 0; i < material.shadingModelCount; ++i) {
        const nn::g3d::ResShadingModelData& file = *material.ppShadingModels[i]->buffers.pShadingModel;
        if (file.pStaticOptionDic == nullptr) continue;
        const s32 index = file.pStaticOptionDic->FindIndex(name.pText, name.length);
        if (index == nn::util::ResDic::Npos) continue;
        const ShadingOption& option = file.pStaticOptions[index];
        // (the dictionary's first entry is its root)
        return option.pChoices ? option.pChoices->entries[option.defaultChoice + 1].pKey->text : nullptr;
    }
    return nullptr;
}

}  // namespace

const char* GetMaterialOptionString(const MaterialResource* pMaterial, const MaterialOptionName& name) {
    const MaterialShadingData* pData = pMaterial->pRenderInfos->pShadingData;
    if (pData == nullptr) return nullptr;
    if (const char* pChoice = FindMaterialChoice(*pData, name)) return pChoice;
    return FindDefaultChoice(*pMaterial, name);
}

u32 GetMaterialOptionBool(const MaterialResource* pMaterial, const MaterialOptionName& name) {
    const char* pText = GetMaterialOptionString(pMaterial, name);
    s32 value;
    return pText && sead::StringUtil::tryParseS32(&value, pText) && value != 0 ? 1 : 0;
}

}  // namespace gsys
