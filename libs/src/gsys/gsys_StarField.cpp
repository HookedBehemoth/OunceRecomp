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
    if (!isContainer) iter.nodeOffset = ResolveBymlRoot(pFile, offset + 4, isBigEndian);
    return iter;
}

}  // namespace

// star_field_load
void StarField::Load(const char* const* ppName) {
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
    TryGetBymlBool(root, &hasColors, "has_color_data");
    agl::utl::BymlIter data;
    TryGetBymlIter(root, &data, "data");
    starCount = static_cast<s32>(agl::utl::BymlArray::GetElementCount(data));

    // (a number the file lacks keeps the one before, as in the game)
    StarRecord star{};
    agl::utl::BymlIter entry;
    for (s32 i = 0; i < starCount; i++) {
        GetBymlIterAt(data, &entry, static_cast<u32>(i));
        TryGetBymlFloatAt(entry, &star.position.x, 0);
        TryGetBymlFloatAt(entry, &star.position.y, 1);
        TryGetBymlFloatAt(entry, &star.position.z, 2);
        TryGetBymlFloatAt(entry, &star.unk0c, 3);
        if (hasColors) {
            TryGetBymlFloatAt(entry, &star.color.x, 4);
            TryGetBymlFloatAt(entry, &star.color.y, 5);
            TryGetBymlFloatAt(entry, &star.color.z, 6);
            TryGetBymlFloatAt(entry, &star.unk1c, 7);
        } else {
            star.color = defaultColor;
            TryGetBymlFloatAt(entry, &star.unk1c, 4);
        }
        // (the game asks the block's alignment twice here, for a size it does not use)
        static_cast<void>(block.GetAlignedSize());
        reinterpret_cast<StarRecord*>(block.GetCpuAddress())[i] = star;
    }
    block.FlushCurrentCopy();
    isLoaded = true;
    handle.Unload();
}

}  // namespace gsys
