#include "gsys/gsys_DepthPick.h"

#include "nn/util/util_Math.h"

namespace gsys {

void DepthPicks::ReadItem(DepthPickItem& item, u32 view, u32 copy) {
    DepthPickView& record = pViews[view < viewCount ? view : 0];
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
