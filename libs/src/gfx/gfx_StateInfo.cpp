#include "nn/gfx/gfx_StateInfo.h"

#include <algorithm>

namespace nn::gfx {

void SamplerInfo::SetDefault() {
    *this = {};
    addressU = addressV = addressW = 2;   // clamp to the edge
    maxAnisotropy = 1;
    filterMode = 0x2a;                    // linear
    minLod = -1000.0f;
    maxLod = 1000.0f;
}

u64 VertexStateInfo::CalcMemorySize() const {
    s32 maxLocation = -1;
    for (s32 i = 0; i < attributeCount; ++i) {
        const VertexAttributeStateInfo& attribute = pAttributes[i];
        const bool isNamed = attribute.location < 0 || attribute.pName != nullptr;   // the shader knows the location
        maxLocation = isNamed ? MaxLocation : std::max<s32>(maxLocation, attribute.location);
    }
    return static_cast<u64>(maxLocation + 1) * 4 + bufferCount * 8u;
}

}  // namespace nn::gfx
