#include "agl/agl_DrawContext.h"

#include <algorithm>

#include "nn/util/util_Memory.h"
#include "nvn/nvn_Procs.h"

namespace agl::detail {
// (a pool made by the game is flushed; the memory of any other is coherent)
__attribute__((weak)) void FlushMappedRange(MemoryPool* pPool, s64 offset, s64 size) {
    const nvn::Procs& nvn = nvn::GetProcs();
    if (nvn.MemoryPoolFlushMappedRange == nullptr || !pPool->HasNvnMemoryPool()) return;
    nvn.MemoryPoolFlushMappedRange(pPool->GetNvnMemoryPool(), offset, static_cast<u64>(size));
}
__attribute__((weak)) void InvalidateMappedRange(MemoryPool* pPool, s64 offset, s64 size) {
    const nvn::Procs& nvn = nvn::GetProcs();
    if (nvn.MemoryPoolInvalidateMappedRange == nullptr || !pPool->HasNvnMemoryPool()) return;
    nvn.MemoryPoolInvalidateMappedRange(pPool->GetNvnMemoryPool(), offset, static_cast<u64>(size));
}
}  // namespace agl::detail

namespace agl {

bool DrawContext::SetGeometryMode(const ShapeResource& shape) {
    const u8 mode = shape.geometryMode;
    const u8 last = geometryMode;
    if (mode != last) {
        geometryMode = mode;
        const u32 f = flags;
        if (mode == GeometryMode::kMode1 || (f & ContextFlag::kGeometryMode1) != 0) {
            flags = (f & ~ContextFlag::kGeometryMode1) |
                    (mode == GeometryMode::kMode1 ? ContextFlag::kGeometryMode1 : 0u);
        }
    }
    return mode != last;
}

bool SetGeometryMode(DrawContext& ctx, const ShapeResource& shape) {
    return ctx.SetGeometryMode(shape);
}

nn::gfx::ShaderStage ToGfxShaderStage(nvn::ShaderStage stage) {
    switch (stage) {
        case nvn::ShaderStage::Vertex:
            return nn::gfx::ShaderStage_Vertex;
        case nvn::ShaderStage::Fragment:
            return nn::gfx::ShaderStage_Pixel;
        case nvn::ShaderStage::Geometry:
            return nn::gfx::ShaderStage_Geometry;
        case nvn::ShaderStage::Compute:
            return nn::gfx::ShaderStage_Compute;
        case nvn::ShaderStage::Task:
            return static_cast<nn::gfx::ShaderStage>(7);
        case nvn::ShaderStage::Mesh:
            return static_cast<nn::gfx::ShaderStage>(8);
        case nvn::ShaderStage::Stage8:
            return static_cast<nn::gfx::ShaderStage>(6);
        case nvn::ShaderStage::TessControl:
            return nn::gfx::ShaderStage_Hull;
        case nvn::ShaderStage::TessEvaluation:
            return nn::gfx::ShaderStage_Domain;
    }
    return nn::gfx::ShaderStage_Vertex;
}





bool UniformBlock::Bind(nn::gfx::CommandBuffer* pCmd, u32 location, s32 element) const {
    const u8 copies = m_Copies;
    const u64 base = m_BaseAddress;
    const u16 elements = m_ElementCount;
    const u32 size = m_Size;

    const u32 alignFirst = AskAlignment();
    const u32 padded = size + alignFirst - 1u;
    const u32 alignment = AskAlignment();

    if (location == LocationWord::kNone) return false;

    const u32 member = padded & (0u - alignment);
    const u32 index32 =
        static_cast<u32>(elements) * static_cast<u32>(copies >> kCurrentCopyShift) + static_cast<u32>(element);
    const s64 index = static_cast<s64>(static_cast<s32>(index32));
    const u64 address = static_cast<u64>(member) * static_cast<u64>(index) + base;
    const usize boundSize = static_cast<usize>(m_Size);

    const s32 slot0 = static_cast<s8>(static_cast<u8>(location));
    const s32 slot1 = static_cast<s8>(static_cast<u8>(location >> LocationWord::kSlot1Shift));
    const s32 slot2 = static_cast<s8>(static_cast<u8>(location >> LocationWord::kSlot2Shift));
    const bool b0Set = (location & LocationWord::kNoSlot) != LocationWord::kNoSlot;
    const bool b1Set = ((location >> LocationWord::kSlot1Shift) & LocationWord::kNoSlot) != LocationWord::kNoSlot;
    const bool fragment = (location >> LocationWord::kModeHighShift) >= LocationWord::kModeHigh &&
                          ((location >> LocationWord::kSlot2Shift) & LocationWord::kNoSlot) != LocationWord::kNoSlot;
    const auto mode = static_cast<LocationMode>(location >> LocationWord::kModeShift);

    if (mode == LocationMode::kGraphics) {
        if (b0Set) BindStage(pCmd, nvn::ShaderStage::Vertex, slot0, address, boundSize);
        if (fragment) BindStage(pCmd, nvn::ShaderStage::Fragment, slot2, address, boundSize);
        if (b1Set) BindStage(pCmd, nvn::ShaderStage::Geometry, slot1, address, boundSize);
        return true;
    }
    if (mode == LocationMode::kMesh) {
        if (fragment) BindStage(pCmd, nvn::ShaderStage::Fragment, slot2, address, boundSize);
        if (b0Set) BindStage(pCmd, nvn::ShaderStage::Task, slot0, address, boundSize);
        if (b1Set) BindStage(pCmd, nvn::ShaderStage::Mesh, slot1, address, boundSize);
        return true;
    }
    if (mode == LocationMode::kAllStages) {
        if (!b0Set) return true;
        BindStage(pCmd, nvn::ShaderStage::Vertex, slot0, address, boundSize);
        BindStage(pCmd, nvn::ShaderStage::Fragment, slot0, address, boundSize);
        BindStage(pCmd, nvn::ShaderStage::Geometry, slot0, address, boundSize);
        BindStage(pCmd, nvn::ShaderStage::Compute, slot0, address, boundSize);
        BindStage(pCmd, nvn::ShaderStage::Task, slot0, address, boundSize);
        BindStage(pCmd, nvn::ShaderStage::Mesh, slot0, address, boundSize);
        return true;
    }
    if (fragment) BindStage(pCmd, nvn::ShaderStage::Fragment, slot2, address, boundSize);
    if (mode == LocationMode::kCompute) {
        if (b0Set) BindStage(pCmd, nvn::ShaderStage::Compute, slot0, address, boundSize);
    } else if (mode == LocationMode::kStage8) {
        if (b0Set) BindStage(pCmd, nvn::ShaderStage::Stage8, slot0, address, boundSize);
    }
    return true;
}

bool BindTextureLocation(nn::gfx::CommandBuffer* pCmd, u32 location, const nn::gfx::DescriptorSlot& textureSlot,
                         const nn::gfx::DescriptorSlot& samplerSlot) {
    if (!pCmd || location == LocationWord::kNone) return false;

    const s32 slot0 = static_cast<s8>(static_cast<u8>(location));
    const s32 slot1 = static_cast<s8>(static_cast<u8>(location >> LocationWord::kSlot1Shift));
    const s32 slot2 = static_cast<s8>(static_cast<u8>(location >> LocationWord::kSlot2Shift));
    const bool b0Set = (location & LocationWord::kNoSlot) != LocationWord::kNoSlot;
    const bool b1Set = ((location >> LocationWord::kSlot1Shift) & LocationWord::kNoSlot) != LocationWord::kNoSlot;
    const bool fragment = (location >> LocationWord::kModeHighShift) >= LocationWord::kModeHigh &&
                          ((location >> LocationWord::kSlot2Shift) & LocationWord::kNoSlot) != LocationWord::kNoSlot;
    const auto mode = static_cast<LocationMode>(location >> LocationWord::kModeShift);

    auto bind = [&](nvn::ShaderStage stage, s32 slot) {
        pCmd->SetTextureAndSampler(slot, ToGfxShaderStage(stage), textureSlot, samplerSlot);
    };

    if (mode == LocationMode::kGraphics) {
        if (b0Set) bind(nvn::ShaderStage::Vertex, slot0);
        if (fragment) bind(nvn::ShaderStage::Fragment, slot2);
        if (b1Set) bind(nvn::ShaderStage::Geometry, slot1);
        return true;
    }
    if (mode == LocationMode::kMesh) {
        if (fragment) bind(nvn::ShaderStage::Fragment, slot2);
        if (b0Set) bind(nvn::ShaderStage::Task, slot0);
        if (b1Set) bind(nvn::ShaderStage::Mesh, slot1);
        return true;
    }
    if (mode == LocationMode::kAllStages) {
        if (!b0Set) return true;
        bind(nvn::ShaderStage::Vertex, slot0);
        bind(nvn::ShaderStage::Fragment, slot0);
        bind(nvn::ShaderStage::Geometry, slot0);
        bind(nvn::ShaderStage::Compute, slot0);
        bind(nvn::ShaderStage::Task, slot0);
        bind(nvn::ShaderStage::Mesh, slot0);
        return true;
    }
    if (fragment) bind(nvn::ShaderStage::Fragment, slot2);
    if (mode == LocationMode::kCompute) {
        if (b0Set) bind(nvn::ShaderStage::Compute, slot0);
    } else if (mode == LocationMode::kStage8) {
        if (b0Set) bind(nvn::ShaderStage::Stage8, slot0);
    }
    return true;
}

}  // namespace agl
