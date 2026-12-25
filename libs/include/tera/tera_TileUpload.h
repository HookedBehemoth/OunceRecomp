#pragma once

#include "tera/tera_System.h"

namespace tera {

// Changes the memory sizes of textures: {alignment, size}
class TextureSizeHook {
public:
    virtual void ChangeGpuSize(u32* sizes, Descriptor* desc) = 0;
    virtual void ChangeCpuSize(u32* sizes, Descriptor* desc) = 0;

    static TextureSizeHook* s_pInstance;
};

}  // namespace tera
