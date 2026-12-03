#include "gsys/gsys_Foliage.h"
#include "nn/util/util_Memory.h"

namespace gsys {

void FoliageCounterList::ReadBack() {
    const agl::ShaderStorageBlock& block = blocks.GetCurrentBlock();
    u32 counters[4];
    nn::util::CopyMemory(counters, block.GetMemberAddress(1), sizeof(counters));
    counts[0] = counters[0];
    counts[1] = counters[1];
    counts[2] = counters[3];

    const u32 zeros[4] = {};
    nn::util::CopyMemory(block.GetMemberAddress(1), zeros, sizeof(zeros));
    u32 arguments[ArgumentCount][4];
    const u32 size = argument != 0 ? argument : 1u;   // (the game's 0 is 1 for Vulkan)
    for (auto& words : arguments) {
        words[0] = 0;
        words[1] = size;
        words[2] = size;
        words[3] = 0;
    }
    nn::util::CopyMemory(block.GetMemberAddress(0), arguments, sizeof(arguments));
    block.FlushCurrentCopy();
}

}  // namespace gsys
