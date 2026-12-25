#pragma once

#include "nn/types.h"

namespace nn::gfx {

/// What a recorded list becomes in the renderer (its GPU_LIST_*; docs/direct/architecture.md, "What a command list becomes")
enum class CommandListKind : u32 {
    Load = 1,    // recorded once at load and called often (LoadListKind)
    Job,         // a render job's, called inside its pass
    Layer,       // a layer's, or a step of one
    Gate,        // the primary queue's
    Compute,     // an async compute list
    Head,        // a queue's head list of the frame
    Immediate,   // submitted by who records it, and waited for
};

/// The load-time lists by what they hold (the renderer's log and statistics name them)
enum class LoadListKind : u32 {
    None = 0,
    VertexList,          // a shape slot's vertex list (gsys::ShapeResource::BuildVertexLists)
    DrawList,            // a shape LOD's draw (BuildDrawLists)
    BindingCache,        // a shape item's binds (gsys::SetupShapeItem::RecordBindingCaches)
    BindingCacheMeasure, // a slot's binding cache measured (CalcBindingCacheSize)
    VertexListMeasure,   // a vertex list measured (agl::lyr::CommandList::BeginInMemory)
    DrawListMeasure,     // a LOD's draw measured (CalcDrawListSize)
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
