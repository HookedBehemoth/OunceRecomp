// host's settings, log and crash report, as a process's output shows them: the test runs itself again for each case, and
// reads what the run wrote. The options file is read, a change is kept in it with its other lines, --set goes over it for one
// run and is never kept.
#include <sys/wait.h>
#include <unistd.h>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "host/host_Crash.h"
#include "host/host_Log.h"
#include "host/host_Mutex.h"
#include "host/host_Settings.h"
#include "host/host_Thread.h"
#include "test_harness.h"

using namespace host;

namespace {

enum Row { Bloom, Volume, Speed, Language, Name, Trace, Rows };
constexpr SettingInfo kInfos[Rows] = {
    {"bloom", SettingType::Bool, SettingScope::User, 1, 0, 1, nullptr, nullptr, "the glow"},
    {"volume", SettingType::Int, SettingScope::User, 100, 0, 150, nullptr, nullptr, "in percent"},
    {"speed", SettingType::Float, SettingScope::User, 1, 0.5, 4, nullptr, nullptr, "a factor"},
    {"language", SettingType::Choice, SettingScope::User, 1, 0, 0, "en|fr|de", nullptr, "the texts'"},
    {"name", SettingType::String, SettingScope::User, 0, 0, 0, nullptr, "link", "the player's"},
    {"trace", SettingType::Bool, SettingScope::Dev, 0, 0, 1, nullptr, nullptr, "a log"},
};
constexpr SettingKey<bool> kBloom{Bloom}, kTrace{Trace};
constexpr SettingKey<int64_t> kVolume{Volume};
constexpr SettingKey<double> kSpeed{Speed};
constexpr SettingKey<SettingChoice> kLanguage{Language};
constexpr SettingKey<const char*> kName{Name};
SettingValue g_Values[Rows];

[[noreturn]] void CrashThread(void*) {
    *reinterpret_cast<volatile int*>(uintptr_t{24}) = 1;
    std::abort();
}

/// The child: the case's name, then the arguments for the settings
int RunCase(const char* pCase, int count, char** ppArguments) {
    const auto is = [&](const char* pName) { return std::strcmp(pCase, pName) == 0; };
    Settings& settings = GetSettings();
    settings.Register(kInfos, g_Values);
    count = settings.ReadArguments(count, ppArguments, "test_settings_none.ini");
    SetLogSource({
        .threadName = [] { return "test"; },
        .frame = [] { return int64_t{42}; },
        .showsTimes = [] { return GetSettings().Get(kTrace); },
    });
    SetCrashSource({
        .explainAddress = [](uintptr_t pc) { Log("CRASH: explained %#llx", static_cast<unsigned long long>(pc)); },
        .reportThread = [] { Log("CRASH: the thread's state"); },
        .afterReport = [] { Log("after the report"); },
    });
    InstallCrashReport();
    settings.Report();
    char text[64];
    std::printf("%d %lld %g %d %s %d", settings.Get(kBloom), static_cast<long long>(settings.Get(kVolume)), settings.Get(kSpeed),
                settings.Get(kLanguage), settings.Get(kName), settings.Get(kTrace));
    std::printf(" %s %s|", settings.Format(Language, text, sizeof(text)), settings.IsGiven(Volume) ? "given" : "default");
    for (int i = 1; i < count; ++i) std::printf(" %s", ppArguments[i]);
    std::printf("\n");
    std::fflush(stdout);
    if (is("write")) {
        settings.Write(Volume, 80);
        settings.Write(Language, 2);
        settings.Write(Bloom, 0);
    }
    if (is("write-dev")) settings.Write(Trace, 1);
    if (is("write-outside")) settings.Write(Volume, 151);
    if (is("log")) {
        const std::string longLine(5000, 'x');
        Log("%s", longLine.c_str());
    }
    if (is("fatal")) Fatal("no %s", "good");
    if (is("fault")) *reinterpret_cast<volatile int*>(uintptr_t{24}) = 1;
    if (is("jump")) reinterpret_cast<void (*)()>(uintptr_t{0x1230})();
    if (is("abort")) std::abort();
    if (is("threads")) {
        for (int i = 0; i < 3; ++i) ThreadRef::Start(CrashThread, nullptr, 0, "crash");
        Thread::Current().Join();
    }
    return 0;
}

struct Outcome {
    int status;   ///< the exit code, or minus the signal
    std::string text;
    bool Has(const char* pPart) const { return text.find(pPart) != std::string::npos; }
    int Count(const char* pPart) const {
        int count = 0;
        for (size_t at = 0; (at = text.find(pPart, at)) != std::string::npos; ++at) ++count;
        return count;
    }
};

std::string g_Self, g_File;

Outcome Run(const std::string& arguments) {
    const std::string command = "exec 2>&1; ulimit -c 0; '" + g_Self + "' --case " + arguments;
    Outcome out{};
    FILE* pPipe = popen(("sh -c \"" + command + "\"").c_str(), "r");
    char part[4096];
    while (const size_t length = std::fread(part, 1, sizeof(part), pPipe)) out.text.append(part, length);
    const int status = pclose(pPipe);
    out.status = WIFEXITED(status) ? WEXITSTATUS(status) : -WTERMSIG(status);
    if (out.status > 128) out.status = 128 - out.status;   // (the shell's word for a signal)
    return out;
}

void WriteText(const std::string& path, const char* pText) {
    FILE* pFile = std::fopen(path.c_str(), "w");
    std::fputs(pText, pFile);
    std::fclose(pFile);
}
std::string ReadText(const std::string& path) {
    std::string text;
    FILE* pFile = std::fopen(path.c_str(), "r");
    if (!pFile) return text;
    char part[4096];
    while (const size_t length = std::fread(part, 1, sizeof(part), pFile)) text.append(part, length);
    std::fclose(pFile);
    return text;
}

void TestSettings() {
    const std::string file = " --options '" + g_File + "'";
    std::remove(g_File.c_str());
    Outcome run = Run("read" + file + " --first --set volume=30 second");
    NN_TEST_CHECK(run.status == 0 && run.Has("1 30 1 1 link 0 fr given| --first second\n"));
    NN_TEST_CHECK(run.Has("[hos test] settings: volume = 30 (--set)"));
    NN_TEST_CHECK(ReadText(g_File).empty());

    // A byte order mark, comments, sections, spaces, any case; what is no user setting or no value of one is left out
    WriteText(g_File, "\xEF\xBB\xBF# mine\n[video]\nbloom=off\n  volume=70\nspeed=9\nlanguage=DE\nname=zelda\ntrace=1\nwhat=3\n");
    run = Run("read" + file);
    NN_TEST_CHECK(run.status == 0 && run.Has("0 70 1 2 zelda 0 de given|\n"));
    NN_TEST_CHECK(run.Has("speed takes a number from 0.5 to 4, not \"9\"") && run.Has("\"trace=1\" is not a user setting") &&
                  run.Has("\"what=3\" is not a user setting") && run.Has(": 7 lines") && run.Has("settings: name = zelda (the options file)"));

    // Written: the keys' lines in place, one that has none at the end, every other line as it was; a --set is not kept
    run = Run("write" + file + " --set speed=2");
    NN_TEST_CHECK(run.status == 0 && run.Has("0 70 2 2 zelda 0 de given|\n") && run.Has("settings: volume = 80, kept in "));
    NN_TEST_CHECK(ReadText(g_File) == "\xEF\xBB\xBF# mine\n[video]\nbloom=0\nvolume=80\nspeed=9\nlanguage=de\nname=zelda\ntrace=1\nwhat=3\n");
    WriteText(g_File, "speed=2\n");
    Run("write" + file);
    NN_TEST_CHECK(ReadText(g_File) == "speed=2\nvolume=80\nlanguage=de\nbloom=0\n");
    run = Run("read" + file);
    NN_TEST_CHECK(run.Has("0 80 2 2 link 0 de given|\n"));

    // What stops the start, and a change that is none
    run = Run("read" + file + " --set nothing=1");
    NN_TEST_CHECK(run.status == 2 && run.Has("--set nothing=1: no such setting"));
    run = Run("read" + file + " --set volume=151");
    NN_TEST_CHECK(run.status == 2 && run.Has("volume takes a whole number from 0 to 150, not \"151\""));
    run = Run("read" + file + " --set language=it");
    NN_TEST_CHECK(run.status == 2 && run.Has("language takes one of en|fr|de, not \"it\""));
    run = Run("write-dev" + file);
    NN_TEST_CHECK(run.status == 3 && run.Has("FATAL: settings: trace is a dev setting"));
    run = Run("write-outside" + file);
    NN_TEST_CHECK(run.status == 3 && run.Has("FATAL: settings: volume = 151 is outside 0 to 150"));

    run = Run("read" + file + " --list-settings");
    NN_TEST_CHECK(run.status == 0 && run.Has("volume                       user int    80           default 100        (0 to 150)  in percent\n"));
    NN_TEST_CHECK(run.Has("language                     user enum   de           default fr         (en|fr|de)  the texts'\n") && run.Count("\n") >= Rows);
}

void TestLog() {
    Outcome run = Run("log");
    NN_TEST_CHECK(run.status == 0 && run.Has("[hos test] xxxx") && run.Has("x~x") == false && run.Has("~\n"));
    run = Run("log --set trace=1");
    double seconds = -1;
    const size_t at = run.text.find("[hos ");
    NN_TEST_CHECK(at != std::string::npos && std::sscanf(run.text.c_str() + at, "[hos %lf p42 test] ", &seconds) == 1 && seconds >= 0 && seconds < 60);
}

/// One report each, whole and in order, and the process's end as it was
void TestCrash() {
    const auto isWhole = [](const Outcome& run) {
        const size_t trace = run.text.find("CRASH: host backtrace: "), state = run.text.find("CRASH: the thread's state"),
                     end = run.text.find("CRASH: end of the report ("), after = run.text.find("after the report");
        return trace < state && state < end && end < after && after != std::string::npos && run.Count("CRASH: end of the report") == 1;
    };
    Outcome run = Run("fault");
    NN_TEST_CHECK(run.status == -SIGSEGV && isWhole(run) && run.Has("CRASH: access violation (write 0x18) at libs_test_settings+0x"));
    run = Run("jump");   // (a call through a bad pointer: nothing to unwind from, and the report goes on)
    NN_TEST_CHECK(run.status == -SIGSEGV && isWhole(run) && run.Has("(read 0x1230) at ?+0x1230\n") && run.Has("CRASH: explained 0x1230") &&
                  run.Has(" ?+0x1230\n"));
    run = Run("abort");
    NN_TEST_CHECK(run.status == -SIGABRT && isWhole(run) && run.Has("CRASH: abort (std::abort or abort() with no message before it"));
    run = Run("fatal");
    NN_TEST_CHECK(run.status == 3 && isWhole(run) && run.Has("[hos test] FATAL: no good\n") &&
                  run.Has("CRASH: fatal error (the FATAL: line above)\n"));
    run = Run("threads");
    NN_TEST_CHECK(run.status == -SIGSEGV && isWhole(run));
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 2 && std::strcmp(argv[1], "--case") == 0) return RunCase(argv[2], argc - 2, argv + 2);
    char self[4096];
    const ssize_t length = readlink("/proc/self/exe", self, sizeof(self) - 1);
    NN_TEST_CHECK(length > 0);
    self[length > 0 ? length : 0] = 0;
    g_Self = self;
    g_File = "/tmp/test_settings_" + std::to_string(getpid()) + ".ini";
    TestSettings();
    TestLog();
    TestCrash();
    std::remove(g_File.c_str());
    return nn::test::g_Failures != 0;
}
