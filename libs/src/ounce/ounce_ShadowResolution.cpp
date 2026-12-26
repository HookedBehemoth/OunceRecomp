#include "ounce/ounce_ShadowResolution.h"

#include <algorithm>

#include "nn/util/util_BitUtil.h"
#include "ounce/ounce_SettingKeys.h"

namespace ounce {

namespace {

constexpr f32 kScales[] = {0.5f, 1.0f, 2.0f, 4.0f};   // (both settings' choices)

struct Choices {
    int sun, local;
};
Choices GetChoices() {
    const host::Settings& settings = host::GetSettings();
    return {settings.Get(setting::SHADOW_RESOLUTION), settings.Get(setting::LOCAL_SHADOW_RESOLUTION)};
}
const Choices& GetBootChoices() {
    static const Choices s_Choices = GetChoices();
    return s_Choices;
}

/// The bytes that square maps of the game's size grow by, held to a largest size
constexpr u64 GetGrowth(f32 scale, u32 size, u32 largest, u32 bytesATexel, u32 maps) {
    if (scale <= 1.0f) return 0;
    const u64 scaled = std::min(static_cast<u32>(static_cast<f32>(size) * scale), largest);
    return (scaled * scaled - u64{size} * size) * bytesATexel * maps;
}

}  // namespace

f32 GetSunShadowScale() { return kScales[std::min(GetChoices().sun, GetBootChoices().sun)]; }
f32 GetLocalShadowScale() { return kScales[std::min(GetChoices().local, GetBootChoices().local)]; }

u64 GetShadowPoolGrowth() {
    // The sun's array (D16, three cascades) at the largest size of the game's table, and four maps of local lights (D32F; three was the
    // most seen at once, in Kokiri Forest) at the largest of its size classes
    const u64 sun = GetGrowth(kScales[GetBootChoices().sun], 2200, 8192, 2, 3), local = GetGrowth(kScales[GetBootChoices().local], 2432, 4096, 4, 4);
    return nn::util::AlignUp(sun + local, u64{1} << 20);
}

}  // namespace ounce
