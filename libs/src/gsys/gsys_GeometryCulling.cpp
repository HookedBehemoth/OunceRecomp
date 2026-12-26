#include "gsys/gsys_GeometryCulling.h"

#include "agl/agl_SystemInit.h"
#include "gsys/gsys_ModelUnit.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_BitUtil.h"

namespace gsys {

namespace {

constexpr u32 PartAlignment = 0x20;
constexpr u32 IndirectArgumentSize = 0x14;   // the draw's arguments, before the indices

}  // namespace

u32 GeometryCullingMgr::TakePart(u32 size) {
    nn::os::AtomicRef<u32> next(cursor);
    u32 old = next.load(nn::os::MemoryOrder_Relaxed);
    u32 begin = 0;
    u32 end = 0;
    do {
        begin = nn::util::AlignUp(old, PartAlignment);
        end = begin + size;
        if (u64(begin) + size > memory.GetSize()) {
            begin = 0;
            end = size;
        }
    } while (!next.compare_exchange_weak(old, end));
    return begin;
}

void GeometryCullingMgr::AllocPart(ShapeOcclusionQuery& query, u32 view, s32 lod, bool isListed) {
    const s32 viewIndex = static_cast<s32>(view);
    ShapeOcclusionQueryView& part = query.views.get(viewIndex);
    if (!isListed) {
        part.pBlock = nullptr;
        part.offset = 0;
        part.lodSize = 0;
        return;
    }
    if (!NN_UTIL_HAS_ALL(flags, GeometryCullingFlag::On)) return;
    if (!NN_UTIL_HAS_ALL(flags, GeometryCullingFlag::AllocAgain) && part.pBlock != nullptr && part.frame == frame) return;
    if (viewCapacity <= 1) return;

    const u32 size = static_cast<u32>(nn::util::AlignUp<u64>(query.lodIndexBufferSizes.get(lod) + IndirectArgumentSize, PartAlignment));
    const bool hasMemory = memory.GetMemory() != nullptr || memory.GetListNext() != nullptr || memory.GetListPrev() != nullptr;
    const agl::ShaderStorageBlock& source = hasMemory ? block : agl::detail::s_pDynamicBlockAllocator->Allocate(size, PartAlignment);
    const u32 offset = hasMemory ? TakePart(size) : 0;
    part.frame = frame;
    part.pBlock = &source;
    part.offset = offset;
    part.lodSize = size;

    View& list = views.get(viewIndex);
    const s32 index = nn::os::AtomicRef<s32>(list.count).fetch_add(1) % viewCapacity;
    reinterpret_cast<u64*>(list.addresses.GetCpuAddress())[index] = source.GetBaseAddress() + offset;
}

}  // namespace gsys
