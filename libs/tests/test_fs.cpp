// nn::fs over a temporary folder: paths, files, folders, links, and what mods add to the RomFS
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "child_process.h"
#include "host/host_Notice.h"
#include "nn/fs/fs_Directory.h"
#include "nn/fs/fs_File.h"
#include "nn/fs/fs_HostFiles.h"
#include "nn/fs/fs_Mount.h"
#include "settings_table.h"
#include "ounce/ounce_FileReadWatch.h"
#include "test_harness.h"

using namespace nn::fs;
namespace stdfs = std::filesystem;

namespace {

constexpr u32 kNotFound = 0x202, kAlreadyExists = 0x402, kOutOfRange = 0x2EE202;

std::string g_Folder;
int g_Announced = 0, g_Uploaded = 0;

void Put(const std::string& path, const char* pText) {
    stdfs::create_directories(stdfs::path(path).parent_path());
    std::ofstream(path) << pText;
}
std::string Get(const std::string& path) {
    std::ifstream file(path);
    return {std::istreambuf_iterator<char>(file), {}};
}
u32 Open(FileHandle* pOut, const char* pPath, int mode = OpenMode_Read) { return OpenFile(pOut, pPath, mode); }
bool Exists(const char* pPath) {
    DirectoryEntryType type;
    return GetEntryType(&type, pPath) == 0;
}

/// The names of a folder's entries, a folder's with '/' at its end; `step`: how many a read asks for
std::set<std::string> List(const char* pPath, int mode, s64 step) {
    std::set<std::string> names;
    DirectoryHandle handle;
    if (OpenDirectory(&handle, pPath, mode) != 0) return {"(not found)"};
    const auto entries = std::make_unique<DirectoryEntry[]>(static_cast<size_t>(step));
    s64 count, all, total = 0;
    while (ReadDirectory(&count, entries.get(), handle, step) == 0 && count > 0) {
        for (s64 i = 0; i < count; ++i) names.insert(entries[static_cast<size_t>(i)].name + std::string(entries[static_cast<size_t>(i)].type == DirectoryEntryType_Directory ? "/" : ""));
        total += count;
    }
    NN_TEST_CHECK(GetDirectoryEntryCount(&all, handle) == 0 && all == total && names.size() == static_cast<size_t>(total));
    CloseDirectory(handle);
    return names;
}
using Names = std::set<std::string>;

void TestPaths() {
    FileHandle file;
    for (const char* pPath : {"rom:/UI/a.bin", "rom:UI/a.bin", "rom://UI//a.bin"}) {
        NN_TEST_CHECK(Open(&file, pPath) == 0);
        CloseFile(file);
    }
    for (const char* pPath : {"rom:/../secret", "rom:/UI/../UI/a.bin", "rom:/UI/./a.bin", "rom:/UI\n/a.bin", "rom:/UI\\a.bin", "other:/UI/a.bin", "ro:/UI/a.bin", "UI/a.bin", "", "rom:/none"}) {
        NN_TEST_CHECK(Open(&file, pPath) == kNotFound && !Exists(pPath));
    }
    NN_TEST_CHECK(Open(&file, nullptr) == kNotFound && Open(&file, ("rom:/" + std::string(0x400, 'a')).c_str()) == kNotFound);
    // (the RomFS is read-only)
    NN_TEST_CHECK(Open(&file, "rom:/UI/a.bin", OpenMode_Write) == kNotFound && CreateFile("rom:/new", 0) == kNotFound && DeleteFile("rom:/UI/a.bin") == kNotFound);
    NN_TEST_CHECK(CreateDirectory("rom:/x") == kNotFound && DeleteDirectoryRecursively("rom:/UI") == kNotFound && RenameFile("rom:/UI/a.bin", "save:/a") == kNotFound);
}

void TestFiles() {
    NN_TEST_CHECK(CreateFile("save:/slot/progress.sav", 8) == 0 && CreateFile("save:/slot/progress.sav", 8) == kAlreadyExists);
    FileHandle file;
    NN_TEST_CHECK(Open(&file, "save:/slot/progress.sav", OpenMode_Read | OpenMode_Write) == 0);
    const WriteOption option{0}, flushed{WriteOptionFlag_Flush};
    s64 size = -1;
    NN_TEST_CHECK(GetFileSize(&size, file) == 0 && size == 8);
    NN_TEST_CHECK(WriteFile(file, 4, "abcdefgh", 8, option) == 0 && GetFileSize(&size, file) == 0 && size == 12 && FlushFile(file) == 0);
    std::array<char, 16> bytes{};
    u64 read = 0;
    g_Announced = g_Uploaded = 0;
    NN_TEST_CHECK(ReadFile(&read, file, 4, bytes.data(), 16) == 0 && read == 8 && std::memcmp(bytes.data(), "abcdefgh", 8) == 0);
    NN_TEST_CHECK(g_Announced == 0 && g_Uploaded == 1);   // (each read is announced, and its end told)
    NN_TEST_CHECK(ReadFile(file, 4, bytes.data(), 8) == 0 && ReadFile(file, 4, bytes.data(), 9) == kOutOfRange);
    NN_TEST_CHECK(ReadFile(&read, file, 100, bytes.data(), 4) == 0 && read == 0);
    // (no buffer of anybody's)
    void* pLow = reinterpret_cast<void*>(uintptr_t{0x100});
    void* pHigh = reinterpret_cast<void*>(~uintptr_t{0} - 4);
    NN_TEST_CHECK(ReadFile(&read, file, 0, pLow, 4) == 0 && read == 0 && ReadFile(file, 0, pHigh, 8) == kOutOfRange && ReadFile(file, -1, bytes.data(), 1) == kOutOfRange);
    NN_TEST_CHECK(WriteFile(file, 0, pLow, 4, option) == 0x2F5E02 && WriteFile(file, 0, pHigh, 8, option) == 0x2F5E02 && WriteFile(file, -1, "x", 1, option) == 0x2F5A02);
    NN_TEST_CHECK(WriteFile(file, 0, nullptr, 0, option) == 0 && WriteFile(file, 0, nullptr, 0, flushed) == 0 && WriteFile(file, 0, "abcd", 4, flushed) == 0);
    NN_TEST_CHECK(SetFileSize(file, 2) == 0 && GetFileSize(&size, file) == 0 && size == 2);
    CloseFile(file);
    const ChildEnd end = RunInChild([&] { CloseFile(file); });
    NN_TEST_CHECK(!end.HasExited(0) && end.HasSaid("no open handle"));

    NN_TEST_CHECK(RenameFile("save:/slot/progress.sav", "save:/slot/old.sav") == 0 && !Exists("save:/slot/progress.sav") && Exists("save:/slot/old.sav"));
    NN_TEST_CHECK(RenameFile("save:/slot/none", "save:/slot/x") == kNotFound);
    NN_TEST_CHECK(CreateFile("save:/slot/other.sav", 3) == 0 && RenameFile("save:/slot/old.sav", "save:/slot/other.sav") == kAlreadyExists);
    NN_TEST_CHECK(Open(&file, "save:/slot/other.sav") == 0 && GetFileSize(&size, file) == 0 && size == 3 && Exists("save:/slot/old.sav"));
    CloseFile(file);
    NN_TEST_CHECK(DeleteFile("save:/slot/old.sav") == 0 && DeleteFile("save:/slot/old.sav") == kNotFound);
}

void TestFolders() {
    NN_TEST_CHECK(CreateDirectory("save:/a/b") == 0 && CreateDirectory("save:/a/b") == kAlreadyExists);
    for (int i = 0; i < 5; ++i) NN_TEST_CHECK(CreateFile(("save:/a/f" + std::to_string(i)).c_str(), 0) == 0);
    for (const s64 step : {1, 2, 100}) {
        NN_TEST_CHECK(List("save:/a", 3, step) == (Names{"b/", "f0", "f1", "f2", "f3", "f4"}) && List("save:/a", OpenDirectoryMode_Directory, step) == Names{"b/"});
        NN_TEST_CHECK(List("save:/a", OpenDirectoryMode_File, step) == (Names{"f0", "f1", "f2", "f3", "f4"}));
    }
    NN_TEST_CHECK(List("save:/none", 3, 4) == Names{"(not found)"} && List("save:/a/b", 3, 4).empty());

    // A link goes itself: what it points to stays
    Put(g_Folder + "/victim/keep.txt", "x");
    const std::string save = g_Folder + "/user/save/0123456789abcdef/00000000000000020000000000000001";
    NN_TEST_CHECK(!stdfs::exists(save + "/a") && Commit("save") == 0 && stdfs::is_directory(save + "/a/b") && stdfs::exists(save + "/a/f4"));
    NN_TEST_CHECK(CreateFile("save:/a/new", 7) == 0 && DeleteFile("save:/a/f0") == 0 && List("save:/a", 3, 3) == (Names{"b/", "f1", "f2", "f3", "f4", "new"}));
    stdfs::create_symlink(g_Folder + "/victim", save + "/a/link");
    stdfs::create_symlink(g_Folder + "/victim/keep.txt", save + "/a/b/file");
    NN_TEST_CHECK(DeleteDirectoryRecursively("save:/none") == kNotFound && DeleteDirectoryRecursively("save:/a") == 0 && !Exists("save:/a") && !Exists("save:/a/f1") && Commit("save") == 0 && !stdfs::exists(save + "/a") && Get(g_Folder + "/victim/keep.txt") == "x");
    stdfs::create_symlink(g_Folder + "/victim", save + "/link");
    NN_TEST_CHECK(DeleteDirectoryRecursively("save:/link") == 0 && Commit("save") == 0 && !stdfs::is_symlink(save + "/link") && Get(g_Folder + "/victim/keep.txt") == "x");
}

/// "UI/a.bin" is a mod's, "UI/mod.bin" and "OnlyMods/m.bin" only mods have
void TestMods() {
    FileHandle file;
    char text[4] = {};
    u64 read;
    NN_TEST_CHECK(Open(&file, "rom:/Modded/x.bin") == 0 && ReadFile(&read, file, 0, text, 3) == 0 && std::strcmp(text, "mod") == 0);
    CloseFile(file);
    DirectoryHandle folder;
    DirectoryEntry entry;
    s64 count = 0;
    NN_TEST_CHECK(OpenDirectory(&folder, "rom:/Modded", 3) == 0 && ReadDirectory(&count, &entry, folder, 1) == 0 && count == 1 && entry.fileSize == 3);   // (the mod's file)
    CloseDirectory(folder);
    NN_TEST_CHECK(List("rom:/UI", 3, 1) == (Names{"a.bin", "mod.bin"}) && List("rom:/OnlyMods", 3, 8) == Names{"m.bin"});
    DirectoryEntryType type;
    NN_TEST_CHECK(GetEntryType(&type, "rom:/OnlyMods") == 0 && type == DirectoryEntryType_Directory);
    NN_TEST_CHECK(GetEntryType(&type, "rom:/UI/a.bin") == 0 && type == DirectoryEntryType_File && List("rom:/None", 3, 8) == Names{"(not found)"});
}

/// fs.overlay's files take the place of the RomFS' and of the mods'
void TestOverlay() {
    Put(g_Folder + "/overlay/UI/a.bin", "over");
    const std::string overlay = g_Folder + "/overlay";
    const auto readWith = [](const std::string& folder) {
        ounce_test::g_Values[SET_FS_OVERLAY].pText = folder.c_str();
        FileHandle file;
        char text[8] = {};
        u64 read;
        if (Open(&file, "rom:/UI/a.bin") == 0 && ReadFile(&read, file, 0, text, 7) == 0) std::fprintf(stderr, "read '%s'\n", text);
        if (Open(&file, "rom:/Modded/x.bin") == 0 && ReadFile(&read, file, 0, text, 7) == 0) std::fprintf(stderr, "read '%.3s'\n", text);
    };
    const ChildEnd end = RunInChild([&] { readWith(overlay); });
    NN_TEST_CHECK(end.HasExited(0) && end.HasSaid("read 'over'") && end.HasSaid("read 'mod'"));
    const ChildEnd missing = RunInChild([&] { readWith(g_Folder + "/none"); });
    NN_TEST_CHECK(!missing.HasExited(0) && missing.HasSaid("is not a folder"));
}

/// A save folder that cannot be written: a commit is refused, and the log says why
void TestReadOnlyFolder() {
    const std::string save = g_Folder + "/user/save/0123456789abcdef/00000000000000020000000000000001";
    NN_TEST_CHECK(CreateFile("save:/kept", 4) == 0 && Commit("save") == 0);
    stdfs::permissions(save, stdfs::perms::owner_read | stdfs::perms::owner_exec);
    NN_TEST_CHECK(CreateFile("save:/new", 4) == 0);
    // (said once, and to the player when it lasts)
    const ChildEnd end = RunInChild([] {
        char text[1200];
        const bool isRight = Commit("save") == kNotFound && !host::GetNotice(text, sizeof(text)) && Commit("save") == kNotFound && host::GetNotice(text, sizeof(text)) &&
                             std::strncmp(text, "Saving failed: not allowed (/", 29) == 0;
        _exit(isRight ? 0 : 1);
    });
    const size_t first = end.said.find("cannot be changed: not allowed");
    NN_TEST_CHECK(geteuid() == 0 || (end.HasExited(0) && first != std::string::npos && end.said.find("cannot be changed", first + 1) == std::string::npos));
    // (from the start: the game would only wait for its save)
    const ChildEnd mounted = RunInChild([] { MountSaveData("other", {1, 2}); });
    NN_TEST_CHECK(geteuid() == 0 || (!mounted.HasExited(0) && mounted.HasSaid("00000000000000020000000000000001 cannot be written: not allowed")));
    stdfs::permissions(save, stdfs::perms::owner_all);
    NN_TEST_CHECK(Commit("save") == 0 && stdfs::exists(save + "/new") && DeleteFile("save:/kept") == 0 && DeleteFile("save:/new") == 0 && Commit("save") == 0);
    NN_TEST_CHECK(stdfs::is_empty(save + "/slot") == false && !stdfs::exists(save + "/kept"));
    // (a file where the folder has to be)
    Put(g_Folder + "/user/temp", "x");
    const ChildEnd temp = RunInChild([] { MountTemporaryStorage("temp"); });
    NN_TEST_CHECK(!temp.HasExited(0) && temp.HasSaid("/user/temp/0123456789abcdef cannot be made"));
    stdfs::remove(g_Folder + "/user/temp");
}

void TestMounts() {
    NN_TEST_CHECK(MountTemporaryStorage("temp") == 0 && CreateFile("temp:/t", 1) == 0 && Commit("temp") == 0 && Commit("rom") == 0 && Commit("none") != 0 && stdfs::exists(g_Folder + "/user/temp/0123456789abcdef/t"));
    Unmount("temp");
    FileHandle file;
    NN_TEST_CHECK(Open(&file, "temp:/t") == kNotFound);
    std::vector<std::string> names;
    while (names.size() < 20 && MountTemporaryStorage(names.emplace_back("m" + std::to_string(names.size())).c_str()) == 0) {}
    NN_TEST_CHECK(names.size() == 15);   // (16 at most, two of them the test's)
    for (const std::string& name : names) Unmount(name.c_str());
    NN_TEST_CHECK(Open(&file, "rom:/UI/a.bin") == 0);
    CloseFile(file);
}

}  // namespace

extern "C" {
extern const uint64_t hos_program_id = 0x0123456789abcdef;
}
namespace vk {
void BeginFileRead(u64, u64) {}
void EndFileRead(u64, u64) { ++g_Uploaded; }
}  // namespace vk
namespace ounce {
void BeginWatchedRead(uint64_t, uint64_t) { ++g_Announced; }
void EndWatchedRead() { --g_Announced; }
}  // namespace ounce

static bool FindModFile(const char* pPath, char* pOut, size_t capacity) {
    if (std::strcmp(pPath, "Modded/x.bin") != 0) return false;
    std::snprintf(pOut, capacity, "%s/mod/x.bin", g_Folder.c_str());
    return true;
}
static bool VisitModFolder(const char* pPath, void (*add)(void*, const char*, bool, u64), void* pContext) {
    const char* pName = std::strcmp(pPath, "UI") == 0 ? "mod.bin" : std::strcmp(pPath, "OnlyMods") == 0 ? "m.bin" : nullptr;
    if (!pName) return false;
    add(pContext, pName, false, 3);
    if (std::strcmp(pPath, "UI") == 0) add(pContext, "A.BIN", false, 5);   // (a folder of a mod's in other letters)
    return true;
}

int main() {
    ounce_test::RegisterSettings();
    char folder[] = "/tmp/test_fs.XXXXXX";
    if (!mkdtemp(folder)) return 1;
    g_Folder = folder;
    const std::string rom = g_Folder + "/rom", user = g_Folder + "/user";
    Put(rom + "/UI/a.bin", "rom");
    Put(rom + "/Modded/x.bin", "the game's own");
    Put(g_Folder + "/secret", "s");
    Put(g_Folder + "/mod/x.bin", "mod");
    static int s_Reads = 0;
    SetHostFiles({.pRomFolder = rom.c_str(), .pUserFolder = user.c_str(), .findModFile = FindModFile, .visitModFolder = VisitModFolder, .onRead = [] { ++s_Reads; }});
    const nn::account::Uid uid{1, 2};
    NN_TEST_CHECK(MountRom("rom") == 0 && MountSaveData("save", uid) == 0);
    TestPaths();
    TestFiles();
    TestFolders();
    TestMods();
    TestOverlay();
    TestReadOnlyFolder();
    TestMounts();
    NN_TEST_CHECK(s_Reads != 0);
    stdfs::remove_all(g_Folder);
    if (nn::test::g_Failures == 0) std::printf("test_fs: all passed\n");
    return nn::test::g_Failures != 0;
}
