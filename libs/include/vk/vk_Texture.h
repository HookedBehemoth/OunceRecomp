// A texture: a part of a memory pool that the GPU reads, or draws into, as an image.
#pragma once

#include "nn/types.h"
#include "nvn/nvn_Enum.h"
#include "vk/vk_TextureLayout.h"

namespace nn::gfx {
struct TextureDesc;
}  // namespace nn::gfx

namespace vk {
struct Image;   // (the renderer's: libs/src/vk/vk_image.h)
}

namespace vk {

class MemoryPool;
struct TextureContent;   // (vk_Assets.h)

/// The description as a texture keeps it. Fatal for the stencil of a depth texture, and for no swizzle
TextureShape MakeShape(const nn::gfx::TextureDesc& desc);
/// What a texture takes of its pool, in bytes
struct TextureStorageSize {
    u64 size;   // (0: a format that is not known, which is logged)
    u64 alignment;
};
TextureStorageSize MeasureTexture(const nn::gfx::TextureDesc& desc);
/// The kind of memory a texture takes of a virtual pool, a number of our own: 0 a buffer texture, 1 any other
s32 GetStorageClass(nvn::TextureTarget target);

/// A texture in the room the game's classes give NVN's (0x80 bytes: agl keeps its reference count right after). All zero, as
/// the game clears it, it is none.
///
/// Its serial names it for the renderer: one per making, and kept when its storage moves. Any thread may make or end one;
/// what a list may still use of it is the renderer's to keep
class Texture {
public:
    /// A texture of the description in the pool at the offset (without a pool: at address 0), which the renderer is told of.
    /// One that the object still holds ends first. The maker is named in the log and in errors: a string that stays. Fatal in a
    /// pool that has ended, and for the stencil of a depth texture
    void Initialize(const nn::gfx::TextureDesc& desc, const MemoryPool* pPool, s64 offset, const char* pMaker);
    /// ... of a content that is not the storage's
    void Initialize(const nn::gfx::TextureDesc& desc, const MemoryPool* pPool, s64 offset, const char* pMaker, const TextureContent& content);
    /// The same texture in other storage: its serial and its image stay, and so do the views and the descriptors of it. Fatal
    /// for no texture
    void Move(const MemoryPool* pPool, s64 offset);
    /// The end of the texture, if the object holds one. (The serial stays readable: a list may name the object still)
    void Finalize();

    bool IsInitialized() const { return m_Magic == kMagic && m_Serial != 0; }
    const TextureShape& GetShape() const { return m_Shape; }
    const TextureLayout& GetLayout() const { return m_Layout; }
    nvn::TextureTarget GetTarget() const { return m_Shape.target; }
    nvn::Format GetFormat() const { return m_Shape.format; }
    nvn::TextureFlags GetFlags() const { return m_Shape.flags; }
    s32 GetWidth() const { return static_cast<s32>(m_Shape.width); }
    s32 GetHeight() const { return static_cast<s32>(m_Shape.height); }
    /// (a 3D texture's depth, or an array's layers)
    s32 GetDepth() const { return static_cast<s32>(m_Shape.depth); }
    s32 GetLevels() const { return static_cast<s32>(m_Shape.levels); }
    s32 GetSamples() const { return m_Shape.samples; }
    u32 GetStride() const { return m_Shape.stride; }
    /// The component that channel 0..3 (red, green, blue, alpha) reads
    nvn::TextureSwizzle GetSwizzle(s32 channel) const {
        const u32 components[] = {m_Shape.swizzleR, m_Shape.swizzleG, m_Shape.swizzleB, m_Shape.swizzleA};
        return static_cast<nvn::TextureSwizzle>(components[channel]);
    }
    u64 GetStorageSize() const { return m_Layout.size; }
    u64 GetGpuAddress() const { return m_GpuAddress; }
    /// Its place in its pool
    s64 GetOffset() const { return m_Offset; }
    u64 GetSerial() const { return m_Serial; }
    /// Its image, which it holds one count of from its making to its end; a move keeps it. Null: a buffer texture, or one that
    /// has no image of its own
    vk::Image* GetImage() const { return m_pImage; }

    /// The object as a display-list capture keeps it, whose list holds the image: no texture to end or to move
    Texture MakeKeptCopy() const;
    bool IsKeptCopy() const { return m_Magic == kKeptMagic; }

private:
    friend struct TextureLayoutAssert;
    static constexpr u32 kMagic = 0x00584554;       // "TEX"
    static constexpr u32 kKeptMagic = 0x4b584554;   // "TEXK"

    void Place(const MemoryPool* pPool, s64 offset);

    u32 m_Magic;
    TextureShape m_Shape;
    [[maybe_unused]] u8 m_Reserved2c[4];
    vk::Image* m_pImage;
    TextureLayout m_Layout;
    u64 m_GpuAddress;
    const MemoryPool* m_pPool;
    s64 m_Offset;
    u64 m_Serial;
};
static_assert(sizeof(Texture) == 0x80 && alignof(Texture) == 8);
struct TextureLayoutAssert {
    static_assert(NN_OFFSETOF(Texture, m_Shape) == 0x04);
    static_assert(NN_OFFSETOF(Texture, m_pImage) == 0x30);
    static_assert(NN_OFFSETOF(Texture, m_Layout) == 0x38);
    static_assert(NN_OFFSETOF(Texture, m_GpuAddress) == 0x60);
    static_assert(NN_OFFSETOF(Texture, m_pPool) == 0x68);
    static_assert(NN_OFFSETOF(Texture, m_Offset) == 0x70);
    static_assert(NN_OFFSETOF(Texture, m_Serial) == 0x78);
};

/// What vk::Texture tells of a texture: it is made (for its maker, a string that stays), its storage has moved with its image
/// the same, or it ends. The record is read before the call returns.
/// A texture that is made gets its image with one count, which its end gives back (null: it has none)
vk::Image* TextureMade(const Texture& texture, const char* pMaker, const TextureContent& content);
void TextureEnded(const Texture& texture);
/// Whether the texture has the image of the one whose storage it lies in, or cannot share it (their shapes differ)
bool ShowsImageOf(const Texture& texture, const Texture& over);
/// agl let go of the texture into its cache (registered still, its texels kept), or took it back: counted, nothing goes
void TextureCached(const Texture& texture, bool isCached);
/// The bytes of the texture's image that go with it: 0 when another texture has the image too
u64 GetImageBytes(const Texture& texture);

/// Asked before a texture is made, moved or ended (null: nobody): false, it is not. For ounce's twin, whose processes share the GPU
extern bool (*g_pBeforeTextureWork)();

}  // namespace vk
