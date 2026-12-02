#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

#include "nn/util/util_Arithmetic.h"
#include "tera/tera_GridMesh.h"
#include "tera/tera_Height.h"

namespace tera {
namespace {

constexpr f32 kLog2E = 1.4426950216293335f;
constexpr u8 kHeightKind = 0;

const Descriptor* FindHeightDescriptor(const Scene& scene) {
    for (const Descriptor* desc : scene.descriptors) {
        if (desc->id == kHeightKind) return desc;
    }
    return nullptr;
}

/// The highest ground at the eye and at the four points around it (never below 0).
f32 ProbeGroundHeight(Scene* scene, const f32 eye[3], f32 distance, u32 level, u32 imageLevel) {
    f32 height = 0.0f;
    QueryGroundHeight(&height, {eye[0], eye[2]}, scene, level, imageLevel, false, false);
    f32 highest = std::max(height, 0.0f);

    const nn::util::Float2 around[4] = {
        {eye[0] - distance, eye[2] - distance},
        {eye[0] - distance, eye[2] + distance},
        {eye[0] + distance, eye[2] - distance},
        {eye[0] + distance, eye[2] + distance},
    };
    for (const nn::util::Float2& point : around) {
        QueryGroundHeight(&height, point, scene, level, imageLevel, false, false);
        highest = std::max(highest, height);
    }
    return highest;
}

/// The deepest level (and the lowest distance class) to draw from the eye's height over the ground.
void SelectLevelByHeight(DrawView* view, Scene* scene, const Descriptor& heightMap, const f32 eye[3]) {
    const f32 worldSize = scene->root_size * scene->world_scale;
    const s32 rootLevel = static_cast<s32>(std::lround(nn::util::Log(scene->root_size) * kLog2E));
    const f32 texelSize = worldSize / static_cast<f32>(1u << (rootLevel & 31)) / static_cast<f32>(heightMap.texels);
    const s32 probeTexels = static_cast<s32>(std::ceil(view->probe_distance / texelSize));
    const s32 probeBits = std::bit_width(static_cast<u32>(probeTexels));

    const f32 height = eye[1] - ProbeGroundHeight(scene, eye, view->probe_distance, static_cast<u32>(rootLevel), static_cast<u32>(probeBits));

    s32 level = scene->max_level + 1;
    do {
        const f32 tileSize = worldSize / static_cast<f32>(1u << ((level - 1) & 31));
        if (height < view->level_distance_scale * tileSize) break;
        --level;
    } while (level != 0);

    view->params.max_level_cap = static_cast<s8>(level - static_cast<s32>(view->level_base) + 1);
    view->params.min_class = static_cast<u8>(std::clamp(scene->max_level - view->params.max_level_cap, 0, 2));
}

/// The patches of every ground stage that touch the hidden area are no longer drawn.
void HidePatchesInArea(DrawView* view) {
    const sead::BoundBox2f& area = view->hidden_area;
    for (void* stage : view->stages) {
        if (stage == nullptr) continue;
        GroundStage* ground = GroundStage::CastFrom(stage);
        if (ground == nullptr) continue;

        for (Record* record : ground->records) {
            const f32 half = record->size * 0.5f;
            const bool touchesX = area.min.x <= record->centre.x + half && record->centre.x - half <= area.max.x;
            const bool touchesZ = area.min.y <= record->centre.y + half && record->centre.y - half <= area.max.y;
            if (touchesX && touchesZ) record->flags &= static_cast<u8>(~static_cast<u8>(RecordFlag::kLeaf));
        }
    }
}

}  // namespace

void DrawView::Select(Scene* scene, const f32 eye[3]) {
    mutex.Lock();

    if (level_base != 0) {
        if (const Descriptor* heightMap = FindHeightDescriptor(*scene)) {
            SelectLevelByHeight(this, scene, *heightMap, eye);
        }
    }

    ViewContext ctx;
    ctx.view = &params;
    ctx.eye[0] = eye[0];
    ctx.eye[1] = eye[1];
    ctx.eye[2] = eye[2];
    ctx.resolution = meshes[0]->GetCellsX();
    ctx.record_base = 0;
    for (s32 i = 0; i < stages.size(); i++) {
        static_cast<StageHeader*>(stages[i])->Select(scene, &ctx, static_cast<u32>(i), flags & Flag_FrameParity);
    }

    if ((flags & Flag_HideArea) != 0) HidePatchesInArea(this);
    mutex.Unlock();
}

void SceneViewSetup(Scene* scene, u32 mode) {
    const f32 worldSize = scene->root_size * scene->world_scale;
    const bool isMode1 = mode == 1;
    const bool isLarge = worldSize > 8000.0f;
    const bool isWide = worldSize > 499.0f;

    f32 groundScale = 0.75f;
    if (isMode1) groundScale = isLarge ? 2.5f : 1.5f;

    for (u32 i = 0; i < static_cast<u32>(scene->views.size()); i++) {
        DrawView* view = scene->views[static_cast<s32>(i)].view;
        const s8 childAscendSecond = view->params.child_ascend_second;
        ViewSetSize(view, scene, 16.0f);

        for (void* stage : view->stages) {
            LodRanges* ranges = GroundStage::GetStageRanges(stage);
            if (std::strcmp(static_cast<const StageHeader*>(stage)->name, "Ground") == 0) {
                ranges->leaf_size = 16.0f;
                ranges->base *= groundScale * 0.75f;
            }
        }

        view->params.resolution = isMode1 ? 4 : 3;
        view->params.class_ranges[0] = {5.0f, isWide ? 32.0f : 60.0f};
        view->params.class_ranges[1] = {isWide ? 40.0f : 70.0f, 300.0f};
        view->params.class_ranges[2].start = 350.0f;
        view->params.child_ascend = isMode1 ? 0 : 2;
        view->params.child_ascend_second = childAscendSecond;
        view->ranges.base *= scene->settings->distance_scale * 0.75f;
        view->distance_bias = isLarge ? 15.0f : 0.0f;
        view->level_base = 2;
        view->level_distance_scale = 2.5f;
        view->probe_distance = 25.0f;
        view->flags |= DrawView::Flag_RangesDirty;
        ViewRangesUpdate(view, 1);
    }
}

}  // namespace tera
