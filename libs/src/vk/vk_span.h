// One bracket around a recorded command for the tools that watch it (breadcrumbs, pipeline statistics). Empty when
// nothing is asking: the flags are one relaxed load each.
#pragma once

#include "vk_marks.h"
#include "vk_pstats.h"

namespace vk {

struct CommandSpan {
    uint32_t mark = 0;
    uint32_t pstat = ~0u;
};

inline CommandSpan command_begin(VkCommandBuffer cb, const char* what, uint64_t key, uint32_t kind, uint32_t a, uint32_t b,
                                 const PstatWhat* stats) {
    CommandSpan span;
    if (marks_on()) span.mark = mark_before(cb, what, key, kind, a, b);
    if (stats && pstats_on()) span.pstat = pstat_before(cb, *stats);
    return span;
}

inline void command_end(VkCommandBuffer cb, CommandSpan span) {
    if (pstats_on()) pstat_after(cb, span.pstat);
    if (marks_on()) mark_after(cb, span.mark);
}

}  // namespace vk
