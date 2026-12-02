#include "tera/tera_Node.h"

#include <algorithm>

#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "tera/tera_Height.h"

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Hash.h"
#include "nn/util/util_Memory.h"
#include "sead/sead_SafeString.h"

namespace tera {
namespace {

constexpr f32 kMinSizeFloor = 1.25f / 1048576.0f;

const Node* Ancestor(const Node* node, u32 steps) {
    while (steps != 0) {
        node = node->parent;
        steps--;
    }
    return node;
}

// The residency bitset interleaves its two sets per 64 nodes (ResidencyBitset).
void MarkResident(u64* bits, u16 id, u32 set) {
    bits[(id >> 6) * 2 + set] |= 1ull << (id & 63u);
}

constexpr u32 kBucketCount = 40;
constexpr u64 kItemSlotBytes = 0x48;
constexpr u64 kPageBytes = 0x400;

Heap* ThreadOrOverride(HeapManager* mgr, Heap* overrideHeap) {
    if (overrideHeap != nullptr) return overrideHeap;
    const ThreadHeapState* state = reinterpret_cast<const ThreadHeapState*>(Thread::GetTlsValue(HeapManager::GetTlsSlot()));
    if (state == nullptr) return mgr->root_heap;
    return state->current_heap;
}

void* AllocChecked(Heap* overrideHeap, u64 size, bool* skipped) {
    *skipped = false;
    HeapManager* mgr = HeapManager::GetInstance();
    if (mgr == nullptr) return Heap::AlignedAlloc(8, size);
    Heap* h = ThreadOrOverride(mgr, overrideHeap);
    if (h == nullptr) {
        *skipped = true;
        return nullptr;
    }
    return h->Alloc(size, 8);
}

void ListItemsInit(WorkList* list, u8* block, s32 cap) {
    if (block == nullptr) return;
    // (the items, then their pointer table)
    WorkItem* items = reinterpret_cast<WorkItem*>(block);
    list->setBuffer(cap, reinterpret_cast<WorkItem**>(items + static_cast<u32>(cap)), items);
}

void ListZero(WorkList* list) { list->reset(); }

void ListRelease(WorkList* list, Heap* h) {
    if (list->mPtrs.data() == nullptr) return;
    list->clear();
    Heap::Free(list->mFreeList.mWork, h);
    list->reset();
}

}  // namespace

// ---- Node Init ----

u32 NodeAttach(Node* parent, s32 index, Node* child) {
    if (child == nullptr) return 0;
    Node** slot = &parent->children[index];
    if (*slot != nullptr) return 0;
    const u32 b = child->bits;
    child->parent = parent;
    child->bits = static_cast<u8>((b & 0xffffff8fu) | ((static_cast<u32>(index) & 7u) << 4));
    *slot = child;
    return 1;
}

u32 NodeInit(Node* node, const NodeInitArgs* args) {
    Node* parent = args->parent;
    if (parent != nullptr) {
        const s64 index = args->child_index;
        Node** slot = &parent->children[index];
        if (*slot != nullptr) return 0;
        node->parent = parent;
        node->bits = static_cast<u8>((node->bits & 0xffffff8fu) | ((static_cast<u32>(index) & 7u) << 4));
        *slot = node;
    }

    char text[0x20];
    text[0x1f] = '\0';
    sead::BufferedSafeString buffer(text, sizeof(text));
    node->serial = (node->serial & 0xc0000000u) | (args->serial & 0x3fffffffu);
    u32 b = node->bits | 0xffffff80u;
    node->bits = static_cast<u8>(b);
    b = (b & 0xfffffff0u) | (args->level & 0xfu);
    node->bits = static_cast<u8>(b);

    u32 depth = 0xffffffffu;
    u32 path = 0;
    u32 shift = 0;
    for (const Node* x = node; x != nullptr; x = x->parent) {
        depth++;
        path = (((static_cast<u32>(x->bits) >> 4) & 3u) << (shift & 31)) | path;
        shift += 2;
    }

    buffer.format("%X%X%08X", args->size_lz, depth, path);
    buffer.getBuffer()[buffer.getBufferSize() - 1] = '\0';
    node->name_end = 0;
    const char* src = buffer.getBuffer();
    u8* name = reinterpret_cast<u8*>(node->name);
    if (reinterpret_cast<const u8*>(src) == name) {
        node->name_length = 0;
    } else {
        u64 len = 0;
        if (src != nullptr && src[0] != 0) {
            u64 i = 0;
            for (;;) {
                if (i == 0x400000) {
                    len = 0;
                    break;
                }
                const char c = src[1 + i];
                len = i + 1;
                i = len;
                if (c == 0) break;
            }
        }
        const u32 n = std::min<u32>(static_cast<u32>(len), 10u);
        for (u32 i = 0; i < n; i++) name[i] = static_cast<u8>(src[i]);
        name[n] = 0;
        node->name_length = static_cast<u8>(n);
    }
    node->name_hash = nn::util::CalculateCrc32(name, node->name_length);
    return 1;
}

namespace {

constexpr s32 kNoChildIndex = 4;
constexpr f32 kSnapEpsilon = 1.0f / 524288.0f;
constexpr s32 kMaxDescent = 0xffff;

// A child's centre from its parent's, in child sizes (none for a root)
constexpr nn::util::Float2 kChildOffsets[5] = {{-0.5f, -0.5f}, {0.5f, -0.5f}, {-0.5f, 0.5f}, {0.5f, 0.5f}, {0.0f, 0.0f}};

bool IsInSquare(const nn::util::Float2& point, const nn::util::Float2& centre, f32 half) {
    return centre.x - half <= point.x && point.x < centre.x + half && centre.y - half <= point.y && point.y < centre.y + half;
}

s32 ChildIndexAt(const nn::util::Float2& point, const nn::util::Float2& centre) {
    return (point.y < centre.y ? 0 : 2) + (centre.x <= point.x ? 1 : 0);
}

void AddChildOffset(nn::util::Float2& centre, f32 childSize, s32 index) {
    centre.x += childSize * kChildOffsets[index].x;
    centre.y += childSize * kChildOffsets[index].y;
}

Node* NewNode(Heap* heap) {
    bool skipped;
    Node* node = static_cast<Node*>(AllocChecked(heap, sizeof(Node), &skipped));
    node->bits = static_cast<u8>(NodeBits::kHasData) | (kNoChildIndex << static_cast<u32>(NodeBits::kChildShift));
    node->unk_01 = 0;
    node->id = 0xffff;
    node->serial = 0x3fffffff;
    node->path = 0;
    node->resource_mask = 0;
    node->resources = nullptr;
    node->parent = nullptr;
    for (Node*& child : node->children) child = nullptr;
    node->name[0] = 0;
    node->name_length = 0;
    node->name_hash = 0xffffffff;
    node->unk_50 = 0;
    return node;
}

Node* CreateNode(Scene* scene, Heap* heap, Node* parent, s32 childIndex, u8 level) {
    Node* node = NewNode(heap);
    NodeInitArgs args{};
    args.parent = parent;
    args.child_index = childIndex;
    args.size_lz = static_cast<u32>(std::countr_zero(static_cast<u32>(scene->root_size)));
    args.serial = scene->serial;
    args.level = level;
    scene->serial = scene->serial == 0x7ffffffe ? 0 : scene->serial + 1;
    NodeInit(node, &args);
    return node;
}

f32 SnappedCentre(f32 position, f32 size) {
    const f32 snapped = std::abs(position) <= kSnapEpsilon ? 0.0f : position;
    return size * 0.5f + size * std::floor(snapped / size);
}

/// The tree's root with the position in it: a new root is made over the old one, towards the position, until it is.
void GrowToHold(Scene* scene, Heap* heap, const nn::util::Float2& point) {
    Node* root = scene->root;
    while (!IsInSquare(point, {scene->root_x, scene->root_z}, scene->root_size * 0.5f)) {
        const f32 half = scene->root_size * 0.5f;
        const bool toMinusX = point.x < scene->root_x - half;
        const bool toMinusZ = point.y < scene->root_z - half;
        scene->root_x += toMinusX ? -half : half;
        scene->root_z += toMinusZ ? -half : half;
        scene->root_size += scene->root_size;
        Node* newRoot = CreateNode(scene, heap, nullptr, kNoChildIndex, 0);
        NodeAttach(newRoot, (toMinusZ ? 2 : 0) + (toMinusX ? 1 : 0), root);
        root = newRoot;
    }
    if (root != scene->root) scene->root = root;
}

}  // namespace

Node* SceneGetOrCreateNode(Scene* scene, Heap* heap, const nn::util::Float2& position, f32 size) {
    const f32 invScale = 1.0f / scene->world_scale;
    const nn::util::Float2 point = {invScale * (position.x - (scene->world_scale * scene->root_x + scene->offset_x)),
                                    invScale * (position.y - (scene->world_scale * scene->root_z + scene->offset_z))};

    if (scene->root == nullptr) {
        scene->root_size = size;
        scene->root = CreateNode(scene, heap, nullptr, kNoChildIndex, 0);
        scene->root_size = size;
        scene->root_x = SnappedCentre(point.x, size);
        scene->root_z = SnappedCentre(point.y, size);
        return scene->root;
    }

    GrowToHold(scene, heap, point);

    // The deepest node that holds the position
    Node* node = scene->root;
    nn::util::Float2 centre = {scene->root_x, scene->root_z};
    f32 nodeSize = scene->root_size;
    for (s32 i = 0; i < kMaxDescent; i++) {
        const s32 index = ChildIndexAt(point, centre);
        if (node->children[index] == nullptr) break;
        nodeSize *= 0.5f;
        AddChildOffset(centre, nodeSize, index);
        node = node->children[index];
    }

    // Its level's size: the node is the one asked for, or one above it is.
    u32 level = node->GetLevel();
    nodeSize = scene->root_size / static_cast<f32>(1u << level);
    if (nodeSize <= size) {
        do {
            nodeSize += nodeSize;
            if (size < nodeSize) return node;
            node = node->parent;
        } while (node != nullptr);
        return nullptr;
    }

    centre = {scene->root_x, scene->root_z};
    f32 childSize = nodeSize;
    for (const Node* child = node; child->parent != nullptr; child = child->parent) {
        AddChildOffset(centre, childSize, static_cast<s32>(child->GetChildIndex()));
        childSize += childSize;
    }

    // The nodes down to the size
    do {
        const s32 index = IsInSquare(point, centre, nodeSize * 0.5f) ? ChildIndexAt(point, centre) : kNoChildIndex;
        nodeSize *= 0.5f;
        level++;
        node = CreateNode(scene, heap, node, index, static_cast<u8>(level));
        AddChildOffset(centre, nodeSize, index);
    } while (size < nodeSize);
    return node;
}

// ---- Node Residency ----

ResidencyContext ResidencyBuildContext(const DrawView* view, u64* bits, const Scene* scene, const f32 eye[3]) {
    ResidencyContext c{};
    c.bits = bits;

    const Descriptor* d = Descriptor::Default();
    // (the engine's search only skips a count of 0: a negative count runs on past the array, as this walk does)
    for (const Descriptor* e : scene->descriptors) {
        if (e->id == view->descriptor_id) {
            d = e;
            break;
        }
    }

    c.max_level = std::min<s32>(scene->max_level, view->params.min_level_cap);
    c.min_size = view->ranges.leaf_size;
    c.ranges = view->ranges.levels;
    c.descriptor = d;
    c.height_lo = view->params.height_lo;
    c.height_hi = view->params.height_hi;
    c.eye[0] = eye[0];
    c.eye[1] = eye[1];
    c.eye[2] = eye[2];
    c.span = view->params.child_ascend;
    c.span_second = static_cast<s8>(std::min(static_cast<u8>(view->params.child_ascend_second), static_cast<u8>(view->params.child_ascend)));
    c.unk_3c = std::max(view->level_offset, -1) + 1;
    c.distance_bias = view->distance_bias;
    c.vertical_clamp = view->params.mode_3d;
    if (c.min_size <= kMinSizeFloor) c.min_size = kMinSizeFloor;
    return c;
}

void ResidencyFill(const DrawView* view, u64* bits, const Scene* scene, const f32 eye[3]) {
    const ResidencyContext c = ResidencyBuildContext(view, bits, scene, eye);
    const Node* root = scene->root;
    if (root == nullptr) return;
    const f32 centre[2] = {view->root_x, view->root_z};
    ResidencyMark(view->root_size, &c, root, centre, -(std::max(view->level_offset, -1) + 1));
}

void ResidencyMark(f32 size, const ResidencyContext* ctx, const Node* node, const f32 centre[2], s32 index) {
    u32 k;
    if (index < 1) {
        k = 1;
    } else {
        const u32 mask = node->resource_mask;
        const u32 slot = ctx->descriptor->slot;
        const Resource* res = nullptr;
        if (((mask >> (slot & 31)) & 1u) != 0) {
            res = node->resources[std::popcount(mask & ~(0xffffffffu << (slot & 31)))];
        }
        // The node's box: its square, between the view's heights at the node's height range (none: the whole range).
        const f32 lo = ctx->height_lo;
        const f32 range = ctx->height_hi - lo;
        const f32 t0 = res != nullptr ? static_cast<f32>(res->height_lo) / 16384.0f : 0.0f;
        const f32 t1 = res != nullptr ? static_cast<f32>(res->height_hi) / 16384.0f : 1.0f;
        const f32 ylo = range * t0 + lo;
        const f32 yhi = range * t1 + lo;
        const f32 half = size * 0.5f;
        const f32 x0 = centre[0] - half;
        const f32 x1 = centre[0] + half;
        const f32 z0 = centre[1] - half;
        const f32 z1 = centre[1] + half;
        const f32 minx = x0 < x1 ? x0 : x1;
        const f32 maxx = x0 < x1 ? x1 : x0;
        const f32 miny = ylo < yhi ? ylo : yhi;
        const f32 maxy = ylo < yhi ? yhi : ylo;
        const f32 minz = z0 < z1 ? z0 : z1;
        const f32 maxz = z0 < z1 ? z1 : z0;

        // The box's point nearest the eye (vertically only with the vertical clamp).
        const f32 ex = ctx->eye[0];
        const f32 ey = ctx->eye[1];
        const f32 ez = ctx->eye[2];
        const f32 cx = ex < minx ? minx : (ex > maxx ? maxx : ex);
        const f32 cz = ez < minz ? minz : (ez > maxz ? maxz : ez);
        const f32 cy = ctx->vertical_clamp == 1 ? (ey < miny ? miny : (ey > maxy ? maxy : ey)) : ey;

        if (size < ctx->min_size) {
            k = 0;
        } else {
            const f32 dx = ex - cx;
            const f32 dy = ey - cy;
            const f32 dz = ez - cz;
            const f32 dist = nn::util::Sqrt(dx * dx + dy * dy + dz * dz) + ctx->distance_bias;
            const LodRange* ranges = ctx->ranges;
            if (dist > ranges[index - 1].end) return;
            if (ctx->span == 0) {
                k = !(dist > ranges[index].end) ? 1u : 0u;
            } else {
                // The deepest level of the span whose range still holds the distance.
                k = 0;
                for (s32 j = ctx->span; j != 0; j--) {
                    if (dist < ranges[index + j - 1].end) {
                        if (j < 0) return;
                        k = static_cast<u32>(j);
                        break;
                    }
                }
            }
        }
    }

    const u32 level = node->bits & 0xfu;
    const u32 s = static_cast<u32>(index) - level + k;
    s32 a0 = static_cast<s32>(static_cast<u32>(ctx->span) - s);
    s32 a1 = static_cast<s32>(static_cast<u32>(ctx->span_second) - s);
    a0 = a0 < 0 ? 0 : a0;
    a1 = a1 < 0 ? 0 : a1;
    const u32 up0 = a0 < static_cast<s32>(level) ? static_cast<u32>(a0) : level;
    const Node* n0 = Ancestor(node, up0);
    const u32 up1 = static_cast<u32>(a1) < level ? static_cast<u32>(a1) : level;
    const Node* n1 = Ancestor(node, up1);
    MarkResident(ctx->bits, n0->id, 0);
    MarkResident(ctx->bits, n1->id, 1);
    if (k == 0) return;

    if (!(static_cast<u32>(ctx->max_level) > level)) return;
    const f32 h = size * 0.5f;
    const f32 m = h * -0.5f;
    const f32 cx = centre[0];
    const f32 cz = centre[1];
    f32 c[2];
    const Node* child = node->children[0] != nullptr ? node->children[0] : node;
    c[0] = m + cx;
    c[1] = m + cz;
    ResidencyMark(h, ctx, child, c, static_cast<s32>(static_cast<u32>(index) + 1u));
    const f32 p = h * 0.5f;
    child = node->children[1] != nullptr ? node->children[1] : node;
    c[0] = p + centre[0];
    c[1] = m + centre[1];
    ResidencyMark(h, ctx, child, c, static_cast<s32>(static_cast<u32>(index) + 1u));
    child = node->children[2] != nullptr ? node->children[2] : node;
    c[0] = m + centre[0];
    c[1] = p + centre[1];
    ResidencyMark(h, ctx, child, c, static_cast<s32>(static_cast<u32>(index) + 1u));
    child = node->children[3] != nullptr ? node->children[3] : node;
    c[0] = p + centre[0];
    c[1] = p + centre[1];
    ResidencyMark(h, ctx, child, c, static_cast<s32>(static_cast<u32>(index) + 1u));
}

// ---- Resource Slots ----

Descriptor* DescriptorGetOrAdd(DescriptorList* list, u8 kind) {
    for (Descriptor* item : list->items) {
        if (item->id == kind) return item;
    }
    if (list->items.isFull()) return nullptr;
    const s32 count = list->items.size();
    Descriptor* e = list->free_list;
    if (e) list->free_list = *reinterpret_cast<Descriptor* const*>(e);
    e->slot = static_cast<u8>(count);
    e->texels = 0;
    e->border = 0;
    e->format = 0;
    nn::util::FillMemory(e->dependency_slots, 0, sizeof(e->dependency_slots));
    e->file_request[0] = 0;
    e->file_request[1] = 0;
    e->cpu_size = 0;
    e->gpu_size = 0;
    e->gpu_align = 0;
    e->extra_size = 0;
    nn::util::FillMemory(e->unk_28, 0, sizeof(e->unk_28));
    e->resource_type = nullptr;
    for (u8& dependencyKind : e->dependency_kinds) dependencyKind = 7;
    e->id = kind;
    e->name.Init();
    e->type_name.Init();
    e->short_name.Init();
    e->type_name_length = 0;
    e->short_name_length = 0;
    e->flags = 0x8000;
    e->load_flags = static_cast<u16>((e->load_flags & 0xc000u) | 0x0883u);
    nn::util::FillMemory(e->unk_a0, 0, sizeof(e->unk_a0));
    e->path.Init();
    list->items.pushBack(e);
    return e;
}

void NodeResourcesSet(NodeResourceSlots* node, Heap* heap, u32 n, const DescriptorList* list, ResourceSource* source) {
    const void* bySlot[32] = {};
    for (u32 i = 0; i != n; i++) {
        const void* r = source->GetResource(static_cast<s32>(i));
        if (r == nullptr) continue;
        const u8 kind = static_cast<const ResourceFileHeader*>(r)->kind;
        s32 slot = -1;
        for (s32 j = 0; j < list->items.size(); j++) {
            if (list->items[j]->id == kind) {
                slot = j;
                break;
            }
        }
        if (slot >= 0) bySlot[slot & 31] = r;
        node->resource_mask |= 1u << (static_cast<u32>(slot) & 31u);
    }
    const u32 present = static_cast<u32>(std::popcount(node->resource_mask));
    const u32 bytes = present * 8u + 8u;
    HeapManager* mgr = HeapManager::GetInstance();
    if (mgr == nullptr) {
        node->resources = static_cast<const void**>(Heap::AlignedAlloc(8, bytes));
    } else {
        Heap* h = ThreadOrOverride(mgr, heap);
        node->resources = h == nullptr ? nullptr : static_cast<const void**>(h->Alloc(bytes, 8));
    }
    u32 bits = node->resource_mask;
    u32 k = 0;
    for (u32 s = 0; bits != 0; s++, bits >>= 1) {
        if ((bits & 1u) != 0) node->resources[k++] = bySlot[s];
    }
    node->resources[present] = nullptr;
}

// ---- Work Heap ----

WorkParts GroundWorkCreate(GroundStage* stage) {
    Heap* const overrideHeap = Heap::GetOverride();
    const s32 cap = stage->record_pool.size();

    BucketStore* store;
    {
        HeapManager* mgr = HeapManager::GetInstance();
        if (mgr == nullptr) {
            store = static_cast<BucketStore*>(Heap::AlignedAlloc(8, 0x38));
        } else {
            Heap* h = ThreadOrOverride(mgr, overrideHeap);
            store = h == nullptr ? nullptr : static_cast<BucketStore*>(h->Alloc(0x38, 8));
        }
    }
    store->pages.setBuffer(0, nullptr);
    store->buckets.setBuffer(0, nullptr);
    store->pool = nullptr;
    store->pages_used = 0;

    bool skipped;
    auto* buckets = static_cast<Bucket*>(AllocChecked(overrideHeap, 0x2940, &skipped));
    if (!skipped && buckets != nullptr) {
        store->buckets.setBuffer(static_cast<s32>(kBucketCount), buckets);
        for (Bucket& bucket : store->buckets) {
            bucket.pages[0] = nullptr;
            bucket.page_index = -1;
            bucket.page_count = 0;
        }
    }

    u32 pagesN = ((static_cast<u32>(cap) + 0x7fu) >> 6) & 0x3fffffeu;
    pagesN = pagesN > kBucketCount ? pagesN : kBucketCount;
    void* pages = AllocChecked(overrideHeap, static_cast<u64>(pagesN) * kPageBytes, &skipped);
    if (skipped) {
        store->pool = store;
        store->allocator = nullptr;
    } else {
        if (pages != nullptr) {
            store->pages.setBuffer(static_cast<s32>(pagesN), static_cast<Record**>(pages));
        }
        store->pool = store;
        store->allocator = overrideHeap;
    }

    WorkList* lists[2];
    HeapManager* mgr = HeapManager::GetInstance();
    if (mgr == nullptr) {
        lists[0] = static_cast<WorkList*>(Heap::AlignedAlloc(8, 0x20));
        ListZero(lists[0]);
        lists[1] = static_cast<WorkList*>(Heap::AlignedAlloc(8, 0x20));
    } else {
        lists[0] = static_cast<WorkList*>(ThreadOrOverride(mgr, overrideHeap)->Alloc(0x20, 8));
        ListZero(lists[0]);
        mgr = HeapManager::GetInstance();
        if (mgr == nullptr) {
            lists[1] = static_cast<WorkList*>(Heap::AlignedAlloc(8, 0x20));
        } else {
            Heap* h = ThreadOrOverride(mgr, overrideHeap);
            lists[1] = h == nullptr ? nullptr : static_cast<WorkList*>(h->Alloc(0x20, 8));
        }
    }
    ListZero(lists[1]);

    if (cap >= 1) {
        const u64 bytes = static_cast<u64>(cap) * kItemSlotBytes;
        for (s32 k = 0; k < 2; k++) {
            auto* block = static_cast<u8*>(AllocChecked(overrideHeap, bytes, &skipped));
            if (!skipped) ListItemsInit(lists[k], block, cap);
        }
    }
    return WorkParts{store, {lists[0], lists[1]}};
}

void GroundWorkDestroy(GroundStage* stage, WorkParts work) {
    Heap* const h = Heap::GetOverride();
    ListRelease(work.lists[1], h);
    ListRelease(work.lists[0], h);
    Heap::FreeObject(h, work.lists[1]);
    Heap::FreeObject(h, work.lists[0]);
    BucketStore* store = work.buckets;
    if (store->pages.data() != nullptr) {
        Heap::Free(store->pages.data(), static_cast<Heap*>(store->allocator));
        store->pages.setBuffer(0, nullptr);
    }
    if (store->buckets.data() != nullptr) {
        Heap::Free(store->buckets.data(), static_cast<Heap*>(store->allocator));
        store->buckets.setBuffer(0, nullptr);
    }
    Heap::FreeObject(h, store);
}

namespace {

void InvalidatePoolRange(agl::detail::MemoryPool* pool, u64 offset, u64 size) {
    if (pool == nullptr || (pool->GetNvnFlags() & nvn::MemoryPoolFlags_CpuCached) == 0) return;
    const u64 alignedLo = offset & ~0x3full;
    const u64 alignedHi = (offset + size + 0x3full) & ~0x3full;
    tera::InvalidateMappedRange(pool, static_cast<s64>(alignedLo), static_cast<s64>(alignedHi - alignedLo));
}

}  // namespace

void Resource::InvalidateMemory() {
    InvalidatePoolRange(data->map0_pool, data->map0_offset, data->map0_size);
    InvalidatePoolRange(data->map1_pool, data->map1_offset, data->map1_size);

    u32 expected = flags;
    const u32 clearMask = ~static_cast<u32>(ResourceFlag::kInvalidate);
    while (!__atomic_compare_exchange_n(&flags, &expected, expected & clearMask, false,
                                        __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
    }
}

Resource* Node::FindResource(u8 slot) const {
    const u32 bitIndex = slot & 31u;
    if (((resource_mask >> bitIndex) & 1u) == 0) return nullptr;
    const u32 maskBelow = resource_mask & ~(0xffffffffu << bitIndex);
    return resources[static_cast<u32>(std::popcount(maskBelow))];
}

void Node::AscendUvToParent(f32& u, f32& v, f32& scale) const {
    static constexpr f32 kChildUvOrigin[4][2] = {
        {0.0f, 0.0f},
        {1.0f, 0.0f},
        {0.0f, 1.0f},
        {1.0f, 1.0f},
    };
    const u32 quadrant = (parent != nullptr) ? (GetChildIndex() & 3u) : 0u;
    scale *= 0.5f;
    u = kChildUvOrigin[quadrant][0] * 0.5f + u * 0.5f;
    v = kChildUvOrigin[quadrant][1] * 0.5f + v * 0.5f;
}

namespace {
thread_local Descriptor* t_defaultDescriptor = nullptr;
HeapManager g_defaultHeapManager{};
}  // namespace

Descriptor* Descriptor::Default() {
    return t_defaultDescriptor;
}

void Descriptor::SetDefault(Descriptor* desc) {
    t_defaultDescriptor = desc;
}

__attribute__((weak)) void InvalidateMappedRange(agl::detail::MemoryPool*, s64, s64) {}

__attribute__((weak)) u64 Thread::GetTlsValue(u32) {
    return 0;
}

__attribute__((weak)) void* Heap::Alloc(u64 size, u64 align) {
    return AlignedAlloc(align, size);
}

__attribute__((weak)) Heap* Heap::GetOverride() {
    return reinterpret_cast<Heap*>(&g_defaultHeapManager);
}

__attribute__((weak)) void* Heap::AlignedAlloc(u64 align, u64 size) {
    const u64 a = align > 16u ? align : 16u;
    const u64 s = (size + a - 1u) & ~(a - 1u);
    return std::aligned_alloc(a, s);
}

__attribute__((weak)) void Heap::FreeObject(Heap*, void* p) {
    std::free(p);
}

__attribute__((weak)) void Heap::Free(void* p, Heap*) {
    std::free(p);
}

__attribute__((weak)) HeapManager* HeapManager::GetInstance() {
    return &g_defaultHeapManager;
}

__attribute__((weak)) u32 HeapManager::GetTlsSlot() {
    return 0;
}

__attribute__((weak)) const void* ResourceSource::GetResource(s32) {
    return nullptr;
}


}  // namespace tera
