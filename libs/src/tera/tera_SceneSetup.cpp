#include "nn/util/util_MinMax.h"
#include "gsys/gsys_Env.h"
#include "tera/tera_SceneSetup.h"

#include <cstring>

#include <strings.h>

#include "tera/tera_GroundDraw.h"

namespace tera {
namespace {

constexpr u8 kNormalKind = 0x01;
constexpr u8 kBakeAoKind = 0x8a;
constexpr u8 kBakeGiKind = 0x92;
constexpr u8 kCustomKind = 0x9a;
constexpr f32 kNormalMapScale = 8.0f;
constexpr char kNoCascadesTerrain[] = "HyruleField_02";

Descriptor* FindByKind(Scene& scene, u8 kind) {
    for (Descriptor* desc : scene.descriptors) {
        if (desc->id == kind) return desc;
    }
    return nullptr;
}

/// The descriptor's texture files end in the variant's name.
void SetVariant(Descriptor& desc, const char* variant) {
    if (desc.short_name.top != variant) {
        const s32 length = variant != nullptr ? static_cast<s32>(std::strlen(variant)) : 0;
        const s32 copied = nn::util::Min(length, desc.short_name.size - 1);
        std::memcpy(desc.short_name.top, variant, static_cast<usize>(copied));
        desc.short_name.top[copied] = 0;
    }
    desc.short_name.top[desc.short_name.size - 1] = 0;
    desc.short_name_length = static_cast<u8>(std::strlen(desc.short_name.top));
    desc.load_flags = static_cast<u16>(desc.load_flags & ~Descriptor::Flag_NoVariant);
}

void SetVariantOrNone(Descriptor& desc, const char* variant) {
    SetVariant(desc, variant);
    if (variant[0] == 0) desc.load_flags |= Descriptor::Flag_NoVariant;
}

/// The ground stages that draw with the height textures also draw with the baked light and the custom textures.
void AddExtraTextures(DrawView& view) {
    for (void* stage : view.stages) {
        GroundStage* ground = stage != nullptr ? GroundStage::CastFrom(stage) : nullptr;
        if (ground == nullptr || ground->descriptor_id != 0) continue;
        ground->extra_ids.data[ground->extra_ids.count++] = kBakeAoKind;
        ground->extra_ids.data[ground->extra_ids.count++] = kBakeGiKind;
        ground->extra_ids.data[ground->extra_ids.count++] = kCustomKind;
    }
}

}  // namespace

const nn::util::Float3& TerrainActor::GetTerrainPosition() const {
    if (NN_UTIL_HAS_ANY(flags, TerrainActorFlag::Carried) && parts != nullptr && parts->link != nullptr && parts->link->owner != nullptr &&
        parts->link->owner->carrier != nullptr) {
        return parts->link->owner->carrier->position;
    }
    return position;
}

void TerrainComponent::ApplyVariants(Scene& target) const {
    SetVariantOrNone(*FindByKind(target, kNormalKind), colour_variant);
    SetVariantOrNone(*FindByKind(target, kCustomKind), colour_variant);
    SetVariant(*FindByKind(target, kBakeAoKind), bake_variant);
    SetVariant(*FindByKind(target, kBakeGiKind), bake_variant);
    target.UpdateDescriptors();
}

void GameSceneSetup::Apply(Scene& scene) const {
    scene.settings = &component->settings;
    const bool flag = component->FindVariants();

    nn::os::LockMutex(&scene.stream_mutex);
    component->ApplyVariants(scene);
    nn::os::UnlockMutex(&scene.stream_mutex);

    AddExtraTextures(*scene.views[0].view);
    scene.SetHeightRange(scene.height_hi - scene.height_lo);
    scene.SetOffset(component->settings.actor->GetTerrainPosition());
    scene.ResetViews(false);
    SceneViewSetup(&scene, gsys::s_pEnvPlayer->takesOtherLodOffset == 0 ? 1 : 0);

    scene.flags |= static_cast<u32>(SceneFlag::kClassify);
    constexpr u8 kCascades = static_cast<u8>(TerrainSceneFlag::kCascades);
    constexpr u8 kPlain = static_cast<u8>(TerrainSceneFlag::kPlain);
    u8& settingFlags = component->settings.flags;
    settingFlags = static_cast<u8>(settingFlags & ~(kCascades | kPlain));
    if (flag) settingFlags |= kPlain;
    if (::strcasecmp(*name, kNoCascadesTerrain) != 0) settingFlags |= kCascades;
    scene.flags &= ~static_cast<u32>(SceneFlag::kUpdateAlways);
    scene.SetNormalMapScale(kNormalMapScale);

    DrawView* view = scene.views[0].view;
    if (view == nullptr) return;
    for (void* stage : view->stages) {
        if (static_cast<const StageHeader*>(stage)->type == kGroundStageType) {
            view->params.child_ascend_second = static_cast<s8>(*child_ascend_second);
            view->flags = view->flags | DrawViewFlag::RangesDirty;
            return;
        }
    }
}

}  // namespace tera
