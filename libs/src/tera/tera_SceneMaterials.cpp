
#include "agl/agl_DrawRecord.h"
#include "agl/agl_PrimitiveDraw.h"
#include "agl/agl_TextureDraw.h"
#include "nn/util/util_MinMax.h"
#include "tera/tera_GroundDraw.h"
#include "tera/tera_Height.h"
#include "tera/tera_ProgramConstant.h"
#include "tera/tera_SceneFile.h"
#include "tera/tera_System.h"

namespace tera {

bool DrawerUnit::BakeMaterialColors(agl::DrawHolder& holder) {
    constexpr u32 kStepsPerMaterial = 2;
    constexpr f32 kLayerConstantY = 15.0f;
    if (color_bake_texture.memory.pPool == nullptr) return false;
    const u32 end = material_count + 1;
    const u32 step = color_bake_step;
    const u32 index = step / kStepsPerMaterial;
    if (index >= end) return (colors_changed & 1) != 0;
    if (step % kStepsPerMaterial == 0) {
        if (layers == nullptr) {
            color_bake_step = end * kStepsPerMaterial;
        } else {
            if (step >= kStepsPerMaterial) {   // the last material's colour read back
                color_bake_texture.InvalidateCpuCache(0, color_bake_texture.shape.size);
                const agl::GPUMemAddress& memory = color_bake_texture.memory;
                const agl::detail::MemoryPool* pPool = memory.pBlock != nullptr ? memory.pBlock->GetMemoryPool() : nullptr;
                const u8* pTexel = static_cast<const u8*>(pPool != nullptr ? pPool->GetCpuAddress() : nullptr) + memory.offset;
                const auto channel = [](u8 value) {
                    const f32 x = static_cast<f32>(value) / 255.0f;
                    return x > 1.0f ? 1.0f : x;
                };
                const u32 last = index - 1;
                material_colors[last < kColorCount ? last : 0] = {channel(pTexel[0]), channel(pTexel[1]), channel(pTexel[2]),
                                                                  channel(pTexel[3])};
            }
            if (index != material_count) {   // this material's colour drawn
                System& system = System::GetInstance();
                system.SetTarget(holder, &color_bake_texture, 0, 0, 0, 1);
                agl::DrawState state;
                agl::record::Initialize(state);
                state.depthTest = 0;
                state.depthWrite = 0;
                state.flags = 0;
                state.cullMode = 0;
                state.colorMask = 0xffffffffu;
                agl::record::Apply(state, holder);
                agl::TextureSamplerData& sampler = *GetSampler(0);
                const f32 layer = index < material_count ? static_cast<f32>(layers->items[index]) : 0.0f;
                const agl::ShaderProgramVariations& variations = *system.resources->color_bake->pVariations;
                const agl::ShaderProgram& program = *variations.GetVariation(variations.GetOptionStride(1) + variations.GetOptionStride(0));
                agl::record::BindProgram(program, holder);
                const nn::util::Float4 zero = {0.0f, 0.0f, 0.0f, 0.0f};
                agl::record::SetConstantVec4(program, holder, DrawTextureConstant::TargetInfo, zero);
                const nn::util::Float4 layerValue = {layer, kLayerConstantY, 0.0f, 0.0f};
                agl::record::SetConstantVec4(program, holder, DrawTextureConstant::TextureInfo, layerValue);
                agl::record::SetConstantVec4(program, holder, DrawTextureConstant::ColorOffset, zero);
                const nn::util::Float4 ones = {1.0f, 1.0f, 0.0f, 0.0f};
                agl::record::DrawTexturedShape(&system, holder, program, sampler, ones, ones, true);
                system.EndTargets(holder);
            }
        }
    }
    color_bake_step++;
    if (color_bake_step / kStepsPerMaterial != end) return (colors_changed & 1) != 0;
    colors_changed = 1;
    return true;
}

void SetUpMaterialTextures(Scene& scene, const SceneFile& file) {
    const bool isPolishing = NN_UTIL_HAS_ANY(System::GetInstance().flags, SystemFlag::Polishing);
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
        unit->color_bake_step = unit->material_count * 2 + 2;
    }

    // The editor wants as many textures as materials; else there must be no textures left over
    constexpr u32 kMismatch = static_cast<u32>(SceneFlag::kMaterialMismatch);
    const bool isWrong = isPolishing ? count != unit->material_count : count < unit->material_count;
    if (isWrong) scene.flags |= kMismatch;
}

void Scene::UpdateMaterials() {
    SceneView* view = view_slots[0];
    if (view == nullptr || view->active == nullptr) return;
    const f32 width = static_cast<f32>(view->GetMaterialTexture(0)->Get()->data->info.width);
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
