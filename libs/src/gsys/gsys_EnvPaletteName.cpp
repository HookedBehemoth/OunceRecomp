#include "gsys/gsys_EnvPaletteName.h"

#include <cstring>
#include <iterator>

namespace gsys {

f32 GetEnvPaletteStep(EnvPaletteSpeed speed) {
    constexpr f32 Steps[] = {1.0f / 1200.0f, 1.0f / 600.0f, 1.0f / 300.0f, 1.0f / 90.0f, 1.0f / 30.0f, 1.0f};
    const u32 index = static_cast<u32>(speed);
    return Steps[index < std::size(Steps) ? index : 0];
}

f32 StepTowards(f32 value, f32 target, f32 step) {
    if (value < target) {
        const f32 next = value + step;
        return next >= target || next < value ? target : next;
    }
    if (value > target) {
        const f32 next = value - step;
        return next <= target || value < next ? target : next;
    }
    return value;
}

void EnvLayerName::SetFromPath(const char* pPath) {
    if (*pPath == '\0') {
        Clear();
        return;
    }
    type = 1;
    const char* pSlash = std::strrchr(pPath, '/');
    const char* pName = pSlash != nullptr ? pSlash + 1 : pPath;
    const char* pDot = std::strchr(pName, '.');
    const usize length = pDot != nullptr ? static_cast<usize>(pDot - pName) : std::strlen(pName);
    name.copy(pName, static_cast<s32>(length));
}

}  // namespace gsys
