#pragma once

#include <atomic>

#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/types.h"
#include "ui2d/ui2d_Pane.h"

namespace ui2d {

/// The memory a frame's constants are written to, from its start on; several threads write
struct ConstantRing {
    const nn::gfx::Buffer* pBuffer = nullptr;   // +0x00
    nn::gfx::GpuAddress address;                // +0x08
    u64 size = 0;                               // +0x18
    u64 alignment = 0;                          // +0x20
    u64 used = 0;                               // +0x28

    /// What was written where: the pointer is null when the memory is full
    struct Block {
        void* pData = nullptr;
        nn::gfx::GpuAddress address;
    };
    Block Allocate(usize blockSize, usize alignment);
    /// A copy of the data in it; the address stays as it was when the memory is full
    void Write(nn::gfx::GpuAddress& outAddress, const void* pData, usize dataSize, usize alignment);
    void Empty() { std::atomic_ref(used).store(0, std::memory_order_release); }
};
static_assert(NN_OFFSETOF(ConstantRing, used) == 0x28);
static_assert(sizeof(ConstantRing) == 0x30);

/// The memory of all constants: a pool of two halves, one for each frame. (`Swap`, then `Empty` of the half and of the scratch, as the screens begin)
struct ConstantMemory {
    static constexpr u32 FrameCount = 2;

    struct Sizes {
        u64 scratch = 0;
        u64 frame = 0;
    };
    struct Pool {
        void* pNvnPool = nullptr;       // +0x000: `storage`
        void* pMemory = nullptr;        // +0x008
        u8 storage[0x100] = {};         // +0x010
        u8 isInitialized = 0;           // +0x110
        u8 flags = 0;                   // +0x111
        u8 reserved112[0x0e] = {};

        static constexpr u8 Flag_Unk0 = 1u << 0;
    };
    static_assert(sizeof(Pool) == 0x120);
    struct Scratch {
        void* pMemory = nullptr;
        u64 size = 0;
        u64 used = 0;

        void Empty() { std::atomic_ref(used).store(0, std::memory_order_release); }
    };

    Pool pool;                            // +0x000
    nn::gfx::Buffer buffers[FrameCount];  // +0x120
    ConstantRing rings[FrameCount];       // +0x1b0
    Scratch scratch;                      // +0x210
    s8 frame = 0;                         // +0x228: the half that is written

    ConstantRing& GetRing() {
        const u8 index = static_cast<u8>(frame);
        return rings[index < FrameCount ? index : 0];
    }
    /// The next frame writes the other half
    void Swap() { frame = static_cast<s8>(FrameCount - 1 - static_cast<u32>(frame)); }
    /// The memory taken from the heap (f_80f6a950)
    void Init(void* pHeap, const Sizes& sizes);
};
static_assert(NN_OFFSETOF(ConstantMemory, rings) == 0x1b0);
static_assert(NN_OFFSETOF(ConstantMemory, frame) == 0x228);

/// A texture's place on a pane, as it is set
struct TextureTransform {
    f32 corners[8] = {};
    f32 scale[2] = {};
    f32 rotate = 0.0f;
    f32 translate[2] = {};
    f32 size[2] = {};   // the texture's
};
static_assert(sizeof(TextureTransform) == 0x3c);

/// The textures of a pane's constants: in pairs, for the shaders' layout rules
struct TexturePairConstants {
    struct Placement {
        f32 corners[8] = {};
        f32 matrix[8] = {};   // two axes, the place and two zeros
    };

    Placement first;       // +0x00
    f32 firstSize[2] = {};    // +0x40
    f32 secondSize[2] = {};   // +0x48
    Placement second;      // +0x50

    Placement& GetPlacement(s32 index) { return index == 0 ? first : second; }
    f32 (&GetSize(s32 index))[2] { return index == 0 ? firstSize : secondSize; }
};
static_assert(sizeof(TexturePairConstants) == 0x90);

/// All that a pane's shaders read of it: filled, then the parts that are used written
struct PaneConstants {
    static constexpr s32 MaxTextures = 6;
    static constexpr s32 MaxExtraVectors = 8;
    static constexpr usize TextureSize = 0x48;

    // the uniform block
    struct Uniform {
        f32 colorScale[4] = {};    // +0x00
        f32 colorOffset[4] = {};   // +0x10
        f32 alpha = 0.0f;          // +0x20
        f32 unk24 = 0.0f;
        u32 flags28 = 0;
        u32 unk2c = 0;
        u32 combiner[2] = {};      // +0x30
        u64 unk38 = 0;
    };
    static_assert(sizeof(Uniform) == 0x40);
    // the storage block
    struct Base {
        f32 matrix[3][4] = {};        // +0x00
        f32 cornerColors[4][4] = {};  // +0x30
        f32 size[2] = {};             // +0x70
        f32 unk78[2] = {};
    };
    static_assert(sizeof(Base) == 0x80);
    struct Text {
        u8 values[0x30] = {};
    };
    struct Mask {
        u8 values[0xd0] = {};
    };
    struct Projection {
        u8 values[0x180] = {};
    };
    struct Combiner {
        u8 values[0xc0] = {};
    };

    static constexpr u32 TextureCountMask = 7;
    static constexpr u32 Flag_Text = 1u << 3;
    static constexpr u32 Flag_Mask = 1u << 4;
    static constexpr u32 Flag_Combiner = 1u << 5;
    static constexpr u32 Flag_Projection = 1u << 6;
    static constexpr s32 ExtraVectorShift = 7;
    static constexpr u32 ExtraVectorMask = 0xf;

    Uniform uniform;                                  // +0x000
    Base base;                                        // +0x040
    TexturePairConstants textures[MaxTextures / 2];   // +0x0c0
    Text text;                                        // +0x270
    Mask mask;                                        // +0x2a0
    Projection projection;                            // +0x370
    Combiner combiner;                                // +0x4f0
    f32 extraVectors[MaxExtraVectors][4] = {};        // +0x5b0
    u32 flags = 0;                                    // +0x630

    s32 GetTextureCount() const { return static_cast<s32>(flags & TextureCountMask); }
    s32 GetExtraVectorCount() const { return static_cast<s32>(flags >> ExtraVectorShift & ExtraVectorMask); }
    void SetTextureCount(s32 count) { flags = (flags & ~TextureCountMask) | static_cast<u32>(count); }
    /// Written to the frame's memory: where it is (ui_constants_write)
    ConstantsRef Write(ConstantRing& ring, usize alignment) const;
};
static_assert(NN_OFFSETOF(PaneConstants, text) == 0x270);
static_assert(NN_OFFSETOF(PaneConstants, mask) == 0x2a0);
static_assert(NN_OFFSETOF(PaneConstants, projection) == 0x370);
static_assert(NN_OFFSETOF(PaneConstants, combiner) == 0x4f0);
static_assert(NN_OFFSETOF(PaneConstants, extraVectors) == 0x5b0);
static_assert(NN_OFFSETOF(PaneConstants, flags) == 0x630);

}  // namespace ui2d
