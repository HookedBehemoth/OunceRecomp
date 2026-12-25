#include "ounce_GameFolder.h"

#include <cstdio>
#include <cstring>
#include <vector>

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

/// False: not all of it could be read
template <typename F>
bool ForEachIn(const std::string& folder, F&& visit) {
    host::Result<host::Folder> entries = host::Folder::Open(folder.c_str());
    if (!entries) return false;
    for (host::FolderEntry entry; entries->Next(&entry);) visit(std::string("/") + entry.name);
    return entries->GetError() == host::Error::None;
}

/// Without links; empty: it is not there
std::string GetRealPath(const std::string& path) {
    char real[host::kPathMax];
    return host::GetRealPath(path.c_str(), real, sizeof(real)) == host::Error::None ? real : "";
}
/// It is that folder, or in it. Real paths
bool IsWithin(const std::string& path, const std::string& folder) {
    if (path.empty() || folder.empty() || !path.starts_with(folder)) return false;
    return path.size() == folder.size() || folder.back() == '/' || path[folder.size()] == '/';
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
/// above: the real paths of the folders that it is in, and of the copy. A link that leads back to one of them, or above it, has no
/// end: it is left out
bool CopyTree(const std::string& from, const std::string& to, std::vector<std::string>& above) {
    if (!IsFolder(from)) return CopyFile(from, to);
    const std::string real = GetRealPath(from);
    if (real.empty()) return false;
    for (const std::string& folder : above) {
        if (!IsWithin(folder, real)) continue;
        host::Log("saves: %s leads back to a folder that it is in: left out", from.c_str());
        return false;
    }
    if (!MakeFolder(to)) return false;
    above.push_back(real);
    bool isWhole = true;
    if (!ForEachIn(from, [&](const std::string& name) { isWhole = CopyTree(from + name, to + name, above) && isWhole; })) isWhole = false;
    above.pop_back();
    return isWhole;
}
/// A link goes, what it leads to stays. False: something is still there
bool DeleteTree(const std::string& path) {
    using host::Error;
    Error looked = Error::None;
    const host::PathKind kind = host::GetPathKind(path.c_str(), &looked);
    if (!kind && !kind.isLink) return looked == Error::NotFound;
    if (kind.isLink) return host::RemoveFile(path.c_str()) == Error::None || host::RemoveFolder(path.c_str()) == Error::None;   // (Windows: a link to a folder is a folder)
    if (kind.type != host::PathKind::Type::Folder) return host::RemoveFile(path.c_str()) == Error::None;
    bool isGone = true;
    if (!ForEachIn(path, [&](const std::string& name) { isGone = DeleteTree(path + name) && isGone; })) isGone = false;
    return host::RemoveFolder(path.c_str()) == Error::None && isGone;
}

constexpr const char* kSaveParts[] = {"/save", "/temp", "/cache"};

/// The copy would delete the saves, or go into them. to: where it will be
bool IsTooClose(const std::string& from, const std::string& to) {
    if (IsWithin(GetRealPath(from), to)) return true;
    for (const char* pPart : kSaveParts) {
        const std::string part = GetRealPath(from + pPart);
        if (IsWithin(part, to) || IsWithin(to, part)) return true;
    }
    return false;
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
    // (a link at `to` is only removed: the place is its folder's)
    const size_t slash = to.rfind('/');
    const std::string folder = GetRealPath(slash == to.npos ? "." : slash == 0 ? "/" : to.substr(0, slash));
    if (folder.empty() || GetRealPath(from).empty()) return false;
    const std::string there = host::GetPathKind(to.c_str()).isLink ? "" : GetRealPath(to);
    const std::string place = !there.empty() ? there : (folder == "/" ? "" : folder) + "/" + to.substr(slash == to.npos ? 0 : slash + 1);
    if (IsTooClose(from, place)) {
        host::Log("saves: %s is where the saves of %s are: not copied", to.c_str(), from.c_str());
        return false;
    }
    if (!DeleteTree(to)) {
        host::Log("saves: %s cannot be removed: not copied", to.c_str());
        return false;
    }
    if (!MakeFolder(to)) return false;
    bool isWhole = true;
    std::vector<std::string> above = {GetRealPath(to)};
    for (const char* pPart : kSaveParts) {
        host::Error looked = host::Error::None;
        if (host::GetPathKind((from + pPart).c_str(), &looked)) isWhole = CopyTree(from + pPart, to + pPart, above) && isWhole;
        else if (looked != host::Error::NotFound) isWhole = false;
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
