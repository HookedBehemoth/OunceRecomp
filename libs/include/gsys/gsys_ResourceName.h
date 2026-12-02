#pragma once

#include "nn/types.h"

namespace gsys {

/// util_hash_murmur64a_cstr: a resource's key, from its name and its type's name (either can be null or empty; a name of
/// 0x400000 characters or more counts as empty)
u64 CalcResourceNameHash(const char* pName, const char* pTypeName);
/// A name's part of it
u64 CalcNameHash(const char* pName);

}  // namespace gsys
