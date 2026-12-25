// A save is whole or not there, whenever the process ends: it is killed at every system call of a save, and of the mount that
// finishes one. And what a full disk, a file that cannot be read, a second process and the program's own end do
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <sched.h>
#include <set>
#include <string>
#include <sys/mount.h>
#include <sys/ptrace.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <thread>

#include "child_process.h"
#include "host/host_Notice.h"
#include "host/host_Process.h"
#include "nn/fs/fs_Directory.h"
#include "nn/fs/fs_File.h"
#include "nn/fs/fs_Mount.h"
#include "settings_table.h"
#include "test_harness.h"

using namespace nn::fs;
namespace stdfs = std::filesystem;

extern "C" {
extern const char* hos_user_dir;
extern const uint64_t hos_program_id = 0x0123456789abcdef;
int hos_mods_romfs(const char*, char*, size_t) { return 0; }
int hos_mods_dir_extras(const char*, const char*, void (*)(void*, const char*, int, uint64_t), void*) { return 0; }
int hos_scene_watched() { return 0; }
void hos_scene_fs_read() {}
void nvn_pool_file_read(uint64_t, uint64_t, int) {}
void texwatch_kernel_write(uint64_t, uint64_t, const char*) {}
void texwatch_kernel_write_done() {}
int hos_folder_takes_files(const char* pFolder);
}

namespace {

constexpr u32 kNotFound = 0x202, kNotEnoughSpace = 0x3C02, kFileNotClosed = 0x327202;
constexpr nn::account::Uid kUid{1, 2};

/// The files of a save folder and what is in them; a folder ends with '/'
using Files = std::map<std::string, std::string>;
using Clock = std::chrono::steady_clock;

std::string g_Folder, g_User, g_Save;

std::string Get(const stdfs::path& path) {
    std::ifstream file(path);
    return {std::istreambuf_iterator<char>(file), {}};
}
Files ReadFolder(const std::string& folder) {
    Files files;
    for (const stdfs::directory_entry& entry : stdfs::recursive_directory_iterator(folder)) {
        const std::string name = stdfs::relative(entry.path(), folder).string();
        if (entry.is_directory()) files[name + "/"];
        else files[name] = Get(entry.path());
    }
    return files;
}
void WriteFolder(const std::string& folder, const Files& files) {
    stdfs::create_directories(folder);
    for (const auto& [name, text] : files) {
        if (name.ends_with('/')) {
            stdfs::create_directories(folder + "/" + name);
            continue;
        }
        stdfs::create_directories(stdfs::path(folder + "/" + name).parent_path());
        std::ofstream(folder + "/" + name) << text;
    }
}

/// As the game writes one: opened, emptied, one write, a flush
u32 Write(const char* pPath, const std::string& text) {
    if (const u32 result = CreateFile(pPath, 0); result != 0 && result != 0x402) return result;
    FileHandle file;
    if (const u32 result = OpenFile(&file, pPath, OpenMode_Read | OpenMode_Write); result != 0) return result;
    u32 result = SetFileSize(file, 0);
    if (result == 0) result = WriteFile(file, 0, text.data(), text.size(), {0});
    if (result == 0) result = FlushFile(file);
    CloseFile(file);
    return result;
}
std::string Read(const char* pPath) {
    FileHandle file;
    if (OpenFile(&file, pPath, OpenMode_Read) != 0) return "(none)";
    char text[64];
    u64 count = 0;
    ReadFile(&count, file, 0, text, sizeof(text));
    CloseFile(file);
    return {text, count};
}

const Files kOld{{"progress.sav", "old progress"}, {"caption.sav", "old caption"}, {"gone.sav", "old"}, {"named.sav", "moved"}, {"slot/", ""}, {"slot/a", "old a"}, {"slot/b", "old b"}};
const Files kNew{{"progress.sav", "new progress, longer"}, {"caption.sav", "new"}, {"renamed.sav", "moved"}, {"slot/", ""}, {"slot/c", "new c"}, {"new/", ""}, {"new/deep/", ""}, {"new/deep/file", "x"}};

/// All kinds of changes in one commit
void Save() {
    MountSaveData("save", kUid);
    const bool isDone = Write("save:/progress.sav", kNew.at("progress.sav")) == 0 && Write("save:/caption.sav", "new") == 0 && DeleteFile("save:/gone.sav") == 0 &&
                        RenameFile("save:/named.sav", "save:/renamed.sav") == 0 && DeleteDirectoryRecursively("save:/slot") == 0 && CreateDirectory("save:/slot") == 0 &&
                        Write("save:/slot/c", "new c") == 0 && Write("save:/new/deep/file", "x") == 0 && Read("save:/progress.sav") == kNew.at("progress.sav") &&
                        Read("save:/slot/a") == "(none)" && Commit("save") == 0;
    if (!isDone) _exit(1);
}
void Mount() { MountSaveData("save", kUid); }

/// Runs it in a process that is killed at its `steps`th stop at a system call (each stops twice, before and after). False: it
/// had ended before
bool RunKilled(int steps, void (*run)(), const std::function<void(pid_t child)>& look = {}) {
    std::fflush(nullptr);
    const pid_t child = fork();
    if (child == 0) {
        const int none = open("/dev/null", O_WRONLY);
        dup2(none, STDERR_FILENO);
        ptrace(PTRACE_TRACEME, 0, nullptr, nullptr);
        raise(SIGSTOP);
        run();
        _exit(0);
    }
    int status;
    waitpid(child, &status, 0);
    ptrace(PTRACE_SETOPTIONS, child, nullptr, PTRACE_O_EXITKILL | PTRACE_O_TRACESYSGOOD);
    for (int i = 0; i < steps; ++i) {
        ptrace(PTRACE_SYSCALL, child, nullptr, nullptr);
        waitpid(child, &status, 0);
        if (WIFEXITED(status)) {
            NN_TEST_CHECK(WEXITSTATUS(status) == 0);
            return false;
        }
        if (look) look(child);
    }
    kill(child, SIGKILL);
    waitpid(child, &status, 0);
    return true;
}

void Reset(const Files& files) {
    stdfs::remove_all(g_User);
    WriteFolder(g_Save, files);
}
/// What the next start finds, and that nothing of an unfinished save stays
Files Load() {
    NN_TEST_CHECK(RunInChild(Mount).HasExited(0));
    int left = 0;
    for (const stdfs::directory_entry& entry : stdfs::recursive_directory_iterator(g_Save + ".staging")) left += !entry.is_directory() && !entry.path().string().ends_with("lock");
    NN_TEST_CHECK(left == 0);
    return ReadFolder(g_Save);
}

void TestKilled() {
    int old = 0, whole = 0, finished = 0, step = 1;
    for (bool isKilled = true; isKilled; ++step) {
        Reset(kOld);
        isKilled = RunKilled(step, Save);
        // (the marker is there: the mount finishes the save, and is killed too)
        const bool isUnfinished = stdfs::exists(g_Save + ".staging/1/commit") || stdfs::exists(g_Save + ".staging/1/moves");
        if (isUnfinished) {
            ++finished;
            const std::string kept = g_Folder + "/kept";
            stdfs::remove_all(kept);
            stdfs::copy(g_User, kept, stdfs::copy_options::recursive);
            for (int again = 1 + step % 23; RunKilled(again, Mount); again += 23) {
                NN_TEST_CHECK(Load() == kNew);
                stdfs::remove_all(g_User);
                stdfs::copy(kept, g_User, stdfs::copy_options::recursive);
            }
        }
        const Files found = Load();
        NN_TEST_CHECK(found == kOld || found == kNew);
        NN_TEST_CHECK(!isUnfinished || found == kNew);
        NN_TEST_CHECK(isKilled || found == kNew);
        NN_TEST_CHECK(whole == 0 || found == kNew);   // (never back to the old one)
        found == kNew ? ++whole : ++old;
    }
    NN_TEST_CHECK(old > 50 && whole > 20 && finished > 20);
    std::printf("killed at %d places: %d times the old save, %d times the new one, %d of them finished by the mount\n", step - 2, old, whole, finished);
}

/// What a power cut leaves is what was flushed: the staged files and the marker before the marker has its name, the folders that
/// files were moved in before it goes
class FlushOrder {
public:
    /// At the end of a system call
    void Note(pid_t child, const __ptrace_syscall_info& entry, int64_t result) {
        if (result < 0) return;
        const auto path = [&](int argument) { return ReadText(child, entry.entry.args[argument]); };
        const auto file = [&] { return m_Files[static_cast<int>(entry.entry.args[0])]; };
        switch (entry.entry.nr) {
        case SYS_openat: m_Files[static_cast<int>(result)] = path(1); break;
        case SYS_pwrite64:
        case SYS_ftruncate: m_Unflushed.insert(file()); break;
        case SYS_fsync:
        case SYS_fdatasync: m_Unflushed.erase(file()); break;
        case SYS_mkdir: m_Unflushed.insert(GetParent(path(0))); break;
        case SYS_rmdir: m_Unflushed.insert(GetParent(path(0))); break;
        case SYS_unlink:
            if (path(0).ends_with("/commit") || path(0).ends_with("/moves")) CheckFlushed(g_Save), ++m_Ends;
            m_Unflushed.insert(GetParent(path(0)));
            break;
        case SYS_rename:
            if (path(1).ends_with("/commit")) CheckFlushed(g_Save + ".staging"), ++m_Markers;
            m_Unflushed.insert(GetParent(path(0))), m_Unflushed.insert(GetParent(path(1)));
            break;
        default: break;
        }
    }
    void Finish() const { NN_TEST_CHECK(m_Markers == 1 && m_Ends == 1); }

private:
    static std::string GetParent(const std::string& path) { return stdfs::path(path).parent_path().string(); }
    static std::string ReadText(pid_t child, uint64_t address) {
        std::string text;
        for (char c;; ++address) {
            iovec to{&c, 1}, from{reinterpret_cast<void*>(address), 1};
            if (process_vm_readv(child, &to, 1, &from, 1, 0) != 1 || c == 0) return text;
            text += c;
        }
    }
    void CheckFlushed(const std::string& folder) const {
        for (const std::string& path : m_Unflushed) {
            // (the probe's and the staging folder's own entries hold nothing of the save)
            const bool isOfSave = (path + "/").starts_with(folder + "/") && !path.ends_with("/lock") && !path.ends_with(".lock");
            if (isOfSave) std::printf("not flushed: %s\n", path.c_str());
            NN_TEST_CHECK(!isOfSave);
        }
    }

    std::map<int, std::string> m_Files;
    std::set<std::string> m_Unflushed;
    int m_Markers = 0, m_Ends = 0;
};
void TestFlushOrder() {
    Reset(kOld);
    NN_TEST_CHECK(RunInChild(Mount).HasExited(0));   // (the staging folder is there)
    FlushOrder order;
    __ptrace_syscall_info entry{};
    NN_TEST_CHECK(!RunKilled(1 << 20, Save, [&](pid_t child) {
        __ptrace_syscall_info info{};
        ptrace(PTRACE_GET_SYSCALL_INFO, child, sizeof(info), &info);
        if (info.op == PTRACE_SYSCALL_INFO_ENTRY) entry = info;
        else if (info.op == PTRACE_SYSCALL_INFO_EXIT) order.Note(child, entry, info.exit.rval);
    }));
    order.Finish();
}

/// The first save of a new game
void TestFirstSave() {
    const Files save{{"account.sav", "account"}, {"slot_00/", ""}, {"slot_00/progress.sav", "first"}};
    const auto run = [] {
        Mount();
        if (Write("save:/account.sav", "account") != 0 || Write("save:/slot_00/progress.sav", "first") != 0 || Commit("save") != 0) _exit(1);
    };
    for (int step = 1;; step += 5) {
        stdfs::remove_all(g_User);
        const bool isKilled = RunKilled(step, run);
        if (!stdfs::exists(g_User)) stdfs::create_directories(g_User);
        const Files found = Load();
        NN_TEST_CHECK(found.empty() ? isKilled : found == save);
        if (!isKilled) break;
    }
}

/// Without a commit nothing counts, and a commit waits for the file to be closed
void TestCommit() {
    Reset(kOld);
    const ChildEnd end = RunInChild([] {
        Mount();
        FileHandle file;
        const bool isRight = Write("save:/caption.sav", "changed") == 0 && Read("save:/caption.sav") == "changed" && OpenFile(&file, "save:/progress.sav", OpenMode_Write) == 0 &&
                             Commit("save") == kFileNotClosed;
        CloseFile(file);
        Unmount("save");
        Mount();
        _exit(isRight && Read("save:/caption.sav") == "old caption" ? 0 : 1);
    });
    NN_TEST_CHECK(end.HasExited(0) && end.HasSaid("were not committed: dropped") && ReadFolder(g_Save) == kOld);

    // Two processes: each commit is whole, the later one counts
    const ChildEnd both = RunInChild([] {
        Mount();
        if (Write("save:/caption.sav", "first") != 0) _exit(1);
        const ChildEnd other = RunInChild([] {
            hos_user_dir = g_User.c_str();
            MountSaveData("mine", kUid);   // (the parent's slot is locked)
            _exit(Write("mine:/caption.sav", "second") == 0 && Write("mine:/slot/b", "second") == 0 && Commit("mine") == 0 ? 0 : 1);
        });
        _exit(other.HasExited(0) && Read("save:/caption.sav") == "first" && Commit("save") == 0 ? 0 : 1);
    });
    NN_TEST_CHECK(both.HasExited(0) && Get(g_Save + "/caption.sav") == "first" && Get(g_Save + "/slot/b") == "second");

    // A damaged marker: the old save stays, and what was there is kept
    Reset(kOld);
    WriteFolder(g_Save + ".staging/1", {{"commit", "ounce save commit 1\nfile caption.sav\nend 0123456789abcdef\n"}, {"files/caption.sav", "new"}});
    NN_TEST_CHECK(RunInChild(Mount).HasSaid("is damaged") && ReadFolder(g_Save) == kOld && Get(g_Save + ".staging/1/damaged.files/caption.sav") == "new");
}

/// The save folder is a link to one on another disk
void TestOtherDisk() {
    char other[] = "/dev/shm/test_save.XXXXXX";
    if (!mkdtemp(other)) return;
    WriteFolder(other, kOld);
    stdfs::remove_all(g_User);
    stdfs::create_directories(stdfs::path(g_Save).parent_path());
    stdfs::create_symlink(other, g_Save);
    NN_TEST_CHECK(RunInChild(Save).HasExited(0) && ReadFolder(other) == kNew && stdfs::is_symlink(g_Save));
    // (killed on the way, and finished by the mount)
    for (int step = 1, isKilled = 1; isKilled; step += 41) {
        stdfs::remove_all(g_Save + ".staging");
        for (const stdfs::directory_entry& entry : stdfs::directory_iterator(other)) stdfs::remove_all(entry.path());
        WriteFolder(other, kOld);
        isKilled = RunKilled(step, Save);
        const Files found = Load();
        NN_TEST_CHECK(found == kNew || (isKilled && found == kOld));
    }
    stdfs::remove_all(other);
}

/// A save that is there and cannot be read is not "no save"
void TestUnreadable() {
    if (geteuid() == 0) return;
    Reset(kOld);
    stdfs::permissions(g_Save + "/progress.sav", stdfs::perms::none);
    for (const int mode : {OpenMode_Read, OpenMode_Write}) {
        const ChildEnd end = RunInChild([&] {
            Mount();
            FileHandle file;
            OpenFile(&file, "save:/progress.sav", mode);
        });
        NN_TEST_CHECK(!end.HasExited(0) && end.HasSaid("save:/progress.sav cannot be read (not allowed). The program ends"));
    }
    // One that is read-only: the new file takes its place
    stdfs::permissions(g_Save + "/progress.sav", stdfs::perms::owner_read);
    NN_TEST_CHECK(RunInChild([] { Mount(), _exit(Write("save:/progress.sav", "new") == 0 && Commit("save") == 0 ? 0 : 1); }).HasExited(0) && Get(g_Save + "/progress.sav") == "new");
    // The folder
    Reset(kOld);
    stdfs::permissions(g_Save + "/slot", stdfs::perms::none);
    const ChildEnd end = RunInChild([] {
        Mount();
        DirectoryHandle handle;
        OpenDirectory(&handle, "save:/slot", 3);
    });
    NN_TEST_CHECK(!end.HasExited(0) && end.HasSaid("save:/slot cannot be read (not allowed)"));
    stdfs::permissions(g_Save + "/slot", stdfs::perms::owner_all);
    NN_TEST_CHECK(hos_folder_takes_files(g_Save.c_str()) == 1 && hos_folder_takes_files("/proc") == 0);
}

/// On a disk of 256 KB (a tmpfs of its own, where the system lets a user mount one)
void TestFullDisk() {
    stdfs::remove_all(g_User);
    stdfs::create_directories(g_User);
    const ChildEnd end = RunInChild([] {
        const std::string user = "0 " + std::to_string(getuid()) + " 1", group = "0 " + std::to_string(getgid()) + " 1";
        if (unshare(CLONE_NEWUSER | CLONE_NEWNS) != 0) _exit(77);
        std::ofstream("/proc/self/setgroups") << "deny";
        std::ofstream("/proc/self/uid_map") << user;
        std::ofstream("/proc/self/gid_map") << group;
        if (mount("none", g_User.c_str(), "tmpfs", 0, "size=256k") != 0) _exit(77);
        WriteFolder(g_Save, kOld);
        Mount();
        const std::string big(200 << 10, 'x');
        int refused = 0;
        if (Write("save:/progress.sav", big) != 0 || Commit("save") != 0) _exit(2);
        char text[1200];
        if (host::GetNotice(text, sizeof(text))) _exit(6);
        const Clock::time_point start = Clock::now();
        for (int i = 0; i < 3; ++i) refused += Write("save:/progress.sav", big + "y") == kNotEnoughSpace;
        const Clock::duration taken = Clock::now() - start;   // (a second each: the game tries again without a pause)
        if (refused != 3 || taken < std::chrono::seconds(3) || taken > std::chrono::seconds(8)) _exit(3);
        if (!host::GetNotice(text, sizeof(text)) || text != "Saving failed: the disk is full (" + g_Save + "). Your last save is kept.") _exit(7);
        if (Get(g_Save + "/progress.sav") != big || Get(g_Save + "/caption.sav") != "old caption") _exit(4);   // (the old save)
        if (Write("save:/progress.sav", "small") != 0 || Commit("save") != 0 || Get(g_Save + "/progress.sav") != "small") _exit(5);   // (there is room again)
        if (host::GetNotice(text, sizeof(text))) _exit(8);
        _exit(0);
    });
    if (end.HasExited(77)) {
        std::printf("no tmpfs of its own here: the full disk is not tested\n");
        return;
    }
    const size_t first = end.said.find("the disk is full");
    NN_TEST_CHECK(end.HasExited(0) && first != std::string::npos && end.said.find("the disk is full", first + 1) == std::string::npos);
}

/// The program's end waits for a commit that is on its way, and not for one that does not come
void TestEnd() {
    Reset(kOld);
    const auto save = [](int commitAfterMs) {
        Mount();
        if (Write("save:/progress.sav", "late") != 0) _exit(1);
        std::thread([=] {
            usleep(static_cast<useconds_t>(commitAfterMs) * 1000);
            Commit("save");
        }).detach();
        host::ExitProcess(0);
    };
    NN_TEST_CHECK(RunInChild([&] { save(300); }).HasExited(0) && Get(g_Save + "/progress.sav") == "late");
    Reset(kOld);
    const Clock::time_point start = Clock::now();
    const ChildEnd end = RunInChild([&] { save(15000); });
    NN_TEST_CHECK(end.HasExited(0) && end.HasSaid("the game has done nothing for a second") && Clock::now() - start < std::chrono::seconds(8) && Load() == kOld);
    // (nor for the game's tries to save on a full disk, one of which is in its pause)
    if (geteuid() == 0) return;
    const Clock::time_point refusedStart = Clock::now();
    const ChildEnd refused = RunInChild([] {
        Mount();
        if (Write("save:/progress.sav", "late") != 0) _exit(1);
        stdfs::permissions(g_Save, stdfs::perms::owner_read | stdfs::perms::owner_exec);
        std::thread([] { for (;;) Commit("save"); }).detach();
        usleep(200000);
        host::ExitProcess(0);
    });
    stdfs::permissions(g_Save, stdfs::perms::owner_all);
    NN_TEST_CHECK(refused.HasExited(0) && refused.HasSaid("the PC refuses them") && Clock::now() - refusedStart < std::chrono::milliseconds(900));
}

}  // namespace

int main() {
    ounce_test::RegisterSettings();
    char folder[] = "/tmp/test_save.XXXXXX";
    if (!mkdtemp(folder)) return 1;
    g_Folder = folder, g_User = g_Folder + "/user", g_Save = g_User + "/save/0123456789abcdef/00000000000000020000000000000001";
    hos_user_dir = g_User.c_str();
    TestFlushOrder();
    TestKilled();
    TestFirstSave();
    TestCommit();
    TestOtherDisk();
    TestUnreadable();
    TestFullDisk();
    TestEnd();
    stdfs::remove_all(g_Folder);
    if (nn::test::g_Failures == 0) std::printf("test_save: all passed\n");
    return nn::test::g_Failures != 0;
}
