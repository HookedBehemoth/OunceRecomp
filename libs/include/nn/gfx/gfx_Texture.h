#pragma once

#include "nn/types.h"

namespace nn::gfx {

// nn::gfx's NVN texture objects as the engine keeps them (gfx_texture_initialize, gfx_texture_view_initialize in OoT):
// a state byte, a flag byte, then a pointer to the NVN object, which the gfx object holds in itself right after.
// Only that head is typed here; the NVN objects are opaque (the integration reads them through the NVN procs).

/// nn::gfx::Texture (TextureImpl<NVN>): the NVNtexture is at +0x10 and m_pNvnTexture points at it.
class Texture {
public:
    bool IsInitialized() const { return m_State != 0; }
    void* GetNvnTexture() const { return m_pNvnTexture; }

protected:
    u8 m_State = 0;                 // +0x00: 1 once initialized
    u8 m_Flags = 0;                 // +0x01: bit 0 cleared by Initialize
    u8 m_Reserved02[6] = {};        // +0x02
    void* m_pNvnTexture = nullptr;  // +0x08: this + 0x10

    friend struct TextureLayoutAssert;
};

/// nn::gfx::TextureView (TextureViewImpl<NVN>): the texture's NVNtexture, then the NVNtextureView at +0x18 that
/// m_pNvnTextureView points at.
class TextureView {
public:
    bool IsInitialized() const { return m_State != 0; }
    const void* GetNvnTexture() const { return m_pNvnTexture; }
    void* GetNvnTextureView() const { return m_pNvnTextureView; }

protected:
    u8 m_State = 0;                       // +0x00
    u8 m_Flags = 0;                       // +0x01
    u8 m_Reserved02[6] = {};              // +0x02
    const void* m_pNvnTexture = nullptr;  // +0x08: the viewed Texture's NVNtexture
    void* m_pNvnTextureView = nullptr;    // +0x10: this + 0x18

    friend struct TextureLayoutAssert;
};

/// A Texture with NVN's object in it
class TextureObject : public Texture {
public:
    void* GetStorage() { return m_Storage; }
    void SetInitialized() {
        m_pNvnTexture = m_Storage;
        m_Flags = static_cast<u8>(m_Flags & ~1u);
        m_State = 1;
    }
    void SetFinalized() {
        m_pNvnTexture = nullptr;
        m_State = 0;
    }

private:
    u8 m_Storage[0xc8] = {};   // +0x10
};
static_assert(sizeof(TextureObject) == 0xd8);

/// A TextureView with NVN's object in it
class TextureViewObject : public TextureView {
public:
    void* GetStorage() { return m_Storage; }
    void SetInitialized(const void* pNvnTexture) {
        m_pNvnTexture = pNvnTexture;
        m_pNvnTextureView = m_Storage;
        m_Flags = static_cast<u8>(m_Flags & ~1u);
        m_State = 1;
    }
    void Finalize() {
        m_State = 0;
        m_pNvnTexture = nullptr;
        m_pNvnTextureView = nullptr;
    }

private:
    u8 m_Storage[0x30] = {};   // +0x18
};
static_assert(sizeof(TextureViewObject) == 0x48);

/// nn::gfx::Sampler: known only by address here (samplers are registered by description, not read).
class Sampler;

struct TextureLayoutAssert {
    static_assert(NN_OFFSETOF(Texture, m_Flags) == 0x01);
    static_assert(NN_OFFSETOF(Texture, m_pNvnTexture) == 0x08);
    static_assert(NN_OFFSETOF(TextureView, m_pNvnTexture) == 0x08);
    static_assert(NN_OFFSETOF(TextureView, m_pNvnTextureView) == 0x10);
};

}  // namespace nn::gfx
