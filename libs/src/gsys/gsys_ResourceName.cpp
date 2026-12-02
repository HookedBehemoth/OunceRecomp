#include "gsys/gsys_ResourceName.h"

#include "nn/util/util_Hash.h"

namespace gsys {

namespace {

constexpr u64 kNameHashSeed = 0xa9f63e6017234875ull;
constexpr usize kMaxNameLength = 0x400000;

u64 HashName(const char* pName) {
    usize length = 0;
    if (pName != nullptr) {
        while (length < kMaxNameLength && pName[length] != '\0') ++length;
        if (length == kMaxNameLength) length = 0;
    }
    return nn::util::CalculateMurmurHash64A(pName, length, kNameHashSeed);
}

}  // namespace

u64 CalcNameHash(const char* pName) { return HashName(pName); }

u64 CalcResourceNameHash(const char* pName, const char* pTypeName) {
    const u64 name = HashName(pName);
    const u64 type = HashName(pTypeName);
    return name != type ? type ^ name : name;
}

}  // namespace gsys
