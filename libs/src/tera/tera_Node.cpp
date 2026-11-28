#include "tera/tera_Node.h"

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Memory.h"

namespace tera {
namespace {

template <typename T>
T ReadAt(const u8* p, u32 off) {
    T v;
    nn::util::CopyMemory(&v, p + off, sizeof(T));
    return v;
}

template <typename T>
void WriteAt(u8* p, u32 off, T v) {
    nn::util::CopyMemory(p + off, &v, sizeof(T));
}

u32 PopCount32(u32 v) {
    v = v - ((v >> 1) & 0x55555555u);
    v = (v & 0x33333333u) + ((v >> 2) & 0x33333333u);
    v = (v + (v >> 4)) & 0x0f0f0f0fu;
    return (v * 0x01010101u) >> 24;
}

constexpr u32 kVRootX = 0x00;
constexpr u32 kVRootSize = 0x08;
constexpr u32 kVHeights = 0x2c;
constexpr u32 kVSpan = 0x34;
constexpr u32 kVSpanSecond = 0x35;
constexpr u32 kVMaxLevel = 0x36;
constexpr u32 kVVertical = 0x3a;
constexpr u32 kVLevelOffset = 0x40;
constexpr u32 kVMinSize = 0x48;
constexpr u32 kVRanges = 0x4c;
constexpr u32 kVDistanceBias = 0xcc;
constexpr u32 kVDescriptorId = 0xe8;
constexpr u32 kMinSizeFloor = 0x35a00000u;

const f32* FloatAt(const f32* base, s64 bytes) {
    return reinterpret_cast<const f32*>(reinterpret_cast<uptr>(base) + static_cast<u64>(bytes));
}

const Node* Ancestor(const Node* node, u32 steps) {
    while (steps != 0) {
        node = node->parent;
        steps--;
    }
    return node;
}

void SetBit(u64* bits, u64 byteOffset, u16 id) {
    u64* w = reinterpret_cast<u64*>(reinterpret_cast<u8*>(bits) + byteOffset);
    *w = (1ull << (id & 63)) | *w;
}

constexpr u32 kBucketCount = 40;
constexpr u64 kItemSlotBytes = 0x48;
constexpr u64 kPageBytes = 0x400;

Heap* ThreadOrOverride(HeapManager* mgr, Heap* overrideHeap) {
    if (overrideHeap != nullptr) return overrideHeap;
    const u64 tls = Thread::GetTlsValue(HeapManager::GetTlsSlot());
    if (tls == 0) return mgr->root_heap;
    return *reinterpret_cast<Heap**>(tls + 0x88);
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
    WorkItem* items = reinterpret_cast<WorkItem*>(block);
    list->free_head = items;
    const u32 last = static_cast<u32>(cap) - 1u;
    for (u32 i = 0; i < last; i++) {
        items[i].node = reinterpret_cast<Node*>(&items[i + 1]);
    }
    const u32 lastWords = last << 3;
    Node* const nullNode = nullptr;
    nn::util::CopyMemory(block + static_cast<u64>(lastWords) * 8u, &nullNode, sizeof(nullNode));
    nn::util::CopyMemory(list->unk_18, &block, sizeof(block));
    const uptr pointers = reinterpret_cast<uptr>(block) + static_cast<u64>(static_cast<u32>(cap)) * 0x40u;
    if (pointers == 0) return;
    list->items = reinterpret_cast<WorkItem**>(pointers);
    list->count = 0;
    list->capacity = cap;
}

void ListZero(WorkList* list) {
    list->free_head = nullptr;
    nn::util::FillMemory(list->unk_18, 0, sizeof(list->unk_18));
    list->count = 0;
    list->capacity = 0;
    list->items = nullptr;
}

void ListRelease(WorkList* list, Heap* h) {
    if (list->items == nullptr) return;
    if (list->count >= 1) {
        WorkItem* head = list->free_head;
        for (s64 i = 0; i < static_cast<s64>(list->count); i++) {
            WorkItem* item = list->items[i];
            item->node = reinterpret_cast<Node*>(head);
            list->free_head = item;
            head = item;
        }
    }
    void* block;
    nn::util::CopyMemory(&block, list->unk_18, sizeof(block));
    list->count = 0;
    Heap::Free(block, h);
    nn::util::FillMemory(list->unk_18, 0, sizeof(list->unk_18));
    list->free_head = nullptr;
    list->items = nullptr;
    list->capacity = 0;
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
        const u32 count = static_cast<u32>(scene->node_count);
        scene->node_table[count > id ? id : 0] = node;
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
        nn::util::CopyMemory(scene->level_ends, ends, sizeof(ends));
    }

    const s32 count = scene->node_count;
    scene->max_level = static_cast<u8>(topLevel);
    if (count >= 1) {
        for (u64 k = 0; k != static_cast<u64>(static_cast<u32>(count)); k++) {
            scene->node_table[k] = nullptr;
        }
    }
    if (scene->root != nullptr) NodeTableFill(scene, scene->root);

    scene->list_count = 0;
    u32 l = scene->max_level;
    if (scene->level_ends[l] != 0) {
        s32 w = 0;
        u64 k = 0;
        do {
            if (w < scene->list_capacity) {
                const u64 idx = k < static_cast<u32>(scene->node_count) ? k : 0;
                Node* node = scene->node_table[idx];
                scene->list[w] = node;
                w = static_cast<s32>(static_cast<u32>(scene->list_count) + 1u);
                scene->list_count = w;
                l = scene->max_level;
            }
            k++;
        } while (k < scene->level_ends[l]);
    }

    NodeHeapSort(scene->list_count, scene->list, NodeSerialCompare);
    if ((scene->RequestLevels(scene->request_levels, 1) & 1u) != 0) {
        scene->StreamRefresh(0, 1);
    }

    void** views = scene->views;
    if (views == nullptr) return;
    const auto has = [](void* v) {
        if (v == nullptr) return false;
        u64 q;
        nn::util::CopyMemory(&q, static_cast<u8*>(v) + 0x10, 8);
        return q != 0;
    };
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
        const u32 n = static_cast<u32>(len) < 10u ? static_cast<u32>(len) : 10u;
        nn::util::CopyMemory(name, src, n);
        name[n] = 0;
        node->name_length = static_cast<u8>(n);
        crc = 0xffffffffu;
        const u8* p = name;
        if (static_cast<u32>(len) >= 8u) {
            u64 q;
            nn::util::CopyMemory(&q, p, 8);
            crc = Crc32Step(crc, q, 64);
            p = name + static_cast<u64>((n >> 3) - 1u) * 8 + 8;
        }
        if (n & 4u) {
            u32 w;
            nn::util::CopyMemory(&w, p, 4);
            p += 4;
            crc = Crc32Step(crc, w, 32);
        }
        if (n & 2u) {
            u16 h;
            nn::util::CopyMemory(&h, p, 2);
            p += 2;
            crc = Crc32Step(crc, h, 16);
        }
        if (n & 1u) crc = Crc32Step(crc, *p, 8);
    }
    node->name_hash = ~crc;
    return 1;
}

// ---- Node Residency ----

ResidencyContext ResidencyBuildContext(const u8* view, u64* bits, const Scene* scene, const f32 eye[3]) {
    ResidencyContext c;
    nn::util::FillMemory(&c, 0, sizeof(c));
    c.bits = bits;

    const Descriptor* d = Descriptor::Default();
    const s64 count = scene->descriptor_count;
    if (static_cast<u32>(count) != 0) {
        Descriptor* const* p = scene->descriptors;
        const u8 want = view[kVDescriptorId];
        u64 left = static_cast<u64>(count) << 3;
        for (;;) {
            const Descriptor* e = *p++;
            if (e->id == want) {
                d = e;
                break;
            }
            left -= 8;
            if (left == 0) break;
        }
    }

    const s32 levelCap = static_cast<s8>(view[kVMaxLevel]);
    const s32 sceneLevels = scene->max_level;
    c.max_level = sceneLevels < levelCap ? sceneLevels : levelCap;
    c.min_size = ReadAt<f32>(view, kVMinSize);
    c.ranges = reinterpret_cast<const f32*>(view + kVRanges);
    c.descriptor = d;
    c.height_lo = ReadAt<f32>(view, kVHeights);
    c.height_hi = ReadAt<f32>(view, kVHeights + 4);
    nn::util::CopyMemory(c.eye, eye, 12);
    const u8 b34 = view[kVSpan];
    c.span = static_cast<s8>(b34);
    const u8 b35 = view[kVSpanSecond];
    c.span_second = static_cast<s8>(b35 < b34 ? b35 : b34);
    s32 v40 = ReadAt<s32>(view, kVLevelOffset);
    v40 = v40 > -1 ? v40 : -1;
    c.unk_3c = static_cast<s32>(static_cast<u32>(v40) + 1u);
    c.distance_bias = ReadAt<f32>(view, kVDistanceBias);
    c.vertical_clamp = view[kVVertical];
    const f32 floorVal = __builtin_bit_cast(f32, kMinSizeFloor);
    if (c.min_size <= floorVal) c.min_size = floorVal;
    return c;
}

void ResidencyFill(const u8* view, u64* bits, const Scene* scene, const f32 eye[3]) {
    const ResidencyContext c = ResidencyBuildContext(view, bits, scene, eye);
    const Node* root = scene->root;
    if (root == nullptr) return;
    s32 v40 = ReadAt<s32>(view, kVLevelOffset);
    v40 = v40 > -1 ? v40 : -1;
    ResidencyMark(ReadAt<f32>(view, kVRootSize), &c, root, reinterpret_cast<const f32*>(view + kVRootX),
                  static_cast<s32>(~static_cast<u32>(v40)));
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
            const u32 m = PopCount32(mask & ~(0xffffffffu << (slot & 31)));
            res = node->resources[m];
        }
        const f32 lo = ctx->height_lo;
        f32 range;
        f32 t0;
        f32 t1;
        if (res != nullptr) {
            t0 = static_cast<f32>(res->height_lo) * (1.0f / 16384.0f);
            t1 = static_cast<f32>(res->height_hi) * (1.0f / 16384.0f);
            range = ctx->height_hi - lo;
        } else {
            range = ctx->height_hi - lo;
            t0 = 0.0f;
            t1 = 1.0f;
        }

        const f32 ylo = range * t0 + lo;
        const f32 yhi = range * t1 + lo;
        const f32 half = size * 0.5f;
        const f32 x0 = centre[0] - half;
        const f32 x1 = half + centre[0];
        const f32 z0 = centre[1] - half;
        const f32 z1 = half + centre[1];
        const bool xm = x0 < x1;
        const f32 minx = xm ? x0 : x1;
        const f32 maxx = xm ? x1 : x0;
        const bool ym = ylo < yhi;
        const f32 miny = ym ? ylo : yhi;
        const f32 maxy = ym ? yhi : ylo;
        const bool zm = z0 < z1;
        const f32 minz = zm ? z0 : z1;
        const f32 maxz = zm ? z1 : z0;
        const f32 ex = ctx->eye[0];
        const f32 ey = ctx->eye[1];
        const f32 ez = ctx->eye[2];
        f32 cx = ex > maxx ? maxx : ex;
        cx = ex < minx ? minx : cx;
        f32 cz = ez > maxz ? maxz : ez;
        cz = ez < minz ? minz : cz;
        f32 cy = ey;
        if (ctx->vertical_clamp == 1) {
            const f32 t = ey > maxy ? maxy : ey;
            cy = ey < miny ? miny : t;
        }

        if (size < ctx->min_size) {
            k = 0;
        } else {
            const f32 dy = ey - cy;
            const f32 dx = ex - cx;
            const f32* ranges = ctx->ranges;
            const s64 n = ctx->span;
            const u64 iz = static_cast<u32>(index);
            f32 sum = dy * dy;
            const f32 dz = ez - cz;
            sum = dx * dx + sum;
            sum = dz * dz + sum;
            const f32 dist = nn::util::Sqrt(sum) + ctx->distance_bias;
            const f32 prevEnd = *FloatAt(ranges, static_cast<s64>(iz << 3) - 4);
            if (dist > prevEnd) return;
            if (static_cast<u32>(n) == 0) {
                const f32 end = *FloatAt(ranges, static_cast<s64>(iz << 3) + 4);
                k = !(dist > end) ? 1u : 0u;
            } else {
                const f32* p = FloatAt(ranges, static_cast<s64>((static_cast<u64>(n) << 3) + (iz << 3)) - 4);
                s64 j = n;
                for (;;) {
                    const f32 e = *p;
                    p = FloatAt(p, -8);
                    if (dist < e) {
                        if (j < 0) return;
                        k = static_cast<u32>(j);
                        break;
                    }
                    j = static_cast<s64>(static_cast<u64>(j) - 1);
                    if (j == 0) {
                        k = 0;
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
    const u16 id0 = n0->id;
    SetBit(ctx->bits, (static_cast<u64>(id0) >> 2) & 0x3ff0u, id0);
    const u16 id1 = n1->id;
    SetBit(ctx->bits, ((static_cast<u32>(id1) >> 2) | 8u) & 0x3ff8u, id1);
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

u8* DescriptorGetOrAdd(DescriptorList* list, u8 kind) {
    const s32 count = list->count;
    for (s32 i = 0; i < count; i++) {
        if (list->items[i][0] == kind) return list->items[i];
    }
    if (count >= list->capacity) return nullptr;
    u8* e = list->free_list;
    if (e) nn::util::CopyMemory(&list->free_list, e, 8);
    e[1] = static_cast<u8>(count);
    WriteAt<u32>(e, 0x2, 0);
    WriteAt<u64>(e, 0xd, 0);
    WriteAt<u64>(e, 0x15, 0);
    WriteAt<u64>(e, 0x1d, 0);
    WriteAt<u64>(e, 0x25, 0);
    WriteAt<u16>(e, 0xa, 0x707);
    e[0xc] = 7;
    u32 w6 = ReadAt<u32>(e, 6);
    w6 = (w6 & 0xc0000000u) | 0x08838000u;
    WriteAt<u64>(e, 0x40, static_cast<u64>(reinterpret_cast<uptr>(e + 0x4c)));
    e[0] = kind;
    WriteAt<u64>(e, 0x2d, 0);
    WriteAt<u64>(e, 0x35, 0);
    WriteAt<u32>(e, 0x3c, 0);
    WriteAt<u32>(e, 0x48, 0x10);
    e[0x5b] = 0;
    e[0x4c] = 0;
    WriteAt<u32>(e, 0x68, 0x10);
    e[0x7b] = 0;
    e[0x6c] = 0;
    e[0x93] = 0;
    e[0x8c] = 0;
    WriteAt<u16>(e, 0x98, 0);
    WriteAt<u32>(e, 0x1a8, 0x10);
    WriteAt<u16>(e, 0x1ca, 0);
    WriteAt<u16>(e, 0x1ac, 0);
    WriteAt<u32>(e, 0x6, w6);
    WriteAt<u64>(e, 0x60, static_cast<u64>(reinterpret_cast<uptr>(e + 0x6c)));
    WriteAt<u64>(e, 0x80, static_cast<u64>(reinterpret_cast<uptr>(e + 0x8c)));
    WriteAt<u32>(e, 0x88, 8);
    WriteAt<u64>(e, 0x1a0, static_cast<u64>(reinterpret_cast<uptr>(e + 0x1ac)));
    nn::util::FillMemory(e + 0xa0, 0, 0x100);
    if (list->count < list->capacity) {
        list->items[list->count] = e;
        list->count = list->count + 1;
    }
    return e;
}

void NodeResourceSlots::SetResources(const void* const* srcResources, u32 n, const DescriptorList* list, Heap* heap) {
    const void* bySlot[32] = {};
    for (u32 i = 0; i != n; i++) {
        const void* r = srcResources[i];
        if (!r) continue;
        u8 kind;
        nn::util::CopyMemory(&kind, static_cast<const u8*>(r) + 0x10, 1);
        s32 slot = -1;
        const s32 count = list->count;
        for (s32 j = 0; j < count; j++) {
            if (list->items[j][0] == kind) {
                slot = j;
                break;
            }
        }
        if (slot >= 0) bySlot[slot & 31] = r;
        resource_mask |= 1u << (static_cast<u32>(slot) & 31u);
    }
    const u32 present = PopCount32(resource_mask);
    const u64 bytes = static_cast<u64>(present) * 8u + 8u;
    const void** arr = static_cast<const void**>(heap != nullptr ? heap->Alloc(bytes, 8) : Heap::AlignedAlloc(8, bytes));
    resources = arr;
    u32 bits = resource_mask;
    u32 k = 0;
    for (u32 s = 0; bits != 0; s++, bits >>= 1) {
        if (bits & 1u) resources[k++] = bySlot[s];
    }
    resources[present] = nullptr;
}

void NodeResourcesSet(NodeResourceSlots* node, const void* const* resources, u32 n, const DescriptorList* list,
                      Heap* heap) {
    node->SetResources(resources, n, list, heap);
}

// ---- Work Heap ----

WorkParts GroundWorkCreate(GroundStage* stage) {
    Heap* const overrideHeap = Heap::GetOverride();
    const s32 cap = static_cast<s32>(stage->pool.capacity);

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
    store->page_capacity = 0;
    store->bucket_count = 0;
    store->buckets = nullptr;
    store->pages = nullptr;
    store->pool = nullptr;
    store->pages_used = 0;

    bool skipped;
    auto* buckets = static_cast<Bucket*>(AllocChecked(overrideHeap, 0x2940, &skipped));
    if (!skipped && buckets != nullptr) {
        for (u32 b = 0; b < kBucketCount; b++) {
            buckets[b].pages[0] = nullptr;
            buckets[b].page_index = -1;
            buckets[b].page_count = 0;
        }
        store->bucket_count = kBucketCount;
        store->buckets = buckets;
    }

    u32 pagesN = ((static_cast<u32>(cap) + 0x7fu) >> 6) & 0x3fffffeu;
    pagesN = pagesN > kBucketCount ? pagesN : kBucketCount;
    void* pages = AllocChecked(overrideHeap, static_cast<u64>(pagesN) * kPageBytes, &skipped);
    if (skipped) {
        store->pool = store;
        store->allocator = nullptr;
    } else {
        if (pages != nullptr) {
            store->page_capacity = pagesN;
            store->pages = static_cast<Record**>(pages);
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
    if (store->pages != nullptr) {
        Heap::Free(store->pages, static_cast<Heap*>(store->allocator));
        store->pages = nullptr;
        store->page_capacity = 0;
    }
    if (store->buckets != nullptr) {
        Heap::Free(store->buckets, static_cast<Heap*>(store->allocator));
        store->buckets = nullptr;
        store->bucket_count = 0;
    }
    Heap::FreeObject(h, store);
}

}  // namespace tera
