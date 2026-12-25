#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>

namespace ounce {

/// Mods, in the layout emulators use, so that RomFS mods made for them work as they are:
///   <mods>/<name>/romfs/...   files that replace the game's, or add to them
/// <mods> is the "mods" folder beside the executable, or the mods setting. A mod may lie deeper, as emulators keep them
/// (<mods>/contents/<title id>/<name>/romfs): a folder that holds a romfs or an exefs folder is a mod. One whose name starts with
/// '-' or '_' is off. Where two mods have a file, the one whose path sorts last wins (01-..., 02-... order them).
///
/// All is indexed once, before the game runs: opening a file asks no disk. A mod's exefs patches (.pchtxt, .ips) are not applied, as
/// the code is compiled ahead of time from the game's own.
/// From Skybound's loader (NotRexed/SkyboundTotk, a64-kit/hos/mods.c, MIT): its RomFS part
class Mods {
public:
    /// How many mods the folder has
    int Load(const std::string& folder);
    size_t GetEntryCount() const { return m_Entries.size(); }

    /// The PC's file for one of the RomFS ("UI/x.zs", in any case); false: no mod has it
    bool FindFile(std::string_view path, char* pOut, size_t capacity);
    /// Calls add for each entry directly in a folder of the RomFS: whether there are any
    bool VisitFolder(std::string_view path, void (*add)(void* pContext, const char* pName, bool isFolder, uint64_t size), void* pContext) const;
    /// Whether a mod has a file whose path, in lower case, starts and ends so
    bool HasFile(std::string_view start, std::string_view end) const;

private:
    struct Entry {
        std::string hostPath;
        uint64_t size = 0;
        bool isFolder = false;
        std::atomic<bool> isLogged{false};
    };
    int Index(const std::string& hostFolder, const std::string& folder, int depth);

    std::map<std::string, Entry, std::less<>> m_Entries;   ///< by the path in the RomFS, in lower case
};

/// The path in lower case, as the mods and the game's patches (game_romfs_file) name a file of the RomFS
std::string ToLower(std::string_view path);

Mods& GetMods();
/// The mods of the setting's folder, or of the one beside the executable
void LoadMods();

}  // namespace ounce
