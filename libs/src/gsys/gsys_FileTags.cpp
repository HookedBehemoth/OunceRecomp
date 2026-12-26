#include <cstring>

#include "gsys/gsys_ModelActorInfo.h"

namespace gsys {

s32 TagList::Find(const char* pName) const {
    const u32 tagCount = GetCount();
    if (tagCount == 0) return -1;
    const auto getName = [this](u32 index) { return ppNames ? ppNames[index] : agl::utl::BymlArray::GetString(names, index); };
    u32 first = 0;
    u32 last = tagCount - 1;
    while (first < last) {
        const u32 middle = (first + last) / 2;
        const s32 order = std::strcmp(getName(middle), pName);
        if (order == 0) return static_cast<s32>(middle);
        if (order < 0) {
            first = middle + 1;
        } else {
            last = middle;
        }
    }
    return std::strcmp(getName(first), pName) == 0 ? static_cast<s32>(first) : -1;
}

bool TaggedFiles::HasTag(s32 fileIndex, const char* pTag) const {
    return HasTag(fileIndex, tags.Find(pTag));
}

bool TaggedFiles::HasTag(s32 fileIndex, s32 tag) const {
    if (tag < 0 || fileIndex < 0) return false;
    const s32 bit = fileIndex * static_cast<s32>(tags.GetCount()) + tag;
    return pBits[bit / 8] >> (bit % 8) & 1;
}

}  // namespace gsys
