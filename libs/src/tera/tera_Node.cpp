#include "tera/tera_Node.h"

#include <algorithm>

#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "tera/tera_Height.h"

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Memory.h"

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

// ---- Node IDs ----

void NodeLevels(Node* node, u32* maxLevel, u32 path) {
    for (;;) {
        u32 level = 0;
        if (node->parent != nullptr) level = (node->parent->bits + 1u) & 0xfu;
        u32 b = (node->bits & 0xfffffff0u) | level;
        node->bits = static_cast<u8>(b);
        if (*maxLevel < level) {
            *maxLevel = level;
            b = node->bits;
        }
        const u32 p = path | ((b >> 4) & 3u);
        path = p << 2;
        node->path = p;
        if (node->children[0] != nullptr) NodeLevels(node->children[0], maxLevel, path);
        if (node->children[1] != nullptr) NodeLevels(node->children[1], maxLevel, path);
        if (node->children[2] != nullptr) NodeLevels(node->children[2], maxLevel, path);
        node = node->children[3];
        if (node == nullptr) return;
    }
}

void NodeIdsAtLevel(Node* node, u32 level, u32* counter) {
    for (;;) {
        if (level == (node->bits & 0xfu)) {
            node->id = static_cast<u16>(*counter);
            *counter = *counter + 1u;
            return;
        }
        if (node->children[0] != nullptr) NodeIdsAtLevel(node->children[0], level, counter);
        if (node->children[1] != nullptr) NodeIdsAtLevel(node->children[1], level, counter);
        if (node->children[2] != nullptr) NodeIdsAtLevel(node->children[2], level, counter);
        node = node->children[3];
        if (node == nullptr) return;
    }
}

void NodeTableFill(Scene* scene, Node* node) {
    for (;;) {
        const u64 id = node->id;
        const u32 count = static_cast<u32>(scene->node_table.size());
        scene->node_table[count > id ? static_cast<s32>(id) : 0] = node;
        if (node->children[0] != nullptr) NodeTableFill(scene, node->children[0]);
        if (node->children[1] != nullptr) NodeTableFill(scene, node->children[1]);
        if (node->children[2] != nullptr) NodeTableFill(scene, node->children[2]);
        node = node->children[3];
        if (node == nullptr) return;
    }
}

s32 NodeSerialCompare(const Node* a, const Node* b) {
    const u32 x = a->serial & 0x3fffffffu;
    const u32 y = b->serial & 0x3fffffffu;
    const s32 gt = x > y ? 1 : 0;
    return x >= y ? gt : -1;
}

void NodeHeapSort(s32 count, Node** entries, s32 (*compare)(const Node*, const Node*)) {
    const s32 n = count;
    if (n < 2) return;
    Node** const a = entries - 1;
    auto at = [&](s64 i) -> Node*& { return a[i]; };
    const auto neg = [](s32 r) { return static_cast<u32>(r) >> 31; };

    s64 i = static_cast<u32>(n) >> 1;
    s32 hole;
    for (;;) {
        Node* v = at(i);
        s32 c = static_cast<s32>(static_cast<u32>(i) << 1);
        if (c > n) {
            hole = static_cast<s32>(i);
        } else {
            s32 h = static_cast<s32>(i);
            for (;;) {
                s32 pick;
                if (c >= n) {
                    pick = c;
                } else {
                    Node** p = entries + static_cast<u32>(c);
                    pick = static_cast<s32>(static_cast<u32>(c) | neg(compare(p[-1], p[0])));
                }
                if ((compare(v, at(pick)) & 0x80000000u) == 0) {
                    hole = h;
                    break;
                }
                at(h) = at(pick);
                c = static_cast<s32>(static_cast<u32>(pick) << 1);
                h = pick;
                if (!(c <= n)) {
                    hole = pick;
                    break;
                }
            }
        }
        i = i - 1;
        at(hole) = v;
        if (!(i > 0)) break;
    }

    s64 m = static_cast<u32>(n);
    Node* v = at(m);
    at(m) = entries[0];
    if (n == 2) {
        entries[0] = v;
        return;
    }
    for (;;) {
        const s64 size = m;
        m = m - 1;
        s32 h = 1;
        s32 c = 2;
        s32 pick;
        for (;;) {
            s64 ci = c;
            if (m <= static_cast<s64>(c)) {
                pick = c;
            } else {
                Node** p = entries + ci;
                pick = static_cast<s32>(static_cast<u32>(c) | neg(compare(p[-1], p[0])));
                ci = pick;
            }
            if ((compare(v, a[ci]) & 0x80000000u) == 0) {
                pick = h;
                break;
            }
            Node* moved = a[ci];
            c = static_cast<s32>(static_cast<u32>(pick) << 1);
            at(h) = moved;
            h = pick;
            if (!(size > static_cast<s64>(c))) break;
        }
        at(pick) = v;
        v = at(m);
        at(m) = entries[0];
        if (static_cast<u64>(m) <= 2) break;
    }
    entries[0] = v;
}

void SceneNodeIds(Scene* scene) {
    u32 topLevel = 0;
    if (scene->root == nullptr) {
        nn::util::FillMemory(scene->level_ends, 0, sizeof(scene->level_ends));
    } else {
        u32 maxLevel = 0;
        u32 counter = 0;
        u16 ends[16] = {};
        Node* top;
        Node* x = scene->root;
        do {
            top = x;
            x = x->parent;
        } while (x != nullptr);
        NodeLevels(top, &maxLevel, 0);
        topLevel = maxLevel;
        u32 l = 0;
        do {
            NodeIdsAtLevel(top, l, &counter);
            ends[static_cast<s32>(l)] = static_cast<u16>(counter);
            l++;
        } while (l <= topLevel);
        if (topLevel <= 0xf) {
            for (u32 k = topLevel; k < 16; k++) ends[k] = static_cast<u16>(counter);
        }
        for (u32 k = 0; k < 16; k++) scene->level_ends[k] = ends[k];
    }

    scene->max_level = static_cast<u8>(topLevel);
    for (s32 k = 0; k < scene->node_table.size(); k++) {
        scene->node_table[k] = nullptr;
    }
    if (scene->root != nullptr) NodeTableFill(scene, scene->root);

    scene->list.clear();
    u32 l = scene->max_level;
    if (scene->level_ends[l] != 0) {
        u64 k = 0;
        do {
            if (!scene->list.isFull()) {
                const s32 idx = k < static_cast<u32>(scene->node_table.size()) ? static_cast<s32>(k) : 0;
                scene->list.pushBack(scene->node_table[idx]);
                l = scene->max_level;
            }
            k++;
        } while (k < scene->level_ends[l]);
    }

    NodeHeapSort(scene->list.size(), scene->list.data(), NodeSerialCompare);
    if ((scene->RequestLevels(scene->request_levels, 1) & 1u) != 0) {
        scene->StreamRefresh(0, 1);
    }

    SceneView* const* views = scene->views;
    if (views == nullptr) return;
    const auto has = [](const SceneView* v) { return v != nullptr && v->active != nullptr; };
    if (!has(views[0]) && !has(views[1]) && !has(views[2])) return;
    const u32 n = scene->view_count;
    for (u32 i = 0; i != n; i++) scene->ViewRefresh(i, 1);
}

// ---- Node Init ----

u32 Crc32Step(u32 crc, u64 value, u32 bits) {
    for (u32 b = 0; b < bits; b++) {
        const u32 bit = (crc ^ static_cast<u32>(value >> b)) & 1u;
        crc = (crc >> 1) ^ (bit != 0 ? 0xedb88320u : 0u);
    }
    return crc;
}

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
    text[0x1f] = 0;
    text[0] = 0;
    node->serial = (node->serial & 0xc0000000u) | (args->serial & 0x3fffffffu);
    u32 b = node->bits | 0xffffff80u;
    node->bits = static_cast<u8>(b);
    b = (b & 0xfffffff0u) | (args->level & 0xfu);
    node->bits = static_cast<u8>(b);
    NameBuffer buffer{text, 0x20};

    u32 depth = 0xffffffffu;
    u32 path = 0;
    u32 shift = 0;
    for (const Node* x = node; x != nullptr; x = x->parent) {
        depth++;
        path = (((static_cast<u32>(x->bits) >> 4) & 3u) << (shift & 31)) | path;
        shift += 2;
    }

    buffer.Format("%X%X%08X", args->size_lz, depth, path);
    buffer.data[static_cast<s64>(buffer.size) - 1] = 0;
    node->name_end = 0;
    const char* src = buffer.data;
    u8* name = reinterpret_cast<u8*>(node->name);
    u32 crc;
    if (reinterpret_cast<const u8*>(src) == name) {
        node->name_length = 0;
        crc = 0xffffffffu;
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
        crc = 0xffffffffu;
        for (u32 i = 0; i < n; i++) crc = Crc32Step(crc, name[i], 8);
    }
    node->name_hash = ~crc;
    return 1;
}

// ---- Node Residency ----

ResidencyContext ResidencyBuildContext(const DrawView* view, u64* bits, const Scene* scene, const f32 eye[3]) {
    ResidencyContext c{};
    c.bits = bits;

    const Descriptor* d = Descriptor::Default();
    for (const Descriptor* e : scene->descriptors) {
        if (e->id == view->descriptor_id) {
            d = e;
            break;
        }
    }

    c.max_level = std::min<s32>(scene->max_level, view->max_level);
    c.min_size = view->ranges.leaf_size;
    c.ranges = view->ranges.levels;
    c.descriptor = d;
    c.height_lo = view->height_lo;
    c.height_hi = view->height_hi;
    c.eye[0] = eye[0];
    c.eye[1] = eye[1];
    c.eye[2] = eye[2];
    c.span = view->span;
    c.span_second = static_cast<s8>(std::min(static_cast<u8>(view->span_second), static_cast<u8>(view->span)));
    c.unk_3c = std::max(view->level_offset, -1) + 1;
    c.distance_bias = view->distance_bias;
    c.vertical_clamp = view->vertical_clamp;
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

DescriptorEntry* DescriptorGetOrAdd(DescriptorList* list, u8 kind) {
    for (DescriptorEntry* item : list->items) {
        if (item->kind == kind) return item;
    }
    if (list->items.isFull()) return nullptr;
    const s32 count = list->items.size();
    DescriptorEntry* e = list->free_list;
    if (e) list->free_list = *reinterpret_cast<DescriptorEntry* const*>(e);
    e->slot = static_cast<u8>(count);
    e->texels = 0;
    e->border = 0;
    e->format = 0;
    nn::util::FillMemory(e->unk_0d, 0, sizeof(e->unk_0d));
    e->unk_0a = 7;
    e->unk_0b = 7;
    e->unk_0c = 7;
    e->kind = kind;
    e->name.Init();
    e->type_name.Init();
    e->short_name.Init();
    e->unk_98 = 0;
    e->flags_06 = 0x8000;
    e->flags_08 = static_cast<u16>((e->flags_08 & 0xc000u) | 0x0883u);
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
            if (list->items[j]->kind == kind) {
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
    u = std::fma(kChildUvOrigin[quadrant][0], 0.5f, u * 0.5f);
    v = std::fma(kChildUvOrigin[quadrant][1], 0.5f, v * 0.5f);
}

f32 HalfToFloat(u16 half) {
    const u32 shifted = static_cast<u32>(half) << 13;
    u32 exponent = shifted & 0x0f800000u;
    u32 mantissa = shifted & 0x007fe000u;
    if (exponent == 0) {
        if (mantissa != 0) {
            const u32 lz = static_cast<u32>(std::countl_zero(mantissa));
            exponent = 0x38000009u - lz;
            mantissa = (shifted << ((23u - (lz ^ 31u)) & 31u)) & 0x7fc000u;
        }
    } else {
        exponent += 0x38000000u;
    }
    const u32 sign = (static_cast<u32>(half) & 0x8000u) << 16;
    return std::bit_cast<f32>(sign | exponent | mantissa);
}

u16 FloatToHalf(f32 value) {
    const u32 bits = std::bit_cast<u32>(value);
    const u32 absBits = bits & 0x7fffffffu;
    const u32 sign = (bits >> 16) & 0x8000u;
    if (absBits >= 0x47fff000u) {
        return static_cast<u16>(sign | 0x7fffu);
    }
    u32 mantissa;
    const u32 exp = absBits >> 23;
    if (exp < 0x71u) {
        const u32 shift = (0x71u - exp) > 0x16u ? 0x17u : (0x71u - exp);
        mantissa = ((bits & 0x7fffffu) | 0x800000u) >> shift;
    } else {
        mantissa = absBits + 0x48000000u;
    }
    mantissa += ((mantissa >> 13) & 1u) + 0xfffu;
    return static_cast<u16>(sign | ((mantissa >> 13) & 0x7fffu));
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

__attribute__((weak)) u32 MemoryPool::GetFlags() const {
    return 0;
}

__attribute__((weak)) void MemoryPool::InvalidateMappedRange(s64, s64) {}

__attribute__((weak)) u32 UniformBuffer::GetAlignment() const {
    return 0x100u;
}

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

__attribute__((weak)) u32 Scene::RequestLevels(u32, u32) {
    return 0;
}

__attribute__((weak)) void Scene::StreamRefresh(u32, u32) {}

__attribute__((weak)) void Scene::ViewRefresh(u32, u32) {}

__attribute__((weak)) const void* ResourceSource::GetResource(s32) {
    return nullptr;
}

__attribute__((weak)) void NameBuffer::Format(const char* format, u32 lz, u32 depth, u32 path) {
    if (data != nullptr && size > 0) {
        std::snprintf(data, static_cast<size_t>(size), format, lz, depth, path);
    }
}

}  // namespace tera
