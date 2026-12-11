#include "gsys/gsys_ViewBlockShapeItem.h"

#include "engine/engine_Calls.h"
#include "nn/util/util_Memory.h"

namespace gsys {

namespace {

// The members of a block
namespace Member {
constexpr s32 Value0 = 0;
constexpr s32 Value1 = 1;
constexpr s32 Value2 = 2;
constexpr s32 Value3 = 3;
constexpr s32 Value4 = 4;
constexpr s32 Value5 = 5;
constexpr s32 Value6 = 6;
constexpr s32 Value7 = 7;
constexpr s32 Value8 = 8;
constexpr s32 Value9 = 9;
constexpr s32 Value10 = 10;
}  // namespace Member

void WriteBytes(const agl::UniformBlock& block, s32 member, const void* pValue, usize size) {
    nn::util::CopyMemory(block.GetMemberAddress(member), pValue, size);
}

}  // namespace

void ViewBlockShapeItem::WriteViewBlocks(s32 view, const ViewBlockContext& context) {
    const ViewBlockSet& set = *ppViewBlocks[view];
    for (s32 i = 0; i < set.blocks.size(); ++i) {
        const agl::UniformBlock& block = set.blocks.mBuffer[i];
        const ViewBlockOwner* pCast =
            pOwner->Cast(engine::MakeTypeObject(engine::pViewBlockOwnerType, engine::pViewBlockOwnerTypeVtable));
        if (!pCast->ppParts[i]->enabled) continue;

        const ViewBlockRecord& record = set.records.get(i);
        WriteBytes(block, Member::Value4, &context.value4, sizeof(context.value4));
        WriteBytes(block, Member::Value5, &record.value5, sizeof(record.value5));
        WriteBytes(block, Member::Value6, record.value6, sizeof(record.value6));
        WriteBytes(block, Member::Value7, record.value7, sizeof(record.value7));
        WriteBytes(block, Member::Value0, record.value0, sizeof(record.value0));
        WriteBytes(block, Member::Value3, record.value3, sizeof(record.value3));
        WriteBytes(block, Member::Value1, record.value1, sizeof(record.value1));
        WriteBytes(block, Member::Value2, record.value2, sizeof(record.value2));
        WriteBytes(block, Member::Value8, record.value8[0], sizeof(record.value8[0]));
        nn::util::CopyMemory(block.GetMemberAddress(Member::Value8) + block.GetMemberStride(Member::Value8) * sizeof(u32),
                             record.value8[1], sizeof(record.value8[1]));
        WriteBytes(block, Member::Value9, record.value9, sizeof(record.value9));
        WriteBytes(block, Member::Value10, &value10, sizeof(value10));
        block.FlushCurrentCopy();
    }
}

}  // namespace gsys
