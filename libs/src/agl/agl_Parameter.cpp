#include <cstring>

#include "agl/agl_Parameter.h"

#include "nn/util/util_Memory.h"

namespace agl::utl {

namespace {

u16 ReadU16(const u8* p) {
    u16 v = 0;
    nn::util::CopyMemory(&v, p, sizeof(v));
    return v;
}

u32 ReadU32(const u8* p) {
    u32 v = 0;
    nn::util::CopyMemory(&v, p, sizeof(v));
    return v;
}

u64 ReadU64(const u8* p) {
    u64 v = 0;
    nn::util::CopyMemory(&v, p, sizeof(v));
    return v;
}

u32 SwapU32(u32 v) {
    return ((v & 0x000000ffu) << 24) | ((v & 0x0000ff00u) << 8) | ((v & 0x00ff0000u) >> 8) |
           ((v & 0xff000000u) >> 24);
}

u32 Swap24(u32 low24Src, u32 topByte) {
    return (low24Src & 0xff00u) | ((low24Src & 0xffu) << 16) | (topByte & 0xffu);
}

bool IsDictType(u8 type) {
    return type == BymlType::kDict || type == BymlType::kDictAlt;
}

s32 CompareString(const char* a, const char* b) {
    const auto* pa = reinterpret_cast<const u8*>(a);
    const auto* pb = reinterpret_cast<const u8*>(b);
    for (;;) {
        const u8 ca = *pa++;
        const u8 cb = *pb++;
        if (ca != cb) return static_cast<s32>(ca) - static_cast<s32>(cb);
        if (ca == 0) return 0;
    }
}

}  // namespace

const ParameterNode* GetParentNode(const ParameterNode* pNode, const ParameterTypeId& type, ParameterCastFn castFn) {
    if (!pNode || !castFn) return nullptr;
    if (pNode->hasParent == 0) return nullptr;
    const ParameterNodeLink* pLink = pNode->pParentLink;
    if (!pLink) return nullptr;
    if (pLink->generation != pNode->linkGeneration) return nullptr;
    const void* pObject = pLink->pObject;
    if (!pObject) return nullptr;
    return castFn(pObject, type);
}

const f32* GetInheritedStaticOffset(const ParameterNode* pNode, const ParameterTypeId& type, ParameterCastFn castFn) {
    if (!pNode) return nullptr;
    if ((pNode->ownStaticOffset & kOwnParameterValue) != 0) return &pNode->staticOffset;
    for (;;) {
        const ParameterNode* pParent = GetParentNode(pNode, type, castFn);
        if (!pParent) break;
        pNode = pParent;
        if ((pNode->ownStaticOffset & kOwnParameterValue) != 0) break;
    }
    return &pNode->staticOffset;
}

const f32* GetInheritedFovyScale(const ParameterNode* pNode, const ParameterTypeId& type, ParameterCastFn castFn) {
    if (!pNode) return nullptr;
    if ((pNode->ownFovyScale & kOwnParameterValue) != 0) return &pNode->fovyScale;
    const ParameterNode* pParent = GetParentNode(pNode, type, castFn);
    if (!pParent) return &pNode->fovyScale;
    return GetInheritedFovyScale(pParent, type, castFn);
}

const f32* GetInheritedMaxLevelDistScale(const ParameterNode* pNode, const ParameterTypeId& type,
                                         ParameterCastFn castFn) {
    if (!pNode) return nullptr;
    if ((pNode->ownMaxLevelDistScale & kOwnParameterValue) != 0) return &pNode->maxLevelDistScale;
    for (;;) {
        const ParameterNode* pParent = GetParentNode(pNode, type, castFn);
        if (!pParent) break;
        pNode = pParent;
        if ((pNode->ownMaxLevelDistScale & kOwnParameterValue) != 0) break;
    }
    return &pNode->maxLevelDistScale;
}

bool BymlDict::Find(const BymlIter& iter, const char* pKey, u32& outEntryWord, u32& outValue) {
    if (!iter.pFile || !pKey || !IsDictType(iter.type)) return false;

    const u8* pFile = iter.pFile;
    const u16 magic = ReadU16(pFile);
    const bool bigEndian = magic == kBymlBigEndianMagic;

    u32 kt = ReadU32(pFile + 4);
    if (bigEndian) kt = SwapU32(kt);
    if (kt == 0) return false;

    const u8* pKeys = pFile + static_cast<s64>(static_cast<s32>(kt));
    u64 base = 0;
    if (pKeys[0] == BymlType::kKeyTableBased) {
        u32 o = ReadU32(pKeys + 4);
        if (bigEndian) o = SwapU32(o);
        base = ReadU64(pKeys + o);
    }

    const u8* pNode = pFile + iter.nodeOffset;
    const u32 w0 = ReadU32(pNode);
    u32 count = w0 >> 8;
    if (bigEndian) count = Swap24(count, w0 >> 24);
    if (count == 0) return false;

    const u8* pEntries = pNode + 4;
    const u8* pOffsets = pKeys + 4;
    const u8* pStrings = pKeys + base;

    u32 lo = 0;
    u32 hi = count;
    do {
        const u32 mid = (hi + lo) >> 1;
        const u32 e = ReadU32(pEntries + (static_cast<u64>(mid) << 3));
        const u32 idx = bigEndian ? Swap24(e, e >> 16) : (e & 0xffffffu);
        u32 so = ReadU32(pOffsets + (static_cast<u64>(idx) << 2));
        if (bigEndian) so = SwapU32(so);
        const s32 r = CompareString(pKey, reinterpret_cast<const char*>(pStrings + so));
        if (r == 0) {
            outEntryWord = e;
            u32 v = ReadU32(pEntries + (static_cast<u64>(mid) << 3) + 4);
            if (bigEndian) v = SwapU32(v);
            outValue = v;
            return true;
        }
        if (r > 0) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    } while (static_cast<s32>(lo) < static_cast<s32>(hi));

    return false;
}

bool BymlDict::TryGetInt(const BymlIter& iter, s32* pOutValue, const char* pKey) {
    u32 e = 0;
    u32 v = 0;
    if (!Find(iter, pKey, e, v)) return false;
    if ((e >> 24) != BymlType::kInt) return false;
    if (pOutValue) *pOutValue = static_cast<s32>(v);
    return true;
}

bool BymlDict::TryGetFloat(const BymlIter& iter, f32* pOutValue, const char* pKey) {
    u32 e = 0;
    u32 v = 0;
    if (!Find(iter, pKey, e, v) || (e >> 24) != BymlType::kFloat) return false;
    std::memcpy(pOutValue, &v, sizeof(v));
    return true;
}

bool BymlDict::TryGetBool(const BymlIter& iter, bool* pOutValue, const char* pKey) {
    u32 e = 0;
    u32 v = 0;
    if (!Find(iter, pKey, e, v) || (e >> 24) != BymlType::kBool) return false;
    *pOutValue = v != 0;
    return true;
}

u32 BymlArray::GetCount(const BymlIter& iter) {
    if (iter.type != BymlType::kArray && iter.type != BymlType::kArrayAlt) return 0;
    const u32 word = ReadU32(iter.pFile + iter.nodeOffset);
    return ReadU16(iter.pFile) == kBymlBigEndianMagic ? Swap24(word >> 8, word >> 24) : word >> 8;
}

namespace {

struct BymlReader {
    const u8* pFile;
    bool bigEndian;
    explicit BymlReader(const u8* p) : pFile(p), bigEndian(ReadU16(p) == kBymlBigEndianMagic) {}
    u32 Word(const u8* p) const { return bigEndian ? SwapU32(ReadU32(p)) : ReadU32(p); }
    u32 Count(const u8* pNode) const {
        const u32 word = ReadU32(pNode);
        return bigEndian ? Swap24(word >> 8, word >> 24) : word >> 8;
    }
    const char* Text(u32 index) const {
        const u32 offset = Word(pFile + 8);
        if (offset == 0) return "";
        const u8* pTable = pFile + offset;
        const u64 base = pTable[0] == BymlType::kKeyTableBased ? ReadU64(pTable + Word(pTable + 4)) : 0;
        return reinterpret_cast<const char*>(pTable + base + Word(pTable + 4 + 4ull * index));
    }
    /// An entry's number, from the index in the file's order
    u32 Ordered(const u8* pOrder, u32 count, u32 index) const {
        if (count < 0x100) return pOrder[index];
        if (count < 0x10000) {
            const u16 value = ReadU16(pOrder + 2ull * index);
            return bigEndian ? static_cast<u16>(value << 8 | value >> 8) : value;
        }
        return Word(pOrder + 4ull * index);
    }
    u32 EntryOf(const u8* pNode, u32 count, u32 index) const {
        return pNode[0] == BymlType::kDictAlt ? Ordered(pNode + 4 + 8ull * count, count, index) : index;
    }
};

bool IsHash(u8 type) { return (type & BymlType::kHashMask) == BymlType::kHashFirst; }

/// A hash array's entries, then their types, then their order
struct HashLayout {
    u64 keySize;
    u64 entrySize;
    const u8* pTypes;
    const u8* pOrder;
    HashLayout(const u8* pNode, u32 count)
        : keySize(4ull * (pNode[0] & 0xf) + 4), entrySize(keySize + 4), pTypes(pNode + 4 + entrySize * count),
          pOrder(pNode + (((entrySize + 1) * count + 7) & ~3ull)) {}
};

}  // namespace

u32 BymlArray::GetElementCount(const BymlIter& iter) {
    if (iter.type == BymlType::kDict || iter.type == BymlType::kDictAlt || IsHash(iter.type))
        return BymlReader(iter.pFile).Count(iter.pFile + iter.nodeOffset);
    return GetCount(iter);
}

const char* BymlArray::GetString(const BymlIter& iter, u32 index) {
    const bool isArray = iter.type == BymlType::kArray || iter.type == BymlType::kArrayAlt;
    if (!isArray && iter.type != BymlType::kDict && iter.type != BymlType::kDictAlt && !IsHash(iter.type)) return "";
    const BymlReader reader(iter.pFile);
    const u8* pNode = iter.pFile + iter.nodeOffset;
    const u32 count = reader.Count(pNode);
    if (index >= count) return "";

    u8 type = 0;
    const u8* pValue = nullptr;
    if (IsHash(iter.type)) {
        const HashLayout layout(pNode, count);
        const u32 entry = (pNode[0] & 0xf0) == BymlType::kOrderedHash ? reader.Ordered(layout.pOrder, count, index) : index;
        type = layout.pTypes[entry];
        pValue = pNode + 4 + layout.entrySize * entry + layout.keySize;
    } else if (!isArray) {
        const u8* pEntry = pNode + 4 + 8ull * reader.EntryOf(pNode, count, index);
        type = pEntry[3];
        pValue = pEntry + 4;
    } else if (pNode[0] == BymlType::kArrayAlt) {
        // one type; byte 5: one value, too
        type = pNode[4];
        pValue = pNode + 8 + (pNode[5] == 0 ? 4ull * index : 0);
    } else {
        type = pNode[4 + index];
        pValue = pNode + 4 + ((count + 3ull) & ~3ull) + 4ull * index;
    }
    return type == BymlType::kString ? reader.Text(reader.Word(pValue)) : "";
}

u32 BymlDict::GetFloatBitsOrOne(const BymlIter& iter, const char* pKey) {
    u32 e = 0;
    u32 v = 0;
    if (Find(iter, pKey, e, v) && (e & 0xff000000u) == (static_cast<u32>(BymlType::kFloat) << 24)) {
        return v;
    }
    return 0x3f800000u;
}

f32 BymlDict::GetFloatOrOne(const BymlIter& iter, const char* pKey) {
    const u32 bits = GetFloatBitsOrOne(iter, pKey);
    f32 result = 0.0f;
    nn::util::CopyMemory(&result, &bits, sizeof(result));
    return result;
}

// The engine's virtual cast; this default (no engine bound) casts nothing.
__attribute__((weak)) const void* CastParameterObject(const void*, const ParameterTypeId&) {
    return nullptr;
}

}  // namespace agl::utl
