#include "gsys/gsys_StarField.h"

#include <cstring>

namespace gsys {

namespace {

u32 ReadWord(const u8* p) {
    u32 word;
    std::memcpy(&word, p, sizeof(word));
    return word;
}

// The file's root as the engine's iterator takes it
agl::utl::BymlIter MakeRootIter(const u8* pFile) {
    namespace Type = agl::utl::BymlType;
    agl::utl::BymlIter iter;
    iter.pFile = pFile;
    if (pFile == nullptr) return iter;
    u16 magic;
    std::memcpy(&magic, pFile, sizeof(magic));
    const bool isBigEndian = magic == agl::utl::kBymlBigEndianMagic;
    const u32 word = ReadWord(pFile + 0xc);
    const u32 offset = isBigEndian ? __builtin_bswap32(word) : word;
    if (offset == 0) return iter;
    const u8 type = pFile[offset];
    iter.nodeOffset = offset;
    iter.type = type;
    constexpr u8 kAltBit = Type::kArrayAlt ^ Type::kArray;
    const bool isContainer = (type & static_cast<u8>(~kAltBit)) == Type::kArray || type == Type::kDict ||
                             type == Type::kDictAlt || type == 0 || (type & Type::kHashMask) == Type::kHashFirst;
    if (!isContainer) {
        const u32 node = ReadWord(pFile + offset + 4);
        iter.nodeOffset = isBigEndian ? __builtin_bswap32(node) : node;
    }
    return iter;
}

/// The path without the start that names no folder of the game's files: a '/' or '?', "Work/", or all to the first "/Work/"
const char* SkipResourceRoot(const char* pPath) {
    constexpr char Work[] = "work/";
    constexpr char InnerWork[] = "/Work/";
    if (*pPath == '/' || *pPath == '?') return pPath + 1;
    const auto toLower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    const char* pEnd = pPath;
    for (const char* pWork = Work; *pWork != '\0' && toLower(*pEnd) == *pWork; ++pWork) ++pEnd;
    if (pEnd - pPath == sizeof(Work) - 1) return pEnd;
    const char* pInner = std::strstr(pPath, InnerWork);
    return pInner != nullptr ? pInner + sizeof(InnerWork) - 1 : pPath;
}

}  // namespace

void StarField::Load(const char* const* ppName) {
    using agl::utl::BymlArray;
    using agl::utl::BymlDict;
    engine::res::FileLoadArg arg;
    arg.pOwnerName = "game::gfx::Star";
    arg.settings.isKept = 0;
    const sead::SafeString path(SkipResourceRoot(*ppName));
    auto* pResource = static_cast<engine::res::Resource*>(handle.Load(path, &arg, nullptr));
    engine::res::BinaryResource* pFile = pResource != nullptr ? engine::res::CastBinaryResource(pResource) : nullptr;
    if (pFile == nullptr) {
        isLoaded = false;
        handle.Unload();
        return;
    }

    const agl::utl::BymlIter root = MakeRootIter(static_cast<const u8*>(pFile->pData));
    bool hasColors = false;
    BymlDict::TryGetBool(root, &hasColors, "has_color_data");
    agl::utl::BymlIter data;
    BymlDict::TryGetIter(root, &data, "data");
    starCount = static_cast<s32>(BymlArray::GetElementCount(data));

    // (a number the file lacks keeps the one before, as in the game)
    StarRecord star{};
    agl::utl::BymlIter entry;
    for (s32 i = 0; i < starCount; i++) {
        BymlArray::TryGetIter(data, &entry, static_cast<u32>(i));
        BymlArray::TryGetFloat(entry, &star.position.x, 0);
        BymlArray::TryGetFloat(entry, &star.position.y, 1);
        BymlArray::TryGetFloat(entry, &star.position.z, 2);
        BymlArray::TryGetFloat(entry, &star.unk0c, 3);
        if (hasColors) {
            BymlArray::TryGetFloat(entry, &star.color.x, 4);
            BymlArray::TryGetFloat(entry, &star.color.y, 5);
            BymlArray::TryGetFloat(entry, &star.color.z, 6);
            BymlArray::TryGetFloat(entry, &star.unk1c, 7);
        } else {
            star.color = defaultColor;
            BymlArray::TryGetFloat(entry, &star.unk1c, 4);
        }
        // (the game asks the block's alignment twice here, for a size it does not use)
        static_cast<void>(block.GetAlignedSize());
        reinterpret_cast<StarRecord*>(block.GetCpuAddress())[i] = star;
    }
    isLoaded = true;
    handle.Unload();
}

}  // namespace gsys
