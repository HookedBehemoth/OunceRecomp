#pragma once

#include "tera/tera_System.h"

namespace tera {

// Changes the memory sizes of textures: {alignment, size}
struct GUEST_CLASS() TextureSizeHook {
    GUEST_VIRTUAL(0x0) void ChangeGpuSize(u32* sizes, Descriptor* desc);
    GUEST_VIRTUAL(0x8) void ChangeCpuSize(u32* sizes, Descriptor* desc);

    static TextureSizeHook* s_pInstance;
};

}  // namespace tera
