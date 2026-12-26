#include <bit>

#include "nn/os/os_Atomic.h"
#include "nn/os/os_Tick.h"
#include "tera/tera_Height.h"
#include "tera/tera_System.h"

namespace tera {
namespace {

constexpr u32 kMaxSlots = 16;
constexpr s64 kTicksPerSleep = 1000;   // a thousandth of a second

}  // namespace

// ---- A node's resources ----

void Node::SortResources(const sead::Buffer<Descriptor*>& descriptors) {
    resource_mask = 0;
    if (resources == nullptr) return;
    Resource* bySlot[kMaxSlots] = {};
    for (Resource** at = resources; *at != nullptr; at++) {
        s32 slot = 0;
        while (descriptors[slot]->id != (*at)->kind) slot++;
        bySlot[slot] = *at;
        resource_mask |= 1u << slot;
    }
    Resource** out = resources;
    for (u32 slot = 0; slot < kMaxSlots; slot++) {
        if (HasSlot(static_cast<u8>(slot))) *out++ = bySlot[slot];
    }
}

void Scene::SortNodeResources(Node* root, const sead::Buffer<Descriptor*>& descriptors) {
    root->SortResources(descriptors);
    for (Node* child : root->children) {
        if (child != nullptr) SortNodeResources(child, descriptors);
    }
}

// ---- The unloading ----

void Scene::WaitForLoads(const Node& node) {
    bool isFree = descriptors.size() == 0;
    while (!isFree) {
        isFree = true;
        for (const Descriptor* desc : descriptors) {
            Resource* resource = node.FindResource(desc->slot);
            if (resource == nullptr) continue;
            nn::os::AtomicRef<u32> state(resource->state);
            if ((state.load() >> Resource::kStateShift) != 0) continue;
            u32 idle = 0;
            if (!state.compare_exchange_strong(idle, Resource::State_Claimed)) isFree = false;
        }
        if (!isFree) {
            nn::os::SleepThread(nn::os::ConvertToTimeSpan(nn::os::GetSystemTickFrequency() / kTicksPerSleep));
        }
    }
}

void Scene::DeleteNode(Node* node, bool isStreaming) {
    WaitForLoads(*node);
    for (Node* child : node->children) {
        if (child != nullptr) DeleteNode(child, isStreaming);
    }

    if (isStreaming) {
        StreamManager& streams = *System::GetInstance().streams;
        nn::os::LockMutex(&streams.mutex);
        for (Descriptor* desc : descriptors) {
            if (node->HasSlot(desc->slot)) streams.ReleaseTexture(*this, *node, desc->id, false);
        }
        nn::os::UnlockMutex(&streams.mutex);
    }

    nn::os::LockMutex(&stream_mutex);
    if (node->resource_mask != 0) {
        const u32 count = static_cast<u32>(std::popcount(node->resource_mask));
        for (u32 i = 0; i < count; i++) delete node->resources[i];
        engine::heap_delete(node->resources, sizeof(*node->resources));
    }
    delete node;
    nn::os::UnlockMutex(&stream_mutex);
}

void Scene::SetRoot(Node* newRoot, u32 maxLevel) {
    root = newRoot;
    max_level = static_cast<u8>(maxLevel);
    last_node = nullptr;
    UpdateNodeTable();
    if (root == nullptr) return;
    for (DrawViewEntry& entry : views) entry.update_request = 1;
    flags |= static_cast<u32>(SceneFlag::kResetPending) | static_cast<u32>(SceneFlag::kNodesChanged);
}

void Scene::Unload() {
    if (root == nullptr) return;
    nn::os::AcquireWriteLock(&views_lock);
    StreamManager* streams = nullptr;
    if (s_pSystem != nullptr && NN_UTIL_HAS_ANY(s_pSystem->flags, SystemFlag::Runs)) streams = s_pSystem->streams;
    const bool isStreaming = streams != nullptr && streams->HasScene(*this);

    if (slots_changed == 1) {
        SortNodeResources(root, descriptors);
        slots_changed = 0;
    }
    for (DrawViewEntry& entry : views) entry.view->Reset(*this);
    RequestLevels(request_levels, false);
    if (isStreaming) StreamRefresh(true, false);

    if (streams != nullptr) nn::os::LockMutex(&streams->mutex);
    DeleteNode(root, isStreaming);
    SetRoot(nullptr, 0);
    if (streams != nullptr) nn::os::UnlockMutex(&streams->mutex);
    nn::os::ReleaseWriteLock(&views_lock);
}

}  // namespace tera
