#pragma once

#include "nn/types.h"

namespace nn::gfx {

/// What a recorded list becomes in the renderer (its GPU_LIST_*; docs/direct/architecture.md, "What a command list
/// becomes"): Load is kept as calls that each list that calls it records again, Job a secondary command buffer inside its
/// pass's rendering, the others primary command buffers
enum class CommandListKind : u32 {
    Load = 1,    // recorded once at load and called often (LoadListKind)
    Job,         // a render job's, called inside its pass: the pass's formats are looked up by CommandListInfo::pPassKey
    Layer,       // a layer's, or a step of one
    Gate,        // the primary queue's (as Layer; only the renderer's logs tell it apart)
    Compute,     // a compute list, on the device's compute queue when it has one
    Head,        // a queue's head list of the frame (as Layer, named apart in the statistics)
    Immediate,   // submitted by who records it, and waited for (as Layer, named apart in the statistics)
};

/// The load-time lists by what they hold: the renderer does the same for each, its log and statistics name them
enum class LoadListKind : u32 {
    None = 0,
    VertexList,          // a shape slot's vertex list (gsys::ShapeResource::BuildVertexLists)
    DrawList,            // a shape LOD's draw (BuildDrawLists)
    BindingCache,        // a shape item's binds (gsys::SetupShapeItem::RecordBindingCaches)
};

/// What a recording is, given where it begins
struct CommandListInfo {
    CommandListKind kind = CommandListKind::Load;
    LoadListKind loadKind = LoadListKind::None;
    const void* pPassKey = nullptr;   // Job: the pass's key, whose address is the pass's identity (docs/direct/jobs.md)
};

/// A recorded list, the renderer's
struct NativeCommandList;

/// Holds a recorded list (or none): a copy holds it too, and its end or Reset lets go. It lies where the engine's classes
/// keep an NVN command handle, whose 0 is none. Who may hold one and until when: docs/graphics/list-lifetimes.md
class CommandListRef {
public:
    CommandListRef() = default;
    /// Takes over a hold the caller has (CommandBuffer::EndRecording's)
    explicit CommandListRef(NativeCommandList* pList) : m_pList(pList) {}
    CommandListRef(const CommandListRef& other);
    CommandListRef(CommandListRef&& other) noexcept : m_pList(other.m_pList) { other.m_pList = nullptr; }
    ~CommandListRef() { Reset(); }
    CommandListRef& operator=(CommandListRef other) noexcept {
        NativeCommandList* pList = m_pList;
        m_pList = other.m_pList;
        other.m_pList = pList;
        return *this;
    }

    NativeCommandList* Get() const { return m_pList; }
    void Reset();

private:
    NativeCommandList* m_pList = nullptr;
};
static_assert(sizeof(CommandListRef) == 0x8);

}  // namespace nn::gfx
