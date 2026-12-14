#include <iterator>

#include "gsys/gsys_Env.h"
#include "tera/tera_SceneSetup.h"

namespace tera {

gsys::StageParamOwner* TerrainComponent::s_pStage = nullptr;
gsys::ResourceReleaseQueue* TerrainComponent::s_pReleaseQueue = nullptr;

namespace {

constexpr const char* kVariants[] = {"adult", "adult2", "child", "", "dream", "dream2", "reverse"};

const char* GetVariant(u32 index) { return index < std::size(kVariants) ? kVariants[index] : ""; }

}  // namespace

bool TerrainComponent::FindVariants() {
    colour_variant = "";
    bake_variant = "";
    gsys::GameBancParamResource* resource = gsys::AcquireStageResource(*s_pStage);
    if (resource == nullptr) return true;

    bool flag = true;
    if (const gsys::GameBancParam* stage = resource->pParam) {
        if ((stage->Inherited<&gsys::GameBancParam::isEnableBakeAO>() & 1) == 0) {
            flag = (stage->Inherited<&gsys::GameBancParam::isEnableBakeLight>() & 1) != 0;
        }
        colour_variant = GetVariant(stage->Inherited<&gsys::GameBancParam::colourVariant>());
        bake_variant = GetVariant(stage->Inherited<&gsys::GameBancParam::bakeVariant>());
    }
    gsys::ReleaseStageResource(resource, s_pReleaseQueue);
    return flag;
}

}  // namespace tera
