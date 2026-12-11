#include "gsys/gsys_DepthPick.h"

#include <new>

#include "agl/agl_DrawRecord.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Memory.h"
#include "sead/sead_Delegate1.h"
#include "sead/sead_Frustum.h"

namespace gsys {

namespace {

constexpr s32 kAlignment = 8;
constexpr s32 kSlotsPerItem = 2;   // one per copy
constexpr s32 kResultMembers = 1;
constexpr s32 kResultCopies = 1;
constexpr u8 kTypeWords = 0x14;
constexpr u32 kResultAlignment = 0x10;

/// sead's nothrow array allocation on the heap (the thread's current one for null): null when it fails
void* AllocateArray(usize size, sead::Heap* pHeap, s32 alignment) {
    return ::operator new[](size, pHeap, alignment, std::nothrow);
}

/// A camera as the view's inlined constructor leaves it
void ConstructCamera(DepthPickCamera& camera) {
    nn::util::CopyMemory(camera.inverseView, &sead::Frustum::kIdentity43, sizeof(camera.inverseView));
    camera.nearZ = 0.0f;
    camera.farZ = 0.0f;
    camera.tanHalfFovy = 0.0f;
    camera.aspect = 0.0f;
}

/// A view as its inlined constructor leaves it (the padding as it was)
void ConstructView(DepthPickView& view) {
    ConstructCamera(view.cameras[0]);
    ConstructCamera(view.cameras[1]);
    view.results.ConstructOfGame();
    view.slotItems.mSize = 0;
    view.pending.head.prev = &view.pending.head;
    view.pending.head.next = &view.pending.head;
    view.pending.count = 0;
    view.pending.offset = -1;
    view.slotItems.mBuffer = nullptr;
    view.items.mPtrNum = 0;
    view.items.mPtrNumMax = 0;
    view.items.mPtrs = nullptr;
    nn::util::FillMemory(view.unk148, 0, sizeof(view.unk148));
    view.copy = 0;
}

/// The views' array (sead's Buffer::tryAllocBuffer, f_80ece7d0): nothing when it fails
void AllocateViews(sead::Buffer<DepthPickView>& views, s32 count, sead::Heap* pHeap) {
    if (count < 1) return;
    auto* pViews = static_cast<DepthPickView*>(AllocateArray(static_cast<usize>(static_cast<u32>(count)) * sizeof(DepthPickView), pHeap, kAlignment));
    if (pViews == nullptr) return;
    for (s32 i = 0; i < count; ++i) ConstructView(pViews[i]);
    views.setBuffer(count, pViews);
}

/// sead's PtrArray::allocBuffer (f_8005e700)
void AllocateItems(sead::PtrArray<DepthPickItem>& items, s32 capacity, sead::Heap* pHeap) {
    if (capacity < 1) return;
    auto** ppItems = static_cast<DepthPickItem**>(AllocateArray(static_cast<usize>(capacity) << 3, pHeap, kAlignment));
    if (ppItems != nullptr) items.setBuffer(capacity, ppItems);
}

}  // namespace

void DepthPicks::Create(sead::Heap* pHeap, s32 viewCount, s32 capacity) {
    pProgram = &agl::record::GetSystemProgram(agl::SystemShaderProgram::TexturePick);
    AllocateViews(views, viewCount, pHeap);
    itemCapacity = capacity;
    slotCount = capacity * kSlotsPerItem;

    DepthPickView* pEnd = views.mBuffer + views.mSize;
    for (DepthPickView* pView = views.mBuffer; pView != pEnd; ++pView) {
        // The slots' items, none (the slots it had when the allocation fails)
        const s32 slots = itemCapacity;
        s32 cleared = 0;
        DepthPickItem** ppSlots = slots >= 1 ? static_cast<DepthPickItem**>(AllocateArray(static_cast<usize>(static_cast<u32>(slots)) << 3, pHeap, kAlignment)) : nullptr;
        if (ppSlots != nullptr) {
            pView->slotItems.setBuffer(slots, ppSlots);
            cleared = slots;
        } else {
            cleared = pView->slotItems.mSize;
        }
        for (s32 i = 0; i < cleared; ++i) pView->slotItems.mBuffer[i] = nullptr;

        pView->pending.offset = NN_OFFSETOF(DepthPickItem, listNode);
        AllocateItems(pView->items, itemCapacity, pHeap);

        agl::ShaderStorageBlock& block = pView->results;
        block.DeclareOfGame(kResultMembers, pHeap);
        block.AddMember(1, sizeof(DepthPickRecord) / sizeof(u32), kTypeWords, kResultAlignment);
        block.AllocateMemoryOfGame(pHeap, kResultCopies, slotCount);
        for (s32 element = 0; element < slotCount; ++element) {
            const u32 size = block.GetSize();
            u8* pData = block.GetCpuAddress();
            const u32 alignedSize = block.GetAlignedSize();
            if (size >= 4) nn::util::FillMemory(pData + static_cast<u64>(element) * alignedSize, 0, size & ~3u);
            block.FlushElement(element);
        }
    }
}

void DepthPicks::ReadItem(DepthPickItem& item, u32 view, u32 copy) {
    DepthPickView& record = views.get(static_cast<s32>(view));
    const u32 slot = item.slots[static_cast<s32>(copy)];
    agl::ShaderStorageBlock& block = record.results;
    block.InvalidateElement(slot);
    u8* pElement = block.GetCpuAddress() + static_cast<u64>(slot) * block.GetAlignedSize();
    block.AskCpuRead(sizeof(DepthPickRecord));
    const auto& result = *reinterpret_cast<const DepthPickRecord*>(pElement + block.GetLayout()->pMembers[0].offset);

    if ((item.flags & DepthPickItem::Flag_Word) != 0) item.SetWord(result.word);
    if ((item.flags & DepthPickItem::Flag_Record) != 0) item.SetRecord(result);
    if ((item.flags & DepthPickItem::Flag_Position) == 0) return;

    const DepthPickCamera& camera = record.cameras[copy < 2 ? copy : 0];
    const f32 nearZ = camera.nearZ;
    const f32 depth = nearZ / nn::util::math::fma(-result.depth, 1.0f - nearZ / camera.farZ, 1.0f);
    item.SetDepth(depth);

    const f32 x = (item.screenX + item.screenX + -1.0f) * (camera.aspect * camera.tanHalfFovy) * depth;
    const f32 y = -(depth * (camera.tanHalfFovy * (item.screenY + item.screenY + -1.0f)));
    f32 position[3];
    for (s32 row = 0; row < 3; ++row) {
        const f32* m = camera.inverseView[row];
        position[row] = m[3] + nn::util::math::fma(-m[2], depth, nn::util::math::fma(m[0], x, y * m[1]));
    }
    item.SetPosition(nn::util::Float3{position[0], position[1], position[2]});
}

}  // namespace gsys
