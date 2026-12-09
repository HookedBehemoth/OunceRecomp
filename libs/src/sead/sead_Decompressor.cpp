// What the resource manager's decompressors share: a decoding's load status and the buffer's size
#include "sead/sead_Decompressor.h"

namespace sead {

namespace {

constexpr u32 kDefaultSizeMultiple = 0x20;

}  // namespace

s32 GetDecodeStatus(s32 result) {
    constexpr s32 kStatuses[3] = {DecompressorStatus::Status_DecodeFailed, DecompressorStatus::Status_BufferTooSmall,
                                  DecompressorStatus::Status_FrameUnfinished};
    if (result >= 0) return 0;
    if (static_cast<u32>(result) < static_cast<u32>(-3)) return DecompressorStatus::Status_DecodeError;
    return kStatuses[~result];
}

u32 RoundUpToMultiple(u32 size, u32 multiple) {
    if (multiple == 0) return (size + kDefaultSizeMultiple - 1) & ~(kDefaultSizeMultiple - 1);
    u32 count = size / multiple;
    if (size == count * multiple) return size;
    ++count;
    if ((static_cast<u64>(multiple) * count >> 32) != 0) count = ~u32{0} / multiple;
    return count * multiple;
}

}  // namespace sead
