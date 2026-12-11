// The terrain scene's init: its heap, the views' entries with their blocks and residencies, the tables
#include <cstring>

#include "engine/engine_Calls.h"
#include "engine/engine_Resource.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Mutex.h"
#include "nn/util/util_MinMax.h"
#include "sead/sead_Heap.h"
#include "sead/sead_SafeString.h"
#include "tera/tera_Height.h"
#include "tera/tera_System.h"

namespace tera {
namespace {

constexpr s32 kHeapAlignment = 8;
// The scene's heap: at most this, or the larger when it is made in the load's own heap
constexpr u64 kHeapLimit = 0xa000000;
constexpr u64 kLoadHeapLimit = 0x10000000;

// A view block: 14 members at most, two copies of one element
constexpr u32 kViewBlockMembers = 14;
constexpr s32 kViewBlockCopies = 2;
constexpr s32 kViewBlockElements = 1;
// The members (a vec4 array each, std140): ten single vectors, two of 128 (the materials' values and colours), one of
// 48, then the raw extra member when the scene has one
constexpr u8 kVec4Type = 8;
constexpr u32 kVec4Words = 4;
constexpr u32 kVec4Alignment = 0x10;
constexpr u32 kSingleMembers = 10;
constexpr u32 kMaterialMembers = 2;
constexpr u32 kTileMemberCount = 0x30;
constexpr u8 kRawType = 0x14;
constexpr u32 kRawAlignment = 0x10;

// The materials the init gives defaults (the last slot is the levels' modes)
constexpr u32 kDefaultMaterials = Scene::kMaterialCount - 1;

constexpr u32 kModeAll = 3;
constexpr u32 kModeSecond = 2;
constexpr u32 kModeFirst = 1;

constexpr u32 kInitFlags = 0x11;

// The game's sizes of the objects it allocates (the mirrors hold only what libs reads)
constexpr u64 kViewSize = 0x5d0;
constexpr u64 kDirtySetSize = 0x18;

/// A view entry as the scene's inlined constructor leaves it
void ConstructEntry(DrawViewEntry& entry) {
    entry.view_block.ConstructOfGame();
    entry.update_request = 0;
    nn::os::InitializeMutex(&entry.mutex, true, 0);
}

/// The first view's block: its members, inlined as the engine declares them
void DeclareViewBlock(agl::UniformBlock& block, sead::Heap* pHeap, u64 extraSize) {
    block.DeclareOfGame(kViewBlockMembers, pHeap);
    for (u32 i = 0; i < kSingleMembers; i++) block.AddMember(1, kVec4Words, kVec4Type, kVec4Alignment);
    for (u32 i = 0; i < kMaterialMembers; i++) block.AddMember(Scene::kMaterialCount, kVec4Words, kVec4Type, kVec4Alignment);
    block.AddMember(kTileMemberCount, kVec4Words, kVec4Type, kVec4Alignment);
    // (the engine's ubo_object_add_member: a raw member's words and alignment from its bytes)
    if (extraSize != 0) block.AddMember(1, static_cast<u16>(extraSize >> 2), kRawType, kRawAlignment);
}

/// Each copy made the current one in turn and flushed; the second stays the current one
void FlushViewBlockCopies(agl::UniformBlock& block) {
    block.SetCurrentCopy(0);
    block.FlushCurrentCopy();
    block.SetCurrentCopy(1);
    block.FlushCurrentCopy();
}

}  // namespace

void Scene::Init(const SceneInitArgs& args) {
    sead::Heap* pParent = args.heap;
    const u64 limit = pParent == args.load_heap ? kLoadHeapLimit : kHeapLimit;
    const sead::SafeString name(engine::pTeraSceneHeapName);
    const u64 largest = pParent->GetMaxAllocatableSize(kHeapAlignment);
    own_heap = engine::res::MakeExpHeap(nn::util::Min(limit, largest), &name, pParent, kHeapAlignment, 1, false);
    own_heap->GetFreeSize();
    unk_2db0 = static_cast<u8>(args.unk_24);
    SetViews(args.views);

    const s32 count = args.view_count;
    if (count >= 1) {
        auto* pEntries = static_cast<DrawViewEntry*>(
            engine::heap_alloc(static_cast<u64>(count) * sizeof(DrawViewEntry), own_heap, kHeapAlignment));
        if (pEntries != nullptr) {
            for (s32 i = 0; i < count; i++) ConstructEntry(pEntries[i]);
            views.setBuffer(count, pEntries);
        }
    }
    view_block_extra = args.view_block_extra;

    // The blocks: the first view's layout, which the others share; each its two copies' memory, flushed
    for (s32 i = 0; i < views.size(); i++) {
        agl::UniformBlock& block = views[i].view_block;
        if (i == 0) {
            DeclareViewBlock(block, own_heap, view_block_extra);
        } else {
            block.ShareLayout(views[0].view_block);
        }
        block.AllocateMemoryOfGame(own_heap, kViewBlockCopies, kViewBlockElements);
        FlushViewBlockCopies(block);
    }
    own_heap->GetFreeSize();

    // The views
    for (s32 i = 0; i < views.size(); i++) {
        DrawViewEntry& entry = views[i];
        std::memset(entry.unk_00, 0, sizeof(entry.unk_00));
        auto* pView = static_cast<DrawView*>(engine::heap_alloc(kViewSize, own_heap, kHeapAlignment));
        pView->Init();
        entry.view = pView;
        const DrawView::ResidencyArgs residency = {own_heap, args.node_capacity, args.stage_makers};
        pView->InitResidency(residency);
        entry.range_scale = 1.0f;
        for (u32 k = 0; k < 3; k++) {
            entry.next_eye[k] = 0.0f;
            entry.eye[k] = 0.0f;
        }
        entry.eye_changed = 1;
        entry.enabled = 0;
        entry.visible = 0;
        entry.keep = 1;
        entry.block_dirty = 1;
        entry.occluder = nullptr;
        entry.change_mask = 0xffffffff;
        entry.frames_since_update = 0;
        nn::os::AtomicRef<u32>(entry.update_request).exchange(1);
    }
    own_heap->GetFreeSize();

    const System& system = System::GetInstance();
    for (u32 i = 0; i < kDefaultMaterials; i++) {
        MaterialParams& material = materials[i];
        material.texture_layer = i;
        material.unk_04 = system.material_default;
        material.unk_08 = system.material_default;
        material.unk_0c = 1.0f;
        material.unk_10 = 1.0f;
        material.unk_14 = 1.0f;
        material.unk_18 = 0.0f;
    }

    auto* pDirty = static_cast<DirtySet*>(engine::heap_alloc(kDirtySetSize, own_heap, kHeapAlignment));
    pDirty->bit_count = 0;
    pDirty->levels.setBuffer(0, nullptr);
    dirty_resources = pDirty;
    pDirty->Init(own_heap, static_cast<u32>(args.node_capacity) << 4);

    const s32 capacity = args.node_capacity;
    if (capacity >= 1) {
        auto** ppTable = static_cast<Node**>(
            engine::heap_alloc(static_cast<u64>(static_cast<u32>(capacity)) * sizeof(Node*), own_heap, kHeapAlignment));
        if (ppTable != nullptr) node_table.setBuffer(capacity, ppTable);
        // (the size in 32 bits here)
        auto** ppList = static_cast<Node**>(
            engine::heap_alloc(static_cast<u32>(capacity) * static_cast<u32>(sizeof(Node*)), own_heap, kHeapAlignment));
        if (ppList != nullptr) list.setBuffer(capacity, ppList);
    }
    request_levels = static_cast<u8>(args.request_levels);

    if (own_heap->IsAdjustable() && own_heap->GetParent()->IsResizable()) own_heap->Adjust();

    u32* pModes = GetLevelModes();
    for (u32 level = 0; level < kLevelModeCount; level++) {
        if (level < system.level_count_3) {
            pModes[level] = kModeAll;
        } else if (level < system.level_count_2) {
            pModes[level] = kModeSecond;
        } else {
            pModes[level] = level < system.level_count_1 ? kModeFirst : 0;
        }
    }
    flags |= kInitFlags;
}

}  // namespace tera
