#include <atomic>
#include <cmath>
#include <iterator>

#include "nn/util/util_Memory.h"
#include "tera/tera_GridMesh.h"
#include "tera/tera_GroundSelect.h"
#include "tera/tera_Height.h"
#include "tera/tera_System.h"

namespace tera {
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
    const PatchMeshes& patch = *System::GetInstance().patch_meshes;

    u32 index;
    switch (resolution) {
        case 4: index = 0; break;
        case 8: index = 1; break;
        case 16: index = 2; break;
        case 32: index = 3; break;
        case 64: index = 4; break;
        default: return;
    }
    const SeamMeshes& seams = patch.seams[index];
    const SeamMeshes& halfSeams = index == 0 ? patch.half_seams : patch.seams[index - 1];
    meshes[0] = GridMesh::CastFrom(patch.patches[index + 1]);
    meshes[1] = GridMesh::CastFrom(patch.patches[index]);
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
    f32 movedSq = std::fma(dx, dx, dz * dz);
    if (params.mode_3d != 0 || level_base != 0) movedSq = std::fma(dz, dz, std::fma(dx, dx, dy * dy));

    const f32 size = scene.world_scale * scene.root_size;
    const f32 x = scene.world_scale * scene.root_x + scene.offset_x;
    const f32 z = scene.world_scale * scene.root_z + scene.offset_z;
    const bool rootMoved = root_size != size || std::fma(root_x - x, root_x - x, (root_z - z) * (root_z - z)) > kRefreshDistanceSq;
    const bool changed = rootMoved || (flags & Flag_ForceOrigin) != 0;

    root_size = size;
    root_x = x;
    root_z = z;
    flags = static_cast<u16>(flags & ~Flag_OriginChanged);
    if (changed) flags |= Flag_OriginChanged;
    if (movedSq > kRefreshDistanceSq) {
        last_eye[0] = eye[0];
        last_eye[1] = eye[1];
        last_eye[2] = eye[2];
        flags |= Flag_RangesSet;
    }
    params.height_lo = scene.height_lo;
    params.height_hi = scene.height_hi;
}

void DrawView::ResetStages() {
    for (void* stage : stages) static_cast<StageHeader*>(stage)->Reset();
}

void DrawView::Reset(Scene& scene) {
    flags = static_cast<u16>(flags & ~Flag_Reset);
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
    constexpr u16 kRangeFlags = Flag_RangesDirty | Flag_OriginChanged;
    UpdateOrigin(scene, eye);
    if (reset) {
        Reset(scene);
        flags |= Flag_RangesSet;
    }

    if (reset || (flags & kRangeFlags) != 0) {
        f32 ratios[32];
        LodRatios(ratios, lod_split, 0.5f);
        LodRangesScale(&ranges, ratios, 1.0f);
        for (void* stage : stages) LodRangesScale(GroundStage::GetStageRanges(stage), ratios, stage_range_scale);
    }
    if (reset || (flags & (kRangeFlags | Flag_RangesSet)) != 0) residency->Update(scene, eye, true);
    if (reset || (flags & kRangeFlags) != 0) SelectViewMeshes();
}

bool DrawView::Update(f32 rangeScale, Scene& scene, const f32 eye[3]) {
    u16 before = flags;
    if (stage_range_scale != rangeScale) {
        before |= Flag_RangesDirty;
        stage_range_scale = rangeScale;
        flags = before;
    }

    const bool isStreaming = (scene.flags & static_cast<u32>(SceneFlag::kResident)) != 0;
    if (isStreaming) {
        Refresh(scene, eye, (before & Flag_Reset) != 0);
    } else if ((before & Flag_Reset) != 0) {
        Reset(scene);
    }

    flags ^= Flag_FrameParity;
    mutex.Lock();
    ResetStages();
    mutex.Unlock();

    const System& system = System::GetInstance();
    constexpr u32 kSceneDraw = static_cast<u32>(SceneFlag::kResident) | static_cast<u32>(SceneFlag::kDraw);
    if ((system.flags & System::Flag_Draw) == System::Flag_Draw && system.unk_200 == 0 &&
        (scene.flags & kSceneDraw) == kSceneDraw) {
        Select(&scene, eye);
        tile_count = 0;
        for (void* stage : stages) {
            const u32 first = tile_count;
            tile_count += static_cast<StageHeader*>(stage)->WriteTiles(&tiles[first < kTileCount ? first : 0], kTileCount - first);
        }
    }

    bool changed = (before & Flag_Changed) != 0;
    if (isStreaming) {
        changed = changed || (flags & Flag_RangesDirty) != 0;
        flags = static_cast<u16>(flags & ~(Flag_RangesDirty | Flag_RangesSet));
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
        if (std::abs(entry.range_scale - rangeScale) > kRangeScaleStep) {
            entry.update_request = 1;
            entry.range_scale = rangeScale;
        }
    }
    if ((entry.view->flags & (DrawView::Flag_ForceUpdate | DrawView::Flag_ForceOrigin)) != 0) entry.update_request = 1;

    if (entry.enabled != 0) {
        // A request is taken (it stays when the scene asks for an update every frame).
        u32 expected = 1;
        const u32 next = (flags & static_cast<u32>(SceneFlag::kUpdateAlways)) != 0 ? 1 : 0;
        const bool requested = std::atomic_ref<u32>(entry.update_request).compare_exchange_strong(expected, next);
        if (requested || (System::GetInstance().flags & System::Flag_UpdateViews) == System::Flag_UpdateViews) {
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
