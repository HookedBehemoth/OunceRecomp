#include "gsys/gsys_PassKeyDraw.h"

#include <algorithm>
#include <cstring>

namespace gsys {
namespace {

constexpr usize kMatchedKeyBytes = 0x70;
constexpr s32 kMaxJobs = 0xff;

u32 Crc32(u32 crc, const u8* pData, usize size) {
    for (usize i = 0; i < size; ++i) {
        crc ^= pData[i];
        for (s32 bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return crc;
}

}  // namespace

const PassKeyRecord* FindPassKeyRecord(const RenderQueue& queue, const RenderPassKey& key) {
    if (queue.keyRecordCount < 1) return nullptr;
    const u32 checksum = CalcPassKeyChecksum(key);
    for (s32 i = 0; i < queue.keyRecordCount; ++i) {
        const u32 index = static_cast<u32>(i) < queue.keyRecordCapacity ? static_cast<u32>(i) : 0u;
        const PassKeyRecord& record = queue.pKeyRecords[index];
        if (record.checksum != checksum) continue;
        if (std::memcmp(record.key, &key, kMatchedKeyBytes) != 0) continue;
        return &record;
    }
    return nullptr;
}

u32 CalcPassKeyChecksum(const RenderPassKey& key) {
    return ~Crc32(0xffffffffu, reinterpret_cast<const u8*>(&key), kMatchedKeyBytes);
}

}  // namespace gsys
