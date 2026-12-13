#include "agl/agl_DrawContext.h"
#include "engine/engine_Calls.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"
#include "tera/tera_Node.h"

#include <bit>
#include <cstdio>
#include <cstdlib>

#include "tera/tera_Height.h"

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Hash.h"
#include "nn/util/util_Memory.h"
#include "sead/sead_SafeString.h"
#include "nn/util/util_BitUtil.h"

extern "C" tera::Descriptor hr_pTerrainDescriptor;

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
constexpr u32 kPageRecords = 0x80;

Heap* ThreadOrOverride(HeapManager* mgr, Heap* overrideHeap) {
    if (overrideHeap != nullptr) return overrideHeap;
    const ThreadHeapState* state = reinterpret_cast<const ThreadHeapState*>(Thread::GetTlsValue(HeapManager::GetTlsSlot()));
    if (state == nullptr) return mgr->root_heap;
    return state->current_heap;
}

/// Memory for a list's items, then their pointer table
void ListCreate(WorkList* list, s32 capacity) {
    if (capacity < 1) return;
    auto* block = static_cast<u8*>(std::malloc(static_cast<u64>(capacity) * kItemSlotBytes));
    WorkItem* items = reinterpret_cast<WorkItem*>(block);
    list->setBuffer(capacity, reinterpret_cast<WorkItem**>(items + static_cast<u32>(capacity)), items);
}

void ListDestroy(WorkList* list) {
    if (list->mPtrs.data() != nullptr) std::free(list->mFreeList.mWork);
    delete list;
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
        const u32 n = nn::util::Min<u32>(static_cast<u32>(len), 10u);
        for (u32 i = 0; i < n; i++) name[i] = static_cast<u8>(src[i]);
        name[n] = 0;
        node->name_length = static_cast<u8>(n);
    }
    node->name_hash = nn::util::CalculateCrc32(name, node->name_length);
    return 1;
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

    c.max_level = nn::util::Min<s32>(scene->max_level, view->params.min_level_cap);
    c.min_size = view->ranges.leaf_size;
    c.ranges = view->ranges.levels;
    c.descriptor = d;
    c.height_lo = view->params.height_lo;
    c.height_hi = view->params.height_hi;
    c.eye[0] = eye[0];
    c.eye[1] = eye[1];
    c.eye[2] = eye[2];
    c.span = view->params.child_ascend;
    c.span_second = static_cast<s8>(nn::util::Min(static_cast<u8>(view->params.child_ascend_second), static_cast<u8>(view->params.child_ascend)));
    c.unk_3c = nn::util::Max(view->level_offset, -1) + 1;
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
    ResidencyMark(view->root_size, &c, root, centre, -(nn::util::Max(view->level_offset, -1) + 1));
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
        const f32 ylo = nn::util::math::fma(range, t0, lo);
        const f32 yhi = nn::util::math::fma(range, t1, lo);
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
            const f32 dist = nn::util::Sqrt(nn::util::math::fma(dz, dz, nn::util::math::fma(dx, dx, dy * dy))) + ctx->distance_bias;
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
    e->gpu_align = 0;
    e->gpu_size = 0;
    e->cpu_align = 0;
    e->cpu_size = 0;
    e->extra_align = 0;
    e->extra_size = 0;
    e->unk_28 = 0;
    e->unk_30 = 0;
    e->unk_34 = 0;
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
    nn::util::FillMemory(e->type_buffer, 0, sizeof(e->type_buffer));
    e->path.Init();
    list->items.pushBack(e);
    return e;
}

void* Heap::AllocFor(Heap* heap, u64 size, u64 align) {
    HeapManager* mgr = HeapManager::GetInstance();
    if (mgr == nullptr) return AlignedAlloc(align, size);
    Heap* h = ThreadOrOverride(mgr, heap);
    return h == nullptr ? nullptr : h->Alloc(size, align);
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
    node->resources = static_cast<const void**>(Heap::AllocFor(heap, bytes, 8));
    u32 bits = node->resource_mask;
    u32 k = 0;
    for (u32 s = 0; bits != 0; s++, bits >>= 1) {
        if ((bits & 1u) != 0) node->resources[k++] = bySlot[s];
    }
    node->resources[present] = nullptr;
}

// ---- Work Heap ----

// (from the thread's heap in the game, and given back before the tile choice returns)
WorkParts GroundWorkCreate(GroundStage* stage) {
    const s32 capacity = stage->record_pool.size();
    const u32 pageCount = nn::util::Max(((static_cast<u32>(capacity) + 0x7fu) >> 6) & 0x3fffffeu, kBucketCount);

    auto* store = new BucketStore{};
    store->buckets.setBuffer(static_cast<s32>(kBucketCount), new Bucket[kBucketCount]);
    for (Bucket& bucket : store->buckets) {
        bucket.pages[0] = nullptr;
        bucket.page_index = -1;
        bucket.page_count = 0;
    }
    store->pages.setBuffer(static_cast<s32>(pageCount), new Record*[pageCount * kPageRecords]);
    store->pool = store;

    auto* first = new WorkList;
    auto* second = new WorkList;
    for (WorkList* list : {first, second}) {
        list->reset();
        ListCreate(list, capacity);
    }
    return WorkParts{store, {first, second}};
}

void GroundWorkDestroy(WorkParts work) {
    ListDestroy(work.lists[1]);
    ListDestroy(work.lists[0]);
    delete[] work.buckets->pages.data();
    delete[] work.buckets->buckets.data();
    delete work.buckets;
}

namespace {

void InvalidatePoolRange(agl::detail::MemoryPool* pool, u64 offset, u64 size) {
    if (pool == nullptr || (pool->GetNvnFlags() & nn::gfx::MemoryPoolProperty_CpuCached) == 0) return;
    const u64 alignedLo = nn::util::AlignDown(offset, 0x40);
    const u64 alignedHi = nn::util::AlignUp(offset + size, 0x40);
    agl::detail::InvalidateMappedRange(pool, static_cast<s64>(alignedLo), static_cast<s64>(alignedHi - alignedLo));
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
    // (the game's, unless one is set)
    if (t_defaultDescriptor != nullptr) return t_defaultDescriptor;
    return &hr_pTerrainDescriptor;
}

void Descriptor::SetDefault(Descriptor* desc) {
    t_defaultDescriptor = desc;
}

__attribute__((weak)) u64 Thread::GetTlsValue(u32) {   // DEVIATION(tera-weak-defaults)
    return 0;
}

__attribute__((weak)) void* Heap::Alloc(u64 size, u64 align) {   // DEVIATION(tera-weak-defaults)
    return AlignedAlloc(align, size);
}

__attribute__((weak)) void* Heap::AlignedAlloc(u64 align, u64 size) {   // DEVIATION(tera-weak-defaults)
    const u64 a = align > 16u ? align : 16u;
    const u64 s = nn::util::AlignUp(size, a);
    return std::aligned_alloc(a, s);
}

__attribute__((weak)) HeapManager* HeapManager::GetInstance() {   // DEVIATION(tera-weak-defaults)
    return &g_defaultHeapManager;
}

__attribute__((weak)) u32 HeapManager::GetTlsSlot() {   // DEVIATION(tera-weak-defaults)
    return 0;
}


}  // namespace tera
