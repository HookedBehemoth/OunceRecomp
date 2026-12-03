#pragma once

#include "agl/agl_DrawContext.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

// Shapes that the GPU reads from a block, an element each (what they are for is U)

namespace gsys {

struct ShapeUniform {
    nn::util::Float4 unk00{};   // +0x00
    nn::util::Float4 unk10{};   // +0x10
};

/// The virtual functions not named here are U
class BlockShape {
public:
    virtual void Virtual0() {}
    virtual void Virtual1() {}
    virtual void Virtual2() {}
    virtual void Virtual3() {}
    /// Writes the shape into an element of the block
    virtual void WriteElement(const agl::UniformBlock& block, u32 element) const;
    virtual void Virtual5() {}
    virtual void Virtual6() {}
    virtual void Virtual7() {}
    virtual void Virtual8() {}
    virtual ShapeUniform GetUniform() const;

    /// WriteElement, for a shape the game made too
    void AskWriteElement(const agl::UniformBlock& block, u32 element) const;
    /// On to its next frame
    void AdvanceFrame() {
        const u32 next = frame + 1u;
        frame = static_cast<u8>(frameCount != 0 ? next % frameCount : next);
    }

    u8 reserved08[6] = {};
    u8 frameCount = 0;            // +0x0e
    u8 frame = 0;                 // +0x0f
    u8 reserved10[0x70] = {};
    nn::util::Float3 position{};  // +0x80
    f32 unk8c = 0.0f;             // +0x8c
    f32 unk90 = 0.0f;             // +0x90
};
static_assert(NN_OFFSETOF(BlockShape, position) == 0x80);
static_assert(NN_OFFSETOF(BlockShape, frameCount) == 0x0e);

struct ShapeBlock {
    static constexpr u8 Flag_On = 1u << 0;

    u8 flags = 0;                        // +0x00
    u8 reserved01[7] = {};
    u32 shapeCount = 0;                  // +0x08
    u8 pad0c[4] = {};
    BlockShape* const* ppShapes = nullptr;   // +0x10
    agl::ShaderStorageBlock block;       // +0x18
    u8 reserveda8[0xc] = {};
    u8 blockCopy = 0;                    // +0xb4

    /// Every shape into the block's other copy
    void Update();
};
static_assert(NN_OFFSETOF(ShapeBlock, block) == 0x18);
static_assert(NN_OFFSETOF(ShapeBlock, blockCopy) == 0xb4);

}  // namespace gsys
