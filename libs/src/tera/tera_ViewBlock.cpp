#include <algorithm>
#include <cmath>
#include <iterator>

#include "engine/engine_Calls.h"
#include "tera/tera_GroundDraw.h"
#include "tera/tera_Height.h"
#include "tera/tera_System.h"

namespace tera {
namespace {

constexpr u8 kNormalKind = 1;
constexpr f32 kFractionMax = 0.999f;
constexpr f32 kFixedPointOne = 4096.0f;

// The members of a view's block.
namespace ViewMember {
constexpr s32 Size = 0;
constexpr s32 Centre = 1;
constexpr s32 Eye = 2;
constexpr s32 NormalMapSize = 3;
constexpr s32 Unk5 = 5;
constexpr s32 Unk6 = 6;
constexpr s32 Phase = 7;
constexpr s32 SystemParam = 8;
constexpr s32 Override = 9;
constexpr s32 MaterialParams = 10;
constexpr s32 MaterialColors = 11;
constexpr s32 Tiles = 12;
}  // namespace ViewMember

nn::util::Float4 PackMaterial(const MaterialParams& material) {
    // (two values in one float: the integer part a fixed-point number, the fraction the other)
    const f32 packed = std::floor(material.unk_10 * kFixedPointOne) + std::min(material.unk_0c, kFractionMax);
    return {material.unk_04, material.unk_08, static_cast<f32>(material.texture_layer), packed};
}

nn::util::Float4 GetMaterialColor(const DrawerUnit* drawer, u32 index) {
    if (drawer == nullptr) return {0.0f, 0.0f, 0.0f, 1.0f};
    return drawer->material_colors[index < DrawerUnit::kColorCount ? index : 0];
}

}  // namespace

System& System::GetInstance() { return **static_cast<System* const*>(engine::GetAddresses().pDrawGlobals); }

void Scene::ViewRefresh(u32 viewIndex, bool allCopies) {
    DrawViewEntry& entry = views.get(static_cast<s32>(viewIndex));
    agl::UniformBlock& block = entry.view_block;

    const f32 heightRange = height_hi - height_lo;
    const Descriptor& normalMap = *FindDescriptor(kNormalKind);
    const f32 normalMapSize = static_cast<f32>(normalMap.texels + normalMap.border * 2);
    const System& system = System::GetInstance();
    const u32 materialCount = view_slots[0] != nullptr ? view_slots[0]->material_count : 0;

    nn::util::Float4 params[kMaterialCount] = {};
    nn::util::Float4 colors[kMaterialCount];
    std::fill(std::begin(colors), std::end(colors), nn::util::Float4{1.0f, 0.0f, 0.0f, 1.0f});
    for (u32 i = 0; i < materialCount; i++) {
        params[i] = PackMaterial(materials[i]);
        colors[i] = GetMaterialColor(static_cast<const DrawerUnit*>(view_slots[0]), i);
    }
    // (one copy alone gets the whole arrays)
    const u32 written = allCopies ? materialCount : kMaterialCount;

    const u32 copies = allCopies ? 2 : 1;
    for (u32 copy = 0; copy < copies; copy++) {
        if (allCopies) block.SetCurrentCopy(copy);
        block.WriteMember(ViewMember::Size, {world_scale * root_size, heightRange, heightRange / normal_map_scale, 0.0f});
        // (the engine adds the offset twice)
        block.WriteMember(ViewMember::Centre, {offset_x + (world_scale * root_x + offset_x), offset_y,
                                               offset_z + (world_scale * root_z + offset_z), 0.0f});
        block.WriteMember(ViewMember::NormalMapSize, {normalMapSize, 1.0f / normalMapSize, 0.0f, 0.0f});
        block.WriteMember(ViewMember::SystemParam, {system.unk_0a8, system.unk_0ac, 0.0f, 0.0f});
        if (materialCount != 0) {
            block.WriteMemberVectors(ViewMember::MaterialParams, params, static_cast<s32>(written));
            block.WriteMemberVectors(ViewMember::MaterialColors, colors, static_cast<s32>(written));
        }
        if (entry.view->tile_count != 0) {
            block.WriteMemberVectors(ViewMember::Tiles, entry.view->tiles, static_cast<s32>(entry.view->tile_count));
        }
        if (view_block_writer != nullptr) view_block_writer->Write(*this, copy, block);
        block.FlushCurrentCopy();
    }
    if (allCopies) block.SetCurrentCopy(block_copy);
}

bool Scene::HasViewBlocks() const {
    constexpr u32 kReady = static_cast<u32>(SceneFlag::kCreated) | static_cast<u32>(SceneFlag::kStreaming);
    return (flags & kReady) == kReady && root != nullptr;
}

void Scene::WriteViewBlock(u32 viewIndex) {
    constexpr u32 kViewSlots = 3;
    const System& system = System::GetInstance();
    const bool isUpdating = (system.flags & System::Flag_UpdateViews) == System::Flag_UpdateViews;
    DrawViewEntry& entry = views.get(static_cast<s32>(viewIndex));
    const auto isActive = [](const SceneView* slot) { return slot != nullptr && slot->active != nullptr; };
    if (view_slots != nullptr && std::any_of(view_slots, view_slots + kViewSlots, isActive) &&
        ((entry.block_dirty & 1) != 0 || isUpdating)) {
        ViewRefresh(viewIndex, (entry.block_dirty & 1) != 0);
        entry.block_dirty = 0;
    }

    // Two waves half a period apart: where each is, and how much of the second shows
    const f32 phase = static_cast<f32>(system.time * static_cast<f64>(system.unk_0b4 * 0.5f));
    const f32 first = phase - std::floor(phase);
    const f32 second = phase + 0.5f - std::floor(phase + 0.5f);
    const f32 twice = first + first;
    const f32 weight = 1.0f - (twice > 1.0f ? 2.0f - twice : twice);

    const f32 updating = isUpdating ? 1.0f : 0.0f;
    f32 shift = 0.0f;
    f32 isUnk25 = 0.0f;
    if (system.draw_override != nullptr) {
        if ((system.draw_override->flags & DrawOverride::Flag_Unk24) != 0) shift = -1.0f;
        if ((system.draw_override->flags & DrawOverride::Flag_Unk25) != 0) isUnk25 = 1.0f;
    }
    const f32 unk0 = system.unk_0b0 + system.unk_0b0;
    const f32 unk1 = system.unk_0bc + system.unk_0bc;

    const agl::UniformBlock& block = entry.view_block;
    block.WriteMember(ViewMember::Eye, {entry.eye[0], entry.eye[1], entry.eye[2], 0.0f});
    block.WriteMember(ViewMember::Unk5, {0.0f, system.unk_0a0, updating, 1.0f - updating});
    block.WriteMember(ViewMember::Unk6, {system.unk_0b8 * 0.5f, unk0, unk1, -(unk1 * unk0)});
    block.WriteMember(ViewMember::Phase, {phase, first, second, weight});
    block.WriteMember(ViewMember::SystemParam, {system.unk_0a8, system.unk_0ac, 0.0f, 0.0f});
    block.WriteMember(ViewMember::Override, {shift, shift, isUnk25, updating});
    block.FlushCurrentCopy();
}

}  // namespace tera
