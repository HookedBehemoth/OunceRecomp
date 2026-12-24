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

}  // namespace nn::gfx
