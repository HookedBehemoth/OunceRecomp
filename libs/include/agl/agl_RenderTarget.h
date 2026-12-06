#pragma once

#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_TextureFormat.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/types.h"

// agl's textures and render targets as OoT's code reads them:
//  - TextureData (texdata_init_nvn_texture): the nn::gfx texture info at +0x10, the Texture and TextureView it made at
//    +0x80 / +0x88, the texture's id in the device's texture descriptor pool at +0x90 (desc_register_texture; -1 when
//    registration failed). Its size is not established.
//  - RenderTargetColor / RenderTargetDepth (draw_set_render_targets): the target's texture id at +0x70, the
//    NVNtextureView the render target binding passes at +0xc8, a pending view update at +0xd8 (its high bit a lock),
//    the layer at +0xdc and the mip level at +0xde the update sets on that view (virtual +0x18 otherwise).
//  - RenderBuffer (draw_set_render_targets): eight color targets at +0x20, the depth target at +0x60.

namespace agl {

struct JobHolder;

class TextureData {
public:
    nn::gfx::Texture* GetTexture() const { return m_pTexture; }
    nn::gfx::TextureView* GetTextureView() const { return m_pTextureView; }
    u16 GetWidth() const { return m_Width; }
    u16 GetHeight() const { return m_Height; }
    /// The least height a level can have: a 2D array's own, 1 for the others
    u32 GetMinHeight() const { return m_ImageDimension == 3 ? m_Height : 1; }
    s64 GetDescriptorSlot() const { return m_DescriptorSlot; }
    bool IsRegistered() const { return m_DescriptorSlot != -1; }

private:
    u8 m_Reserved00[0x10] = {};                   // +0x00
    u8 m_TextureInfo[0x30] = {};                  // +0x10: the nn::gfx::TextureInfo's first part (not typed here)
    u16 m_Width = 0;                              // +0x40
    u16 m_Height = 0;                             // +0x42
    u8 m_Reserved44[6] = {};                      // +0x44
    u16 m_ImageDimension = 0;                     // +0x4a (3: a 2D array)
    u8 m_Reserved4c[0x34] = {};                   // +0x4c
    nn::gfx::Texture* m_pTexture = nullptr;       // +0x80
    nn::gfx::TextureView* m_pTextureView = nullptr;  // +0x88
    s64 m_DescriptorSlot = -1;                    // +0x90

    friend struct RenderTargetLayoutAssert;
};

/// The common part of RenderTargetColor and RenderTargetDepth (0xe0 bytes).
class RenderTarget {
public:
    static constexpr u32 Dirty_Level = 1u << 0;
    static constexpr u32 Dirty_Layer = 1u << 1;
    static constexpr u32 Dirty_Texture = 1u << 2;
    static constexpr u32 Dirty_Zcull = 1u << 3;
    static constexpr u8 Flag_Multisample = 1u << 0;

    s32 GetTextureId() const { return texture.textureId; }
    bool HasTexture() const { return texture.textureId != -1; }
    void* GetNvnTextureView() { return view; }
    /// The target's texture (starts as a registered texture data)
    const RegisteredTextureData* GetTexture() const { return &texture; }
    /// Its view is made again when it is not 0 (agl_DirtyWord.h)
    u32& GetViewUpdate() { return dirty; }
    u16 GetLayer() const { return layer; }
    u8 GetMipLevel() const { return level; }
    u16 GetWidth() const { return texture.shape.width; }
    u16 GetHeight() const { return texture.shape.height; }
    u16 GetImageDimension() const { return texture.shape.type; }
    /// The level its view shows (a change makes the view again)
    void SetMipLevel(u32 newLevel) {
        if (newLevel == level) return;
        dirty |= 1;
        level = static_cast<u8>(newLevel);
    }
    /// The texture's agl format
    TextureFormat GetFormat() const { return texture.format; }

    /// Draws into the texture's level and layer
    void Show(const RegisteredTextureData& newTexture, u32 newLevel, u32 newLayer);
    /// What the target's class keeps of the texture, after it has changed
    void TellTextureChanged();

    const void* pVirtuals = nullptr;    // +0x00
    RegisteredTextureData texture;      // +0x08
    u8 view[0x10] = {};                 // +0xc8: the NVNtextureView bound as the target
    u32 dirty = 0xff;                   // +0xd8: (all of it at first) non-zero: the view needs the layer / level below (bit 31: a lock)
    u16 layer = 0;                      // +0xdc
    u8 level = 0;                       // +0xde
    u8 flags = 0;                       // +0xdf: Flag_*, of a color target
};

class RenderTargetColor : public RenderTarget {
public:
    // The engine's (f_809ec680): the target's view of the texture at the mip level and layer
    void ApplyTextureData(const TextureData* pData, u32 mipLevel, u32 layer);
};
class RenderTargetDepth : public RenderTarget {
public:
    // The engine's (f_80264e70): the target's view of the texture (its size, dimension and level)
    void ApplyTextureData(const TextureData* pData, u32 mipLevel, u32 layer);

    /// On memory that holds nothing yet; pNewVirtuals: the class's
    void Initialize(const void* pNewVirtuals, u32 newLevel, u32 newLayer);
    /// A depth target's memory for what the GPU skips
    void SetZcullMemory(const GPUMemAddress& newMemory);

    u32 zcullSize = 0;                  // +0xe0: of a depth target
    u32 zcullAlignment = 0;             // +0xe4
    GPUMemAddress zcullMemory{};        // +0xe8
};
using TargetData = RenderTargetDepth;

class RenderBuffer {
public:
    static constexpr s32 ColorTargetCount = 8;

    RenderTargetColor* GetRenderTargetColor(s32 index) const { return m_pColorTargets[index]; }
    RenderTargetDepth* GetRenderTargetDepth() const { return m_pDepthTarget; }
    void SetRenderTargetColor(s32 index, RenderTarget* pTarget) {
        m_pColorTargets[index] = static_cast<RenderTargetColor*>(pTarget);
    }
    void SetRenderTargetDepth(RenderTarget* pTarget) {
        m_pDepthTarget = static_cast<RenderTargetDepth*>(pTarget);
    }
    void SetVirtualSize(f32 width, f32 height) {
        m_VirtualSize[0] = width;
        m_VirtualSize[1] = height;
    }
    void SetPhysicalArea(f32 x0, f32 y0, f32 x1, f32 y1) {
        m_PhysicalArea[0] = x0;
        m_PhysicalArea[1] = y0;
        m_PhysicalArea[2] = x1;
        m_PhysicalArea[3] = y1;
    }
    /// Its targets show the mip level, its size and area are the level's (agl_RenderTarget.cpp, f_83550ec0)
    void SetMipLevel(u32 level);
    // The engine's (f_809ebaf0): pushed on the holder and its targets bound
    void Begin(JobHolder& holder, u32 unk) const;
    // The engine's (f_809f03f0): a barrier on the targets' textures (bits: nvn's order bits)
    void Barrier(JobHolder& holder, u64 bits) const;
    // The engine's (virtual +0x28 there, inlined in some callers): the holder's render buffer stack popped
    void End(JobHolder& holder) const;
    // The engine's (draw_set_render_targets): the targets bound
    void Bind(JobHolder& holder, u32 arg2, u32 arg3) const;

    void SetVtable(const void* pVtable) { m_pVtable = pVtable; }
    f32 GetVirtualWidth() const { return m_VirtualSize[0]; }
    f32 GetVirtualHeight() const { return m_VirtualSize[1]; }
    const f32 (&GetPhysicalArea() const)[4] { return m_PhysicalArea; }

private:
    const void* m_pVtable = nullptr;                              // +0x00 (the engine object's virtual table)
    f32 m_VirtualSize[2] = {};                                    // +0x08 (sead::FrameBuffer's)
    f32 m_PhysicalArea[4] = {};                                   // +0x10: min (x, y), max (x, y)
    RenderTargetColor* m_pColorTargets[ColorTargetCount] = {};    // +0x20
    RenderTargetDepth* m_pDepthTarget = nullptr;                  // +0x60

    friend struct RenderTargetLayoutAssert;
};

struct RenderTargetLayoutAssert {
    static_assert(NN_OFFSETOF(TextureData, m_TextureInfo) == 0x10);
    static_assert(NN_OFFSETOF(TextureData, m_Width) == 0x40);
    static_assert(NN_OFFSETOF(TextureData, m_ImageDimension) == 0x4a);
    static_assert(NN_OFFSETOF(TextureData, m_pTexture) == 0x80);
    static_assert(NN_OFFSETOF(TextureData, m_pTextureView) == 0x88);
    static_assert(NN_OFFSETOF(TextureData, m_DescriptorSlot) == 0x90);
    static_assert(NN_OFFSETOF(RenderTarget, texture) == 0x08);
    static_assert(NN_OFFSETOF(RenderTarget, view) == 0xc8);
    static_assert(NN_OFFSETOF(RenderTarget, dirty) == 0xd8);
    static_assert(NN_OFFSETOF(RenderTarget, layer) == 0xdc);
    static_assert(NN_OFFSETOF(RenderTarget, level) == 0xde);
    static_assert(sizeof(RenderTarget) == 0xe0);
    static_assert(sizeof(RenderTargetColor) == 0xe0);
    static_assert(NN_OFFSETOF(RenderTargetDepth, zcullSize) == 0xe0);
    static_assert(sizeof(RenderTargetDepth) == 0x108);
    static_assert(NN_OFFSETOF(RenderBuffer, m_VirtualSize) == 0x08);
    static_assert(NN_OFFSETOF(RenderBuffer, m_PhysicalArea) == 0x10);
    static_assert(NN_OFFSETOF(RenderBuffer, m_pColorTargets) == 0x20);
    static_assert(NN_OFFSETOF(RenderBuffer, m_pDepthTarget) == 0x60);
};

struct TextureSamplerData;
using TextureSampler = TextureSamplerData;

// The engine's (f_802aa8f0): the render buffer pushed on the holder, by name
void PushRenderBuffer(JobHolder& holder, const RenderBuffer& renderBuffer, const char* pName);

}  // namespace agl
