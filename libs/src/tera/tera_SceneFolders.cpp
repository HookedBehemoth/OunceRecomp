#include <cstdio>
#include <cstring>
#include <new>

#include "nn/os/os_Atomic.h"
#include "sead/sead_Delegate1.h"
#include "sead/sead_FileDevice.h"
#include "tera/tera_Node.h"
#include "tera/tera_Path.h"
#include "tera/tera_System.h"

namespace tera {
namespace {

constexpr s32 kQueueSize = 0x8000;
constexpr s32 kQueueAlign = -8;   // (from the heap's end)

// The nodes of a level wait here while the levels above are visited; what does not fit is left out.
class NodeQueue {
public:
    explicit NodeQueue(Node** nodes) : m_pNodes(nodes) {}

    bool IsEmpty() const { return m_Count == 0; }
    void Push(Node* node) {
        if (m_Count == kQueueSize) return;
        m_pNodes[(m_First + m_Count) % kQueueSize] = node;
        m_Count++;
    }
    Node* Pop() {
        Node* node = m_pNodes[m_First];
        m_First = (m_First + 1) % kQueueSize;
        m_Count--;
        return node;
    }

private:
    Node** m_pNodes;
    s32 m_First = 0;
    s32 m_Count = 0;
};

void SetFlag(Resource& resource, ResourceFlag flag) {
    nn::os::AtomicRef<u32>(resource.flags).fetch_or(static_cast<u32>(flag));
}

u32 SetFlagIf(u32 flags, SceneFlag flag, bool isSet) {
    return (flags & ~static_cast<u32>(flag)) | (isSet ? static_cast<u32>(flag) : 0);
}

bool HasVariable(const char* path) { return path != nullptr && std::strchr(path, '%') != nullptr; }

}  // namespace

bool System::HasFile(const Scene& scene, const Node& node, const Descriptor& desc) const {
    if (editor == nullptr) return false;
    InlineString<char, 0x100> path;
    path.Init();
    scene.MakeFileName(path.top, path.size, node, *scene.FindDescriptor(desc.id));
    bool exists = false;
    editor->TryIsExistFile(&exists, sead::SafeString(path.top));
    return exists;
}

void Scene::SetSecondFolder(const char* path) {
    InlineString<char, 0x100>& folder = folders[1];
    NormalizePath(folder.top, folder.size, path, '/', false);
    const bool isPlain = !HasVariable(folder.top);
    flags = SetFlagIf(flags, SceneFlag::kSecondFolderPlain, isPlain);
    if (NN_UTIL_HAS_ANY(System::GetInstance().flags, SystemFlag::Unk5) && isPlain) {
        flags = SetFlagIf(flags, SceneFlag::kSecondFolderPlain, PrepareFolder(sead::SafeString(folder.top)));
    }
}

// A texture's file is in the second folder when it has dependencies, when the nodes below have the texture too (one of
// them with `ifAnyChild`, else all four), or when the first folder has no file of it.
void Scene::MarkSecondFolder(Node& node, bool ifAnyChild) {
    for (Descriptor* desc : descriptors) {
        Resource* resource = node.FindResource(desc->slot);
        if (resource == nullptr) continue;
        if (desc->GetDependencyCount() == 0) {
            s32 count = 0;
            for (const Node* child : node.children) {
                if (child != nullptr && child->HasSlot(desc->slot)) count++;
            }
            const bool isMade = ifAnyChild ? count != 0 : count == 4;
            if (!isMade && System::GetInstance().HasFile(*this, node, *desc)) continue;
        }
        SetFlag(*resource, ResourceFlag::kSecondFolder);
    }
}

void Scene::MarkSecondFolder() {
    Node** nodes = new (System::GetInstance().temp_heap, kQueueAlign, std::nothrow) Node*[kQueueSize];
    if (nodes == nullptr) return;
    NodeQueue queue(nodes);
    queue.Push(root);
    while (!queue.IsEmpty()) {
        Node* node = queue.Pop();
        MarkSecondFolder(*node, true);
        for (Node* child : node->children) {
            if (child != nullptr) queue.Push(child);
        }
    }
    sead::FreeOnHeap(nodes, nullptr);
}

void Scene::SetUpFolders(sead::Heap* loadHeap, bool isMarked) {
    heap = loadHeap;
    char path[0x104];
    std::snprintf(path, sizeof(path), "%s/%s/%s", System::GetInstance().cache_root.top, "Cache", folder_name);
    SetSecondFolder(path);
    InlineString<char, 0x100>& third = folders[2];
    NormalizePath(third.top, third.size, "", '/', false);
    flags = SetFlagIf(flags, SceneFlag::kThirdFolderPlain, !HasVariable(third.top));
    if (!isMarked) MarkSecondFolder();
}

}  // namespace tera
