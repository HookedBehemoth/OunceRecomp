#include <algorithm>
#include <bit>

#include "nn/os/os_Atomic.h"
#include "nn/util/util_Memory.h"
#include "nn/util/util_MinMax.h"
#include "tera/tera_System.h"

namespace tera {
namespace {

constexpr s32 kMaxTreeDepth = 32;
constexpr u32 kSlotBits = 4;  // of an index of the dirty resources
constexpr s64 kMinPriority = 0x10;
constexpr s64 kMaxPriority = 0xffffff00;
constexpr u32 kRootPriority = 0xfffffff0;

u32 BitWordCount(u32 nodeCount) {
    return (nodeCount + 63) >> 6;
}

/// The bytes of a residency bitset: two sets of one bit per node.
u64 BitsetBytes(u32 nodeCount) {
    return static_cast<u64>(BitWordCount(nodeCount)) * 2 * sizeof(u64);
}

u32 DirtyIndex(const Node& node, const Descriptor& desc) {
    return (static_cast<u32>(node.id) << kSlotBits) + desc.slot;
}

bool DependenciesFollow(const Descriptor& desc) {
    if ((desc.load_flags & Descriptor::Flag_DependsWhenPolishing) == 0) return true;
    return NN_UTIL_HAS_ANY(System::GetInstance().flags, SystemFlag::Polishing);
}

Node* NextSibling(const Node& node) {
    if (node.parent == nullptr) return nullptr;
    for (u32 i = node.GetChildIndex() + 1; i < 4; i++) {
        if (node.parent->children[i] != nullptr) return node.parent->children[i];
    }
    return nullptr;
}

Node* FirstChild(const Node& node) {
    for (Node* child : node.children) {
        if (child != nullptr) return child;
    }
    return nullptr;
}

void ChangeLevels(Scene& scene, Node* node, s32 depth, s32 levels, bool request) {
    for (; node != nullptr; node = NextSibling(*node)) {
        for (const Descriptor* desc : scene.descriptors) {
            if (node->HasSlot(desc->slot)) {
                if (request) {
                    scene.RequestResource(*node, *desc);
                } else {
                    scene.ReleaseResource(*node, *desc);
                }
            }
        }
        if (depth != levels + 2 && depth < kMaxTreeDepth) {
            ChangeLevels(scene, FirstChild(*node), depth + 1, levels, request);
        }
    }
}

void ChangeResources(Scene& scene, Node& node, const Array<Descriptor*>& descriptors, bool request) {
    for (s32 i = 0; i < descriptors.count; i++) {
        const Descriptor& desc = *descriptors.data[i];
        if (!node.HasSlot(desc.slot)) continue;
        if (request) {
            scene.RequestResource(node, desc);
        } else {
            scene.ReleaseResource(node, desc);
        }
    }
}

void AppendDescriptors(Array<Descriptor*>& out, const Array<u8>& ids, const Scene& scene) {
    for (s32 i = 0; i < ids.count; i++) out.data[out.count++] = const_cast<Descriptor*>(scene.FindDescriptor(ids.data[i]));
}

void AddUnique(Array<u8>& ids, u8 id) {
    const u8* end = ids.data + nn::util::Max(ids.count, 0);
    if (std::find(static_cast<const u8*>(ids.data), end, id) != end) return;
    ids.data[ids.count++] = id;
}

/// The load priority: the higher a node is in the tree the sooner, and a texture before the ones that depend on it.
u32 LoadPriority(const Node& node, const Descriptor& desc) {
    const u32 dependencies = desc.GetDependencyCount() << 4;
    if (node.GetLevel() == 0) return kRootPriority ^ dependencies;
    const s64 priority = static_cast<s64>(((15 - node.GetLevel()) << 28) | 0x4000000) - dependencies +
                         static_cast<s64>(desc.GetLoadPriority()) * 0x8000000;
    return static_cast<u32>(nn::util::Min(nn::util::Max(priority, kMinPriority), kMaxPriority));
}

/// Posts the loads of the resources that gained their first request and frees those that lost their last one.
class StreamRefreshVisitor : public DirtySetVisitor {
public:
    StreamRefreshVisitor(Scene& scene, bool wait, bool notify) : m_scene(scene), m_wait(wait), m_notify(notify) {}

    bool Visit(u32 index) override {
        Node& node = *m_scene.node_table.get(static_cast<s32>(index >> kSlotBits));
        const Descriptor& desc = *m_scene.descriptors[index & 0xf];
        const Resource* resource = node.FindResource(desc.slot);
        StreamManager& streams = *System::GetInstance().streams;

        if (resource == nullptr || resource->GetRequestCount() == 0) {
            if (!m_wait) return streams.CancelLoad(m_scene, node, desc.id) != StreamResult::Busy;
            streams.ReleaseTexture(m_scene, node, desc.id, m_notify);
            return true;
        }

        const u32 priority = LoadPriority(node, desc);
        if (!m_wait) return streams.PostLoad(m_scene, node, desc.id, priority, true) != StreamResult::Busy;
        streams.Load(m_scene, node, desc.id, priority, true);
        return true;
    }

private:
    Scene& m_scene;
    bool m_wait;
    bool m_notify;
};

/// Empties the set.
class DiscardVisitor : public DirtySetVisitor {
public:
    bool Visit(u32) override { return true; }
};

}  // namespace

// ---- Dirty Set ----

void DirtySet::Add(u32 index) {
    for (s32 level = levels.size() - 1; level >= 0; level--) {
        const u32 bit = 1u << (index & 31);
        index >>= 5;
        nn::os::AtomicRef<u32>(levels[level].get(static_cast<s32>(index))).fetch_or(bit);
    }
}

bool DirtySet::Visit(DirtySetVisitor& visitor, u32 level, u32 word) {
    u32& entry = levels.get(static_cast<s32>(level)).get(static_cast<s32>(word));
    u32 bits = nn::os::AtomicRef<u32>(entry).exchange(0);
    const bool isLeaf = level == static_cast<u32>(levels.size()) - 1;

    while (bits != 0) {
        const u32 bit = static_cast<u32>(std::countr_zero(bits));
        const u32 index = bit | (word << 5);
        const bool done = isLeaf ? visitor.Visit(index) : Visit(visitor, level + 1, index);
        if (!done) {
            nn::os::AtomicRef<u32>(entry).fetch_or(bits);
            return false;
        }
        bits &= bits - 1;
    }
    return true;
}

// ---- Scene ----

const Descriptor* Scene::FindDescriptor(u8 id) const {
    for (const Descriptor* desc : descriptors) {
        if (desc->id == id) return desc;
    }
    return Descriptor::Default();
}

void Scene::RequestResource(Node& node, const Descriptor& desc) {
    Resource* resource = node.FindResource(desc.slot);
    if (resource == nullptr) return;
    const u32 before = nn::os::AtomicRef<u32>(resource->flags).fetch_add(1u << Resource::kRequestShift);
    if ((before >> Resource::kRequestShift) != 0) return;

    if (DependenciesFollow(desc)) {
        for (u32 i = 0; i < desc.GetDependencyCount(); i++) RequestResource(node, *descriptors[desc.dependency_slots[i]]);
    }
    dirty_resources->Add(DirtyIndex(node, desc));
}

void Scene::ReleaseResource(Node& node, const Descriptor& desc) {
    Resource* resource = node.FindResource(desc.slot);
    if (resource == nullptr) return;
    const u32 before = nn::os::AtomicRef<u32>(resource->flags).fetch_sub(1u << Resource::kRequestShift);
    if ((before >> Resource::kRequestShift) != 1) return;

    dirty_resources->Add(DirtyIndex(node, desc));
    if (DependenciesFollow(desc)) {
        for (u32 i = 0; i < desc.GetDependencyCount(); i++) ReleaseResource(node, *descriptors[desc.dependency_slots[i]]);
    }
}

bool Scene::RequestLevels(u32 levels, bool request) {
    if (NN_UTIL_HAS_ANY(System::GetInstance().flags, SystemFlag::Polishing) || levels == 0) return false;
    ChangeLevels(*this, root, 1, static_cast<s32>(levels), request);
    return true;
}

void Scene::StreamRefresh(bool wait, bool notify) {
    if ((flags & static_cast<u32>(SceneFlag::kStreaming)) == 0) return;
    nn::os::LockMutex(&stream_mutex);

    // The nodes have changed: once the old loads are done, the set is made anew.
    if ((flags & static_cast<u32>(SceneFlag::kNodesChanged)) != 0 && !System::GetInstance().streams->HasLoadsOf(*this)) {
        flags &= ~static_cast<u32>(SceneFlag::kNodesChanged);
        DiscardVisitor discard;
        dirty_resources->Visit(discard, 0, 0);

        for (u32 i = 0; i < GetNodeCount(); i++) {
            const Node& node = *node_table.get(static_cast<s32>(i));
            for (const Descriptor* desc : descriptors) {
                const Resource* resource = node.FindResource(desc->slot);
                if (resource == nullptr) continue;
                const bool isRequested = resource->GetRequestCount() != 0;
                const bool isLoaded = (resource->flags & static_cast<u32>(ResourceFlag::kLoaded)) != 0;
                if (isRequested != isLoaded) dirty_resources->Add(DirtyIndex(node, *desc));
            }
        }
    }

    StreamRefreshVisitor refresh(*this, wait, notify);
    dirty_resources->Visit(refresh, 0, 0);
    nn::os::UnlockMutex(&stream_mutex);
}

bool StreamManager::HasLoadsOf(const Scene& scene) {
    nn::os::LockMutex(&mutex);
    s32 count = 0;
    for (const StreamJob* job : loads) {
        if (job->info.owner_type == StreamJobInfo::kOwnerTera && job->info.key.scene == &scene) count++;
    }
    nn::os::UnlockMutex(&mutex);
    return count != 0;
}

// ---- Residency ----

void Residency::SelectDescriptors(const Scene& scene) {
    primary_ids.count = 0;
    secondary_ids.count = 0;
    for (const Descriptor* desc : scene.descriptors) {
        if ((desc->flags & Descriptor::Flag_LoadByPrimarySet) != 0) AddUnique(primary_ids, desc->id);
        if ((desc->flags & Descriptor::Flag_LoadBySecondarySet) != 0) AddUnique(secondary_ids, desc->id);
    }
}

void Residency::CollectDescriptors(const Scene& scene) {
    AppendDescriptors(list_a, primary_ids, scene);
    AppendDescriptors(list_b, secondary_ids, scene);
    AppendDescriptors(list_extra, extra_ids, scene);
}

void Residency::ChangeNodes(Scene& scene, u32 firstNode, u64 nodes, u32 set, bool request) {
    for (; nodes != 0; nodes &= nodes - 1) {
        const u32 id = firstNode + static_cast<u32>(std::countr_zero(nodes));
        Node& node = *scene.node_table.get(static_cast<s32>(id));
        if (set == 0) {
            ChangeResources(scene, node, list_a, request);
        } else {
            ChangeResources(scene, node, list_b, request);
            ChangeResources(scene, node, list_extra, request);
        }
    }
}

void ResidencyFiller::FillOwn(u64* bits, const Scene* scene, const f32* eye) { ResidencyFill(view, bits, scene, eye); }

void Residency::Update(Scene& scene, const f32 eye[3], bool fill) {
    nn::os::LockMutex(&mutex);
    node_count = scene.GetNodeCount();
    list_a.count = 0;
    list_b.count = 0;
    list_extra.count = 0;
    flags ^= Flag_Second;
    CollectDescriptors(scene);

    u64* const current = bitsets[(flags >> 1) & 1u];
    const u64* const previous = bitsets[((flags >> 1) & 1u) ^ 1u];
    if (fill) {
        nn::util::FillMemory(current, 0, BitsetBytes(node_count));
        if (GetFiller()->IsSet()) GetFiller()->Fill(current, &scene, eye);
    } else {
        nn::util::CopyMemory(current, previous, BitsetBytes(node_count));
    }

    for (u32 word = 0; word < BitWordCount(node_count); word++) {
        for (u32 set = 0; set < 2; set++) {
            const u64 before = previous[word * 2 + set];
            const u64 now = current[word * 2 + set];
            ChangeNodes(scene, word << 6, before & ~now, set, false);
            ChangeNodes(scene, word << 6, now & ~before, set, true);
        }
    }
    nn::os::UnlockMutex(&mutex);
}

void Residency::ReleaseAll(Scene& scene) {
    nn::os::LockMutex(&mutex);
    if (node_count != 0) {
        const u64* const current = bitsets[(flags >> 1) & 1u];
        for (u32 word = 0; word < BitWordCount(scene.GetNodeCount()); word++) {
            ChangeNodes(scene, word << 6, current[word * 2], 0, false);
            ChangeNodes(scene, word << 6, current[word * 2 + 1], 1, false);
        }
        nn::util::FillMemory(bitsets[0], 0, BitsetBytes(node_capacity));
        nn::util::FillMemory(bitsets[1], 0, BitsetBytes(node_capacity));
        node_count = 0;
    }
    nn::os::UnlockMutex(&mutex);
}

}  // namespace tera
