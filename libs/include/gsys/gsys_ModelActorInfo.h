#pragma once

#include "gsys/gsys_ModelUnit.h"

namespace gsys {

/// The actor table's record of a name, or null (actor_info_lookup, not ported)
const ActorInfoRecord* FindActorInfo(const char* pName);

}  // namespace gsys
