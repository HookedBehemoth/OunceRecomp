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

void NotifyObserver(RmViewRecord& pass, agl::JobHolder& holder, const PassCallKey& key, PassDrawEventKind kind) {
    if (!pass.observer.IsEnabled()) return;
    PassDrawEvent event;
    event.pHolder = &holder;
    event.kind = kind;
    event.passKind = key.key.passKind;
    event.pOwner = &pass;
    event.pOwner2 = &pass;
    pass.observer.Notify(event);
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

u32 CalcPassKeyChecksum(const PassCallKey& key) { return CalcPassKeyChecksum(key.key); }

u32 CalcPassKeyChecksum(const RenderPassKey& key) {
    return ~Crc32(0xffffffffu, reinterpret_cast<const u8*>(&key), kMatchedKeyBytes);
}

void DrawPassByKey(RmViewRecord& pass, agl::JobHolder& holder, const PassCallKey& key) {
    RenderQueue* pQueue = key.pQueue;
    if (pQueue->recordCount < 1 || (pQueue->presentMask & key.key.itemMask) == 0) return;
    if ((pass.flags & RmViewRecord::Flag_NoJobs) != 0) return;

    if (const PassKeyRecord* pRecord = FindPassKeyRecord(*pQueue, key.key)) {
        if (pRecord->jobCount < 1) return;
        PassKeyJob** ppJobs = pRecord->ppJobs;
        std::stable_sort(ppJobs, ppJobs + pRecord->jobCount,
                         [](const PassKeyJob* pA, const PassKeyJob* pB) { return pA->order < pB->order; });
        nn::gfx::NativeCommandList* commandLists[kMaxJobs];
        s32 count = 0;
        for (s32 i = 0; i < pRecord->jobCount && i < kMaxJobs; ++i) {
            if (NN_UTIL_HAS_ANY(ppJobs[i]->flags, PassKeyJobFlag::Recorded)) commandLists[count++] = ppJobs[i]->commandList.Get();
        }
        if (count > 0) holder.commandBuffer.CallCommands(count, commandLists);
        if (key.pOut) *key.pOut = pRecord->outValue;
        return;
    }

    NotifyObserver(pass, holder, key, PassDrawEventKind::Begin);
    const u64 range = 0xffffffff00000000ull;   // start 0, count -1: the whole queue
    DrawPassInline(pQueue, &holder, &key, &pass, &range, 0, key.pOut, pass.pInlineArg);
    NotifyObserver(pass, holder, key, PassDrawEventKind::End);
}

}  // namespace gsys
