#include <cstring>

#include "game/game_PreActorBakes.h"
#include "nn/util/util_Hash.h"
#include "sead/sead_SafeString.h"

namespace game {

gsys::BakeKey MakeBakeKey(u64 id, u32 number) {
    sead::FixedSafeString<27> text;
    text.format("%llu_%u", static_cast<unsigned long long>(id), number);
    const char* pText = text.cstr();
    return {nn::util::CalculateMurmurHash64A(pText, std::strlen(pText), 0), nn::util::CalculateMurmur3Hash32(pText, 0)};
}

}  // namespace game
