#include "ounce_Mods.h"

#include <algorithm>
#include <cstdio>
#include <strings.h>
#include <vector>

#include "host/host_File.h"
#include "host/host_Log.h"
#include "host/host_Process.h"
#include "host/host_Settings.h"
#include "ounce/ounce_SettingKeys.h"

namespace ounce {

namespace {

bool IsThere(const std::string& path) { return static_cast<bool>(host::GetPathKind(path.c_str())); }

host::Result<host::Folder> OpenFolder(const std::string& path) {
    host::Result<host::Folder> folder = host::Folder::Open(path.c_str());
    if (!folder && folder.GetError() != host::Error::NotFound) host::Log("mods: %s cannot be read (%s): left out", path.c_str(), host::GetErrorText(folder.GetError()));
    return folder;
}

struct Mod {
    std::string folder;
    std::string name;   ///< the folders under the mods' folder that lead to it
};

void FindMods(const std::string& folder, const std::string& name, int depth, std::vector<Mod>* pOut) {
    constexpr int kDeepest = 4;
    if (depth > 0 && (IsThere(folder + "/romfs") || IsThere(folder + "/exefs"))) {
        pOut->push_back({folder, name});
        return;
    }
    if (depth == kDeepest) return;
    host::Result<host::Folder> entries = OpenFolder(folder);
    for (host::FolderEntry entry; entries && entries->Next(&entry);) {
        if (entry.kind.type != host::PathKind::Type::Folder || entry.name[0] == '.') continue;
        const std::string path = folder + "/" + entry.name;
        if (entry.name[0] == '-' || entry.name[0] == '_') {
            host::Log("mods: %s is off (its name starts with %c)", path.c_str(), entry.name[0]);
            continue;
        }
        FindMods(path, name.empty() ? entry.name : name + "/" + entry.name, depth + 1, pOut);
    }
}

}  // namespace

std::string ToLower(std::string_view path) {
    std::string lower(path);
    for (char& c : lower) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return lower;
}

Mods& GetMods() {
    static Mods* const s_pInstance = new Mods;
    return *s_pInstance;
}

/// A mod's romfs folder, or a part of it: how many files. A link to a folder is left out, as one that leads back up has no end,
/// and one to / is the whole disk; links to files count (mod managers place files so)
int Mods::Index(const std::string& hostFolder, const std::string& folder, int depth) {
    constexpr int kDeepest = 32;   // (no RomFS is)
    if (depth > kDeepest) host::Fatal("mods: %s is deeper than %d folders", hostFolder.c_str(), kDeepest);
    if (depth == 0 && host::GetPathKind(hostFolder.c_str()).isLink) {   // (below, the entry says it)
        host::Log("mods: %s is a link to a folder: left out", hostFolder.c_str());
        return 0;
    }
    int files = 0;
    host::Result<host::Folder> entries = OpenFolder(hostFolder);
    for (host::FolderEntry found; entries && entries->Next(&found);) {
        const std::string hostPath = hostFolder + "/" + found.name, path = folder.empty() ? found.name : folder + "/" + found.name;
        const bool isFolder = found.kind.type == host::PathKind::Type::Folder;
        if (isFolder && found.kind.isLink) {
            host::Log("mods: %s is a link to a folder: left out", hostPath.c_str());
            continue;
        }
        Entry& entry = m_Entries[ToLower(path)];
        entry.hostPath = hostPath, entry.size = found.size, entry.isFolder = isFolder;
        files += isFolder ? Index(hostPath, path, depth + 1) : 1;
    }
    return files;
}

int Mods::Load(const std::string& folder) {
    std::vector<Mod> mods;
    FindMods(folder, "", 0, &mods);
    std::ranges::sort(mods, [](const Mod& left, const Mod& right) {
        const int order = strcasecmp(left.name.c_str(), right.name.c_str());
        return order != 0 ? order < 0 : left.name < right.name;
    });
    for (const Mod& mod : mods) {
        const int files = Index(mod.folder + "/romfs", "", 0);
        if (IsThere(mod.folder + "/exefs")) host::Log("mods: %s: exefs patches are left out (the code is compiled ahead of time)", mod.name.c_str());
        host::Log("mods: %s: %d RomFS files", mod.name.c_str(), files);
    }
    return static_cast<int>(mods.size());
}

bool Mods::FindFile(std::string_view path, char* pOut, size_t capacity) {
    if (m_Entries.empty()) return false;
    const auto found = m_Entries.find(ToLower(path));
    if (found == m_Entries.end()) return false;
    Entry& entry = found->second;
    if (entry.isFolder) return false;
    if (entry.hostPath.size() >= capacity) host::Fatal("mods: a path is too long: %s", entry.hostPath.c_str());
    entry.hostPath.copy(pOut, capacity);
    pOut[entry.hostPath.size()] = 0;
    constexpr int kLogged = 200;
    static std::atomic<int> s_Logged{0};
    if (!entry.isLogged.exchange(true, std::memory_order_relaxed) && s_Logged.fetch_add(1, std::memory_order_relaxed) < kLogged) {
        host::Log("mods: %.*s <- %s", static_cast<int>(path.size()), path.data(), pOut);
    }
    return true;
}

bool Mods::VisitFolder(std::string_view path, void (*add)(void* pContext, const char* pName, bool isFolder, uint64_t size), void* pContext) const {
    std::string start = ToLower(path);
    while (start.ends_with('/')) start.pop_back();
    if (!start.empty()) start += '/';
    bool hasAny = false;
    for (auto at = m_Entries.lower_bound(start); at != m_Entries.end() && at->first.starts_with(start); ++at) {
        if (at->first.find('/', start.size()) != std::string::npos) continue;   // (deeper)
        const Entry& entry = at->second;
        add(pContext, entry.hostPath.c_str() + entry.hostPath.rfind('/') + 1, entry.isFolder, entry.size);   // (as the mod spells it)
        hasAny = true;
    }
    return hasAny;
}

bool Mods::HasFile(std::string_view start, std::string_view end) const {
    for (auto at = m_Entries.lower_bound(start); at != m_Entries.end() && at->first.starts_with(start); ++at) {
        if (!at->second.isFolder && at->first.size() >= start.size() + end.size() && at->first.ends_with(end)) return true;
    }
    return false;
}

void LoadMods() {
    std::string folder = host::GetSettings().Get(setting::MODS);
    if (folder.empty()) {
        char path[host::kPathMax];
        host::GetGameFile(path, sizeof(path), "mods");
        folder = path;
    }
    if (!IsThere(folder)) return;
    const int count = GetMods().Load(folder);
    if (count == 0) host::Log("mods: none in %s (a mod: <name>/romfs)", folder.c_str());
    else host::Log("mods: %d mods from %s: %zu RomFS entries", count, folder.c_str(), GetMods().GetEntryCount());
}

}  // namespace ounce

/// (games/oot/patches/prompts.c)
extern "C" int hos_mods_has(const char* pStart, const char* pEnd) { return ounce::GetMods().HasFile(pStart, pEnd); }
