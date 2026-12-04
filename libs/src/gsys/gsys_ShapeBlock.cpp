#include "gsys/gsys_ShapeBlock.h"

#include "engine/engine_Calls.h"
#include "engine/engine_Virtual.h"
#include "nn/util/util_Memory.h"

namespace gsys {
namespace {

void WriteMember(const agl::UniformBlock& block, u32 element, s32 member, const nn::util::Float4& value) {
    u8* pElement = block.GetMemberAddress(member) + static_cast<u64>(block.GetAlignedSize()) * element;
    nn::util::CopyMemory(pElement, &value, sizeof(value));
}

}  // namespace

ShapeUniform BlockShape::GetUniform() const {
    return {{position.x, position.y, position.z, unk90}, {unk8c + unk8c, 0.0f, 0.0f, 0.0f}};
}

void BlockShape::WriteElement(const agl::UniformBlock& block, u32 element) const {
    const ShapeUniform uniform = GetUniform();
    WriteMember(block, element, 0, uniform.unk00);
    WriteMember(block, element, 1, uniform.unk10);
}

void BlockShape::AskWriteElement(const agl::UniformBlock& block, u32 element) const {
    constexpr usize Virtual_WriteElement = 4;
    if (engine::IsEngineObject(this)) {
        engine::CallVirtual<void>("block_shape_write", Virtual_WriteElement, this, &block, element);
    } else {
        WriteElement(block, element);
    }
}

void ShapeBlock::Update() {
    if ((flags & Flag_On) == 0) return;
    blockCopy = static_cast<u8>(1 - blockCopy);
    block.SetCurrentCopy(blockCopy);
    for (u32 i = 0; i < shapeCount; i++) {
        BlockShape& shape = *ppShapes[i];
        shape.AskWriteElement(block, i);
        shape.AdvanceFrame();
        block.FlushElement(i);
    }
}

}  // namespace gsys
