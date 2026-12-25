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
#include <sys/file.h>
#include <sys/mount.h>
#include <sys/ptrace.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <sys/user.h>
#include <thread>
#include <utility>
#include <vector>

#include "child_process.h"
#include "host/host_Notice.h"
#include "host/host_Process.h"
#include "nn/fs/fs_Directory.h"
#include "nn/fs/fs_File.h"
#include "nn/fs/fs_Mount.h"
#include "settings_table.h"
#include "test_clock.h"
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
}

namespace {

constexpr u32 kNotFound = 0x202, kNotEnoughSpace = 0x3C02, kFileNotClosed = 0x327202;
constexpr nn::account::Uid kUid{1, 2};

/// The files of a save folder and what is in them; a folder ends with '/'
using Files = std::map<std::string, std::string>;
using Clock = std::chrono::steady_clock;

std::string g_Folder, g_User, g_Save;
int g_SlowFlushMs = 0;

std::string Get(const stdfs::path& path) {
    std::ifstream file(path);
    return {std::istreambuf_iterator<char>(file), {}};
}
Files ReadFolder(const std::string& folder) {
    Files files;
    for (const stdfs::directory_entry& entry : stdfs::recursive_directory_iterator(folder)) {
        const std::string name = entry.path().lexically_relative(folder).string();
        if (name.starts_with(".write_test.")) continue;   // (the mount's probe, when it is killed there: the next one removes it)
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
bool Exists(const char* pPath) {
    DirectoryEntryType type;
    return GetEntryType(&type, pPath) == 0;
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

/// Runs it in a process whose system calls go through `onCall`, before and after each. It can change the registers: what a call
/// is, and what it answers. The status it ended with
using OnCall = std::function<bool(pid_t child, bool isBefore, user_regs_struct& regs)>;   ///< true: `regs` was changed
int RunTraced(const std::function<void()>& run, const OnCall& onCall, bool isQuiet = true) {
    std::fflush(nullptr);
    const pid_t child = fork();
    if (child == 0) {
        if (isQuiet) dup2(open("/dev/null", O_WRONLY), STDERR_FILENO);
        ptrace(PTRACE_TRACEME, 0, nullptr, nullptr);
        raise(SIGSTOP);
        run();
        _exit(0);
    }
    int status;
    waitpid(child, &status, 0);
    ptrace(PTRACE_SETOPTIONS, child, nullptr, PTRACE_O_EXITKILL | PTRACE_O_TRACESYSGOOD);
    for (;;) {
        ptrace(PTRACE_SYSCALL, child, nullptr, nullptr);
        waitpid(child, &status, 0);
        if (!WIFSTOPPED(status)) return status;
        if (WSTOPSIG(status) != (SIGTRAP | 0x80)) continue;
        __ptrace_syscall_info info{};
        ptrace(PTRACE_GET_SYSCALL_INFO, child, sizeof(info), &info);
        user_regs_struct regs;
        ptrace(PTRACE_GETREGS, child, nullptr, &regs);
        if (onCall(child, info.op == PTRACE_SYSCALL_INFO_ENTRY, regs)) ptrace(PTRACE_SETREGS, child, nullptr, &regs);
    }
}
/// A call that is not made and answers `result`
struct Answer {
    bool isPending = false;
    long result = 0;

    bool Skip(user_regs_struct& regs, long answer) {
        isPending = true, result = answer;
        regs.orig_rax = ~0ull;
        return true;
    }
    bool Give(user_regs_struct& regs) {
        if (!std::exchange(isPending, false)) return false;
        regs.rax = static_cast<unsigned long long>(result);
        return true;
    }
};
std::string ReadText(pid_t child, uint64_t address) {
    std::string text;
    for (char c;; ++address) {
        iovec to{&c, 1}, from{reinterpret_cast<void*>(address), 1};
        if (process_vm_readv(child, &to, 1, &from, 1, 0) != 1 || c == 0) return text;
        text += c;
    }
}

/// Runs it in a process that is killed right before the `count`th call that changes something on the disk: every state that there
/// is between two of them. False: it had ended before
bool RunKilled(int count, void (*run)()) {
    const int status = RunTraced(run, [&](pid_t child, bool isBefore, user_regs_struct& regs) {
        if (!isBefore) return false;
        switch (regs.orig_rax) {
        case SYS_openat:
            if ((regs.rdx & (O_CREAT | O_TRUNC)) == 0) return false;
            break;
        case SYS_pwrite64: case SYS_ftruncate: case SYS_rename: case SYS_renameat2: case SYS_unlink: case SYS_rmdir: case SYS_mkdir: break;
        default: return false;
        }
        if (--count == 0) kill(child, SIGKILL);
        return false;
    });
    NN_TEST_CHECK(WIFSIGNALED(status) || (WIFEXITED(status) && WEXITSTATUS(status) == 0));
    return WIFSIGNALED(status);
}

void Reset(const Files& files) {
    stdfs::remove_all(g_User);
    WriteFolder(g_Save, files);
}
/// What the next start finds, and that nothing of an unfinished save stays
Files Load() {
    NN_TEST_CHECK(RunInChild(Mount).HasExited(0));
    int left = 0;
    for (const stdfs::directory_entry& entry : stdfs::recursive_directory_iterator(stdfs::canonical(g_Save).string() + ".staging")) left += !entry.is_directory() && !entry.path().string().ends_with("lock") && entry.path().string().find(".staging/other.") == std::string::npos;
    NN_TEST_CHECK(left == 0);
    return ReadFolder(g_Save);
}

/// The old save, and the new one staged with its marker: killed right after the marker had its name
void CutAfterMarker() {
    Reset(kOld);
    bool isMarked = false;
    const int status = RunTraced(Save, [&](pid_t child, bool isBefore, user_regs_struct& regs) {
        if (isBefore && isMarked) kill(child, SIGKILL);
        if (isBefore && regs.orig_rax == SYS_rename && ReadText(child, regs.rsi).ends_with("/commit")) isMarked = true;
        return false;
    });
    NN_TEST_CHECK(WIFSIGNALED(status) && ReadFolder(g_Save) == kOld && stdfs::exists(g_Save + ".staging/1/commit"));
}

/// Every one of the places takes minutes on a busy PC: a sample, unless TEST_SAVE_ALL is set (after a change of the journal)
int GetStride() {
    static const int s_Stride = getenv("TEST_SAVE_ALL") != nullptr ? 1 : 8;
    return s_Stride;
}

void TestKilled() {
    int old = 0, whole = 0, finished = 0, step = 1;
    for (bool isKilled = true; isKilled; ++step) {
        Reset(kOld);
        isKilled = RunKilled(step, Save);
        // (the marker is there: the mount finishes the save, and is killed too)
        const bool isUnfinished = stdfs::exists(g_Save + ".staging/1/commit");
        if (isUnfinished) {
            ++finished;
            const std::string kept = g_Folder + "/kept";
            stdfs::remove_all(kept);
            stdfs::copy(g_User, kept, stdfs::copy_options::recursive);
            for (int again = 1 + step % 3; RunKilled(again, Mount); again += 3 * GetStride()) {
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
    NN_TEST_CHECK(old > 20 && whole > 10 && finished > 5);
    std::printf("killed at %d places: %d times the old save, %d times the new one, %d of them finished by the mount\n", step - 2, old, whole, finished);
}

/// What a power cut leaves is what was flushed: before the marker has its name, all that it needs; before anything of the save
/// changes, the marker's name; before the marker goes, the save
class FlushOrder {
public:
    void Note(pid_t child, bool isBefore, const user_regs_struct& regs) {
        if (isBefore) {
            m_Call = regs;
            m_Path = m_To = "";
            switch (regs.orig_rax) {
            case SYS_openat: m_Path = ReadText(child, regs.rsi), m_IsNew = !stdfs::exists(m_Path); break;
            case SYS_rename: m_To = ReadText(child, regs.rsi); [[fallthrough]];
            case SYS_mkdir:
            case SYS_rmdir:
            case SYS_unlink: m_Path = ReadText(child, regs.rdi); break;
            default: break;
            }
            return;
        }
        const long result = static_cast<long>(regs.rax);
        const std::string& file = m_Files[static_cast<int>(m_Call.rdi)];
        switch (m_Call.orig_rax) {
        case SYS_openat:
            if (result < 0) break;
            m_Files[static_cast<int>(result)] = m_Path;
            if ((m_Call.rdx & O_CREAT) != 0 && m_IsNew) m_Unflushed.insert(GetParent(m_Path));
            if ((m_Call.rdx & (O_CREAT | O_TRUNC)) != 0) CheckGone(m_Path);
            if ((m_Call.rdx & O_TRUNC) != 0) m_Unflushed.insert(m_Path), m_Lost.erase(m_Path);
            break;
        case SYS_pwrite64:
        case SYS_ftruncate:
            if (m_Call.orig_rax == SYS_ftruncate && m_Call.rsi == 0) m_Lost.erase(file);
            m_Unflushed.insert(file);
            CheckGone(file);
            break;
        case SYS_fsync:
        case SYS_fdatasync:
            // (told once: the data is gone, and the next flush succeeds)
            if (result < 0 && m_Call.orig_rax == SYS_fdatasync) m_Lost.insert(file);
            m_Unflushed.erase(file);
            if (file == g_Save + ".staging/1") m_IsNamed = m_HasMarker, m_IsGoing = false;
            break;
        case SYS_mkdir:
        case SYS_rmdir:
            if (result < 0 || m_Path.find("/.write_test.") != m_Path.npos) break;   // (the mount's probe)
            m_Unflushed.insert(GetParent(m_Path));
            CheckNamed(m_Path);
            break;
        case SYS_unlink:
            if (result < 0) break;
            if (m_Path.ends_with(".staging/1/commit")) Check(false), ++m_Ends, m_HasMarker = m_IsNamed = false, m_IsGoing = true;
            m_Unflushed.erase(m_Path), m_Unflushed.insert(GetParent(m_Path));
            CheckNamed(m_Path);
            break;
        case SYS_rename: {
            if (result < 0) break;
            if (m_To.ends_with(".staging/1/commit")) Check(true), ++m_Markers, m_HasMarker = true;
            if (m_Unflushed.erase(m_Path) != 0) m_Unflushed.insert(m_To);
            else m_Unflushed.erase(m_To);
            if (m_Lost.erase(m_Path) != 0) m_Lost.insert(m_To);
            else m_Lost.erase(m_To);
            m_Unflushed.insert(GetParent(m_Path)), m_Unflushed.insert(GetParent(m_To));
            CheckNamed(m_To);
            break;
        }
        default: break;
        }
    }
    /// The process ended: the save is committed
    void Finish(int markers) const {
        NN_TEST_CHECK(m_Markers == markers && m_Ends == 1);
    }
    void SetHasMarker() { m_HasMarker = true; }

private:
    static std::string GetParent(const std::string& path) { return stdfs::path(path).parent_path().string(); }
    void CheckNamed(const std::string& path) const {
        const bool isRight = !m_HasMarker || m_IsNamed || !path.starts_with(g_Save + "/");
        if (!isRight) std::printf("changed before the marker's name was flushed: %s\n", path.c_str());
        NN_TEST_CHECK(isRight);
    }
    /// Before the staging of the next save, the marker of the last one is gone for good
    void CheckGone(const std::string& path) const {
        const bool isRight = !m_IsGoing || !path.starts_with(g_Save + ".staging/1/");
        if (!isRight) std::printf("staged before the marker's end was flushed: %s\n", path.c_str());
        NN_TEST_CHECK(isRight);
    }
    void Check(bool isMarker) const {
        for (const std::set<std::string>* pPaths : {&m_Unflushed, &m_Lost}) {
            for (const std::string& path : *pPaths) {
                if (!path.starts_with(g_Folder) || path.starts_with(g_Folder + "/temporary") || path.ends_with("lock")) continue;
                // (the marker's folder is flushed with its name; the staging is not needed at the end)
                if (isMarker ? path == g_Save + ".staging/1" : path.starts_with(g_Save + ".staging")) continue;
                std::printf("not flushed before the marker %s: %s\n", isMarker ? "has its name" : "goes", path.c_str());
                NN_TEST_CHECK(false);
            }
        }
    }

    user_regs_struct m_Call{};
    std::string m_Path, m_To;
    std::map<int, std::string> m_Files;
    std::set<std::string> m_Unflushed, m_Lost;
    int m_Markers = 0, m_Ends = 0;
    bool m_HasMarker = false, m_IsNamed = false, m_IsGoing = false, m_IsNew = false;
};

void FirstSave() {
    Mount();
    if (Write("save:/account.sav", "account") != 0 || Write("save:/slot_00/progress.sav", "first") != 0 || Commit("save") != 0) _exit(1);
}

/// A save file is a link to one elsewhere, as programs that keep saves in step make them: it stays one. And a slot's folder is a
/// link to another disk's
void LinkSave() {
    stdfs::remove_all(g_Folder + "/real");
    WriteFolder(g_Folder + "/real", {{"progress.sav", "old progress"}});
    stdfs::remove(g_Save + "/progress.sav");
    stdfs::create_symlink(g_Folder + "/real/progress.sav", g_Save + "/progress.sav");
}
void TestFlushOrder() {
    const auto run = [](void (*save)(), int markers, bool hasMarker) {
        FlushOrder order;
        if (hasMarker) order.SetHasMarker();
        const int status = RunTraced(save, [&](pid_t child, bool isBefore, user_regs_struct& regs) { return order.Note(child, isBefore, regs), false; });
        NN_TEST_CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
        order.Finish(markers);
    };
    Reset(kOld);
    run(Save, 1, false);
    NN_TEST_CHECK(ReadFolder(g_Save) == kNew);
    stdfs::remove_all(g_User);
    run(FirstSave, 1, false);
    Reset(kOld);
    LinkSave();
    run(Save, 1, false);
    NN_TEST_CHECK(stdfs::is_symlink(g_Save + "/progress.sav") && Get(g_Folder + "/real/progress.sav") == kNew.at("progress.sav") && ReadFolder(g_Save) == kNew);
    // A commit that only removes
    Reset(kOld);
    run([] { Mount(), _exit(DeleteFile("save:/slot/a") == 0 && Commit("save") == 0 ? 0 : 1); }, 1, false);
    NN_TEST_CHECK(!stdfs::exists(g_Save + "/slot/a") && stdfs::exists(g_Save + "/slot/b"));
    // The mount that finishes a save
    CutAfterMarker();
    run(Mount, 0, true);
    NN_TEST_CHECK(ReadFolder(g_Save) == kNew);
}

/// Each system call of a save fails once, and the game tries again until it is told that the save is there: it is then
void TestEachFailure() {
    const auto save = [] {
        const auto until = [](auto&& change) {
            for (int i = 0; change() != 0; ++i) {
                if (i == 20) _exit(1);
            }
        };
        MountSaveData("save", kUid);
        until([] { return Write("save:/progress.sav", kNew.at("progress.sav")); });
        until([] { return Write("save:/caption.sav", "new"); });
        until([] { return Exists("save:/gone.sav") ? DeleteFile("save:/gone.sav") : 0; });
        until([] { return Exists("save:/renamed.sav") ? 0 : RenameFile("save:/named.sav", "save:/renamed.sav"); });
        until([] { return Exists("save:/slot/a") ? DeleteDirectoryRecursively("save:/slot") : 0; });
        until([] { return Exists("save:/slot") ? 0 : CreateDirectory("save:/slot"); });
        until([] { return Write("save:/slot/c", "new c"); });
        until([] { return Write("save:/new/deep/file", "x"); });
        until([] { return Commit("save"); });
    };
    const std::set<long> calls{SYS_openat, SYS_read,  SYS_pread64, SYS_pwrite64, SYS_ftruncate, SYS_fsync, SYS_fdatasync, SYS_rename, SYS_renameat2, SYS_unlink,
                               SYS_rmdir,  SYS_mkdir, SYS_stat,    SYS_lstat,    SYS_newfstatat, SYS_fstat, SYS_getdents64, SYS_flock,  SYS_readlink};
    int count = 0;
    for (bool isLast = false; !isLast; count += GetStride()) {
        Reset(kOld);
        FlushOrder order;
        Answer answer;
        int left = count, reachedAt = 0;
        const int status = RunTraced(save, [&](pid_t child, bool isBefore, user_regs_struct& regs) {
            bool isChanged = false;
            if (!isBefore) isChanged = answer.Give(regs);
            order.Note(child, isBefore, regs);
            if (!isBefore) return isChanged;
            if (!calls.contains(static_cast<long>(regs.orig_rax))) return false;
            // (what the process does for itself does not count)
            if (regs.orig_rax == SYS_openat && !ReadText(child, regs.rsi).starts_with(g_Folder)) return false;
            if (left-- != 0) return false;
            reachedAt = static_cast<int>(regs.orig_rax);
            return answer.Skip(regs, -EIO);
        });
        isLast = reachedAt == 0;
        const bool isRight = WIFEXITED(status) && WEXITSTATUS(status) == 0 && ReadFolder(g_Save) == kNew;
        if (!isRight) std::printf("call %d failed at %d: status %x\n", reachedAt, count, status);
        NN_TEST_CHECK(isRight);
        NN_TEST_CHECK(Load() == kNew);
    }
    NN_TEST_CHECK(count > 150);
    std::printf("%d system calls, each %dth failed once\n", count - 1, GetStride());
}

/// A power cut brings the marker of a save back that was done, while the next one is staged half way: the done one stays
void TestMarkerBack() {
    for (int writes = 0; writes <= 5; ++writes) {
        Reset(kOld);
        std::string marker;
        int left = writes;
        const int status = RunTraced([] {
            Save();
            for (const char* pPath : {"save:/progress.sav", "save:/caption.sav", "save:/slot/c"}) Write(pPath, "the next save");
            _exit(1);
        }, [&](pid_t child, bool isBefore, user_regs_struct& regs) {
            const std::string path = g_Save + ".staging/1/commit";
            if (marker.empty() && isBefore && stdfs::exists(path)) marker = Get(path);
            if (marker.empty() || !isBefore || stdfs::exists(path) || (regs.orig_rax != SYS_pwrite64 && regs.orig_rax != SYS_ftruncate)) return false;
            if (left-- == 0) kill(child, SIGKILL);
            return false;
        });
        NN_TEST_CHECK(WIFSIGNALED(status) && !marker.empty() && stdfs::exists(g_Save + ".staging/1/files/progress.sav"));
        std::ofstream(g_Save + ".staging/1/commit") << marker;
        NN_TEST_CHECK(Load() == kNew && !stdfs::exists(g_Save + ".staging/superseded.1"));
    }
}

/// Something else changes the save while the game runs and its commit is refused half way: the game's save counts, whole, and what
/// the other wrote is kept
void TestChangedMeanwhile() {
    if (geteuid() == 0) return;
    using Change = void (*)();
    const std::pair<Change, Files> cases[] = {
        {[] { std::ofstream(g_Save + "/caption.sav") << "newer"; }, {{"caption.sav", "newer"}}},
        {[] { std::ofstream(g_Save + "/slot/more") << "newer"; }, {{"slot/", ""}, {"slot/more", "newer"}}},
        {[] { stdfs::remove(g_Save + "/progress.sav"), stdfs::create_directories(g_Save + "/progress.sav/in"); }, {{"progress.sav/", ""}}},
        {[] { stdfs::remove_all(g_Save + "/new"), std::ofstream(g_Save + "/new") << "file"; }, {{"new", "file"}}},
        {[] { std::ofstream(g_Save + "/unknown") << "other"; }, {}},
    };
    for (const auto& [change, kept] : cases) {
        for (const char* pClosed : {"/slot", ""}) {
            Reset(kOld);
            const ChildEnd end = RunInChild([&] {
                Mount();
                // (as Save, but for the closed folder, which refuses the commit half way or at its start)
                const bool isStaged = Write("save:/progress.sav", kNew.at("progress.sav")) == 0 && Write("save:/caption.sav", "new") == 0 && DeleteFile("save:/gone.sav") == 0 &&
                                      RenameFile("save:/named.sav", "save:/renamed.sav") == 0 && DeleteDirectoryRecursively("save:/slot") == 0 && CreateDirectory("save:/slot") == 0 &&
                                      Write("save:/slot/c", "new c") == 0 && Write("save:/new/deep/file", "x") == 0;
                stdfs::permissions(g_Save + pClosed, stdfs::perms::owner_read | stdfs::perms::owner_exec);
                const bool isRefused = Commit("save") != 0;
                stdfs::permissions(g_Save + pClosed, stdfs::perms::owner_all);
                change();
                _exit(isStaged && isRefused && Commit("save") == 0 && Read("save:/progress.sav") == kNew.at("progress.sav") ? 0 : 1);
            });
            Files expected = kNew;
            if (kept.empty()) expected["unknown"] = "other";   // (no path of the save's)
            NN_TEST_CHECK(end.HasExited(0) && ReadFolder(g_Save) == expected);
            const std::string other = g_Save + ".staging/other.1";
            for (const auto& [name, text] : kept) NN_TEST_CHECK(name.ends_with('/') ? stdfs::is_directory(other + "/" + name) : Get(other + "/" + name) == text);
            NN_TEST_CHECK(stdfs::exists(other) == !kept.empty() && Load() == expected);
        }
    }
}

/// Something else changed one file of the save when a commit was cut half way: all that the commit had done is put back, and the
/// whole of it is kept
void TestChangedHalfWay() {
    int cuts = 0;
    for (int calls = 1;; ++calls) {
        Reset(kOld);
        bool isMarked = false;
        int left = calls;
        const int status = RunTraced(Save, [&](pid_t child, bool isBefore, user_regs_struct& regs) {
            if (!isBefore) return false;
            const bool isChange = regs.orig_rax == SYS_rename || regs.orig_rax == SYS_unlink || regs.orig_rax == SYS_rmdir || regs.orig_rax == SYS_mkdir;
            if (isMarked && isChange && --left == 0) kill(child, SIGKILL);
            if (regs.orig_rax == SYS_rename && ReadText(child, regs.rsi).ends_with(".staging/1/commit")) isMarked = true;
            return false;
        });
        if (WIFEXITED(status) || !stdfs::exists(g_Save + ".staging/1/commit")) break;
        ++cuts;
        std::ofstream(g_Save + "/caption.sav") << "newer";
        const std::string kept = g_Folder + "/kept";
        stdfs::remove_all(kept);
        stdfs::copy(g_User, kept, stdfs::copy_options::recursive);
        // (the putting back is killed too)
        for (int again = calls % 4;; again += 4 * GetStride()) {
            stdfs::remove_all(g_User);
            stdfs::copy(kept, g_User, stdfs::copy_options::recursive);
            const bool isKilled = again != 0 && RunKilled(again, Mount);
            Files expected = kOld;
            expected["caption.sav"] = "newer";
            NN_TEST_CHECK(RunInChild(Mount).HasExited(0) && ReadFolder(g_Save) == expected);
            int number = 1;
            while (stdfs::exists(g_Save + ".staging/superseded." + std::to_string(number + 1))) ++number;
            Files all, files = ReadFolder(g_Save + ".staging/superseded." + std::to_string(number) + "/files");
            for (const auto& [name, text] : files) {
                if (!name.ends_with('/')) all.insert({name, text});
            }
            NN_TEST_CHECK(all == (Files{{"progress.sav", kNew.at("progress.sav")}, {"caption.sav", "new"}, {"renamed.sav", "moved"}, {"slot/c", "new c"}, {"new/deep/file", "x"}}));
            if (again != 0 && !isKilled) break;
        }
    }
    NN_TEST_CHECK(cuts > 8);
}

/// Something else changed the save between the cut and the next start: it stays as it is, and the unfinished save is kept
void TestChangedBetween() {
    const auto check = [](const Files& files) {
        const ChildEnd end = RunInChild([] {
            Mount();
            char text[1200];
            _exit(host::GetNotice(text, sizeof(text)) && std::strstr(text, "the save folder was changed after it") ? 0 : 1);
        });
        NN_TEST_CHECK(end.HasExited(0) && ReadFolder(g_Save) == files && Get(g_Save + ".staging/superseded.1/files/slot/c") == "new c" && !stdfs::exists(g_Save + ".staging/1/commit"));
        NN_TEST_CHECK(RunInChild(Mount).HasExited(0) && ReadFolder(g_Save) == files);
    };
    // (an older build saves the game's three files; a backup of an older save is put back; a file comes where a folder goes)
    for (const Files& other : {Files{{"progress.sav", "newer"}}, Files{{"caption.sav", "newer"}, {"slot/b", "newer"}}, Files{{"slot/more", "newer"}}, Files{{"renamed.sav", "newer"}}}) {
        CutAfterMarker();
        WriteFolder(g_Save, other);
        check(ReadFolder(g_Save));
    }
    CutAfterMarker();
    stdfs::remove_all(g_Save);
    WriteFolder(g_Save, {{"progress.sav", "backup"}, {"slot/", ""}});
    check(ReadFolder(g_Save));
    // Half way through the moves, then a newer file
    CutAfterMarker();
    std::ofstream(g_Save + "/progress.sav") << kNew.at("progress.sav");
    stdfs::remove(g_Save + ".staging/1/moves/progress.sav");
    std::ofstream(g_Save + "/caption.sav") << "newer";
    Files expected = ReadFolder(g_Save);
    expected["progress.sav"] = "old progress";
    check(expected);
    // Nothing else changed it: finished, also from half way
    CutAfterMarker();
    stdfs::rename(g_Save + ".staging/1/moves/progress.sav", g_Save + "/progress.sav");
    stdfs::remove(g_Save + "/slot/a");
    NN_TEST_CHECK(Load() == kNew);
}

/// The first save of a new game
void TestFirstSave() {
    const Files save{{"account.sav", "account"}, {"slot_00/", ""}, {"slot_00/progress.sav", "first"}};
    for (int step = 1;; ++step) {
        stdfs::remove_all(g_User);
        const bool isKilled = RunKilled(step, FirstSave);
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
    WriteFolder(g_Save + ".staging/1", {{"commit", "ounce save commit 2\nnumber 1\nput none none caption.sav\nend 0123456789abcdef\n"}, {"files/caption.sav", "new"}});
    NN_TEST_CHECK(RunInChild(Mount).HasSaid("is damaged") && ReadFolder(g_Save) == kOld && Get(g_Save + ".staging/superseded.1/files/caption.sav") == "new");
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
    for (int step = 1, isKilled = 1; isKilled; step += 5) {
        stdfs::remove_all(std::string(other) + ".staging");
        for (const stdfs::directory_entry& entry : stdfs::directory_iterator(other)) stdfs::remove_all(entry.path());
        WriteFolder(other, kOld);
        isKilled = RunKilled(step, Save);
        const Files found = Load();
        NN_TEST_CHECK(found == kNew || (isKilled && found == kOld));
    }
    stdfs::remove_all(other);
    stdfs::remove_all(std::string(other) + ".staging");
}

/// A save that is there and cannot be read is not "no save": 10 s of tries, then the end
void TestUnreadable() {
    if (geteuid() == 0) return;
    Reset(kOld);
    stdfs::permissions(g_Save + "/progress.sav", stdfs::perms::none);
    stdfs::permissions(g_Save + "/slot", stdfs::perms::none);
    std::vector<std::thread> tries;
    for (const int mode : {OpenMode_Read, OpenMode_Write}) {
        tries.emplace_back([mode] {
            const ChildEnd end = RunInChild([&] {
                Mount();
                test_clock::Thread([] {
                    test_clock::SleepMs(3000);
                    char text[1200];
                    if (host::GetNotice(text, sizeof(text))) std::fprintf(stderr, "the player reads: %s\n", text);
                    test_clock::SleepMs(6500);
                    std::fprintf(stderr, "tried for 9.5 s\n");
                }).Detach();
                FileHandle file;
                OpenFile(&file, "save:/progress.sav", mode);
            });
            NN_TEST_CHECK(!end.HasExited(0) && end.HasSaid("save:/progress.sav cannot be read (not allowed). The program ends"));
            NN_TEST_CHECK(end.HasSaid("tried for 9.5 s") && end.HasSaid("the player reads: The save cannot be read: not allowed (save:/progress.sav)"));
        });
    }
    tries.emplace_back([] {
        const ChildEnd end = RunInChild([] {
            Mount();
            DirectoryHandle handle;
            OpenDirectory(&handle, "save:/slot", 3);
        });
        NN_TEST_CHECK(!end.HasExited(0) && end.HasSaid("save:/slot cannot be read (not allowed)"));
    });
    for (std::thread& one : tries) one.join();
    stdfs::permissions(g_Save + "/slot", stdfs::perms::owner_all);
    // One that is read-only: the new file takes its place
    stdfs::permissions(g_Save + "/progress.sav", stdfs::perms::owner_read);
    NN_TEST_CHECK(RunInChild([] { Mount(), _exit(Write("save:/progress.sav", "new") == 0 && Commit("save") == 0 ? 0 : 1); }).HasExited(0) && Get(g_Save + "/progress.sav") == "new");

    // The disk fails in the middle of a read, once: the kernel gives what it had before
    Reset(kOld);
    int reads = 0;
    Answer answer;
    const int status = RunTraced([] { Mount(), _exit(Read("save:/progress.sav") == "old progress" ? 0 : 1); }, [&](pid_t, bool isBefore, user_regs_struct& regs) {
        if (!isBefore) return answer.Give(regs);
        if (regs.orig_rax != SYS_pread64 || regs.rdx <= 1) return false;
        if (++reads == 1) return regs.rdx = 3, true;
        return reads == 2 && answer.Skip(regs, -EIO);
    });
    NN_TEST_CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0 && reads > 3);
}

/// A slot's folder, and a save file, are links to a disk that is away: not "no save", and nothing is put in their place
void TestLostLinks() {
    const std::string away = g_Folder + "/away";
    for (const char* pLink : {"/slot", "/progress.sav"}) {
        Reset(kOld);
        stdfs::remove_all(g_Save + pLink);
        stdfs::create_symlink(away, g_Save + pLink);
        const bool isFile = std::strcmp(pLink, "/progress.sav") == 0;
        const ChildEnd read = RunInChild([&] {
            Mount();
            Read(isFile ? "save:/progress.sav" : "save:/slot/a");
        });
        NN_TEST_CHECK(!read.HasExited(0) && read.HasSaid("cannot be read (a link leads to nothing: is its disk there?). The program ends"));
        // (it was there when the game began: the save waits)
        const ChildEnd write = RunInChild([&] {
            Mount();
            if (Write("save:/caption.sav", "new") != 0 || Commit("save") != 0) _exit(1);
            stdfs::remove(g_Save + pLink);
            WriteFolder(isFile ? g_Folder + "/away-f" : away, {{isFile ? "x" : "a", "there"}});
            stdfs::create_symlink(isFile ? g_Folder + "/away-f/x" : away, g_Save + pLink);
            const char* pPath = isFile ? "save:/progress.sav" : "save:/slot/a";
            if (Write(pPath, "newer") != 0) _exit(2);
            const std::string disk = isFile ? g_Folder + "/away-f" : away;
            stdfs::rename(disk, g_Folder + "/gone");
            if (Commit("save") == 0 || Commit("save") == 0) _exit(3);
            stdfs::rename(g_Folder + "/gone", disk);
            _exit(Commit("save") == 0 && Read(pPath) == "newer" && Get(disk + (isFile ? "/x" : "/a")) == "newer" ? 0 : 4);
        });
        NN_TEST_CHECK(write.HasExited(0) && stdfs::is_symlink(g_Save + pLink));
        stdfs::remove_all(away), stdfs::remove_all(g_Folder + "/away-f"), stdfs::remove_all(g_Folder + "/gone");
    }
    // A save that is not finished, and the disk of a part of it is away
    CutAfterMarker();
    stdfs::rename(g_Save + "/slot", away);
    stdfs::create_symlink(away + "2", g_Save + "/slot");
    const ChildEnd end = RunInChild(Mount);
    NN_TEST_CHECK(!end.HasExited(0) && end.HasSaid("cannot be finished: a link leads to nothing") && stdfs::exists(g_Save + ".staging/1/commit"));
    stdfs::remove(g_Save + "/slot");
    stdfs::rename(away, g_Save + "/slot");
    NN_TEST_CHECK(Load() == kNew);
}

/// Something removes the staging folder while the game runs: the player is told, and the next save works
void TestStagingRemoved() {
    const std::string staging = g_Save + ".staging";
    const auto told = [](const char* pWhat) {
        char text[1200];
        return host::GetNotice(text, sizeof(text)) && std::strstr(text, pWhat);
    };
    // Between two saves, before a commit, while a file is open, and only a file of it
    for (int when = 0; when < 4; ++when) {
        Reset(kOld);
        const ChildEnd end = RunInChild([&] {
            Mount();
            if (Write("save:/caption.sav", "first") != 0 || Commit("save") != 0) _exit(1);
            if (when == 0) stdfs::remove_all(staging);
            FileHandle file;
            if (OpenFile(&file, "save:/progress.sav", OpenMode_Write) != 0 || SetFileSize(file, 0) != 0) _exit(2);
            if (when == 2) stdfs::remove_all(staging);
            if (WriteFile(file, 0, "second", 6, {0}) != 0) _exit(3);
            CloseFile(file);
            if (when == 1) stdfs::remove_all(staging);
            if (when == 3) stdfs::remove(staging + "/1/files/progress.sav");
            if ((Commit("save") == 0) != (when == 0) || told("the game's last save is lost") != (when != 0)) _exit(4);
            _exit(Write("save:/progress.sav", "third") == 0 && Commit("save") == 0 && Read("save:/progress.sav") == "third" ? 0 : 5);
        });
        NN_TEST_CHECK(end.HasExited(0) && Get(g_Save + "/progress.sav") == "third" && Get(g_Save + "/caption.sav") == "first");
    }
    // It cannot be made again: refused with a pause and a line, and never "not there"
    if (geteuid() == 0) return;
    Reset(kOld);
    const ChildEnd end = RunInChild([&] {
        Mount();
        stdfs::remove_all(staging);
        const stdfs::path above = stdfs::path(g_Save).parent_path();
        stdfs::permissions(above, stdfs::perms::owner_read | stdfs::perms::owner_exec);
        const Clock::time_point start = Clock::now();
        const bool isRefused = Write("save:/progress.sav", "x") != 0 && CreateFile("save:/new", 1) != 0 && Clock::now() - start >= std::chrono::seconds(2) && told("Saving failed: not allowed");
        stdfs::permissions(above, stdfs::perms::owner_all);
        _exit(isRefused && Write("save:/progress.sav", "third") == 0 && Commit("save") == 0 ? 0 : 1);
    });
    stdfs::permissions(stdfs::path(g_Save).parent_path(), stdfs::perms::owner_all);
    NN_TEST_CHECK(end.HasExited(0) && Get(g_Save + "/progress.sav") == "third");
}

/// Which writes make a file whole again whose write failed, and which not
void TestHoles() {
    using Step = std::pair<s64, int>;   // (where, how many bytes; -1: a resize to there)
    struct Case {
        std::vector<Step> after;
        bool isWhole;
    };
    // (the write of 40 bytes at 10 fails)
    for (const Case& one : {Case{{}, false}, Case{{{10, 40}}, true}, Case{{{10, 20}, {30, 20}}, true}, Case{{{30, 20}, {10, 20}}, true}, Case{{{0, 60}}, true}, Case{{{20, 10}}, false},
                            Case{{{10, 20}}, false}, Case{{{10, -1}}, true}, Case{{{30, -1}, {10, 20}}, true}, Case{{{30, -1}}, false}, Case{{{60, -1}}, false}}) {
        Reset(kOld);
        Answer answer;
        bool isFailed = false;
        const int status = RunTraced([&] {
            Mount();
            const std::string bytes(100, 'x');
            FileHandle file;
            OpenFile(&file, "save:/progress.sav", OpenMode_Write);
            if (WriteFile(file, 10, bytes.data(), 40, {0}) == 0) _exit(2);
            for (const auto& [at, count] : one.after) {
                if ((count < 0 ? SetFileSize(file, at) : WriteFile(file, at, bytes.data(), static_cast<u64>(count), {0})) != 0) _exit(3);
            }
            CloseFile(file);
            _exit(Commit("save") == 0 ? 0 : 1);
        }, [&](pid_t, bool isBefore, user_regs_struct& regs) {
            if (!isBefore) return answer.Give(regs);
            return regs.orig_rax == SYS_pwrite64 && regs.rdx == 40 && !std::exchange(isFailed, true) && answer.Skip(regs, -EIO);
        });
        NN_TEST_CHECK(WIFEXITED(status) && WEXITSTATUS(status) == (one.isWhole ? 0 : 1));
    }
}

/// The save folder is a link to a place beside which nothing can be made, as a disk's own top folder: staged beside the link
void TestStagingBesideLink() {
    if (geteuid() == 0) return;
    Reset({});
    const stdfs::path disk = g_Folder + "/mounted";
    WriteFolder(disk / "top", kOld);
    stdfs::remove(g_Save);
    stdfs::create_symlink(disk / "top", g_Save);
    stdfs::permissions(disk, stdfs::perms::owner_read | stdfs::perms::owner_exec);
    NN_TEST_CHECK(RunKilled(40, Save) && stdfs::exists(g_Save + ".staging/1"));
    const Files found = (RunInChild(Mount), ReadFolder(disk / "top"));
    NN_TEST_CHECK(found == kOld || found == kNew);
    NN_TEST_CHECK((found == kNew || RunInChild(Save).HasExited(0)) && ReadFolder(disk / "top") == kNew);
    stdfs::permissions(disk, stdfs::perms::owner_all);
    stdfs::remove_all(disk);
}

/// The folders that a save needs: the end of the program says which one is missing
void TestFolders() {
    if (geteuid() == 0) return;
    const auto check = [](const std::string& closed, const char* pSaid) {
        stdfs::permissions(closed, stdfs::perms::owner_read | stdfs::perms::owner_exec);
        const ChildEnd end = RunInChild(Mount);
        stdfs::permissions(closed, stdfs::perms::owner_all);
        NN_TEST_CHECK(!end.HasExited(0) && end.HasSaid(pSaid));
    };
    Reset(kOld);
    check(g_Save, (g_Save + " cannot be written: not allowed").c_str());
    check(stdfs::path(g_Save).parent_path().string(), "beside the save folder, and that folder cannot be made: not allowed");
    stdfs::remove_all(g_User);
    stdfs::create_directories(g_User);
    check(g_User, (g_Save + " cannot be made: not allowed").c_str());
    NN_TEST_CHECK(stdfs::is_empty(g_User));
}

/// A file system without locks: one process at a time, which the second one waits 10 s for
void TestNoLocks() {
    Reset(kOld);
    int mounted[2], done[2];
    if (pipe(mounted) != 0 || pipe(done) != 0) return;
    const auto run = [&](bool isFirst) {
        Answer answer;
        return RunTraced([&] {
            Mount();
            char byte = 0;
            if (isFirst && (write(mounted[1], &byte, 1) != 1 || read(done[0], &byte, 1) != 1)) _exit(1);
        }, [&](pid_t child, bool isBefore, user_regs_struct& regs) {
            if (!isBefore) return answer.Give(regs);
            if (regs.orig_rax != SYS_flock) return false;
            char link[64], path[512];
            std::snprintf(link, sizeof(link), "/proc/%d/fd/%d", child, static_cast<int>(regs.rdi));
            const ssize_t length = readlink(link, path, sizeof(path) - 1);
            return length > 0 && std::string_view(path, static_cast<size_t>(length)).starts_with(g_User) && answer.Skip(regs, -ENOLCK);
        });
    };
    std::thread first([&] { NN_TEST_CHECK(run(true) == 0); });
    char byte = 0;
    NN_TEST_CHECK(read(mounted[0], &byte, 1) == 1);
    // (the first is in the middle of a commit: the second leaves it alone)
    WriteFolder(g_Save + ".staging/2", {{"commit", "ounce save commit 2\nnumber 1\n"}});
    NN_TEST_CHECK(run(false) != 0 && stdfs::exists(g_Save + ".staging/2/commit") && !stdfs::exists(g_Save + ".staging/superseded.1"));
    stdfs::remove(g_Save + ".staging/2/commit");
    NN_TEST_CHECK(write(done[1], &byte, 1) == 1);
    first.join();
    NN_TEST_CHECK(run(false) == 0);
    for (const int end : {mounted[0], mounted[1], done[0], done[1]}) close(end);
}

/// Another process that runs has not finished its save: no other one comes between
void TestTwoMarkers() {
    CutAfterMarker();
    const ChildEnd end = RunInChild([] {
        const int held = open((g_Save + ".staging/1/lock").c_str(), O_RDWR);
        if (flock(held, LOCK_EX) != 0) _exit(1);
        test_clock::Thread([held] { test_clock::SleepMs(1500), close(held); }).Detach();
        Mount();   // (waits for it, then finishes it)
        _exit(Read("save:/caption.sav") == "new" ? 0 : 2);
    });
    NN_TEST_CHECK(end.HasExited(0) && end.HasSaid("has not finished its save") && ReadFolder(g_Save) == kNew);
}

/// On a disk of 460 KB (a tmpfs of its own, where the system lets a user mount one)
void TestFullDisk() {
    stdfs::remove_all(g_User);
    stdfs::create_directories(g_User);
    const ChildEnd end = RunInChild([] {
        const std::string user = "0 " + std::to_string(getuid()) + " 1", group = "0 " + std::to_string(getgid()) + " 1";
        if (unshare(CLONE_NEWUSER | CLONE_NEWNS) != 0) _exit(77);
        std::ofstream("/proc/self/setgroups") << "deny";
        std::ofstream("/proc/self/uid_map") << user;
        std::ofstream("/proc/self/gid_map") << group;
        if (mount("none", g_User.c_str(), "tmpfs", 0, "size=460k") != 0) _exit(77);
        WriteFolder(g_Save, kOld);
        Mount();
        const std::string big(170 << 10, 'x');
        int refused = 0;
        if (Write("save:/progress.sav", big) != 0 || Commit("save") != 0) _exit(2);
        std::ofstream(g_User + "/filler") << std::string(120 << 10, 'x');
        char text[1200];
        if (host::GetNotice(text, sizeof(text))) _exit(6);
        const Clock::time_point start = Clock::now();
        for (int i = 0; i < 3; ++i) refused += Write("save:/progress.sav", big + "y") == kNotEnoughSpace;
        const Clock::duration taken = Clock::now() - start;   // (a second each: the game tries again without a pause)
        // (what was not written is not committed, nor anything beside it)
        stdfs::remove(g_User + "/filler");
        if (Commit("save") != kNotEnoughSpace || Get(g_Save + "/progress.sav") != big) _exit(9);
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
    const size_t first = end.said.find("progress.sav cannot be changed: the disk is full");
    NN_TEST_CHECK(end.HasExited(0) && first != std::string::npos && end.said.find("progress.sav cannot be changed: the disk is full", first + 1) == std::string::npos);
}

/// The program's end waits for a commit that is on its way, and not for one that does not come
void TestEnd() {
    Reset(kOld);
    // (one that still runs after that time says so)
    const auto sayAfter = [](int64_t ms) {
        test_clock::Thread([ms] { test_clock::SleepMs(ms), std::fprintf(stderr, "still running\n"); }).Detach();
    };
    const auto save = [&](int64_t commitAfterMs) {
        Mount();
        if (Write("save:/progress.sav", "late") != 0) _exit(1);
        test_clock::Thread([=] {
            test_clock::SleepMs(commitAfterMs);
            Commit("save");
        }).Detach();
        sayAfter(1500);
        host::ExitProcess(0);
    };
    NN_TEST_CHECK(RunInChild([&] { save(300); }).HasExited(0) && Get(g_Save + "/progress.sav") == "late");
    Reset(kOld);
    const ChildEnd end = RunInChild([&] { save(15000); });
    NN_TEST_CHECK(end.HasExited(0) && end.HasSaid("the game has done nothing for a second") && !end.HasSaid("still running") && Load() == kOld);
    // A commit that the disk takes three seconds for is waited for, however the process ends, and twice
    Reset(kOld);
    const ChildEnd slow = RunInChild([] {
        Mount();
        if (Write("save:/progress.sav", "late") != 0) _exit(1);
        for (int i = 0; i < 2; ++i) {
            test_clock::Thread([] {
                test_clock::SleepMs(300);
                host::ExitProcess(0);
            }).Detach();
        }
        g_SlowFlushMs = 3000;
        Commit("save");
        const test_clock::Away away;
        for (;;) pause();
    });
    NN_TEST_CHECK(slow.HasExited(0) && Get(g_Save + "/progress.sav") == "late");
    // (nor for the game's tries to save on a full disk, one of which is in its pause)
    if (geteuid() == 0) return;
    const ChildEnd refused = RunInChild([&] {
        Mount();
        if (Write("save:/progress.sav", "later") != 0) _exit(1);
        stdfs::permissions(g_Save, stdfs::perms::owner_read | stdfs::perms::owner_exec);
        test_clock::Thread([] { for (;; test_clock::SleepMs(1)) Commit("save"); }).Detach();
        test_clock::SleepMs(200);
        sayAfter(500);
        host::ExitProcess(0);
    });
    stdfs::permissions(g_Save, stdfs::perms::owner_all);
    NN_TEST_CHECK(refused.HasExited(0) && refused.HasSaid("the PC refuses them") && !refused.HasSaid("still running"));
}

}  // namespace

/// The game's own flush of a file and the commit's: the disk is slow with the next one
extern "C" int fdatasync(int file) {
    if (const int ms = std::exchange(g_SlowFlushMs, 0); ms != 0) test_clock::SleepMs(ms);
    return static_cast<int>(syscall(SYS_fdatasync, file));
}

int main() {
    ounce_test::RegisterSettings();
    char folder[] = "/tmp/test_save.XXXXXX";
    if (!mkdtemp(folder)) return 1;
    g_Folder = folder, g_User = g_Folder + "/user", g_Save = g_User + "/save/0123456789abcdef/00000000000000020000000000000001";
    hos_user_dir = g_User.c_str();
    const std::string temporary = g_Folder + "/temporary";   // (the lock for a file system without locks)
    stdfs::create_directories(temporary);
    setenv("XDG_RUNTIME_DIR", temporary.c_str(), 1);
    TestFlushOrder();
    TestEachFailure();
    TestKilled();
    TestMarkerBack();
    TestChangedBetween();
    TestChangedHalfWay();
    TestChangedMeanwhile();
    TestFirstSave();
    TestCommit();
    TestOtherDisk();
    TestUnreadable();
    TestLostLinks();
    TestStagingRemoved();
    TestHoles();
    TestStagingBesideLink();
    TestFolders();
    TestNoLocks();
    TestTwoMarkers();
    TestFullDisk();
    TestEnd();
    stdfs::remove_all(g_Folder);
    if (nn::test::g_Failures == 0) std::printf("test_save: all passed\n");
    return nn::test::g_Failures != 0;
}
