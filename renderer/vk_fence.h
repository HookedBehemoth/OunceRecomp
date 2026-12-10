// hr.compare=<present> (hr.compare_every=<N>): the game's side of the frame comparison (work/handover/compare.md). In the
// frame after that present (and every N presents after it), the passes kRules names (vk_fence.cpp) are found in the
// frame's step order, their targets copied in their own format, and each one logged after the frame's GPU work is
// done, with its texels' XXH64 (seed 0) and the count of its pass's draws and their uniform blocks.
//
// The frame's steps are numbered as debug.dump numbers them: each attachment of each pass that ends, in submission order.
// A target is found by one of two rules (vk_fence.cpp kRules):
// - a program row: the pass whose last program, attachment and width match (the first match, or the nth, or the last);
//   its attachment is copied as the pass ends;
// - a slot row: the image a consumer program's fragment stage samples at a fixed driver-bank slot. It is copied as the
//   consumer's pass ends, which leaves it as its last write before the consumer made it; that write's pass (the last step
//   on the image before the copy) is the target's pass.
//
// Inputs: hr.compare_inputs may name the passes, by their last program, whose inputs are wanted too. At the comparison
// frames each such pass's sampled images that are not prepared assets are copied as it ends (level 0, every layer) and
// logged after the rows, one line per layer, named
// "in <program> s<stage> c<bank>+<offset>[ layer <k>]", with the step and program of the pass that read them and att
// "in".
#pragma once
#include <cstdint>
#include <vector>

#include "vk_lists.h"

namespace hsd {

struct DrawProg;
struct DumpItem;

/// A comparison frame is two presents ahead or less (its lists are being recorded): passes are noted and copied
bool fence_recording();
/// The pass's attachments noted as steps, the ones a program row can select and the images a slot row's consumer sampled
/// copied (its rendering just ended, outside it); its draws and slot uses handed to the items and emptied
void fence_pass(List* l, VkCommandBuffer cb);
/// (vk_draw.cpp fence_record, each draw's record and samples) the slot row group of a handle word a draw of program key
/// samples at stage, bank and offset (-1: none)
int fence_slot_group(uint64_t key, uint8_t stage, uint8_t bank, uint16_t offset);
/// (vk_draw.cpp fence_record) whether a pass's inputs are requested (hr.compare_inputs): every sampled texture noted
bool fence_inputs_wanted();
/// A job executed in l's rendering: its draws and slot uses become the rendering's
void fence_executed(List* l, const List* callee);
/// A submission's items as it is sent, in order (vk_dump.cpp dump_claim): kept when frame is a comparison frame (true)
bool fence_claim(const std::vector<DumpItem*>& items, uint64_t frame);
/// That submission's timeline value
void fence_sent(uint64_t value);
/// A present: each comparison frame whose submissions are all sent is selected, hashed and handed over once the GPU is
/// done with it (the Presentation Thread)
void fence_present(uint64_t present);

}  // namespace hsd
