#pragma once

#include "nn/os/os_Mutex.h"
#include "nn/util/util_EnumFlags.h"
#include "tera/tera_System.h"

namespace tera {

/// GpuTextureLayout::flags
enum class GpuTextureLayoutFlag : u8 {
    None = 0,
    Unk2 = 1u << 2,
};
NN_UTIL_ENUM_FLAGS(GpuTextureLayoutFlag)

// What a GPU texture looks like, and the memory it needs
struct GpuTextureLayout {
    static constexpr u16 Kind_2D = 1;
    static constexpr u16 Kind_2DArray = 4;

    u16 width;          // +0x00
    u16 height;         // +0x02
    u16 layers;         // +0x04
    u16 nvn_format;     // +0x06
    u8 unk_08;
    u8 level_count;     // +0x09
    u16 kind;           // +0x0a
    u8 unk_0c[0x4];
    u64 size;           // +0x10
    u32 align;          // +0x18
    u32 unk_1c;         // +0x1c: added to the size
    u8 swizzle[4];      // +0x20: which channel red, green, blue and alpha show
    GpuTextureLayoutFlag flags;           // +0x24
    u8 unk_25;
    u16 stride;         // +0x26

    // The engine's (f_80057c40, it asks the driver; not ported): the size and the alignment
    void FindMemorySize();
};
static_assert(NN_OFFSETOF(GpuTextureLayout, kind) == 0x0a);
static_assert(NN_OFFSETOF(GpuTextureLayout, align) == 0x18);
static_assert(NN_OFFSETOF(GpuTextureLayout, flags) == 0x24);
static_assert(sizeof(GpuTextureLayout) == 0x28);

// A part of a texture, for a write from the CPU
struct TexelBox {
    u32 size[3];     // +0x00: the last is the layers
    u32 offset[3];   // +0x0c
    u32 level;       // +0x18
};
static_assert(sizeof(TexelBox) == 0x1c);

// A texture made in given memory
struct GpuTexture {
    static constexpr s32 kNoSlot = -1;

    u8 unk_00[0x40];
    GpuTextureLayout layout;        // +0x40
    s32 slot;                       // +0x68: its counted slot
    u8 unk_6c[0xb8 - 0x6c];
    u8 format;                      // +0xb8
    u8 full_level_count;            // +0xb9: down to one texel
    u8 unk_ba;
    u8 unk_bb[0x5];

    // Make is the engine's (f_80065b10, it calls the driver); WriteTexels is agl::WriteTexels with TexelPath_Direct
    void Make(const StreamGpuMemory& place, u32 a);
    void WriteTexels(const TexelBox& box, const u8* texels);
};
static_assert(NN_OFFSETOF(GpuTexture, layout) == 0x40);
static_assert(NN_OFFSETOF(GpuTexture, slot) == 0x68);
static_assert(NN_OFFSETOF(GpuTexture, format) == 0xb8);
static_assert(sizeof(GpuTexture) == 0xc0);

// Changes the memory sizes of textures: {alignment, size}
class TextureSizeHook {
public:
    virtual void ChangeGpuSize(u32* sizes, Descriptor* desc) = 0;
    virtual void ChangeCpuSize(u32* sizes, Descriptor* desc) = 0;

    static TextureSizeHook* s_pInstance;
};

// The slots of textures, each with a count of its users
struct TextureSlots {
    struct Slot {
        s32 uses;   // +0x00
        u8 unk_04[0x24];
    };
    static_assert(sizeof(Slot) == 0x28);

    // Slots without users; they are freed later
    struct FreedList {
        s32 count;      // +0x0
        s32 capacity;   // +0x4
        Slot** items;   // +0x8
    };

    u8 unk_000[0x9d0];
    nn::os::MutexType mutex;   // +0x9d0
    u32 slot_count;            // +0x9f0
    u8 unk_9f4[0x4];
    Slot* slots;               // +0x9f8
    FreedList freed[2];        // +0xa00: one of them is filled
    u8 unk_a20[0xa60 - 0xa20];
    u8 current_list;           // +0xa60
    u8 unk_a61;
    s16 first_slot;            // +0xa62: the number of the first one
    u8 unk_a64[0x4];
    s32 used_count;            // +0xa68

    void Release(s32 slot);

    static TextureSlots* s_pInstance;
};
static_assert(NN_OFFSETOF(TextureSlots, mutex) == 0x9d0);
static_assert(NN_OFFSETOF(TextureSlots, slots) == 0x9f8);
static_assert(NN_OFFSETOF(TextureSlots, current_list) == 0xa60);
static_assert(NN_OFFSETOF(TextureSlots, used_count) == 0xa68);

}  // namespace tera
