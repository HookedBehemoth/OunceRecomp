#include "tera/tera_SceneSetup.h"

#include <algorithm>
#include <cstring>

#include <strings.h>

#include "tera/tera_GroundDraw.h"

namespace tera {
namespace {

constexpr u8 kNormalKind = 0x01;
constexpr u8 kBakeAoKind = 0x8a;
constexpr u8 kBakeGiKind = 0x92;
constexpr u8 kCustomKind = 0x9a;
constexpr u8 kNoSlot = 0xff;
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
        const s32 copied = std::min(length, desc.short_name.size - 1);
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

/// The descriptors' texture sizes and their dependencies' slots, after a change.
void UpdateDescriptors(Scene& scene) {
    for (Descriptor* desc : scene.descriptors) {
        desc->UpdateTextureSize();
        for (u32 i = 0; i < desc->GetDependencyCount(); i++) {
            u8 slot = kNoSlot;
            for (s32 j = 0; j < scene.descriptors.size(); j++) {
                if (scene.descriptors[j]->id == desc->dependency_kinds[i]) {
                    slot = static_cast<u8>(j);
                    break;
                }
            }
            desc->dependency_slots[i] = slot;
        }
    }
    const u8 next = static_cast<u8>(scene.descriptor_version + 1);
    scene.descriptor_version = next < 2 ? 1 : next;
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
    if ((flags & Flag_Carried) != 0 && parts != nullptr && parts->link != nullptr && parts->link->owner != nullptr &&
        parts->link->owner->carrier != nullptr) {
        return parts->link->owner->carrier->position;
    }
    return position;
}

void Scene::MarkViewBlocks() {
    for (DrawViewEntry& entry : views) entry.block_dirty = 1;
}

void Scene::SetHeightRange(f32 range) {
    if (height_scale == range) return;
    height_scale = range;
    height_lo = offset_y;
    height_hi = range + offset_y;
    MarkViewBlocks();
}

void Scene::SetOffset(const nn::util::Float3& offset) {
    offset_x = offset.x;
    offset_y = offset.y;
    offset_z = offset.z;
    height_lo = offset_y;
    height_hi = height_scale + offset_y;
    MarkViewBlocks();
}

void Scene::SetNormalMapScale(f32 scale) {
    normal_map_scale = scale;
    for (Descriptor* desc : descriptors) {
        NormalMapType* type = desc->resource_type != nullptr ? NormalMapType::CastFrom(desc->resource_type) : nullptr;
        if (type != nullptr) type->scale = scale;
    }
    MarkViewBlocks();
}

void GameSceneSetup::Apply(Scene& scene) const {
    scene.settings = &component->settings;
    const bool flag = component->FindVariants();

    nn::os::LockMutex(&scene.stream_mutex);
    SetVariantOrNone(*FindByKind(scene, kNormalKind), component->colour_variant);
    SetVariantOrNone(*FindByKind(scene, kCustomKind), component->colour_variant);
    SetVariant(*FindByKind(scene, kBakeAoKind), component->bake_variant);
    SetVariant(*FindByKind(scene, kBakeGiKind), component->bake_variant);
    UpdateDescriptors(scene);
    nn::os::UnlockMutex(&scene.stream_mutex);

    AddExtraTextures(*scene.views[0].view);
    scene.SetHeightRange(scene.height_hi - scene.height_lo);
    scene.SetOffset(component->settings.actor->GetTerrainPosition());
    scene.ResetViews(false);
    SceneViewSetup(&scene, GetViewSetupMode());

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
            view->flags |= DrawView::Flag_RangesDirty;
            return;
        }
    }
}

}  // namespace tera
