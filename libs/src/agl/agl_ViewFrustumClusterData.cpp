// The light clusters' data, cleared.
#include "agl/agl_ViewFrustumCluster.h"
#include "nn/util/util_Memory.h"

namespace agl {

void ViewFrustumCluster::ClearData(const ShaderStorageBlock& data) const {
    constexpr u32 kBytesPerCluster = 8;
    const u32 clusterCount = sizeX * sizeY * sizeZ * types;
    nn::util::FillMemory(data.GetMemberData(0), 0, clusterCount * kBytesPerCluster);
    data.FlushCurrentCopy();
}

}  // namespace agl
