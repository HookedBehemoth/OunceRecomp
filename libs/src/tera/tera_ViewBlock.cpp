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
constexpr s32 NormalMapSize = 3;
constexpr s32 SystemParam = 8;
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

const System& System::GetInstance() { return **static_cast<const System* const*>(engine::GetAddresses().pDrawGlobals); }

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

}  // namespace tera
