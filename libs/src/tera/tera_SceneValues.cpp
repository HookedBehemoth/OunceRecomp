#include "engine/engine_Calls.h"
#include "tera/tera_Height.h"

namespace tera {
namespace {
constexpr u8 kNoSlot = 0xff;
}  // namespace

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

NormalMapType* NormalMapType::CastFrom(ResourceType* type) {
    return static_cast<NormalMapType*>(type->Cast(engine::MakeTypeObject(engine::pTeraNormalMapType, engine::pTeraNormalMapTypeVtable)));
}

void Scene::SetNormalMapScale(f32 scale) {
    normal_map_scale = scale;
    for (Descriptor* desc : descriptors) {
        NormalMapType* type = desc->resource_type != nullptr ? NormalMapType::CastFrom(desc->resource_type) : nullptr;
        if (type != nullptr) type->scale = scale;
    }
    MarkViewBlocks();
}

void Scene::UpdateDescriptors() {
    for (Descriptor* desc : descriptors) {
        desc->UpdateTextureSize();
        for (u32 i = 0; i < desc->GetDependencyCount(); i++) {
            u8 slot = kNoSlot;
            for (s32 j = 0; j < descriptors.size(); j++) {
                if (descriptors[j]->id == desc->dependency_kinds[i]) {
                    slot = static_cast<u8>(j);
                    break;
                }
            }
            desc->dependency_slots[i] = slot;
        }
    }
    const u8 next = static_cast<u8>(descriptor_version + 1);
    descriptor_version = next < 2 ? 1 : next;
}

}  // namespace tera
