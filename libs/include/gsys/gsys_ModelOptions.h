#pragma once

#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_ModelViews.h"

namespace gsys {

/// The light probes' points, a slot per model
struct ProbePointManager {
    virtual ~ProbePointManager() = default;
    /// A free slot
    virtual s32 AllocPoint() = 0;
    virtual void SetPoint(s32 slot, const f32 point[3]) = 0;
    virtual void FreePoint(s32 slot) = 0;
    /// The models' view parameter 6 (meaning unknown)
    virtual u64 GetViewParam() const = 0;
};

/// The render settings the setup reads
struct ModelSetupEnv {
    const ShadowQuality* pShadowQuality = nullptr;            // +0xb30
    ProbePointManager* pProbePoints = nullptr;                 // +0xc80
    u32 flagsE20 = 0;                                         // +0xe20
    u32 flagsE30 = 0;                                         // +0xe30
    static constexpr u32 CascadeMasks = 1u << 1;        // flagsE20: the models get cascade masks
    static constexpr u32 OccludersCastStatic = 0x3u;    // flagsE30: occluders leave the dynamic shadow
};

/// What the materials' options say about the model
struct ModelMaterialOptions {
    bool occluderAllowed = false;   // some record has ModelInfoRecord::OccluderAllowed
    bool deformType0 = false;       // some material has vertex deformation 0
    bool deformType1 = false;       // ... 1
};

/// A model unit in the setup's three views of the one object
struct ModelSetupUnit {
    PassUnit& pass;
    SetupUnit& setup;
    ModelUnit& model;
};

/// The material's option (material_option_string): its own choice, else the shading model's default; null without
const char* GetMaterialOptionString(const MaterialResource* pMaterial, const MaterialOptionName& name);

/// The unit's info with a record per material; without memory for the records, with none
ModelInfo* CreateModelInfo(const PassUnit& unit, ModelUnitParams& params, sead::Heap* pAllocator);

/// The setup's step with the model's size: the box of its visible shapes, ModelInfoFlag::Far, the deviations reset
bool SetupModelFar(const ModelManager& manager, const PassUnit& unit, ModelInfo& info, f32 box[6]);
/// The setup's step with the materials' options: every material's info record, states, pass requests and parameters
ModelMaterialOptions SetupModelMaterialOptions(const ModelManager& manager, const ModelSetupEnv& env, PassUnit& pass,
                                               SetupUnit& setup, ModelInfo& info, bool far);
/// The setup's exceptions for single models: shapes that are no occluders, one model's query flag
void SetupModelExceptions(SetupUnit& unit);
/// model_instance_setup
void SetupModelInstance(const ModelManager& manager, const ModelSetupEnv& env, ModelSetupUnit unit);

}  // namespace gsys
