#include <cstring>

#include "gsys/gsys_BakeMaterials.h"
#include "nn/util/util_Hash.h"

namespace gsys {

BakeKey MakeBakeKey(const char* pId) {
    const usize length = std::strlen(pId);
    return {nn::util::CalculateMurmurHash64A(pId, length, 0), nn::util::CalculateMurmur3Hash32(pId, 0)};
}

}  // namespace gsys
