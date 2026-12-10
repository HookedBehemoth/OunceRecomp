#include <algorithm>
#include <functional>

#include "nn/os/os_Atomic.h"
#include "nn/util/util_MinMax.h"
#include "tera/tera_Height.h"
#include "tera/tera_System.h"

namespace tera {
namespace {

constexpr u8 kMaterialKind = 1;
constexpr u8 kMaterialMask = 0x7f;   // of a texel's byte; the top bit marks a hole

/// A material texel: four materials (layer 0), and how much each counts (layer 1)
struct MaterialTexel {
    const u8* ids;
    const u8* weights;

    f32 GetWeight(u8 id) const {
        for (u32 i = 0; i < 4; i++) {
            if (((ids[i] ^ id) & kMaterialMask) == 0) return nn::util::Min(static_cast<f32>(weights[i]) / 255.0f, 1.0f);
        }
        return 0.0f;
    }
};

u8 ToWeightByte(f32 weight) {
    return static_cast<u8>(static_cast<s32>(weight >= 0.0f ? nn::util::Min(weight, 1.0f) * 255.0f + 0.5f : 0.5f));
}

/// The four materials of the nearest texel, weighted between the four texels, the strongest last.
void SampleMaterials(GroundMaterials* out, const CpuImage& image, f32 u, f32 v) {
    const HeightBoundsLevel& level = image.levels[0];
    Cell c;
    CellSplit(&c, true, (u + level.offset_x) * static_cast<f32>(level.scale_x),
              (v + level.offset_z) * static_cast<f32>(level.scale_z), static_cast<f32>(level.dim_x), static_cast<f32>(level.dim_z));
    const u32 x[2] = {static_cast<u32>(nn::util::Clamp(c.x, 0, level.dim_x - 1)), static_cast<u32>(nn::util::Clamp(c.x + 1, 0, level.dim_x - 1))};
    const u32 z[2] = {static_cast<u32>(nn::util::Clamp(c.y, 0, level.dim_z - 1)), static_cast<u32>(nn::util::Clamp(c.y + 1, 0, level.dim_z - 1))};
    const s32 lastLayer = static_cast<s32>(image.layer_count) - 1;
    const u32 idLayer = static_cast<u32>(nn::util::Min(lastLayer, 0)) * level.size;
    const u32 weightLayer = static_cast<u32>(nn::util::Min(lastLayer, 1)) * level.size;

    MaterialTexel texels[2][2];
    for (u32 row = 0; row < 2; row++) {
        for (u32 column = 0; column < 2; column++) {
            const u32 offset = (z[row] * level.dim_x + x[column]) * level.texel_stride;
            texels[row][column] = {level.texels + (idLayer + offset), level.texels + (weightLayer + offset)};
        }
    }

    const MaterialTexel& nearest = texels[c.fy >= 0.5f ? 1 : 0][c.fx >= 0.5f ? 1 : 0];
    u32 sorted[4];
    for (u32 i = 0; i < 4; i++) {
        const u8 id = nearest.ids[i];
        const f32 w00 = texels[0][0].GetWeight(id);
        const f32 w10 = texels[1][0].GetWeight(id);
        const f32 a = w00 + c.fx * (texels[0][1].GetWeight(id) - w00);
        const f32 b = w10 + c.fx * (texels[1][1].GetWeight(id) - w10);
        sorted[i] = static_cast<u32>(ToWeightByte(a + c.fy * (b - a))) << 8 | (id & kMaterialMask);
    }
    std::sort(sorted, sorted + 4, std::greater<u32>());
    for (u32 i = 0; i < 4; i++) {
        // (the hole marks stay in the texel's order)
        out->ids[3 - i] = static_cast<u8>((sorted[i] & kMaterialMask) | (nearest.ids[i] & ~kMaterialMask));
        out->weights[3 - i] = static_cast<u8>(sorted[i] >> 8);
    }
}

}  // namespace

GroundResult QueryGroundMaterial(GroundMaterials* out, const nn::util::Float2& point, Scene* scene, u32 maxLevel) {
    if (scene == nullptr || scene->root == nullptr) return GroundResult::kNone;
    if ((System::GetInstance().flags & System::Flag_Draw) != System::Flag_Draw) return GroundResult::kNone;

    const Descriptor& desc = *scene->FindDescriptor(kMaterialKind);
    Node* node;
    nn::util::Float2 centre;
    f32 size;
    GroundResult result = FindLoadedNode(&node, &centre, &size, point, scene, desc, maxLevel);
    if (result == GroundResult::kCoarse || result == GroundResult::kFound) {
        Resource* resource = node->FindResource(desc.slot);
        if (resource->NeedsInvalidate()) resource->InvalidateMemory();
        const f32 u = (1.0f / size) * (point.x - (centre.x - size * 0.5f));
        const f32 v = (1.0f / size) * (point.y - (centre.y - size * 0.5f));
        SampleMaterials(out, resource->data->height_image, u, v);
        nn::os::AtomicRef<u32>(resource->state).fetch_sub(1);
    }
    for (u32 i = 0; i < 2; i++) {
        u8& id = out->ids[3 - i];
        if ((id & ~kMaterialMask) == 0) continue;
        id &= kMaterialMask;
        result = ToHole(result);
    }
    return result;
}

}  // namespace tera
