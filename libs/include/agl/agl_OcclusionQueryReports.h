#pragma once

#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

namespace agl {
class GPUMemBlockBase;
namespace detail {
class MemoryPool;
}
}  // namespace agl

namespace agl::cull {

/// OcclusionQueryReports::state
enum class OcclusionQueryReportsState : u8 {
    None = 0,
    BufferLive = 1u << 0,   // the report buffer (+0x50) is made
    OwnsMemory = 1u << 1,   // the slot flags and the report memory are its own
};
NN_UTIL_ENUM_FLAGS(OcclusionQueryReportsState)

/// The data of an occlusion query, after its vtable: agl's queries and the instances' query blocks
struct OcclusionQueryReports {
    u32 reportBytes = 0;                            // +0x08
    u16 slotsPerRow = 0;                            // +0x0c
    u8 rowCount = 0;                                // +0x0e
    u8 row = 0;                                     // +0x0f
    u8 meshKind = 2;                                // +0x10
    OcclusionQueryReportsState state = OcclusionQueryReportsState::None;                                   // +0x11
    u16 nearViews = 0;                              // +0x12
    u8 reserved14[4] = {};                          // +0x14
    u32 flagCount = 0;                              // +0x18
    u32 reserved1c = 0;                             // +0x1c
    u8* pSlotFlags = nullptr;                       // +0x20
    u32 slotTotal = 0;                              // +0x28
    u32 issueFrame = 0;                             // +0x2c
    u64 reportOffset = 0;                           // +0x30
    u32 poolSerial = 0;                             // +0x38
    u32 reserved3c = 0;                             // +0x3c
    const detail::MemoryPool* pMemory = nullptr;     // +0x40
    const GPUMemBlockBase* pReportMemory = nullptr;  // +0x48: gsys::QueryPool::reportMemory

    /// A slot's flags, the first slot's when there is no such slot
    u8& GetSlotFlags(u32 slot) { return pSlotFlags[slot < flagCount ? slot : 0]; }
};
static_assert(sizeof(OcclusionQueryReports) == 0x48);

}  // namespace agl::cull
