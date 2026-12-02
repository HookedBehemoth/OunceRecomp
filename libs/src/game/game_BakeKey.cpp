#include "game/game_PreActorBakes.h"
#include "sead/sead_SafeString.h"

namespace game {

gsys::BakeKey MakeBakeKey(u64 id, u32 number) {
    sead::FixedSafeString<26> text;
    text.format("%llu_%u", static_cast<unsigned long long>(id), number);
    return gsys::MakeBakeKey(text.cstr());
}

}  // namespace game
