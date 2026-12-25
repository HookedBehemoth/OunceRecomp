#include <algorithm>
#include <bit>
#include <cstring>
#include <iterator>

#include "engine/engine_Calls.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"
#include "tera/tera_GridMesh.h"
#include "tera/tera_GroundDraw.h"
#include "tera/tera_Height.h"
#include "tera/tera_System.h"

#include "nn/util/util_Memory.h"
#include "tera/tera_GroundSelect.h"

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
    f32 highest = nn::util::Max(height, 0.0f);

    const nn::util::Float2 around[4] = {
        {eye[0] - distance, eye[2] - distance},
        {eye[0] - distance, eye[2] + distance},
        {eye[0] + distance, eye[2] - distance},
        {eye[0] + distance, eye[2] + distance},
    };
    for (const nn::util::Float2& point : around) {
        QueryGroundHeight(&height, point, scene, level, imageLevel, false, false);
        highest = nn::util::Max(highest, height);
    }
    return highest;
}

/// The deepest level (and the lowest distance class) to draw from the eye's height over the ground.
void SelectLevelByHeight(DrawView* view, Scene* scene, const Descriptor& heightMap, const f32 eye[3]) {
    const f32 worldSize = scene->root_size * scene->world_scale;
    const s32 rootLevel = static_cast<s32>(nn::util::math::lround(nn::util::Log(scene->root_size) * kLog2E));
    const f32 texelSize = worldSize / static_cast<f32>(1u << (rootLevel & 31)) / static_cast<f32>(heightMap.texels);
    const s32 probeTexels = static_cast<s32>(nn::util::math::ceil(view->probe_distance / texelSize));
    const s32 probeBits = std::bit_width(static_cast<u32>(probeTexels));

    const f32 height = eye[1] - ProbeGroundHeight(scene, eye, view->probe_distance, static_cast<u32>(rootLevel), static_cast<u32>(probeBits));

    s32 level = scene->max_level + 1;
    do {
        const f32 tileSize = worldSize / static_cast<f32>(1u << ((level - 1) & 31));
        if (height < view->level_distance_scale * tileSize) break;
        --level;
    } while (level != 0);

    view->params.max_level_cap = static_cast<s8>(level - static_cast<s32>(view->level_base) + 1);
    view->params.min_class = static_cast<u8>(nn::util::Clamp(scene->max_level - view->params.max_level_cap, 0, 2));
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
        static_cast<StageHeader*>(stages[i])->Select(scene, &ctx, static_cast<u32>(i),
                                                    nn::util::ToUnderlying(flags & DrawViewFlag::FrameParity));
    }

    if (NN_UTIL_HAS_ANY(flags, DrawViewFlag::HideArea)) HidePatchesInArea(this);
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
        view->flags = view->flags | DrawViewFlag::RangesDirty;
        ViewRangesUpdate(view, 1);
    }
}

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
    const f32 packed = nn::util::math::floor(material.unk_10 * kFixedPointOne) + nn::util::Min(material.unk_0c, kFractionMax);
    return {material.unk_04, material.unk_08, static_cast<f32>(material.texture_layer), packed};
}

nn::util::Float4 GetMaterialColor(const DrawerUnit* drawer, u32 index) {
    if (drawer == nullptr) return {0.0f, 0.0f, 0.0f, 1.0f};
    return drawer->material_colors[index < DrawerUnit::kColorCount ? index : 0];
}

}  // namespace

System& System::GetInstance() { return *s_pSystem; }

void Scene::ViewRefresh(u32 viewIndex, bool allCopies) {
    DrawViewEntry& entry = views.get(static_cast<s32>(viewIndex));
    agl::UniformBlock& block = entry.view_block;

    const f32 heightRange = height_hi - height_lo;
    const Descriptor* normalMap = Descriptor::Default();
    for (const Descriptor* desc : descriptors) {
        if (desc->id == kNormalKind) {
            normalMap = desc;
            break;
        }
    }
    const f32 normalMapSize = static_cast<f32>(normalMap->texels + normalMap->border * 2);
    const System& system = System::GetInstance();
    const u32 materialCount = view_slots[0] != nullptr ? view_slots[0]->material_count : 0;

    nn::util::Float4 params[kMaterialCount] = {};
    nn::util::Float4 colors[kMaterialCount];
    std::fill(std::begin(colors), std::end(colors), nn::util::Float4{1.0f, 0.0f, 0.0f, 1.0f});
    for (u32 i = 0; i < materialCount; i++) {
        params[i] = PackMaterial(materials[i]);
        const SceneView* view = view_slots[0];
        colors[i] = GetMaterialColor(view != nullptr ? DrawerUnit::CastFrom(view) : nullptr, i);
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

DrawerUnit* DrawerUnit::CastFrom(const SceneView* view) {
    return static_cast<DrawerUnit*>(
        view->Cast(engine::MakeTypeObject(engine::pTeraDrawerUnitType, engine::pTeraDrawerUnitTypeVtable)));
}

bool Scene::HasViewBlocks() const {
    constexpr u32 kReady = static_cast<u32>(SceneFlag::kCreated) | static_cast<u32>(SceneFlag::kStreaming);
    return (flags & kReady) == kReady && root != nullptr;
}

void Scene::BeginFrame() {
    if (!HasViewBlocks()) return;
    block_copy = static_cast<u8>(1 - block_copy);
    const s32 count = views.size();
    for (s32 i = 0; i < count; i++) views.get(i).view_block.SetCurrentCopy(block_copy);

    nn::os::LockMutex(&deformables_mutex);
    for (Deformable* deformable : deformables) deformable->FlipRecords();
    nn::os::UnlockMutex(&deformables_mutex);
    flags &= ~static_cast<u32>(SceneFlag::kFrameBegun);
}

void Deformable::FlipRecords() {
    const DeformableFlag was = flags;
    flags = was ^ DeformableFlag::kSecondRecord;
    current_record = records[NN_UTIL_HAS_ANY(was, DeformableFlag::kSecondRecord) ? 1 : 0];
    other_record = records[NN_UTIL_HAS_ANY(flags, DeformableFlag::kSecondRecord) ? 1 : 0];
}

void Scene::WriteViewFrame(u32 viewIndex) {
    constexpr u32 kViewSlots = 3;
    if (!HasViewBlocks()) return;
    nn::os::AcquireReadLock(&views_lock);
    const System& system = System::GetInstance();
    const bool isUpdating = NN_UTIL_HAS_ALL(system.flags, SystemFlag::UpdateViews);
    DrawViewEntry& entry = views.get(static_cast<s32>(viewIndex));
    const auto isActive = [](const SceneView* slot) { return slot != nullptr && slot->active != nullptr; };
    if (view_slots != nullptr && std::any_of(view_slots, view_slots + kViewSlots, isActive) &&
        ((entry.block_dirty & 1) != 0 || isUpdating)) {
        ViewRefresh(viewIndex, (entry.block_dirty & 1) != 0);
        entry.block_dirty = 0;
    }

    // Two waves half a period apart: where each is, and how much of the second shows
    const f32 phase = static_cast<f32>(system.time * static_cast<f64>(system.unk_0b4 * 0.5f));
    const f32 first = phase - nn::util::math::floor(phase);
    const f32 second = phase + 0.5f - nn::util::math::floor(phase + 0.5f);
    const f32 twice = first + first;
    const f32 weight = 1.0f - (twice > 1.0f ? 2.0f - twice : twice);

    const f32 updating = isUpdating ? 1.0f : 0.0f;
    f32 shift = 0.0f;
    f32 isUnk25 = 0.0f;
    if (system.draw_override != nullptr) {
        if (NN_UTIL_HAS_ANY(system.draw_override->flags, DrawOverrideFlag::Unk24)) shift = -1.0f;
        if (NN_UTIL_HAS_ANY(system.draw_override->flags, DrawOverrideFlag::Unk25)) isUnk25 = 1.0f;
    }
    const f32 unk0 = system.unk_0b0 + system.unk_0b0;
    const f32 unk1 = system.unk_0bc + system.unk_0bc;

    agl::UniformBlock& block = entry.view_block;
    block.WriteMember(ViewMember::Eye, {entry.eye[0], entry.eye[1], entry.eye[2], 0.0f});
    block.WriteMember(ViewMember::Unk5, {0.0f, system.unk_0a0, updating, 1.0f - updating});
    block.WriteMember(ViewMember::Unk6, {system.unk_0b8 * 0.5f, unk0, unk1, -(unk1 * unk0)});
    block.WriteMember(ViewMember::Phase, {phase, first, second, weight});
    block.WriteMember(ViewMember::SystemParam, {system.unk_0a8, system.unk_0ac, 0.0f, 0.0f});
    block.WriteMember(ViewMember::Override, {shift, shift, isUnk25, updating});
    if (view_block_writer != nullptr) view_block_writer->Write(*this, viewIndex, block);
    block.FlushCurrentCopy();
    nn::os::ReleaseReadLock(&views_lock);
}

engine::PatchResult DrawView::UpdateIfAllGround(f32 rangeScale, Scene& scene, const f32* pEye, engine::HookResult<bool>& result) {
    if (!IsAllGround()) return engine::PatchResult::Continue;
    result.value = Update(rangeScale, scene, pEye);
    return engine::PatchResult::Replace;
}

namespace {

constexpr f32 kFarEye = 1000000.0f;       // an eye no real one is near to: the next update always moves
constexpr f32 kRefreshDistanceSq = 1.0f;  // how far the eye or the root moves before the view is made anew
constexpr f32 kRangeScaleStep = 0.01f;

}  // namespace

u32 DrawView::s_Resolution = 0;

void Mutex::Lock() { nn::os::LockMutex(reinterpret_cast<nn::os::MutexType*>(this)); }
void Mutex::Unlock() { nn::os::UnlockMutex(reinterpret_cast<nn::os::MutexType*>(this)); }

GridMesh* GridMesh::CastFrom(LodMesh* mesh) { return reinterpret_cast<GridMesh*>(mesh); }

void StageHeader::Select(Scene* scene, ViewContext* ctx, u32 index, u32 frameParity) {
    GroundSelect(GroundStage::CastFrom(this), scene, ctx, index, frameParity);
}

void StageHeader::Reset() {
    GroundStage& ground = *GroundStage::CastFrom(this);
    ground.records.clear();
    ground.seams_z.clear();
    ground.seams_x.clear();
}

u32 StageHeader::WriteTiles(nn::util::Float4* out, u32) {
    constexpr u32 kLevels = 8;
    const GroundStage& ground = *GroundStage::CastFrom(this);
    nn::util::CopyMemory(out, ground.lod_rows, sizeof ground.lod_rows);
    out += std::size(ground.lod_rows);
    for (u32 k = 0; k < kLevels; k++) {
        const f32 scale = static_cast<f32>(1u << k);
        out[k] = {scale, scale * 0.5f, 1.0f / scale, 2.0f / scale};
    }
    return static_cast<u32>(std::size(ground.lod_rows)) + kLevels;
}

bool DrawView::IsAllGround() const {
    for (const void* stage : stages) {
        if (static_cast<const StageHeader*>(stage)->type != kGroundStageType) return false;
    }
    return true;
}

void DrawView::SelectMeshes(GridMesh** meshes, u32 resolution) {
    const DrawResources& resources = *System::GetInstance().resources;

    u32 index;
    switch (resolution) {
        case 4: index = 0; break;
        case 8: index = 1; break;
        case 16: index = 2; break;
        case 32: index = 3; break;
        case 64: index = 4; break;
        default: return;
    }
    const SeamMeshes& seams = resources.seams[index];
    const SeamMeshes& halfSeams = index == 0 ? resources.half_seams : resources.seams[index - 1];
    meshes[0] = GridMesh::CastFrom(resources.patches[index + 1]);
    meshes[1] = GridMesh::CastFrom(resources.patches[index]);
    meshes[2] = GridMesh::CastFrom(seams.z);
    meshes[3] = GridMesh::CastFrom(halfSeams.z);
    meshes[4] = GridMesh::CastFrom(seams.x);
    meshes[5] = GridMesh::CastFrom(halfSeams.x);
}

void DrawView::StoreResolution(u32 value) {
    s_Resolution = value;
}

void DrawView::UpdateOrigin(const Scene& scene, const f32 eye[3]) {
    const f32 dx = last_eye[0] - eye[0];
    const f32 dy = last_eye[1] - eye[1];
    const f32 dz = last_eye[2] - eye[2];
    f32 movedSq = nn::util::math::fma(dx, dx, dz * dz);
    if (params.mode_3d != 0 || level_base != 0) movedSq = nn::util::math::fma(dz, dz, nn::util::math::fma(dx, dx, dy * dy));

    const f32 size = scene.world_scale * scene.root_size;
    const f32 x = scene.world_scale * scene.root_x + scene.offset_x;
    const f32 z = scene.world_scale * scene.root_z + scene.offset_z;
    const bool rootMoved = root_size != size || nn::util::math::fma(root_x - x, root_x - x, (root_z - z) * (root_z - z)) > kRefreshDistanceSq;
    const bool changed = rootMoved || NN_UTIL_HAS_ANY(flags, DrawViewFlag::ForceOrigin);

    root_size = size;
    root_x = x;
    root_z = z;
    flags = flags & ~DrawViewFlag::OriginChanged;
    if (changed) flags = flags | DrawViewFlag::OriginChanged;
    if (movedSq > kRefreshDistanceSq) {
        last_eye[0] = eye[0];
        last_eye[1] = eye[1];
        last_eye[2] = eye[2];
        flags = flags | DrawViewFlag::RangesSet;
    }
    params.height_lo = scene.height_lo;
    params.height_hi = scene.height_hi;
}

void DrawView::ResetStages() {
    for (void* stage : stages) static_cast<StageHeader*>(stage)->Reset();
}

void DrawView::Reset(Scene& scene) {
    flags = flags & ~DrawViewFlag::Reset;
    residency->ReleaseAll(scene);
    mutex.Lock();
    ResetStages();
    if (height_queries != nullptr) height_queries->count = 0;
    mutex.Unlock();
    last_eye[0] = kFarEye;
    last_eye[1] = kFarEye;
    last_eye[2] = kFarEye;
}

void DrawView::Refresh(Scene& scene, const f32 eye[3], bool reset) {
    constexpr DrawViewFlag kRangeFlags = DrawViewFlag::RangesDirty | DrawViewFlag::OriginChanged;
    UpdateOrigin(scene, eye);
    if (reset) {
        Reset(scene);
        flags = flags | DrawViewFlag::RangesSet;
    }

    if (reset || NN_UTIL_HAS_ANY(flags, kRangeFlags)) {
        f32 ratios[32];
        LodRatios(ratios, lod_split, 0.5f);
        LodRangesScale(&ranges, ratios, 1.0f);
        for (void* stage : stages) LodRangesScale(GroundStage::GetStageRanges(stage), ratios, stage_range_scale);
    }
    if (reset || NN_UTIL_HAS_ANY(flags, kRangeFlags | DrawViewFlag::RangesSet)) residency->Update(scene, eye, true);
    if (reset || NN_UTIL_HAS_ANY(flags, kRangeFlags)) SelectViewMeshes();
}

bool DrawView::Update(f32 rangeScale, Scene& scene, const f32 eye[3]) {
    DrawViewFlag before = flags;
    if (stage_range_scale != rangeScale) {
        before = before | DrawViewFlag::RangesDirty;
        stage_range_scale = rangeScale;
        flags = before;
    }

    const bool isStreaming = (scene.flags & static_cast<u32>(SceneFlag::kResident)) != 0;
    if (isStreaming) {
        Refresh(scene, eye, NN_UTIL_HAS_ANY(before, DrawViewFlag::Reset));
    } else if (NN_UTIL_HAS_ANY(before, DrawViewFlag::Reset)) {
        Reset(scene);
    }

    flags = flags ^ DrawViewFlag::FrameParity;
    mutex.Lock();
    ResetStages();
    mutex.Unlock();

    const System& system = System::GetInstance();
    constexpr u32 kSceneDraw = static_cast<u32>(SceneFlag::kResident) | static_cast<u32>(SceneFlag::kDraw);
    if (NN_UTIL_HAS_ALL(system.flags, SystemFlag::Draw) && system.draw_off == 0 &&
        (scene.flags & kSceneDraw) == kSceneDraw) {
        Select(&scene, eye);
        tile_count = 0;
        for (void* stage : stages) {
            const u32 first = tile_count;
            tile_count += static_cast<StageHeader*>(stage)->WriteTiles(&tiles[first < kTileCount ? first : 0], kTileCount - first);
        }
    }

    bool changed = NN_UTIL_HAS_ANY(before, DrawViewFlag::Changed);
    if (isStreaming) {
        changed = changed || NN_UTIL_HAS_ANY(flags, DrawViewFlag::RangesDirty);
        flags = flags & ~(DrawViewFlag::RangesDirty | DrawViewFlag::RangesSet);
    }
    return changed;
}

void Scene::UpdateView(f32 rangeScale, u32 viewIndex, u32 changeMask) {
    constexpr u32 kUpdate = static_cast<u32>(SceneFlag::kCreated) | static_cast<u32>(SceneFlag::kStreaming);
    if ((flags & kUpdate) != kUpdate || root == nullptr) return;

    nn::os::AcquireReadLock(&views_lock);
    DrawViewEntry& entry = views.get(static_cast<s32>(viewIndex));
    nn::os::LockMutex(&entry.mutex);

    entry.visible = entry.enabled;
    if ((entry.change_mask & changeMask) != 0) {
        if (entry.eye_changed == 1) entry.update_request = 1;
        if (nn::util::math::abs(entry.range_scale - rangeScale) > kRangeScaleStep) {
            entry.update_request = 1;
            entry.range_scale = rangeScale;
        }
    }
    if (NN_UTIL_HAS_ANY(entry.view->flags, DrawViewFlag::ForceUpdate | DrawViewFlag::ForceOrigin)) entry.update_request = 1;

    if (entry.enabled != 0) {
        // A request is taken (it stays when the scene asks for an update every frame).
        u32 expected = 1;
        const u32 next = (flags & static_cast<u32>(SceneFlag::kUpdateAlways)) != 0 ? 1 : 0;
        const bool requested = nn::os::AtomicRef<u32>(entry.update_request).compare_exchange_strong(expected, next);
        if (requested || NN_UTIL_HAS_ALL(System::GetInstance().flags, SystemFlag::UpdateViews)) {
            entry.eye[0] = entry.next_eye[0];
            entry.eye[1] = entry.next_eye[1];
            entry.eye[2] = entry.next_eye[2];
            entry.frames_since_update = 0;
            entry.eye_changed = 0;
            if (entry.view->Update(entry.range_scale, *this, entry.eye)) {
                for (DrawViewEntry& other : views) other.block_dirty = 1;
            }
        }
    }
    nn::os::UnlockMutex(&entry.mutex);
    nn::os::ReleaseReadLock(&views_lock);
}

void Scene::ResetViews(bool locked) {
    if (locked) nn::os::AcquireReadLock(&views_lock);
    if (slots_changed == 1) {
        SortNodeResources(root, descriptors);
        slots_changed = 0;
    }
    for (DrawViewEntry& entry : views) {
        if (locked) nn::os::LockMutex(&entry.mutex);
        entry.view->Reset(*this);
        if (locked) nn::os::UnlockMutex(&entry.mutex);
    }
    if (locked) nn::os::ReleaseReadLock(&views_lock);
}

void Scene::ResetHiddenViews() {
    if ((flags & static_cast<u32>(SceneFlag::kCreated)) == 0) return;
    nn::os::AcquireReadLock(&views_lock);
    for (s32 i = 0; i < views.size(); i++) {
        DrawViewEntry& entry = views[i];
        if ((entry.visible & 1) != 0 || (entry.keep & 1) != 0) continue;
        nn::os::LockMutex(&entry.mutex);
        entry.view->Reset(*this);
        nn::os::UnlockMutex(&entry.mutex);
    }
    nn::os::ReleaseReadLock(&views_lock);

    flags &= ~static_cast<u32>(SceneFlag::kResetPending);
    nn::os::AcquireReadLock(&views_lock);
    StreamRefresh(false, true);
    nn::os::ReleaseReadLock(&views_lock);
}

void Scene::SelectViewDescriptors() {
    for (DrawViewEntry& entry : views) {
        entry.view->residency->ReleaseAll(*this);
        entry.view->residency->SelectDescriptors(*this);
    }
    for (DrawViewEntry& entry : views) {
        entry.view->last_eye[0] = kFarEye;
        entry.view->last_eye[1] = kFarEye;
        entry.view->last_eye[2] = kFarEye;
    }
}

}  // namespace tera
