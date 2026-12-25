#include "ounce_GameFolder.h"

#include <cstdio>
#include <cstring>

#include "host/host_File.h"
#include "host/host_Log.h"
#include "host/host_Process.h"
#include "host/host_Settings.h"
#include "ounce/ounce_SettingKeys.h"

extern "C" const uint64_t hos_program_id;   // (gen/hos_image.ll)

namespace ounce {

namespace {

bool IsFolder(const std::string& path) { return host::GetPathKind(path.c_str()).type == host::PathKind::Type::Folder; }
bool MakeFolder(const std::string& path) { return host::MakeFolder(path.c_str()) == host::Error::None || IsFolder(path); }
/// The folders above it too
bool MakeFolders(const std::string& path) {
    for (size_t slash = path.find('/', 1); slash != path.npos; slash = path.find('/', slash + 1)) MakeFolder(path.substr(0, slash));
    return MakeFolder(path);
}

template <typename F>
void ForEachIn(const std::string& folder, F&& visit) {
    host::Result<host::Folder> entries = host::Folder::Open(folder.c_str());
    for (host::FolderEntry entry; entries && entries->Next(&entry);) visit(std::string("/") + entry.name);
}

bool CopyFile(const std::string& from, const std::string& to) {
    using host::OpenMode;
    host::Result<host::File> in = host::File::Open(from.c_str(), OpenMode::Read), out = host::File::Open(to.c_str(), OpenMode::Write | OpenMode::Create | OpenMode::Truncate);
    if (!in || !out) return false;
    std::byte part[1 << 16];
    uint64_t at = 0;
    int64_t count;
    while ((count = in->ReadAt(part, at)) > 0) {
        if (out->WriteAt({part, static_cast<size_t>(count)}, at) != count) return false;
        at += static_cast<uint64_t>(count);
    }
    return count == 0;
}
bool CopyTree(const std::string& from, const std::string& to) {
    if (!IsFolder(from)) return CopyFile(from, to);
    if (!MakeFolder(to)) return false;
    bool isWhole = true;
    ForEachIn(from, [&](const std::string& name) { isWhole = CopyTree(from + name, to + name) && isWhole; });
    return isWhole;
}
/// A link goes, what it leads to stays
void DeleteTree(const std::string& path) {
    const host::PathKind kind = host::GetPathKind(path.c_str());
    if (kind.isLink || kind.type != host::PathKind::Type::Folder) {
        host::RemoveFile(path.c_str());
        return;
    }
    ForEachIn(path, [&](const std::string& name) { DeleteTree(path + name); });
    host::RemoveFolder(path.c_str());
}

/// The user/ folder of the game folder when it has one (the builder makes it), so that the folder holds the whole game; else the
/// ounce/ folder of the player's data (~/.local/share, %LOCALAPPDATA%). Either holds every title's saves apart (nn::fs)
std::string FindUserFolder(const std::string& beside) {
    char home[host::kPathMax];
    const std::string data = host::GetDataHome(home, sizeof(home)) != 0 ? std::string(home) + "/ounce" : "";
    if (IsFolder(beside)) {
        char saves[32];
        std::snprintf(saves, sizeof(saves), "/save/%016llx", static_cast<unsigned long long>(hos_program_id));
        if (!data.empty() && IsFolder(data + saves) && !IsFolder(beside + saves)) {
            host::Log("saves: in %s; an earlier build's are in %s (copy them over to continue them)", beside.c_str(), data.c_str());
        }
        return beside;
    }
    return !data.empty() && MakeFolder(data) ? data : beside;
}

}  // namespace

bool GameFiles::Find(int argumentCount, char** ppArguments) {
    for (int i = 1; i < argumentCount; ++i) {
        const bool hasValue = i + 1 < argumentCount;
        if (hasValue && std::strcmp(ppArguments[i], "--romfs") == 0) romFolder = ppArguments[++i];
        else if (hasValue && std::strcmp(ppArguments[i], "--user") == 0) userFolder = ppArguments[++i];
        else if (image.empty()) image = ppArguments[i];
    }
    if (image.empty()) {
        char path[host::kPathMax];
        host::GetGameFile(path, sizeof(path), "");
        std::string folder = path;
        while (folder.ends_with('/')) folder.pop_back();
        if (folder.empty() || !host::GetPathKind((folder + "/image.bin").c_str())) return false;
        host::ChangeFolder(folder.c_str());
        image = folder + "/image.bin";
        if (romFolder.empty()) romFolder = folder + "/romfs";
        if (userFolder.empty()) userFolder = FindUserFolder(folder + "/user");
    }
    if (userFolder.empty()) userFolder = "user";
    MakeFolder(userFolder);
    return true;
}

bool CopySaves(const std::string& from, const std::string& to) {
    DeleteTree(to);
    if (!MakeFolder(to)) return false;
    bool isWhole = true;
    for (const char* pPart : {"/save", "/temp", "/cache"}) {
        if (IsFolder(from + pPart)) isWhole = CopyTree(from + pPart, to + pPart) && isWhole;
    }
    return isWhole;
}
void RecordSaves(const std::string& userFolder) {
    const std::string folder = host::GetSettings().Get(setting::INPUT_RECORD);
    if (folder.empty()) return;
    MakeFolders(folder);
    const std::string copy = folder + "/user";
    const bool isWhole = CopySaves(userFolder, copy);
    host::Log("hid: input record: save folder %s %s %s", userFolder.c_str(), isWhole ? "copied to" : "NOT fully copied to", copy.c_str());
}

void OpenLogFile() {
    constexpr int kKept = 4;
    if (host::IsStderrShown()) return;
    const auto getPath = [](int run) {
        const std::string name = run == 0 ? "ounce_log.txt" : "ounce_log." + std::to_string(run) + ".txt";
        char path[host::kPathMax];
        host::GetGameFile(path, sizeof(path), name.c_str());
        return std::string(path);
    };
    for (int run = kKept; run >= 1; --run) host::Rename(getPath(run - 1).c_str(), getPath(run).c_str(), host::Replace::Yes);
    if (std::freopen(getPath(0).c_str(), "w", stderr)) std::setvbuf(stderr, nullptr, _IONBF, 0);
}

}  // namespace ounce
