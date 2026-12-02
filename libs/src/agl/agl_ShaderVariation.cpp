// The variation of a shader program by its options' values.
#include "agl/agl_Draw.h"

#include <cstring>

namespace agl {

s32 ShaderProgramVariations::FindVariation(s32 count, const char* const* ppNames, const char* const* ppValues, s32 current) const {
    s32 rest = current == -1 ? 0 : current;
    s32 found = 0;
    for (u32 i = 0; i < optionCount; ++i) {
        const ShaderProgramOption& option = pOptions[i];
        // The option's value in the current variation, or the first named one among its values
        s32 value = option.stride != 0 ? rest / option.stride : 0;
        rest -= value * option.stride;
        for (s32 name = 0; name < count; ++name) {
            if (std::strcmp(option.pName, ppNames[name]) != 0) continue;
            for (u32 k = 0; k < option.valueCount; ++k) {
                if (std::strcmp(option.ppValues[k], ppValues[name]) == 0) {
                    value = static_cast<s32>(k);
                    break;
                }
            }
            break;
        }
        found += value * option.stride;
    }
    return found;
}

}  // namespace agl
