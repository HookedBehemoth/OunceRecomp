#include "vk_staging.h"

#include <algorithm>
#include <memory>
#include <mutex>
#include <vector>

#include "host/host_Log.h"
#include "vk_account.h"
#include "vk_internal.h"

namespace vk {

struct StagingBlock {
    VkBuffer buffer = VK_NULL_HANDLE;
    Mem* mem = nullptr;
    uint8_t* map = nullptr;
    uint64_t size = 0, used = 0;
    uint32_t open = 0;    // pieces not sent yet
    uint64_t value = 0;   // the newest submission that copies out of it
};

namespace {

constexpr uint64_t kBlock = 32ull << 20;
constexpr size_t kIdleBlocks = 4;     // kept while nothing is copied
constexpr uint64_t kAlignment = 192;  // a multiple of every texel block's size (1 to 16 bytes, 12 too)

std::mutex s_Mutex;
// (never destroyed: loads go on until the process ends)
std::vector<std::unique_ptr<StagingBlock>>& s_Blocks = *new std::vector<std::unique_ptr<StagingBlock>>;
StagingBlock* s_pCurrent = nullptr;

StagingBlock* Make(uint64_t size) {
    auto block = std::make_unique<StagingBlock>();
    void* map = nullptr;
    if (!mem_buffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true, block->buffer, block->mem, &map, MO_UPLOAD) || !map) {
        host::Fatal("no memory for %llu bytes on their way to the GPU", (unsigned long long)size);
    }
    block->map = static_cast<uint8_t*>(map);
    block->size = size;
    return s_Blocks.emplace_back(std::move(block)).get();
}

/// Those that the GPU is done with: empty again; those of a large copy, and all but a few others, are given back
void Sweep() {
    const uint64_t done = sync_completed();
    size_t idle = 0;
    std::erase_if(s_Blocks, [&](const std::unique_ptr<StagingBlock>& block) {
        if (block->open != 0 || block->value > done) return false;
        block->used = 0;
        if (block->size == kBlock && ++idle <= kIdleBlocks) return false;
        if (block.get() == s_pCurrent) s_pCurrent = nullptr;
        mem_buffer_free(block->buffer, block->mem);
        return true;
    });
}

Staging Cut(StagingBlock& block, uint64_t bytes) {
    const Staging piece{&block, block.buffer, block.used, block.map + block.used};
    block.used += (bytes + kAlignment - 1) / kAlignment * kAlignment;
    ++block.open;
    return piece;
}

/// The submission that a block waits for, the first to be done, where there are as many as are kept and each has bytes in it
uint64_t FindFull(uint64_t bytes) {
    const std::lock_guard lock(s_Mutex);
    if (bytes > kBlock || s_Blocks.size() < kIdleBlocks) return 0;
    if (s_pCurrent != nullptr && s_pCurrent->used + bytes <= s_pCurrent->size) return 0;
    uint64_t first = UINT64_MAX;
    for (const auto& block : s_Blocks) {
        if (block->used == 0) return 0;
        if (block->open == 0 && block->size == kBlock) first = std::min(first, block->value);
    }
    return first != UINT64_MAX ? first : 0;
}

}  // namespace

void staging_wait(uint64_t bytes) {
    if (const uint64_t value = FindFull(bytes)) sync_wait_value(value, UINT64_MAX);
}

Staging staging_take(uint64_t bytes) {
    const std::lock_guard lock(s_Mutex);
    if (s_pCurrent != nullptr && s_pCurrent->used + bytes <= s_pCurrent->size) return Cut(*s_pCurrent, bytes);
    Sweep();
    if (bytes > kBlock) return Cut(*Make(bytes), bytes);
    const auto empty = std::ranges::find_if(s_Blocks, [](const auto& block) { return block->open == 0 && block->used == 0; });
    s_pCurrent = empty != s_Blocks.end() ? empty->get() : Make(kBlock);
    return Cut(*s_pCurrent, bytes);
}

void staging_written(const Staging& s) { mem_flush(s.block->mem); }

void staging_sent(const Staging& s, uint64_t value) {
    const std::lock_guard lock(s_Mutex);
    --s.block->open;
    s.block->value = std::max(s.block->value, value);
}

}  // namespace vk
