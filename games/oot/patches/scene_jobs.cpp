// The node's parts 9, 10 and 15 of the engine's job_scheduler, which it runs in this order with nothing between them: libs' recording of
// the frame (docs/graphics/seam/frame-spine.md). Their bits leave the node's word before the game tests it, and libs runs them where
// the last of the three is tested; the game goes on after it with its own state
#include "gsys/gsys_FrameRecording.h"
#include "patches.h"

namespace {

constexpr uint32_t kOurParts = 1u << 9 | 1u << 10 | 1u << 15;
constexpr uint32_t kNoPart = 1u << 31;   // (a word without a bit would skip the node; nothing tests this one)
thread_local uint32_t t_Parts;

}  // namespace

PATCH_AT(0x80080868, word(0xb94012d7), after, w23, scene_jobs_begin, w23) {
    t_Parts = w23 & kOurParts;
    return t_Parts != 0 ? (w23 & ~kOurParts) | kNoPart : w23;
}
PATCH_AT(0x800809d4, word(0x5280003c), after, none, scene_jobs_run, guest(computed)) {
    const uint32_t parts = t_Parts;
    t_Parts = 0;
    if (parts != 0) gsys::RecordFrame(parts);
}
