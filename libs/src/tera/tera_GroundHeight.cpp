#include <atomic>

#include "nn/os/os_Mutex.h"
#include "tera/tera_Height.h"
#include "tera/tera_System.h"

namespace tera {
namespace {

constexpr u8 kHeightKind = 0;

// A child's centre from its parent's, in child sizes
constexpr nn::util::Float2 kChildOffsets[4] = {{-0.5f, -0.5f}, {0.5f, -0.5f}, {-0.5f, 0.5f}, {0.5f, 0.5f}};

bool IsInSquare(const nn::util::Float2& point, const nn::util::Float2& centre, f32 size) {
    const f32 half = size * 0.5f;
    return centre.x - half <= point.x && point.x < centre.x + half && centre.y - half <= point.y && point.y < centre.y + half;
}

u32 ChildIndexAt(const nn::util::Float2& point, const nn::util::Float2& centre) {
    return (point.y < centre.y ? 0u : 2u) + (centre.x <= point.x ? 1u : 0u);
}

// A node on the way through the tree: its place in the world
struct NodePlace {
    const Node* node;
    nn::util::Float2 centre;
    f32 size;

    void ToChild(u32 index) {
        size *= 0.5f;
        centre.x += size * kChildOffsets[index].x;
        centre.y += size * kChildOffsets[index].y;
        node = node->children[index];
    }
    void ToParent() {
        const u32 index = node->parent != nullptr ? node->GetChildIndex() & 3u : 0u;
        centre.x -= size * kChildOffsets[index].x;
        centre.y -= size * kChildOffsets[index].y;
        size += size;
        node = node->parent;
    }
};

NodePlace PlaceOf(const Scene& scene, const Node& node) {
    NodePlace place;
    place.node = &node;
    place.centre.x = scene.world_scale * scene.root_x + scene.offset_x;
    place.centre.y = scene.world_scale * scene.root_z + scene.offset_z;
    place.size = scene.world_scale * scene.root_size / static_cast<f32>(1u << node.GetLevel());

    // (the path's lowest two bits are the node's own child index)
    u32 path = node.path;
    f32 size = place.size;
    for (u32 level = node.GetLevel(); level != 0; level--) {
        place.centre.x += size * kChildOffsets[path & 3u].x;
        place.centre.y += size * kChildOffsets[path & 3u].y;
        size += size;
        path >>= 2;
    }
    return place;
}

bool IsImageFloat(const CpuImage& image, u32 level) {
    return level == 0 && kTextureFormats[image.levels[0].format].float_texels != 0;
}

/// The height the first deformed ground over the point adds.
void AddDeformableHeight(f32* height, const nn::util::Float2& point, Scene* scene, u32 imageLevel) {
    constexpr u32 kNeeded = static_cast<u32>(DeformableFlag::kActive) | static_cast<u32>(DeformableFlag::kAffectsGround);
    nn::os::LockMutex(&scene->deformables_mutex);
    for (const Deformable* deformable : scene->deformables) {
        if ((deformable->flags & kNeeded) != kNeeded || deformable->group != 0) continue;
        const f32 minX = deformable->box[0];
        const f32 minZ = deformable->box[1];
        const f32 maxX = deformable->box[2];
        const f32 maxZ = deformable->box[3];
        if (!(minX <= point.x && point.x <= maxX && minZ <= point.y && point.y <= maxZ)) continue;

        const f32 u = (point.x - minX) / (maxX - minX);
        const f32 v = (point.y - minZ) / (maxZ - minZ);
        const f32 t = SampleHeightLevel(deformable->image, imageLevel, IsImageFloat(deformable->image, imageLevel), u, v);
        *height = *height + deformable->offset_lo + t * (deformable->offset_hi - deformable->offset_lo);
        break;
    }
    nn::os::UnlockMutex(&scene->deformables_mutex);
}

}  // namespace

GroundResult FindLoadedNode(Node** outNode, nn::util::Float2* centre, f32* size, const nn::util::Float2& point,
                            Scene* scene, const Descriptor& desc, u32 maxLevel) {
    *outNode = nullptr;
    const Node* start = scene->last_node != nullptr ? scene->last_node : scene->root;
    while (start->GetLevel() > maxLevel) start = start->parent;

    // Up from the last search's node to one that holds the point
    NodePlace place = PlaceOf(*scene, *start);
    u32 levelsLeft = maxLevel - place.node->GetLevel();
    while (!IsInSquare(point, place.centre, place.size)) {
        place.ToParent();
        levelsLeft++;
        if (place.node == nullptr) {
            scene->last_node = nullptr;
            return GroundResult::kOutside;
        }
    }

    // Down to the level
    bool hasData = place.node->HasData();
    while (levelsLeft != 0) {
        const u32 index = ChildIndexAt(point, place.centre);
        if (place.node->children[index] == nullptr) break;
        place.ToChild(index);
        hasData = hasData && place.node->HasData();
        levelsLeft--;
    }
    scene->last_node = const_cast<Node*>(place.node);
    *centre = place.centre;
    *size = place.size;
    if (!hasData) return GroundResult::kNoData;

    // Up to the first node with the texture, and on to the first that has it loaded
    const Node* wanted = nullptr;
    GroundResult result = GroundResult::kNone;
    for (; place.node != nullptr; place.ToParent()) {
        if (!place.node->HasSlot(desc.slot)) continue;
        if (wanted == nullptr) wanted = place.node;
        Resource* resource = place.node->FindResource(desc.slot);
        if (resource == nullptr) continue;

        const u32 before = std::atomic_ref<u32>(resource->state).fetch_add(1);
        constexpr u32 kLoaded = static_cast<u32>(ResourceFlag::kPosted) | static_cast<u32>(ResourceFlag::kReady);
        if ((before >> 30) == 0 && (resource->flags & kLoaded) == kLoaded && resource->IsReady()) {
            *outNode = const_cast<Node*>(place.node);
            result = wanted == place.node ? GroundResult::kFound : GroundResult::kCoarse;
            break;
        }
        std::atomic_ref<u32>(resource->state).fetch_sub(1);
    }
    *centre = place.centre;
    *size = place.size;
    return result;
}

GroundResult QueryGroundHeight(f32* height, const nn::util::Float2& point, Scene* scene, u32 maxLevel, u32 imageLevel,
                               bool withMaterial, bool withDeformables) {
    if (scene == nullptr || scene->root == nullptr) return GroundResult::kNone;
    if ((System::s_pInstance->flags & System::Flag_Draw) != System::Flag_Draw) return GroundResult::kNone;

    const Descriptor& desc = *scene->FindDescriptor(kHeightKind);
    const f32 heightLo = scene->height_lo;
    const f32 heightHi = scene->height_hi;
    Node* node;
    nn::util::Float2 centre;
    f32 size;
    GroundResult result = FindLoadedNode(&node, &centre, &size, point, scene, desc, maxLevel);

    if (result == GroundResult::kCoarse || result == GroundResult::kFound) {
        Resource* resource = node->FindResource(desc.slot);
        if (resource->NeedsInvalidate()) resource->InvalidateMemory();
        const CpuImage& image = resource->data->height_image;
        const f32 u = (1.0f / size) * (point.x - (centre.x - size * 0.5f));
        const f32 v = (1.0f / size) * (point.y - (centre.y - size * 0.5f));
        const f32 t = SampleHeightLevel(image, imageLevel, IsImageFloat(image, imageLevel), u, v);
        *height = heightLo + t * (heightHi - heightLo);
        std::atomic_ref<u32>(resource->state).fetch_sub(1);
        if (withDeformables && scene->deformables.size() != 0) AddDeformableHeight(height, point, scene, imageLevel);
    }

    if (withMaterial && result != GroundResult::kNone) {
        u32 materials[2] = {0xff, 0xff};
        const s32 material = static_cast<s32>(QueryGroundMaterial(materials, point, scene, maxLevel));
        if (material == -1 || material == -2) {
            const bool isCoarse = result == GroundResult::kCoarse || static_cast<s32>(result) == -2;
            return static_cast<GroundResult>(isCoarse ? -2 : -1);
        }
    }
    return result;
}

}  // namespace tera
