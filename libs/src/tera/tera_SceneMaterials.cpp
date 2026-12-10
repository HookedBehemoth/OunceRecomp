
#include "nn/util/util_MinMax.h"
#include "tera/tera_GroundDraw.h"
#include "tera/tera_Height.h"
#include "tera/tera_SceneFile.h"
#include "tera/tera_System.h"

namespace tera {

void SetUpMaterialTextures(Scene& scene, const SceneFile& file) {
    const bool isPolishing = (System::GetInstance().flags & System::Flag_Polishing) != 0;
    const u32 count = file.material_count;
    SceneView* view = scene.view_slots[0];
    if (isPolishing) view->SetMaterialCount(count);

    DrawerUnit* unit = view != nullptr ? DrawerUnit::CastFrom(view) : nullptr;
    if (unit == nullptr) return;
    if (count != 0) {
        const FilePtr<SceneFileMaterial>* table = file.materials.Get();
        for (u32 i = 0; i < count; i++) {
            const SceneFileMaterial& record = *table[i];
            unit->material_colors[i < DrawerUnit::kColorCount ? i : 0] = {record.tint[0], record.tint[1],
                                                                          record.tint[2], 1.0f};
            unit->colors_changed = 1;
        }
        unit->material_vector_count = unit->material_count * 2 + 2;
    }

    // The editor wants as many textures as materials; else there must be no textures left over
    constexpr u32 kMismatch = static_cast<u32>(SceneFlag::kMaterialMismatch);
    const bool isWrong = isPolishing ? count != unit->material_count : count < unit->material_count;
    if (isWrong) scene.flags |= kMismatch;
}

void Scene::UpdateMaterials() {
    SceneView* view = view_slots[0];
    if (view == nullptr || view->active == nullptr) return;
    const f32 width = static_cast<f32>(view->GetMaterialTexture(0)->Get()->data->width);
    for (u32 i = 0; i < view->material_count; i++) {
        MaterialParams& material = materials[i];
        material.texture_layer = view->layers->items[i];
        material.unk_14 = nn::util::Max(material.unk_04, material.unk_08) * width;
    }
}

bool StreamManager::ResetLayoutMisses(const Scene& scene) {
    nn::os::LockMutex(&mutex);
    const bool isMine = scenes[scene.id & 0xfu] == &scene;
    if (isMine) layout_misses[scene.id & 0xfu] = {scene.descriptor_version, 0};
    nn::os::UnlockMutex(&mutex);
    return isMine;
}

void Scene::FinishLoad() {
    if (view_slots != nullptr) UpdateMaterials();

    StreamManager& streams = *System::GetInstance().streams;
    nn::os::LockMutex(&streams.mutex);
    SceneNodeIds(this);
    nn::os::UnlockMutex(&streams.mutex);
    if ((flags & static_cast<u32>(SceneFlag::kSizedViews)) != 0) {
        for (DrawViewEntry& entry : views) ViewSetSize(entry.view, this, 0.0f);
    }
    if (streams.HasScene(*this)) streams.ResetLayoutMisses(*this);
}

}  // namespace tera
