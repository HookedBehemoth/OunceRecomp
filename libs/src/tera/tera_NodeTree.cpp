#include <bit>

#include "nn/util/util_Math.h"
#include "tera/tera_Node.h"

namespace tera {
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

Node* NewNode(sead::Heap* heap) {
    Node* node = static_cast<Node*>(agl::detail::AllocHeapMemory(heap, sizeof(Node), alignof(Node)));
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

Node* CreateNode(Scene* scene, sead::Heap* heap, Node* parent, s32 childIndex, u8 level) {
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
    const f32 snapped = nn::util::math::abs(position) <= kSnapEpsilon ? 0.0f : position;
    return size * 0.5f + size * nn::util::math::floor(snapped / size);
}

/// The tree's root with the position in it: a new root is made over the old one, towards the position, until it is.
void GrowToHold(Scene* scene, sead::Heap* heap, const nn::util::Float2& point) {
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

Node* SceneGetOrCreateNode(Scene* scene, sead::Heap* heap, const nn::util::Float2& position, f32 size) {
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

Node* Scene::FindNodeBySerial(u32 value) {
    constexpr u32 kSerialMask = 0x3fffffff;
    if (list.empty()) {
        for (Node* node : node_table) {
            if ((node->serial & kSerialMask) == value) return node;
        }
        return nullptr;
    }
    // (sorted by serial)
    s32 first = 0;
    s32 last = list.size() - 1;
    while (first < last) {
        const s32 middle = (first + last) / 2;
        const u32 serialThere = list.at(middle)->serial & kSerialMask;
        if (serialThere == value) return list.at(middle);
        if (serialThere < value) {
            first = middle + 1;
        } else {
            last = middle - 1;
        }
    }
    Node* node = list.at(first);
    return (node->serial & kSerialMask) == value ? node : nullptr;
}

}  // namespace tera
